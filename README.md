# Pujjogatwin USB-C hotplug for Windows

Windows 10 x64 driver for USB storage hotplug on **port C1** of the Lenovo 500e Yoga Chromebook Gen 4s TWN (Google board **Pujjogatwin**). Version **0.1.0.0** targets the Intel PMC device `ACPI\INTC1026`.

修复这款 Chromebook 在 C1 空着开机后插盘无反应，以及开机后翻转 USB-C 插头时高速数据通道未切换的问题。仓库提供源码。首次安装需要自行构建并测试签名。已经安装并正常使用的机器无需重装。

| 文档 / Guide | 简体中文 | English |
| --- | --- | --- |
| 安装、验证和卸载 / Installation, verification and removal | [中文安装指南](docs/INSTALL.zh-CN.md) | [Installation guide](docs/INSTALL.en.md) |
| 故障现象、原理与范围 / Observations, routing and scope | [中文原理说明](docs/DESIGN.zh-CN.md) | [How it works](docs/DESIGN.en.md) |

The first machine ran Windows 10 22H2 build 19045 with MrChromebox-2609.1 firmware. Windows loaded the driver and the PMC accepted the empty-port command. The owner subsequently reported normal operation. Validation on other boards, ports and firmware revisions is outside this report.

本项目的驱动、脚本和文档使用 [MIT 许可证](LICENSE)。CoolStar EC 驱动与 Microsoft EWDK 请分别从上游获取。 / The [MIT license](LICENSE) covers this project's code, scripts and documentation. Obtain external drivers and build tools under their upstream terms.
