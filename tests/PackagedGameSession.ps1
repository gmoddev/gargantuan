param(
	[Parameter(Mandatory = $true)][string]$Packager,
	[Parameter(Mandatory = $true)][string]$PlayerRuntimeDistribution,
	[Parameter(Mandatory = $true)][string]$ServerRuntimeDistribution,
	[Parameter(Mandatory = $true)][string]$ProjectRoot,
	[string]$GraphicalClient = 'OFF'
)

$ErrorActionPreference = 'Stop'
$TestRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("gps-{0}-{1}" -f $PID, [Guid]::NewGuid().ToString('N').Substring(0, 8))
$PlayerPackageRoot = Join-Path $TestRoot 'PlayerPackage'
$ServerPackageRoot = Join-Path $TestRoot 'ServerPackage'
$FixtureRoot = Join-Path $TestRoot 'FirstCompleteGame'
$ServerProcess = $null
$ClientProcess = $null

function Start-RuntimeProcess {
	param(
		[Parameter(Mandatory = $true)][string]$Executable,
		[Parameter(Mandatory = $true)][string]$WorkingDirectory,
		[string[]]$Arguments
	)
	try {
		$StartInfo = [System.Diagnostics.ProcessStartInfo]::new()
		$StartInfo.FileName = $Executable
		$StartInfo.WorkingDirectory = $WorkingDirectory
		$StartInfo.UseShellExecute = $false
		$StartInfo.CreateNoWindow = $true
		$StartInfo.RedirectStandardOutput = $true
		$StartInfo.RedirectStandardError = $true
		$StartInfo.Arguments = ($Arguments | ForEach-Object { '"' + $_.Replace('"', '\"') + '"' }) -join ' '
		return [System.Diagnostics.Process]::Start($StartInfo)
	} catch {
		throw "Packaged player process start failed: $($_.Exception.Message) $($_.ScriptStackTrace)"
	}
}

