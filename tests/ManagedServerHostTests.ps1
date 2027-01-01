param(
	[Parameter(Mandatory = $true)][string]$Packager,
	[Parameter(Mandatory = $true)][string]$ServerRuntimeDistribution,
	[Parameter(Mandatory = $true)][string]$ProjectRoot,
	[Parameter(Mandatory = $true)][string]$ManagedHostTests
)

$ErrorActionPreference = 'Stop'
$TestRoot = Join-Path ([System.IO.Path]::GetTempPath()) ("gmsh-{0}-{1}" -f $PID, [Guid]::NewGuid().ToString('N').Substring(0, 8))
$PackageRoot = Join-Path $TestRoot 'ServerPackage'
$RuntimeFixture = Join-Path $TestRoot 'ServerRuntime'
try {
	New-Item -ItemType Directory -Path $TestRoot | Out-Null
	# The package loader rejects undeclared files. Put the test host in a private
	# copy of the ordinary runtime distribution, then let Packager hash it.
	Copy-Item -LiteralPath $ServerRuntimeDistribution -Destination $RuntimeFixture -Recurse
	$RuntimeHost = Join-Path $RuntimeFixture 'GargantuanServer.exe'
	if (-not (Test-Path -LiteralPath $RuntimeHost)) { throw 'Server runtime executable is missing' }
	Copy-Item -LiteralPath $ManagedHostTests -Destination $RuntimeHost -Force
	# This private test SDK owns its synthetic Server host. Declare its exact digest in both SDK receipts.
	# The Windows PowerShell CTest child may not expose the Get-FileHash function.
	$Hasher = [Security.Cryptography.SHA256]::Create()
	try {
		$Stream = [IO.File]::OpenRead((Get-Item -LiteralPath $ManagedHostTests).FullName)
		try {
			$HostDigest = [BitConverter]::ToString($Hasher.ComputeHash($Stream)).Replace('-', '').ToLowerInvariant()
		} finally {
			$Stream.Dispose()
		}
	} finally {
		$Hasher.Dispose()
	}
	foreach ($Name in @('release-template.json', 'runtime-distribution-capability.json')) {
		$File = Join-Path $RuntimeFixture $Name
		$Receipt = Get-Content -LiteralPath $File -Raw | ConvertFrom-Json
		if ($Name -eq 'release-template.json') { $Receipt.Files.'GargantuanServer.exe'[1] = $HostDigest }
		else { $Receipt.ExecutableSha256 = $HostDigest }
		[IO.File]::WriteAllText($File, ($Receipt | ConvertTo-Json -Depth 5 -Compress), [Text.UTF8Encoding]::new($false))
	}
	& $Packager build --project $ProjectRoot --output $PackageRoot --runtime $RuntimeFixture --configuration Release
	if ($LASTEXITCODE -ne 0) { throw 'Managed host fixture package build failed' }
	$TestExecutable = Join-Path $PackageRoot 'GargantuanServer.exe'
	$CaseIndex = 0
	foreach ($Case in @('ReadyDrain', 'AuthorityLoss', 'RevokedDrain', 'NeverReady', 'ListenerUnavailable', 'PreReady', 'MissingProvider', 'MissingLifecycle', 'InsecureOverride')) {
		$Port = 41000 + ($PID % 1000) + $CaseIndex
		$CaseIndex++
		$ListenerSocket = $null
		try {
			if ($Case -eq 'ListenerUnavailable') {
				$ListenerSocket = [Net.Sockets.Socket]::new(
					[Net.Sockets.AddressFamily]::InterNetwork,
					[Net.Sockets.SocketType]::Dgram,
					[Net.Sockets.ProtocolType]::Udp)
				$ListenerSocket.ExclusiveAddressUse = $true
				$ListenerSocket.Bind([Net.IPEndPoint]::new([Net.IPAddress]::Loopback, 0))
				$Port = ([Net.IPEndPoint]$ListenerSocket.LocalEndPoint).Port
			}
			$StartInfo = [System.Diagnostics.ProcessStartInfo]::new()
			$StartInfo.FileName = $TestExecutable
			$StartInfo.WorkingDirectory = $PackageRoot
			$StartInfo.UseShellExecute = $false
			$StartInfo.CreateNoWindow = $true
			$StartInfo.RedirectStandardOutput = $true
			$StartInfo.RedirectStandardError = $true
			$StartInfo.Arguments = ('"{0}" --bind "127.0.0.1:{1}" --max-ticks 400' -f $Case, $Port)
			if ($Case -eq 'InsecureOverride') { $StartInfo.Arguments += ' --allow-insecure-development-network' }
			$Process = [System.Diagnostics.Process]::Start($StartInfo)
			try {
				$StandardOutput = $Process.StandardOutput.ReadToEndAsync()
				$StandardError = $Process.StandardError.ReadToEndAsync()
				if (-not $Process.WaitForExit(20000)) {
					$Process.Kill()
					[void]$Process.WaitForExit(5000)
					throw 'Managed host fixture timed out'
				}
				$Output = $StandardOutput.GetAwaiter().GetResult()
				$ErrorOutput = $StandardError.GetAwaiter().GetResult()
				if ($Case -eq 'NeverReady' -and
					@($ErrorOutput -split '\r?\n') -cnotcontains 'GargantuanServer stopped because packaged runtime startup failed: managed server authority or readiness expired') {
					throw ("Managed host fixture NeverReady did not report the readiness deadline: Exit={0} Out={1} Err={2}" -f
						$Process.ExitCode, $Output, $ErrorOutput)
				}
				if ($Case -eq 'ListenerUnavailable' -and
					@($ErrorOutput -split '\r?\n') -cnotcontains 'GargantuanServer stopped because packaged runtime startup failed: server game-session endpoint failed to start') {
					throw ("Managed host fixture ListenerUnavailable did not report the bind failure: Exit={0} Out={1} Err={2}" -f
						$Process.ExitCode, $Output, $ErrorOutput)
				}
				if ($Case -eq 'RevokedDrain' -and
					@($ErrorOutput -split '\r?\n') -cnotcontains '[Runtime:ManagedServer] reason=authority-lost') {
					throw ("Managed host fixture RevokedDrain did not report authority loss: Exit={0} Out={1} Err={2}" -f
						$Process.ExitCode, $Output, $ErrorOutput)
				}
				if ($Process.ExitCode -ne 0 -or -not $Output.Contains('[Runtime:ManagedServerTest] lifecycle case passed')) {
					throw ("Managed host fixture {0} failed: Exit={1} Out={2} Err={3}" -f $Case, $Process.ExitCode, $Output, $ErrorOutput)
				}
				$DiagnosticLines = @($Output -split '\r?\n' | Where-Object {
					$_.StartsWith('[Runtime:ManagedServerTest] case=', [StringComparison]::Ordinal)
				})
				$DiagnosticPattern = '^\[Runtime:ManagedServerTest\] case=' + [Regex]::Escape($Case) +
					' result=[0-9]{1,2} listening=[0-9]{1,3} draining=[0-9]{1,3}' +
					' session_stopped=[01] session_stopped_after_drain=[01] stopped_after_session=[01]' +
					' stopped=[0-9]{1,3}' +
					' evidence=[01] drained_before_stop=[01] ready_acknowledged=[01]' +
					' elapsed_ms=[0-9]{1,8} startup_budget_ms=6000 expected=1$'
				if ($DiagnosticLines.Count -ne 1 -or $DiagnosticLines[0].Length -gt 512 -or
					$DiagnosticLines[0] -cnotmatch $DiagnosticPattern) {
					if ($DiagnosticLines.Count -gt 0) {
						$RejectedLine = $DiagnosticLines[0]
						Write-Output $RejectedLine.Substring(0, [Math]::Min(512, $RejectedLine.Length))
					}
					throw ("Managed host fixture {0} did not produce one bounded successful case diagnostic" -f $Case)
				}
				Write-Output $DiagnosticLines[0]
			} finally {
				$Process.Dispose()
			}
		} finally {
			if ($null -ne $ListenerSocket) { $ListenerSocket.Dispose() }
		}
	}
	Write-Output '[Runtime:ManagedServerTest] all packaged lifecycle cases passed'
} finally {
	if (Test-Path -LiteralPath $TestRoot) { Remove-Item -LiteralPath $TestRoot -Recurse -Force }
}
