# USB Storage Control

USB Storage Control adds two Veyon Master actions for selected Windows computers:

- **Blocca USB**: disables only present PnP function nodes whose driver service is `USBSTOR` or `UASPStor`.
- **Consenti USB**: restores only device nodes previously disabled by this plugin.

The client-side managed system worker periodically enumerates present PnP devices every 3 seconds while blocking is active. Newly inserted storage devices and devices manually re-enabled by a local user are therefore detected and disabled again.

The implementation does not set the global `RemovableStorageDevices\\Deny_All` policy and does not change the `USBSTOR` or `UASPStor` service `Start` registry values. It targets the storage function node by its exact PnP service name, rather than disabling a USB parent or an entire composite device. HID siblings such as graphics-tablet pen/touch interfaces, keyboards, mice, webcams and other non-storage interfaces are not selected by this service-name filter.

## Important validation

PnP service-name targeting is intentionally fail-closed: if Windows does not expose a device node with service `USBSTOR` or `UASPStor`, that node is not disabled. UASP device trees differ between controller and device vendors; validate the actual service property and node hierarchy on representative Windows 11 hardware before classroom deployment.

The periodic scan is performed by the managed system worker under the Veyon service context. It retries every 3 seconds while the block action remains active. Allow stops enforcement and restores only the device instance IDs recorded as disabled by this plugin. Restoration also locates phantom/non-present PnP nodes, retains IDs that cannot yet be found, and retries every 3 seconds in the managed system worker until Windows confirms the device is no longer disabled. If Veyon Service is restarted while restoration is pending, the next USB action rechecks the pending restore state.

## Build and security

Windows x64 only. The package must pass the repository's Microsoft Defender scan before publication. If SignPath is not configured, the package remains unsigned and must be identified as such.
