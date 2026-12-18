// Copyright (c) 2026 Team Fireworks
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.

#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WaterBody.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/physics/WaterFluidProvider.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/terrain/Field.hpp"
#include "gargantuan/water/Bed.hpp"
#include "gargantuan/water/Wake.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <nlohmann/json.hpp>
#include <numbers>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace gargantuan {
	struct WorldRootTestAccess {
		static void Initialize(WorldRoot &World) { World.InitializeTerrainRuntime(RuntimeMode::Offline); }
	};
}

namespace {
	using namespace gargantuan;
	constexpr float Step = 1.0f / 60.0f;
	void Require(bool Value, const char *Message) {
		if (!Value) throw std::runtime_error(Message);
	}

	bool Near(double A, double B, double Epsilon = 0.0001) { return std::abs(A - B) <= Epsilon; }

	void Edit(terrain::Field &Target, std::span<const terrain::SampleWrite> Writes) {
		std::set<terrain::ChunkKey> Keys;
		for (const auto &Write : Writes) Keys.insert(terrain::GetChunkKey(Write.Point));
		auto Snapshot = Target.Capture(std::vector<terrain::ChunkKey>(Keys.begin(), Keys.end()));
		Require(Snapshot.has_value(), "terrain test capture");
		auto Prepared = terrain::Field::Prepare(std::move(*Snapshot), Writes);
		Require(Prepared && Target.Commit(std::move(*Prepared)).has_value(), "terrain test commit");
	}

	// Exact horizontal bed halfway between lattice layers at y=-2 and -1.
	void Foundation(terrain::Field &Field, int Side = 40) {
		std::vector<terrain::SampleWrite> Writes;
		for (int Z = -Side; Z <= Side; ++Z) for (int X = -Side; X <= Side; ++X) {
			for (int Y = -4; Y <= -2; ++Y) Writes.push_back({{X, Y, Z}, {-100, 1}});
			Writes.push_back({{X, -1, Z}, {100, 0}});
		}
		Edit(Field, Writes);
	}

	void TestDepthProperties() {
		using namespace gargantuan::network;
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Sea = std::make_shared<WaterBody>();
		Sea->SetWidth(72);
		Sea->SetDepthMode(Enums::WaterDepthMode::Fixed);
		Sea->SetFixedDepth(3.5f);
		Sea->SetTerrainDepthLimit(9);
		Sea->SetWaveAttenuationDepth(2);
		Sea->SetShallowDepth(5);
		Sea->SetShallowColor(Color3(0.1f, 0.4f, 0.5f));
		Sea->SetShoreFoam(0.25f);
		Sea->SetWakeStrength(0.6f);
		Sea->SetParent(World);
		// A saved WaterBody from before depth support has no depth keys.
		std::shared_ptr<Instance> Root = Sea;
		const auto Format = InstanceSerialization::InstanceFormat::Json;
		auto Old = nlohmann::json::parse(InstanceSerialization::Serialize(Format, Root));
		for (const auto *Name : {"DepthMode", "FixedDepth", "TerrainDepthLimit", "WaveAttenuationDepth",
			"ShallowColor", "ShallowDepth", "ShoreFoam", "WakeStrength"})
			Require(Old.at("Properties").erase(Name) == 1, "expected saved depth key");
		std::istringstream Input(Old.dump());
		const auto Decoded = InstanceSerialization::Deserialize(Format, Input);
		const auto Legacy = std::dynamic_pointer_cast<WaterBody>(Decoded.Instance);
		Require(Decoded.Ok && Legacy && Legacy->GetWidth() == 72 &&
			Legacy->GetDepthMode() == Enums::WaterDepthMode::Unbounded && Legacy->GetWakeStrength() == 0 &&
			Legacy->GetWaveAttenuationDepth() == 0 && Legacy->GetFixedDepth() == 4, "missing depth properties keep old behavior");

		ReplicationCoordinator Coordinator(Game);
		const ConnectionId Peer{801, 1};
		const auto Baseline = Coordinator.AddPeer(Peer, ReplicationEpoch(1));
		Require(Baseline.Succeeded() && Baseline.Frame, "produce structural water baseline");
		ReplicaApplier Replica;
		const auto Bytes = EncodeReplicationFrame(*Baseline.Frame);
		Require(Bytes && Replica.ApplyBytes(*Bytes).Succeeded(), "apply encoded structural water baseline");
		const auto Copy = std::dynamic_pointer_cast<WaterBody>(Replica.Resolve(Sea->GetObjectId()));
		Require(Copy && Copy->GetDepthMode() == Enums::WaterDepthMode::Fixed && Copy->GetFixedDepth() == 3.5f &&
			Copy->GetTerrainDepthLimit() == 9 && Copy->GetWaveAttenuationDepth() == 2 && Copy->GetShallowDepth() == 5 &&
			static_cast<glm::vec3>(Copy->GetShallowColor()) == static_cast<glm::vec3>(Sea->GetShallowColor()) &&
			Copy->GetShoreFoam() == 0.25f && Copy->GetWakeStrength() == 0.6f, "replicated depth and shading settings");
		Sea->SetDepthMode(Enums::WaterDepthMode::Terrain);
		Sea->SetTerrainDepthLimit(12);
		Sea->SetWakeStrength(0);
		const auto Delta = Coordinator.ProduceIncremental(Peer);
		Require(Delta.Succeeded() && Delta.Frame && Replica.ApplyFrame(*Delta.Frame).Succeeded() &&
			Copy->GetDepthMode() == Enums::WaterDepthMode::Terrain && Copy->GetTerrainDepthLimit() == 12 &&
			Copy->GetFixedDepth() == 3.5f && Copy->GetWakeStrength() == 0, "depth mode changes preserve inactive settings");
	}

