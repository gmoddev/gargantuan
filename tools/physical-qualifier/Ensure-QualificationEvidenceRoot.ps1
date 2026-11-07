param(
    [Parameter(Mandatory=$true)][string]$MachineBindingFile,
    [Parameter(Mandatory=$true)][string]$MachineBindingSHA256,
    [Parameter(Mandatory=$true)][ValidateSet('CLIENT', 'WORKER')][string]$EndpointKind,
    [Parameter(Mandatory=$true)][string]$ExpectedEndpointSid,
    [switch]$ValidateOnly
)
$ErrorActionPreference = 'Stop'
# Selectors bind operator-owned configuration; scheduled children receive them explicitly.
if ($MachineBindingSHA256 -cnotmatch '^[a-f0-9]{64}$') { throw '[Qualification:Binding] Exact binding SHA256 required.' }
$BindingItem = Get-Item -LiteralPath $MachineBindingFile -ErrorAction Stop
if ($BindingItem.PSIsContainer -or $BindingItem.Length -gt 1048576) { throw '[Qualification:Binding] Bounded regular binding required.' }
$Ancestor = $BindingItem
while ($null -ne $Ancestor) {
    if ($Ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw '[Qualification:Binding] Redirected binding refused.' }
    $Ancestor = if ($Ancestor.PSIsContainer) { $Ancestor.Parent } else { $Ancestor.Directory }
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $MachineBindingFile).Hash.ToLowerInvariant() -cne $MachineBindingSHA256) { throw '[Qualification:Binding] Binding digest changed.' }
$MachineBinding = Get-Content -Raw -LiteralPath $MachineBindingFile | ConvertFrom-Json
function Assert-BindingKeys($Value, [string[]]$Expected) {
    $Actual = @($Value.PSObject.Properties.Name | Sort-Object)
    if (($Actual -join '|') -cne (($Expected | Sort-Object) -join '|')) { throw '[Qualification:Binding] Closed binding schema required.' }
}
Assert-BindingKeys $MachineBinding @('Schema','RootApproved','ReviewReason','OriginalSourceCommit','SshAlias','Endpoints','Paths','Tools')
if ($MachineBinding.Schema -cne 'PhysicalQualifierMachineBinding1' -or $MachineBinding.RootApproved -isnot [bool] -or -not $MachineBinding.RootApproved -or
    [string]::IsNullOrWhiteSpace($MachineBinding.ReviewReason) -or $MachineBinding.OriginalSourceCommit -cnotmatch '^[a-f0-9]{40}$' -or
    $MachineBinding.SshAlias -cnotmatch '^[A-Za-z0-9_][A-Za-z0-9_.-]{0,95}$') { throw '[Qualification:Binding] Explicit reviewed roles required.' }
