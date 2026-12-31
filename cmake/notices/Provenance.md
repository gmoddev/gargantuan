# Targeted third-party licensing and provenance

Gargantuan remains MPL-2.0. Complete component terms must accompany source,
tooling/source kits and relevant product distributions. Historical obligations
survive replacement. This register is scoped to the corrected imports.

| Material | Pinned source | Terms and disposition |
| --- | --- | --- |
| Lute batteries (12 retained modules) | luau-lang/lute `7dab7df8ba42baae41c6356e29e7e7ebc92d595b`; exact TOML match `caa3c4b4ed5c90a6f9e68ac284f3a74a82ea0578` | MIT, Roblox Corporation; full `Lute.txt`. Retained third-party implementation. Engine adaptations remain under their existing terms. |
| Historical Bounce easing | boatbeaker/BoatTween `503a21a20c8a0f08dce72eb3b81d8aea3dc1b58a` | MIT, boatbomber; full `BoatTween.txt`. Imported at Engine `1aea336e8ea1162aa0ad2282142e94bb8932c2d9`. Current easing is independently implemented; historical source still requires attribution. |
| Historical easing equations | gdsmith/jquery.easing `c05e039aa99557e9b3d0c67e8e0e5651ef9644b6` via easings.net | BSD plugin / MIT and BSD Penner equations; preserve both sections of full `JQueryPenner.txt`. The easings.net maintainer identifies this permissive source in issue 155, comment 3066844731. |
| Current easing and helper/config replacements | Engine compliance continuation; `devdocs/CurrentArchitecture/IndependentEasingProvenance.md` | Independently authored from mathematical and functional contracts in a source-isolated lane; MPL-2.0. No new dependency. Source isolation is documented evidence, not a formal legal opinion. |

The retained private evidence is Copyright84 and Provenance85. In particular,
eight batteries files have exact historical matches and four are adaptations;
divider/config have been independently replaced rather than assigned an
unverified external origin. The original archive and historical notices remain
intact. Preserve this register and all three complete notice files in source
exports, including when exporting older imported implementations. Do not export
a historical checkout without its accompanying notice supplement.

The existing mandatory `notices/Gargantuan.txt` packages these terms conservatively
with runtime products, alongside the exact covered-source route. Inclusion of a
historical notice is not a claim that the current binary uses that implementation.
Source kits contain this directory and the editable tooling. Directory-only
tool distributions must include `Lute.txt`; the batteries README records that
requirement. The targeted compliance test rejects omission or changed terms.

### Runtime data and nested SDL components

Both Player and Server carry two additional complete notices. The pinned
[Transvoxel tables](../../src/terrain/transitions/README.md) use Eric Lengyel's
MIT terms from the adjacent `LICENSE` in `notices/Gargantuan.txt`. The SDL pin
`f87239e71e42da91ca317a12eefb82cfbf3393eb` contains Adrien Descamps' BSD
3-Clause converter under `src/video/yuv2rgb`. Its own `LICENSE` goes in
`notices/SDL3.txt`. Staging and release inventory verification check the full
texts after normalizing line endings. Review both checks when upgrading a pin.

## Remaining permissions for any future relicensing

Third-party notice compliance is distinct from Engine relicensing. MIT/BSD
components need compliance with existing grants, not a new blanket permission
from their importers. Existing Engine code and modifications remain MPL-2.0.

Before broader relicensing, establish actual holders and obtain sufficient
additional rights for surviving original Engine contributions and adaptations:
godmothersfire/Fire/znotfireman (apparent aliases), Native315, SPOOK_EXE, s1nnzz,
utrain, ChickenStrips0572, TurtolBwoah, and relevant documentation by StraiF;
confirm owner-side Not_Lowest/gmoddev rights and the meaning of Team Fireworks
notices. Git identities are leads, not legal ownership findings. Employment,
assignment or contributor agreements may identify different holders. Historical
pre-license snapshots need their own grant review. Copyright84's file matrix
defines the review set; rewriting the current easing code does not clear the
remaining inherited Engine. No contributor contact or relicensing is authorized
by this correction.
