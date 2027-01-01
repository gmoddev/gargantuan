# Strict Commercial candidate review v1

Use this **private, offline** procedure for a closed game on an immutable Windows x64 release worker. A successful check establishes which reviewed bytes reached one installed game directory. Publication, platform signing, rights decisions and permission to run the game remain separate.

## Choose the recipient first

| Requested target | Runtime | Content to review |
| --- | --- | --- |
| `OfflinePlayer` | Player, Trusted | Full saved game, including local authority scripts and unshared assets |
| `DistributedPlayer` | Player, DistributedPlayer | Native client projection, authorized GUI scripts and explicitly shared assets |
| `DedicatedServer` | Server, Trusted | Full server payload. Anyone given a downloadable server receives those files. |

Bind each approval to one ProjectId, target, channel and exact build. Use distinct channels for a preview, a store release, a hosted server and a self-hosted copy. A valid Server review cannot qualify a Player. The same client code identity can coexist with different assets. Keep an independently qualified Player and Server manifest pair for each multiplayer generation and follow [runtime distribution qualification](RuntimeDistributionFoundation1.md).

The opt-in profile accepts saved JSON projects, native schema, no PreRun, managed format 4, Compiled and Minimal, digest-only provenance, and the pinned Luau O0 compiler. Use the existing separate qualification paths for readable titles, protected or signed packages, GAS inputs and application templates. Unsupported profiles remain on hold. Choose **Strict Commercial** explicitly. [Standard Release](StandardRelease.md) compiles ordinary releases without private approval. Studio Play and Development retain their authoring behavior. Readable delivery requires a separate explicit Source release.

## Prepare the inputs

1. Use the private build checkout containing the exact immutable Engine commit, a trusted release tool directory and a clean disposable copy of the saved game. Follow [runtime release licensing](RuntimeReleaseLicensing.md) to create and stage the matching source archive and notices. This profile requires the embedded ZIP route. Keep the build provenance, toolchain and dependency review privately.
2. Set `Targets` explicitly in `.gargantuan/runtime-distribution.json`. Include only intended roles. A minimal offline declaration follows. For network roles also provide the existing nonzero shared `SessionIdentity` and [audience policy](../../docs/protocols/Runtime-Distribution-Package-v4.md). Reopen and save legacy projects first to persist their script identities.
3. Use Python 3.11 or later and Git. Run commands from the trusted Engine checkout on the build machine. Keep the project, tool directory, new private workspace, evidence, approval and final installation separate. Give the builder no write access to the approval store. Freeze reviewed inputs and packages during verification.

```json
{
  "Version": 1,
  "Targets": {
    "OfflinePlayer": { "Representation": "Compiled", "Diagnostics": "Minimal" }
  }
}
```

## Produce a draft

The following PowerShell example uses local paths on the isolated build worker. Supply the independently selected game ID and channel. `Tools` contains the CLI, EditorHost binary and their staged native distributions.

```powershell
$Gate = 'tools/distribution/commercial_release.py'
$Inputs = @(
    '--project', 'D:/Private/GameSnapshot',
    '--tools', 'D:/Private/ReleaseTools',
    '--workspace', 'D:/Private/NewReview',
    '--project-id', $ApprovedProjectId,
    '--target', 'OfflinePlayer',
    '--channel', 'PrivateReview'
)
python -B $Gate prepare @Inputs
if ($LASTEXITCODE -ne 0) { throw 'Hold for build review' }
```

`prepare` runs the actual CLI and a new EditorHost session with a common request. It obtains all preview pages, checks the captured revision and policy, waits for terminal success, then compares both receipts, full decisions and file trees. Each exporter runs the same native build validation. Only the requested role is built. Files under `CLI` and `EditorHost` are private staging outputs. The workspace also contains `Request.json`, `Build.json` and `Review.DRAFT.json`. A failed run can leave partial private evidence. Keep it for diagnosis and use a new workspace for the next attempt.

The draft lists every script decision, including excluded identities, and per-script saved source digests. It also records the exact delivered paths, asset catalog, dependencies, prepared artifacts, 17 Engine runtime sources, executable, compiler, notices and every file hash. The displayed policy path may be shortened. Use the catalog's path segments to check the exact delivered binding. The asset catalog and saved instance file digests cover authoring changes that a projected client can omit. The check does not inventory every loose authoring file or certify the producer's entire environment.

## Independent review

Copy the draft outside the workspace. Compare it with the intended content list and previous release. Inspect every added, changed and removed file, every script role, each future or unused asset, derivatives, static dependencies, required credits and notices. Resolve a mismatch in the inputs, then rebuild. Do not edit generated evidence to force a match. Keep the CLI and EditorHost trees and the immutable saved project for the final check.

