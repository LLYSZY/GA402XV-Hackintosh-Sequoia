# ASUS ROG Zephyrus G14 GA402XV (2023) · macOS Sequoia

**中文** | [English](README.en.md)

面向 **2023 款华硕 ROG 幻 14 (GA402XV)** 的 macOS 黑苹果开源方案与实机维护文档。  
本仓库聚焦于**可复现、完全脱敏、严格按实机状态标注**的 OpenCore 1.0.9 配置模板、定制 ACPI 补丁、显卡高刷与安全启动工具脚本，以及 Radeon 780M 核显移植实验补丁。

> **测试基线**：macOS Sequoia **15.8.1 (Build 24H32)** · OpenCore **1.0.9** · SMBIOS **`MacBookPro16,2`**  
> **硬件平台**：AMD Ryzen 9 7940HS · NVIDIA GeForce RTX 4060 Laptop (主力图形栈) / Radeon 780M · MediaTek MT7922 (RZ616) · Realtek ALC285 + I²C CS35L41

> [!IMPORTANT]
> 本仓库**不分发** macOS 安装镜像、专有蓝牙固件二进制、第三方 `.kext`/`.efi` 编译产物、个人 SMBIOS 序列号或安全启动私钥。所有模板均已脱敏并经自动化审计脚本校验。

---

## 硬件兼容性总览（仅列本机实测状态）

| 模块 | 硬件 / 驱动栈 | 状态 | 实测说明 |
| --- | --- | :---: | --- |
| **CPU、电源与华硕 EC 控制** | Ryzen 9 7940HS + AMD 27 项内核补丁 + `AMDRyzenCPUPowerManagement` + `ForgedInvariant` + `GA402XVEC.kext` + `GA402XV Power` + `auto-power-daemon` | ✅ 正常 | 8 核拓扑、时钟同步与温度/功耗传感器正常；自研 `GA402XVEC.kext`（`ATKD.WMNB` 桥接，开机默认只读 `debug.ga402xvec_write=0`）支持实机风扇转速读取、PPT 功耗墙（15–65 W 安全限幅）与 80% 充电上限控制，配合 `auto-power-daemon` 实现插电/离电自动省电切换 |
| **独显图形、高刷与视频** | RTX 4060 Laptop (`10DE:28E0`) + **NullMoth 2.9** + `libnvcv_iosurface_fix` + `libnvmtl_fix` | ✅ 正常 | 内屏 2560×1600 @ 165 Hz；`debug.nvrmfb_flip_latch=2`（`321 µs` 平均等待）；自研 `IOSurface` 注入层修复 Chrome 1080p60/4K60 H.264/HEVC 硬解崩溃与 Safari / `NVMTLDriver` `SIGSEGV` 闪退 |
| **触控板与键盘** | I²C 触控板 (`VoodooI2C` 2.9.1 `-vi2c-force-polling`) + `VoodooPS2Controller` | ✅ 正常 | 关闭系统“模拟用力点按”后指针瞬移消失 |
| **Wi-Fi** | RZ616 / MT7922 (`14C3:0616`) + `YYavicWiFi 0.7.3`（RX 队列 `1536→512` + `MBUF_WAITOK` 补丁）+ `ncl=65536` | ✅ 正常 | 支持原生系统 Wi-Fi 菜单连接；已从根因修复早期启动 `mwx_buf_fill` 使用 `MBUF_DONTWAIT` 导致的 `err 12 (ENOMEM)` 断网问题，不再受启动时序变化影响 |
| **蓝牙** | MT7922 (`0489:E0F6`) + `BlueToolFixup` + `ItlXhciKick` + `/etc/bluetool` 固件 | ⚠️ 基础可用 | 蓝牙开关与配对工作；AirDrop 与 Continuity 未验证 |
| **音频（内放 + HDMI）** | Realtek ALC285 (`layout-id=33`) + 自研 I²C `GA402XVCS35L41.kext` + `NMHDA.kext` | ✅ 正常 | 双颗 CS35L41 Rev B2 (`0x40`/`0x41`) 全 Halo DSP + `PLL_LOCK=1` 正常发声与自动静音待机；RTX 4060 HDMI/DP 音频通过 `NMHDA` 绑定（需用户自备原厂固件用 `EmbedFirmware.py` 编译） |
| **UEFI 安全启动** | 保留微软证书 + 自签 OpenCore + Preboot `boot.efi` 布局修复 | ⚠️ 已启动 | 主板 `SecureBoot=1` 下已成功引导 macOS 15.8.1；系统更新后需重新签名 `boot.efi`；Windows 游戏反作弊未实测 |
| **Radeon 780M 核显** | `1002:15BF` + `nullarc` Sequoia 定时器移植补丁 | 🧪 实验阶段 | 两模块已链接进 24H32 测试内核集合且单元测试全过；主力配置仍屏蔽核显，纯核显桌面与省电静音未实测 |

