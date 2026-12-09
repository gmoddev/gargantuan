// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/terrain/ChunkCodec.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <map>
#include <memory>
#include <stdexcept>

namespace gargantuan::terrain::tests {
	// Finite real map, extending beyond the 256m test's root and halo reads.
	// Outside this finite baseline is genuine canonical air, not a missing
	// procedural landscape. Every eligible archived halo lies strictly inside it.
	inline constexpr std::int64_t ExteriorMixedMapRadius = 640;
	inline constexpr double ExteriorMixedTop = 16, ExteriorMixedBottom = -16.25;

	[[nodiscard]] inline Sample GetExteriorMixedBakedSample(SamplePoint P, MaterialId Material = 1) {
		if (P.X < -ExteriorMixedMapRadius || P.X >= ExteriorMixedMapRadius || P.Z < -ExteriorMixedMapRadius ||
			P.Z >= ExteriorMixedMapRadius || P.Y < -32 || P.Y >= 32)
			return AirSample;
		const auto D = std::int16_t(
			std::clamp(
				std::max(double(P.Y) - ExteriorMixedTop, ExteriorMixedBottom - double(P.Y)) * 256., -1024., 1024.
			)
		);
		return {D, D < 0 ? Material : 0};
	}

	struct ExteriorMixedArtifactReads {
		std::atomic_size_t Canonical{}, Heights{}, Manifests{}, Bytes{};
	};
	struct ExteriorMixedBakedFixture {
		using Bytes = std::vector<std::uint8_t>;
		using ArtifactMap = std::map<TerrainArtifactId, Bytes>;
		std::shared_ptr<RegionSource> Source;
		std::shared_ptr<const ArtifactMap> Artifacts;
		std::shared_ptr<ExteriorMixedArtifactReads> Reads;
		ExteriorHeightDefinition Descriptor;
		std::size_t CanonicalEntries{}, HeightEntries{}, CanonicalBytes{}, HeightBytes{};
	};

