// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "gargantuan/render/RenderPublication.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace gargantuan {
	using RenderClipPlanes = std::array<glm::vec4, 6>;
	using RenderBroadClipPlanes = std::array<glm::dvec4, 6>;
	enum class RenderVisibilityMode : std::uint8_t { Linear, Automatic, Indexed };
	inline constexpr std::size_t MinimumAutomaticVisibilityObjects = 1024;
	inline constexpr std::size_t MaximumRenderVisibilityObjects = 262144;

	[[nodiscard]] inline RenderClipPlanes GetRenderClipPlanes(const RenderCameraSnapshot &Camera) {
		const auto Rows = glm::transpose(Camera.ProjectionMatrix * Camera.ViewMatrix);
		return {Rows[3] + Rows[0], Rows[3] - Rows[0], Rows[3] + Rows[1], Rows[3] - Rows[1],
			Rows[2], Rows[3] - Rows[2]};
	}

	// This is the existing local-coordinate camera oracle, including its exact
	// float operation order, finite fallthrough and conservative error margin.
	[[nodiscard]] inline bool OutsideRenderView(const RenderClipPlanes &Planes, const glm::mat4 &Model,
		const RenderBounds &Bounds) {
		const auto Center = Bounds.Minimum * 0.5f + Bounds.Maximum * 0.5f;
		const auto Extent = Bounds.Maximum * 0.5f - Bounds.Minimum * 0.5f;
		const auto ToLocal = glm::transpose(Model);
		for (const auto &Plane : Planes) {
			const auto LocalPlane = ToLocal * Plane;
			const auto Normal = glm::vec3(LocalPlane);
			const auto AbsoluteNormal = glm::abs(Normal);
			const auto Radius = glm::dot(AbsoluteNormal, Extent);
			const auto Distance = glm::dot(Normal, Center) + LocalPlane.w;
			const auto Margin = 1e-5f * (1.0f + glm::dot(AbsoluteNormal, glm::abs(Center)) +
				std::abs(LocalPlane.w) + Radius);
			if (std::isfinite(Distance) && std::isfinite(Radius) && Distance + Radius < -Margin) return true;
		}
		return false;
	}

	struct RenderVisibilityBounds {
		glm::dvec3 Minimum{}, Maximum{};
	};

	// Broad phase only. Unsupported/nonaffine/uncertain input belongs to the
	// always-candidate inventory, never to an empty spatial result.
	[[nodiscard]] inline std::optional<RenderVisibilityBounds> GetRenderVisibilityBounds(
		const glm::mat4 &Model, const RenderBounds &Local, glm::dvec3 *TranslationRoundoff = nullptr) {
		for (int Column = 0; Column < 4; ++Column) for (int Row = 0; Row < 4; ++Row)
			if (!std::isfinite(Model[Column][Row]) || std::abs(Model[Column][Row]) > 1e6f) return std::nullopt;
		if (Model[0].w != 0 || Model[1].w != 0 || Model[2].w != 0 || Model[3].w != 1) return std::nullopt;
		for (int Axis = 0; Axis < 3; ++Axis)
			if (!std::isfinite(Local.Minimum[Axis]) || !std::isfinite(Local.Maximum[Axis]) ||
				Local.Minimum[Axis] > Local.Maximum[Axis] ||
				std::max(std::abs(Local.Minimum[Axis]), std::abs(Local.Maximum[Axis])) > 1e6f) return std::nullopt;
		const glm::dmat4 Matrix(Model);
		const auto Center = (glm::dvec3(Local.Minimum) + glm::dvec3(Local.Maximum)) * .5;
		const auto Extent = (glm::dvec3(Local.Maximum) - glm::dvec3(Local.Minimum)) * .5;
		const auto WorldCenter = glm::dvec3(Matrix * glm::dvec4(Center, 1));
		const auto WorldExtent = glm::abs(glm::dvec3(Matrix[0])) * Extent.x +
			glm::abs(glm::dvec3(Matrix[1])) * Extent.y + glm::abs(glm::dvec3(Matrix[2])) * Extent.z;
		const auto Magnitude = glm::max(glm::abs(glm::dvec3(Local.Minimum)), glm::abs(glm::dvec3(Local.Maximum)));
		const auto Products = glm::abs(glm::dvec3(Matrix[0])) * Magnitude.x +
			glm::abs(glm::dvec3(Matrix[1])) * Magnitude.y + glm::abs(glm::dvec3(Matrix[2])) * Magnitude.z +
			glm::abs(glm::dvec3(Matrix[3]));
		// Account for float local-plane/dot association as well as cancellation
		// in transformed corners. Later broad tests add their own plane margin.
		const auto Padding = (Products + glm::dvec3(1)) * 0.0001;
		// Both evaluations share the linear/local products. Allow any supported
		// replacement translation, plus ample rounding/association error in each
		// endpoint evaluation. This witness is used only for retained translation.
		if (TranslationRoundoff) *TranslationRoundoff = 128 * std::numeric_limits<double>::epsilon() *
			(Products + glm::dvec3(2e6 + 1));
		return RenderVisibilityBounds{WorldCenter - WorldExtent - Padding, WorldCenter + WorldExtent + Padding};
	}

	struct RenderVisibilityIdentity { ObjectId Object; std::size_t Ordinal{}; };
	struct RenderVisibilityStatistics {
		std::uint64_t IndexedObjects{}, KnownBounds{}, UnknownBounds{}, Nodes{}, CapacityBytes{};
		std::uint64_t VectorCapacityBytes{}, HashPayloadEstimateBytes{};
		std::uint64_t Insertions{}, Removals{}, Updates{}, Reinsertions{}, BoundsRetained{}, MaintenanceFailures{};
		// Full helper calls owned by UpsertTransformed; raw precomputed Upsert
		// callers remain responsible for their own external bounds computation.
		std::uint64_t FullBoundsCalculations{}, TranslationAttempts{}, TranslationRetained{};
		std::uint64_t NodesVisited{}, BroadPlaneTests{}, Candidates{}, RejectedObjects{};
		std::uint64_t ActiveObjects{}, ActiveCandidates{}, ActiveRejectedObjects{};
		std::uint64_t SelectedObjects{}, LocalFrustumTests{};
		std::uint64_t QueryNanoseconds{}, BuildNanoseconds{}, LastMaintenanceNanoseconds{};
		bool UsedIndex{};
	};

	// Renderer-owned dynamic AABB tree. No Instance, spatial-domain or device
	// authority. Leaf IDs are full generation-safe values; tree order is never
	// draw order. Callers refresh ordinals from the actual legacy map order.
	class RenderVisibilityIndex final {
	  public:
		void Clear() {
			Entries.clear(); Nodes.clear(); Unknown.clear(); Stack.clear(); Root = Free = -1; LiveNodes = ActiveObjects = 0;
		}
		[[nodiscard]] std::size_t Size() const { return Entries.size(); }
		[[nodiscard]] std::optional<RenderMeshIdentity> GetMesh(ObjectId Object) const {
			const auto At = Entries.find(Object); return At == Entries.end() ? std::nullopt : At->second.Mesh;
		}
		[[nodiscard]] std::size_t GetOrdinal(ObjectId Object) const {
			const auto At = Entries.find(Object); return At == Entries.end() ? 0 : At->second.Ordinal;
		}
		void SetOrdinal(ObjectId Object, std::size_t Ordinal) { Entries.at(Object).Ordinal = Ordinal; }
		void Upsert(ObjectId Object, std::size_t Ordinal, std::optional<RenderVisibilityBounds> Bounds,
			std::optional<RenderMeshIdentity> Mesh = {}, bool Active = true) {
			UpsertBounds(Object, Ordinal, Bounds, Mesh, Active, {}, {});
		}
		// The owner has proved unchanged linear/local geometry before trying this
		// path. The anchor is the last full bounds calculation, not the last move:
		// repeated small moves cannot walk an object out of the retained fat leaf.
		[[nodiscard]] bool TryRetainTranslation(ObjectId Object, const glm::vec3 &Position, bool Active) {
			++Totals.TranslationAttempts;
			const auto At = Entries.find(Object);
			if (At == Entries.end()) return false;
			auto &Value = At->second;
			if (Value.Leaf < 0) return false;
			for (int Axis = 0; Axis < 3; ++Axis)
				if (!std::isfinite(Position[Axis]) || std::abs(Position[Axis]) > 1e6f ||
					Value.TranslationRadius[Axis] < 0 ||
					std::abs(double(Position[Axis]) - double(Value.TranslationAnchor[Axis])) > Value.TranslationRadius[Axis])
					return false;
			SetActive(Value, Active);
			++Totals.Updates; ++Totals.BoundsRetained; ++Totals.TranslationRetained;
			return true;
		}
		// Full fallback and initial preparation. Retain the existing ordinal, or
		// zero until a new object's legacy ordinal is assigned by the owner.
		void UpsertTransformed(ObjectId Object, const glm::mat4 &Model, const RenderBounds *Local,
			std::optional<RenderMeshIdentity> Mesh = {}, bool Active = true) {
			if (Local) ++Totals.FullBoundsCalculations;
			glm::dvec3 Roundoff{};
			const auto Bounds = Local ? GetRenderVisibilityBounds(Model, *Local, &Roundoff) : std::nullopt;
			UpsertBounds(Object, {}, Bounds, Mesh, Active,
				Bounds ? std::optional(glm::vec3(Model[3])) : std::nullopt, Roundoff);
		}
	  private:
		void UpsertBounds(ObjectId Object, std::optional<std::size_t> Ordinal, std::optional<RenderVisibilityBounds> Bounds,
			std::optional<RenderMeshIdentity> Mesh, bool Active, std::optional<glm::vec3> Translation, const glm::dvec3 &Roundoff) {
			if (!Object.IsValid()) throw std::invalid_argument("[Renderer:Visibility] Invalid object identity");
			if (Entries.size() == MaximumRenderVisibilityObjects && !Entries.contains(Object))
				throw std::length_error("[Renderer:Visibility] Index object capacity exceeded");
			const auto [At, Created] = Entries.try_emplace(Object);
			auto &Value = At->second; if (Ordinal) Value.Ordinal = *Ordinal; Value.Mesh = Mesh;
			Value.TranslationRadius = glm::dvec3(-1);
			if (!Created && Value.Active) --ActiveObjects;
			Value.Active=Active; if (Active) ++ActiveObjects;
			if (Created) ++Totals.Insertions; else ++Totals.Updates;
			if (Bounds && !Valid(*Bounds)) Bounds.reset();
			if (!Bounds) {
				if (Value.Leaf >= 0) { RemoveLeaf(Value.Leaf); Release(Value.Leaf); Value.Leaf = -1; }
				if (Value.Unknown == NoUnknown) { Value.Unknown = Unknown.size(); Unknown.push_back(Object); }
				return;
			}
			if (Value.Leaf >= 0 && Contains(Nodes[Value.Leaf].Bounds, *Bounds)) {
				RememberTranslation(Value, *Bounds, Translation, Roundoff); ++Totals.BoundsRetained; return;
			}
			if (Value.Unknown != NoUnknown) RemoveUnknown(Value);
			if (Value.Leaf >= 0) { RemoveLeaf(Value.Leaf); ++Totals.Reinsertions; }
			else Value.Leaf = Allocate();
			const auto Extent = (Bounds->Maximum - Bounds->Minimum) * .025 + glm::dvec3(.1);
			Nodes[Value.Leaf] = Node{.Bounds={Bounds->Minimum-Extent, Bounds->Maximum+Extent}, .Object=Object, .Height=0};
			InsertLeaf(Value.Leaf);
			RememberTranslation(Value, *Bounds, Translation, Roundoff);
		}
	  public:
		void Remove(ObjectId Object) {
			const auto At = Entries.find(Object); if (At == Entries.end()) return;
			if (At->second.Leaf >= 0) { RemoveLeaf(At->second.Leaf); Release(At->second.Leaf); }
			else RemoveUnknown(At->second);
			if (At->second.Active) --ActiveObjects;
			Entries.erase(At); ++Totals.Removals;
		}
		template<class PlaneArray> void Query(const PlaneArray &Planes, std::vector<RenderVisibilityIdentity> &Output,
			RenderVisibilityStatistics &Stats) const {
			Stats = GetStatistics(); Output.clear(); Stack.clear();
			const auto Append=[&](ObjectId Object) { const auto &Value=Entries.at(Object);
				Output.push_back({Object,Value.Ordinal}); Stats.ActiveCandidates+=Value.Active; };
			for (const auto Object : Unknown) Append(Object);
			if (Root >= 0) Stack.push_back(Root);
			while (!Stack.empty()) {
				const auto Position = Stack.back(); Stack.pop_back(); ++Stats.NodesVisited;
				const auto &Value = Nodes[Position];
				if (Outside(Planes, Value.Bounds, Stats)) continue;
				if (Value.Leaf()) Append(Value.Object);
				else { Stack.push_back(Value.Left); Stack.push_back(Value.Right); }
			}
			std::ranges::sort(Output, {}, &RenderVisibilityIdentity::Ordinal);
			Stats.Candidates = Output.size(); Stats.RejectedObjects = Entries.size() - Output.size(); Stats.UsedIndex = true;
			Stats.ActiveRejectedObjects=ActiveObjects-Stats.ActiveCandidates;
			const auto Memory=GetStatistics();
			Stats.VectorCapacityBytes=Memory.VectorCapacityBytes; Stats.CapacityBytes=Memory.CapacityBytes;
		}
		[[nodiscard]] RenderVisibilityStatistics GetStatistics() const {
			auto Result = Totals; Result.IndexedObjects = Entries.size(); Result.UnknownBounds = Unknown.size();
			Result.ActiveObjects=ActiveObjects;
			Result.KnownBounds = Entries.size() - Unknown.size(); Result.Nodes = LiveNodes;
			Result.VectorCapacityBytes=Nodes.capacity()*sizeof(Node)+Unknown.capacity()*sizeof(ObjectId)+Stack.capacity()*sizeof(int);
			Result.HashPayloadEstimateBytes=Entries.size()*sizeof(decltype(Entries)::value_type)+Entries.bucket_count()*sizeof(void*);
			Result.CapacityBytes=Result.VectorCapacityBytes+Result.HashPayloadEstimateBytes;
			return Result;
		}
		[[nodiscard]] bool Verify() const {
			std::size_t Leaves=0, Count=0, Active=0;
			std::vector<int> Pending; if (Root>=0) Pending.push_back(Root);
			while (!Pending.empty()) {
				const auto At=Pending.back(); Pending.pop_back(); if (++Count>Nodes.size()) return false;
				if (At<0 || std::size_t(At)>=Nodes.size()) return false;
				const auto &Value=Nodes[At]; if (!Valid(Value.Bounds)) return false;
				if (Value.Leaf()) {
					const auto Entry=Entries.find(Value.Object);
					if (Entry==Entries.end() || Entry->second.Leaf!=At) return false; ++Leaves;
				} else {
					if (Value.Left<0 || Value.Right<0 || std::size_t(Value.Left)>=Nodes.size() || std::size_t(Value.Right)>=Nodes.size() ||
						Nodes[Value.Left].Parent!=At || Nodes[Value.Right].Parent!=At ||
						!Contains(Value.Bounds,Nodes[Value.Left].Bounds) || !Contains(Value.Bounds,Nodes[Value.Right].Bounds) ||
						Value.Height!=1+std::max(Nodes[Value.Left].Height,Nodes[Value.Right].Height)) return false;
					Pending.push_back(Value.Left); Pending.push_back(Value.Right);
				}
			}
			if (Count!=LiveNodes || Leaves+Unknown.size()!=Entries.size()) return false;
			for (std::size_t I=0;I<Unknown.size();++I)
				if (!Entries.contains(Unknown[I]) || Entries.at(Unknown[I]).Unknown!=I || Entries.at(Unknown[I]).Leaf>=0) return false;
			for (const auto &[Object,Value]:Entries) { (void)Object; Active+=Value.Active; }
			if (Active!=ActiveObjects) return false;
			return Root<0 || Nodes[Root].Parent<0;
		}

	  private:
		static constexpr auto NoUnknown = std::numeric_limits<std::size_t>::max();
		struct Entry {
			int Leaf=-1; std::size_t Unknown=NoUnknown, Ordinal{}; std::optional<RenderMeshIdentity> Mesh; bool Active=true;
			glm::vec3 TranslationAnchor{};
			glm::dvec3 TranslationRadius{-1};
		};
		struct Node {
			RenderVisibilityBounds Bounds;
			ObjectId Object;
			int Parent=-1, Left=-1, Right=-1, Height=-1;
			[[nodiscard]] bool Leaf() const { return Left<0; }
		};
		static bool Valid(const RenderVisibilityBounds &B) {
			for (int I=0;I<3;++I) if (!std::isfinite(B.Minimum[I]) || !std::isfinite(B.Maximum[I]) || B.Minimum[I]>B.Maximum[I]) return false;
			return true;
		}
		static bool Contains(const RenderVisibilityBounds &A, const RenderVisibilityBounds &B) {
			return glm::all(glm::lessThanEqual(A.Minimum,B.Minimum)) && glm::all(glm::greaterThanEqual(A.Maximum,B.Maximum));
		}
		void SetActive(Entry &Value, bool Active) {
			if (Value.Active != Active) { if (Active) ++ActiveObjects; else --ActiveObjects; Value.Active = Active; }
		}
		void RememberTranslation(Entry &Value, const RenderVisibilityBounds &Bounds,
			const std::optional<glm::vec3> &Translation, const glm::dvec3 &Roundoff) {
			if (!Translation) return;
			const auto &Fat = Nodes[Value.Leaf].Bounds;
			// In GetRenderVisibilityBounds, unchanged linear/local terms cancel;
			// translating by D changes each endpoint by at most 1.0001*abs(D),
			// plus the per-axis double allowance from the full helper. Padding is
			// Lipschitz in translation even when the linear products cancel.
			Value.TranslationAnchor = *Translation;
			Value.TranslationRadius = (glm::min(Bounds.Minimum - Fat.Minimum, Fat.Maximum - Bounds.Maximum) -
				Roundoff) / 1.0001;
			for (int Axis = 0; Axis < 3; ++Axis)
				Value.TranslationRadius[Axis] = std::nextafter(Value.TranslationRadius[Axis], -std::numeric_limits<double>::infinity());
		}
		static RenderVisibilityBounds Union(const RenderVisibilityBounds &A, const RenderVisibilityBounds &B) {
			return {glm::min(A.Minimum,B.Minimum),glm::max(A.Maximum,B.Maximum)};
		}
		static double Area(const RenderVisibilityBounds &B) {
			const auto D=B.Maximum-B.Minimum; return 2*(D.x*D.y+D.y*D.z+D.z*D.x);
		}
		template<class PlaneArray> static bool Outside(const PlaneArray &Planes, const RenderVisibilityBounds &B, RenderVisibilityStatistics &Stats) {
			for (const auto &P:Planes) {
				++Stats.BroadPlaneTests;
				const glm::dvec4 Plane(P);
				if (!std::isfinite(Plane.x)||!std::isfinite(Plane.y)||!std::isfinite(Plane.z)||!std::isfinite(Plane.w)) continue;
				// The exact camera oracle intentionally falls through float overflow.
				// Bound this broad test's coefficient domain so wider double math
				// cannot reject a leaf whose float local-plane arithmetic is uncertain.
				if (glm::any(glm::greaterThan(glm::abs(Plane),glm::dvec4(1e20)))) continue;
				const glm::dvec3 Support{Plane.x>=0?B.Maximum.x:B.Minimum.x,Plane.y>=0?B.Maximum.y:B.Minimum.y,
					Plane.z>=0?B.Maximum.z:B.Minimum.z};
				const auto Distance=glm::dot(glm::dvec3(Plane),Support)+Plane.w;
				const auto Magnitude=glm::max(glm::abs(B.Minimum),glm::abs(B.Maximum));
				const auto Margin=.0001*(1+glm::dot(glm::abs(glm::dvec3(Plane)),Magnitude)+std::abs(Plane.w));
				if (std::isfinite(Distance)&&std::isfinite(Margin)&&Distance < -Margin) return true;
			}
			return false;
		}
		int Allocate() {
			int Result;
			if (Free>=0) { Result=Free; Free=Nodes[Result].Parent; Nodes[Result]={}; }
			else { Result=static_cast<int>(Nodes.size()); Nodes.emplace_back(); }
			++LiveNodes; return Result;
		}
		void Release(int At) { Nodes[At].Height=-1; Nodes[At].Parent=Free; Free=At; --LiveNodes; }
		void RemoveUnknown(Entry &Value) {
			if (Value.Unknown==NoUnknown) return;
			const auto Last=Unknown.back(); Unknown[Value.Unknown]=Last; Entries.at(Last).Unknown=Value.Unknown;
			Unknown.pop_back(); Value.Unknown=NoUnknown;
		}
		void ReplaceChild(int Parent, int Before, int After) {
			if (Parent<0) Root=After;
			else if (Nodes[Parent].Left==Before) Nodes[Parent].Left=After;
			else Nodes[Parent].Right=After;
		}
		void Refit(int At) {
			auto &N=Nodes[At]; N.Bounds=Union(Nodes[N.Left].Bounds,Nodes[N.Right].Bounds);
			N.Height=1+std::max(Nodes[N.Left].Height,Nodes[N.Right].Height);
		}
		int Balance(int A) {
			if (Nodes[A].Leaf() || Nodes[A].Height<2) return A;
			const auto B=Nodes[A].Left,C=Nodes[A].Right;
			const auto Difference=Nodes[C].Height-Nodes[B].Height;
			if (Difference>1) {
				const auto F=Nodes[C].Left,G=Nodes[C].Right,P=Nodes[A].Parent;
				ReplaceChild(P,A,C); Nodes[C].Parent=P; Nodes[C].Left=A; Nodes[A].Parent=C;
				if (Nodes[F].Height>Nodes[G].Height) { Nodes[C].Right=F; Nodes[A].Right=G; Nodes[G].Parent=A; }
				else { Nodes[C].Right=G; Nodes[A].Right=F; Nodes[F].Parent=A; }
				Refit(A); Refit(C); return C;
			}
			if (Difference < -1) {
				const auto D=Nodes[B].Left,E=Nodes[B].Right,P=Nodes[A].Parent;
				ReplaceChild(P,A,B); Nodes[B].Parent=P; Nodes[B].Right=A; Nodes[A].Parent=B;
				if (Nodes[D].Height>Nodes[E].Height) { Nodes[B].Left=D; Nodes[A].Left=E; Nodes[E].Parent=A; }
				else { Nodes[B].Left=E; Nodes[A].Left=D; Nodes[D].Parent=A; }
				Refit(A); Refit(B); return B;
			}
			return A;
		}
		void FixUp(int At) {
			while (At>=0) { At=Balance(At); Refit(At); At=Nodes[At].Parent; }
		}
		void InsertLeaf(int Leaf) {
			if (Root<0) { Root=Leaf; Nodes[Leaf].Parent=-1; return; }
			auto Sibling=Root;
			while (!Nodes[Sibling].Leaf()) {
				const auto L=Nodes[Sibling].Left,R=Nodes[Sibling].Right;
				const auto Combined=Union(Nodes[Sibling].Bounds,Nodes[Leaf].Bounds);
				const auto Inherited=2*(Area(Combined)-Area(Nodes[Sibling].Bounds));
				const auto Cost=[&](int N) { const auto A=Area(Union(Nodes[N].Bounds,Nodes[Leaf].Bounds));
					return Inherited + (Nodes[N].Leaf()?A:A-Area(Nodes[N].Bounds)); };
				const auto LC=Cost(L),RC=Cost(R);
				if (2*Area(Combined)<LC && 2*Area(Combined)<RC) break;
				Sibling=LC<=RC?L:R;
			}
			const auto OldParent=Nodes[Sibling].Parent, Parent=Allocate();
			Nodes[Parent]={.Bounds=Union(Nodes[Sibling].Bounds,Nodes[Leaf].Bounds),.Parent=OldParent,
				.Left=Sibling,.Right=Leaf,.Height=Nodes[Sibling].Height+1};
			Nodes[Sibling].Parent=Parent; Nodes[Leaf].Parent=Parent; ReplaceChild(OldParent,Sibling,Parent); FixUp(Parent);
		}
		void RemoveLeaf(int Leaf) {
			if (Root==Leaf) { Root=-1; return; }
			const auto Parent=Nodes[Leaf].Parent, Grand=Nodes[Parent].Parent;
			const auto Sibling=Nodes[Parent].Left==Leaf?Nodes[Parent].Right:Nodes[Parent].Left;
			ReplaceChild(Grand,Parent,Sibling); Nodes[Sibling].Parent=Grand; Release(Parent);
			if (Grand>=0) FixUp(Grand); Nodes[Leaf].Parent=-1;
		}
		std::unordered_map<ObjectId,Entry> Entries;
		std::vector<Node> Nodes;
		std::vector<ObjectId> Unknown;
		mutable std::vector<int> Stack;
		int Root=-1,Free=-1;
		std::size_t LiveNodes{}, ActiveObjects{};
		RenderVisibilityStatistics Totals;
	};
}
