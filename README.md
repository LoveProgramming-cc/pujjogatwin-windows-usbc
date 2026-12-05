# Pujjogatwin USB-C hotplug for Windows

Windows 10 x64 driver for USB storage hotplug on **ports C0 and C1** of the Lenovo 500e Yoga Chromebook Gen 4s TWN (Google board **Pujjogatwin**). Version **0.1.1.1** targets the Intel PMC device `ACPI\INTC1026`.

修复这款 Chromebook 在 USB-C 空着开机后插盘无反应，以及开机后翻转 USB-C 插头时高速数据通道未切换的问题。仓库提供源码。首次安装需要自行构建并测试签名。最初的 0.1.0.0 仅处理 C1；需要 C0 数据功能的用户可以升级。

| 文档 / Guide | 简体中文 | English |
| --- | --- | --- |
| 安装、验证和卸载 / Installation, verification and removal | [中文安装指南](docs/INSTALL.zh-CN.md) | [Installation guide](docs/INSTALL.en.md) |
| 故障现象、原理与范围 / Observations, routing and scope | [中文原理说明](docs/DESIGN.zh-CN.md) | [How it works](docs/DESIGN.en.md) |

The first machine ran Windows 10 22H2 build 19045 with MrChromebox-2609.1 firmware. C1 operation was reported with the original driver. During dual-port testing, Windows also enumerated USB storage on C0. Charging and alternate-mode negotiation remain under firmware control.

本项目的驱动、脚本和文档使用 [MIT 许可证](LICENSE)。CoolStar EC 驱动与 Microsoft EWDK 请分别从上游获取。 / The [MIT license](LICENSE) covers this project's code, scripts and documentation. Obtain external drivers and build tools under their upstream terms.