	void TestFixed() {
		water::Description Pool{.Id = 1, .Center = {0, 10, 0}, .Size = {80, 80}};
		Pool.Waves[0] = {1, 32, 0, 0};
		const auto Capture = [&] { return water::Prepare(std::array{Pool}, 10, 0, 0, 1); };
		const auto Unbounded = Capture();
		Pool.Depth.Mode = water::DepthMode::Fixed;
		Pool.Depth.FixedDepth = 4;
		const auto Fixed = Capture();
		Require(Fixed.Revision != Unbounded.Revision && water::ValidForRendering(Fixed), "finite revision and validation");
		constexpr double K = 2.0 * std::numbers::pi / 32.0;
		const double Sigma = std::sqrt(10 * K * std::tanh(K * 4));
		const auto Crest = water::Evaluate(Fixed, {});
		const auto Slope = water::Evaluate(Fixed, {8, 10, 0});
		Require(Crest.HasBed && Crest.BedHeight == 6 && Crest.Height == 11 &&
			Near(Slope.VerticalRate, Sigma) && Near(Slope.Velocity.y, Sigma), "finite dispersion and stationary floor");
		Require(Near(water::Evaluate(Fixed, {0, 11, 0}).Velocity.x, Sigma / std::tanh(K * 4)) &&
			Near(Crest.Velocity.x, Sigma / std::sinh(K * 4)), "finite horizontal orbital profile");
		Require(water::Evaluate(Fixed, {8, 6, 0}).Velocity.y == 0 &&
			water::Evaluate(Fixed, {8, -12, 0}).Velocity.y == 0, "impermeable bottom");
		Pool.Depth.FixedDepth = 0.5f;
		const auto Shallow = Capture();
		Require(!water::Evaluate(Shallow, {16, 0, 0}).InInfluence &&
			water::Evaluate(Shallow, {}).InInfluence, "wave trough below the bed is dry");
		Pool.Depth.WaveAttenuationDepth = 1;
		const auto Fade = Capture();
		Require(Near(water::Evaluate(Fade, {}).Height, 10.5) &&
			!water::Evaluate(Fade, {16, 0, 0}).InInfluence, "attenuation and exactly zero wet thickness");
		Pool.Depth.FixedDepth = 4096;
		Pool.Depth.WaveAttenuationDepth = 0;
		const auto Deep = Capture();
		Require(Near(water::Evaluate(Deep, {8, 10, 0}).VerticalRate,
			water::Evaluate(Unbounded, {8, 10, 0}).VerticalRate) &&
			water::Evaluate(Deep, {8, -9000, 0}).Velocity == glm::vec3(0), "stable deep limit");
		Pool.Depth.FixedDepth = -1;
		Require(Capture().Failure == water::Issue::InvalidDescription, "invalid finite setting denied");
	}

	FluidBoxForces Measure(const FluidBoxMotion &Box, glm::vec3 N, glm::vec3 BedN, float Top = 10, float Bottom = 9) {
		std::array<glm::vec3, FluidSamplesPerBox> Positions;
		std::array<FluidSample, FluidSamplesPerBox> Samples;
		Require(BuildFluidBoxSamples(Box, Positions).Succeeded(), "build hull probes");
		for (std::size_t I = 0; I < Samples.size(); ++I) {
			const auto P = Positions[I];
			const auto Height = [&](glm::vec3 Plane, float Level) {
				return Level - (Plane.x * P.x + Plane.z * P.z) / Plane.y;
			};
			auto &Point = Samples[I];
			Point.InInfluence = true;
			Point.SurfaceHeight = Height(N, Top);
			Point.SurfaceNormal = N;
			Point.HasBed = true;
			Point.BedHeight = Height(BedN, Bottom);
			Point.BedNormal = BedN;
		}
		FluidBoxForces Forces;
		Require(ComputeFluidBoxForces(Box, Samples, {0,-10,0}, 0, Forces).Succeeded(), "finite volume evaluation");
		return Forces;
	}