---

## 仓库目录结构

```text
├── EFI-template/OC/
│   ├── config.sample.plist          # 脱敏 OpenCore 1.0.9 配置模板（ocvalidate 0 错误）
│   └── ACPI/                        # 本机全部 6 个已编译 SSDT (.aml)
├── acpi/
│   ├── SSDT-ALIB-Return.dsl         # 修复 GA402XV A026/ALIB 缺返回值问题的源码
│   ├── SSDT-GA402XV-SleepFix.dsl    # [实验] S0ix 唤醒源 (_PRW) 抑制补丁源码
│   └── README.md                    # SSDT 用途与 ACPI 重命名详解
├── docs/
│   ├── HARDWARE-AND-BIOS.md         # 硬件规格、机型差异避坑与 BIOS 设置清单
│   ├── KEXTS-AND-DRIVERS.md         # 全量 Kext 版本表、内核补丁与设备属性说明
│   ├── POST-INSTALL.md              # 显卡驱动、165Hz latch、Wi-Fi/蓝牙固件与触控板调优
│   ├── SECURE-BOOT.md               # 双系统保留微软证书的 UEFI 安全启动完整签名方案
│   ├── IGPU-780M-EXPERIMENT.md      # 780M macOS 15 定时器补丁重现实验与边界
│   └── KNOWN-ISSUES.md              # 已确认局限与待解决事项清单
├── patches/
│   ├── sequoia-timer.patch          # nullarc PhxBringup 移植到 macOS 15 的定时器补丁
│   ├── v2-0003-ga402xv-tmx1401-displayid-t7-and-60hz-timing.patch  # [实验] 内置屏 DisplayID T7 与 60Hz 时序补丁
│   └── v2-0004-phxbringup-vmbind-unbind-on-tlb-flush-failure.patch # [实验] PhxBringup TLB flush 失败回滚补丁
├── post-install/
│   ├── local.ga402xv.display-submit.plist  # 开机轮询注入 debug.nvrmfb_flip_latch=2 与默认安静 CPU 档
│   ├── local.ga402xv.wifi-watchdog.plist   # 可选 Wi-Fi 开机自检与热重启恢复守护项
│   └── nvrm610.conf.example                # NullMoth 2.9 推荐配置（含 CPU readback/upload 与 ANGLE Metal）
├── scripts/
│   ├── check-gpu.sh                        # 只读检查双卡 PCI 枚举与 flip_latch 状态
│   ├── install-mt7922-bt-firmware.sh       # 校验 SHA-256 并安全安装 MT7922 蓝牙固件
│   ├── patch-apple-boot-efi-pe.py          # 修复 Apple boot.efi W^X 与 .data 零空隙以通过 UEFI 验签
│   ├── patch-yyavic-rx-ring.py             # 修复 YYavicWiFi 0.7.3 RX 队列 (1536→512) 与 MBUF_WAITOK 根因补丁
│   └── audit-sensitive-data.sh             # 提交/打包前敏感数据与违规文件自动审计脚本
└── tools/
    ├── ga402xv-ec-ctrl/                    # 自研华硕 ATKD.WMNB EC 驱动 (GA402XVEC.kext)、ga402xvctl CLI 与单测
    ├── ga402xv-powersave/                  # 插电/离电自动省电守护 (auto-power-daemon)、电池调优脚本与 115 项仿真单测
    ├── ga402xv-power/                      # 原生 IOKit + EC 状态栏应用 (GA402XV Power.app)、CPU 功耗 CLI 与看门狗源码
    ├── ga402xv-nvdec-fix/                  # 修复 NullMoth 2.9 Chrome HEVC IOSurface==NULL 崩溃源码
    ├── ga402xv-nvmtl-fix/                  # 全系统 NVMTLDriver IOSurface VM 防护与单元测试源码
    └── ga402xv-cs35l41/                    # 自研 I²C 双路 CS35L41 低音功放内核驱动与诊断工具源码（不含专有固件）
```

