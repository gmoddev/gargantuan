#pragma once

#include <lua.h>
#include <memory>
#include "gargantuan/population/PopulationRuntime.hpp"
#include "gargantuan/population/Embodiment.hpp"
#include "gargantuan/population/Navigation.hpp"

namespace gargantuan {
	class ScriptEngine;
	namespace population { struct BindingState; }
	int OpenLibPopulation(lua_State *L);
	void StepPopulationBindings(ScriptEngine &Engine, double DeltaSeconds);
	void StopPopulationBindings(ScriptEngine &Engine);
	[[nodiscard]] std::vector<population::Diagnostics> InspectPopulationBindings(const ScriptEngine &Engine);
	[[nodiscard]] population::QueryResult InspectPopulationRecords(const ScriptEngine &Engine, std::size_t PopulationIndex,
		population::QueryCursor Cursor = {});
	[[nodiscard]] std::vector<population::EmbodimentDiagnostics> InspectPopulationEmbodiments(const ScriptEngine &Engine);
	[[nodiscard]] std::vector<population::NavigationDiagnostics> InspectPopulationNavigation(const ScriptEngine &Engine);
	// Main-only native lifecycle probe, never a Host/Luau authority surface.
	[[nodiscard]] std::weak_ptr<population::NavigationExecutor> InspectPopulationNavigationExecutor(const ScriptEngine &Engine);
	[[nodiscard]] population::EmbodimentView InspectPopulationEmbodiment(const ScriptEngine &Engine,
		std::size_t PopulationIndex, population::PopulationHandle Handle);
}
