# Waydroid Patches

Patches stored here are only applied when you run:

```sh
device/pc/pc_x86_64/patches/apply.sh --waydroid
```

Normal `lineage_pc_x86_64` builds ignore this directory, so bare-metal PC builds stay untouched.

Place project patches under `patches/waydroid/<project-path>/NNNN-description.patch`, matching the layout of `patches/`.
Typical candidates for Waydroid 1.4+ on LineageOS 24.0 come from `vendor/extra/waydroid-patches/base-patches-36/`
(for example: container-safe `system/core`, `system/bpf`, `system/netd`, `packages/modules/Connectivity`, and
`packages/apps/Launcher3` multi-window taskbar hiding).
