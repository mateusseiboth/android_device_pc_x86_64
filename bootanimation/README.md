# Boot animation

`bootanimation.zip` is the boot animation of CapivaOS. It was installed for a day on 2026-12-29, then held back
(device.mk left it out from 9fd83d9 on, so 20261230-1648 shipped LineageOS's) and comes back as the default in the
next stable OTA. `device.mk` copies it to `/product/media/capivaos-bootanimation.zip` and sets
`ro.product.bootanim.file`, so pc-bootlog plays it (with the top line and the progress bar) while Settings > System >
Boot log is off; the stock `/system/bin/bootanimation` plays it only when pc-bootlog cannot draw. Try a new zip on the
PC with `bootlog/host_preview.sh` (ZIP=file).

## LineageOS's animation instead

Settings > System > Boot log > Use LineageOS boot animation sets `persist.sys.pc.bootanim=lineage` (`capivaos` or
unset keeps CapivaOS's). From the next start pc-bootlog plays `/product/media/bootanimation.zip` (LineageOS's, from
vendor/lineage), and `bootlog/pc-bootlog.rc` binds that file over `capivaos-bootanimation.zip` on `zygote-start`,
before SurfaceFlinger starts, so the stock animation shows LineageOS's too. By hand, as root:
`setprop persist.sys.pc.bootanim lineage` (back: `setprop persist.sys.pc.bootanim capivaos`).

Source: the CapivaOS branding work, `~/android/branding/bootanimation/bootanimation.zip` on the owner's machine.
Until that file landed, this was a copy of LineageOS's generated animation (`vendor/lineage/bootanimation`,
Apache-2.0), so the build kept showing the same animation.

To replace it:

```sh
cp ~/android/branding/bootanimation/bootanimation.zip device/pc/pc_x86_64/bootanimation/bootanimation.zip
```

The zip must keep its entries stored (`zip -0`), with `desc.txt` at the top: the stock animation refuses compressed
entries. Check with `unzip -v bootanimation.zip` (Method `Stored` on every line). Without the file the build goes on
and LineageOS's animation shows.

## Current file (2026-12-29)

CapivaOS boot animation, concept 6 "Light trace", dark: a line of light draws the capybara mascot (the boot log logo),
then the color fills in, with "CapivaOS" below and "powered by LineageOS" smaller under it. 1360x768 at 30 fps,
part0 intro 132 frames (4.4 s, interrupted when boot completes), part1 loop 120 frames, background #07030f, entries
STORE. sha256 10c6a795d2588b577804fe57489d67436c9eaa286b6f0b8e42e5ac9f690b35fd. Sources and the generator
(frames, make.sh, pack.py, check_zip.py) are kept outside the tree; regenerate there and copy the zip as is, never
through vendor/lineage's gen-bootanimation.sh (it resizes, reduces colors and rewrites desc.txt).
