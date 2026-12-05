# 安装 Pujjogatwin USB-C 热插拔驱动

[English](INSTALL.en.md) · [工作原理](DESIGN.zh-CN.md) · [首页](../README.md)

## 1. 确认目标机

已验证的配置是 Lenovo 500e Yoga Chromebook Gen 4s TWN，Windows 10 22H2 x64（19045）和 MrChromebox-2609.1 固件。在目标机 PowerShell 中执行下列检查。产品名应为 `Pujjogatwin`，64 位应为 True，PMC 应恰好有一个。首次安装时 PMC 可能报告代码 28。如果已有其他 PMC 功能驱动，请先核实兼容性再继续。

```powershell
(Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS').SystemProductName
[Environment]::Is64BitOperatingSystem
$pmc = @(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\INTC1026\*')
if ($pmc.Count -ne 1) { throw 'Expected one Intel PMC' }
Get-PnpDeviceProperty -InstanceId $pmc[0].InstanceId -KeyName DEVPKEY_Device_Service,DEVPKEY_Device_ProblemCode
sc.exe query CrosEcBus
sc.exe query CrosEcTypeC
```

测试机使用 CoolStar 的 CrosEcBus 2.1.0.0 和 CrosEcTypeC 1.0.2.0。CrosEcBus 必须提供可用的 EC 接口。若尚未安装，在上游为本机取得 Chrome EC 驱动包，安装后确认服务为 RUNNING，再继续。该驱动使用固件中的 PMC.IPCS 方法和本板的端口接线，不能仅凭相同的 Intel 硬件 ID 推断其他主板兼容。[CoolStar 驱动发布目录](https://github.com/coolstar/driverinstallers/tree/master/crosec)

## 2. 编译与本地测试签名

在 Windows x64 开发机准备 Git、PowerShell 7（`pwsh`）与 Microsoft EWDK。已验证的工具链为 SDK/WDK 10.0.26100.0、VS 2022 v143 x64 和 KMDF 1.31。挂载或完整解压 EWDK，将下方 E 盘路径改为其实际根目录（下一层应是 `Program Files`）。从一个新的工作目录运行。构建、签名和临时文件都在仓库内生成。[微软 EWDK 下载](https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk)

```powershell
git clone https://github.com/LoveProgramming-cc/pujjogatwin-windows-usbc.git
if ($LASTEXITCODE) { throw 'Clone failed' }
Set-Location pujjogatwin-windows-usbc
$kit = 'E:\'
pwsh -NoProfile -File .\Build.ps1 -EwdkRoot $kit
if ($LASTEXITCODE) { throw 'Build failed' }
pwsh -NoProfile -File .\Sign.ps1 -EwdkRoot $kit
if ($LASTEXITCODE) { throw 'Signing failed' }
([Security.Cryptography.X509Certificates.X509Certificate2]::new((Resolve-Path .\pujc1.cer).Path)).Thumbprint
```

将输出的指纹另行记下。签名脚本创建有效期约三个月的测试证书，私钥仅在进程内使用。它先签 SYS，再生成并签署 CAT；刚生成的证书在开发机尚未受信任时可能显示不受信任。应看到 Inf2Cat 成功。将 `pujc1.cer` 和整个 `package` 目录复制到目标机同一文件夹，例如 `D:\C1Test`。包内须包含 `pujc1.sys`、`pujc1.inf`、`pujc1.cat`。目标机上的文件应放在 内置盘或独立于两个 USB-C 口的存储上。修改包内任何文件后需重新构建签名。

## 3. 准备目标机

安全弹出两个 USB-C 口上的存储设备并拔下。充电器可以保留。以管理员身份打开 PowerShell。保存当前启动项的测试签名状态；系统盘启用 BitLocker 时，先确认自己能从其他设备取得恢复密钥。

```powershell
bcdedit.exe /enum '{current}'
manage-bde.exe -status $env:SystemDrive
```

测试签名会放宽 Windows 的内核驱动签名要求并出现测试模式水印。如果本次启动已经启用测试签名，直接进入第 4 步。否则，仅在接受该设置后运行下面命令，保存工作并重启。它使用原启动项。若 Secure Boot 策略阻止操作，请停在此处。[微软测试签名说明](https://learn.microsoft.com/windows-hardware/drivers/install/the-testsigning-boot-configuration-option)

```powershell
bcdedit.exe /set '{current}' testsigning on
if ($LASTEXITCODE) { throw 'Boot setting was not changed' }
```

## 4. 信任自己的测试签名并安装

重启后重新打开管理员 PowerShell。替换示例路径，输入第 2 步在开发机记录的指纹。两处受信任证书库存入公钥后，逐项检查 SYS 和 CAT 签名。安装成功后，在输出中记下这台机器实际分配的 `oemNN.inf` 及证书指纹，以备回退。若 Windows 要求重启，保存工作并保持待测端口空着重启。

```powershell
$ErrorActionPreference = 'Stop'
Set-Location 'D:\C1Test'
$certFile = (Resolve-Path .\pujc1.cer).Path
$cert = [Security.Cryptography.X509Certificates.X509Certificate2]::new($certFile)
$expected = (Read-Host 'Thumbprint from the build PC') -replace '\s',''
if ($expected -notmatch '^[0-9A-Fa-f]{40}$' -or $cert.Thumbprint -ne $expected) { throw 'Certificate mismatch' }
foreach ($store in 'Root','TrustedPublisher') {
    $path = "Cert:\LocalMachine\$store"
    if (!(Test-Path "$path\$expected")) {
        Import-Certificate -FilePath $certFile -CertStoreLocation $path | Out-Null
    }
}
foreach ($ext in 'sys','cat') {
    $sig = Get-AuthenticodeSignature ".\package\pujc1.$ext"
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Thumbprint -ne $expected) { throw "Invalid signature on .$ext" }
}
pnputil.exe /add-driver .\package\pujc1.inf /install
if ($LASTEXITCODE -notin 0,3010) { throw "PnPUtil returned $LASTEXITCODE" }
```

## 5. 验证空口启动与两个方向

先让待测端口空着，然后执行检查。预期服务 `pujc1` 处于 RUNNING，设备问题代码为 0，绑定的是刚才记录的 INF。空口时 对应端口的 `Observed=1`、`Applied=1`、`Status=0` 表示固件接受了断开请求。

```powershell
$dev = Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\INTC1026\*'
Get-PnpDeviceProperty -InstanceId $dev.InstanceId -KeyName DEVPKEY_Device_ProblemCode,DEVPKEY_Device_DriverInfPath,DEVPKEY_Device_Service
sc.exe query pujc1
$key = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($dev.InstanceId)\Device Parameters"
Get-ItemProperty $key | Select-Object C0*,C1* | Format-List
Get-Disk | Format-Table Number,FriendlyName,BusType,OperationalStatus
```

1. 两个口分别测试。保持待测端口空着重启。登录后插入一个已知正常的 USB-C U 盘，等待几秒，检查型号与现有文件能否读取。
2. 安全弹出、拔下，等几秒，再翻面插回同一个口。重跑上面的检查，普通 USB 主机模式两种方向分别是 2 和 3。
3. 再安全弹出，换第二块盘读一次。盘符由 Windows 分配，按型号确认。若失败，记录驱动版本、问题代码及该端口的四个字段。代码 52 时重新核对当前启动项测试模式和签名；字段长期缺失或状态不为 0 时，先核对 EC 总线、主板和固件。不要通过格式化磁盘排查端口枚举。

## 6. 卸载与恢复

安全弹出两个 USB-C 口上的盘。用管理员 PowerShell 从第 4 步记录找到发布名。在下面列表核对该发布名的原始名称为 `pujc1.inf`、版本和供应商均匹配后，单独移除这个包。

```powershell
pnputil.exe /enum-drivers
$inf = Read-Host 'Verified published name for pujc1.inf'
if ($inf -notmatch '^oem[0-9]+\.inf$') { throw 'Expected a published INF name' }
pnputil.exe /delete-driver $inf /uninstall
```

按系统提示重启。若该证书专用于此包且没有其他驱动使用，可在 `certlm.msc` 的“受信任的根证书颁发机构”和“受信任的发布者”中按准确指纹删除本次新增项。**若声卡或其他测试驱动仍需测试模式，请保留现有启动设置。** 仅当这次专门启用、且已不再需要测试模式时，在管理员 PowerShell 运行 `bcdedit.exe /set '{current}' testsigning off` 并重启。

若无法正常进入 Windows，在登录屏幕按住 Shift 选择“重启”，在“疑难解答 → 高级选项 → 启动设置 → 重启”后按 4 进入安全模式，使用上方卸载命令。如果也无法进入安全模式，从 Windows 恢复环境的命令提示符用 `diskpart`、`list volume`、`exit` 查实际 Windows 卷（加密卷按提示解锁）。假设它是 W:，用 `dism /Image:W:\ /Get-DriverInfo /Driver:oemNN.inf` 核对原始 INF，再用 `dism /Image:W:\ /Remove-Driver /Driver:oemNN.inf` 移除。将示例盘符和发布名都替换为本机的值。