Assert-BindingKeys $MachineBinding.Endpoints @('Client','Worker')
$SeenSids = @(); $SeenAddresses = @()
foreach ($Endpoint in @($MachineBinding.Endpoints.Client, $MachineBinding.Endpoints.Worker)) {
    Assert-BindingKeys $Endpoint @('Address','RestrictedSid','InteractiveSid','InteractiveAccount','Hostname')
    $Address = [Net.IPAddress]::Parse($Endpoint.Address)
    if ($Address.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork -or $Address.ToString() -cne $Endpoint.Address -or
        [Net.IPAddress]::IsLoopback($Address) -or $Address.GetAddressBytes()[0] -eq 0 -or $Address.GetAddressBytes()[0] -ge 224 -or
        $Endpoint.Address -match '^10\.253\.3\.[0-3]$') { throw '[Qualification:Binding] Explicit normal LAN endpoints required.' }
    $SeenAddresses += $Endpoint.Address
    foreach ($Sid in @($Endpoint.RestrictedSid, $Endpoint.InteractiveSid)) {
        if ($Sid -cnotmatch '^S-1-5-21-[0-9]+-[0-9]+-[0-9]+-[0-9]+$') { throw '[Qualification:Binding] Exact user SID required.' }
        $SeenSids += $Sid
    }
    if ($Endpoint.InteractiveAccount -cnotmatch '^[A-Za-z0-9_.-]+\\[A-Za-z0-9_.-]+$' -or $Endpoint.Hostname -cnotmatch '^[A-Za-z0-9_.-]{1,255}$') { throw '[Qualification:Binding] Exact account/host role required.' }
}
if (@($SeenAddresses | Select-Object -Unique).Count -ne 2 -or @($SeenSids | Select-Object -Unique).Count -ne 4) { throw '[Qualification:Binding] Distinct endpoint identities required.' }
Assert-BindingKeys $MachineBinding.Paths @('ClientWorkspace','WorkerWorkspace','ClientPrivateRoot','ClientBindingFile','WorkerBindingFile')
Assert-BindingKeys $MachineBinding.Tools @('ClientCodex','WorkerCodex','ClientPython','WorkerInteractivePython','WorkerPython')
$BindingPaths = @($MachineBinding.Paths.PSObject.Properties.Value)
foreach ($Role in $MachineBinding.Tools.PSObject.Properties) {
    Assert-BindingKeys $Role.Value @('Path','Sha256')
    if ($Role.Value.Sha256 -cnotmatch '^[a-f0-9]{64}$') { throw '[Qualification:Binding] Exact executable hash required.' }
    $BindingPaths += $Role.Value.Path
}
foreach ($Path in $BindingPaths) {
    if ($Path -cnotmatch '^[A-Za-z]:[/\\][A-Za-z0-9_./\\-]+$' -or @($Path.Replace('\','/').Split('/') | Where-Object { $_ -eq '.' -or $_ -eq '..' }).Count -ne 0) { throw '[Qualification:Binding] Simple absolute Windows path required.' }
}
if ($MachineBinding.Paths.ClientWorkspace.TrimEnd('\','/') -ieq $MachineBinding.Paths.WorkerWorkspace.TrimEnd('\','/')) { throw '[Qualification:Binding] Distinct workspace roles required.' }
if ([IO.Path]::GetFullPath($MachineBindingFile) -ine [IO.Path]::GetFullPath($MachineBinding.Paths.WorkerBindingFile) -and
    [IO.Path]::GetFullPath($MachineBindingFile) -ine [IO.Path]::GetFullPath($MachineBinding.Paths.ClientBindingFile)) { throw '[Qualification:Binding] Undeclared binding copy refused.' }
function Get-BoundTool([string]$Role) {
    $Pin = $MachineBinding.Tools.$Role
    $Item = Get-Item -LiteralPath $Pin.Path -ErrorAction Stop
    if ($Item.PSIsContainer) { throw '[Qualification:Binding] Executable file required.' }
    $Ancestor = $Item
    while ($null -ne $Ancestor) {
        if ($Ancestor.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw '[Qualification:Binding] Redirected executable refused.' }
        $Ancestor = if ($Ancestor.PSIsContainer) { $Ancestor.Parent } else { $Ancestor.Directory }
    }
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $Pin.Path).Hash.ToLowerInvariant() -cne $Pin.Sha256) { throw '[Qualification:Binding] Declared executable changed.' }
    return $Pin.Path
}
$WorkerAccount = $MachineBinding.Endpoints.Worker.InteractiveAccount
function Assert-WorkerBindingAccount {
    $WorkerAccountSid = ([Security.Principal.NTAccount]$WorkerAccount).Translate([Security.Principal.SecurityIdentifier]).Value
    if ($WorkerAccountSid -cne $MachineBinding.Endpoints.Worker.InteractiveSid) { throw '[Qualification:Binding] Account/SID binding changed.' }
}
$PythonBindingArguments = " --machine-binding $MachineBindingFile --machine-binding-sha256 $MachineBindingSHA256"
# End explicit machine binding.



# Neither a path nor an ACL is accepted from the caller. These are the only
# qualification roots this task may provision, on their respective machines.
$Roots = @{
    CLIENT = 'C:\Sandbox\Codex\Evidence\physical-qualifier'
    WORKER = 'C:\GargantuanQualification\physical-qualifier-service-evidence'
}
$Root = $Roots[$EndpointKind]
$Item = Get-Item -LiteralPath $Root -ErrorAction Stop
if (-not $Item.PSIsContainer -or ($Item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw '[Qualification:Evidence] Approved root is not a real directory.'
}
$SandboxSid = ([Security.Principal.NTAccount]::new(
    $env:COMPUTERNAME, 'CodexSandboxOffline')).Translate(
        [Security.Principal.SecurityIdentifier]).Value
if ($ExpectedEndpointSid -cne $SandboxSid) {
    throw '[Qualification:Evidence] Endpoint SID does not match the installed offline sandbox identity.'
}
$CurrentIdentity = [Security.Principal.WindowsIdentity]::GetCurrent()
$UserSid = $CurrentIdentity.User.Value
$Acl = Get-Acl -LiteralPath $Root
$OwnerSid = $Acl.GetOwner([Security.Principal.SecurityIdentifier]).Value
$SystemSid = 'S-1-5-18'
$AdminSid = 'S-1-5-32-544'
$Full = [Security.AccessControl.FileSystemRights]::FullControl
$Modify = [Security.AccessControl.FileSystemRights]::Modify
$ExpectedRights = @{$SystemSid = $Full; $AdminSid = $Full; $SandboxSid = $Modify}
if ($EndpointKind -eq 'CLIENT') {
    if ($OwnerSid -cne $UserSid -and $UserSid -cne $SystemSid) {
        throw '[Qualification:Evidence] Client root requires its owner or LocalSystem.'
    }
    $ExpectedRights[$OwnerSid] = $Full
} else {
    $ServiceConfig = Get-Content -LiteralPath 'C:\ProgramData\Gargantuan\PhysicalQualifierCapture\service.json' -Raw | ConvertFrom-Json
    if ($ServiceConfig.EvidenceRoot -cne $Root) {
        throw '[Qualification:Evidence] Installed capture service uses another evidence root.'
    }
    Assert-WorkerBindingAccount
    $ServiceSid = ([Security.Principal.NTAccount]$WorkerAccount).Translate(
            [Security.Principal.SecurityIdentifier]).Value
    if ($ServiceConfig.AuthorizedSid -cne $ServiceSid) {
        throw '[Qualification:Evidence] Installed capture service SID changed.'
    }
    if ($OwnerSid -cne $AdminSid -and $OwnerSid -cne $SystemSid) {
        throw '[Qualification:Evidence] Worker root owner changed.'
    }
    if ($UserSid -cne $SystemSid -and -not ([Security.Principal.WindowsPrincipal]::new($CurrentIdentity)).IsInRole(
        [Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw '[Qualification:Evidence] Worker root requires an elevated administrator or LocalSystem.'
    }
    # The installer/service client retains its existing Modify right. The
    # capture service itself runs as LocalSystem and retains FullControl.
    $ExpectedRights[$ServiceSid] = $Modify
}
if ($ValidateOnly) {
    Write-Output "[Qualification:Evidence] $EndpointKind fixed-root and SID request valid."
    return
}

$Inherit = [Security.AccessControl.InheritanceFlags]'ContainerInherit, ObjectInherit'
$Propagate = [Security.AccessControl.PropagationFlags]::None
$Allow = [Security.AccessControl.AccessControlType]::Allow
$Synchronize = [Security.AccessControl.FileSystemRights]::Synchronize
function Test-FixedPolicy($Candidate) {
    if (-not $Candidate.AreAccessRulesProtected -or
        $Candidate.Access.Count -ne $ExpectedRights.Count) { return $false }
    $Seen = @{}
    foreach ($Rule in $Candidate.Access) {
        $Sid = $Rule.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value
        if (-not $ExpectedRights.ContainsKey($Sid) -or $Seen.ContainsKey($Sid) -or
            $Rule.AccessControlType -ne $Allow -or $Rule.IsInherited -or
            $Rule.InheritanceFlags -ne $Inherit -or $Rule.PropagationFlags -ne $Propagate -or
            [int]$Rule.FileSystemRights -ne [int]($ExpectedRights[$Sid] -bor $Synchronize)) {
            return $false
        }
        $Seen[$Sid] = $true
    }
    return $Seen.Count -eq $ExpectedRights.Count
}
if (Test-FixedPolicy $Acl) {
    Write-Output "[Qualification:Evidence] $EndpointKind fixed-root ACL already provisioned."
    return
}

$Acl.SetAccessRuleProtection($true, $false)
foreach ($Existing in @($Acl.Access)) { $Acl.RemoveAccessRuleSpecific($Existing) }
foreach ($Sid in $ExpectedRights.Keys) {
    $Rule = [Security.AccessControl.FileSystemAccessRule]::new(
        [Security.Principal.SecurityIdentifier]::new($Sid), $ExpectedRights[$Sid],
        $Inherit, $Propagate, $Allow)
    $Acl.AddAccessRule($Rule)
}
Set-Acl -LiteralPath $Root -AclObject $Acl
if (-not (Test-FixedPolicy (Get-Acl -LiteralPath $Root))) {
    throw '[Qualification:Evidence] Installed ACL differs from the fixed policy.'
}
Write-Output "[Qualification:Evidence] $EndpointKind fixed-root ACL provisioned for the exact sandbox SID."
