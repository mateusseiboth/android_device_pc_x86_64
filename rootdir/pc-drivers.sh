#!/system/bin/sh
# Drivers ready before the framework starts (init.pc.rc, post-fs: ueventd has loaded the drivers of
# every device the kernel found).

modules=/vendor/lib/modules

# Modules the kernel asks for by name (a filesystem, a network protocol or link type, a crypto
# algorithm, netfilter parts): the names pc-modprobe.sh loads from now on. Every other request fails
# at once, without running modprobe.
grep -E '^alias (fs-|net-pf-|rtnl-link-|crypto-|nft-|nf-|ipt_|ip6t_|xt_|tcp-|bt-proto-|snd-)' \
    $modules/modules.alias | cut -d' ' -f2 | grep -v '[*?[]' > /dev/pc-modules.byname

# The Wi-Fi module sets up its nl80211 once, when the framework starts: without cfg80211 loaded by
# then (a driver that loads late, a USB adapter plugged in later), Wi-Fi never turns on.
/system/bin/modprobe -d $modules cfg80211

# vold only mounts a filesystem /proc/filesystems lists: UDF (DVDs and most burned discs, #707) is a module, so load it
# before a disc goes in. ISO 9660 is built in.
/system/bin/modprobe -d $modules udf
# The kernel tells of a disc put in or taken out (the media change uevent vold scans on, and Files' audio CDs follow) only
# while it polls the drives, which it does not by default. Every 2 s, as systemd sets it on Linux (#707).
echo 2000 > /sys/module/block/parameters/events_dfl_poll_msecs

# A PCI device whose driver ueventd could not load while it enumerated the devices (the module failed to
# load that early, #322: a Broadcom BCM4356 with no wlan0, "LoadWithAliases was unable to load pci:...")
# stays without a driver for the whole boot, and the kernel never offers it again. Load the driver by the
# device's alias now, with the blocklist as ueventd has it. Display controllers stay out (the GPU setup
# below and the composer depend on the order they bind in), and so does any device someone pinned to a
# driver (vfio).
is_unbound_pci() {
    [ -e "$1/driver" ] && return 1
    case "$(cat "$1/class" 2>/dev/null)" in 0x03*) return 1 ;; esac
    case "$(cat "$1/driver_override" 2>/dev/null)" in "" | "(null)") return 0 ;; esac
    return 1
}
for device in /sys/bus/pci/devices/0000:*; do
    is_unbound_pci "$device" || continue
    /system/bin/modprobe -b -q -d $modules "$(cat "$device/modalias")"
done

# A platform, I2C or SPI device whose module spells its alias with "_" where the device's name has "-", or the
# reverse: AMD's ACP makes "designware-i2s" devices, and their module answers to "platform:designware_i2s". Linux's
# modprobe takes "-" and "_" in an alias as the same character, but ueventd and Android's modprobe compare them as
# written, and a Stoney Ridge Chromebook's I2S stayed without a driver and its sound card never came (#604). Such a
# device gets its module by the alias's spelling. Only aliases without wildcards are compared, as these buses' are.
literal_aliases=$(grep -E '^alias (platform|i2c|spi):[^*?[]+ ' $modules/modules.alias | cut -d' ' -f2)
for modalias in /sys/bus/platform/devices/*/modalias /sys/bus/i2c/devices/*/modalias /sys/bus/spi/devices/*/modalias; do
    [ -f "$modalias" ] && [ ! -e "${modalias%/modalias}/driver" ] || continue
    name=$(cat "$modalias" 2>/dev/null)
    case "$name" in *-* | *_*) ;; *) continue ;; esac
    for spelling in $(echo "$name" | tr - _) $(echo "$name" | tr _ -); do
        [ "$spelling" != "$name" ] && echo "$literal_aliases" | grep -qxF -- "$spelling" &&
            /system/bin/modprobe -b -q -d $modules "$spelling"
    done
done

# Drivers that load a second module by name while they probe: ueventd loads them before init gives
# the kernel its module loader back, so that request failed. Each part binds to the driver waiting
# for it, the others stay unused.
[ -d /sys/module/iwlwifi ] && /system/bin/modprobe -a -d $modules iwlmvm iwldvm iwlmld
[ -d /sys/module/brcmfmac ] && /system/bin/modprobe -a -d $modules brcmfmac-wcc brcmfmac-cyw brcmfmac-bca

# An SDIO Broadcom chip (the Bay Trail tablets' BCM43241, #288) is not a driver waiting: its firmware loads
# in the background, and when brcmfmac-wcc is missing then, the driver gives up and releases the chip
# ("brcmf_fwvid_request_module: mod=wcc: failed -2", no wlan0). Now that the part is loaded, probe again
# every SDIO function that has no driver.
if [ -d /sys/module/brcmfmac ]; then
    for function in /sys/bus/sdio/devices/*; do
        [ -e "$function" ] && [ ! -e "$function/driver" ] && echo "${function##*/}" > /sys/bus/sdio/drivers_probe
    done
