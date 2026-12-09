#pragma once
#include "gargantuan/terrain/ExteriorHeightSource.hpp"
#include "gargantuan/terrain/Surface.hpp"
#include <array>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>

namespace gargantuan::terrain {
	enum class HeightBoundaryKind : std::uint8_t { None, HeightNeighbor, CanonicalVolume };
	struct HeightBoundaryPoint {
		// Actual immutable native boundary, already in the output mesh chart.
		// Selected exposed top component only. Any omitted component requires
		// a separate owner-held occlusion proof, never an assumption here.
		SurfacePoint Position, Normal;
	};
	struct HeightMaterialSource {
		const SurfaceMesh *Field{};		// immutable owner-pinned material field
		std::array<double, 3> Origin{}; // CORE origin(sample index1) in output chart
		// Native owner compared complete resolved asset/channel/UV parameters
		// and fences their revisions. This flag is NOT creator payload data.
		bool BindingsCompatible{};
		// Actual native canonical source identity; required by the explicit
		// transition path, never inferred from matching IDs or creator flags.
		AssetContentId CanonicalBinding;
	};
	struct HeightBoundary {
		HeightBoundaryKind Kind{HeightBoundaryKind::None};
		// Side0-X/1+X runs increasingZ; side2-Z/3+Z runs increasingX.
		// A non-None side spans both corners, is strictly single valued in
		// this parameter, and preserves every original collinear breakpoint.
		std::span<const HeightBoundaryPoint> Points;
		// Strict-path fields for this interface. Explicit finite-region cohorts
		// supply their complete Masters separately. All pins remain caller-owned.
		std::span<const HeightMaterialSource> Materials;
	};
	struct HeightTransitionWitness {
		// Native captured-cohort decisions only, NEVER creator payload flags.
		// Strictly ordered finite world-region masters, including every region
		// with positive influence on this tile. Each Origin is a CORE origin.
		std::span<const HeightMaterialSource> Masters;
		// The caller validated all actual adjacent/diagonal propagated layouts,
		// source/override/physical/asset/normal identities and fences the complete
		// immutable cohort at publication. An arbitrary hash is not that proof.
		bool CohortCompatible{};
	};
	struct HeightSurfaceInput {
		const ExteriorHeightPayload &Payload;
		GridSpec Grid;
		ExteriorHeightKey Key;
		double YOrigin{}; // typically the source descriptor MinimumY
		std::array<HeightBoundary, 4> Boundaries{};
		// Absent preserves the strict singleton witness. Unknown cohort/layout
		// proof must stay absent; an arbitrary hash/ticket is not that proof.
		std::optional<HeightTransitionWitness> Transition;
	};
	struct HeightSurfaceOptions {
		SurfaceLimits Limits{1024, 8192, 24576};
		std::size_t MaximumWorkBytes{4 * 1024 * 1024};
		std::size_t MaximumMaterialChecks{262144};
		std::size_t MaximumGeometryChecks{262144};
		double MaximumVisualError{.25}; // native captured allowance, world metres
	};
	enum class HeightSurfaceFailure : std::uint8_t {
		InvalidInput,
		NeedsVolume,
		InvalidBoundary,
		MaterialMismatch,
		ErrorLimit,
		WorkLimit,
		Canceled,
		AllocationFailure
	};
	struct HeightSurfaceMetrics {
		std::size_t WorkBytes{}, MaterialChecks{}, GeometryChecks{}, BoundaryPoints{}, Triangles{};
		double ReconstructionError{}, RoundoffAllowance{}, TotalError{};
		// Geometry/material facts only. None/base-prepared sides remain zero;
		// these masks are never a render/collision readiness grant.
		std::uint8_t ConstrainedMask{}, MaterialCompatibleMask{};
		std::uint8_t TransitionRegionMask{}; // validated input regions, not sides/readiness
	};
	struct HeightSurface {
		SurfaceMesh Mesh;
		HeightSurfaceMetrics Metrics;
	};
	inline constexpr std::size_t MaximumHeightBoundaryPoints = 4096;
	inline constexpr std::size_t MaximumHeightMaterialFields = 16;
	// Operation outputs/knots/scratch only; caller separately holds and charges
	// payload, boundary, material fields and identity/fence pins through drain.
	[[nodiscard]] std::size_t GetHeightSurfaceWorkBytes(const HeightSurfaceOptions &Options) noexcept;
	// Pure worker helper. No MC, density halo, source calls, live objects,
	// queues or authority. Output is SurfaceLayersV1 or its explicit finite-region
	// transition mode when a verified native cohort is supplied. Failed
	// expected owns no partial output; unsupported cells/interfaces use volume.
	[[nodiscard]] std::expected<HeightSurface, HeightSurfaceFailure>
	BuildHeightSurface(const HeightSurfaceInput &Input, const HeightSurfaceOptions &Options, std::stop_token Stop = {});
}