	void TestWetVolume() {
		const glm::vec3 Up(0, 1, 0);
		const auto Bed = glm::normalize(glm::vec3(0.12f, 1, -0.04f));
		double Peak[2]{};
		for (bool Columns : {false, true}) {
			FluidBoxMotion Box{.Transform = CFrame(0, 9.5f, 0), .Size = {2, 1.6f, 2}, .CenterOfMass = {0, 9.5f, 0},
				.LinearVelocity = {2, 0, 0}, .Drag = 1, .UseBuoyancyColumns = Columns};
			const auto Wet = Measure(Box, Up, Up);
			Require(Near(Wet.SubmergedVolume, 4) && Near(Wet.Force.y, 40) && Near(Wet.Force.x, -8) &&
				glm::length(Wet.Torque) < 0.0001f, "two-sided clip volume, centroid and drag");
			Box.Transform.Position.y = 8;
			Require(Measure(Box, Up, Up).SubmergedVolume == 0, "below-bed hull has no support");
			Box.Transform.Position.y = 9.5f;
			Box.CenterOfMass.y = 9.25f;
			Require(Near(Measure(Box, Up, Up).Torque.z, 2), "clipped centroid offsets drag arm");
			Box.CenterOfMass.y = Box.Transform.Position.y = 9.5f;
			for (float Angle : {0.0f, 0.11f, 0.35f, 0.62f, 1.57079633f, 2.8f, 3.14159265f}) {
				Box.Transform.Rotation = glm::mat3_cast(glm::angleAxis(Angle, glm::vec3(0, 0, 1)));
				const auto Force = Measure(Box, Up, Bed);
				// Independent midpoint integration of the actual wet solid.
				constexpr int M = 128;
				double Volume = 0;
				glm::dvec3 Moment(0);
				for (int X = 0; X < M; ++X) for (int Y = 0; Y < M; ++Y) for (int Z = 0; Z < M; ++Z) {
					const auto Q = (glm::vec3(X, Y, Z) + 0.5f) / float(M) - 0.5f;
					const auto Arm = Box.Transform.Rotation * (Box.Size * Q);
					if (Arm.y < 0.5f && glm::dot(Arm, Bed) > -0.5f * Bed.y) {
						++Volume;
						Moment += glm::dvec3(Arm);
					}
				}
				const double Scale = 6.4 / (M * M * M);
				const auto MomentForce = glm::cross(Moment * Scale, glm::dvec3(-2, 10, 0));
				const double Error = std::abs(Force.SubmergedVolume - Volume * Scale) / (Volume * Scale);
				Peak[Columns] = std::max(Peak[Columns], Error);
				std::cout << "[Water:Solid] columns " << Columns << " roll " << Angle << " volume " << Force.SubmergedVolume
					<< " reference " << Volume * Scale << " torque error " << glm::length(MomentForce - glm::dvec3(Force.Torque)) << '\n';
				Require(Columns || glm::length(MomentForce - glm::dvec3(Force.Torque)) < 0.16, "wet cell first moments");
			}
		}
		std::cout << "[Water:Solid] peak fractional error cells " << Peak[0] << " columns " << Peak[1] << '\n';
		Require(Peak[0] < 0.001 && Peak[1] < 0.01, "wet volume against independent cubature");
	}

	// Cross-check the bulk classifier against individual scalar reads,
	// including partial bricks, seams at 0 and -32, and single-layer gaps.
	void TestBedClassifier() {
		for (const auto Storage : {terrain::BrickStorageMode::DensePalette, terrain::BrickStorageMode::LosslessColumns}) {
			terrain::Field Field({}, {.BrickStorage = Storage});
			for (int Z = -16; Z <= 16; Z += 8) {
				std::vector<terrain::SampleWrite> Writes;
				for (int K = Z; K < Z + 8; ++K) for (int X = -16; X <= 16; ++X) {
					const int Code = (X + 16) * 37 + (K + 16) * 23;
					const int Top = Code % 73 - 66;
					for (int Y = -65; Y <= 5; ++Y) {
						const bool Gap = Code % 7 == 0 && Y == Top - 2;
						const bool Solid = (Y <= Top && !Gap) || (Code % 13 == 0 && Y == 0);
						const auto D = std::int16_t(Solid ? -(Code % 293 + 1) : (Code + 65 + Y) % 149);
						Writes.push_back({{X, Y, K}, {D, Solid ? 1u : 0u}});
					}
				}
				Edit(Field, Writes);
			}
			water::Description Lake{.Id = 1, .Size = {32, 32}};
			Lake.Depth.Mode = water::DepthMode::Terrain;
			Lake.Depth.TerrainDepthLimit = 65;
			Lake.Waves[0] = {4, 96, 20, 0};
			std::shared_ptr<water::BedCache> Cache;
			water::BedBudget Budget;
			water::CaptureBed(Lake, Field, {}, Cache, Budget);
			Require(Lake.Depth.TerrainBed && Budget.Rebuilt == 4, "mixed classifier field");
			const auto &Bed = *Lake.Depth.TerrainBed;
			for (int Z = -16; Z <= 16; ++Z) for (int X = -16; X <= 16; ++X) {
				double Floor = water::NoFloor;
				int Above = 0;
				for (int Y = 5; Y >= -65; --Y) {
					const auto D = Field.Read({X, Y, Z}).value().Density;
					if (D < 0 && Floor == water::NoFloor) Floor = Y - double(D) / (Above - D);
					if (D >= 0 && Floor != water::NoFloor) { Floor = water::Ambiguous; break; }
					Above = D;
				}
				const auto I = X - Bed.First.x, K = Z - Bed.First.y;
				const auto &Tile = Bed.Tiles[(K / 32) * Bed.TileCount.x + I / 32];
				Require(Tile && Near(Tile->Heights[(K % 32) * 32 + I % 32], Floor, 1.0e-5),
					"bed sign transitions must match the scalar terrain field");
			}
		}
	}