fi

# Those devices again, now that their driver and the parts it loads by name are there: a driver that
# gave up in its probe (a part missing then) or arrived after the device is bound by writing the device
# to drivers_probe, as the SDIO ones above. This runs once, from init's blocking exec in post-fs, before
# anything unbinds a PCI device on purpose (the NVIDIA 3D controller below, pc-audio.sh's powered-off HDMI
# audio, #27 #53 #277): a probe pass after those would bind them again.
for device in /sys/bus/pci/devices/0000:*; do
    is_unbound_pci "$device" && echo "${device##*/}" > /sys/bus/pci/drivers_probe
done

# The BCM43602 (MacBook Pro 2013-2015) says its 2015 firmware does the WPA handshake itself, then never
# reports the link as authorized: wpa_supplicant gave up after 10 s with a wrong-password error (#100).
# brcmfmac takes feature_disable only when it loads, so it loads again without the firmware supplicant
# (0x82000, as Linux distributions do for this card). Other Broadcom cards keep it.
if grep -qs '^0x43ba$' /sys/bus/pci/drivers/brcmfmac/*/device; then
    /system/bin/modprobe -r -d $modules brcmfmac-wcc brcmfmac-cyw brcmfmac-bca brcmfmac
    /system/bin/modprobe -d $modules brcmfmac feature_disable=0x82000
    /system/bin/modprobe -a -d $modules brcmfmac-wcc brcmfmac-cyw brcmfmac-bca
fi

# A laptop's second GPU from NVIDIA, a 3D controller only (PCI class 0x0302: no outputs), draws nothing
# here, and with nouveau bound it took card0 on the starts where it probed after the integrated GPU:
# SurfaceFlinger and the composer then crashed over and over (the screen flashing, #27). Without a
# driver it has no card, and the integrated GPU is the only one. Unless Settings keeps it for Linux apps (below).
dgpu_linux=/metadata/pc-dgpu-linux
[ -e $dgpu_linux ] || for gpu in /sys/bus/pci/drivers/nouveau/0000:*; do
    [ "$(cat "$gpu/class" 2>/dev/null)" = 0x030200 ] && echo "${gpu##*/}" > /sys/bus/pci/drivers/nouveau/unbind
done

# An NVIDIA 3D controller: Settings > System > Graphics shows "Use the NVIDIA GPU in Linux apps" where there is one.
is_nvidia_3d() {
    [ "$(cat "$1/vendor" 2>/dev/null)" = 0x10de ] && [ "$(cat "$1/class" 2>/dev/null)" = 0x030200 ]
}
for gpu in /sys/bus/pci/devices/0000:*; do
    is_nvidia_3d "$gpu" && setprop vendor.pc.gpu.nvidia_3d true
done

