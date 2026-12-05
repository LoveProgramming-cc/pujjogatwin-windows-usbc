using namespace System.Security.Cryptography
using namespace System.Security.Cryptography.X509Certificates
param([Parameter(Mandatory)][string]$EwdkRoot)
$ErrorActionPreference='Stop'

$kits=Join-Path $EwdkRoot 'Program Files/Windows Kits/10/bin/10.0.26100.0'
$sign=Join-Path $kits 'x64/signtool.exe'
$inf2cat=Join-Path $kits 'x86/Inf2Cat.exe'
$out=Join-Path $PSScriptRoot 'package'
$dig=Join-Path $PSScriptRoot 'obj/sign'
$env:TEMP=$dig
$env:TMP=$env:TEMP
if (Test-Path (Join-Path $PSScriptRoot 'pujc1.cer')) { throw 'Use a fresh checkout or archive the previous certificate and package before signing again.' }
[void][IO.Directory]::CreateDirectory($dig)
$rsa=[RSA]::Create(3072)
$alg=[HashAlgorithmName]::SHA256
$padding=[RSASignaturePadding]::Pkcs1
$request=[CertificateRequest]::new('CN=Pujjogatwin C1 USB Routing Local Test',$rsa,$alg,$padding)
$usages=[OidCollection]::new()
[void]$usages.Add([Oid]::new('1.3.6.1.5.5.7.3.3'))
$request.CertificateExtensions.Add([X509EnhancedKeyUsageExtension]::new($usages,$true))
$request.CertificateExtensions.Add([X509KeyUsageExtension]::new([X509KeyUsageFlags]::DigitalSignature,$true))
$cert=$request.CreateSelfSigned([DateTimeOffset]::Now.AddDays(-1),[DateTimeOffset]::Now.AddMonths(3))
$pub=Join-Path $PSScriptRoot 'pujc1.cer'
[IO.File]::WriteAllBytes($pub,$cert.Export([X509ContentType]::Cert))
function Sign-Artifact($item){
 & $sign sign /q /fd SHA256 /f $pub /dg $dig $item
 if($LASTEXITCODE){throw "Digest generation failed for $item"}
 $dg=Join-Path $dig ((Split-Path $item -Leaf)+'.dig')
 $sig=$rsa.SignHash([Convert]::FromBase64String([IO.File]::ReadAllText($dg)),$alg,$padding)
 [IO.File]::WriteAllText($dg+'.signed',[Convert]::ToBase64String($sig),[Text.Encoding]::ASCII)
 & $sign sign /q /di $dig $item
 if($LASTEXITCODE){throw "Signature assembly failed for $item"}
 $auth=Get-AuthenticodeSignature -LiteralPath $item
 if($auth.SignerCertificate.Thumbprint -ne $cert.Thumbprint -or $auth.Status -notin 'Valid','UnknownError','NotTrusted'){throw "Unexpected signature result $($auth.Status) $item"}
 "$($auth.Status) $($auth.StatusMessage) $item"
}
try {
 Sign-Artifact (Join-Path $out 'pujc1.sys')
 & $inf2cat "/driver:$out" /os:10_VB_X64 /uselocaltime
 if ($LASTEXITCODE) { throw 'Catalog generation failed' }
 Sign-Artifact (Join-Path $out 'pujc1.cat')
} finally { $rsa.Dispose(); $cert.Dispose() }