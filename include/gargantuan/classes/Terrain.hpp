// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/generated/Terrain.hpp"

#include <memory>

namespace gargantuan {
	class Workspace;
	class WorldRoot;

	namespace terrain {
		class Field;
		class RegionSource;
		class SourceDurability;
	}

	class Terrain final : public Instance {
		I_Terrain;

		~Terrain() override;
		[[nodiscard]] const terrain::Field &GetField() const;
		[[nodiscard]] std::shared_ptr<const terrain::RegionSource> GetRegionSource() const { return Source; }
		[[nodiscard]] std::uint64_t GetContentRevision() const;

	  private:
		friend class Instance;
		friend class Workspace;
		friend class WorldRoot;

		Terrain();
		void RetireField() noexcept;
		static int EmitSourceInfo(lua_State *L, Instance *Object, bool IncludeVisual);

		std::unique_ptr<terrain::Field> Field;
		std::shared_ptr<terrain::RegionSource> Source;
		std::shared_ptr<terrain::SourceDurability> SourcePersistence;
	};
}