# Use the NVIDIA GPU in Linux apps, an opt-in (Settings > System > Graphics keeps it as /metadata/pc-dgpu-linux,
# pc-gpu.rc, #730): the 3D controller keeps nouveau and stays powered, and Linux apps render on it with PRIME offload
# (DRI_PRIME=1, NVK) while Android draws on the GPU of the panel. Whichever card and render node nouveau takes (it can
# probe first and take card0 and renderD128), the composer leaves out a card without connectors, and pc-gpu-power.sh
# names the render node of the GPU with the connected panel or screen, which minigbm, Mesa, the Vulkan HAL, the codec2
# service and PcWayland follow. The card stays on at idle: the laptop draws more power and runs warmer.
keep_power_on() {
    [ -w "$1/power/control" ] && echo on > "$1/power/control"
}
# A card nouveau's first probe left without a driver gets it as #730's reporter did by hand: the bridge and both
# functions held on, then `enable`, which brings a card the PCI core powered off (D3cold) back through its ACPI power
# resource (power/control alone does not wake a card without a driver), then the bind. A card pinned to another driver
# (driver_override, vfio) is left alone. Never a PCI remove and rescan: on a powered-off card that left it unreadable
# until the next start (reads of all ones, "unknown chipset (ffffffff)").
bind_nouveau() {
    [ -e "$1/driver" ] && return 0
    [ -d /sys/bus/pci/drivers/nouveau ] || return 1
    case "$(cat "$1/driver_override" 2>/dev/null)" in "" | "(null)" | nouveau) ;; *) return 1 ;; esac
    keep_power_on "$2"
    keep_power_on "$1"
    keep_power_on "${1%.0}.1"
    echo 1 > "$1/enable"
    echo "${1##*/}" > /sys/bus/pci/drivers/nouveau/bind
}
# While nouveau drives it the card is held on: nouveau's probe turns runtime power management on (power/control auto),
# and resuming a card that runtime power management had powered off panicked the kernel on a start where the card was
# already in a bad state. Held on, it is never powered off while the system runs; system sleep still suspends it. A
# card that did not bind is powered down below, as without the option, its enable and audio function back as they were.
is_on_nouveau() {
    [ "$(basename "$(readlink -f "$1/driver")")" = nouveau ]
}
keep_dgpu_for_linux() {
    for gpu in /sys/bus/pci/devices/0000:*; do
        is_nvidia_3d "$gpu" || continue
        bridge=$(readlink -f "$gpu/..")
        audio_control=$(cat "${gpu%.0}.1/power/control" 2>/dev/null)
        enabled=$(cat "$gpu/enable" 2>/dev/null)
        bind_nouveau "$gpu" "$bridge"
        is_on_nouveau "$gpu" || {
            [ -n "$audio_control" ] && echo "$audio_control" > "${gpu%.0}.1/power/control"
            [ "$enabled" = 0 ] && echo 0 > "$gpu/enable"
            echo "pc-drivers: ${gpu##*/} is not on nouveau, not kept for Linux apps" > /dev/kmsg
            continue
        }
        keep_power_on "$gpu"
        keep_power_on "$bridge"
        echo "pc-drivers: ${gpu##*/} kept on nouveau for Linux apps" > /dev/kmsg
    done
}
[ -e $dgpu_linux ] && keep_dgpu_for_linux

# Without nouveau (unbound here, or kept off with nouveau.modeset=0) nothing powers that card down, and it
# stayed on at idle: the laptop ran hot with the fan spinning (#53). Runtime power management lets the PCI
# core turn the card off while no driver uses it, and the bridge above it with it.
for gpu in /sys/bus/pci/devices/0000:*; do
    [ "$(cat "$gpu/vendor" 2>/dev/null)" = 0x10de ] || continue
    [ "$(cat "$gpu/class" 2>/dev/null)" = 0x030200 ] || continue
    [ -e "$gpu/driver" ] && continue
    echo auto > "$gpu/power/control"
    bridge=$(readlink -f "$gpu/..")
    [ -w "$bridge/power/control" ] && echo auto > "$bridge/power/control"
done

