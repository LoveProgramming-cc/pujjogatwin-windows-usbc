# How C1 hotplug works

[简体中文](DESIGN.zh-CN.md) · [Install and test](INSTALL.en.md)

## Where the failure occurred

Three observations on the same machine distinguished connector detection from Windows device enumeration.

| Test on C1 | Embedded controller (EC) | Windows SuperSpeed hub |
| --- | --- | --- |
| Boot empty, then insert a USB drive | Detected attachment and orientation, reported USB host mode | C1 remained empty |
| Boot with the same drive inserted in orientation CC1 | Same host role and USB mode | Enumerated the drive, loaded UASPStor and mounted two partitions |
| In that working boot, substitute a second USB drive | Recognized both CC2 and CC1 | No device at CC2, enumerated at CC1 after flipping the plug |

The failure occurred before USB enumeration and drive-letter assignment. This pattern is consistent with the host retaining the routing selected at boot. The investigation did not measure the Intel routing registers directly. C1 is the firmware connector index. CC1 and CC2 describe the two orientations of a plug in that connector.

## How the driver restores the data path

1. Windows binds the driver to the Intel PMC ACPI device. The driver checks the system product name for `Pujjogatwin`. Firmware maps C1 to PMC USB2 and USB3 **port number 2**. Its Windows SuperSpeed path is `TXHC.RHUB.SS02`, observed as port 3 of the root hub. These numbering schemes belong to different interfaces.
2. When the PMC enters its working power state (D0), a timer samples C1 about every 500 ms through CoolStar's `\Device\CrosEC` interface. It reads the attachment, data and power roles, mux mode and orientation. After consecutive matching observations, an empty connector requests disconnection. An ordinary USB host connection requests the observed orientation. Other modes are left to firmware.
3. The driver calls the PMC's serialized ACPI method `IPCS` with command `0xA7` and a two-byte payload. On this board, disconnect, CC1 connect and CC2 connect use `0x0221`, `0x0220` and `0x6220`. A direct reversal between samples disconnects the old route first. The driver checks the failure bit in the response and makes at most three attempts for a given change.
4. Once the path is connected, the existing Windows xHCI, hub and storage drivers enumerate and mount the device. Polling stops on exit from D0. The driver runs independently of user sign-in.

## Scope

This revision handles ordinary USB host data on C1. C0, charging negotiation, displays, Thunderbolt and USB4 are outside its scope. The device parameters `C1Observed`, `C1Applied`, `C1Status` and `C1PmcReply` expose the last recorded operation. Verify the complete path with a real drive and a read test.

See [pujc1.c](../pujc1.c) and the upstream interface definitions. [CoolStar EC interface](https://github.com/coolstar/crosecbus/blob/master/crosecbus/userspaceQueue.h) · [coreboot TCSS](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/tcss/tcss.c) · [coreboot PMC IPC](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/pmc/pmc_ipc.c) · [Intel PMC mux in Linux](https://github.com/torvalds/linux/blob/master/drivers/usb/typec/mux/intel_pmc_mux.c)
