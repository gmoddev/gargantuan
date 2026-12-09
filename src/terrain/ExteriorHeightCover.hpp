#pragma once
#include "gargantuan/runtime/VisualTile.hpp"
#include "terrain/HeightBoundaryCapture.hpp"

namespace gargantuan::terrain {
	struct ExteriorHeightCoverPatch {
		ExteriorHeightKey Key;
		const ExteriorHeightPayload *Payload{};
		double YOrigin{};
	};
	struct ExteriorHeightCoverVolume {
		VisualTileKey Key;
		WorldPoint Origin;
		const SurfaceMesh *Surface{};
		const RenderMeshCreate *Draw{};
		const SurfaceMesh *Material{};
		bool BindingsCompatible{};
		// Native provenance of this EXACT final geometry: a current canonical
		// fine role or exact canonical final/base alias, never just Key.Level0.
		// Coarse transition topology must remain false. Unproven resources use
		// strict contour capture with no declaration-based component omission.
		bool CanonicalTopology{};
        // Separate owner-proved current unmodified level0 source provenance.
        // A transformed Final still requires an exact canonical-top witness.
        bool CanonicalBaseTopology{};
	};
	struct ExteriorHeightCoverInput {
		const ExteriorHeightDefinition &Definition;
		GridSpec Grid;
		ExteriorHeightKey Target;
		double YOrigin{};
		const ExteriorHeightPayload &Payload;
		// Complete immutable desired height cover and relevant actual final
		// volume resources, including diagonal material/corner influences.
		// Source/override/observer/canonical provenance are owner-fenced native
		// preconditions. These borrowed views carry no readiness/air authority.
		// In particular, canonical lower-component capture requires current
		// exterior/closed-envelope eligibility and unchanged baseline density
		// for the exact participating read closures. Coarse resources NEVER
		// borrow that canonical declaration; the helper proves their entire
		// actual referenced geometry below ALL proposed height vertex and
		// boundary controls independently, in native and GPU coordinates.
		std::span<const ExteriorHeightCoverPatch> Heights;
		std::span<const ExteriorHeightCoverVolume> Volumes;
		AssetContentId CanonicalBinding;
		// Private early-Plan contract: full validated key/chart metadata remains;
		// only proven nonnumeric rows may have null payload. Owner separately
		// proves no desired/physical level0 core contact. Never enables Build.
		bool MetadataOnlyHeights{};
		// Distinct owned sparse Plan contract. COMPLETE key/chart metadata is
		// mandatory; a peer payload may be absent until its actual semantic read.
		// This is not the no-anchor geometry promise and never enables Build.
		bool RegionalHeightReads{};
	};
	struct ExteriorHeightCoverOptions {
		HeightSurfaceOptions Surface;
		HeightBoundaryCaptureOptions Capture;
		std::size_t MaximumWorkBytes{8 * 1024 * 1024};
		std::size_t MaximumChecks{1048576};
		// Worker-owned first missing read, no callback or borrowed live owner.
		std::optional<ExteriorHeightKey>*MissingHeightRead{};
        // Rejected canonical lower graph: conservative existing-volume
        // refinement opportunity only. No partial Plan or seam authority.
        std::optional<VisualTileKey>*BoundaryRefinement{};
	};
	enum class ExteriorHeightCoverFailure : std::uint8_t {
		InvalidInput,
		NeedsVolume,
		InvalidBoundary,
		MaterialMismatch,
		ErrorLimit,
		WorkLimit,
		Canceled,
		AllocationFailure,
		Unavailable // missing selected numerical input: WAIT, never refine/air
	};
	struct ExteriorHeightCoverMaster {
		SurfaceMesh Field;
		WorldPoint Origin;
		std::size_t SourceIndex{};
		bool Volume{};
	};
	struct ExteriorHeightCoverPlan {
		std::array<std::vector<HeightBoundaryPoint>, 4> Boundaries;
		std::array<HeightBoundaryKind, 4> Kinds{};
		std::vector<ExteriorHeightCoverMaster> Masters;
		std::array<std::optional<ExteriorHeightCoverMaster>, 4> BoundaryMaterials;
		// Exact value/geometry/material dependencies. The owner additionally
		// fences all local potential peer keys, including empty resources.
		std::vector<std::size_t> HeightDependencies, VolumeDependencies;
		std::size_t WorkBytes{}, Checks{}, LowerResources{}, CanonicalSides{}, HeightSides{};
	};
	// Distinct private CPU Build read closure. The caller owns/fences the target
	// payload and the immutable Plan's actual boundary/material buffers. Build
	// never reads planner peer spans, Definition or dependency SourceIndex values.
	// This contract grants neither cohort currentness nor publication authority.
	struct ExteriorHeightBuildInput {
		GridSpec Grid;
		ExteriorHeightKey Target;
		double YOrigin{};
		const ExteriorHeightPayload &Payload;
		AssetContentId CanonicalBinding;
	};
	// Pure per-target plan. All proposed shared points use a deterministic
	// global graph/corner rule on the same captured cohort. No live source,
	// cache, worker, publication or identity owner is introduced here.
	[[nodiscard]] std::expected<ExteriorHeightCoverPlan, ExteriorHeightCoverFailure> PlanExteriorHeightCover(
		const ExteriorHeightCoverInput &, const ExteriorHeightCoverOptions & = {}, std::stop_token = {}
	);
	// Any finite-region masters additionally require the caller's native
	// captured/fenced propagation comparison for ALL affected adjacent and
	// diagonal targets selected in the prospective cohort. A root owner may
	// build provisional unrendered output against its internal touching peers;
	// actual retained outside interfaces remain a separate publication proof.
	// A plan alone does not establish either cohort or publication assertion.
	// An explicit provisional/unrendered singleton may also construct its CPU
	// derivative from the exact owned Plan/Local numerical closure, including
	// mixed masters. Its internal peer set is empty. This grants no renderer
	// admission: the owner must prove ALL actual New/New and New/Retained
	// interfaces before any coherent transaction displays that derivative.
	[[nodiscard]] std::expected<HeightSurface, ExteriorHeightCoverFailure> BuildExteriorHeightCover(
		const ExteriorHeightBuildInput &,
		const ExteriorHeightCoverPlan &,
		const ExteriorHeightCoverOptions &,
		bool CohortCompatible = false,
		std::stop_token = {}
	);
	// Legacy full-planner-input overload deliberately refuses metadata-only
	// captures. Only the explicit read-closure overload can build locally.
	[[nodiscard]] std::expected<HeightSurface, ExteriorHeightCoverFailure> BuildExteriorHeightCover(
		const ExteriorHeightCoverInput &,
		const ExteriorHeightCoverPlan &,
		const ExteriorHeightCoverOptions &,
		bool CohortCompatible = false,
		std::stop_token = {}
	);
	// Compare adjacent/diagonal proposed common geometry and complete effective
	// higher-priority region layouts. This grants no identity/currentness,
	// publication or readiness authority.
	[[nodiscard]] std::expected<bool, ExteriorHeightCoverFailure> AreExteriorHeightCoverPlansCompatible(
		const ExteriorHeightCoverInput &,
		const ExteriorHeightCoverPlan &,
		const ExteriorHeightCoverInput &,
		const ExteriorHeightCoverPlan &,
		std::size_t MaximumChecks = 1048576,
		std::stop_token = {}
	);
}