# The system tells apps the GPU runs Vulkan. On a GPU no Mesa Vulkan driver runs (an Intel HD 3000, older
# than Mesa's Intel drivers) Chromium believed it, failed to start its GPU process on Vulkan and closed
# (#1). Without a Vulkan GPU the features go away, and apps draw with OpenGL ES. The probe finds the GPU the
# way the Vulkan HAL does, from the render nodes, and loads no Vulkan driver: one that did hung here waiting
# for the allocator service, timed out, and every Intel, NVIDIA and Venus PC lost its Vulkan features (#378).
# A timeout (124) says nothing about the GPU, so the features stay then. GraphicsEnvironment
# (frameworks/base) reads the same feature to keep ANGLE, which only runs on Vulkan, off for apps
# that ask for it (#229).
# Vulkan opt-ins (VULKAN_OPT_INS in vulkan/vulkan_gpu.h), off unless turned on: NVK for NVIDIA cards older than Turing
# (Kepler to Volta) and hasvk for Intel Gen7 (Ivy Bridge, Haswell, Bay Trail), whose 1.5 GiB Vulkan heap Unity games
# ran out of before they crashed, where crocus' OpenGL ES runs them (#664). Settings > System > Graphics keeps each
# choice in /metadata (pc-gpu.rc), read here because /data may still be encrypted, or the kernel command line turns it
# on. The probe and the Vulkan HAL read vendor.pc.gpu.<name>; off, those GPUs stay without Vulkan.
cmdline=" $(cat /proc/cmdline) "
turn_on_vulkan_opt_in() {
    case "$cmdline" in *" $2 "*) setprop "vendor.pc.gpu.$1" true && return ;; esac
    [ -e "$3" ] && setprop "vendor.pc.gpu.$1" true
}
turn_on_vulkan_opt_in nvk_older pc.nvk=older /metadata/pc-nvk-older
turn_on_vulkan_opt_in hasvk_gen7 pc.hasvk=gen7 /metadata/pc-hasvk-gen7
vulkan=$(/system/bin/timeout 10 /vendor/bin/pc-vulkan-probe)
status=$?
echo "pc-drivers: pc-vulkan-probe exit $status: $vulkan" > /dev/kmsg
# The opt-in the GPU's Vulkan depends on, on or off: Settings shows its switch (hasvk_gen7 on an Intel HD 4600).
opt_in=$(/system/bin/timeout 10 /vendor/bin/pc-vulkan-probe opt-in) && setprop vendor.pc.gpu.vulkan_opt_in "$opt_in"
case $status in
0 | 124) ;;
*)
    for feature in level version; do
        mount -o bind,ro /vendor/etc/pc-no-vulkan.xml /vendor/etc/permissions/android.hardware.vulkan.$feature.xml
    done
    ;;
esac

# OpenGL through Zink (Mesa's OpenGL on Vulkan) instead of nouveau's own OpenGL, an opt-in: Settings > System >
# Graphics keeps the choice as /metadata/pc-zink (pc-gpu.rc). Zink needs NVK, so the choice applies only when the probe
# found NVK on the GPU apps draw with (Turing to Ada, or older cards with NVK turned on for them): forced onto a card
# without NVK, Mesa would load Zink, find no Vulkan device, and nothing could draw. Mesa reads vendor.mesa.* after
# debug.mesa.* (device.mk has the false default). Blackwell gets Zink either way.
case $status:$vulkan in
0:*" vulkan.nouveau.so") [ -e /metadata/pc-zink ] && setprop vendor.mesa.nouveau.use.zink true ;;
esac

# Devices only a module creates, which no uevent asks for: /dev/uinput (Bluetooth remote controls and
# media keys) and /dev/vhost-net (networking of the Linux terminal's VMs).
/system/bin/modprobe -a -d $modules uinput vhost_net

# Lenovo IdeaPads whose firmware has DYTC version 4 (an IdeaPad 5 14ALC05, 82MF, Ryzen 5700U): ideapad_laptop refuses
# that version unless allow_v4_dytc=Y ("DYTC_VERSION 4 support may not work", "DYTC interface is not available"), and
# the PC gets no platform_profile. Settings > Battery keeps the opt-in as /metadata/pc-ideapad-dytc4 (pc-power.rc); off,
# nothing here changes. ueventd loaded the module in the coldboot with kernel/modules.options, which has no condition,
# so it loads again with the option: rmmod of it alone (and of the modules that hold it, lenovo_ymc on a Yoga), never
# modprobe -r, which would also unload its unused dependencies. This runs before the framework: nothing has its input
# device, rfkill or LEDs open yet, and the Power HAL, which then drives platform_profile with the Performance, Balanced
# and Power saver profiles (it overrides Fn+Q's mode at boot), starts later. A module that would not unload stays as
# ueventd loaded it, without the profile. Before the rfkill unblock below, so the reloaded module's radios are
# unblocked too.
is_ideapad() {
    ls -d /sys/bus/platform/devices/VPC2004:* >/dev/null 2>&1
}
reload_ideapad_with_dytc4() {
    [ -e /sys/firmware/acpi/platform_profile ] && return 0
    [ "$(cat /sys/module/ideapad_laptop/parameters/allow_v4_dytc 2>/dev/null)" = Y ] && return 0
    holders=$(ls /sys/module/ideapad_laptop/holders 2>/dev/null)
    for module in $holders ideapad_laptop; do
        [ -d "/sys/module/$module" ] && /system/bin/rmmod "$module"
    done
    /system/bin/modprobe -d $modules ideapad_laptop allow_v4_dytc=Y
    [ -n "$holders" ] && /system/bin/modprobe -a -d $modules $holders
    echo "pc-drivers: ideapad_laptop allow_v4_dytc=$(cat /sys/module/ideapad_laptop/parameters/allow_v4_dytc 2>/dev/null)" > /dev/kmsg
}
is_ideapad && [ -e /metadata/pc-ideapad-dytc4 ] && reload_ideapad_with_dytc4
# Settings > Battery shows the switch on an IdeaPad without platform_profile (and keeps it while it is on).
is_ideapad && [ ! -e /sys/firmware/acpi/platform_profile ] && setprop vendor.pc.power.ideapad_dytc4_possible true

