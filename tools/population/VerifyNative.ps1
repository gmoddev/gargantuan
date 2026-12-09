[CmdletBinding()]
param(
	[string]$OutputRoot = '',
	[switch]$Sanitizer,
	[switch]$RunBenchmark
)

$ErrorActionPreference = 'Stop'
$ProjectRoot = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (-not $OutputRoot) { $OutputRoot = Join-Path $ProjectRoot '.validation/population-native' }
$OutputRoot = [System.IO.Path]::GetFullPath($OutputRoot)
if ($Sanitizer -and $RunBenchmark) { throw '[AI:Native] Record performance in the optimized configuration, separately from sanitizer qualification.' }

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
	$Vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
	if (-not (Test-Path -LiteralPath $Vswhere)) { throw '[AI:Native] Existing Visual Studio toolchain was not found.' }
	$Installation = & $Vswhere -latest -products '*' -property installationPath
	if ($LASTEXITCODE -ne 0 -or -not $Installation) { throw '[AI:Native] Existing Visual Studio installation lookup failed.' }
	& (Join-Path $Installation 'Common7/Tools/Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
}
$Compiler = (Get-Command cl.exe -ErrorAction Stop).Source
$ConfigurationName = if ($Sanitizer) { 'asan' } else { 'release' }
$BuildRoot = Join-Path $OutputRoot $ConfigurationName
New-Item -ItemType Directory -Path $BuildRoot -Force | Out-Null
$Common = @('/nologo', '/std:c++latest', '/EHsc', '/W4', ('/I' + (Join-Path $ProjectRoot 'include')))
if ($Sanitizer) { $Common += @('/Od', '/Zi', '/fsanitize=address') } else { $Common += '/O2' }
$Sources = @((Join-Path $ProjectRoot 'src/population/PopulationRuntime.cpp'), (Join-Path $ProjectRoot 'src/population/GameplayZones.cpp'))
$PreviousAsan = $env:ASAN_OPTIONS
if (-not ('AI1.NativeErrorMode' -as [type])) {
	Add-Type -TypeDefinition 'namespace AI1 { public static class NativeErrorMode { [System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint Mode); } }'
}
# Process-local and inherited by child tools: unexpected native faults report an
# exit code instead of opening a Windows error dialog over another application.
$PreviousErrorMode = [AI1.NativeErrorMode]::SetErrorMode(3)

function Invoke-NativeTarget([string]$Target, [string]$Source) {
	$Executable = Join-Path $BuildRoot ($Target + '.exe')
	$Arguments = $Common + @($Source) + $Sources + @(('/Fo' + $BuildRoot + '/'), ('/Fd' + (Join-Path $BuildRoot ($Target + '.pdb'))), ('/Fe' + $Executable))
	& $Compiler @Arguments 2>&1 | Tee-Object -FilePath (Join-Path $BuildRoot ($Target + '-compile.log'))
	if ($LASTEXITCODE -ne 0) { throw ('[AI:Native] Compile failed: ' + $Target) }
	& $Executable | Tee-Object -FilePath (Join-Path $BuildRoot ($Target + '-result.log'))
	if ($LASTEXITCODE -ne 0) { throw ('[AI:Native] Workload failed: ' + $Target) }
}

try {
	if ($Sanitizer) { $env:ASAN_OPTIONS = 'abort_on_error=0:halt_on_error=1:exitcode=1' }
	Invoke-NativeTarget 'PopulationFoundationTests' (Join-Path $ProjectRoot 'tests/PopulationFoundationTests.cpp')
	if ($RunBenchmark) { Invoke-NativeTarget 'PopulationFoundationBenchmark' (Join-Path $ProjectRoot 'tests/PopulationFoundationBenchmark.cpp') }
	Write-Output ('[AI:Native] Passed ' + $ConfigurationName + '. Scope: population/zone mechanisms, not complete Engine, Lua, physical Characters, Studio, or networking.')
} finally {
	$env:ASAN_OPTIONS = $PreviousAsan
	[void][AI1.NativeErrorMode]::SetErrorMode($PreviousErrorMode)
}
