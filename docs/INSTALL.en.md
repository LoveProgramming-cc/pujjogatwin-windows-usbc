# Install the Pujjogatwin USB-C hotplug driver

[简体中文](INSTALL.zh-CN.md) · [How it works](DESIGN.en.md) · [Home](../README.md)

## 1. Check the target PC

The reported configuration is a Lenovo 500e Yoga Chromebook Gen 4s TWN running Windows 10 22H2 x64 (19045) with MrChromebox-2609.1 firmware. Run these checks in PowerShell on the target. Expect product name `Pujjogatwin`, True for 64-bit Windows and exactly one PMC. Before the first installation the PMC may show Code 28. If another PMC function driver is already active, establish compatibility before proceeding.

```powershell
(Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS').SystemProductName
[Environment]::Is64BitOperatingSystem
$pmc = @(Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\INTC1026\*')
if ($pmc.Count -ne 1) { throw 'Expected one Intel PMC' }
Get-PnpDeviceProperty -InstanceId $pmc[0].InstanceId -KeyName DEVPKEY_Device_Service,DEVPKEY_Device_ProblemCode
sc.exe query CrosEcBus
sc.exe query CrosEcTypeC
```

The test machine used CoolStar CrosEcBus 2.1.0.0 and CrosEcTypeC 1.0.2.0. CrosEcBus must expose a working EC interface. If missing, obtain and install the Chrome EC package for your board from the upstream project, then check for RUNNING services. This driver relies on the board's PMC.IPCS firmware method and connector wiring. A matching Intel device ID alone does not establish compatibility. [CoolStar driver distribution](https://github.com/coolstar/driverinstallers/tree/master/crosec)

## 2. Build and test-sign locally

On a Windows x64 development PC, obtain Git, PowerShell 7 (`pwsh`) and the Microsoft EWDK. The tested toolchain uses SDK/WDK 10.0.26100.0, VS 2022 v143 x64 and KMDF 1.31. Mount or fully extract the EWDK. Replace the example E drive with the kit root containing `Program Files`. Run from a new working directory. Build, signing and temporary files stay inside the checkout. [Microsoft EWDK download](https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk)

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

Record the thumbprint independently. The signer creates a test certificate valid for about three months and uses its private key only in memory. It signs the SYS, generates the CAT, then signs the CAT. The new certificate may show as untrusted on the development machine. Check that Inf2Cat succeeds. Copy `pujc1.cer` and the entire `package` directory to a common folder such as `D:\C1Test` on the target. The package must contain `pujc1.sys`, `pujc1.inf` and `pujc1.cat`. Store these files on internal storage or a drive independent of C0 and C1. Rebuild and re-sign after changing any package file.

## 3. Prepare the target

Safely eject and unplug storage on both USB-C connectors. A charger may remain connected. Open PowerShell as Administrator. Record the existing test-signing setting. If the OS volume uses BitLocker, confirm that you can retrieve your recovery key from another device.

```powershell
bcdedit.exe /enum '{current}'
manage-bde.exe -status $env:SystemDrive
```

Test signing relaxes Windows kernel-driver signing policy and displays a Test Mode watermark. If this boot already uses test signing, continue to step 4. Otherwise, if you accept that setting, run the command below, save your work and restart. It uses the existing boot entry. Stop if Secure Boot policy blocks the change. [Microsoft test-signing guidance](https://learn.microsoft.com/windows-hardware/drivers/install/the-testsigning-boot-configuration-option)

```powershell
bcdedit.exe /set '{current}' testsigning on
if ($LASTEXITCODE) { throw 'Boot setting was not changed' }
```

## 4. Trust your own test signature and install

Reopen Administrator PowerShell after restarting. Adjust the example path and enter the thumbprint recorded on your build PC in step 2. The commands import the public certificate into two machine stores, then verify the signatures on the SYS and CAT. Record the actual published name (`oemNN.inf`) assigned to this package and the certificate thumbprint for removal. If Windows requests a restart, save your work and restart with the connector under test empty.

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

## 5. Verify empty boot and both plug orientations

Start with the connector under test empty. Expect service `pujc1` to be RUNNING, device problem code 0 and the published INF recorded above. For an empty port, its `Observed=1`, `Applied=1` and `Status=0` indicate that the firmware accepted the disconnect request.

```powershell
$dev = Get-PnpDevice -PresentOnly | Where-Object InstanceId -like 'ACPI\INTC1026\*'
Get-PnpDeviceProperty -InstanceId $dev.InstanceId -KeyName DEVPKEY_Device_ProblemCode,DEVPKEY_Device_DriverInfPath,DEVPKEY_Device_Service
sc.exe query pujc1
$key = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($dev.InstanceId)\Device Parameters"
Get-ItemProperty $key | Select-Object C0*,C1* | Format-List
Get-Disk | Format-Table Number,FriendlyName,BusType,OperationalStatus
```

1. Test each port separately. Restart with that port empty. After sign-in, connect a known-good USB-C drive, wait a few seconds, check its model and read an existing file.
2. Safely eject and unplug it, wait a few seconds, then reverse the plug in the same port. Repeat the checks. For ordinary USB host operation, the two orientation states are 2 and 3.
3. Safely eject again and repeat with a second drive. Identify drives by model since Windows assigns the letters. On failure, record the version, device problem code and four fields for the affected port. For Code 52, check test mode for this boot and the signatures. If the fields stay absent or status remains nonzero, check the EC bus, board and firmware. Formatting a disk cannot fix missing USB enumeration.

## 6. Uninstall and recover

Safely eject any drive on either USB-C port. In Administrator PowerShell, use the published name recorded in step 4. Verify its original name is `pujc1.inf` and check its provider and version in the listing below before removing that one package.

```powershell
pnputil.exe /enum-drivers
$inf = Read-Host 'Verified published name for pujc1.inf'
if ($inf -notmatch '^oem[0-9]+\.inf$') { throw 'Expected a published INF name' }
pnputil.exe /delete-driver $inf /uninstall
```

Restart if prompted. If the certificate was dedicated to this package and no other driver uses it, open `certlm.msc`. Match the exact thumbprint and remove the entries you added under Trusted Root Certification Authorities and Trusted Publishers. **Keep test signing enabled if your audio or other drivers still require it.** Only if you enabled it solely for this installation and no longer need it, run `bcdedit.exe /set '{current}' testsigning off` in Administrator PowerShell and restart.

If normal Windows cannot start, hold Shift while selecting Restart at sign-in. Choose Troubleshoot → Advanced options → Startup Settings → Restart, press 4 for Safe Mode, then use the uninstall command above. If Safe Mode is also unavailable, use Command Prompt in Windows Recovery. Run `diskpart`, `list volume`, then `exit` to identify the offline Windows volume. Unlock it if prompted. For example, if it is W:, inspect `dism /Image:W:\ /Get-DriverInfo /Driver:oemNN.inf` for the original INF before using `dism /Image:W:\ /Remove-Driver /Driver:oemNN.inf`. Substitute both your actual volume and the verified published name.
