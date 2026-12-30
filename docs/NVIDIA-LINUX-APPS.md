# The NVIDIA GPU in Linux apps

**Settings > System > Graphics > Use the NVIDIA GPU in Linux apps** (off by default, #730). For hybrid laptops whose
NVIDIA GPU is a *3D controller* (PCI class `0x0302`, no display outputs: most Intel + GeForce MX/GTX laptops). Linux
apps in the Terminal's containers can then render on the NVIDIA GPU with PRIME render offload, while Android, its
desktop and the Linux windows' compositing stay on the integrated GPU.

The switch only shows on a PC with such a card. It applies from the next start.

## What it changes

Off (the default), `pc-drivers.sh` unbinds nouveau from the 3D controller (#27) and lets the PCI core power the card
and the bridge above it down (`power/control=auto`, D3cold, #53). The card draws nothing and costs no power.

On, `/metadata/pc-dgpu-linux` is there (`rootdir/pc-gpu.rc` writes it from `persist.sys.pc.gpu.dgpu_linux`) and
`pc-drivers.sh`, in post-fs:

- leaves nouveau bound to the card. If nouveau's first probe left it without a driver, it powers the root port, the
  card and its audio function on (`power/control=on`), writes `1` to the card's `enable` (which brings a powered-off
  card back through its ACPI power resource) and binds it to nouveau;
- holds the card and its bridge on (`power/control=on`) while nouveau drives it, so runtime power management never
  powers it off and back on while the system runs. System sleep still suspends it;
- leaves a card that did not bind (or one pinned to another driver with `driver_override`) as it is without the
  option: powered down.

The kernel log says what happened: `pc-drivers: 0000:01:00.0 kept on nouveau for Linux apps`.

## Power

The card stays powered while the PC is on, idle included: the battery lasts less and the laptop runs warmer, often
with the fan on. Turn the option off when Linux apps do not need the GPU.

## Android keeps the integrated GPU

nouveau may take `card0` and `renderD128` (when it probes before the integrated GPU) or the next numbers. Neither
moves Android off the integrated GPU:

- `pc-gpu-power.sh` publishes `drm.gpu.vendor_name` and `vendor.pc.gpu.render_node` from the GPU with the connected
  panel (or, without a panel, the connected screen). The 3D controller has no connectors, so it is never chosen.
- minigbm (gralloc), Mesa's EGL, the Vulkan HAL (it lists that one render node), `pc-gles-probe`, `pc-vulkan-probe`
  and the codec2 service pick the panel's GPU first, then that property.
- drm_hwcomposer opens only cards with CRTCs, connectors and encoders: the 3D controller's card is left out, and the
  display numbering (`HwcDisplay::GetPort`) does not change.
- PcWayland gives Linux apps the panel's render node as their main device (linux-dmabuf feedback), so Linux apps
  draw on the integrated GPU by default and on NVIDIA only with `DRI_PRIME=1`.

## In the containers

Containers get the host's whole `/dev/dri` (PcTerminal's `containerd/src/mounts.c`) and `/sys`, so the second render
node is there in every container started after the boot; nothing to set. Mesa's NVK (Vulkan) and nouveau (OpenGL)
drivers are among the base packages.

```sh
DRI_PRIME=1 glxinfo -B | grep -i renderer        # OpenGL renderer string: NV117 (a GeForce 940MX)
vulkaninfo --summary | grep -iE 'deviceName|driverName'
DRI_PRIME=1 some-game
```

Without the option, `DRI_PRIME=1` prints `Inconsistent value (1) for DRI_PRIME` and uses the integrated GPU.

## Hazards

- **No PCI remove and rescan.** `echo 1 > /sys/bus/pci/devices/<card>/remove` and `echo 1 > /sys/bus/pci/rescan` on
  a powered-down card left it unreadable until the next start: `not ready 65535ms after resume`, nouveau's
  `unknown chipset (ffffffff)`, and Mesa's `Error allocating PGRAPH context`. The option never does it; do not do it
  by hand either. A restart clears it.
- **No runtime power management while bound.** On that same broken start, nouveau powering the idle card off and
  back on panicked the kernel. The option holds the card on while nouveau drives it; writing `auto` to its
  `power/control` by hand undoes that.
- `bus: MMIO read of 00000000 FAULT at 6013d4 [ PRIVRING ]` on every probe of a Maxwell card (GM107) is harmless.
