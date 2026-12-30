#!/system/bin/sh
# NVIDIA reclocking with nouveau, an opt-in: Settings > System > Graphics (persist.sys.pc.gpu.reclock), init.pc.rc.
# nouveau leaves an NVIDIA card at the clocks its firmware started it with, often a third of what the card can do.
# On the cards whose clocks nouveau can change itself (Kepler, GTX 600 and 700, Fermi, GeForce 400 and 500, and the
# GeForce GT 2xx/3xx of the Tesla family) its pstate file in debugfs takes "auto", the card's fastest performance
# level, on AC and battery; nouveau's fan control follows the temperature. On Fermi only the core and shader clocks
# go up, at the voltage the card's VBIOS gives for that level; the memory clock and the PCIe link stay as the
# firmware set them (kernel patch 0124, #703). Maxwell, Pascal and Volta refuse it (their clocks need NVIDIA's
# signed power firmware, which nouveau does not have), and from Turing on the GSP firmware sets the clocks itself.
# Off, a card this script raised goes back to its slowest level; a card it never touched is left alone.
# "pc-gpu-clock.sh amd" is the other option of that page, AMD graphics at full speed (amd_clocks below).

log() { /system/bin/log -t pc-gpu-clock "$*"; }

# AMD graphics at full speed, an opt-in (persist.sys.pc.gpu.amd_high_clocks, #724): amdgpu's
# power_dpm_force_performance_level takes "high", the card's highest core and memory clocks, or "auto", the driver's
# own choice. Each card amdgpu drives (a Radeon card or a Ryzen's graphics); the connectors (card0-DP-1) have no
# driver link. Off, only a card at "high" goes back to "auto": a level set some other way stays as it is.
amd_clocks() {
    high=$(getprop persist.sys.pc.gpu.amd_high_clocks)
    for dev in /sys/class/drm/card[0-9]*/device; do
        [ "$(basename "$(readlink "$dev/driver")")" = amdgpu ] || continue
        file=$dev/power_dpm_force_performance_level
        [ -e "$file" ] || continue
        gpu=$(basename "$(readlink -f "$dev")")
        current=$(cat "$file")
        want=high
        [ "$high" = true ] || want=auto
        [ "$current" = "$want" ] && continue
        [ "$want" = auto ] && [ "$current" != high ] && continue
        if echo "$want" > "$file" 2>/dev/null; then
            log "$gpu: $want"
        else
            log "$gpu: amdgpu did not take $want"
        fi
    done
}

if [ "$1" = amd ]; then
    amd_clocks
    exit 0
fi

debugfs=/sys/kernel/debug
[ -d $debugfs/dri ] || mount -t debugfs debugfs $debugfs 2>/dev/null

reclock=$(getprop persist.sys.pc.gpu.reclock)

# The slowest level nouveau lists ("07: core 405 MHz memory 648 MHz"): the first line with an id.
slowest_level() {
    sed -n 's/^\([0-9a-f][0-9a-f]\):.*/\1/p' "$1" | head -n 1
}

# 1 when a level was picked for the card (an "AC" or "DC" mark on a line): nouveau marks none until someone does.
has_chosen_level() {
    grep -qE ' [AD]C( |$)' "$1"
}

# Each GPU once: dri/<PCI address> is the device's own folder, dri/0 and dri/128 are links to it. Only nouveau
# makes a pstate file.
for pstate in $debugfs/dri/0000:*/pstate; do
    [ -e "$pstate" ] || continue
    gpu=${pstate%/pstate}; gpu=${gpu##*/}
    if [ "$reclock" = true ]; then
        level=auto
    else
        has_chosen_level "$pstate" || continue
        level=$(slowest_level "$pstate")
        [ -n "$level" ] || continue
    fi
    if echo "$level" > "$pstate" 2>/dev/null; then
        log "$gpu: $level: $(grep -v '^[0-9a-f][0-9a-f]:' "$pstate" | tr '\n' ' ')"
    else
        log "$gpu: nouveau cannot change the clocks of this card"
    fi
done
exit 0
