# Standard Release

**Choose Release and Build.** Studio and the CLI ask the same Engine exporter to compile game Luau at O0 with minimal diagnostics. Standard needs no project distribution policy, key, review, separate operator or private release service. Studio Play, authoring buffers, hot reload and Development retain their own behavior.

## Build an ordinary game

In a Studio paired with an Engine advertising `StandardReleaseV1`, open **File → Package game**, choose a fresh destination and keep **Release → Standard Release → Offline Player**. **View scripts** is optional. **Build and Run** starts the verified offline Player. An older Engine pairing must be updated for Release. Studio continues to offer Development.

On a supported Windows x64 installation, run the following from the directory containing the build tools. Use an existing parent directory outside your project and SDK.

```powershell
$Log = & .\gargantuan-packager.exe build --project D:\Games\Valley --output D:\Packages\Valley
$Log
if ($LASTEXITCODE -ne 0) { throw 'Export failed' }
$Build = $Log | Where-Object { $_.StartsWith('{') } | ConvertFrom-Json
if ($Build.Ok -ne $true -or $Build.ReleaseMode -cne 'Standard') { throw 'Unexpected export result' }
& D:\Packages\Valley\GargantuanPlayer.exe
```

The default CLI configuration is Release. `--configuration Release --release-mode Standard` is equivalent. The installed Player starts directly, including after relocation. For an independent check, retain the original producer receipt outside the game and pass its digest to the validator.

```powershell
& .\gargantuan-packager.exe validate D:\Packages\Valley --expected-manifest-sha256 $Build.ManifestSha256
if ($LASTEXITCODE -ne 0) { throw 'Package validation failed' }
```

A digest calculated from the recipient's own folder cannot establish who produced it. The generic validator has no trusted game identity by default. A generic Player from another SDK is also insufficient. Deploy the complete output together. Keep the executable, native libraries and installer under the same access controls as your other executable code.

## Choose the recipient before sharing

| Recipient | CLI | What goes into this package |
| --- | --- | --- |
| A player who runs the whole game locally | `--target OfflinePlayer` or omit the target | Full game, application, local authority and assets, including unused or future content |
| A player connecting to your server | `--target DistributedPlayer` | Native client projection, eligible application and GUI scripts, explicitly shared assets |
| A trusted server operator | `--target DedicatedServer` | Server runtime and authoritative game, including private content. No Player application template |

Compile-only delivery does not make a secret safe on a customer's machine. Put confidential authority and private data exclusively on the server. Remove unreleased assets from offline projects. A downloadable Server gives its recipient the server files.

For a network pair, save and reopen a legacy project to persist every script ID. Use a matching GNS-enabled Player SDK and the Server SDK. Keep the same ProjectId, scene, script IDs and shared assets across both exports. Standard uses ProjectId for the pair's session identity unless `.gargantuan/runtime-distribution.json` specifies a valid `SessionIdentity`. Use a distinct persisted session identity to separate compatibility generations. Explicitly list the client assets and their dependencies in `.gargantuan/package-audience.json`, even for an empty list.

```json
{"Version":1,"SharedAssets":[]}
```

```powershell
.\gargantuan-packager.exe build --project D:\Games\Valley --output D:\Packages\Client --target DistributedPlayer
.\gargantuan-packager.exe build --project D:\Games\Valley --output D:\Packages\Server --target DedicatedServer
```

The older `--audience DistributedPlayer` and explicit Server `--runtime` select their respective roles. Contradictory requests fail. The paired Studio shell only exposes its qualified targets. Use CLI or the EditorHost protocol for additional roles. Never hand out an offline package in place of a client.

## When to change modes