	void TestTerrain() {
		water::Description Lake{.Id = 1, .Size = {64, 64}};
		Lake.Depth.Mode = water::DepthMode::Terrain;
		Lake.Depth.TerrainDepthLimit = 4;
		auto Frame = [&](double Time = 0.0) { return water::Prepare(std::array{Lake}, 10, Time, 3, 1); };
		Require(water::Evaluate(Frame(), {}).Failure == water::Issue::NoTerrain, "no owner fails explicitly");
		terrain::Field Field;
		Foundation(Field);
		std::shared_ptr<water::BedCache> Cache;
		water::BedBudget Budget;
		auto Read = [&](water::Coverage Coverage = {}) {
			Budget = {};
			water::CaptureBed(Lake, Field, Coverage, Cache, Budget);
			return Frame();
		};
		const auto First = Read();
		const auto Before = Lake.Depth.TerrainBed;
		Require(Before && Budget.Tiles == 9 && Budget.Rebuilt == 9 && First.Bodies[0].CellsX == 1 &&
			First.Bodies[0].CellsZ == 1, "independent tile and wave grids");
		for (float X : {-32.f, -1.f, -0.2f, 0.f, 31.99f, 32.f}) {
			const auto Point = water::Evaluate(First, {X, 0, -1.5f});
			Require(Point.InInfluence && Point.HasBed && Point.BedHeight == -1.5f &&
				Point.BedNormal == glm::vec3(0, 1, 0), "continuous signed terrain lattice seams");
		}
		Require(Read().Revision == First.Revision && !Budget.Rebuilt && Before == Lake.Depth.TerrainBed, "bed hit is shared");
		Edit(Field, std::array{terrain::SampleWrite{{0, -2, 0}, {-100, 2}}});
		Require(Read().Revision == First.Revision && !Budget.Rebuilt && Before == Lake.Depth.TerrainBed, "paint reuses all tiles");
		std::vector<terrain::SampleWrite> Island;
		for (int Z = 2; Z <= 5; ++Z) for (int X = 2; X <= 5; ++X) {
			Island.push_back({{X, -1, Z}, {-100, 1}});
			Island.push_back({{X, 0, Z}, {-100, 1}});
			Island.push_back({{X, 1, Z}, {100, 0}});
		}
		Edit(Field, Island);
		const auto Land = Read();
		Require(Budget.Rebuilt == 1 && Land.Revision != First.Revision && Lake.Depth.TerrainBed != Before &&
			Before->Tiles.front() == Lake.Depth.TerrainBed->Tiles.front(), "edits copy only affected tiles");
		Require(!water::Evaluate(Land, {3, 0, 3}).InInfluence &&
			water::Evaluate(First, {3, 0, 3}).InInfluence, "small calm island and retained old publication");
		const auto Slope = water::Evaluate(Land, {1.5f, 0, 3});
		Require(Slope.InInfluence && Near(Slope.BedHeight, -0.5) && Near(Slope.BedNormal.x / Slope.BedNormal.y, -2),
			"bilinear shoreline and bed tangent");
		const auto Partial = Read([](glm::vec3 P, glm::vec3) { return P.x < 0; });
		Require(water::Evaluate(Partial, {2, 0, 0}).Failure == water::Issue::TerrainCoverage &&
			water::Evaluate(Partial, {-0.1f, 0, 0}).Failure == water::Issue::TerrainCoverage &&
			water::Evaluate(Partial, {-3, 0, 0}).InInfluence && !Budget.Rebuilt,
			"coverage loss invalidates even a boundary stencil without a content change");
		const auto Recovered = Read([](glm::vec3, glm::vec3) { return true; });
		Require(Recovered.Revision == Land.Revision && Budget.Rebuilt == 6 &&
			!water::Evaluate(Recovered, {3, 0, 3}).InInfluence, "coverage recovery rebuilds affected tiles");
		(void)Read([](glm::vec3, glm::vec3) { return false; });
		Require(Read().Revision == Land.Revision && Budget.Rebuilt == 9,
			"removing the coverage guard restores missing tiles at the same field revision");
		int Checked = 0;
		try {
			(void)Read([&](glm::vec3, glm::vec3) {
				if (++Checked == 2) throw std::runtime_error("interrupted coverage");
				return false;
			});
		} catch (const std::runtime_error &) {}
		Require(Checked == 2 && Read([](glm::vec3, glm::vec3) { return true; }).Revision == Land.Revision &&
			!Budget.Rebuilt, "interrupted capture kept the matching version map and tiles");
		Edit(Field, std::array{
			terrain::SampleWrite{{4, -2, 4}, terrain::AirSample},
			terrain::SampleWrite{{8, 0, 4}, {-100, 1}},
			terrain::SampleWrite{{12, -2, 4}, terrain::AirSample},
			terrain::SampleWrite{{12, -3, 4}, terrain::AirSample},
			terrain::SampleWrite{{12, -4, 4}, terrain::AirSample},
		});
		const auto Caves = Read();
		Require(water::Evaluate(Caves, {4, 0, 4}).Failure == water::Issue::UnsupportedColumn &&
			water::Evaluate(Caves, {8, 0, 4}).Failure == water::Issue::UnsupportedColumn &&
			water::Evaluate(Caves, {12, 0, 4}).Failure == water::Issue::MissingBed &&
			water::Evaluate(Caves, {15, 0, 4}).InInfluence, "cave, overhang, no floor and valid column remain distinct");
		Lake.Waves[0] = {0.6f, 32, 22, 14};
		Lake.Depth.WaveAttenuationDepth = 3;
		(void)Read();
		const auto Coastal = Frame(31536000);
		Require(water::ValidForRendering(Coastal), "coastal surface admitted");
		const auto &Mode = Coastal.Bodies[0].Modes[0];
		Require(Near(Mode.IntrinsicFrequency, std::sqrt(10 * 2.0 * std::numbers::pi / 32)),
			"coastal depth never enters elapsed phase");
		const glm::vec3 P(-5.2f, 0, -4.3f);
		const auto Sample = water::Evaluate(Coastal, P);
		const auto At = [&](double Dt, float Dx) { return water::Evaluate(Frame(31536000 + Dt), P + glm::vec3(Dx, 0, 0)).Height; };
		Require(std::abs(Sample.Height) <= 0.301f &&
			Near((At(0.002, 0) - At(-0.002, 0)) / 0.004, Sample.VerticalRate, 0.001) &&
			Near((At(0, 0.01f) - At(0, -0.01f)) / 0.02, -Sample.Normal.x / Sample.Normal.y, 0.001),
			"shared attenuated height, temporal rate and geometric slope after a year");
		Lake.Waves = {};
		Lake.Size = {4096, 4096};
		const auto Limited = Read();
		Require(!Cache && !Budget.Tiles && water::Evaluate(Limited, {}).Failure == water::Issue::BedLimit,
			"bed admission is bounded before allocation");
		Lake.Size = {64, 64};
		Budget = {.Tiles = water::MaximumBedTiles - 2};
		water::CaptureBed(Lake, Field, {}, Cache, Budget);
		Require(!Cache && Lake.Depth.Failure == water::Issue::BedLimit, "bed budget is world-wide");
		for (const int Shift : {-1, 1}) {
			terrain::Field Other({static_cast<std::int8_t>(Shift)});
			Foundation(Other, 8);
			Lake.Size = {4, 4};
			const auto Spacing = static_cast<float>(Other.GetGrid().GetSpacing());
			Lake.Depth.TerrainDepthLimit = 4 * Spacing;
			Budget = {};
			water::CaptureBed(Lake, Other, {}, Cache, Budget);
			Require(water::Evaluate(Frame(), {}).BedHeight == -1.5f * Spacing, "spacing and lifetime invalidate cache");
		}
	}

