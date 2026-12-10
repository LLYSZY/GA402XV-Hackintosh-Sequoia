# 已知问题与待解决边界

本文件如实记录截至目前在 GA402XV + macOS Sequoia 15.8.1 (24H32) 上**尚未完全解决或未验证**的项目，避免后来者踩坑。

| 项目 | 现状与观察到的现象 | 备注 / 临时规避方式 |
| --- | --- | --- |
| **内置扬声器与低音炮** | ✅ **已解决**（原 `layout-id=31` 缺少低音通路与功放初始化） | 已切换 AppleALC `layout-id=33`（ROG G14 专用布局，同时打通 `0x14` 高音与 `0x17` 低音 I2S）并自研 `tools/ga402xv-cs35l41` 驱动双颗 I²C CS35L41 Rev B2 (`0x40`/`0x41`) 功放（`PLL_LOCK=1` 全 Halo DSP）。原厂固件二进制不随仓库分发，需自行通过 `EmbedFirmware.py` 打包编译。 |
| **YYavicWiFi 开机偶发/持续断网** | ✅ **已彻底根治**（早期启动 `mwx_buf_fill` 硬编码 `MBUF_DONTWAIT` 导致 `slot 171 / 1364 err 12 (ENOMEM)` 中止 `mwx_attach`） | 使用 `scripts/patch-yyavic-rx-ring.py` 同时修补 RX 队列 `1536→512`（`0x967B`）并将 `mwx_buf_fill` 的 `MBUF_DONTWAIT` 改为 `MBUF_WAITOK`（`0xA82C`，已验证调用链均在可睡眠 `IOWorkLoop` 中），搭配 `ncl=65536` 即可彻底消除启动时序敏感性。注意驱动本身仍不支持休眠唤醒恢复 Wi-Fi。 |
| **华硕 EC 自定义风扇曲线写入** | `GA402XVEC.kext` 实机读取风扇转速、PPT（15–65 W）与 80% 充电上限均正常，但 `0x00110024` / `0x00110025` 自定义风扇曲线返回 `0xe00002bc` | 固件默认风扇曲线保持安全生效；`tools/ga402xv-powersave` 已通过 `GA_FAN_OPTIONAL=1` 优雅降级，确保插电/离电 PPT 自动切换稳定运行。 |
| **Chrome HEVC 与 Safari 闪退** | ✅ **已解决**（原 `libnvencvt` 漏 `IOSurface` 键致 Chrome 崩溃；`NVMTLDriver` 缺 VM 合法性校验致 Safari `SIGSEGV`） | 已在 `tools/ga402xv-nvdec-fix` 与 `tools/ga402xv-nvmtl-fix` 提供自研修复库源码，并在 `nvrm610.conf.example` 启用 `NVMTL_SURFIN_UPLOAD=cpu` 与 `NVMTL_SURFOUT_READBACK=cpu`。AV1 / VP9 硬解仍受驱动限制不可用。 |
| **USB-C 外接音箱** | 使用 Creative Pebble V3 (`041e:3272`) 在两侧 USB-C 口均出现音频提前退出与 `OutputFellBehind` | 将 CoreAudio 缓冲从 512 调大至 2048 仍无法消除；建议使用内置扬声器、3.5 mm 有线或蓝牙音频，或 RTX 4060 HDMI/DP 音频（`NMHDA.kext`）。 |
| **Radeon 780M 纯核显模式** | 已完成 macOS 15 定时器补丁与 AuxKC 链接验证 | 实机未切换 MUX 与解除 `disable-gpu`，核显桌面、RTX 4060 断电与低噪均**未验证**。 |
| **AirDrop / 接力 / 隔空播放** | MT7922 蓝牙已可正常开关工作 | AirDrop、iPhone 镜像与 Continuity 均未验证。 |
| **微 PE 与反作弊实测** | OpenCanopy 启动菜单与 UEFI `SecureBoot=1` 启动 macOS 已实测通过 | 独立微 PE 桌面及《战地 6》等游戏反作弊对签名 OpenCore 链路的最终放行未实测（需在 Windows 下按常规方式自测）。 |
| **读卡器与完整睡眠/唤醒** | 已加载 `Sinetek-rtsx.kext` 9.0.0 与 `SSDT-USBX` / `acpi-wake-type` | 长期合盖睡眠功耗与 SD 卡热插拔稳定度未做专项压测。 |