Only an authorized reviewer fills the following fields. There is no command to approve a draft.

| Field | Required evidence |
| --- | --- |
| `Decision` and `ReviewedBy` | Exact `Approved` decision and nonempty accountable reviewer identifier |
| `BuildEvidenceSha256` | Digest of private evidence tying the tool and executable origins, build inputs, versions, flags and linked components to the reviewed Engine revision |
| `Source` | Full lowercase `Revision`, exact `ArchiveSha256`, literal `RecipientDirections` from the notice and `RetrievalEvidence` containing a private proof digest |
| `Components` | Nonempty list covering every file, notice, delivered script and logical asset. Include static code against the executable. |

Each component has nonempty `Name`, `Version`, `Origin`, `License` and `DistributionBasis` strings, and arrays of distinct `Files`, `Notices`, `Scripts` and `Assets`. Use exact relative paths for files and notices, SourceIds for scripts and AssetIds for assets. Use empty arrays for inapplicable categories. Each covered script must include its bytecode path in the same component. Every covered asset must include its canonical and any prepared artifact in that component. All delivered notice paths must be credited. Every component also needs a `RightsEvidenceSha256` proving the reviewed scope and permitted audience.

For each evidence digest place the actual nonempty record in the private evidence directory as `<lowercase SHA-256>.proof`. Use the same rule for build and retrieval proof. Keep contracts, personal data and evidence out of the deliverable and public CI logs. The tool verifies the recorded bytes and their scope in the review. Humans must determine legal sufficiency, validity, identity and authority. Supply the exact final review file digest through independently controlled release configuration. A digest taken from the unreviewed candidate cannot establish trust.

## Verify the installed bytes

Use a clean extraction or the game directory produced by a private installer rehearsal. Recover the source ZIP by following the recipient instructions in `notices/Gargantuan.txt`. Keep the recovered file separately. Require the tool checkout to contain the approved Git commit.

```powershell
python -B $Gate verify @Inputs `
    --package D:/Rehearsal/Game `
    --review D:/ReviewControl/Approved.json `
    --review-sha256 $ApprovalPin `
    --evidence D:/ReviewControl/Evidence `
    --retrieved-source D:/Rehearsal/RecoveredSource.zip
if ($LASTEXITCODE -ne 0) { throw 'Hold this candidate' }
```

`verify` requires the out-of-band pin. It recomputes the complete reviewed evidence from both packages and saved inputs. It checks the installed directory against approved paths and hashes, verifies notices and rights records, compares the recovered source with the attachment and the exact source kit for the immutable commit, then invokes the reviewed native validator with the external manifest pin and required audience. A final inventory must still agree. Any missing input, mismatch, unsupported case, nonzero exit or interrupted check means **hold**. Only `[Commercial:Verify]` with exit zero completes this step. Neither this command nor the existing general-purpose `release_inventory.py verify` publishes anything.

Recheck a clean install, the result of every supported update, and restoration of the previous candidate against its own original inputs and approval. Check removed scripts and assets explicitly. Preserve user data outside the game directory. Stop on unknown files, failed cleanup or incompatible state. Return to the last approved compatible artifact and save reader. Do not assume a new save format can be downgraded.

The native validator remains the bytecode admission authority. A trusted launcher must still supply the approved manifest digest. This tool does not authenticate a running OS, tool directory, dynamic loader or mutable filesystem. Control those through the private build environment and immutable storage. The manifest, content review, receipt and identity claim cannot prove correct behavior, asset ownership, sales, online entitlement or compatibility. Check installers, patch archives, deletion lists, outer notices, signatures, store metadata and gameplay separately before any distribution decision.

## Rehearse changes

`gargantuan_commercial_release` runs the synthetic MSVC Release CTest with both exporters. Ordinary internal stages exercise the release hold. An embedded-source build also exercises positive verification, using disposable test records. For a private run with GNS and the matching ZIP required, run the following on the worker.

```text
python -B tests/CommercialRelease.py --tools <release-tool-directory> --network --require-covered-source --limits
```

Omit `--network` for the offline-only build. The optional `--limits` checks both producers at 0 and 4,096 scripts, then requires rejection at 4,097. Use a short disposable root on Windows. Both final and sibling staging paths must fit the native 240-character bound. The fixture checks actual game startup in headless mode with a separate profile and `PATH` restricted to the Windows system directories. It exercises script and GUI execution, installed content, replacement and rollback. The network option adds dedicated authority, a projected Player and a local join and reconnect. Test-only approvals and evidence never grant distribution rights.

Rollback of the feature leaves the regular native export workflow intact. Retire the candidate request, preserve the review hold and keep prior manifests, receipts and source kits. The profile adds no new file to the game.
