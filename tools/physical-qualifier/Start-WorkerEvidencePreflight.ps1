param(
    [Parameter(Mandatory=$true)][string]$MachineBindingFile,
    [Parameter(Mandatory=$true)][string]$MachineBindingSHA256,
    [Parameter(Mandatory=$true)][string]$Label,
    [Parameter(Mandatory=$true)][string]$RunId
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


if ($Label -cnotmatch '^[0-9a-f]{16}$') { throw '[Qualification:Evidence] Invalid worker run label.' }
if ($RunId -cne ([guid]::Parse($RunId)).ToString()) { throw '[Qualification:Evidence] Invalid physical run ID.' }
$ConfigFile = "C:\Sandbox\Codex\Evidence\physical-qualifier\lifecycle-$Label\server.json"
$Config = Get-Content -LiteralPath $ConfigFile -Raw | ConvertFrom-Json
$Evidence = "C:\GargantuanQualification\physical-qualifier-service-evidence\lifecycle-$Label"
if ($Config.RunId -cne $RunId -or $Config.EvidenceDir -cne $Evidence) {
    throw '[Qualification:Evidence] Worker config does not match fresh evidence root.'
}
if (Test-Path -LiteralPath $Evidence) { throw '[Qualification:Evidence] Worker evidence already exists.' }
$Root = "C:\Sandbox\Codex\Artifacts\gargantuan-3l-physical\$Label"
if (-not (Test-Path -LiteralPath $Root -PathType Container)) { throw '[Qualification:Evidence] Worker artifact missing.' }
if (Test-Path -LiteralPath (Join-Path $Root 'worker-evidence-preflight.json')) {
    throw '[Qualification:Evidence] Worker preflight already consumed.'
}
Assert-WorkerBindingAccount
$TaskName = "Gargantuan3L-Evidence-$Label"
if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) {
    throw '[Qualification:Evidence] Worker preflight task already exists.'
}
$Python = (Get-BoundTool 'WorkerInteractivePython')
$Launcher = 'C:\Sandbox\Codex\Artifacts\gargantuan-3l-physical\worker_evidence_preflight_launcher.py'
$Action = New-ScheduledTaskAction -Execute $Python -Argument "$Launcher $Label $RunId$PythonBindingArguments" -WorkingDirectory $MachineBinding.Paths.WorkerWorkspace
$Principal = New-ScheduledTaskPrincipal -UserId $WorkerAccount -LogonType Interactive -RunLevel Limited
$Settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Minutes 1)
Register-ScheduledTask -TaskName $TaskName -Action $Action -Principal $Principal -Settings $Settings | Out-Null
Start-ScheduledTask -TaskName $TaskName
Write-Output '[Qualification:Evidence] Worker restricted preflight started.'
