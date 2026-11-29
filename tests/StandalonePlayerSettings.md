> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `a97fa25ae174de3352dc0f74c3da19e9351643326cb8fa34468ca36c7b067e26`.

# Installed player settings acceptance

`StandalonePlayerSettings.py` builds and relocates one ordinary Release Player
package from the existing lifecycle test project. Its application and gameplay
scripts use public creator APIs only. It adds no native hook, launch switch,
settings service or renderer behavior. This is a fixture awaiting execution,
not evidence that the candidate's installed graphical settings already pass.

Stage on the leased native worker with the candidate packager/runtime and the
same small project used by `StandaloneLifecyclePlayer.py`:

```powershell
python tests/StandalonePlayerSettings.py stage `
  --project [retained private locator] `
  --packager [retained private locator] `
  --runtime [retained private locator] `
  --output [retained private locator]
```

The output must be a new task-owned directory. Staging fixes duplicated NodeIds
introduced by the existing lifecycle project's gameplay/application split,
validates the package, relocates it to `Installed`, and records manifest, Player
and fixture source hashes. Preserve this whole directory for review.

For a task-owned **non-input** desktop that is never switched into view, add
`stage --private-desktop` and use a fresh output. This bakes the limited policy
into the packaged application and records it in Fixture.json. It skips Exclusive
requests, emits `NotMeasured` with reason `PrivateNonInputDesktop` and the actual
advertised capability, and records the same disposition in the final receipt.
Windowed/Borderless, presentation, quality, audio gain state, preferences, restart
and timing checks continue. This mode does not qualify foreground Exclusive.
Without that explicit staging option, advertised Exclusive must still succeed.

Headless execution creates its own fresh profile and runs two installed Player
processes:

```powershell
python tests/StandalonePlayerSettings.py run `
  --fixture [retained private locator]
```

It requires an honest unavailable native display provider: capability result
`Available=false`, no display/mode advertisement, and valid settings mutation
returns `Unavailable` without changing effective state. A headless Player can
still expose its host-owned default settings snapshot and profile preferences;
this is not an assertion that every settings method itself returns Unavailable.
Both gameplay generations separately require all three settings methods to
return Unavailable, since application settings are not gameplay authority.

For graphical execution, the owner must invoke the runner **on the explicitly
selected private worker desktop**, after acquiring the shared worker lease and
coordinating that desktop. It must not run on the controlling PC's user desktop.
The runner checks the explicit hostname to catch accidental local invocation;
that check does not establish desktop isolation by itself.

```powershell
python tests/StandalonePlayerSettings.py run `
  --fixture [retained private locator] `
  --graphical --client workstation <actual-worker-hostname>
```

No fixture process is launched by staging or CLI help. The graphical command
opens a real window and changes fullscreen modes on that selected desktop. It
attempts a bounded windowed cleanup before quitting, including assertion failure.
Each owned process has a 180-second watchdog and an independent host opportunity
limit. Console capture is hidden; the fixture does not change firewall, login,
driver, system resolution or desktop configuration outside native window mode
requests. Audio uses SDL's dummy driver to keep this a settings-state gate.

The graphical application exercises advertised Windowed, Borderless and Exclusive
modes, 320x200 and 800x450 window resizes, all supported VSync/Immediate/Mailbox
presentation choices, and explicit unsupported presentation outcomes. Exclusive
tries the bounded desktop dimensions publicly exposed for each display. If none
is admitted, the fixture fails full advertised Exclusive qualification and logs
UnsupportedDisplayMode. It does not invent an SDL fullscreen mode enumeration
that the public API does not expose.
These Exclusive requirements apply to the default staged fixture; the explicit
private-desktop fixture instead requires an honest NotMeasured record. A native
`WindowTransitionFailed` is still a failure in the default fixture. Enumerated
display modes do not guarantee that an OS fullscreen request will be admitted
in the current desktop/focus context.

Every accepted display request polls effective state and `Pending` for at most
eight seconds. Success requires actual effective mode, dimensions (except
borderless desktop sizing), selected display when requested, presentation mode
and nonpending state. A partial platform failure, unsettled asynchronous request,
or silent fallback fails the fixture. Unsupported quality/distance capabilities
are probed for their explicit UnsupportedSetting outcome. Supported closed
quality/shadow options, effective shadow preset ceilings, authored distance
restoration, all four volume endpoints and a selected intermediate mix are
checked. Invalid resolution/cap/volume/distance/quality/unknown/sparse inputs must
preserve the preceding effective state.

Selected supported settings are explicitly persisted through GetPreferences /
SetPreferences, excluding transient DisplayId. They must survive two separate
gameplay graph replacements and menu returns. A second installed process reads
the same profile, reapplies those preferences through SetPlayerSettings, rechecks
effective state, and repeats replacement checks with the same SaveId/WorldId.
Native settings are not assumed to persist automatically or through world data.

Timing samples use one application PreRender observation per native host
opportunity. Menu controls sample explicit caps 15 and 30; active gameplay samples
caps 15, 30 and 144 with three-second windows after warmup. Gameplay must retain
60Hz consumed simulation steps within a bounded six-Hz tolerance. Two-second
replacement/restart windows repeat the selected cap. Separate public gameplay
PostSimulation counters report tick count and accumulated simulation time.

Receipts distinguish requested/effective cap, sample count, wall duration,
observed host opportunity rate, consumed simulation rate, CPU/simulation work,
swapchain acquisition wait and explicit pacing wait. A low cap can correctly
produce 60 host opportunities per second while presenting fewer frames. Public
settings expose no submitted-frame counter, so the fixture **does not measure
presentation FPS**. It also makes no GPU duration, physical audio output, image
quality, foreground scheduling or perceptual latency claim. VSync can constrain
actual presentation below an accepted 144 cap without changing simulation rate.

Each scope writes Phase1/Phase2 logs and a hash-bound receipt after both phases
pass. Profiles and failed logs remain owned/reviewable; a new run of the same
scope requires a new staged fixture rather than silently resetting saved data.

## Portable private-desktop runner configuration

**Not configured:** the PowerShell runner requires `-MachineBinding PATH -MachineBindingSHA256 LOWERCASE_SHA256` alongside its original SourceRoot/project/fixture/runtime inputs and Mode. The original Prepare/Register/Interactive/Cleanup ownership and no-input/native acceptance checks remain. Supply the same exact manifest through cleanup; a binding does not certify qualification.

Create an external JSON file using exactly this schema. False approval/null values deliberately refuse execution. Review the ordinary non-drive sandbox and evidence roots, controlled Python, and existing private-desktop helper bytes, then set `ApprovedForQualification=true`, a review reason, actual paths and lowercase tool digests. Hash the final manifest bytes. Nothing installs a desktop helper or discovers runtime inputs.

```json
{
  "Schema": "GargantuanQualificationMachineBinding1",
  "ApprovedForQualification": false,
  "ReviewReason": null,
  "SandboxRoot": null,
  "Python": {
    "Path": null,
    "Sha256": null
  },
  "PrivateDesktopHelper": {
    "Path": null,
    "Sha256": null
  },
  "EvidenceRoot": null
}
```

Append these parameters to the documented original runner invocation for every mode:

```text
-MachineBinding C:/Qualification/Bindings/desktop.json -MachineBindingSHA256 SHA256_OF_EXACT_BINDING_BYTES
```

All original source/runtime/fixture pins, isolated ownership, native criteria, no foreground input and retirement checks still apply. The values above are placeholders, not a runnable approved fixture.
