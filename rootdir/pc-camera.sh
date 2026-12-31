#!/system/bin/sh
# Webcam orientation for the laptops whose panel is portrait-native (init.pc.rc, post-fs, before the camera
# HAL starts). The external camera HAL reads /vendor/etc/external_camera_config.xml and reports sensor
# orientation 0, which suits a landscape screen; on these models the camera apps turn the image 90 degrees
# the wrong way. The file with Orientation 90 is bound over the default one. Only the DMI names below: on
# any other PC the default is right.
log() { echo "pc-camera: $*" > /dev/kmsg; }

is_portrait_panel() {
    case "$(cat /sys/class/dmi/id/sys_vendor 2>/dev/null)" in
        *[Cc][Hh][Uu][Ww][Ii]*) ;;
        *) return 1 ;;
    esac
    case "$(cat /sys/class/dmi/id/product_name 2>/dev/null)" in
        *"MiniBook X"*) return 0 ;;
    esac
    return 1
}

is_portrait_panel || exit 0
# init lays the portrait panel's configuration over external_camera_config.xml (pc-platform.rc): only init may mount on
# vendor files.
setprop vendor.pc.bind.camera_portrait 1 &&
    log "webcam orientation 90 (portrait-native panel)" ||
    log "could not set the webcam orientation"
