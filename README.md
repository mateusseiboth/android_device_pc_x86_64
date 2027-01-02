# LineageOS 24.0 for x86_64 PCs

Device tree for `lineage_pc_x86_64`: LineageOS (Android 17) on ordinary PCs, installed into a folder on
an existing partition and booted through GRUB, in the spirit of Android-x86 and BlissOS.

> Full user guides, hardware notes, tested devices lists and developer documentation live in the
> **[Project Wiki](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki)**.

## Download

- **ISO**: one combined image, `lineage-pc-combined-<stamp>.iso`, with microG built in. The newest one is always at
  [download.capivapp.com.br/ISO/lineageos-pc-latest.iso](https://download.capivapp.com.br/ISO/lineageos-pc-latest.iso)
  (checksum in `lineageos-pc-latest.iso.sha256` beside it); the dated ISOs are on the
  [Google Drive mirror](https://drive.google.com/drive/folders/1AagGNpQH3B95SoMwQtx95HVGm5BQeh1N?usp=drive_link) and
  [SourceForge](https://sourceforge.net/projects/capivaos/files/android-17/).
- **Google apps** (Google Play services, the Play Store and Google's apps) are an add-on, not another ISO:
  enable **Include Google apps** in the installer, pick them on the Google apps page of first-run setup, or install
  them later in **System updates > Add-ons** (see
  [Google services](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Apps-ARM-and-Google-Services#google-services)).
  The add-on is made for one system build: setup and System updates only take the one made for the running system,
  a system update brings the add-on of its own build along, and at boot pc-init leaves out an installed add-on made
  for another build that replaces system files (`initrd/pc_init.c` `is_foreign_layer`, `ro.pc.addons.left_out`).
  The add-on switches the overlays of the Google apps edition with its own one-line
  `system_ext/overlay/config/edition.xml`, which merges the list the system ships (`editions/overlay-config.xml`).
- **Updates**: installed systems update themselves from the **System updates** app; updates, patches and add-ons
  come from `download.capivapp.com.br` (see
  [Updates & Firmware](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Updates-and-Firmware) and
  [docs/UPDATES.md](docs/UPDATES.md)).

## Quick start

1. **Create a bootable USB**: write the ISO as a disk image (Rufus DD mode, balenaEtcher, `dd`), or copy the ISO
   onto a [Ventoy](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Installation-and-Setup#multiboot-sticks-ventoy)
   stick.
2. **Boot live or install**: boot the stick (UEFI Secure Boot via shim + MOK and legacy BIOS are supported; 32-bit
   UEFI on a 64-bit PC, such as Bay Trail tablets, boots with Secure Boot off), try
   the live session (or a persistent live USB), and use the **Installer** app to install into a folder on an existing
   partition without repartitioning.
3. **Dual boot & VMs**: see
   [Installation & Setup](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Installation-and-Setup) for
   Windows dual-boot clock/restart handling, install layout, factory reset and running the ISO in QEMU/KVM, VMware,
   VirtualBox or Hyper-V.

Requires an x86_64 CPU with SSSE3, SSE4.1, SSE4.2 and POPCNT (Intel Core 1st gen+ / AMD Bulldozer or Jaguar+).

## Status

| Part | State |
|---|---|
| Product, board, lunch | builds (`system.img`, live ISO) |
| Kernel | upstream 7.2 with Fedora's config + Android requirements, built with AOSP clang |
| Graphics | Mesa (radeonsi, iris, crocus, r600, nouveau, virgl, svga, llvmpipe, softpipe, zink; RADV, ANV, NVK, venus), minigbm on Mesa's GBM, drm_hwcomposer; virgl checked in QEMU/KVM (`virtio-vga-gl`); VMware and VirtualBox need their SVGA with 3D acceleration on (VirtualBox: VMSVGA); a hybrid laptop's NVIDIA 3D controller can render for Linux apps (opt-in, [wiki](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Hardware-Graphics-and-Video)); what monitors show (Extend, Duplicate, PC screen only, Second screen only) in Settings > Display > Multiple screens or with Meta+P, and a color depth option ([Displays](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Hardware-Graphics-and-Video#displays)) |
| Boot | `pc-init` initrd (folder install, live ISO); the live ISO boots to the desktop in QEMU/KVM; UEFI Secure Boot through shim + MOK checked in QEMU (shim, GRUB, signed kernel) |
| HALs | AOSP software HALs, AIDL audio over ALSA, Wi-Fi (nl80211), Bluetooth with the profiles of a PC, USB cameras, IIO sensors (accelerometer, gyroscope, magnetometer, rotation vector, light), our Power HAL, brightness on the backlight or, on a desktop, on the external monitors over DDC/CI. They start in QEMU; real hardware is tested one PC at a time, see [Tested devices](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Tested-Devices) |
| Installer | `PcInstaller` app + `pc-installd` root service ([packages/apps/PcInstaller](https://github.com/mateusseiboth/android_packages_apps_PcInstaller)), UEFI and BIOS, install, update (also from a USB drive on an installed system) and removal; GRUB's BIOS boot sector checked in QEMU, Android not yet booted |
| Desktop UI | [vendor/pc/ui](https://github.com/mateusseiboth/android_vendor_pc_ui) + `pc` branches of frameworks/base and Launcher3; runs in QEMU/KVM (screenshots below). Desktop windows by default with three-button navigation; tablet mode, the touch-first tablet UI and windows without shadows or borders (for older graphics) are options the person turns on |
| Linux terminal | **Terminal** runs Linux containers (Debian, Ubuntu, Fedora, Arch...) through the root service `pc-containerd`, with an Android shell; Linux apps open as windows through PcWayland with every host device by default (GPUs, USB, serial ports, game controllers, cameras, each sound device); a Linux App Store with Flathub, package updates and systemd as options, see [Linux terminal](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Linux-Terminal) |
| ARM apps | arm64 through libndk_translation (Berberis), 32-bit ARM through Intel Houdini 14, both from a local-only vendor folder |
| Google services | microG in every image; Google Play services, the Play Store and Google's apps as the `google-apps` add-on (installer, first-run setup or System updates), made from a Googlebook image's files, which are not in the public tree. The add-on also declares the Googlebook features its apps check, such as Recorder's (`editions/pc-google-apps.xml`) |
| Browser | Chromium "Android Desktop" (Google's snapshot builds, fetched by the builder, signed with our key); Jelly when the fetch or the key is missing |
| Screen reader and voice | BackTalk (`fyi.quin.backtalk`) and eSpeak NG (`com.reecedunn.espeak`), fetched by the builder; with the Google apps add-on, TalkBack and Google's voice in their place |
| Remote desktop | CapivaRDP ([rdp-client-android](https://github.com/mateusseiboth/rdp-client-android), `br.com.capivapp.rdpclient`), the owner's signed APK from the local `vendor/capivapp` (never pushed), in the official images; builds without it lack the app |
| Surface | linux-surface kernel patches, touch screen and pen (iptsd), sensors, Type Cover keyboard, Pro 7 microphones |
| Updates | **System updates** applies one-file updates and patches to an installed system ([docs/UPDATES.md](docs/UPDATES.md)) |
| Firmware updates | fwupd and the LVFS in System updates > Firmware: BIOS, disks, docks and other devices, off by default, see [Firmware updates](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Updates-and-Firmware#firmware-updates) |
| Sound | the **Sound** panel (PcSound) from the speaker icon on the status bar: every output and microphone on its own, each app's volume and output, microphone sensitivity, and Studio mic and Bluetooth speaker mode as options, see [Sound output and app volume](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Audio-and-USB#sound-output-and-app-volume) |
| Phone | **CapivaConnect** with the CapivaConnect phone app ([elo](https://github.com/mateusseiboth/elo), 0.4.0): notifications, calls, files and clipboard, the PC's screen on the phone, the phone as touchpad and keyboard, and the phone's hotspot when the PC has no network |
| Sharing | folders over SMB (Files), servers (SMB, NFS, SFTP, FTP, WebDAV, Nextcloud) and other apps' storage in Files, host names for the local network ([Servers and other apps in Files](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing#servers-and-other-apps-in-files), [Host names](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing#host-names)), printers as AirPrint and IPP Everywhere printers, Quick Share in the microG edition, a cast receiver (DLNA and Miracast) and WireGuard VPN, see [Sharing folders on the network](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing#sharing-folders-on-the-network), [Cast receiver](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing#cast-receiver) and [WireGuard VPN](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing#wireguard-vpn) |
| Security | [App lock](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Security-and-Root#app-lock) with a password of its own, [USB protection while locked](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Security-and-Root#usb-protection-while-locked) (off by default) and [data encryption](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Security-and-Root#data-encryption) when asked at install; root can change the system through a layer kept per build in the install folder ([Root access](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Security-and-Root#root-access)) |
| Boot animation | the CapivaOS animation (`bootanimation/`), played by `pc-bootlog` with the system's name, the time and the boot stage on a top line and a progress bar (on by default); Settings > System > Use LineageOS boot animation (off by default) plays LineageOS's instead |
| Boot log | `pc-bootlog`: the live log as a terminal instead of the boot animation, off by default (Settings > System > Boot log); runs in QEMU/KVM. Logs of the last boots and kernel panics are kept in the install folder either way |
| Power | our Power HAL (`power/`): profiles, boosts and ADPF hint sessions, device power saving on battery, charge limit, turbo, idle states, power limits (PL1/PL2), fan speed (curves, modes), Lenovo power modes for IdeaPads with DYTC 4 firmware (opt-in); touchpads and wired network cards do not wake the PC; lid and power button behaviors; on laptops, a screen timeout on battery and another when plugged in (Settings.Secure `pc_screen_off_timeout_battery` and `pc_screen_off_timeout_charger`, applied by the power manager; unset follows the single screen timeout) |

## Documentation (Wiki)

Detailed documentation is organized in the [GitHub Wiki](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki):

### Getting Started

| Page | Topics |
|---|---|
| [Installation & Setup](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Installation-and-Setup) | Writing USB sticks, Ventoy, install layout, persistent live USB, first-run setup, login screen options, factory reset, Windows dual boot, trying in a VM |
| [Updates & Firmware](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Updates-and-Firmware) | OTA updates and patches, developer-signed test patches, LVFS firmware updates (`fwupd`) |

### Features & Usage

| Page | Topics |
|---|---|
| [Desktop & Customization](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Desktop-and-Customization) | Desktop UI, widgets, notification count on the dots, Single bar, display scale/font/VRR, wallpapers, app icon/name editing, Device settings, windows without shadows, Smart pointer, screen area selection, Esc key choice, Alt+F4 and keyboard shortcuts |
| [Apps, ARM & Google Services](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Apps-ARM-and-Google-Services) | microG and Google apps add-ons, WebView, Gemini/Magic Pointer, ARM apps (Berberis & Houdini 14), Mobile mode device profiles, Games & Key Mapper, Chromium, BackTalk & eSpeak NG |
| [Linux Terminal](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Linux-Terminal) | Linux containers (`pc-containerd`), PcWayland windows, Linux App Store (Flathub), host device passthrough, systemd |
| [Audio & USB](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Audio-and-USB) | Sound panel, per-app volume, bit-perfect USB DAC audio, Studio mic, Bluetooth speaker mode, USB-C/Thunderbolt/USB4, hardware audio codecs, SoundWire/SOF/AVS/HDMI/DP audio |
| [Networking & Sharing](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Networking-and-Sharing) | SMB folder sharing (`ksmbd`), servers and other apps' storage in Files, host names, system-wide ad blocking, WireGuard VPN, DLNA/Miracast Cast receiver |
| [Security & Root](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Security-and-Root) | UEFI Secure Boot (shim/MOK), data encryption, USB protection while locked, App lock, Root access & KernelSU |

### Hardware & Compatibility

| Page | Topics |
|---|---|
| [Hardware: Graphics & Video](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Hardware-Graphics-and-Video) | Vulkan/OpenGL ES, NVIDIA/NVK, Intel Gen7 `hasvk`, ANGLE fallback, hybrid/discrete GPUs, software graphics, VA-API Codec2, multi-display (Multiple screens, Meta+P, color depth, DDC/CI brightness), CPU requirements & microcode |
| [Hardware: Connectivity & Cameras](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Hardware-Connectivity-and-Cameras) | Wi-Fi, Broadcom `wl`/`b43` firmware, Bluetooth & firmware downloads, LTE/GNSS modems, USB webcams, Intel IPU3/IPU6 and MacBook FaceTime HD cameras |
| [Hardware: Input, Sensors & Devices](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Hardware-Input-Sensors-and-Devices) | IIO sensors, SD/eMMC storage and optical drives (data discs, audio CDs), keyboards & backlight, touchpads (semi-MT ALPS too) & tablet mode, game controllers & Xbox Wireless Adapters, wake-ups, device-specific hardware notes |
| [Surface Devices](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Surface-Devices) | `linux-surface` patches, Surface Pro/Book/Laptop/Go quirks, `iptsd` touch & pen, Type Cover |
| [Tested Devices](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Tested-Devices) | Community-tested laptops, tablets, 2-in-1s, virtual machines, and desktop motherboards, CPUs and GPUs |

### System, Troubleshooting & Developer Guide

| Page | Topics |
|---|---|
| [Power, Battery & Kernel Tuning](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Power-Battery-and-Kernel-Tuning) | Battery health HAL, Power HAL profiles/boosts/cooling/fan curves, adaptive charging, zram/mmd, BORE, MGLRU, `amd-pstate` and sysctls |
| [Boot, Logs & Debugging](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Boot-Logs-and-Debugging) | Boot animation with boot progress, live `pc-bootlog`, boot/panic log collection, live USB log capture, `adb` over network, wakeup reasons and `pm_trace` sleep debugging |
| [Sources & Projects](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Sources-and-Projects) | `local_manifest.xml`, patches, all system apps, forks, repository directory tree, unit tests and To do list |
| [Building from Source](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Building-from-Source) | Full build chain, kernel-only builds, Mesa host tools, Secure Boot key generation, Waydroid images |

## Screenshots

Taken in QEMU/KVM at 1920x1080: the boot log, panic and first boot from the live ISO; the desktop, app list and login
screen from a system installed and updated to 20261203-1052, in Brazilian Portuguese.

![Boot log with the live logcat.](docs/screenshots/01-bootlog.png)

Boot log with the live logcat.

![The kernel panic screen.](docs/screenshots/kernel-panic.png)

The kernel panic screen (a panic asked for with SysRq).

![First boot.](docs/screenshots/02-setup-wizard.png)

First boot.

![Desktop.](docs/screenshots/03-desktop.png)

The desktop.

![App list.](docs/screenshots/04-apps.png)

The app list, from the search button of the task bar.

![Login screen of an installed system.](docs/screenshots/08-login.png)

Login screen of an installed system, from the second boot on.

## Building from source

Sync LineageOS 24.0 with [`local_manifest.xml`](local_manifest.xml) and apply the out-of-fork patches:

```sh
repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs
mkdir -p .repo/local_manifests
curl -o .repo/local_manifests/pc.xml https://raw.githubusercontent.com/mateusseiboth/android_device_pc_x86_64/lineage-24.0/local_manifest.xml
repo sync
device/pc/pc_x86_64/patches/apply.sh
```

Then prepare the Secure Boot keys, shim, Mesa host tools, firmware, kernel and ISO (`build_iso.py` needs GRUB's
`x86_64-efi`, `i386-efi` and `i386-pc` modules: `grub2-efi-x64-modules`, `grub2-efi-ia32-modules`, `grub2-pc-modules`
on Fedora):

```sh
device/pc/pc_x86_64/secureboot/make_keys.sh
device/pc/pc_x86_64/secureboot/fetch_shim.sh
device/pc/pc_x86_64/kernel/stage_firmware.sh
device/pc/pc_x86_64/kernel/build_kernel.sh
device/pc/pc_x86_64/kernel/fetch_microcode.sh
source build/envsetup.sh && lunch lineage_pc_x86_64-cp2a-userdebug && m systemimage
python3 device/pc/pc_x86_64/iso/build_iso.py out/lineage-pc.iso
```

See [Building from Source](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Building-from-Source) for
host prerequisites, Mesa host tools, `PcWayland`/`fwupd` bundles, kernel-only builds and Waydroid images, and
[Sources & Projects](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Sources-and-Projects) for all
repositories, patches, system apps and the repository tree.

## Reporting issues

- Please test on the latest build first and attach logs from **Diagnostics > Logs > Save logs**.
- [Open an issue](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/new/choose) with the **Bug report** or
  **Feature request** form; a blank issue is still possible.
- If the system does not boot, see
  [Logs and panics](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Boot-Logs-and-Debugging#logs-and-panics)
  to capture logs onto a USB stick.
- To report a new PC or update an entry, open an issue with your computer model, build version and logs (see
  [Tested Devices](https://github.com/mateusseiboth/android_device_pc_x86_64/wiki/Tested-Devices)).

## License

Apache License 2.0, see [LICENSE](LICENSE). Copyright 2026 Mateus Seiboth. Third-party code keeps its own
license (see Credits).

## Credits

- [LineageOS](https://lineageos.org) ([GitHub](https://github.com/LineageOS)): the base system and build this is part of.
- [Android Open Source Project](https://source.android.com): the platform, its APIs and build system.
- [BlissOS](https://blissos.org) ([GitHub](https://github.com/BlissOS)) and the [Android-Generic Project](https://github.com/android-generic): the approach to running Android on PCs that this project follows.
  - `camera/external_camera_config.xml` comes from BlissOS's [device/generic/common](https://github.com/BlissOS/device_generic_common).
  - The [minigbm](https://github.com/mateusseiboth/android_external_minigbm) and [aospext](https://github.com/mateusseiboth/android_glodroid_aospext) forks come from android-generic.
- [facetimehd](https://github.com/patjak/facetimehd) by Patrik Jakobsson and contributors (GPL-2.0): the FaceTime HD camera driver, built by `kernel/build_facetimehd.sh`; [facetimehd-firmware](https://github.com/patjak/facetimehd-firmware): where the offsets and checksums of Apple's firmware and sensor files in `rootdir/pc-facetimehd-firmware.sh` come from. The firmware is Apple's and is downloaded from Apple, never shipped.
- [vd55g0-linux-driver](https://github.com/STMicroelectronics/vd55g0-linux-driver) by STMicroelectronics (GPL-2.0): the VD55G0 sensor driver of the Surface Pro 9 IR camera, built by `kernel/build_vd55g0.sh` from our fork; its Surface support (ACPI, supplies, IR emitter, RAW10) is XCraftTM's patch from #228.
- [KernelSU](https://github.com/tiann/KernelSU) by weishu and contributors (GPL-2.0 for the kernel module): the KernelSU root (on by default, turned off in Settings > System > KernelSU or with the boot entry without it), built by `kernel/build_kernelsu.sh` from our fork ([mateusseiboth/KernelSU](https://github.com/mateusseiboth/KernelSU), branch `lineage-24.0`). Its manager is upstream's APK, not shipped.
- [BackTalk](https://github.com/trypsynth/backtalk) (Apache-2.0): the screen reader of the microG edition, and [eSpeak NG](https://github.com/espeak-ng/espeak-ng) (GPL-3.0) for Android: its speech engine. Both APKs are upstream's, fetched by `a11y/fetch_a11y.sh`, not changed.
- [fwupd](https://github.com/fwupd/fwupd) by Richard Hughes and contributors (LGPL-2.1-or-later): the firmware updates daemon, its plugins and its Android binder build, used from our fork [mateusseiboth/fwupd](https://github.com/mateusseiboth/fwupd) (branch `lineage-24.0`); [fwupd-efi](https://github.com/fwupd/fwupd-efi) (LGPL-2.1-or-later): the UEFI capsule loader, from our fork [mateusseiboth/fwupd-efi](https://github.com/mateusseiboth/fwupd-efi). Firmware files come from the [LVFS](https://fwupd.org), downloaded on request, never shipped.
- [Android-x86](https://www.android-x86.org): the original Android-on-PC work, including installing into a folder and booting through GRUB.
- [GloDroid](https://github.com/GloDroid): aospext (Mesa built inside the Android build) and minigbm's gbm_mesa backend.
- [ksmbd-tools](https://github.com/cifsd-team/ksmbd-tools) by Namjae Jeon and contributors (GPL-2.0): the user space of the kernel's SMB server behind Files' folder sharing, from our fork; [GLib](https://gitlab.gnome.org/GNOME/glib) (LGPL-2.1-or-later), with [gvdb](https://gitlab.gnome.org/GNOME/gvdb) and [proxy-libintl](https://github.com/frida/proxy-libintl), which it needs.
- The [Android Virtualization Framework](https://source.android.com/docs/core/virtualization) and [crosvm](https://crosvm.dev): the Linux terminal and its VM.
- AOSP Cuttlefish: `audio/primary_audio_policy_configuration.xml` comes from [device/google/cuttlefish](https://android.googlesource.com/device/google/cuttlefish).
- [shim](https://github.com/rhboot/shim): the first-stage loader signed by Microsoft and its MokManager; the ISO and installs use [Fedora](https://src.fedoraproject.org/rpms/shim)'s signed `shim-x64` build as distributions do. Its SBAT format and revocation levels define our GRUB's `.sbat`.
- [GRUB](https://www.gnu.org/software/grub/): the boot loader on the ISO and on installs (Fedora's grub2 build).
- [sbsigntools](https://git.kernel.org/pub/scm/linux/kernel/git/jejb/sbsigntools.git): `sbsign` and `sbverify` sign and check GRUB and the kernel.
- [mokutil](https://github.com/lcp/mokutil): the reference for queuing a key (MokNew/MokAuth) that pc-installd follows.
- [GNU xorriso](https://www.gnu.org/software/xorriso/), [mtools](https://www.gnu.org/software/mtools/) and [OpenSSL](https://www.openssl.org): the hybrid ISO, its EFI partition and the key pair.
- [EDK II](https://github.com/tianocore/edk2) (OVMF) and [QEMU](https://www.qemu.org): the Secure Boot test.
- [libmbim](https://gitlab.freedesktop.org/mobile-broadband/libmbim), [libqmi](https://gitlab.freedesktop.org/mobile-broadband/libqmi) and [ModemManager](https://www.freedesktop.org/wiki/Software/ModemManager/): read for the MBIM and QMI message layouts (the UUID of the QMI service, the LOC service's messages) that `modem/` implements with its own code; nothing is copied from them.
- The boot log comes from Mateus Seiboth's (me) projector boot log, [hy300-rk3566/android/bootlog](https://github.com/mateusseiboth/hy300-rk3566/tree/main/android/bootlog): its log model, stages and look, ported here to its native version.
  - Logo: capybara artwork by Mateus Seiboth (me).
  - `bootlog/font/` holds glyph strips rasterized from AOSP's DroidSansMono (`frameworks/base/data/fonts`, Apache License 2.0, `bootlog/font/NOTICE`).
- [linux-surface](https://github.com/linux-surface/linux-surface): the Microsoft Surface kernel patches (touch screens, Wi-Fi quirks, Surface Aggregator and more), applied from our fork [mateusseiboth/linux-surface](https://github.com/mateusseiboth/linux-surface).
  - [iptsd](https://github.com/linux-surface/iptsd): the touch screen and pen daemon (all its touch processing), built for Android from our fork [mateusseiboth/iptsd](https://github.com/mateusseiboth/iptsd), whose port is by Mateus Seiboth (me).
- [broadcom-wl-linux-mainline](https://github.com/joanbm/broadcom-wl-linux-mainline) by joanbm: the patches that keep Broadcom's `wl` (broadcom-sta, 6.30.223.271) building on current kernels, used from our fork [mateusseiboth/broadcom-wl-linux-mainline](https://github.com/mateusseiboth/broadcom-wl-linux-mainline) (the PCI ids and `wlan0`). The driver and its binary are Broadcom's, under Broadcom's license.
- [SamsungGalaxyBook12](https://github.com/Teetoow/SamsungGalaxyBook12) by Teetoow (Aurelien Croc, AP2C, GPL-2.0): the OLED brightness tool and the ALC298 amplifier sequence of the Samsung Galaxy Book 12, used from our fork [mateusseiboth/SamsungGalaxyBook12](https://github.com/mateusseiboth/SamsungGalaxyBook12) (the brightness tool, built for Android) and ported to a kernel fixup (`kernel/patches/0026`); the sequence was worked out in [Launchpad bug 1851518](https://bugs.launchpad.net/ubuntu/+source/alsa-driver/+bug/1851518).
- [macbook12-audio-driver](https://github.com/leifliddy/macbook12-audio-driver) by Leif Liddy and contributors (GPL-2.0-or-later), built on davidjo's [snd_hda_macbookpro](https://github.com/davidjo/snd_hda_macbookpro), with the headset block after Igor Chicherin's [mbp11-3-sound](https://github.com/IgorChicherin/mbp11-3-sound): the CS4208 driver of the 12-inch MacBook's speakers and headset, ported from our fork [mateusseiboth/macbook12-audio-driver](https://github.com/mateusseiboth/macbook12-audio-driver) (branch `lineage-pc`) to a kernel patch (`kernel/patches/0120`).
- [xone](https://github.com/dlundqvist/xone) by Daniel Lundqvist, Gabriel Aguiar, Tomasz Pakuła and contributors, the maintained fork of [medusalix/xone](https://github.com/medusalix/xone) by Severin von Wnuck-Lipinski (GPL-2.0): the driver of the Xbox Wireless Adapters and their controllers, built by `kernel/build_xone.sh` from our fork [mateusseiboth/xone](https://github.com/mateusseiboth/xone); its `install/firmware.sh` is where the firmware cabinets and their checksums come from.
- [MT7630E](https://github.com/neurobin/MT7630E) by Md Jahidul Hamid (neurobin) and contributors, with MediaTek's Bluetooth firmware loader by Hugo Lee (MediaTek, GPL-2.0-or-later): the protocol behind `btmt7630e`, our rewrite for the current kernel that starts the MediaTek MT7630E's Bluetooth (`kernel/patches/0138`, `kernel/patches-on-surface/0014`).
- [libmspack](https://github.com/kyz/libmspack) by Stuart Caie (LGPL-2.1): the CAB decompressor behind `pc-cabextract`, built from our fork [mateusseiboth/libmspack](https://github.com/mateusseiboth/libmspack).
- [Arm-NativeBridge](https://github.com/SGNight/Arm-NativeBridge) by SGNight: the Intel Houdini 14 files for 32-bit ARM apps (from supremegamers' `vendor_intel_proprietary_houdini`). Houdini is Intel's proprietary binary, kept out of git.
- [WireGuard](https://www.wireguard.com) by Jason A. Donenfeld and contributors: [wireguard-tools](https://git.zx2c4.com/wireguard-tools/) (GPL-2.0), the `wg` tool, and [wireguard-android](https://git.zx2c4.com/wireguard-android/) (Apache-2.0), its wg-quick parser and key classes, from our forks [mateusseiboth/wireguard-tools](https://github.com/mateusseiboth/wireguard-tools) and [mateusseiboth/wireguard-android](https://github.com/mateusseiboth/wireguard-android).
- [Nearby](https://github.com/google/nearby) (Google, Apache-2.0): the Quick Share wire format protos PcQuickShare speaks, built from our fork [mateusseiboth/nearby](https://github.com/mateusseiboth/nearby) (branch `pc` adds only an `Android.bp`).
- [Tesseract](https://github.com/tesseract-ocr/tesseract) (Apache-2.0) and [Leptonica](https://github.com/DanBloomberg/leptonica) (BSD-2-Clause): the offline text recognition of the Viewer's Select text, built from our forks at `external/tesseract` and `external/leptonica`; the language files are [tessdata_fast](https://github.com/tesseract-ocr/tessdata_fast) (Apache-2.0), downloaded on request, never shipped.
- [Mesa](https://mesa3d.org), [minigbm](https://chromium.googlesource.com/chromiumos/platform/minigbm) (ChromiumOS), [drm_hwcomposer](https://gitlab.freedesktop.org/drm/hwcomposer), [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware), the [Linux kernel](https://kernel.org) and [Fedora](https://fedoraproject.org)'s kernel configuration, used as the base of `kernel/fedora-7.2.config`.

Thanks to everyone behind these projects. Files taken from them keep their original licenses and copyright notices.
