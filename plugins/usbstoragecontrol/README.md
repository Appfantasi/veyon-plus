# USB Storage Control (Veyon Plus)

## Scope

Standalone Windows x64 Veyon feature plugin: `usbstoragecontrol.dll`.
This plugin is developed only on `feature/usb-storage-control` and must not modify
Classroom Chat, Student Connect, Webcam, Demo, Internet Control, or Veyon's native
file-transfer plugin.

## Required behavior

- Teacher can block/unblock USB mass-storage devices on all selected student PCs
  or individually.
- Block USB storage devices only; keyboards, mice, webcams, USB audio devices,
  printers and other non-storage USB peripherals must continue working.
- Cover USB flash drives and external USB hard disks/SSDs.
- Apply to devices already connected as well as devices connected after the block.
- Persist the requested state across service/worker restart and Windows reboot.
- Default state is **USB storage allowed**; installation must not change existing policy.
- Show per-computer effective state and errors; acknowledge only after Windows confirms it.

## Windows enforcement design

Use Windows-supported removable-storage access policy in the privileged service context.
Evaluate the Removable Storage Access policy for the USB mass-storage class and the
appropriate device-interface/class identifiers. Do not disable the USB controller,
USB hubs, all USB devices, or generic HID devices. Do not use a blanket
`USBSTOR\Start=4` change as the sole mechanism: it does not reliably revoke access
to already mounted devices and may interfere with device installation/recovery.

Before applying policy, capture the exact previous values and whether each value existed.
Use a plugin-owned, versioned policy record; never overwrite unrelated administrator
policy. If a domain Group Policy setting controls the same keys, detect and report the
conflict instead of fighting the domain policy. Unblock must restore only the values
owned by this plugin, preserving pre-existing policy. Provide an explicit recovery path
and verify read/write access is actually denied after applying the policy.

## Protocol and UI

- Separate plugin UID and feature UID (do not reuse any existing UID).
- Teacher panel: global and per-computer allow/block controls, per-PC state,
  last operation result, and domain-policy conflict warnings.
- Agent applies the request in its privileged service context; validate sender and
  message arguments and acknowledge the effective state. Master shows each PC result,
  with a 30-second timeout for missing replies; server-side pending contexts also expire.
- Reconnect/restart must re-send the teacher's current desired state to connected agents.

## Acceptance tests

1. USB flash drive and USB external HDD/SSD are denied while blocked.
2. Already connected and newly inserted storage devices are both denied.
3. Keyboard, mouse, webcam, audio, printer and non-storage USB peripherals remain functional.
4. Unblock restores the prior state and does not erase pre-existing administrator/domain policy.
5. Test selected/all PCs, offline/reconnecting agents, service restart and Windows reboot.
6. Verify native Veyon file transfer and all existing Veyon plugins remain unchanged.

## Current milestone

Initial Windows implementation is present on this branch: the agent enumerates disk-drive devnodes, checks the USB bus-type property and also walks up to 16 PnP parent levels for USBSTOR/USB VID device IDs (covering common USB-attached SCSI/UASP topologies), then disables only matching disk-drive devnodes, records each device instance ID in system-scope settings before attempting to disable it, and retries discovery while blocked. If the disable call fails, it checks the resulting devnode state and removes an unneeded ownership record. Unblock attempts to re-enable only the devices this plugin disabled. Teacher-side per-computer status and Worker acknowledgements are now implemented, including a 30-second no-response state. This is still a prototype: 500 ms polling is not an instantaneous insertion barrier; the USBSTOR/UASP parent-chain fallback and restoration behavior must be validated on real USBSTOR and UASP devices; domain-policy conflicts, build, Defender scan and lab tests remain pending. Do not deploy in production yet.
