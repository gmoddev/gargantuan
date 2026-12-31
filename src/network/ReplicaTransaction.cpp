#include "ReplicaTransaction.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/WireCodec.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace gargantuan::network::detail {
	namespace {
		SnapshotObject ToSnapshotObject(const PublishReplication &Publish) {
			return {
				WireObjectId::FromObjectId(Publish.Object),
				Publish.ClassSchemaId,
				Publish.DefinitionVersion,
				Publish.ClassName,
				Publish.Name,
				Publish.Parent ? std::optional(WireObjectId::FromObjectId(*Publish.Parent)) : std::nullopt,
				Publish.Properties,
				Publish.Attributes,
				Publish.Extensions,
				Publish.CustomProperties,
				Publish.Tags,
			};
		}

		void ApplyExtensionUpdate(SnapshotObject &Object, const ExtensionPropertyReplicationUpdate &Update) {
			const auto &Schema = GetActiveRuntimeSchemaRegistry();
			auto *Definition = Schema.FindExtensionById(Update.ExtensionSchemaId);
			auto *Property = Schema.FindExtensionProperty(Update.ExtensionSchemaId, Update.PropertyName);
			if (!Definition || Definition->DefinitionVersion != Update.DefinitionVersion || !Property ||
				!Schema.IsExtensionApplicableToClass(Update.ExtensionSchemaId, Object.ClassSchemaId))
				throw std::invalid_argument("Extension identity, version, property, or target is incompatible");
			(void)ValidateSchemaExtensionPropertyValue(Property->Type, Update.Value);
			auto State = std::ranges::find(
				Object.Extensions, Update.ExtensionSchemaId, &SnapshotExtensionState::ExtensionSchemaId
			);
			if (Update.Value == Property->DefaultValue) {
				if (State == Object.Extensions.end() || !State->Properties.erase(Update.PropertyName))
					throw std::invalid_argument("Extension update removes an absent override");
				if (State->Properties.empty()) Object.Extensions.erase(State);
				return;
			}
			if (State == Object.Extensions.end()) {
				Object.Extensions.push_back(
					{Update.ExtensionSchemaId, Update.DefinitionVersion, {{Update.PropertyName, Update.Value}}}
				);
				std::ranges::sort(Object.Extensions, {}, &SnapshotExtensionState::ExtensionSchemaId);
			} else {
				if (State->DefinitionVersion != Update.DefinitionVersion)
					throw std::invalid_argument("Extension state version is incompatible");
				State->Properties[Update.PropertyName] = Update.Value;
			}
		}

		void ApplyPropertyUpdate(SnapshotObject &Object, const PropertyReplicationUpdate &Update) {
			if (!Update.DeclaringClassSchemaId) {
				Object.Properties[Update.PropertyName] = Update.Value;
				return;
			}
			const auto &Schema = GetActiveRuntimeSchemaRegistry();
			auto *Definition = Schema.FindClassById(*Update.DeclaringClassSchemaId);
			auto *Property = Schema.FindCustomClassProperty(*Update.DeclaringClassSchemaId, Update.PropertyName);
			if (!Definition || !Update.DefinitionVersion ||
				Definition->DefinitionVersion != *Update.DefinitionVersion || !Property ||
				!Schema.IsClassDerivedFrom(Object.ClassSchemaId, *Update.DeclaringClassSchemaId))
				throw std::invalid_argument("Custom property identity, version, or target is incompatible");
			(void)ValidateSchemaExtensionPropertyValue(Property->Type, Update.Value);
			auto State = std::ranges::find(
				Object.CustomProperties,
				*Update.DeclaringClassSchemaId,
				&SnapshotCustomClassState::DeclaringClassSchemaId
			);
			if (Update.Value == Property->DefaultValue) {
				if (State == Object.CustomProperties.end() || !State->Properties.erase(Update.PropertyName))
					throw std::invalid_argument("Custom property update removes an absent override");
				if (State->Properties.empty()) Object.CustomProperties.erase(State);
				return;
			}
			if (State == Object.CustomProperties.end()) {
				Object.CustomProperties.push_back(
					{*Update.DeclaringClassSchemaId, *Update.DefinitionVersion, {{Update.PropertyName, Update.Value}}}
				);
				std::ranges::sort(Object.CustomProperties, {}, &SnapshotCustomClassState::DeclaringClassSchemaId);
			} else {
				if (State->DefinitionVersion != *Update.DefinitionVersion)
					throw std::invalid_argument("Custom property state version is incompatible");
				State->Properties[Update.PropertyName] = Update.Value;
			}
		}

		void ApplyAttributeUpdate(
			decltype(SnapshotObject::Attributes) &Attributes, const AttributeReplicationUpdate &Update
		) {
			if (Update.Value)
				Attributes[Update.AttributeName] = *Update.Value;
			else if (!Attributes.erase(Update.AttributeName))
				throw std::invalid_argument("Attribute removal targets an absent value");
		}

		struct CommittedLookup {
			const Snapshot &State;
			const std::vector<std::size_t> &Order;

			std::optional<std::size_t> Find(WireObjectId Id) const {
				const auto Position = std::ranges::lower_bound(
					Order, Id, {}, [&](std::size_t Offset) { return State.Objects[Offset].Id; }
				);
				if (Position == Order.end() || State.Objects[*Position].Id != Id) return std::nullopt;
				return *Position;
			}

			bool PrepareValues(const ReplicationFrame &Frame, runtime_detail::ReplicaValueEdits &Edits) const {
				if (!std::ranges::all_of(Frame.Operations, [](const auto &Operation) {
					if (std::holds_alternative<AttributeReplicationUpdate>(Operation.Intent)) return true;
					const auto *Update = std::get_if<PropertyReplicationUpdate>(&Operation.Intent);
					return Update && !Update->DeclaringClassSchemaId;
				})) return false;
				// Keep the last value for static and native preflight. Live commit
				// still visits every setter in wire order, including repeated keys.
				Edits.Slots.resize(State.Objects.size());
				Edits.Changes.reserve(std::min(Frame.Operations.size(), State.Objects.size()));
				const auto Stage = [&](ObjectId Id) -> runtime_detail::ReplicaValueEdit & {
					const auto Offset = Find(WireObjectId::FromObjectId(Id));
					if (!Offset) throw std::invalid_argument("Replication operation targets an unpublished object");
					auto &Slot = Edits.Slots[*Offset];
					if (!Slot) {
						Edits.Changes.push_back({*Offset, std::nullopt, std::nullopt});
						Slot = Edits.Changes.size();
						runtime_detail::CountWork(runtime_detail::WorkCounter::ClientCopiedIdentities);
					}
					return Edits.Changes[Slot - 1];
				};
				for (const auto &Operation : Frame.Operations) {
					if (const auto *Update = std::get_if<AttributeReplicationUpdate>(&Operation.Intent)) {
						auto &Edit = Stage(Update->Object);
						if (!Edit.Attributes) Edit.Attributes.emplace(State.Objects[Edit.Offset].Attributes);
						ApplyAttributeUpdate(*Edit.Attributes, *Update);
					} else {
						const auto &Property = std::get<PropertyReplicationUpdate>(Operation.Intent);
						auto &Edit = Stage(Property.Object);
						if (!Edit.Properties) Edit.Properties.emplace(State.Objects[Edit.Offset].Properties);
						(*Edit.Properties)[Property.PropertyName] = Property.Value;
					}
				}
				return true;
			}

			bool Matches(const ReplicationOperation &Operation) const {
				const auto *Value = std::get_if<PropertyReplicationUpdate>(&Operation.Intent);
				if (!Value || Value->DeclaringClassSchemaId) return false;
				const auto Offset = Find(WireObjectId::FromObjectId(Value->Object));
				if (!Offset) return false;
				const auto &Properties = State.Objects[*Offset].Properties;
				const auto It = Properties.find(Value->PropertyName);
				if (It == Properties.end() || It->second != Value->Value) return false;
				// Preserve signed zero in the authoritative rollback image. A
				// representation mismatch requires fresh preflight.
				return std::visit([&](const auto &Previous) {
					using T = std::decay_t<decltype(Previous)>;
					if constexpr (std::is_trivially_copyable_v<T> && !std::is_empty_v<T>)
						return std::memcmp(&Previous, &std::get<T>(Value->Value), sizeof(T)) == 0;
					return true;
				}, It->second);
			}
		};

		bool IsRemoval(const ReplicationOperation &Operation) {
			return std::holds_alternative<UnpublishReplication>(Operation.Intent) ||
				std::holds_alternative<DestroyReplication>(Operation.Intent);
		}

		// Original offsets stay valid until final compaction. Only publications
		// need additional offsets. A frame without removals needs no child index.
		struct IncrementalPlan {
			Snapshot &Candidate;
			CommittedLookup Original;
			bool TrackChildren;
			std::map<WireObjectId, std::size_t> Published;
			std::map<WireObjectId, std::set<WireObjectId>> Children;
			std::set<WireObjectId> Removed;
			std::set<WireObjectId> Lifecycle;

			IncrementalPlan(Snapshot &State, CommittedLookup Lookup, bool HasRemoval)
				: Candidate(State), Original(Lookup), TrackChildren(HasRemoval) {
				if (TrackChildren)
					for (const auto &Object : Candidate.Objects)
						if (Object.Parent) Children[*Object.Parent].insert(Object.Id);
			}

			SnapshotObject *Find(ObjectId Object) {
				const auto Id = WireObjectId::FromObjectId(Object);
				if (Removed.contains(Id)) return nullptr;
				if (const auto Offset = Original.Find(Id)) return &Candidate.Objects[*Offset];
				const auto It = Published.find(Id);
				return It == Published.end() ? nullptr : &Candidate.Objects[It->second];
			}

			void Remove(ObjectId Object) {
				auto *Root = Find(Object);
				if (!Root) throw std::invalid_argument("Removal targets an unpublished object");
				std::vector<WireObjectId> Pending{Root->Id};
				for (std::size_t Index = 0; Index < Pending.size(); ++Index) {
					const auto Id = Pending[Index];
					if (!Removed.insert(Id).second)
						throw std::invalid_argument("Replica removal encountered a hierarchy cycle");
					if (const auto It = Children.find(Id); It != Children.end())
						Pending.insert(Pending.end(), It->second.begin(), It->second.end());
				}
				if (Root->Parent) Children[*Root->Parent].erase(Root->Id);
			}

			void Apply(const ReplicationOperation &Operation) {
				std::visit(
					[&](const auto &Value) {
						using Type = std::decay_t<decltype(Value)>;
						if constexpr (std::is_same_v<Type, PublishReplication>) {
							if (!Lifecycle.insert(WireObjectId::FromObjectId(Value.Object)).second)
								throw std::invalid_argument("Object has multiple lifecycle operations in one frame");
							if (Removed.contains(WireObjectId::FromObjectId(Value.Object)) || Find(Value.Object))
								throw std::invalid_argument("Publish targets an already materialized object");
							if (Value.Parent && !Find(*Value.Parent))
								throw std::invalid_argument("Publish parent is not materialized");
							Candidate.Objects.push_back(ToSnapshotObject(Value));
							Published.emplace(Candidate.Objects.back().Id, Candidate.Objects.size() - 1);
							if (TrackChildren && Candidate.Objects.back().Parent)
								Children[*Candidate.Objects.back().Parent].insert(Candidate.Objects.back().Id);
						} else if constexpr (std::is_same_v<Type, UnpublishReplication> ||
											 std::is_same_v<Type, DestroyReplication>) {
							if (!Lifecycle.insert(WireObjectId::FromObjectId(Value.Object)).second)
								throw std::invalid_argument("Object has multiple lifecycle operations in one frame");
							Remove(Value.Object);
						} else {
							auto *Object = Find(Value.Object);
							if (!Object)
								throw std::invalid_argument("Replication operation targets an unpublished object");
							if constexpr (std::is_same_v<Type, PropertyReplicationUpdate>) {
								ApplyPropertyUpdate(*Object, Value);
							} else if constexpr (std::is_same_v<Type, ExtensionPropertyReplicationUpdate>)
								ApplyExtensionUpdate(*Object, Value);
							else if constexpr (std::is_same_v<Type, ReparentReplication>) {
								if (Value.Parent && !Find(*Value.Parent))
									throw std::invalid_argument("Reparent target is unpublished");
								if (TrackChildren && Object->Parent) Children[*Object->Parent].erase(Object->Id);
								Object->Parent = Value.Parent ? std::optional(WireObjectId::FromObjectId(*Value.Parent))
															  : std::nullopt;
								if (TrackChildren && Object->Parent) Children[*Object->Parent].insert(Object->Id);
							} else if constexpr (std::is_same_v<Type, AttributeReplicationUpdate>) {
								ApplyAttributeUpdate(Object->Attributes, Value);
							} else if constexpr (std::is_same_v<Type, TagAddedReplication>) {
								if (std::ranges::find(Object->Tags, Value.TagName) != Object->Tags.end())
									throw std::invalid_argument("Tag add duplicates membership");
								Object->Tags.push_back(Value.TagName);
								std::ranges::sort(Object->Tags);
							} else if constexpr (std::is_same_v<Type, TagRemovedReplication>) {
								if (!std::erase(Object->Tags, Value.TagName))
									throw std::invalid_argument("Tag removal targets absent membership");
							}
						}
					},
					Operation.Intent
				);
			}
		};
	}

	void ReplicaTransaction::Prepare(
		const ReplicationFrame &Frame,
		const Snapshot &Committed,
		std::vector<std::size_t> &Order,
		ReplicaMetrics &Metrics
	) {
		auto Started = std::chrono::steady_clock::now();
		if (Frame.Kind == ReplicationMessageKind::Baseline) {
			LayoutChanged = true;
			Candidate.Cursor.NextSequence = 1;
			Candidate.Objects.reserve(Frame.Operations.size());
			for (const auto &Operation : Frame.Operations) {
				const auto *Publish = std::get_if<PublishReplication>(&Operation.Intent);
				if (!Publish) throw std::invalid_argument("Baseline contains a non-publish operation");
				Candidate.Objects.push_back(ToSnapshotObject(*Publish));
			}
			const auto Root = std::ranges::find_if(Candidate.Objects, [](const auto &Object) { return !Object.Parent; });
			if (Root == Candidate.Objects.end()) throw std::invalid_argument("Baseline has no root object");
			Candidate.Cursor.Scope = Root->Id.ToObjectId();
		} else {
			if (Frame.Operations.empty()) {
				Reuse = true;
				return;
			}
			if (Order.empty()) {
				std::vector<std::size_t> Offsets(Committed.Objects.size());
				std::iota(Offsets.begin(), Offsets.end(), std::size_t{0});
				const auto Identity = [&](std::size_t Offset) { return Committed.Objects[Offset].Id; };
				if (!std::ranges::is_sorted(Offsets, {}, Identity)) std::ranges::sort(Offsets, {}, Identity);
				runtime_detail::CountWork(runtime_detail::WorkCounter::ClientIndexedIdentities, Offsets.size());
				Order = std::move(Offsets);
			}
			const CommittedLookup Lookup{Committed, Order};
			Reuse = std::ranges::all_of(Frame.Operations, [&](const auto &Op) { return Lookup.Matches(Op); });
			if (!Reuse) {
				const auto CopyStarted = std::chrono::steady_clock::now();
				const bool ValuesOnly = Lookup.PrepareValues(Frame, Edits);
				if (!ValuesOnly) {
					Candidate = Committed;
					runtime_detail::CountWork(
						runtime_detail::WorkCounter::ClientCopiedIdentities, Candidate.Objects.size()
					);
				}
				const auto Copied = std::chrono::steady_clock::now();
				Started += Copied - CopyStarted;
				const auto CopyTime = std::chrono::duration_cast<std::chrono::nanoseconds>(Copied - CopyStarted).count();
				Metrics.CandidateCopyNanoseconds += CopyTime;
				runtime_detail::RecordReportedWork(runtime_detail::WorkPhase::ReplicaCandidateCopy, CopyTime);
				if (!ValuesOnly) {
					IncrementalPlan Plan(Candidate, Lookup, std::ranges::any_of(Frame.Operations, IsRemoval));
					for (const auto &Operation : Frame.Operations) Plan.Apply(Operation);
					LayoutChanged = !Plan.Lifecycle.empty();
					if (!Plan.Removed.empty())
						std::erase_if(Candidate.Objects, [&](const auto &Object) {
							return Plan.Removed.contains(Object.Id);
						});
				}
			}
		}
		const auto Done = std::chrono::steady_clock::now();
		const auto Elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Done - Started).count();
		if (Frame.Kind == ReplicationMessageKind::Baseline) {
			Metrics.CandidateCopyNanoseconds += Elapsed;
			runtime_detail::RecordReportedWork(runtime_detail::WorkPhase::ReplicaCandidateCopy, Elapsed);
		} else {
			Metrics.SemanticValidationNanoseconds += Elapsed;
			runtime_detail::RecordReportedWork(runtime_detail::WorkPhase::ReplicaCandidatePlan, Elapsed);
		}
	}

	void ReplicaTransaction::Commit(Snapshot &Committed, std::vector<std::size_t> &Order) noexcept {
		if (Reuse) return;
		if (!Edits.Changes.empty()) {
			for (auto &Edit : Edits.Changes) {
				auto &Object = Committed.Objects[Edit.Offset];
				if (Edit.Properties) Object.Properties.swap(*Edit.Properties);
				if (Edit.Attributes) Object.Attributes.swap(*Edit.Attributes);
			}
			return;
		}
		if (LayoutChanged) Order.clear();
		Committed = std::move(Candidate);
	}
}
