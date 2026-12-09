#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include <glm/glm.hpp>

namespace gargantuan::population {
// Worker vocabulary intentionally contains no live engine object or Lua types.
enum class NavigationStatus : std::uint8_t {
    Ok, Preparing, Pending, Running, Ready, Following, Arrived, Partial, PartialEnd,
    Unreachable, StartBlocked, GoalBlocked, OutOfBounds, StartChanged,
    Unavailable, UnsupportedGeometry, GeometryChanged, ProfileMismatch,
    StaleHandle, StaleTicket, StaleIntent, StaleEmbodiment, OwnershipChanged, Cancelled,
    Obstructed, Capacity, InvalidArgument, WorkerFailed, Stopped
};
const char *NavigationStatusName(NavigationStatus Value) noexcept;
struct NavigationConfiguration {
    glm::vec3 Origin{0.0f, 1.5f, 0.0f}; // Center of cell(0,0), at capsule center height.
    std::uint32_t Width = 32, Depth = 32;
    float CellSize = 1.0f, Radius = 1.0f, Height = 4.0f, Margin = 0.05f;
    bool operator==(const NavigationConfiguration &) const = default;
};
struct NavigationBox { glm::vec3 Minimum{}, Maximum{}; };
struct NavigationGrid {
    NavigationConfiguration Configuration;
    std::uint64_t Generation = 0;
    std::vector<std::uint8_t> Walkable;
    std::uint64_t RasterTouches = 0;
};
struct NavigationBuildResult {
    NavigationStatus Status = NavigationStatus::Unavailable;
    std::shared_ptr<const NavigationGrid> Grid;
    std::uint64_t Nanoseconds = 0;
};
struct NavigationPath {
    NavigationStatus Status = NavigationStatus::Unavailable;
    std::vector<glm::vec3> Points;
    std::uint32_t Expanded = 0;
    std::uint64_t Nanoseconds = 0, ScratchBytes = 0;
};
bool ValidNavigationConfiguration(const NavigationConfiguration &Value) noexcept;
NavigationBuildResult BuildNavigationGrid(const NavigationConfiguration &Configuration,
    std::uint64_t Generation, const std::vector<NavigationBox> &Boxes, const std::atomic_bool &Cancelled);
NavigationPath FindNavigationPath(const NavigationGrid &Grid, glm::vec3 Start, glm::vec3 Goal,
    std::uint32_t MaximumExpansions, const std::atomic_bool &Cancelled);
}
