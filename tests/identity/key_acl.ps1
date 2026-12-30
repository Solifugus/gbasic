# Independent verification of the key file's DACL (docs/identity_1_1_design.md
# §22; Matthew, 2026-12-29). THE SUITE'S DEPENDENCY AND NEVER THE LIBRARY'S:
# identity_keys_local names no external program, and this exists so that the
# protection it relies on can be checked by something other than the code that
# applied it.
#
# Prints OWNERONLY, or a reason and a nonzero status. Two separate questions,
# because either answer alone is worthless: whether inheritance is BLOCKED (a
# grant the parent folder carries is a grant, however the file's own rules
# read), and whether every rule names THIS account.
param([Parameter(Mandatory = $true)][string]$Path)
$ErrorActionPreference = 'Stop'

$acl = Get-Acl -LiteralPath $Path
if (-not $acl.AreAccessRulesProtected) {
    Write-Output 'INHERITED the parent folder''s rules still apply'
    exit 1
}
$me = [System.Security.Principal.WindowsIdentity]::GetCurrent()
$mine = @($me.User.Value, $me.Name)
$others = @()
foreach ($rule in $acl.Access) {
    $who = $rule.IdentityReference.Value
    if ($mine -notcontains $who) { $others += $who }
}
if ($others.Count -gt 0) {
    Write-Output ('OTHERS ' + ($others -join ','))
    exit 1
}
Write-Output ('OWNERONLY ' + $acl.Access.Count + ' rule(s), all ' + $me.Name)
exit 0
