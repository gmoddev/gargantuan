> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `9d16e8b3b767a92628525ebf10b8e47c28ec4a5c1b141acd72291656ed599fb6`.

# Installed spatial application: two physical PCs

This source-only controller uses the actual staged
`StandaloneAuthenticatedSpatial.py host/guest` roles. It does not invoke the
generic readiness/Farm probe or change its policies, services or manifests.
Preparing this source does not establish physical GNS qualification.

The fixed normal-LAN endpoints for this campaign are worker qualification worker
`worker LAN endpoint` and local guest `client LAN endpoint`. The existing `qualification worker` SSH alias
and host key authenticate a transient, non-PTY control pipe over that LAN.
There is no new control listener, firewall rule, security-policy change or
privileged service. Package copies may separately use the verified fiber
`10.253.3.1/2`; fiber addresses cannot be selected as gameplay endpoints here.

After the combined installed GNS loopback gate passes, the parent campaign
operator retains its existing worker lease, freezes the exact admitted Release
packages and copies the host stage to the worker and SharedGuest plus
HostFixture.json to a fresh local acceptance directory. The host stage must
retain Server, SharedHost and SharedReplay. Both endpoints need the exact six
Python sources listed by `SourceFiles` in the controller, in one directory.
No compilation, transfer or execution occurs automatically during preparation.

Example layout (replace the stage/source paths with actual verified paths):

```text
Local task root:
[retained private locator]
[retained private locator]

Worker, entirely inside its owned sandbox:
[retained private locator]   (six matching sources)
[retained private locator]   (host stage)
[retained private locator]
```

From the local source directory, first use `plan` with the following arguments.
It reads local metadata/hashes and prints the public SSH command. It does not
connect, bind a socket, start a role, create a profile or copy a package.
Change `plan` to `run` only for the authorized one-attempt execution.
Use new output directories on both PCs for every attempt; there is no retry.
`--host-port N` optionally pins the exact UDP listener port on both controllers;
the default zero selects a free port. The validated public endpoint is retained
even if a later acceptance phase fails. Selecting a port changes no firewall
policy and grants no admission authority.

```text
python -B StandaloneAuthenticatedSpatialPhysical.py plan --fixture [retained private locator] --guest-package [retained private locator] --output [retained private locator] --remote-source [retained private locator] --remote-package [retained private locator] --remote-output [retained private locator] --remote-hostname qualification worker --timeout 120
```

The worker wrapper validates its hostname, assigned normal-LAN address, source
hashes and package pins before the local controller sends Start. Every native
role waits for ControllerReady until attached to its endpoint's kill-on-close
Windows job. Publish and fresh Refresh frames travel only through the encrypted
SSH/stdin/stdout pipes to the local guest. GuestComplete goes back the same way.
No invitation, proof, private role output or proof environment is written to
disk or printed in diagnostics. Existing public Player logs and validated role
receipts remain beneath each endpoint's owned evidence/profile directory.

The remote wrapper owns a separate job for its host role, owner Player and both
Server generations. Its persistent input reader observes SSH EOF while waiting
for native output. An independent watchdog terminates the owned job on EOF,
invalid input or the hard deadline, including if the main thread blocks writing
a pipe. Closing or crashing the wrapper also closes its kill-on-close job handle.
The local watchdog likewise owns only its guest and SSH process trees.
No unrelated process is enumerated or terminated.

`PhysicalEvidence.json` and worker `RemoteEvidence.json` contain only public
identities, source/manifest hashes, dispositions and cleanup state. Success
requires distinct actual hostnames, the exact normal-LAN Server endpoint, the
same session/manifest pins, both role acceptances, two guest generations, spent
grant denial, persistent replay, and independently empty jobs. A transport loss
without a returned cleanup acknowledgment leaves RemoteCleanupConfirmed false;
inspect the worker's public RemoteEvidence.json after its bounded deadline
before calling cleanup reconciled. A missing receipt is not a pass.

Both endpoint controllers use the same bounded natural drain as the loopback
gate: after their root roles exit successfully, observe job accounting for at
most two seconds within the remaining deadline, requiring zero before any forced
cleanup. Initial/final counts and scoped member diagnostics remain in the local
public evidence. A timeout fails acceptance even if forced cleanup later empties
the tree; successful functional receipts remain preserved separately.

After native cleanup, the worker arms only the exact data-only terminal frame
`{"ControllerTerminal":true}` and sends RemoteComplete. A terminal seen before
that retirement phase, a non-boolean/false terminal, extra terminal fields or
ordinary input during retirement fails. The reader returns immediately after
the allowed terminal without issuing another buffered read. The worker requires
the reader thread to join within two seconds before returning, recording
ControllerReaderJoined and failing the result if terminal retirement fails.

After validating RemoteComplete and Host, the parent sends that terminal before
closing stdin or waiting for either root. A validated failed RemoteComplete is
also acknowledged for orderly reader cleanup while acceptance stays failed.
EOF, malformed-input and native-job watchdog behavior during startup/gameplay
is unchanged. This handshake does not use os._exit, alter admission, accept a
failed drain, or convert functional receipts into aggregate success.

Public RoleExitCodes distinguish Host, Guest and RemoteSsh integers; null records
a root not yet exited before forced cleanup. Attempt06 and Attempt07 remain
failed despite their successful worker functional/natural-drain receipts.
Attempt07 established Guest0/RemoteSsh3221225477: EOF-first alone did not reliably
release buffered stdin through Windows OpenSSH before interpreter shutdown.

A bounded dummy-only qualification through the actual trusted SSH/controlled
Python boundary reproduced EOF-first exit3221225477 with _enter_buffered_busy.
The terminal/join path exited0 with stdin deliberately open through wait;
premature terminal and unexpected retirement input both exited3 as denied.
No native game, UDP, rule or task was used. Campaign source/evidence remain under
PhysicalAcceptance/ControllerTerminalQualification in the task artifacts. This
proves the control boundary only; a fresh physical attempt still needs separate
authorization and must pass every existing native/cleanup gate.

This qualifies one installed, headless local-network application session only
when actual execution passes. Packet capture, a specific NIC route, visual
presentation, internet deployment, Steam/Node live admission and service funding
are not measured by this controller. No generic Foundation/Farm result changes.

No-network tooling checks:

```text
python -B -m unittest discover -s tests -p test_installed_spatial_physical.py
```

They validate scope/secret rejection, source/endpoint pins, final EOF-before-wait
ordering, exact root exit dispositions and a mocked job watchdog. On Windows,
one bounded pair of dummy Python children reproduces buffered-stdin daemon exit
with and without EOF; CREATE_NO_WINDOW and process-local SetErrorMode0x8003 keep
the deliberate old-path failure from displaying a crash dialog. Only dummy
frames are used. These checks do not establish actual remote cleanup or physical
network behavior. CTest registers the same tooling checks separately from
the installed native GNS gate.
