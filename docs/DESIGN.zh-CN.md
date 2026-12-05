# C1 热插拔的工作原理

[English](DESIGN.en.md) · [安装和实测](INSTALL.zh-CN.md)

## 故障出在哪里

同一台机器、同一个 C1 接口出现了三种结果。

| 条件 | 嵌入式控制器（EC） | Windows 高速集线器 |
| --- | --- | --- |
| C1 空着开机，随后插入爱国者 U393 | 检测到设备，方向随插头变化，主机模式，USB 已启用 | C1 对应端口仍为空 |
| 爱国者按 CC1 方向预插开机 | 同样是主机模式、USB 已启用 | 检测到 U393，系统加载 UASPStor，两个分区出现 |
| 在上次成功的启动中换上海康 HIKSEMI | CC2 和 CC1 都能被 EC 识别 | CC2 为空，翻回 CC1 后能识别 |

故障发生在 Windows 枚举 USB 设备之前，分配盘符发生在更晚的阶段。这组对照支持“主机端高速线路仍保留启动时的方向配置”的解释。诊断过程中没有直接读取 Intel 路由寄存器。C1 是固件的接口编号；CC1、CC2 表示同一插座检测到的两种插头方向。

## 驱动怎样恢复枚举

1. Windows 将驱动绑定到 Intel PMC 的 ACPI 设备。驱动读取系统产品名，仅接受 `Pujjogatwin`。固件中 C1 映射到 PMC 的 USB2 和 USB3 **端口号 2**；Windows 高速根集线器上的对应设备路径是 `TXHC.RHUB.SS02`，在本机显示为根集线器第 3 口。两处编号来自不同接口。
2. 设备进入工作电源状态 D0 时，驱动启动约 500 毫秒一次的定时器。它通过 CoolStar 的 `\Device\CrosEC` 读取 C1 的连接、角色和方向。相邻采样一致后才处理变化。空口请求断开；普通 USB 主机连接请求按检测到的方向接通。遇到其他模式时交由固件处理。
3. 驱动通过 ACPI 调用 PMC 的串行化 `IPCS` 方法。命令为 `0xA7`，负载长 2 字节。在这块板上，断开、CC1 接通、CC2 接通的负载分别为 `0x0221`、`0x0220`、`0x6220`。若连续采样看见方向反转而错过拔出事件，先断开旧线路。驱动检查回复中的失败位，对同一变化最多尝试三次。
4. 线路接通后，Windows 原有的 xHCI、USB 集线器和存储驱动完成枚举与挂载。离开 D0 时停止轮询。无需登录脚本或计划任务。

## 支持范围

本版处理 C1 上的普通 USB 主机数据模式。C0、充电协商、显示器、Thunderbolt 和 USB4 均不在本版的修复范围内。安装后可查看设备参数中的 `C1Observed`、`C1Applied`、`C1Status` 和 `C1PmcReply`。这些值记录驱动最近的处理结果，实际插盘和读取仍是最终验证。

实现见 [pujc1.c](../pujc1.c)。相关上游接口与命令定义见 [CoolStar EC interface](https://github.com/coolstar/crosecbus/blob/master/crosecbus/userspaceQueue.h) · [coreboot TCSS](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/tcss/tcss.c) · [coreboot PMC IPC](https://github.com/coreboot/coreboot/blob/main/src/soc/intel/common/block/pmc/pmc_ipc.c) · [Intel PMC mux in Linux](https://github.com/torvalds/linux/blob/master/drivers/usb/typec/mux/intel_pmc_mux.c)。
