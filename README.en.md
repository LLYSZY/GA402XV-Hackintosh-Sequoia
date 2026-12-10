# ASUS ROG Zephyrus G14 GA402XV (2023) · macOS Sequoia

[中文](README.md) | **English**

An open-source, fully sanitized Hackintosh reference repository and post-install toolkit for the **ASUS ROG Zephyrus G14 GA402XV (2023)** running **macOS Sequoia 15.8.1 (Build 24H32)** with **OpenCore 1.0.9**.

> **Tested Baseline**: macOS Sequoia **15.8.1 (24H32)** · OpenCore **1.0.9** · SMBIOS **`MacBookPro16,2`**  
> **Hardware**: AMD Ryzen 9 7940HS · NVIDIA GeForce RTX 4060 Laptop (primary display path) / Radeon 780M · MediaTek MT7922 (RZ616) · Realtek ALC285 + I²C CS35L41

> [!IMPORTANT]
> This repository distributes **no** copyrighted macOS files, proprietary firmware blobs, prebuilt third-party `.kext`/`.efi` binaries, personal SMBIOS identifiers, or Secure Boot private keys.

---

## Hardware Compatibility Summary

| Subsystem | Component / Driver Stack | Status | Observed Behavior |
| --- | --- | :---: | --- |
| **CPU, Power & ASUS EC** | Ryzen 9 7940HS + 27 AMD Kernel Patches + `AMDRyzenCPUPowerManagement` + `ForgedInvariant` + `GA402XVEC.kext` + `GA402XV Power` + `auto-power-daemon` | ✅ Working | 8-core topology, TSC sync, and sensors active; custom `GA402XVEC.kext` (`ATKD.WMNB`, read-only by default via `debug.ga402xvec_write=0`) provides live fan RPM reads, safety-clamped PPT (15–65 W), 80% charge limit, integrated menu bar controls, and AC/battery auto-power daemon |
| **dGPU, High Refresh & Video** | RTX 4060 Laptop (`10DE:28E0`) + **NullMoth 2.9** + `libnvcv_iosurface_fix` + `libnvmtl_fix` | ✅ Working | Internal eDP 2560×1600 @ 165 Hz; `debug.nvrmfb_flip_latch=2` (`321 µs` avg wait); custom `IOSurface` shims fix Chrome 1080p60/4K60 H.264/HEVC HW decode crashes and Safari / `NVMTLDriver` `SIGSEGV` crashes |
| **Trackpad & Keyboard** | I²C Touchpad (`VoodooI2C` 2.9.1 `-vi2c-force-polling`) + `VoodooPS2Controller` | ✅ Working | Cursor teleportation eliminated after disabling Force Touch simulation in macOS Trackpad settings |
| **Wi-Fi** | RZ616 / MT7922 (`14C3:0616`) + `YYavicWiFi 0.7.3` (RX ring `1536→512` + `MBUF_WAITOK` patch) + `ncl=65536` | ✅ Working | Native macOS Wi-Fi menu; permanently fixes early-boot `ENOMEM` attach failures (`mwx_buf_fill` `MBUF_DONTWAIT → MBUF_WAITOK` + RX ring `512`) via `scripts/patch-yyavic-rx-ring.py` + `ncl=65536` |
| **Bluetooth** | MT7922 (`0489:E0F6`) + `BlueToolFixup` + `ItlXhciKick` + `/etc/bluetool` firmware | ⚠️ Basic OK | Toggle and pairing work; AirDrop / Continuity unverified |
| **Audio (Speakers + HDMI)** | Realtek ALC285 (`layout-id=33`) + custom I²C `GA402XVCS35L41.kext` + `NMHDA.kext` | ✅ Working | Dual CS35L41 Rev B2 (`0x40`/`0x41`) woofers running full Halo DSP with `PLL_LOCK=1` and auto idle mute; RTX 4060 HDMI/DP audio bound via `NMHDA` (provide your own firmware blobs via `EmbedFirmware.py`) |
| **UEFI Secure Boot** | Preserved Microsoft CAs + Self-signed OpenCore + Preboot `boot.efi` PE fix | ⚠️ Boots macOS | Boots macOS 15.8.1 with firmware `SecureBoot=1`; requires re-signing `boot.efi` after macOS updates; Windows game anti-cheat runtime not verified |
| **Radeon 780M iGPU** | `1002:15BF` + `nullarc` Sequoia timer port | 🧪 Experimental | `PhxBringup` + `PhxAccel` link into 24H32 AuxKC and unit tests pass; disabled by `disable-gpu` in live EFI, runtime iGPU desktop/power unverified |

---

## Quick Start

1. Download **OpenCore 1.0.9** and the exact kexts listed in [`docs/KEXTS-AND-DRIVERS.md`](docs/KEXTS-AND-DRIVERS.md) from their upstream repositories.
2. Copy [`EFI-template/OC/ACPI/*.aml`](EFI-template/OC/ACPI/) into your `EFI/OC/ACPI/` and copy [`EFI-template/OC/config.sample.plist`](EFI-template/OC/config.sample.plist) to `EFI/OC/config.plist`.
3. Generate unique `SystemSerialNumber`, `MLB`, `SystemUUID`, and `ROM` values for `MacBookPro16,2` using `macserial` / GenSMBIOS, then validate with `ocvalidate`.
4. Follow [`docs/POST-INSTALL.md`](docs/POST-INSTALL.md) (in Chinese; see scripts & example configs in [`post-install/`](post-install/) and [`scripts/`](scripts/)) for NullMoth 2.9, `debug.nvrmfb_flip_latch=2`, and MT7922 Bluetooth firmware installation (`./scripts/install-mt7922-bt-firmware.sh`).
5. For UEFI Secure Boot coexistence with Windows 11, inspect and prepare your backed-up Preboot `boot.efi` with `./scripts/patch-apple-boot-efi-pe.py` (clears `.data` execute flag and extends `.data` `SizeOfRawData` over the 16 KB zero-padding gap so `osslsigncode` matches EDK2 `DxeImageVerificationLib` section hashing).
6. Before sharing your own EFI or fork, run `./scripts/audit-sensitive-data.sh` to catch leaked secrets or binaries.

---

## Contributors

- [@LLYSZY](https://github.com/LLYSZY) — Hardware deployment, testing, and maintenance
- Assisted by OpenAI Codex and Google Antigravity for debugging and documentation

---

## Credits & Licensing

- Upstream projects: OpenCorePkg (Acidanthera), AMD-OSX (`AMD_Vanilla`), NullMoth, YYavicWiFi, `nullarc` (`luuumi-dev`), VoodooI2C, USBToolBox, ForgedInvariant, RestrictEvents, AMDRyzenCPUPowerManagement.
- Original docs, scripts, and sanitized templates in this repository are licensed under the [MIT License](LICENSE). `patches/sequoia-timer.patch` preserves upstream MIT terms in [LICENSE.upstream](LICENSE.upstream).