# Android does not use rfkill for Wi-Fi: a radio another system left blocked (airplane mode, the
# laptop's Wi-Fi key) kept the Wi-Fi toggle from ever turning on, and a laptop's own switch blocks
# every radio of its kind, Bluetooth too. Unblock them all, and the default for adapters plugged in
# later (RFKILL_OP_CHANGE_ALL with type 0, every kind).
# ueventd makes /dev/rfkill a moment after rfkill registers it (cfg80211 above can be what loads
# rfkill). Written before that, the redirect left a plain file there for the whole boot and the node
# never came: on an HP ZBook the Bluetooth HAL read these bytes back, could not unblock the radio
# that btusb brings back on resume, and Bluetooth stayed off. Wait for the node, never make the file.
if [ -e /sys/class/misc/rfkill ]; then
    tries=0
    while [ ! -c /dev/rfkill ] && [ $tries -lt 30 ]; do
        sleep 0.1
        tries=$((tries + 1))
    done
fi
[ -c /dev/rfkill ] && printf '\000\000\000\000\000\003\000\000' > /dev/rfkill
for radio in /sys/class/rfkill/rfkill*; do
    echo 0 > "$radio/soft"
done
# The Wi-Fi features this PC's adapter can do: Wi-Fi Direct, Wi-Fi Aware, Passpoint (wifi/pc-wifi-features.sh).
/system/bin/sh /vendor/bin/pc-wifi-features.sh
# VMware's VMMouse (psmouse's VirtualPS/2 protocol) reports absolute positions without BTN_TOUCH,
# which Android has no class for: the pointer did nothing. Switched back to plain ImPS/2 the VMMouse
# turns off, and VMware hands over a relative mouse (its USB mouse, or the PS/2 port). Touchpads on
# real hardware use other protocols and are left alone.
for proto in /sys/bus/serio/devices/serio*/protocol; do
    [ "$(cat "$proto" 2>/dev/null)" = VirtualPS/2 ] && echo -n imps > "$proto"
done
# Laptop keys the AT keyboard sends as codes the kernel does not know (an HP's Fn brightness and microphone mute
# keys): the keys systemd's keyboard hwdb names for this machine, as udev does on Linux (keyboard/pc-keymap.c).
/vendor/bin/pc-keymap
# Hard disks on the BFQ scheduler, as Fedora does. With the kernel's default one, an OptiPlex 390 with
# Android on a hard disk waited up to 2 s for each small write while apps set up in the background,
# a binder call waited 22 s and apps stopped responding (#229). BFQ serves the app on screen first.
for queue in /sys/block/sd*/queue; do
    [ "$(cat "$queue/rotational" 2>/dev/null)" = 1 ] && echo bfq > "$queue/scheduler"
done
# Their read-ahead stays the kernel's (#229): a spinning disk that reports no optimal I/O size
# reads ahead twice its largest request (8 MB on a SATA disk, 2.5 MB on the system's loop device, which
# takes the flag of the disk under it). Measured in a VM on a disk limited to 150 IOPS and 120 MB/s, with
# direct I/O on loop0: a cold Settings start after dropping the page cache took 1.0-1.4 s and read 30 MB
# with those values, 1.1-1.3 s and 28 MB with 512 KB, 1.2-2.0 s and 27 MB with 128 KB. A smaller value
# saves little reading and costs time, so nothing is written here.
exit 0