---

## 快速上手（组装你自己的 EFI）

1. **下载基础引导与驱动**：准备 **OpenCore 1.0.9**（含 `OpenCore.efi`、`BOOTx64.efi`、`HfsPlus.efi`、`OpenRuntime.efi`、`ResetNvramEntry.efi`、`OpenCanopy.efi` 及 `Resources/`），并按 [`docs/KEXTS-AND-DRIVERS.md`](docs/KEXTS-AND-DRIVERS.md) 从上游仓库收集对应版本的 Kext。
2. **复制配置与 ACPI**：将 `EFI-template/OC/ACPI/*.aml` 放入你的 `EFI/OC/ACPI/`，将 `EFI-template/OC/config.sample.plist` 复制为 `EFI/OC/config.plist`。
3. **生成唯一 SMBIOS**：使用 `macserial` / GenSMBIOS 为 `MacBookPro16,2` 生成全新的 `SystemSerialNumber`、`MLB`、`SystemUUID` 与 `ROM`，替换 `config.plist` 中 `PlatformInfo -> Generic` 的占位符，并用 `ocvalidate` 检查。
4. **按需完成安装后配置**：依照 [`docs/POST-INSTALL.md`](docs/POST-INSTALL.md) 部署 NullMoth 2.9、高刷提交参数、MT7922 蓝牙固件与触控板设置。
5. **需要开启主板安全启动时**：参考 [`docs/SECURE-BOOT.md`](docs/SECURE-BOOT.md) 签名 OpenCore，并使用 `scripts/patch-apple-boot-efi-pe.py` 预处理 Apple Preboot `boot.efi`。

---

## 贡献者

- [@LLYSZY](https://github.com/LLYSZY)：实机部署、测试验证与仓库维护
- 协助整理与调试记录：OpenAI Codex、Google Antigravity

---

## 鸣谢与许可

- 感谢上游开源社区与开发者：[Acidanthera / OpenCorePkg](https://github.com/acidanthera/OpenCorePkg)、[AMD-OSX / AMD_Vanilla](https://github.com/AMD-OSX/AMD_Vanilla)、[NullMoth](https://github.com/nullmoth)、[YYavicWiFi](https://github.com/yusufcanyavic/YYavicWiFi)、[nullarc (luuumi-dev)](https://github.com/luuumi-dev/nullarc)、[VoodooI2C](https://github.com/VoodooI2C/VoodooI2C)、[USBToolBox](https://github.com/USBToolBox/tool)、[ForgedInvariant](https://github.com/ChefKissInc/ForgedInvariant)、[RestrictEvents](https://github.com/acidanthera/RestrictEvents)、[AMDRyzenCPUPowerManagement](https://github.com/trulyspinach/SMCAMDProcessor)。
- 本仓库原创文档、配置模板与脚本采用 [MIT License](LICENSE)；`patches/sequoia-timer.patch` 保留上游 `nullarc` 的 MIT 版权声明，见 [LICENSE.upstream](LICENSE.upstream)。