	void TestWorld() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Lake = std::make_shared<WaterBody>();
		Lake->SetWidth(96);
		Lake->SetLength(64);
		Lake->SetDepthMode(Enums::WaterDepthMode::Terrain);
		Lake->SetTerrainDepthLimit(4);
		Lake->SetParent(World);
		auto Field = std::make_unique<terrain::Field>();
		Foundation(*Field, 16);
		World->RestoreTerrainField(std::move(Field));
		World->SetGravity(10);
		World->SetFluidEnabled(true);
		RenderDirtyLimits Limits;
		Limits.MaximumPublicationBytes = sizeof(RenderPublication) + sizeof(water::Frame) + 16384;
		const auto Publish = [&] {
			RenderDirtyAccumulator Dirty(Limits);
			RenderPublisher Publisher(&Dirty);
			return Publisher.Publish(*World, RenderCameraInput{}, 320, 180);
		};
		Lake->SetDepthMode(Enums::WaterDepthMode::Unbounded);
		Require(Publish()->Frame.Water != nullptr, "unbounded field fits the small publication limit");
		Lake->SetDepthMode(Enums::WaterDepthMode::Terrain);
		bool Denied = false;
		try { (void)Publish(); } catch (const std::length_error &) { Denied = true; }
		Require(Denied, "publication budget includes the referenced bed tiles");
		Limits.MaximumPublicationBytes += 128 * 1024;
		Require(Publish()->Frame.Water->Bodies[0].Depth.TerrainBed != nullptr,
			"admitted bed keeps immutable publication data");
		std::vector<std::shared_ptr<Part>> Hulls;
		for (int X : {0, 30}) {
			auto Hull = std::make_shared<Part>();
			Hull->SetCanCollide(false);
			Hull->SetCanTouch(false);
			Hull->SetBuoyancyEnabled(true);
			Hull->SetUseBuoyancyColumns(true);
			Hull->SetSize({2, 1, 2});
			Hull->SetCFrame(CFrame(static_cast<float>(X), -0.5f, 0));
			Hull->SetParent(World);
			Hulls.push_back(Hull);
		}
		World->StepPhysics(Step, std::nullopt);
		const auto &Info = World->GetLastFluidProfile();
		Require(Info.SampleCount == 16 && !Info.ProviderFailed && Info.AppliedBodies == 1 && Info.UnavailableBodies == 1 &&
			Hulls[0]->GetLinearVelocity().y > 0 && Hulls[1]->GetLinearVelocity().y < 0,
			"unavailable bed isolates a hull without removing unrelated support");
	}

	void TestWakes() {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Sea = std::make_shared<WaterBody>();
		Sea->SetWakeStrength(1);
		Sea->SetCurrentX(1);
		Sea->SetDepthMode(Enums::WaterDepthMode::Fixed);
		Sea->SetParent(World);
		World->SetGravity(10);
		World->SetFluidEnabled(true);
		auto Ship = std::make_shared<Part>();
		Ship->SetBuoyancyEnabled(true);
		Ship->SetCanCollide(false);
		Ship->SetUseBuoyancyColumns(true);
		Ship->SetSize({4, 1, 2});
		Ship->SetCFrame(CFrame(-12, -0.2f, 0));
		Ship->SetFluidDrag(0);
		Ship->SetParent(World);
		Ship->SetLinearVelocity({7, 0, 0});
		const auto Advance = [&](int N) { while (N--) World->StepPhysics(Step, std::nullopt); };
		Advance(120);
		const auto Before = World->CaptureWaterFrame();
		const auto First = Before.Bodies[0].Wakes;
		Require(First && First->Count >= 7 && First->Count <= water::MaximumWakeSegments &&
			World->CaptureWaterFrame().Bodies[0].Wakes == First, "moving ship publishes a bounded paused wake");
		Require(First->ContactCount == 1 && First->Contacts[0] == Ship->GetObjectId(),
			"surface contact carries the current generation");
		const auto Sample = water::Evaluate(Before, {});
		Require(Sample.Height == 0 && Sample.BedHeight == -4 && Sample.Velocity.x == 1, "foam never displaces gameplay water");
		Ship->SetCFrame(CFrame(35, -0.2f, 0));
		Ship->SetLinearVelocity({7, 0, 0});
		Advance(5);
		const auto After = World->CaptureWaterFrame();
		const auto Trail = After.Bodies[0].Wakes;
		Require(Trail && Trail != First && After.Revision == Before.Revision, "wake motion preserves field revision");
		for (std::size_t I = 0; I < Trail->Count; ++I)
			Require(glm::length(Trail->Segments[I].End - Trail->Segments[I].Start) < 3, "wake cannot connect teleports");
		Ship->Destroy();
		Advance(15);
		const auto Drifting = World->CaptureWaterFrame().Bodies[0].Wakes;
		Require(Drifting && !Drifting->ContactCount && Near(Drifting->Segments[0].Start.x - Trail->Segments[0].Start.x, 0.25),
			"detached foam advects with current");
		Advance(181);
		Require(!World->CaptureWaterFrame().Bodies[0].Wakes && First->Count >= 7, "wake expires without mutating retained state");
		auto Broken = Before;
		auto Invalid = std::make_shared<water::WakeFrame>();
		Invalid->Count = water::MaximumWakeSegments + 1;
		Broken.Bodies[0].Wakes = Invalid;
		Require(!water::ValidForRendering(Broken), "reject a malformed wake publication");
		Invalid->Count = 1;
		Invalid->Segments[0] = {{1, 1}, {1, 1}, 1, 1, 1, 0.5f};
		Require(!water::ValidForRendering(Broken), "reject a zero-length direction before shader normalization");
	}

	using Clock = std::chrono::steady_clock;
	double Elapsed(Clock::time_point Start) {
		return std::chrono::duration<double, std::micro>(Clock::now() - Start).count();
	}

	void Distribution(std::string_view Name, std::vector<double> &Times) {
		std::sort(Times.begin(), Times.end());
		std::cout << "[Water:Cost] " << Name << " n " << Times.size() << " us p50 " << Times[Times.size() / 2]
			<< " p95 " << Times[Times.size() * 95 / 100] << " p99 " << Times[Times.size() * 99 / 100]
			<< " max " << Times.back() << '\n';
	}

	void TestBank(bool Extended) {
		auto Game = std::make_shared<DataModel>();
		auto World = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Field = std::make_unique<terrain::Field>();
		for (int Block = -64; Block < 64; Block += 32) {
			std::vector<terrain::SampleWrite> Writes;
			for (int Z = -42; Z <= 42; ++Z) for (int X = Block; X < Block + 32; ++X) {
				const float Level = -2.5f + 2.18f * std::clamp((Z - 24) / 5.0f, 0.0f, 1.0f);
				for (int Y = -5; Y <= 1; ++Y) {
					const auto Density = static_cast<std::int16_t>((Y - Level) * 512);
					Writes.push_back({{X, Y, Z}, {Density, Density < 0 ? 1u : 0u}});
				}
			}
			Edit(*Field, Writes);
		}
		World->RestoreTerrainField(std::move(Field));
		WorldRootTestAccess::Initialize(*World);
		Require(World->IsTerrainCollisionReady(), "no collision surface in bank test");
		World->SetGravity(10);
		World->SetFluidEnabled(true);
		auto Sea = std::make_shared<WaterBody>();
		Sea->SetWidth(122);
		Sea->SetLength(80);
		Sea->SetDepthMode(Enums::WaterDepthMode::Terrain);
		Sea->SetTerrainDepthLimit(4);
		Sea->SetWaveAttenuationDepth(1.25f);
		Sea->SetWaveAmplitude(0.13f);
		Sea->SetWaveLength(28);
		Sea->SetChopAmplitude(0.04f);
		Sea->SetChopLength(13);
		Sea->SetWaveSpread(0.8f);
		Sea->SetWakeStrength(1);
		Sea->SetParent(World);
		std::array<std::shared_ptr<Part>, MaximumFluidBodies> Hulls;
		for (unsigned I = 0; I < Hulls.size(); ++I) {
			auto &Hull = Hulls[I];
			Hull = std::make_shared<Part>();
			Hull->SetSize({4, 1, 2});
			Hull->SetCanCollide(true);
			Hull->SetCFrame(CFrame(7 * (float(I % 16) - 7.5f), 0.5f, 9 * (float(I / 16) - 3.5f)));
			Hull->SetUseBuoyancyColumns(I % 2 == 0);
			Hull->SetBuoyancyEnabled(true);
			Hull->SetFluidDrag(3);
			Hull->SetParent(World);
		}
		std::vector<double> Times;
		const int Steps = Extended ? 3600 : 300;
		Times.reserve(Steps);
		double MinimumGap = 100, MaximumGroundGap = -100;
		double MinAfloat = 100, MinimumUp = 1;
		for (int N = 0; N < Steps; ++N) {
			const auto Start = Clock::now();
			World->StepPhysics(Step, std::nullopt);
			if (N >= 120) Times.push_back(Elapsed(Start));
			const auto &Info = World->GetLastFluidProfile();
			Require(Info.SampleCount == MaximumFluidSamples && !Info.ProviderFailed && !Info.FailedBodies &&
				!Info.DeferredBodies && !Info.UnavailableBodies, "colliding fleet coverage or support failure");
			if (N < 180 || N % 6) continue;
			const auto State = World->CaptureWaterFrame();
			for (unsigned I = 0; I < Hulls.size(); ++I) {
				const auto &Pose = Hulls[I]->GetCFrame();
				const auto Point = water::Evaluate(State, Pose.Position);
				Require(Point.InInfluence && Point.HasBed && std::isfinite(Pose.Position.y), "fleet departed water coverage");
				const double Gap = Pose.Position.y - 0.5f - Point.BedHeight;
				MinimumUp = std::min(MinimumUp, double(Pose.Rotation[1].y));
				if (I >= 112) {
					MinimumGap = std::min(MinimumGap, Gap);
					MaximumGroundGap = std::max(MaximumGroundGap, Gap);
				} else MinAfloat = std::min(MinAfloat, Gap);
			}
		}
		Distribution("collision-step", Times);
		std::cout << "[Water:Bank] 128 colliding boxes, 16 on bank, gap " << MinimumGap << " to " << MaximumGroundGap
			<< " afloat clearance " << MinAfloat << " up " << MinimumUp << '\n';
		Require(MinimumGap > -0.08 && MaximumGroundGap < 0.08 && MinAfloat > 0.9 && MinimumUp > 0.92,
			"terrain contact did not separate grounded and floating hulls");
		Game->Destroy();
	}

	// Compare an uneven bed over a uniform foundation with nonuniform
	// geometry through every subsurface brick at the same water limit.
	void ProfileBedCapacity(bool Dense) {
		terrain::FieldLimits Limits;
		// Stress the water limit even if dense source geometry requires
		// a larger field. This setting is confined to the profiling fixture.
		if (Dense) Limits.OwnedBytes = 256 * 1024 * 1024;
		terrain::Field Field({}, Limits);
		std::vector<terrain::SampleWrite> Writes;
		Writes.reserve(32768);
		for (int Z = -16; Z < 16; ++Z) for (int X = -16; X < 16; ++X) {
			Writes.clear();
			for (int K = Z * 32; K < Z * 32 + 32; ++K) for (int Y = -32; Y < 0; ++Y)
				for (int I = X * 32; I < X * 32 + 32; ++I) {
					const auto D = std::int16_t(!Dense && Y < -8 ? -32767 :
						(Y + 6) * 512 + (K * 17 + I * 13) % 173);
					Writes.push_back({{I, Y, K}, {D, D < 0 ? 1u : 0u}});
				}
			const std::array Keys{terrain::ChunkKey{X, -1, Z}};
			auto Candidate = terrain::Field::Prepare(Field.Capture(Keys).value(), Writes);
			if (!Candidate) throw std::runtime_error(std::string(terrain::GetFieldErrorText(Candidate.error())));
			if (const auto Change = Field.Commit(std::move(*Candidate)); !Change)
				throw std::runtime_error(std::string(terrain::GetFieldErrorText(Change.error())));
		}
		std::cout << "[Water:Capacity] dense " << Dense << " terrain owned bytes " << Field.GetStats().OwnedBytes
			<< " source limit " << Limits.OwnedBytes << '\n';
		water::Description Sea{.Id = 1, .Center = {-0.5f, 0, -0.5f}, .Size = {1022, 1022}};
		Sea.Depth.Mode = water::DepthMode::Terrain;
		Sea.Depth.TerrainDepthLimit = 30;
		std::shared_ptr<water::BedCache> Cache;
		water::BedBudget Budget;
		const auto Capture = [&](const water::Coverage &Guard = {}) {
			Budget = {};
			const auto Start = Clock::now();
			water::CaptureBed(Sea, Field, Guard, Cache, Budget);
			return Elapsed(Start);
		};
		const auto Initial = Capture();
		const auto Full = Sea.Depth.TerrainBed;
		Require(Full && Budget.Tiles == water::MaximumBedTiles && Budget.Samples == water::MaximumBedSamples &&
			Budget.Rebuilt == Budget.Tiles && water::Evaluate(water::Prepare(std::array{Sea}, 10, 0, 1, 1), {}).InInfluence,
			"exact tile and scan budget admitted");
		std::cout << "[Water:Capacity] cold us " << Initial << " tiles " << Budget.Tiles << " samples " << Budget.Samples
			<< " bytes " << Budget.Tiles * sizeof(water::BedTile) << '\n';
		std::vector<double> Times;
		for (int I = 0; I < 1000; ++I) {
			Times.push_back(Capture([](glm::vec3, glm::vec3) { return true; }));
			Require(!Budget.Rebuilt && Sea.Depth.TerrainBed == Full, "guarded capture shares all ready tiles");
		}
		Distribution("guarded-hit", Times);
		const auto Drop = Capture([](glm::vec3 P, glm::vec3) { return P.x < 0; });
		Require(!Budget.Rebuilt && Sea.Depth.TerrainBed != Full, "half coverage removed without scanning");
		const auto Return = Capture();
		Require(Budget.Rebuilt == 512 && Sea.Depth.TerrainBed->Revision == Full->Revision, "half coverage recovered");
		std::cout << "[Water:Capacity] half eviction us " << Drop << " half reload us " << Return << '\n';
		Sea.Depth.TerrainDepthLimit = 31;
		(void)Capture();
		Require(!Cache && !Sea.Depth.TerrainBed && Sea.Depth.Failure == water::Issue::BedLimit && !Budget.Rebuilt,
			"one layer over density cap denied without scanning");
	}

	void ProfileDepth() {
		terrain::Field Field;
		std::vector<terrain::SampleWrite> Writes;
		Writes.reserve(32768);
		for (int Z = -10; Z <= 10; ++Z) for (int X = -10; X <= 10; ++X) {
			Writes.clear();
			for (int K = Z * 32; K < Z * 32 + 32; ++K) for (int Y = -32; Y <= -6; ++Y)
				for (int I = X * 32; I < X * 32 + 32; ++I) Writes.push_back({{I, Y, K}, {-32767, 1}});
			const std::array Keys{terrain::ChunkKey{X, -1, Z}};
			auto Candidate = terrain::Field::Prepare(Field.Capture(Keys).value(), Writes);
			Require(Candidate && Field.Commit(std::move(*Candidate)).has_value(), "large terrain field construction");
		}
		water::Description Sea{.Id = 1, .Size = {640, 640}};
		Sea.Waves[0] = {1.25f, 88, 20, 0};
		Sea.Waves[1] = {0.2f, 32, -49, 56};
		Sea.WaveSpread = 0.85f;
		Sea.Depth.Mode = water::DepthMode::Terrain;
		std::shared_ptr<water::BedCache> Cache;
		water::BedBudget Budget;
		const auto Capture = [&] {
			Budget = {};
			water::CaptureBed(Sea, Field, {}, Cache, Budget);
			Require(Sea.Depth.TerrainBed && Sea.Depth.TerrainBed->Valid(), "benchmark bed admission");
		};
		auto Start = Clock::now();
		Capture();
		std::cout << "[Water:Bed] 640x640 first us " << Elapsed(Start) << " tiles " << Budget.Tiles
			<< " bytes " << Budget.Tiles * sizeof(water::BedTile) << " lattice samples " << Budget.Samples << '\n';
		Require(Budget.Tiles == 441 && Budget.Rebuilt == 441, "640-unit bed independent of wave cap");
		std::vector<double> Times;
		Times.reserve(10000);
		const auto Original = Sea.Depth.TerrainBed;
		for (int I = 0; I < 10000; ++I) {
			Start = Clock::now();
			Capture();
			Times.push_back(Elapsed(Start));
			Require(Sea.Depth.TerrainBed == Original && !Budget.Rebuilt, "retained bed hit");
		}
		Distribution("capture", Times);
		Times.clear();
		for (int I = 0; I < 256; ++I) {
			Edit(Field, std::array{terrain::SampleWrite{{1, -6, 0}, {std::int16_t(I & 1 ? -32767 : -128), 1}}});
			Start = Clock::now();
			Capture();
			Times.push_back(Elapsed(Start));
			Require(Budget.Rebuilt == 1, "single edit must replace one tile");
		}
		Distribution("local-edit", Times);

		std::array<FluidBoxMotion, MaximumFluidBodies> Hulls;
		std::array<glm::vec3, MaximumFluidSamples> Positions;
		std::array<FluidSample, MaximumFluidSamples> Samples;
		for (int Test = 0; Test < 4; ++Test) for (bool Columns : {false, true}) {
			auto Input = Sea;
			if (Test <= 1) {
				Input.Depth.TerrainBed.reset();
				Input.Depth.Mode = Test ? water::DepthMode::Fixed : water::DepthMode::Unbounded;
			}
			if (Test == 3) Input.Depth.WaveAttenuationDepth = 8;
			for (unsigned I = 0; I < MaximumFluidBodies; ++I) {
				auto &Hull = Hulls[I];
				Hull.Transform = CFrame(10 * float(I % 16) - 75, -0.37f, 12 * float(I / 16) - 42);
				Hull.Size = {7, 1.6f, 3.4f};
				Hull.CenterOfMass = Hull.Transform.Position;
				Hull.LinearVelocity = {0.8f, 0, 0.2f};
				Hull.Drag = 3;
				Hull.UseBuoyancyColumns = Columns;
			}
			Times.clear();
			double Sum = 0;
			for (int I = 0; I < 2200; ++I) {
				Start = Clock::now();
				const double Time = I * double(Step);
				const WaterFluidProvider Provider(water::Prepare(std::span(&Input, 1), 10, Time, I, 1));
				for (unsigned J = 0; J < MaximumFluidBodies; ++J)
					Require(BuildFluidBoxSamples(Hulls[J], std::span<glm::vec3, FluidSamplesPerBox>(
						Positions.data() + J * FluidSamplesPerBox, FluidSamplesPerBox)).Succeeded(), "hull sampling");
				Require(Provider.SampleBatch(Positions, Time, Samples).Succeeded(), "fleet coverage");
				for (unsigned J = 0; J < MaximumFluidBodies; ++J) {
					FluidBoxForces Forces;
					Require(ComputeFluidBoxForces(Hulls[J], std::span<const FluidSample, FluidSamplesPerBox>(
						Samples.data() + J * FluidSamplesPerBox, FluidSamplesPerBox), {0,-10,0}, Time, Forces).Succeeded(),
						"fleet displacement");
					Sum += Forces.Force.y + Forces.Torque.z;
				}
				if (I >= 200) Times.push_back(Elapsed(Start));
			}
			Require(Sum > 0 && std::isfinite(Sum), "no benchmark support");
			std::cout << "[Water:Fleet] test " << Test << " columns " << Columns << " checksum " << Sum << '\n';
			Distribution("128-hulls", Times);
		}
	}
}

int main(int Count, char **Arguments) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		TestDepthProperties();
		TestFixed();
		TestWetVolume();
		TestBedClassifier();
		TestTerrain();
		TestWorld();
		TestWakes();
		TestBank(Count == 2 && std::string_view(Arguments[1]) == "--fleet");
		if (Count == 2 && std::string_view(Arguments[1]) == "--profile") ProfileDepth();
		if (Count == 2 && std::string_view(Arguments[1]) == "--capacity") {
			ProfileBedCapacity(false);
			ProfileBedCapacity(true);
		}
		std::cout << "[Water:Depth] All checks passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Water:Depth] " << Error.what() << '\n';
		return 1;
	}
}
