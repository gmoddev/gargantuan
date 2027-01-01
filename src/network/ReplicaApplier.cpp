#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/SpatialTransferProtection.hpp"
#include "ReplicaNotifications.hpp"
#include "ReplicaTransaction.hpp"
#include "DecodedReplicationFrame.hpp"
#include "../runtime/RuntimeWorkDiagnostics.hpp"
#include "../runtime/SnapshotValidation.hpp"

#include "gargantuan/InstanceProperty.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/datatypes/Enum.hpp"
#include "gargantuan/datatypes/Signal.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/WireCodec.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <set>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace gargantuan::network {
	namespace {
		void ApplyPropertyToReplica(
			const PropertyReplicationUpdate &Update,
			const std::shared_ptr<Instance> &InstanceValue,
			const SnapshotLoadResult &Receiver
		) {
			auto *Property = InstanceValue->FindProperty(Update.PropertyName);
			if (!Property || Property->ReplicationPolicy != InstanceProperty::Replication::FutureReplicated ||
				!Property->Write)
				throw std::invalid_argument(
					"Replica property '" + Update.PropertyName + "' is unknown, read-only, or not replicated"
				);
			if (Update.DeclaringClassSchemaId) {
				if (!Update.DefinitionVersion || !Property->CustomSchemaPropertyType ||
					Property->DeclaringSchemaId != *Update.DeclaringClassSchemaId ||
					Property->DeclaringDefinitionVersion != *Update.DefinitionVersion ||
					InstanceValue->ApplyCustomClassPropertyMutation(
						*Update.DeclaringClassSchemaId,
						*Update.DefinitionVersion,
						Update.PropertyName,
						Update.Value,
						ScriptSecurityContext::CoreTrusted()
					) != MutationStatus::Success)
					throw std::invalid_argument("Replica rejected custom property state");
				return;
			}
			if (Property->CustomSchemaPropertyType)
				throw std::invalid_argument("Replica custom property identity is missing");
			if (std::holds_alternative<std::monostate>(Update.Value) ||
				std::holds_alternative<WireObjectReference>(Update.Value)) {
				if (!Property->WriteObjectReference)
					throw std::invalid_argument("Replica WireValue is not a reference property");
				std::shared_ptr<Instance> Referenced;
				if (const auto *Reference = std::get_if<WireObjectReference>(&Update.Value)) {
					Referenced = Receiver.Resolve(Reference->Object);
					if (!Referenced) throw std::invalid_argument("Replica reference is not materialized");
				}
				// A bilateral transfer may have already applied the exact durable assignment.
				if (Update.PropertyName == "SpatialRegion" && Property->ReadObjectReference &&
					Property->ReadObjectReference(InstanceValue.get()) == Referenced) {
					const auto Realm = InstanceValue->GetDataModel();
					const auto Protection = Realm ? Realm->GetSpatialTransferProtection() : nullptr;
					if (Protection && Protection->Controls(*InstanceValue)) return;
				}
				if (!runtime_detail::ReplicaCharacterProjection::TryWrite(*InstanceValue, Update.PropertyName, Referenced))
					Property->WriteObjectReference(InstanceValue.get(), Referenced);
				return;
			}
			if (const auto *EnumValue = std::get_if<WireEnumItem>(&Update.Value)) {
				if (!Property->WriteEnumValue || Property->ReflectedTypedef != "Enum." + EnumValue->EnumType)
					throw std::invalid_argument("Replica enum property type is incompatible");
				auto Type = Enums::GetEnums().find(EnumValue->EnumType);
				if (Type == Enums::GetEnums().end()) throw std::invalid_argument("Replica enum type is unknown");
				auto Item = Type->second->FromName(EnumValue->Item);
				if (!Item) throw std::invalid_argument("Replica enum item is unknown");
				Property->WriteEnumValue(InstanceValue.get(), Item->Value);
				return;
			}
			if ((Update.PropertyName == "CFrame" || Update.PropertyName == "Position") && Property->Read) {
				const auto Realm = InstanceValue->GetDataModel();
				const auto Protection = Realm ? Realm->GetSpatialTransferProtection() : nullptr;
				if (Protection && Protection->Controls(*InstanceValue) &&
					EncodeNativeWireValue(Property->Read(InstanceValue.get())) == Update.Value) return;
			}
			auto Native = DecodeNativeWireValue(Update.Value);
			if (!Native ||
				InstanceValue->ApplyPropertyMutation(Update.PropertyName, *Native, Enums::Permission::Engine) !=
					MutationStatus::Success)
				throw std::invalid_argument("Replica rejected property WireValue");
		}

		void ApplyPublishToReplica(
			const PublishReplication &Publish,
			const std::shared_ptr<Instance> &InstanceValue,
			SnapshotLoadResult &Receiver
		) {
			InstanceValue->SetName(Publish.Name);
			if (Publish.Parent) {
				auto Parent = Receiver.Resolve(WireObjectId::FromObjectId(*Publish.Parent));
				if (!Parent) throw std::invalid_argument("Replica publish parent is not materialized");
				InstanceValue->SetParent(Parent);
			}
			for (const auto &[Name, Value] : Publish.Properties)
				ApplyPropertyToReplica(PropertyReplicationUpdate{Publish.Object, Name, Value}, InstanceValue, Receiver);
			for (const auto &[Name, Value] : Publish.Attributes)
				if (InstanceValue->ApplyAttributeMutation(Name, Value, ScriptSecurityContext::CoreTrusted()) !=
					MutationStatus::Success)
					throw std::invalid_argument("Replica rejected published Attribute");
			for (const auto &State : Publish.Extensions)
				for (const auto &[Name, Value] : State.Properties)
					if (InstanceValue->ApplyExtensionPropertyMutation(
							State.ExtensionSchemaId,
							State.DefinitionVersion,
							Name,
							Value,
							ScriptSecurityContext::CoreTrusted()
						) != MutationStatus::Success)
						throw std::invalid_argument("Replica rejected published extension property");
			for (const auto &State : Publish.CustomProperties)
				for (const auto &[Name, Value] : State.Properties)
					if (InstanceValue->ApplyCustomClassPropertyMutation(
							State.DeclaringClassSchemaId,
							State.DefinitionVersion,
							Name,
							Value,
							ScriptSecurityContext::CoreTrusted()
						) != MutationStatus::Success)
						throw std::invalid_argument("Replica rejected published custom property");
			auto DataModelValue = std::dynamic_pointer_cast<DataModel>(Receiver.Root);
			if (!DataModelValue) throw std::invalid_argument("Replica root is not a DataModel");
			for (const auto &Tag : Publish.Tags)
				if (!DataModelValue->Tags.Add(
						DataModelValue->GetObjectId(),
						InstanceValue->GetObjectId(),
						Tag,
						ScriptSecurityContext::CoreTrusted()
					))
					throw std::invalid_argument("Replica rejected published Tag");
		}

		void PreparePublications(
			const ReplicationFrame &Frame, const SnapshotLoadResult &Objects, const ReplicaApplier::BeforePublish &Prepare
		) {
			if (!Prepare) return;
			for (const auto &Operation : Frame.Operations)
				if (const auto *Publish = std::get_if<PublishReplication>(&Operation.Intent)) {
					const auto Object = Objects.Resolve(WireObjectId::FromObjectId(Publish->Object));
					if (Object) Prepare(Publish->Object, Object);
				}
		}

		void RemoveReplicaObjects(SnapshotLoadResult &Receiver, std::span<const ReplicationOperation> Removals) {
			runtime_detail::WorkScope Retirement(runtime_detail::WorkPhase::ReplicaRetirement);
			bool NeedsPrune = false;
			for (const auto &Operation : Removals) {
				// Resolve hides destroyed objects. A relationship setter may have
				// retired the target earlier, leaving its mapping to prune here.
				const auto Id = WireObjectId::FromObjectId(GetReplicationObject(Operation.Intent));
				const auto Found = Receiver.Objects.find(Id);
				if (Found == Receiver.Objects.end() || !Found->second) continue;
				NeedsPrune = true;
				const auto Target = Found->second;
				if (!Target->GetDestroyed()) Target->Destroy();
			}
			if (NeedsPrune)
				std::erase_if(Receiver.Objects, [](const auto &Entry) {
					runtime_detail::CountWork(runtime_detail::WorkCounter::ClientRemovalVisits);
					return Entry.second && Entry.second->GetDestroyed();
				});
		}
	}

	SnapshotLoadResult ReplicaApplier::Preflight(const detail::ReplicaTransaction &Transaction) {
		const auto *Candidate = Transaction.PreflightCandidate(SemanticState);
		if (!Candidate) return {};
		runtime_detail::WorkScope Preflight(runtime_detail::WorkPhase::ReplicaNativePreflight);
		ScopedChangeJournalSuppression SuppressReplicaJournal;
		const auto &Lifecycle = GetRuntimeSchemaLifecycle();
		if (ValidatedGeneration && Lifecycle.GetPhase() == RuntimeSchemaLifecyclePhase::Runtime &&
			ValidatedGeneration == Lifecycle.GetActiveGeneration() && Candidate == &SemanticState &&
			runtime_detail::PreflightReplicaAttributes(*Candidate, Transaction.ValueEdits(), Metrics.ValidationLoad)) {
			runtime_detail::CountWork(
				runtime_detail::WorkCounter::ClientPreflightIdentities, Transaction.ValueEdits().Changes.size());
			return {};
		}
		runtime_detail::CountWork(runtime_detail::WorkCounter::ClientPreflightIdentities, Candidate->Objects.size());
		auto Loaded = runtime_detail::LoadReplicaSnapshot(
			*Candidate, &Metrics.ValidationLoad, Transaction.ValueEdits(), Origin
		);
		if (!Loaded.Succeeded())
			throw std::invalid_argument(Loaded.Errors.empty() ? "Replica materialization failed" : Loaded.Errors.front());
		return Loaded;
	}

	void ReplicaApplier::CommitIncremental(const ReplicationFrame &Frame, const BeforePublish &Prepare) {
		runtime_detail::WorkScope Live(runtime_detail::WorkPhase::ReplicaLiveApply);
		const auto LocalRoot = Receiver.Root->GetObjectId();
		struct ScopedIncrement {
			ObjectId &Active;
			ObjectId Previous;
			~ScopedIncrement() { Active = Previous; }
		} Guard{ApplyingRoot, std::exchange(ApplyingRoot, LocalRoot)};
		ScopedChangeJournalSuppression SuppressReplicaJournal(LocalRoot);
		ScopedSignalDeferral DeferNotifications;
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::ReplicaLiveCreate, [&] {
			std::optional<std::set<const Instance *>> LiveAddresses;
			for (const auto &Operation : Frame.Operations)
				if (const auto *Publish = std::get_if<PublishReplication>(&Operation.Intent)) {
					// Only publication checks for aliasing. Keep the complete
					// receiver address check without visiting the map on leaves.
					if (!LiveAddresses) {
						LiveAddresses.emplace();
						runtime_detail::CountWork(
							runtime_detail::WorkCounter::ClientReceiverVisits, Receiver.Objects.size());
						for (const auto &[Id, Value] : Receiver.Objects)
							LiveAddresses->insert(Value.get());
					}
					auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(Publish->ClassSchemaId);
					const auto ExpectedName = Definition && Definition->ConstructionKind ==
																SchemaClassConstructionKind::CustomData
												  ? Definition->CanonicalName
											  : Definition ? Definition->ClassName
														   : std::string{};
					if (!Definition || Definition->DefinitionVersion != Publish->DefinitionVersion ||
						ExpectedName != Publish->ClassName || !InstanceClassRegistry::IsConstructible(*Definition))
						throw std::invalid_argument("Replica publish class identity is incompatible");
					auto InstanceValue = InstanceClassRegistry::Construct(*Definition);
					const auto WireId = WireObjectId::FromObjectId(Publish->Object);
					if (!InstanceValue || !Receiver.Objects.emplace(WireId, InstanceValue).second ||
						!LiveAddresses->insert(InstanceValue.get()).second)
						throw std::invalid_argument("Replica publish construction failed");
					InstanceValue->ReplicaSourceObject = WireId.ToObjectId();
				}
		});
		// Establish the entire published ancestry before applying properties. A
		// relationship such as Character.RootPart may validate ancestry while
		// referring to another object published later in the same frame.
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::ReplicaLiveParent, [&] {
			for (const auto &Operation : Frame.Operations)
				if (const auto *Publish = std::get_if<PublishReplication>(&Operation.Intent)) {
					auto InstanceValue = Receiver.Resolve(WireObjectId::FromObjectId(Publish->Object));
					if (!InstanceValue) throw std::invalid_argument("Replica publish target is unavailable");
					InstanceValue->SetName(Publish->Name);
					if (Publish->Parent) {
						auto Parent = Receiver.Resolve(WireObjectId::FromObjectId(*Publish->Parent));
						if (!Parent) throw std::invalid_argument("Replica publish parent is not materialized");
						InstanceValue->SetParent(Parent);
					}
				}
		});
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::ReplicaLiveOperations, [&] {
			std::span<const ReplicationOperation> Remaining = Frame.Operations;
			while (!Remaining.empty()) {
				const auto &Operation = Remaining.front();
				Remaining = Remaining.subspan(1);
				std::visit(
					[&](const auto &Value) {
						using Type = std::decay_t<decltype(Value)>;
						if constexpr (std::is_same_v<Type, PublishReplication>) {
							ApplyPublishToReplica(
								Value, Receiver.Resolve(WireObjectId::FromObjectId(Value.Object)), Receiver
							);
						} else if constexpr (std::is_same_v<Type, UnpublishReplication> ||
											 std::is_same_v<Type, DestroyReplication>) {
							// Prune once per contiguous run, before the next non-removal.
							const auto End = std::ranges::find_if(Remaining, [](const auto &Next) {
								return !std::holds_alternative<UnpublishReplication>(Next.Intent) &&
									!std::holds_alternative<DestroyReplication>(Next.Intent);
							});
							const auto More = static_cast<std::size_t>(End - Remaining.begin());
							RemoveReplicaObjects(Receiver, {&Operation, More + 1});
							Remaining = Remaining.subspan(More);
						} else {
							auto InstanceValue = Receiver.Resolve(WireObjectId::FromObjectId(Value.Object));
							if (!InstanceValue)
								throw std::invalid_argument(
									"Replica operation target is not materialized: " +
									std::to_string(Value.Object.Slot) + ":" +
									std::to_string(Value.Object.Generation)
								);
							if constexpr (std::is_same_v<Type, PropertyReplicationUpdate>)
								ApplyPropertyToReplica(Value, InstanceValue, Receiver);
							else if constexpr (std::is_same_v<Type, ExtensionPropertyReplicationUpdate>) {
								if (InstanceValue->ApplyExtensionPropertyMutation(
										Value.ExtensionSchemaId,
										Value.DefinitionVersion,
										Value.PropertyName,
										Value.Value,
										ScriptSecurityContext::CoreTrusted()
									) != MutationStatus::Success)
									throw std::invalid_argument("Replica rejected extension update");
							} else if constexpr (std::is_same_v<Type, ReparentReplication>) {
								std::shared_ptr<Instance> Parent;
								if (Value.Parent) {
									Parent = Receiver.Resolve(WireObjectId::FromObjectId(*Value.Parent));
									if (!Parent)
										throw std::invalid_argument("Replica reparent parent is not materialized");
								}
								InstanceValue->SetParent(Parent ? std::optional(Parent) : std::nullopt);
							} else if constexpr (std::is_same_v<Type, AttributeReplicationUpdate>) {
								if (InstanceValue->ApplyAttributeMutation(
										Value.AttributeName, Value.Value, ScriptSecurityContext::CoreTrusted()
									) != MutationStatus::Success)
									throw std::invalid_argument("Replica rejected Attribute update");
							} else if constexpr (std::is_same_v<Type, TagAddedReplication> ||
												 std::is_same_v<Type, TagRemovedReplication>) {
								auto DataModelValue = std::dynamic_pointer_cast<DataModel>(Receiver.Root);
								if (!DataModelValue) throw std::invalid_argument("Replica root is not a DataModel");
								const bool Changed = std::is_same_v<Type, TagAddedReplication>
														 ? DataModelValue->Tags.Add(
															   DataModelValue->GetObjectId(),
															   InstanceValue->GetObjectId(),
															   Value.TagName,
															   ScriptSecurityContext::CoreTrusted()
														   )
														 : DataModelValue->Tags.Remove(
															   DataModelValue->GetObjectId(),
															   InstanceValue->GetObjectId(),
															   Value.TagName,
															   ScriptSecurityContext::CoreTrusted()
														   );
								if (!Changed) throw std::invalid_argument("Replica rejected Tag update");
							}
						}
					},
					Operation.Intent
				);
			}
		});
		PreparePublications(Frame, Receiver, Prepare);
		runtime_detail::MeasureWork(runtime_detail::WorkPhase::ReplicaNotifications,
			[&] { DeferNotifications.Commit(); });
	}

	ReplicaApplyResult ReplicaApplier::DispatchAfterCommit(auto Apply) {
		ScopedSignalDeferral Signals;
		auto Result = Apply();
		if (!Result.Succeeded()) return Result;
		const auto &Root = Receiver.Root;
		ScopedChangeJournalSuppression SuppressReplicaJournal(Root ? Root->GetObjectId() : ObjectId{});
		if (!detail::DispatchReplicaNotifications(Signals, "structural publication"))
			return {ReplicaApplyStatus::CommittedObserverFailure, Result.AppliedOperations, detail::CommittedObserverFailureMessage};
		return Result;
	}

	ReplicaApplyResult detail::DecodedReplicationFrame::Apply(
		ReplicaApplier &Target, const ReplicaApplier::BeforePublish &Prepare, bool DeferSignals
	) const {
		if (!Frame) return {ReplicaApplyStatus::MalformedFrame, 0, Frame.error().Format()};
		const auto Commit = [&] {
			runtime_detail::WorkScope Work(runtime_detail::WorkPhase::ClientApply);
			return Target.ApplyValidatedFrame(*Frame, Prepare);
		};
		return DeferSignals ? Target.DispatchAfterCommit(Commit) : Commit();
	}

	ReplicaApplyResult ReplicaApplier::ApplyBytes(std::span<const std::byte> Bytes) {
		return detail::DecodedReplicationFrame(Bytes).Apply(*this);
	}

	ReplicaApplyResult ReplicaApplier::ApplyFrame(const ReplicationFrame &Frame, const BeforePublish &Prepare) {
		runtime_detail::WorkScope Work(runtime_detail::WorkPhase::ClientApply);
		if (std::ranges::any_of(Frame.Operations, [](const auto &Operation) {
				return std::holds_alternative<PreparedPublishReplication>(Operation.Intent);
			})) {
			auto Encoded = EncodeReplicationFrame(Frame);
			if (!Encoded) return {ReplicaApplyStatus::MalformedFrame, 0, Encoded.error().Format()};
			return detail::DecodedReplicationFrame(*Encoded).Apply(*this, Prepare);
		}
		if (!Frame.IsValid()) return {ReplicaApplyStatus::MalformedFrame, 0, "Replication frame is invalid"};
		return ApplyValidatedFrame(Frame, Prepare);
	}

	ReplicaApplyResult ReplicaApplier::ApplyValidatedFrame(const ReplicationFrame &Frame, const BeforePublish &Prepare) {
		if (Frame.Kind == ReplicationMessageKind::Baseline) {
			if (Frame.Sequence.Value() != 1)
				return {ReplicaApplyStatus::OutOfOrderSequence, 0, "Baseline sequence must begin at one"};
			if (Epoch.IsValid() && !Frame.Epoch.IsNewerThan(Epoch)) {
				++Metrics.RejectedStaleOperations;
				return {ReplicaApplyStatus::StaleEpoch, 0, "Replication baseline epoch is stale"};
			}
			if (!IsReplicationSchemaCompatible(Frame.Schema))
				return {ReplicaApplyStatus::SchemaMismatch, 0, "Replication schema manifest is incompatible"};
		} else {
			if (!Epoch.IsValid() || Frame.Epoch != Epoch) {
				++Metrics.RejectedStaleOperations;
				return {ReplicaApplyStatus::StaleEpoch, 0, "Replication epoch is stale or unknown"};
			}
			if (Frame.Sequence.Value() < NextSequence.Value()) {
				++Metrics.RejectedStaleOperations;
				return {ReplicaApplyStatus::StaleSequence, 0, "Reliable replication sequence is stale"};
			}
			if (Frame.Sequence != NextSequence)
				return {ReplicaApplyStatus::OutOfOrderSequence, 0, "Reliable replication sequence is out of order"};
			if (ApplyingRoot.IsValid() && Receiver.Root && Receiver.Root->GetObjectId() == ApplyingRoot)
				return {ReplicaApplyStatus::SemanticRejection, 0, "Replica already applying this sequence"};
		}
		auto FollowingSequence = Frame.Sequence.TryNext();
		if (!FollowingSequence)
			return {ReplicaApplyStatus::SemanticRejection, 0, "Reliable replication sequence is exhausted"};

		auto InstallReceiver = [this](SnapshotLoadResult Loaded) {
			for (const auto &[Id, Value] : Loaded.Objects) {
				Value->ReplicaSourceObject = Id.ToObjectId();
			}
			Receiver = std::move(Loaded);
		};
		std::chrono::steady_clock::time_point PhaseStarted;
		auto FinishPhase = [&](std::uint64_t &Nanoseconds) {
			const auto Now = std::chrono::steady_clock::now();
			const auto Elapsed = static_cast<std::uint64_t>(
				std::chrono::duration_cast<std::chrono::nanoseconds>(Now - PhaseStarted).count());
			Nanoseconds += Elapsed;
			PhaseStarted = Now;
		};
		// A synchronous observer can reset or replace the stream, even
		// with an identical source epoch, sequence and object layout.
		const auto OriginalRoot = Frame.Kind == ReplicationMessageKind::Incremental ? Receiver.Root : nullptr;
		const auto OriginalSequence = NextSequence;
		const auto StillCurrent = [&] { return Receiver.Root == OriginalRoot && NextSequence == OriginalSequence; };
		bool LiveCommitStarted = false;
		try {
			detail::ReplicaTransaction Transaction;
			Transaction.Prepare(Frame, SemanticState, SemanticOrder, Metrics);
			PhaseStarted = std::chrono::steady_clock::now();
			const auto Generation = GetRuntimeSchemaLifecycle().GetActiveGeneration();
			auto Loaded = Preflight(Transaction);
			const bool Materialized = static_cast<bool>(Loaded.Root);
			FinishPhase(Metrics.ValidationLoadNanoseconds);
			if (Frame.Kind == ReplicationMessageKind::Incremental) {
				LiveCommitStarted = true;
				CommitIncremental(Frame, Prepare);
				if (!StillCurrent())
					return {ReplicaApplyStatus::SemanticRejection, 0, "Replica changed during incremental dispatch"};
			} else {
				PreparePublications(Frame, Loaded, Prepare);
				InstallReceiver(std::move(Loaded));
			}
			FinishPhase(Metrics.LiveApplyNanoseconds);
			Transaction.Commit(SemanticState, SemanticOrder);
			if (Materialized) ValidatedGeneration = Generation;
			Epoch = Frame.Epoch;
			NextSequence = *FollowingSequence;
			++Metrics.FramesApplied;
			Metrics.OperationsApplied += Frame.Operations.size();
			if (Loaded.Root && Frame.Kind == ReplicationMessageKind::Incremental) {
				runtime_detail::WorkScope Release(runtime_detail::WorkPhase::ReplicaPreflightRelease);
				[[maybe_unused]] SnapshotLoadResult Retired = std::move(Loaded);
			}
			return {ReplicaApplyStatus::Applied, Frame.Operations.size(), {}};
		} catch (const std::exception &Error) {
			if (LiveCommitStarted && StillCurrent()) {
				ScopedChangeJournalSuppression SuppressReplicaJournal;
				auto Restored = runtime_detail::LoadReplicaSnapshot(SemanticState, nullptr, {}, Origin);
				if (Restored.Succeeded()) InstallReceiver(std::move(Restored));
			}
			const std::string Message = Error.what();
			if (Message.find("reference") != std::string::npos || Message.find("parent") != std::string::npos)
				++Metrics.RejectedInvalidReferences;
			return {ReplicaApplyStatus::SemanticRejection, 0, Message};
		}
	}

	ReplicaApplyResult ReplicaApplier::ApplyFrameWithDeferredSignals(
		const ReplicationFrame &Frame, const BeforePublish &Prepare
	) {
		return DispatchAfterCommit([&] { return ApplyFrame(Frame, Prepare); });
	}

	void ReplicaApplier::Reset() {
		ValidatedGeneration = 0;
		SemanticState = {};
		SemanticOrder = std::vector<std::size_t>{};
		Receiver = {};
		Epoch = {};
		NextSequence = {};
	}

	std::shared_ptr<Instance> ReplicaApplier::Resolve(ObjectId SourceObject) const {
		return Receiver.Resolve(WireObjectId::FromObjectId(SourceObject));
	}

	std::optional<ObjectId> ReplicaApplier::GetSourceObject(const Instance &Object) const {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main || !Epoch.IsValid() ||
			!Object.ReplicaSourceObject.IsValid() || Object.GetDestroyed() ||
			Object.IsDestroying() || !Receiver.Root || Receiver.Root->GetDestroyed() || Receiver.Root->IsDestroying() ||
			Object.GetReplicationScopeId() != Receiver.Root->GetObjectId() ||
			Resolve(Object.ReplicaSourceObject).get() != &Object)
			return std::nullopt;
		return Object.ReplicaSourceObject;
	}
}
