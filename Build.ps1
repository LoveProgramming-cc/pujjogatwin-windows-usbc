param([Parameter(Mandatory)][string]$EwdkRoot)
$ErrorActionPreference='Stop'

$programs=Join-Path $EwdkRoot 'Program Files'
$sdk=Join-Path $programs 'Windows Kits\10'
$version='10.0.26100.0'
$msvc=(Get-ChildItem (Join-Path $programs 'Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC') -Directory | Select-Object -First 1).FullName
$bin=Join-Path $msvc 'bin\Hostx64\x64'
$pkg=Join-Path $PSScriptRoot 'package'
$obj=Join-Path $PSScriptRoot 'obj'
[void][IO.Directory]::CreateDirectory($pkg)
[void][IO.Directory]::CreateDirectory($obj)
$env:TEMP=$obj
$env:TMP=$obj
$env:VSCMD_SKIP_SENDTELEMETRY='1'
$env:PATH=$bin+';'+$env:PATH
$incs=@("/I$msvc\include","/I$sdk\Include\$version\km","/I$sdk\Include\$version\shared","/I$sdk\Include\$version\um","/I$sdk\Include\$version\ucrt","/I$sdk\Include\wdf\kmdf\1.31")
& "$bin\cl.exe" /nologo /c /kernel /GS /Gy /W3 /O2 /Zp8 /D_AMD64_ /DAMD64 /D_WIN64 /D_WIN32_WINNT=0x0A00 /DNTDDI_VERSION=0x0A000008 /DKMDF_VERSION_MAJOR=1 /DKMDF_VERSION_MINOR=31 @incs "/Fo$obj\pujc1.obj" "$PSScriptRoot\pujc1.c"
if($LASTEXITCODE){throw 'C compilation failed'}
& "$bin\link.exe" /nologo /driver /subsystem:native,10.00 /machine:x64 /nodefaultlib /dynamicbase /nxcompat /integritycheck /incremental:no /entry:FxDriverEntry "/out:$pkg\pujc1.sys" "/libpath:$sdk\Lib\$version\km\x64" "/libpath:$sdk\Lib\wdf\kmdf\x64\1.31" "$obj\pujc1.obj" wdfdriverentry.lib wdfldr.lib ntoskrnl.lib hal.lib wmilib.lib ntstrsafe.lib BufferOverflowK.lib
if($LASTEXITCODE){throw 'Link failed'}
Copy-Item "$PSScriptRoot\pujc1.inf" $pkg -Force
