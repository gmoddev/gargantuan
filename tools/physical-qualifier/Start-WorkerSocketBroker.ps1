param(
    [Parameter(Mandatory=$true)][string]$MachineBindingFile,
    [Parameter(Mandatory=$true)][string]$MachineBindingSHA256,
    [Parameter(Mandatory=$true)][string]$Label,
    [Parameter(Mandatory=$true)][string]$ManifestSHA256,
    [Parameter(Mandatory=$true)][string]$BrokerSHA256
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


if ($Label -cnotmatch '^[0-9a-f]{16}$' -or $ManifestSHA256 -cnotmatch '^[0-9A-F]{64}$' -or
    $BrokerSHA256 -cnotmatch '^[0-9A-F]{64}$') {
    throw '[Qualification:Socket] Invalid broker identity or pin.'
}
$Root = "C:\Sandbox\Codex\Artifacts\gargantuan-3l-physical\$Label"
$RootItem = Get-Item -LiteralPath $Root -ErrorAction Stop
if (-not $RootItem.PSIsContainer -or ($RootItem.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    throw '[Qualification:Socket] Broker root is missing or redirected.'
}
$Manifest = Join-Path $Root 'broker-manifest.json'
if ((Get-FileHash -LiteralPath $Manifest -Algorithm SHA256).Hash -cne $ManifestSHA256) {
    throw '[Qualification:Socket] Broker manifest pin changed.'
}
Assert-WorkerBindingAccount
$TaskName = "Gargantuan3L-SocketBroker-$Label"
if (Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue) {
    throw '[Qualification:Socket] Broker task already exists.'
}
$Python = (Get-BoundTool 'WorkerInteractivePython')
$Broker = Join-Path $Root 'worker_socket_broker.py'
if ((Get-FileHash -LiteralPath $Broker -Algorithm SHA256).Hash -cne $BrokerSHA256) {
    throw '[Qualification:Socket] Broker source pin changed.'
}
$WorkerSid = ('*' + $MachineBinding.Endpoints.Worker.RestrictedSid + ':(OI)(CI)RX')
& icacls $Root /inheritance:r /grant:r ($WorkerAccount + ':(OI)(CI)F') '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F' $WorkerSid | Out-Null
if ($LASTEXITCODE -ne 0) { throw '[Qualification:Socket] Unable to protect broker root.' }
$Allowed = @('S-1-5-18', 'S-1-5-32-544', $MachineBinding.Endpoints.Worker.RestrictedSid,
             ([Security.Principal.NTAccount]$WorkerAccount).Translate([Security.Principal.SecurityIdentifier]).Value)
$Access = @((Get-Acl -LiteralPath $Root).Access)
if (@($Access | Where-Object { $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notin $Allowed }).Count -ne 0) {
    throw '[Qualification:Socket] Broker root has an unrelated access identity.'
}
$Config = Join-Path $Root 'server-broker.json'
$Package = Join-Path $Root 'physical-catalog.zip'
$ManifestItem = Get-Content -LiteralPath $Manifest -Raw | ConvertFrom-Json
if ((Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash -cne $ManifestItem.PackageSHA256) {
    throw '[Qualification:Socket] Broker package pin changed.'
}
$ToolRoot = Join-Path $Root 'broker-tool'
if (Test-Path -LiteralPath $ToolRoot) { throw '[Qualification:Socket] Protected broker tool already exists.' }
Expand-Archive -LiteralPath $Package -DestinationPath $ToolRoot
$Tool = Join-Path $ToolRoot 'physical-qualifier\qualifier.py'
if ((Get-FileHash -LiteralPath $Tool -Algorithm SHA256).Hash -cne $ManifestItem.ToolSHA256) {
    throw '[Qualification:Socket] Broker tool pin changed.'
}
foreach ($File in @($Manifest, $Broker, $Config, $Package)) {
    & icacls $File /inheritance:r /grant:r ($WorkerAccount + ':F') '*S-1-5-18:F' '*S-1-5-32-544:F' | Out-Null
    if ($LASTEXITCODE -ne 0) { throw '[Qualification:Socket] Unable to protect broker input.' }
}
& icacls $ToolRoot /inheritance:r /grant:r ($WorkerAccount + ':F') '*S-1-5-18:F' '*S-1-5-32-544:F' /T | Out-Null
if ($LASTEXITCODE -ne 0) { throw '[Qualification:Socket] Unable to protect broker tool.' }
$Repository = $MachineBinding.Paths.WorkerWorkspace
$Action = New-ScheduledTaskAction -Execute $Python -Argument "-B $Broker $Manifest $ManifestSHA256$PythonBindingArguments" -WorkingDirectory $Repository
$Principal = New-ScheduledTaskPrincipal -UserId $WorkerAccount -LogonType Interactive -RunLevel Limited
$Settings = New-ScheduledTaskSettingsSet -ExecutionTimeLimit (New-TimeSpan -Minutes 10)
Register-ScheduledTask -TaskName $TaskName -Action $Action -Principal $Principal -Settings $Settings | Out-Null
Start-ScheduledTask -TaskName $TaskName
Write-Output '[Qualification:Socket] Fixed one-run worker broker started.'
