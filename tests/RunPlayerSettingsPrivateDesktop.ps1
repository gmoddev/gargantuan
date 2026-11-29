param(
    [Parameter(Mandatory=$true)][string]$SourceRoot,
    [Parameter(Mandatory=$true)][string]$MachineBinding,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{64}$')][string]$MachineBindingSHA256,
    [Parameter(Mandatory=$true)][string]$Fixture,
    [ValidatePattern('^\d{2}$')][string]$Attempt='01',
    [ValidateSet('Prepare','Register','Interactive','Cleanup')][string]$Mode='Prepare'
)
$ProgressPreference='SilentlyContinue'
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition 'using System.Runtime.InteropServices; public static class PlayerSettingsErrorMode { [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint Mode); }'
[void][PlayerSettingsErrorMode]::SetErrorMode(0x8003)
$MachineBinding=[IO.Path]::GetFullPath($MachineBinding)
if(-not (Test-Path -LiteralPath $MachineBinding -PathType Leaf) -or
    (Get-FileHash -LiteralPath $MachineBinding -Algorithm SHA256).Hash.ToLowerInvariant() -cne $MachineBindingSHA256){
    throw '[Qualification:MachineBinding] Exact reviewed machine-binding manifest required'
}
$Binding=Get-Content -LiteralPath $MachineBinding -Raw | ConvertFrom-Json
$Fields=@('ApprovedForQualification','EvidenceRoot','PrivateDesktopHelper','Python','ReviewReason','SandboxRoot','Schema') | Sort-Object
if((@($Binding.PSObject.Properties.Name | Sort-Object) -join ',') -cne ($Fields -join ',') -or
    $Binding.Schema -cne 'GargantuanQualificationMachineBinding1' -or
    $Binding.ApprovedForQualification -isnot [bool] -or -not $Binding.ApprovedForQualification -or
    [string]::IsNullOrWhiteSpace($Binding.ReviewReason) -or $Binding.SandboxRoot -notmatch '^[A-Za-z]:[\/]'){
    throw '[Qualification:MachineBinding] Explicit reviewed machine roles and owned root required'
}
$Sandbox=[IO.Path]::GetFullPath($Binding.SandboxRoot).TrimEnd('\')+'\'
if($Sandbox.TrimEnd('\') -ceq [IO.Path]::GetPathRoot($Sandbox).TrimEnd('\')){
    throw '[Qualification:MachineBinding] A drive root is not an owned qualification sandbox'
}
function GetOwnedPath([string]$Path){
    $Value=[IO.Path]::GetFullPath($Path)
    if(-not $Value.StartsWith($Sandbox,[StringComparison]::OrdinalIgnoreCase) -or $Value.Contains('"')){
        throw '[Settings:PrivateDesktop] Path must remain inside the owned worker sandbox'
    }
    return $Value
}
$SourceRoot=GetOwnedPath $SourceRoot
$Fixture=GetOwnedPath $Fixture
$Script=GetOwnedPath "$SourceRoot/tests/RunPlayerSettingsPrivateDesktop.ps1"
$Runner=GetOwnedPath "$SourceRoot/tests/StandalonePlayerSettings.py"
$MachineBinding=GetOwnedPath $MachineBinding
$Python=GetOwnedPath $Binding.Python.Path
$Helper=GetOwnedPath $Binding.PrivateDesktopHelper.Path
foreach($Role in @($Binding.Python,$Binding.PrivateDesktopHelper)){
    if((@($Role.PSObject.Properties.Name | Sort-Object) -join ',') -cne 'Path,Sha256' -or
        $Role.Sha256 -cnotmatch '^[a-f0-9]{64}$' -or
        (Get-FileHash -LiteralPath (GetOwnedPath $Role.Path) -Algorithm SHA256).Hash.ToLowerInvariant() -cne $Role.Sha256){
        throw '[Qualification:MachineBinding] Exact original tool/helper role digest required'
    }
}
$EvidenceRoot=GetOwnedPath $Binding.EvidenceRoot
$Evidence=GetOwnedPath "$EvidenceRoot/Attempt$Attempt"
$TaskName="CreatorMaturityPlayerSettings$Attempt"
if($Mode -eq 'Cleanup'){
    $Task=Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue
    if($Task){
        if($Task.State -eq 'Running'){throw '[Settings:PrivateDesktop] Do not remove an active qualification task'}
        Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
    }
    Write-Output '[Settings:PrivateDesktop] Removed the completed owned scheduled task; evidence retained'
    exit 0
}
foreach($File in @($Script,$Runner,$Python,$Helper,"$Fixture/Fixture.json","$Fixture/Installed/GargantuanPlayer.exe")){
    if(-not (Test-Path -LiteralPath $File -PathType Leaf)){throw "[Settings:PrivateDesktop] Missing input $File"}
}
if(Test-Path -LiteralPath "$Fixture/GraphicalProfile"){
    throw '[Settings:PrivateDesktop] Graphical profile already exists; retain it and stage a fresh fixture'
}
if($Mode -eq 'Prepare'){
    Write-Output "[Settings:PrivateDesktop] Prepared Task=$TaskName Fixture=$Fixture Evidence=$Evidence"
    Write-Output '[Settings:PrivateDesktop] Explicit -Mode Register launches; -Mode Cleanup removes the completed task'
    exit 0
}
if($Mode -eq 'Interactive'){
    if(Test-Path -LiteralPath $Evidence){throw '[Settings:PrivateDesktop] Evidence attempt already exists'}
    [IO.Directory]::CreateDirectory($Evidence) | Out-Null
    [IO.Directory]::CreateDirectory("$Evidence/Temp") | Out-Null
    $env:PATH='C:/Windows/System32;C:/Windows'
    $env:TEMP="$Evidence/Temp"
    $env:TMP="$Evidence/Temp"
    $env:PYTHONDONTWRITEBYTECODE='1'
    $env:SDL_AUDIODRIVER='dummy'
    $Receipt=@{
        Version=1
        MachineBindingSHA256=$MachineBindingSHA256
        Desktop='Task-owned non-input desktop; no SwitchDesktop or global input'
        Worker=[Environment]::MachineName
        Fixture=$Fixture
        Source=$SourceRoot
        HelperSha256=(Get-FileHash -LiteralPath $Helper -Algorithm SHA256).Hash
        RunnerSha256=(Get-FileHash -LiteralPath $Runner -Algorithm SHA256).Hash
        PhysicalForegroundQualified=$false
        StartedUtc=[DateTime]::UtcNow.ToString('o')
    }
    $ExitCode=1
    try{
        # Interactive logon supplies the graphics session. The helper places the
        # entire bounded Python/Player process tree on its separate desktop.
        & $Python -B $Helper "$Evidence/Desktop" 400 $Python -B $Runner run `
            --fixture $Fixture --graphical --desktop-host ([Environment]::MachineName) `
            *> "$Evidence/Launcher.log"
        $ExitCode=$LASTEXITCODE
    }catch{
        [IO.File]::WriteAllText("$Evidence/LauncherFailure.txt",[string]$_)
    }finally{
        $Receipt.ExitCode=$ExitCode
        $Receipt.FinishedUtc=[DateTime]::UtcNow.ToString('o')
        $Receipt | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath "$Evidence/RunnerReceipt.json" -Encoding UTF8
        [IO.File]::WriteAllText("$Evidence/Runner.exit",[string]$ExitCode)
    }
    exit $ExitCode
}
if(Test-Path -LiteralPath $Evidence){throw '[Settings:PrivateDesktop] Evidence attempt already exists'}
if(Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue){throw '[Settings:PrivateDesktop] Task already registered'}
$User=(Get-CimInstance Win32_ComputerSystem).UserName
if(-not $User){throw '[Settings:PrivateDesktop] No logged-on interactive worker user'}
$Arguments="-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$Script`" -SourceRoot `"$SourceRoot`" -MachineBinding `"$MachineBinding`" -MachineBindingSHA256 $MachineBindingSHA256 -Fixture `"$Fixture`" -Attempt $Attempt -Mode Interactive"
$Action=New-ScheduledTaskAction -Execute 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -Argument $Arguments
$Principal=New-ScheduledTaskPrincipal -UserId $User -LogonType Interactive -RunLevel Limited
# The helper's 400s deadline retires its owned job before this outer limit.
$Settings=New-ScheduledTaskSettingsSet -Hidden -ExecutionTimeLimit (New-TimeSpan -Minutes 8) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName $TaskName -Action $Action -Principal $Principal -Settings $Settings | Out-Null
Start-ScheduledTask -TaskName $TaskName
Write-Output "[Settings:PrivateDesktop] Started Task=$TaskName Evidence=$Evidence"