try {
	New-Item -ItemType Directory -Path $TestRoot | Out-Null
	Copy-Item -LiteralPath $ProjectRoot -Destination $FixtureRoot -Recurse -Force
	$ProjectDocumentPath = Join-Path $FixtureRoot '.gargantuan\project.instance.json'
	$ProjectDocument = Get-Content -LiteralPath $ProjectDocumentPath -Raw | ConvertFrom-Json
	$GameScripts = $ProjectDocument.Children | Where-Object { $_.Name -eq 'GameScripts' -and $_.ClassName -eq 'Folder' } | Select-Object -First 1
	$ScriptTemplate = $GameScripts.Children | Where-Object { $_.Name -eq 'RoundManager' -and $_.ClassName -eq 'Script' } | Select-Object -First 1
	if (-not $GameScripts -or -not $ScriptTemplate) {
		throw 'FirstCompleteGame script fixture is unavailable'
	}
	$ServerScript = $ScriptTemplate | ConvertTo-Json -Depth 100 -Compress | ConvertFrom-Json
	$ServerScript.Name = 'NetworkSessionServerProof'
	$ServerScript.Properties | Add-Member -Force -NotePropertyName SourceId -NotePropertyValue @{String='6fe96230b6c0418286f938794ac2b850'}
	$ServerScript.Properties.RunContext.EnumItem[1] = 'Server'
	$ServerScript.Properties.Source.String = @'
local CharacterControl = game:GetService("CharacterControlService")
local Players = game:GetService("Players")
local RunService = game:GetService("RunService")
local Workspace = game:GetService("Workspace")

local RelevanceTick = 0
local RelevanceNpc = nil
local RelevancePrimed = false
local RelevanceEntered = false
local RelevanceLeft = false
local RelevanceReentered = false

assert(CharacterControl:RegisterAction(
	"PackageLunge",
	"asset://d9d9e9649adbad59588d137c2a642e1d",
	0.5,
	Vector3.new(0.9, 0, 0),
	0,
	true
))
CharacterControl:SetActionPolicy(function(Player, Character, ActionName)
	local Accepted = ActionName == "PackageLunge" and Player.Character == Character
	if Accepted then
		Character:SetAttribute("PackageActionAuthorized", true)
	end
	return Accepted
end)

local function PrepareCharacter(Character)
	local Rig = Instance.new("MeshPart")
	Rig.Name = "PackageSessionRig"
	Rig.Mesh = "asset://d549080bd1e64aaee8041f4ece3e9f75"
	Rig.Anchored = true
	Rig.CanCollide = false
	Rig.CanTouch = false
	Rig.Size = Vector3.new(2, 2, 2)
	Rig.CFrame = Character.CFrame
	Rig.Parent = Character
	local Animator = Instance.new("Animator")
	Animator.Name = "PackageSessionAnimator"
	Animator.Parent = Rig
end
local function PreparePlayer(Player)
	Player.CharacterAdded:Connect(PrepareCharacter)
	if Player.Character then
		PrepareCharacter(Player.Character)
	end
end
Players.PlayerAdded:Connect(PreparePlayer)
Players.PlayerRemoving:Connect(function()
	print("[Package:SessionProof] server-player-removed")
end)
for _, Player in Players:GetPlayers() do
	PreparePlayer(Player)
end
RunService.PostSimulation:Connect(function()
	RelevanceTick += 1
	RelevanceNpc = RelevanceNpc or Workspace:FindFirstChild("RootMotionOpenNpc", true)
	local SessionPlayers = Players:GetPlayers()
	local SessionCharacter = #SessionPlayers > 0 and SessionPlayers[1].Character or nil
	if RelevanceNpc and not RelevancePrimed then
		RelevanceNpc.Position = Vector3.new(5000, 6, 0)
		RelevancePrimed = true
	elseif RelevanceNpc and SessionCharacter and RelevanceTick >= 60 and not RelevanceEntered then
		RelevanceNpc.Position = SessionCharacter.Position + Vector3.new(64, 0, 0)
		RelevanceEntered = true
	elseif RelevanceNpc and RelevanceEntered and RelevanceTick >= 100 and not RelevanceLeft then
		RelevanceNpc.Position = Vector3.new(6000, 6, 0)
		RelevanceLeft = true
	elseif RelevanceNpc and SessionCharacter and RelevanceLeft and RelevanceTick >= 140 and not RelevanceReentered then
		RelevanceNpc.Position = SessionCharacter.Position + Vector3.new(64, 0, 0)
		RelevanceReentered = true
	end
	for _, Player in Players:GetPlayers() do
		local Character = Player.Character
		if Character and Character:FindFirstChild("PackageSessionRig") == nil then
			PrepareCharacter(Character)
		end
		if Character and math.abs(Character.Position.Z) > 0.25 then
			Character:SetAttribute("PackageServerMoved", true)
		end
	end
end)
'@
	$ClientScript = $ScriptTemplate | ConvertTo-Json -Depth 100 -Compress | ConvertFrom-Json
	$ClientScript.Name = 'NetworkSessionClientProof'
	$ClientScript.Properties | Add-Member -Force -NotePropertyName SourceId -NotePropertyValue @{String='6fe96230b6c0418286f938794ac2b851'}
	$ClientScript.Properties.RunContext.EnumItem[1] = 'Client'
	$ClientScript.Properties.Source.String = @'
local CharacterControl = game:GetService("CharacterControlService")
local Players = game:GetService("Players")
local RunService = game:GetService("RunService")
local Workspace = game:GetService("Workspace")

assert(CharacterControl:RegisterAction(
	"PackageLunge",
	"asset://d9d9e9649adbad59588d137c2a642e1d",
	0.5,
	Vector3.new(0.9, 0, 0),
	0,
	true
))
local Resolved = false
local Ended = false
local Requested = false
local Reported = false
local InitialPosition = nil
local RelevanceStage = 0
CharacterControl.ActionResolved:Connect(function(_, ActionName, Accepted)
	if ActionName == "PackageLunge" and Accepted then
		Resolved = true
	end
end)
CharacterControl.ActionEnded:Connect(function(_, ActionName)
	if ActionName == "PackageLunge" then
		Ended = true
	end
end)
RunService.PostSimulation:Connect(function()
	local LocalPlayer = Players.LocalPlayer
	local Character = LocalPlayer and LocalPlayer.Character
	if Character == nil then
		return
	end
	InitialPosition = InitialPosition or Character.Position
	if not Requested and Character:GetAttribute("PackageServerMoved") == true then
		Requested = CharacterControl:RequestAction("PackageLunge")
	end
	local RelevanceNpc = Workspace:FindFirstChild("RootMotionOpenNpc", true)
	if RelevanceStage == 0 and RelevanceNpc == nil then
		RelevanceStage = 1
	elseif RelevanceStage == 1 and RelevanceNpc ~= nil then
		RelevanceStage = 2
	elseif RelevanceStage == 2 and RelevanceNpc == nil then
		RelevanceStage = 3
	elseif RelevanceStage == 3 and RelevanceNpc ~= nil then
		RelevanceStage = 4
	end
	local RemoteCharacters = 0
	for _, Object in Workspace:GetDescendants() do
		if Object ~= Character and Object:IsA("KinematicCharacter") then
			RemoteCharacters += 1
		end
	end
	local Step = 9
	if Character:GetAttribute("PackageServerMoved") == true then
		Step = 11
	end
	if Requested then
		Step = 12
	end
	if Resolved then
		Step = 1
		if Ended then
			Step = 2
			if Character:GetAttribute("PackageActionAuthorized") == true then
				Step = 3
				if Character:GetAttribute("PackageServerMoved") == true then
					Step = 4
					if Character.Position.X > InitialPosition.X + 0.4 then
						Step = 5
						Step = 6
						if RemoteCharacters >= 2 and RelevanceStage == 4 then
							Step = 7
						end
					end
				end
			end
		end
	end
	CharacterControl:SetAttribute("SessionSmokeStep", Step)
	if not Reported
		and Step == 7
	then
		Reported = true
		CharacterControl:SetAttribute("SessionSmokeComplete", true)
	end
end)
'@
	$GameScripts.Children = @($GameScripts.Children) + @($ServerScript, $ClientScript)
	$ProjectJson = $ProjectDocument | ConvertTo-Json -Depth 100 -Compress
	[System.IO.File]::WriteAllText($ProjectDocumentPath, $ProjectJson, [System.Text.UTF8Encoding]::new($false))

	# The catalog of this public test fixture is intentionally shared in its entirety.
	$AssetCatalog = Get-Content -LiteralPath (Join-Path $FixtureRoot '.gargantuan\assets\catalog.json') -Raw | ConvertFrom-Json
	$PolicyJson = @{Version = 1; SharedAssets = @($AssetCatalog.Assets.AssetId)} | ConvertTo-Json -Compress
	[System.IO.File]::WriteAllText((Join-Path $FixtureRoot '.gargantuan\package-audience.json'),
		$PolicyJson, [System.Text.UTF8Encoding]::new($false))
	$BuildLog = & $Packager build --project $FixtureRoot --output $PlayerPackageRoot --runtime $PlayerRuntimeDistribution --configuration Release --audience DistributedPlayer
	if ($LASTEXITCODE -ne 0) {
		throw "Player packager exited with $LASTEXITCODE"
	}
	$BuildLog | Write-Output
	$Receipt = $BuildLog | Where-Object { $_.StartsWith('{') } | ConvertFrom-Json
	if ($Receipt.ReleaseMode -cne 'Standard' -or $Receipt.Target -cne 'DistributedPlayer' -or
		$Receipt.ManifestSha256 -cnotmatch '^[a-f0-9]{64}$') { throw 'Missing Standard Distributed Player build receipt' }
	& $Packager validate $PlayerPackageRoot --audience DistributedPlayer --expected-manifest-sha256 $Receipt.ManifestSha256
	if ($LASTEXITCODE -ne 0) {
		throw "Distributed Player package validation exited with $LASTEXITCODE"
	}
	$StartupCode = Get-Content -LiteralPath (Join-Path $PlayerPackageRoot 'content\client-code.json') -Raw | ConvertFrom-Json
	$ScriptNames = @($StartupCode.Code | ForEach-Object { $_.Path[-1] })
	if ($ScriptNames -notcontains 'NetworkSessionClientProof' -or $ScriptNames -contains 'NetworkSessionServerProof') {
		throw 'Distributed Player did not contain the expected test fixture code'
	}
	& $Packager build --project $FixtureRoot --output $ServerPackageRoot --runtime $ServerRuntimeDistribution --configuration Release
	if ($LASTEXITCODE -ne 0) {
		throw "Server packager exited with $LASTEXITCODE"
	}

	$Player = Join-Path $PlayerPackageRoot 'GargantuanPlayer.exe'
	$Server = Join-Path $ServerPackageRoot 'GargantuanServer.exe'
	$Port = 40000 + ($PID % 1000)
	$Endpoint = "127.0.0.1:$Port"
	$ServerProcess = Start-RuntimeProcess -Executable $Server -WorkingDirectory $ServerPackageRoot -Arguments @('--bind', $Endpoint, '--session-smoke', '--reliable-mode', 'POOLED_SERVICE', '--max-ticks', '360')
	# Smoke profiling can exceed redirected pipe capacity before either host
	# exits. Drain both streams concurrently, as in the official Node vertical.
	$ServerOutputRead = $ServerProcess.StandardOutput.ReadToEndAsync()
	$ServerErrorRead = $ServerProcess.StandardError.ReadToEndAsync()
	Start-Sleep -Milliseconds 300
	$ClientArguments = @('--connect', $Endpoint, '--session-smoke', '--max-frames', '240')
	if ($GraphicalClient -ne 'ON') {
		$ClientArguments = @('--headless') + $ClientArguments
	}
	$ClientProcess = Start-RuntimeProcess -Executable $Player -WorkingDirectory $PlayerPackageRoot -Arguments $ClientArguments
	$ClientOutputRead = $ClientProcess.StandardOutput.ReadToEndAsync()
	$ClientErrorRead = $ClientProcess.StandardError.ReadToEndAsync()
	if (-not $ClientProcess.WaitForExit(20000)) {
		Stop-Process -Id $ClientProcess.Id -Force
		throw 'Packaged game-session client timed out'
	}
	$ClientOutput = $ClientOutputRead.GetAwaiter().GetResult() + $ClientErrorRead.GetAwaiter().GetResult()
	if ($ClientProcess.ExitCode -ne 0) {
		$ClientDiagnostic = $ClientErrorRead.GetAwaiter().GetResult()
		$ServerDiagnostic = if ($ServerProcess.HasExited) { $ServerErrorRead.GetAwaiter().GetResult() } else { '' }
		throw "Packaged client session proof failed: client=$($ClientProcess.ExitCode) output=$ClientOutput clientError=$ClientDiagnostic serverError=$ServerDiagnostic"
	}
	if (-not $ServerProcess.WaitForExit(20000)) {
		Stop-Process -Id $ServerProcess.Id -Force
		throw 'Packaged game-session server timed out'
	}
	$ServerOutput = $ServerOutputRead.GetAwaiter().GetResult() + $ServerErrorRead.GetAwaiter().GetResult()
	if ($ServerProcess.ExitCode -ne 0) {
		throw "Packaged server session proof failed: server=$($ServerProcess.ExitCode) output=$ServerOutput"
	}
	if (-not $ServerOutput.Contains('contract=POOLED_CORRECTNESS_V1 native_capacity=separate native_arbitration=1 latency_guarantee=0')) {
		throw 'Packaged session did not execute the process-isolated native capacity/arbitration composition'
	}
	Write-Output ("[Package:Session] packaged GNS server/{0} client bootstrap passed" -f $(
		if ($GraphicalClient -eq 'ON') { 'graphical' } else { 'headless' }
	))
} finally {
	if ($ClientProcess -and -not $ClientProcess.HasExited) {
		Stop-Process -Id $ClientProcess.Id -Force
	}
	if ($ServerProcess -and -not $ServerProcess.HasExited) {
		Stop-Process -Id $ServerProcess.Id -Force
	}
	$ResolvedTemp = [System.IO.Path]::GetFullPath([System.IO.Path]::GetTempPath())
	$ResolvedTest = [System.IO.Path]::GetFullPath($TestRoot)
	if ($ResolvedTest.StartsWith($ResolvedTemp, [System.StringComparison]::OrdinalIgnoreCase) -and
		[System.IO.Path]::GetFileName($ResolvedTest).StartsWith('gps-')) {
		Remove-Item -LiteralPath $ResolvedTest -Recurse -Force -ErrorAction SilentlyContinue
	}
}