	[[nodiscard]] inline ExteriorMixedBakedFixture
	GetExteriorMixedBakedFixture(std::string MaterialContract, std::string Slot, MaterialId Material = 1) {
		const auto Take = []<class T, class E>(std::expected<T, E> Value) -> T {
			if (!Value) throw std::runtime_error("[Terrain:ExteriorMixedFixture] Typed fixture construction failed");
			return std::move(*Value);
		};
		if (!Material) throw std::runtime_error("[Terrain:ExteriorMixedFixture] Solid material is required");
		using Bytes = ExteriorMixedBakedFixture::Bytes;
		auto Files = std::make_shared<ExteriorMixedBakedFixture::ArtifactMap>();
		auto Reads = std::make_shared<ExteriorMixedArtifactReads>();
		// The native encoder constructs two complete Y-dependent bodies. GTCH
		// v1 also binds its coordinate in header bytes12..35: relocate ONLY that
		// fixed coordinate framing, then hash every complete distinct artifact.
		// Native ReadAuthored still verifies and decodes each requested leaf.
		// No production codec or validation path is bypassed or modified.
		static_assert(ChunkArtifactVersion == 1 && ChunkArtifactHeaderBytes == 36);
		std::array<Bytes, 2> Templates;
		for (std::int64_t Y = -1; Y <= 0; ++Y) {
			Field Storage;
			const ChunkKey Key{0, Y, 0};
			std::vector<SampleWrite> Writes;
			Writes.reserve(32 * 32 * 32);
			for (int Z = 0; Z < 32; ++Z)
				for (int J = 0; J < 32; ++J)
					for (int X = 0; X < 32; ++X) {
						const SamplePoint P{X, Y * 32 + J, Z};
						Writes.push_back({P, GetExteriorMixedBakedSample(P, Material)});
					}
			Take(Storage.Commit(Take(Field::Prepare(Take(Storage.Capture(std::array{Key})), Writes))));
			Templates[std::size_t(Y + 1)] = Take(EncodeChunk(Take(Storage.Capture(std::array{Key})), Key));
		}
		const auto PutCoordinate = [](Bytes &Data, std::size_t Offset, std::int64_t Value) {
			const auto Bits = std::bit_cast<std::uint64_t>(Value);
			for (unsigned I = 0; I < 8; ++I)
				Data.at(Offset + I) = std::uint8_t(Bits >> (8 * I));
		};
		const auto Project = ProjectId::New();
		TerrainManifest Baseline{Project, GetTerrainDatasetId(Project), {}, {}};
		constexpr auto ChunkRadius = ExteriorMixedMapRadius / 32;
		Baseline.Chunks.reserve(2 * 2 * ChunkRadius * 2 * ChunkRadius);
		ExteriorMixedBakedFixture Result;
		for (std::int64_t X = -ChunkRadius; X < ChunkRadius; ++X)
			for (std::int64_t Y = -1; Y <= 0; ++Y)
				for (std::int64_t Z = -ChunkRadius; Z < ChunkRadius; ++Z) {
					const ChunkKey Key{X, Y, Z};
					auto Data = Templates[std::size_t(Y + 1)];
					PutCoordinate(Data, 12, X);
					PutCoordinate(Data, 20, Y);
					PutCoordinate(Data, 28, Z);
					const auto Digest = AssetContentId::Hash(Data);
					Baseline.Chunks.push_back({Key, {Digest.Bytes}, std::uint32_t(Data.size())});
					Result.CanonicalBytes += Data.size();
					Files->emplace(TerrainArtifactId{TerrainArtifactPurpose::Chunk, Digest}, std::move(Data));
				}
		Result.CanonicalEntries = Baseline.Chunks.size();
		auto Manifest = Take(EncodeTerrainManifest(Baseline));
		Result.CanonicalBytes += Manifest.size();
		const auto ManifestDigest = AssetContentId::Hash(Manifest);
		Files->emplace(TerrainArtifactId{TerrainArtifactPurpose::Manifest, ManifestDigest}, std::move(Manifest));
		const TerrainArtifactReader Reader = [Files, Reads](
												 const TerrainArtifactId &Id, std::size_t Maximum
											 ) -> std::expected<Bytes, TerrainPersistenceError> {
			const auto At = Files->find(Id);
			if (At == Files->end()) return std::unexpected(TerrainPersistenceError::MissingArtifact);
			if (At->second.size() > Maximum) return std::unexpected(TerrainPersistenceError::LimitExceeded);
			Reads->Bytes.fetch_add(At->second.size(), std::memory_order_relaxed);
			if (Id.Purpose == TerrainArtifactPurpose::Chunk)
				++Reads->Canonical;
			else if (Id.Purpose == TerrainArtifactPurpose::ExteriorPatch)
				++Reads->Heights;
			else
				++Reads->Manifests;
			return At->second;
		};
		Result.Source = Take(
			RegionSource::Create(
				{RegionSourceKind::Authored,
				 {},
				 std::move(Slot),
				 "mixed-closed-slab-v1",
				 "271828",
				 "{}",
				 std::move(MaterialContract)},
				std::move(Baseline),
				Reader
			)
		);
		// The archive metadata binding excludes the eventual manifest digest.
		const auto Marker = AssetContentId::Hash(std::array<std::uint8_t, 1>{1});
		Result.Descriptor = {
			ExteriorHeightProvider::Baked,
			"mixed-baked-v2",
			-ExteriorMixedMapRadius,
			-ExteriorMixedMapRadius,
			ExteriorMixedMapRadius,
			ExteriorMixedMapRadius,
			0,
			48,
			.01,
			.01,
			0,
			1,
			Marker
		};
		ExteriorHeightArchive Archive{
			Result.Source->GetBinding(),
			Take(BindExteriorHeightArchive(Result.Source->GetBinding(), {}, Result.Descriptor)),
			{}
		};
		for (std::uint8_t Level = 0; Level <= 6; ++Level) {
			const auto Step = std::int64_t(1) << Level, Width = 32 * Step;
			const auto Radius = ExteriorMixedMapRadius / Width + 1;
			for (auto X = -Radius; X <= Radius; ++X)
				for (auto Z = -Radius; Z <= Radius; ++Z) {
					const ExteriorHeightKey Key{X, Z, Level};
					if (X * Width - Step < Result.Descriptor.MinX || Z * Width - Step < Result.Descriptor.MinZ ||
						X * Width + 33 * Step >= Result.Descriptor.MaxXExclusive ||
						Z * Width + 33 * Step >= Result.Descriptor.MaxZExclusive)
						continue;
					ExteriorHeightPayload Payload;
					Payload.MaximumError = .01;
					Payload.Cells.fill(1);
					for (auto &Node : Payload.Nodes)
						Node = {ExteriorMixedTop, Material};
					// Keep the central island, and exercise a real lower coarse
					// sibling outside both physical/canonical collar layers.
					// The finite slab and source accuracy are unchanged.
					if (Key.Contains({0, 0, 0}) || Key.Contains({4, -4, 0})) Payload.Cells[0] = 0;
					auto Patch = Take(EncodeExteriorHeightPatch(Key, Payload));
					const auto Digest = AssetContentId::Hash(Patch);
					Result.HeightBytes += Patch.size();
					Files->emplace(TerrainArtifactId{TerrainArtifactPurpose::ExteriorPatch, Digest}, std::move(Patch));
					Archive.Entries.push_back({Key, Digest});
				}
		}
		std::ranges::sort(Archive.Entries, {}, &ExteriorHeightArchiveEntry::Key);
		Result.HeightEntries = Archive.Entries.size();
		auto Index = Take(EncodeExteriorHeightArchive(Archive));
		Result.HeightBytes += Index.size();
		Result.Descriptor.Manifest = AssetContentId::Hash(Index);
		Files->emplace(
			TerrainArtifactId{TerrainArtifactPurpose::ExteriorManifest, Result.Descriptor.Manifest}, std::move(Index)
		);
		Take(Result.Source->ConfigureExteriorHeight(Result.Descriptor));
		Result.Artifacts = std::move(Files);
		Result.Reads = std::move(Reads);
		return Result;
	}
}