| Choice | Explicit request | Result and constraints |
| --- | --- | --- |
| Standard Release | Release, no mode | Compiled and Minimal for every eligible game script. Uses a bound native host. |
| Share source | `--release-mode Source` | Legacy snapshot with readable scripts and supported PreRun. Choose this deliberately for recipients entitled to source. |
| Managed source | `--release-mode Source --distribution <Request.json>` | Open or mixed policies can retain source. Bind any compiled artifacts to a trusted manifest or publisher. |
| Advanced | `--release-mode Advanced --distribution <Request.json>` | Custom diagnostics, publisher or key settings. Readable script rules are refused. Provision runtime trust and any required keys separately. |
| Strict Commercial | `--release-mode StrictCommercial --distribution <Request.json>` | Saved review candidate. Requires a matching channel request and role policy. Use the [private review workflow](CommercialRelease.md) for approval and verification of the actual installation. |
| Development | `--configuration Development` with no release mode | Retains authoring-friendly behavior and may contain readable source. |

The v1 `CommercialCandidate` request itself is an explicit Strict selection for existing callers. Conflicting modes and incomplete Strict requests fail. Never retry a failed Strict request by omitting it. A Studio draft by itself confers no release or launch authority.

## Keep existing worlds compatible

Before replacing a game, back up saves and retain the complete installed version. For an offline application, record the original world's fingerprint with `GargantuanPlayer.exe --headless --inspect-world-contract` from its original package. Supply its usual trust settings if required. Repeat with the new build and verify a copy of a real save.

An undeclared world compares the gameplay snapshot **before** script source is removed. Changing only the menu or switching to compiled delivery with the same captured gameplay bytes should keep the fingerprint. Changing a gameplay script, including a comment, can require adoption. Unstable script IDs and other changes to serialized data can also change the fingerprint. Earlier managed builds could compare only the stripped file. A different legacy fingerprint requires review. Preserve the original save and follow the [world compatibility rules](../../docs/adr/WorldSaveCompatibility.md) before declaring a predecessor or migrating data. Never copy an old digest into a new manifest.

## Fix a refused export

- **ReadableSource or InvalidReleaseScript**. Review project defaults, target, groups and per-script overrides, including scripts beyond the first preview page. Use Compiled and Minimal for Standard. Choose Share source only when readable delivery is intended.
- **CompilationFailed**. Locate the script ID, fix the Luau error and rebuild. The exporter never substitutes readable source. Compiled exports require native schema without readable PreRun.
- **GeneratedSourceIds or SaveScriptIds**. An older offline game can compile with temporary IDs. Save and reopen before reproducibility checks, network export or strict review. Export never writes an identity back into the authoring project.
- **ReleaseAsset**. Reimport stale or missing assets, check canonical artifacts and explicitly share dependencies needed by the client. Last-known-good stale content remains a Development option.
- **MissingReleaseTemplate, ReleaseInventory or MissingReleaseMaterial**. Reinstall the complete SDK with its role-specific inventory, exact runtime modules, shaders, dependency notices and source route. Do not edit a receipt to silence the check.
- **InvalidReleaseTemplate or ReleaseBinding**. Use matching unsigned export templates. Install updates and rollbacks as whole verified builds. Standard v1 does not support subsequent in-place changes such as signing the exported executable. Use a qualified, independently provisioned Advanced deployment when the native host must stay unchanged.

## What the warnings mean

An **internal use only** build is suitable for local testing. Before sharing, switch to an externally distributable SDK with matching Engine source or tested recipient retrieval instructions. Keep `notices/` intact. Check that the exact source revision is available to your recipients and preserve the platform prerequisites and third-party material described in [runtime release licensing](RuntimeReleaseLicensing.md).

The 17 readable Engine runtime modules, Engine source kit and notices are expected components. They are separate from authored game scripts. Standard protects against incidental inclusion of script source fields. Bytecode can retain constants, strings and behavior. Arbitrary game data can itself contain text. Verify your own asset, audio, font, code and attribution rights. Standard does not decide legal rights, sign a store build, enforce entitlements or prevent redistribution.

## Verify the change

Run `tests/StandardRelease.py --tools <ReleaseTools>` using Python 3.11 or later. Add `--network` for GNS and `--require-covered-source` for the external SDK. The paired tests compare every file, role, receipt and diagnostic code, then exercise negative cases, native launches and replacement. See the [format contract](../../docs/protocols/Runtime-Distribution-Package-v4.md) and [design decision](../../docs/adr/Standard-Release-1.md) for the trust boundary.
