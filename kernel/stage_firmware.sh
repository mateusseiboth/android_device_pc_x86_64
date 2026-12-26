#!/bin/bash
# Copy a linux-firmware tree into the source tree (Soong refuses PRODUCT_COPY_FILES from outside it).
#   device/pc/pc_x86_64/kernel/stage_firmware.sh [SRC]   (default SRC: the build host's /lib/firmware)
# Output: vendor/pc/firmware (local, not in git), the default PC_FIRMWARE_DIR of device.mk, with an Android.bp
# that installs its symlinks as symlinks.
set -euo pipefail
TOP=$(cd "$(dirname "$0")/../../../.." && pwd)
SRC=${1:-/lib/firmware}
OUT=$TOP/vendor/pc/firmware
mkdir -p "$OUT"
# *.rpmmoved: folders rpm set aside on Fedora when linux-firmware turned them into symlinks; nothing loads them.
rsync -a --delete --delete-excluded --exclude='*.rpmmoved' "$SRC"/ "$OUT"/
# b43's own firmware (b43/, extracted from Broadcom's driver with b43-fwcutter) is not redistributable and no
# distribution ships it. The open firmware (OpenFWWF, GPL) sits in b43-open/: b43 asks for b43/ by default,
# so it gets a copy of the open files there, unless the source has a real b43/.
if [[ -d $OUT/b43-open && ! -d $OUT/b43 ]]; then
    cp -a "$OUT/b43-open" "$OUT/b43"
fi
# An x86 board's Broadcom NVRAM is named after its DMI vendor and product, which usually have spaces
# ("brcmfmac4356-pcie.Xiaomi Inc-Mipad2.txt"), and a name with a space cannot go into the image (device.mk leaves
# such files out). brcmfmac asks for them with an underscore for each space (kernel/patches/0063), so they are
# renamed that way here: the Mi Pad 2's BCM4356 stopped answering without its NVRAM (#579). The links with spaces
# are ARM boards' and stay out, as the other links with a comma.
while IFS= read -r -d '' nvram; do
    name=${nvram##*/}
    mv -f "$nvram" "${nvram%/*}/${name// /_}"
done < <(find "$OUT/brcm" -maxdepth 1 -type f -name '* *' -print0)

# linux-firmware's symlinks: one install_symlink module each, all required by pc_firmware_links (device.mk).
# PRODUCT_COPY_FILES copied the file a link points to, and turned a link to a folder into an empty file
# (nvidia/ga106/gsp -> ../ga102/gsp: no GSP firmware for an RTX 3060, #257). Left out: dangling links, and
# names with a comma (Make splits a path there; only ARM boards' brcm NVRAM files, "vendor,board").
module_name() { printf 'pc_fw_%s' "${1//[^A-Za-z0-9_]/_}"; }
mapfile -t LINKS < <(cd "$OUT" && find . -type l ! -xtype l -printf '%P\n' | grep -v '[:, ]' | LC_ALL=C sort)
DUPLICATES=$(for link in "${LINKS[@]}"; do module_name "$link"; echo; done | sort | uniq -d)
if [[ -n $DUPLICATES ]]; then
    echo "stage_firmware: symlinks that get the same module name: $DUPLICATES" >&2
    exit 1
fi
{
    echo "// Written by device/pc/pc_x86_64/kernel/stage_firmware.sh: the symlinks of this linux-firmware tree."
    for link in "${LINKS[@]}"; do
        printf '\ninstall_symlink {\n    name: "%s",\n    vendor: true,\n' "$(module_name "$link")"
        printf '    installed_location: "firmware/%s",\n    symlink_target: "%s",\n}\n' "$link" "$(readlink "$OUT/$link")"
    done
    printf '\nphony {\n    name: "pc_firmware_links",\n    required: [\n'
    for link in "${LINKS[@]}"; do
        printf '        "%s",\n' "$(module_name "$link")"
    done
    printf '    ],\n}\n'
} > "$OUT/Android.bp"
echo "firmware: $(find "$OUT" -type f -not -path "$OUT/Android.bp" | wc -l) files and ${#LINKS[@]} symlinks from $SRC"
