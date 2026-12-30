// Which USB host controllers may wake the PC (#696, #681). Only keyboards, the power button and the lid
// wake it: pc-wakeup.sh turns wakeup off on every other USB device, and the kernel leaves it off on mice
// and most devices anyway. The kernel still arms every USB host controller, and a port event on an armed
// controller aborts the sleep, whatever the device behind the port may do: hcd-pci.c's suspend_common
// returns -EBUSY when a root hub asked to resume. A USB mouse whose port changed as the bus suspended
// kept a Dell Latitude E6430 from ever sleeping (xhci_hcd 0000:00:14.0 "failed to suspend: error -16" on
// every try), so its fan never stopped. A controller is armed only while a keyboard plugged into an
// outside port may wake the PC.
// Built-in keyboards on a fixed port (the ROG Flow Z13's folio and its N-KEY device) do not arm it, and
// root hubs keep the kernel's default (disabled): an armed root hub also wakes on port changes, and on the
// Z13 every s2idle entry aborted with "woken by usb4, usb3" a second after it began (#681).
#pragma once

namespace pc::power {

// Arms each USB host controller when a device on an outside port behind it may wake the PC, and
// disarms the others. Runs again whenever devices change and when the screen turns off.
void updateUsbWakeup();

}  // namespace pc::power
