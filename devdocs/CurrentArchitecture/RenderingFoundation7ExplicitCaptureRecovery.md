---
status: current-qualified-scope
owner: rendering
related_code:
  - src/editor/EditorViewport.cpp
  - include/gargantuan/editor/EditorViewport.hpp
  - tests/ImageBasedLightingGpuTests.cpp
---

> Public documentation derivative. Private operational locators and unavailable private-evidence links have been labeled. Original source identities, public provenance links and historical outcomes refer to their original runs; they do not qualify a reconstructed public commit. Original document SHA256: `c39defb79a5c37548fbaddb5592ad2a1695d2ae5cfdb72bcd929c0f4d9928c7e`.


# Foundation 7 explicit radiance failure recovery

Reviewed base639 plus combined recovery patch SHA2561d12da560e4aead3d7d795726cf17adb857e3af1d525edc43c7502bc7175c13a; the final documentation commit records this composition. Corrected native/host gates pass as scoped below.

Routine images continue to use asynchronous slots 0-2. Explicit capture owns slot 3 and may synchronously wait. CaptureRadiance records ordinary production rendering with main depth preserved and without downloading discarded SDR, then records HDR/depth copies. The copy fence is ordered after the scene submission and covers both.

## Fence and exception protocol

1. After the scene is submitted, slot3 owns its scene fence. Allocation/command/copy setup may fail after that point.
2. Before a copy submission succeeds, a setup exception cancels any still-unsubmitted copy command buffer. Only this explicit path may wait for the scene fence to prove completion, then release/clear it. Healthy transient failures therefore leave the explicit slot reusable.
3. Once HDR/depth copy submission succeeds, the stronger ordered copy fence replaces the scene fence in slot3. The earlier fence handle may be released because the later fence covers its submission.
4. Successful completion releases/clears the explicit fence before CPU mapping/extraction. A map/allocation/extraction exception after completion cannot strand the slot.
5. If fence completion fails, the fence remains owned and the catch path does not repeat that failed wait or mark the slot reusable. Device failure/recreation remains a separate lifecycle. This is not a promise that a lost device transparently retries.
6. Download buffer lifetime encloses command cancellation; submitted buffer release uses SDL deferred retirement. Mapped storage is unmapped on both successful extraction and extraction exceptions.

No wait is added to ordinary Draw/optional image polling. Explicit waits remain counted in SynchronousWaits/Us; no isolated GPU time is implied. The failure seam is private native-test access, not a creator API or wire field.

## Bug and qualification

In source639, HDR setup could throw after scene submission but before clearing slot 3's fence; routine polling only visits slots 0-2. A subsequent explicit request therefore failed on an occupied slot despite a healthy completed GPU. This was an integration lifecycle defect under original finding A-01; it does not reopen F6 A-02.

Native RadianceRecovery01 passed in3.422s on frozen Recovery02. Five injected stages cover transfer allocation, command acquisition, copy begin, pre-submit and pre-map failure. Each failure is followed by successful exact HDR/depth and BGRA comparison against a fresh reference, with expected explicit-wait accounting. It simulates healthy boundary exceptions; it does not test real device removal or force SDL's wait to fail.

Source: [CaptureRadiance](../../src/editor/EditorViewport.cpp), [private test seam](../../include/gargantuan/editor/EditorViewport.hpp), [native fixture](../../tests/ImageBasedLightingGpuTests.cpp). Evidence: RadianceRecovery01 receipt (retained private locator), Native.log and the runtime manifest in that receipt.

Final qualification: corrected FinalNative02 passes33 commands including the radiance and mesh recovery controls; unchanged-gate actual-host ABBA passes8/8. FinalQualificationIndex pins base639+patch1d12da56 on every command. Final images/other workload gates remain separate. Healthy injection still does not certify device loss or failing-fence recovery.
