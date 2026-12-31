#!/system/bin/sh
# Downloads the FaceTime HD camera's firmware and sensor calibration files from Apple and installs them in
# /metadata/pc-firmware/facetimehd. Apple's files cannot be redistributed, so they are taken from Apple's own server, on the
# PC of the person who owns the Mac (pc-platform.rc: service pc-facetimehd-fw, started by Diagnostics with ctl.start).
# Installed in system_ext and run in the platform's pc_firmware_download domain (sepolicy/private/pc_firmware_download.te):
# curl is a platform program. Binding the folder and loading the driver stay with pc-facetimehd.sh, the vendor half, which
# init.pc.rc runs again once this sets sys.pc.fw.facetimehd.ready.
#
# The offsets, sizes and SHA-256 sums are those of patjak's facetimehd-firmware (GPL-2.0, facetimehd-firmware-install.sh,
# firmware 5.60.0 of macOS Sierra 10.12.6, which every FaceTime HD Mac supports). Instead of the 1.9 GB update only the
# xz chunks that hold the camera's driver (AppleCameraInterface) and helper (AppleCameraAssistant) are fetched with HTTP
# range requests, about 18 MB. Everything extracted is checked against its pinned SHA-256 before it is installed, so the
# connection does not have to be trusted for the content.
# Progress is in sys.pc.fw.facetimehd.state: downloading, installed or failed. A failure also sets
# sys.pc.fw.facetimehd.reason (network, clock, apple, damaged, tools or storage). init.pc.rc copies both to
# vendor.pc.facetimehd.state and .reason, which Diagnostics reads, and every step and the
# exact error go to logcat (logcat -s pc-facetimehd-fw). Toybox has no xz, so the chunks are unpacked by pc-xzcat (xzcat/).
URL=https://updates.cdn-apple.com/2019/cert/041-90765-20191011-837e856d-b522-4865-b64c-641048ed77c4/macOSUpdCombo10.12.6.dmg
CACERTS=/system/etc/security/cacerts

DRV_RANGE1=699186570-703316225
DRV_TAIL1=249719
DRV_RANGE2=703316242-707986973
DRV_HEAD2=507353
DRV_HASH=e959244db1e0561f6d5590c8e5000a36816c592e2820bafe89af0bea75556aca

FW_OFFSET=81920
FW_SIZE=602903
FW_HASH=240ef2e991f1d089d8228ce11d92b66bfa4b3d7289ec4fee228b64a713024330

ASST_RANGE=430282546-439105037
ASST_SKIP=7477241
ASST_SIZE=515632
ASST_HASH=af6a9de00472657e925f546753c818f9e33636030892b14ca96a1b4817ea58c7

# name offset size sha256, in AppleCameraAssistant
SETFILES='
9112 217088 33060 4dd756fa8460d8dc3d78d0d76944b2f92275d1fe9c83181bbc8292c81c005f1a
1771 253952 19040 756c2bb7c5e55b395449e43a0be1cb7c40c37dfc6c2b5abfaffb8ae70ff0fc4b
1871 274432 19040 bf36fbde0668ab7e44368b584f9fa64b5945b01003d04c6e3c6f22c0be0fd5f3
1874 294912 19040 ffde89e7819ac16a9eb1c8f0bc6dba0e980b508b2022507679d901c190f7cef8
1222 315392 20076 04a6aa0d67c0353505a56187c573b27dfdef703dfb4b98329b1ee74f59e4ba7e
8221 335872 30240 2e041686cf2484345b08b18207266abe725f41f8869e04d427aa092071d9edde
1571 368640 18652 0f73f550b65121115fe0b999f016fb3be3d109057597863df9fe01fd4678c300
1575 389120 18652 31068eab65ba25a480fd4d0463e86f8e2807828a2e251a20b6f107499e0f7936
1674 409600 18044 32377ac603d764f33f1466b5e4a7e3e08780d7becc50ad5b00292e29e2dd0374
1675 430080 18044 b7a38aef2755721bb28c92d84a15654b17e9fb3b0a0f088a384a981fc8fe16d6
1671 450560 18044 0b90133936bf0bbcdde4b85df8d3fc18722b58d2f8a1afc2564c6c242b6c57fa
'

