#!/vendor/bin/sh
# Wi-Fi Direct on an adapter without a P2P device (rtw89, ath9k and many USB dongles list only P2P-client and P2P-GO):
# the supplicant cannot make p2p-dev-wlan0 there, so it runs Wi-Fi Direct on p2p0, a second station interface on
# wlan0's radio, and turns p2p0 into the group owner or client (p2p_supplicant_p2p0_overlay.conf).
# pc-wifi-features.sh picks this at boot (vendor.pc.wifi.p2p_iface=p2p0); init.pc.rc runs this script then and at every
# supplicant start, since a driver loaded again (a USB adapter after a resume) takes p2p0 away with the radio.
# p2p0 gets the radio's permanent address with the locally administered bit set and bit 2 flipped: mac80211 refuses two
# station interfaces with the same address, and the flip keeps it apart from an address that was already local.
#   pc-wifi-p2p0.sh [SYSFS]

sysfs=${1:-/sys}
log() { echo "pc-wifi-p2p0: $*" > /dev/kmsg; }

[ -e "$sysfs/class/net/p2p0" ] && exit 0
phy=$(cat "$sysfs/class/net/wlan0/phy80211/name" 2>/dev/null)
perm=$(cat "$sysfs/class/net/wlan0/phy80211/macaddress" 2>/dev/null)
[ -n "$phy" ] && [ -n "$perm" ] || { log "no wlan0 radio"; exit 1; }
first=${perm%%:*}
addr=$(printf '%02x' $(( (16#$first | 2) ^ 4 ))):${perm#*:}
/vendor/bin/iw_vendor phy "$phy" interface add p2p0 type managed addr "$addr" || { log "cannot add p2p0 to $phy"; exit 1; }
log "p2p0 added to $phy with $addr"
