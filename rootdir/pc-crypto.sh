#!/system/bin/sh
# Decides whether /data is encrypted (file-based encryption, FBE) on this boot (init.pc.rc, on fs, before vold and the
# framework). The answer goes to vendor.pc.crypto.state (encrypted or unsupported) and vendor.pc.crypto.type (file or none),
# which init.pc.rc copies to ro.crypto.state and ro.crypto.type; vold's fscrypt setup and the framework follow those.
#
# Encryption is off unless the person asked for it. The installer's "Encrypt data" switch writes an empty file,
# pc-encrypt, in the install folder's metadata/ (pc-init mounts that folder as /metadata); the file is the opt-in.
#
# FBE cannot be turned on over files that already exist: vold gives /data/data, /data/misc and the other directories
# their encryption policies, and the kernel refuses a policy on a directory that is not empty (init then reboots, boot after
# boot). So the choice is made by what /data holds and by the marker:
#   encrypted before        /data/unencrypted exists (init's installkey made it): stays on, with or without the marker.
#   used without encryption /data/misc exists: stays off, nothing is lost (the marker cannot change data that exists).
#   new, with the marker    on, when the file system can hold encrypted files.
#   new, without the marker off (the default).
# A file system can hold encrypted files when it is ext4 with the "encrypt" feature (the installer's data.img has it,
# which alone encrypts nothing) or f2fs with it. tmpfs (the live ISO), NTFS, FAT and the rest cannot.

log() { echo "pc-crypto: $*" > /dev/kmsg; }

decide() {
    setprop vendor.pc.crypto.state "$1"
    setprop vendor.pc.crypto.type "$2"
    log "$3"
    exit 0
}

while read -r source point type rest; do
    [ "$point" = /data ] && { data_source=$source; data_type=$type; }
done < /proc/mounts
data_device=/dev/block/${data_source##*/}

has_feature() {
    case "$data_type" in
        # s_feature_incompat of the ext4 superblock (1024 + 0x60), bit EXT4_FEATURE_INCOMPAT_ENCRYPT (0x10000). Read
        # with od: this script's domain is a vendor one, which may not run /system/bin/tune2fs.
        ext4) incompat=$(od -A n -t x4 -j 1120 -N 4 "$data_device" 2>/dev/null | tr -d ' ')
            [ -n "$incompat" ] && [ $((0x$incompat & 0x10000)) -ne 0 ] ;;
        f2fs) grep -qw encrypt "/sys/fs/f2fs/${data_source##*/}/features" 2>/dev/null ;;
        *) return 1 ;;
    esac
}

[ -d /data/unencrypted ] && decide encrypted file "/data is encrypted"
[ -e /data/misc ] && decide unsupported none "/data was made without encryption and keeps its files in the clear"
[ -e /metadata/pc-encrypt ] || decide unsupported none "new /data without the encryption marker: its files stay in the clear"
has_feature || decide unsupported none "/data ($data_type) cannot hold encrypted files"
decide encrypted file "new /data on $data_type: its files are encrypted"