store=/metadata/pc-firmware/facetimehd
XZCAT=/system_ext/bin/pc-xzcat
TAG=pc-facetimehd-fw
work=
# Not named log: that would hide the log command (/system/bin/log) this calls.
note() { log -t "$TAG" "$*" 2> /dev/null; echo "$TAG: $*" > /dev/kmsg 2> /dev/null; }
state() { setprop sys.pc.fw.facetimehd.state "$1"; }
# pc-facetimehd.sh (the vendor half) binds the folder and starts the camera, run by init.pc.rc on this property.
ready() { setprop sys.pc.fw.facetimehd.ready "$(cut -d' ' -f1 /proc/uptime)"; exit 0; }
# fail REASON MESSAGE: REASON is the short code Diagnostics turns into a sentence, MESSAGE is for the log.
fail() {
    note "failed ($1): $2"
    setprop sys.pc.fw.facetimehd.reason "$1"
    state failed
    cd /
    rm -rf "$work"
    exit 1
}

# Bytes [offset, offset + size) of a file. Head and tail both read all their input, so no pipe breaks early.
slice() { head -c "$(($2 + $3))" "$1" | tail -c "$3"; }

check() {
    [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ] || fail damaged "$1 is not the file Apple published (checksum)"
    note "$1 checked"
}

# What a curl exit code means for the person: a wrong clock (certificates), Apple's side, or no network.
curl_reason() {
    case $1 in
        60 | 58 | 59 | 77 | 83 | 91) echo clock ;;
        22) echo apple ;;
        *) echo network ;;
    esac
}

# One pbzx chunk (a complete xz stream) of the update, decompressed into the file $2.
fetch_chunk() {
    note "downloading bytes $1 from Apple"
    curl -sSL --capath "$CACERTS" --connect-timeout 20 --max-time 900 --retry 3 --retry-all-errors --retry-delay 3 \
        -f -r "$1" -o "$work/raw.xz" "$URL" 2> "$work/curl.err"
    code=$?
    [ "$code" -eq 0 ] || fail "$(curl_reason $code)" "curl exit $code for bytes $1: $(cat "$work/curl.err") (date: $(date))"
    note "got $(wc -c < "$work/raw.xz") bytes, unpacking"
    "$XZCAT" < "$work/raw.xz" > "$2" 2> "$work/xz.err" || fail damaged "pc-xzcat: $(cat "$work/xz.err")"
    rm -f "$work/raw.xz"
}

for tool in curl "$XZCAT" sha256sum gzip head tail mktemp cut wc; do
    command -v "$tool" > /dev/null 2>&1 || fail tools "$tool is missing from this system"
done

[ -f "$store/firmware.bin" ] && [ -f "$store/1675_01XX.dat" ] && { note "already installed"; state installed; ready; }

setprop sys.pc.fw.facetimehd.reason ""
state downloading
note "started (date: $(date))"
work=$(mktemp -d /data/misc/pc-firmware/facetimehd.XXXXXX) || fail storage "cannot make a work folder in /data/misc/pc-firmware"
cd "$work" || fail storage "cannot enter $work"
# sh's here-documents go to $TMPDIR, by default /data/local/tmp, which this domain may not write.
export TMPDIR="$work"

fetch_chunk $DRV_RANGE1 chunk1
fetch_chunk $DRV_RANGE2 chunk2
tail -c $DRV_TAIL1 chunk1 > driver
head -c $DRV_HEAD2 chunk2 >> driver
rm -f chunk1 chunk2
check driver $DRV_HASH
slice driver $FW_OFFSET $FW_SIZE | gzip -dc > firmware.bin 2> /dev/null
rm -f driver
check firmware.bin $FW_HASH

fetch_chunk $ASST_RANGE chunk
slice chunk $ASST_SKIP $ASST_SIZE > assistant
rm -f chunk
check assistant $ASST_HASH
# A here-document, not a pipe: a failed check has to end this script, not a subshell. sh writes it to a file in
# $TMPDIR, the work folder (see above).
while read -r name offset size hash; do
    [ -n "$name" ] || continue
    slice assistant "$offset" "$size" > "${name}_01XX.dat"
    check "${name}_01XX.dat" "$hash"
done <<ENDSETFILES
$SETFILES
ENDSETFILES
[ -f 1675_01XX.dat ] || fail damaged "the sensor files were not extracted"
rm -f assistant

# The files go in together, firmware last: pc-facetimehd.sh starts the camera when firmware.bin is there.
mkdir -p "$store" || fail storage "cannot write /metadata"
for file in *_01XX.dat firmware.bin; do
    cp "$file" "$store/$file.tmp" && mv "$store/$file.tmp" "$store/$file" || fail storage "cannot write $store/$file"
done
chmod 0644 "$store"/*
cd /
rm -rf "$work"
note "firmware installed"
state installed
ready
