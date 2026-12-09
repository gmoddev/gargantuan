// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "ExteriorMixedBakedFixture.hpp"
#include "terrain/TerrainMaterialPalette.hpp"
#include <iostream>

using namespace gargantuan;
using namespace gargantuan::terrain;
using namespace gargantuan::terrain::tests;
namespace {
	void Require(bool Value, const char *Detail) {
		if (!Value) throw std::runtime_error(Detail);
	}
}
int main() try {
	const auto Fixture = GetExteriorMixedBakedFixture(
		GetDefaultTerrainMaterialContract().ToString(), "baked-mixed-control"
	);
	Require(
		Fixture.CanonicalEntries == 3200 && Fixture.HeightEntries == 1852 && Fixture.Source->GetRevision() == 1 &&
			Fixture.Source->GetOverrides().empty(),
		"finite complete baked fixture has unexpected source identity or declared coverage"
	);
	for (const auto Key :
		 std::array{ChunkKey{-20, -1, -20}, ChunkKey{19, 0, 19}, ChunkKey{0, -1, 0}, ChunkKey{0, 0, 0}}) {
		const auto Region = Fixture.Source->ReadAuthored(Key);
		Require(Region && Region->Bytes, "real authored fixture leaf unavailable");
		const auto Decoded = DecodeChunk(*Region->Bytes, Key, {});
		Require(Decoded && Decoded->Writes.size() == 32768, "reframed fixture leaf failed ordinary codec validation");
		for (const auto &Write : Decoded->Writes)
			Require(
				Write.Value == GetExteriorMixedBakedSample(Write.Point), "reframed leaf changed canonical slab samples"
			);
	}
	const auto Outside = Fixture.Source->ReadAuthored({20, 0, 0});
	Require(
		Outside && !Outside->Bytes && GetExteriorMixedBakedSample({640, 0, 0}) == AirSample,
		"outside finite authored map was mistaken for missing procedural ground"
	);
	const auto Override = AssetContentId::Hash(std::array<std::uint8_t, 1>{2});
	for (const auto Key :
		 std::array{ExteriorHeightKey{0, 0, 0}, ExteriorHeightKey{4, -4, 0}, ExteriorHeightKey{-1, -1, 3}}) {
		const ExteriorHeightRequest Request{
			Key, Fixture.Source->GetBinding(), Fixture.Source->GetExteriorHeightBinding(), Override, 7, 11
		};
		const auto Data = Fixture.Source->ReadExteriorHeight(Request);
		Require(Data.has_value(), "token-free archived leaf did not receive its current native frame");
		const std::array<MaterialId, 1> Materials{1};
		const auto Decoded = DecodeExteriorHeight(*Data, Request, Fixture.Descriptor, {}, Materials);
		Require(Decoded && Decoded->MaximumError == .01, "ordinary framed baked decode failed");
		for (const auto &Node : Decoded->Nodes)
			Require(
				Node.Height == ExteriorMixedTop && Node.Material == 1, "archived top/material diverges from actual slab"
			);
		Require(
			Decoded->Cells[0] == (Key.Level ? 1 : 0), "baked mixed region did not retain its real fallback declaration"
		);
	}
	Require(
		Fixture.Source->VerifyExteriorHeightArchive().has_value(), "complete typed baked height closure is invalid"
	);
	Require(
		Fixture.Reads->Canonical >= 4 && Fixture.Reads->Heights >= Fixture.HeightEntries,
		"fixture avoided ordinary canonical/height readers"
	);
	std::cout << "[Terrain:ExteriorMixedBakedFixture] CanonicalEntries=" << Fixture.CanonicalEntries
			  << " HeightEntries=" << Fixture.HeightEntries << " CanonicalBytes=" << Fixture.CanonicalBytes
			  << " HeightBytes=" << Fixture.HeightBytes << " PASS; actual mixed owner publication is separate\n";
	return 0;
} catch (const std::exception &Error) {
	std::cerr << "[Terrain:ExteriorMixedBakedFixture] " << Error.what() << '\n';
	return 1;
}
