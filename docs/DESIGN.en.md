# How USB-C hotplug works

[简体中文](DESIGN.zh-CN.md) · [Install and test](INSTALL.en.md)

## Where the failure occurred

Three observations on the same machine distinguished connector detection from Windows device enumeration.

| Test on C1 | Embedded controller (EC) | Windows SuperSpeed hub |
| --- | --- | --- |
| Boot empty, then insert a USB drive | Detected attachment and orientation, reported USB host mode | C1 remained empty |
| Boot with the same drive inserted in orientation CC1 | Same host role and USB mode | Enumerated the drive, loaded UASPStor and mounted two partitions |
| In that working boot, substitute a second USB drive | Recognized both CC2 and CC1 | No device at CC2, enumerated at CC1 after flipping the plug |

The failure occurred before USB enumeration and drive-letter assignment. This pattern is consistent with the host retaining the routing selected at boot. The investigation did not measure the Intel routing registers directly. The two firmware connector indices are C0 and C1. CC1 and CC2 describe the two orientations of a plug in that connector.

## How the driver restores the data path

1. Windows binds the driver to the Intel PMC ACPI device. The driver checks the system product name for `Pujjogatwin`. Firmware maps C0 to PMC USB2/USB3 pair **1/1** and C1 to pair **2/2**. The Windows SuperSpeed paths end in `TXHC.RHUB.SS01` (root-hub port 2) and `TXHC.RHUB.SS02` (port 3), respectively. These numbering schemes belong to different interfaces.
2. When the PMC enters its working power state (D0), a timer samples both connectors independently about every 500 ms through CoolStar's `\Device\CrosEC` interface. It reads the attachment, data and power roles, mux mode and orientation. After consecutive matching observations, an empty connector requests disconnection. An ordinary USB host connection requests the observed orientation. Other modes are left to firmware.
3. The driver calls the PMC's serialized ACPI method `IPCS` with command `0xA7` and a two-byte payload. For C0, disconnect, CC1 connect and CC2 connect use `0x0111`, `0x0110` and `0x6110` respectively. For C1 they use `0x0221`, `0x0220` and `0x6220`. A direct reversal between samples disconnects the old route first. The driver checks the failure bit in the response and makes at most three attempts for a given change.
4. Once the path is connected, the existing Windows xHCI, hub and storage drivers enumerate and mount the device. Polling stops on exit from D0. The driver runs independently of user sign-in.

## Scope

This revision handles ordinary USB host data on both ports. Each has its own debounce and retry state. Brief EC contention triggers bounded retries on the status read. A connected charger or other non-host mode is recorded as state 4 without issuing a PMC routing command for that mode. Firmware handles power negotiation. Displays, Thunderbolt and USB4 are outside the scope of this fix. The device parameters use prefixes `C0` and `C1`, each followed by `Observed`, `Applied`, `Status` or `PmcReply`. The reply holds the last routing response and can predate a transition to charging. Verify the complete path with a real drive and a read test.

See [pujc1.c](../pujc1.c) and the upstream interface definitions. [CoolStar EC interface](https://github.com/coolstar/crosecbus/blob/master/crosecbus/userspaceQueue.h) · [coreboot TCSS](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/tcss/tcss.c) · [coreboot PMC IPC](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/pmc/pmc_ipc.c) · [Intel PMC mux in Linux](https://github.com/torvalds/linux/blob/master/drivers/usb/typec/mux/intel_pmc_mux.c)
