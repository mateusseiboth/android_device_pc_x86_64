#!/system/bin/sh
# Audio policy of the PCs whose speakers take one sample rate only (init.pc.rc, post-fs, before audioserver and the
# audio HAL start). The default policy offers 44.1 and 48 kHz on the speaker and the headphones, and AudioFlinger
# opens the card at 48 kHz. The speaker amplifier of the 12-inch MacBook (MacBook9,1 and MacBook10,1, behind the
# CS4208, kernel/patches/0120) plays at 44.1 kHz only: the kernel refuses 48 kHz there, the HAL failed with "cannot
# set hw params" and the speakers stayed silent (#678); 48 kHz forced through gives spurious tones. On those models
# the copy that lists 44.1 kHz alone is bound over the default file, and AudioFlinger resamples. Only the DMI names
# below: on any other PC the default is right.
log() { echo "pc-audio-policy: $*" > /dev/kmsg; }

POLICY=/vendor/etc/primary_audio_policy_configuration.xml

is_speaker_44k1_only() {
    case "$(cat /sys/class/dmi/id/sys_vendor 2>/dev/null)" in
        Apple*) ;;
        *) return 1 ;;
    esac
    case "$(cat /sys/class/dmi/id/product_name 2>/dev/null)" in
        MacBook9,1|MacBook10,1) return 0 ;;
    esac
    return 1
}

is_speaker_44k1_only || exit 0
# init lays the 44.1 kHz policy over $POLICY (pc-platform.rc): only init may mount on vendor files.
setprop vendor.pc.bind.audio_policy_44k1 1 &&
    log "speakers at 44.1 kHz only ($(cat /sys/class/dmi/id/product_name))" ||
    log "could not set the 44.1 kHz audio policy"
