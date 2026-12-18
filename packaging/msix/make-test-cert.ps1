# A SELF-SIGNED code-signing certificate for LOCAL TESTING of the MSIX package.
#
# Nothing outside this machine trusts it, which is the point: winget and the
# website need a certificate that chains to a public root (Azure Trusted Signing
# or a purchased one), and the Store re-signs with Microsoft's own. This one
# only lets a developer install their own build.
#
# It is created in the CURRENT USER's personal store and exported to -OutDir as
# gbasic-test.pfx (password: -Password) and gbasic-test.cer. It is NOT trusted
# by anything until someone chooses to trust it -- installing the .cer into
# LocalMachine\TrustedPeople is a security decision this script does not make.
#
# Usage: make-test-cert.ps1 -OutDir <dir> -Subject "CN=..." -Password <pw>
param(
    [Parameter(Mandatory = $true)][string]$OutDir,
    [Parameter(Mandatory = $true)][string]$Subject,
    [Parameter(Mandatory = $true)][string]$Password
)
# A failure here must STOP, not continue with nothing. Without this, a refused
# New-SelfSignedCertificate was a NON-TERMINATING error: $cert stayed $null, the
# export below failed for that reason, and the catch clause then reported
# "cannot export its private key" -- naming the wrong cause -- before throwing
# a NullReferenceException and a parameter-binding error on top of it. Three
# errors, none of them the one that happened. (win11, 2026-12-18.)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$pfx = Join-Path $OutDir 'gbasic-test.pfx'
$cer = Join-Path $OutDir 'gbasic-test.cer'

function New-GbTestCert {
    # -KeyExportPolicy Exportable BY NAME. The default is documented as
    # exportable, and a certificate in this store was not: signing the package
    # locally failed with `Export-PfxCertificate: Cannot export non-exportable
    # private key` and stayed failed, because the reuse clause below kept
    # finding the same unusable certificate every run (win11, 2026-12-17).
    # A KEY IS PERSISTED TO THE USER'S STORE, which needs an INTERACTIVE logon
    # session: over OpenSSH this fails with NTE_PERM (0x80090010) under CNG and
    # ERROR_ACCESS_DENIED under the legacy CSP, while an in-memory RSA key in
    # the same session succeeds -- so it is the store, not the crypto, that is
    # out of reach. Measured on win11, 2026-12-18. A headless or CI signature
    # therefore cannot come from here; pass MSIX_PFX from a certificate made
    # elsewhere (openssl can make one) and this script is not called at all.
    New-SelfSignedCertificate -Type CodeSigningCert -Subject $Subject `
        -KeyUsage DigitalSignature -FriendlyName 'gBASIC MSIX test signing' `
        -KeyExportPolicy Exportable `
        -CertStoreLocation Cert:\CurrentUser\My `
        -TextExtension @('2.5.29.37={text}1.3.6.1.5.5.7.3.3', '2.5.29.19={text}')
}

# Reuse one per subject rather than minting a new certificate every build:
# a reinstall signed by a DIFFERENT certificate would need trusting again.
$cert = Get-ChildItem Cert:\CurrentUser\My |
    Where-Object { $_.Subject -eq $Subject -and $_.NotAfter -gt (Get-Date).AddDays(7) -and $_.HasPrivateKey } |
    Sort-Object NotAfter -Descending | Select-Object -First 1
if (-not $cert) {
    $cert = New-GbTestCert
}
$secure = ConvertTo-SecureString -String $Password -Force -AsPlainText
try {
    Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $secure -ErrorAction Stop | Out-Null
} catch {
    # THE REUSE CLAUSE CANNOT TELL AN EXPORTABLE KEY FROM ONE THAT IS NOT:
    # `HasPrivateKey` is true either way and there is no property that answers
    # it, so the only way to know is to try. A certificate whose key cannot
    # leave the store is of no use to a local test signature at all, so it is
    # removed WITH ITS KEY and replaced -- and if the replacement cannot export
    # either, the error is this script's to report rather than to hide.
    # To STDERR, because stdout is the thumbprint and the caller reads it.
    [Console]::Error.WriteLine("make-test-cert: " + $cert.Thumbprint +
                               " cannot export its private key; replacing it")
    Remove-Item -Path ("Cert:\CurrentUser\My\" + $cert.Thumbprint) -DeleteKey -Force `
        -ErrorAction SilentlyContinue
    $cert = New-GbTestCert
    Export-PfxCertificate -Cert $cert -FilePath $pfx -Password $secure -ErrorAction Stop | Out-Null
}
Export-Certificate -Cert $cert -FilePath $cer | Out-Null
Write-Output $cert.Thumbprint
