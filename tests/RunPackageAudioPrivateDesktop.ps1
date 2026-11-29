param(
    [Parameter(Mandatory=$true)][string]$SourceRoot,
    [Parameter(Mandatory=$true)][string]$MachineBinding,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-f0-9]{64}$')][string]$MachineBindingSHA256,
    [Parameter(Mandatory=$true)][string]$Project,
    [Parameter(Mandatory=$true)][string]$Packager,
    [Parameter(Mandatory=$true)][string]$Runtime,
    [Parameter(Mandatory=$true)][string]$Engine,
    [ValidatePattern('^\d{2}$')][string]$Attempt='01',
    [ValidateSet('Prepare','Register','Interactive','Cleanup')][string]$Mode='Prepare'
)
$ProgressPreference='SilentlyContinue'
$ErrorActionPreference='Stop'
Add-Type -TypeDefinition 'using System.Runtime.InteropServices; public static class PackageAudioErrorMode { [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint Mode); }'
[void][PackageAudioErrorMode]::SetErrorMode(0x8003)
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
    if(-not $Value.StartsWith($Sandbox,[StringComparison]::OrdinalIgnoreCase) -or $Value.Contains('"') -or $Value.Contains("`n") -or $Value.Contains("`r")){
        throw '[Audio:PrivateDesktop] Path must remain inside the owned worker sandbox'
    }
    return $Value
}
$SourceRoot=GetOwnedPath $SourceRoot
$Project=GetOwnedPath $Project
$Packager=GetOwnedPath $Packager
$Runtime=GetOwnedPath $Runtime
$Engine=GetOwnedPath $Engine
$Script=GetOwnedPath "$SourceRoot/tests/RunPackageAudioPrivateDesktop.ps1"
$Runner=GetOwnedPath "$SourceRoot/tests/StandalonePackageAudio.py"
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
$TaskName="CreatorMaturityPackageAudio$Attempt"
if($Mode -eq 'Cleanup'){
    $Task=Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue
    if($Task){
        if($Task.State -eq 'Running'){throw '[Audio:PrivateDesktop] Do not remove an active qualification task'}
        Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
    }
    Write-Output '[Audio:PrivateDesktop] Removed completed owned task; rendered PCM and evidence retained'
    exit 0
}
foreach($Path in @($Script,$Runner,$Python,$Helper,$Project,$Packager,$Runtime,$Engine)){
    if(-not (Test-Path -LiteralPath $Path)){throw "[Audio:PrivateDesktop] Missing input $Path"}
}
if(Test-Path -LiteralPath $Evidence){throw '[Audio:PrivateDesktop] Evidence attempt already exists'}
if($Mode -eq 'Prepare'){
    Write-Output "[Audio:PrivateDesktop] Prepared Task=$TaskName Evidence=$Evidence"
    Write-Output '[Audio:PrivateDesktop] Explicit -Mode Register launches; -Mode Cleanup removes the completed task'
    exit 0
}
if($Mode -eq 'Interactive'){
    [IO.Directory]::CreateDirectory("$Evidence/Temp") | Out-Null
    $env:PATH='C:/Windows/System32;C:/Windows'
    $env:TEMP="$Evidence/Temp"
    $env:TMP="$Evidence/Temp"
    $env:PYTHONDONTWRITEBYTECODE='1'
    $Receipt=@{
        Version=1
        MachineBindingSHA256=$MachineBindingSHA256
        Desktop='Task-owned non-input desktop; no SwitchDesktop or global input'
        Worker=[Environment]::MachineName
        Source=$SourceRoot
        HelperSha256=(Get-FileHash -LiteralPath $Helper -Algorithm SHA256).Hash
        RunnerSha256=(Get-FileHash -LiteralPath $Runner -Algorithm SHA256).Hash
        PhysicalSpeakerMeasured=$false
        StartedUtc=[DateTime]::UtcNow.ToString('o')
    }
    $ExitCode=1
    try{
        & $Python -B $Helper "$Evidence/Desktop" 240 $Python -B $Runner `
            --project $Project --packager $Packager --runtime $Runtime --engine $Engine --output "$Evidence/Qualification" `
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
if(Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue){throw '[Audio:PrivateDesktop] Task already registered'}
$User=(Get-CimInstance Win32_ComputerSystem).UserName
if(-not $User){throw '[Audio:PrivateDesktop] No logged-on interactive worker user'}
$Arguments="-NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$Script`" -SourceRoot `"$SourceRoot`" -MachineBinding `"$MachineBinding`" -MachineBindingSHA256 $MachineBindingSHA256 -Project `"$Project`" -Packager `"$Packager`" -Runtime `"$Runtime`" -Engine `"$Engine`" -Attempt $Attempt -Mode Interactive"
$Action=New-ScheduledTaskAction -Execute 'C:\Windows\System32\WindowsPowerShell\v1.0\powershell.exe' -Argument $Arguments
$Principal=New-ScheduledTaskPrincipal -UserId $User -LogonType Interactive -RunLevel Limited
# The existing private-desktop helper owns the full process tree and a 240s deadline.
$Settings=New-ScheduledTaskSettingsSet -Hidden -ExecutionTimeLimit (New-TimeSpan -Minutes 6) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries
Register-ScheduledTask -TaskName $TaskName -Action $Action -Principal $Principal -Settings $Settings | Out-Null
Start-ScheduledTask -TaskName $TaskName
Write-Output "[Audio:PrivateDesktop] Started Task=$TaskName Evidence=$Evidence"
