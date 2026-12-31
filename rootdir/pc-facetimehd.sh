#!/system/bin/sh
# The FaceTime HD camera of MacBooks (Broadcom 1570, PCI 14e4:1570), once its firmware is in place (init.pc.rc, post-fs,
# in the background, and again when pc-facetimehd-firmware.sh stored the download: sys.pc.fw.facetimehd.ready). It runs
# in the vendor pc_firmware domain (sepolicy/vendor/pc_firmware.te); only init may mount on vendor files, so init binds
# the folder (vendor.pc.bind.fw_facetimehd, pc-platform.rc) and this waits for it. The driver (facetimehd, out of tree) asks
# the kernel for facetimehd/firmware.bin and the sensors' facetimehd/NNNN_01XX.dat files, and the kernel only looks in
# /vendor/firmware, which is read-only. Apple's files are not ours to ship: they sit in /metadata/pc-firmware/facetimehd
# (the install folder, kept by updates) and that folder is bound over the empty /vendor/firmware/facetimehd. The module is
# kept out of ueventd (kernel/modules.blocklist): its probe fails without the firmware and takes seconds with it.
# Does nothing on a PC without this camera.
log() { echo "pc-facetimehd: $*" > /dev/kmsg; }

modules=/vendor/lib/modules
store=/metadata/pc-firmware/facetimehd
target=/vendor/firmware/facetimehd

has_camera() {
    for dev in /sys/bus/pci/devices/*; do
        [ "$(cat "$dev/vendor" 2>/dev/null)" = 0x14e4 ] && [ "$(cat "$dev/device" 2>/dev/null)" = 0x1570 ] && return 0
    done
    return 1
}

# /proc/mounts names the mount point by its real path (/vendor is a link to /system/vendor here).
is_bound() { grep -qF " $(readlink -f "$target") " /proc/mounts; }

# vendor.pc.facetimehd.state is what Diagnostics' camera page shows: unset on a PC without this camera.
has_camera || exit 0
if [ ! -f "$store/firmware.bin" ]; then
    setprop vendor.pc.facetimehd.state missing
    log "the camera needs Apple's firmware, which is not on this PC yet"
    exit 0
fi
setprop vendor.pc.facetimehd.state installed
if ! is_bound; then
    setprop vendor.pc.bind.fw_facetimehd 1
    for _ in $(seq 120); do
        is_bound && break
        sleep 0.5
    done
    is_bound || { log "init did not bind $store"; exit 1; }
fi
/system/bin/modprobe -d $modules facetimehd || { log "cannot load facetimehd"; exit 1; }
# A start-up that failed before the firmware arrived left the camera without a driver: bind it again.
for dev in /sys/bus/pci/devices/*; do
    [ "$(cat "$dev/vendor" 2>/dev/null)" = 0x14e4 ] && [ "$(cat "$dev/device" 2>/dev/null)" = 0x1570 ] || continue
    [ -e "$dev/driver" ] || echo "${dev##*/}" > /sys/bus/pci/drivers/facetimehd/bind
done
log "camera started"
