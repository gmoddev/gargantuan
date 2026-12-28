#pragma once

#include <cstddef>
#include <cstdint>

namespace gargantuan {
	class BasePart;
	class WorldRoot;
	namespace terrain { class PhysicsStage; }

	struct WorldRootTestAccess {
		static std::size_t BodyCount(const WorldRoot &world);
		static std::size_t JointCount(const WorldRoot &world);
		static bool HasAcceptedAnchoredBody(const WorldRoot &World, const BasePart &Part);
		static terrain::PhysicsStage *AttachTerrainQueryFixture(WorldRoot &World);
		static void PollTerrain(WorldRoot &World);
		static bool IsTerrainTicketCanceled(const WorldRoot &World, std::uint64_t Ticket);
	};
}

namespace FoundationTest {
	extern int Failures;
	void Check(bool condition, const char *message);

	template <typename Exception, typename Callback> void CheckThrows(Callback callback, const char *message) {
		try {
			callback();
		} catch (const Exception &) {
			return;
		} catch (...) {
		}
		Check(false, message);
	}
}

void TestTerrainWorkspaceOwnership();
void TestTerrainColliderQueryProjection();
void TestTerrainGatewayOutstandingEditLimit();
void TestTerrainRuntimeLuau();
