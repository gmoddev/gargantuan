#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/runtime/ServicePolicy.hpp"
#include "PreparedPropertyCommit.hpp"

#include "gargantuan/assets/InstanceSerialization.hpp"
#include "gargantuan/assets/GasDependencies.hpp"
#include "gargantuan/assets/GasInstanceSerialization.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/DeformableBody.hpp"
#include "gargantuan/classes/SoftBodyAttachment.hpp"
#include "gargantuan/classes/WeldConstraint.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Instance.hpp"
#include "gargantuan/classes/LuaSourceContainer.hpp"
#include "gargantuan/classes/Terrain.hpp"
#include "gargantuan/classes/WorldRoot.hpp"
#include "gargantuan/reflection/InstanceClassRegistry.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/runtime/WireCodec.hpp"
#include "gargantuan/services/AssetService.hpp"
#include "../terrain/TerrainMutation.hpp"
#include "../terrain/SourceResidency.hpp"
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "PreparedGridTransfer.hpp"

#include <algorithm>
#include <exception>
#include <format>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace gargantuan {
	const char *GetMutationStatusDescription(MutationStatus Status) {
		switch (Status) {
		case MutationStatus::Success: return "success";
		case MutationStatus::WrongExecutionDomain: return "the mutation can only run on the Main execution domain";
		case MutationStatus::StaleObject: return "the target or referenced Instance has been destroyed or is stale";
		case MutationStatus::InvalidClass: return "the Instance class is invalid";
		case MutationStatus::InvalidProperty: return "the property does not exist";
		case MutationStatus::InvalidParent: return "the Parent target is invalid";
		case MutationStatus::ProtectedObject: return "the target is protected";
		case MutationStatus::ResourceLimit: return "the mutation would exceed a resource limit";
		case MutationStatus::RevisionExhausted: return "the authoritative revision is exhausted";
		case MutationStatus::ReadOnly: return "the property is read-only";
		case MutationStatus::Unauthorized: return "the current context is not authorized";
		case MutationStatus::ValidationFailed: return "the value or object reference failed validation";
		case MutationStatus::Conflict: return "the authoritative value changed";
		case MutationStatus::Rejected: return "the mutation was rejected";
		case MutationStatus::InternalError: return "an internal mutation error occurred";
		case MutationStatus::TransactionNotFound: return "the transaction is stale or missing";
		case MutationStatus::TransactionLimit: return "the transaction limit would be exceeded";
		}
		return "the mutation was rejected";
	}

	namespace {
		std::size_t SubtreeSize(const std::shared_ptr<Instance> &Root) {
			std::vector<std::shared_ptr<Instance>> Descendants;
			Root->CollectDescendants(Descendants);
			return Descendants.size() + 1;
		}

		std::size_t SubtreeDepth(const std::shared_ptr<Instance> &Root) {
			std::size_t Depth = 1;
			for (const auto &Child : Root->Children)
				Depth = std::max(Depth, std::size_t{1} + SubtreeDepth(Child));
			return Depth;
		}

		std::size_t AncestryDepth(const std::shared_ptr<Instance> &InstanceValue) {
			std::size_t Depth = 1;
			for (auto Current = InstanceValue->GetParent(); Current; Current = (*Current)->GetParent())
				++Depth;
			return Depth;
		}

		bool IsProtectedStructuralObject(
			const std::shared_ptr<DataModel> &DataModelValue, const std::shared_ptr<Instance> &InstanceValue
		) {
			if (!DataModelValue || DataModelValue->IsProtectedService(InstanceValue)) return true;
			auto *Definition = InstanceClassRegistry::GetDefinition(InstanceValue.get());
			return !Definition || !Definition->EditorVisible || !InstanceClassRegistry::IsConstructible(*Definition);
		}

		// Subtree history only carries document-local identities. An outside
		// owner is absent from the snapshot, and an outside target encodes as
		// null. Reject either cut before recording a lossy Studio operation.
		bool CutsPhysicsReference(DataModel &World, const std::vector<std::shared_ptr<Instance>> &Nodes) {
			std::unordered_set<const Instance *> Inside;
			bool HasTarget = false;
			for (const auto &Node : Nodes) {
				Inside.insert(Node.get());
				if (dynamic_cast<Attachment *>(Node.get()) || dynamic_cast<BasePart *>(Node.get()) ||
					dynamic_cast<SoftBodyMaterial *>(Node.get())) HasTarget = true;
			}
			auto Crosses = [&](const auto &Owner) {
				const bool Internal = Inside.contains(Owner.get());
				auto Check = [&](const auto &Target) {
					return Target && *Target && Internal != Inside.contains(Target->get());
				};
				if (auto *Joint = dynamic_cast<Constraint *>(Owner.get())) {
					if (Check(Joint->GetAttachment0()) || Check(Joint->GetAttachment1())) return true;
					if (auto *Weld = dynamic_cast<WeldConstraint *>(Joint))
						return Check(Weld->GetPart0()) || Check(Weld->GetPart1());
				}
				if (auto *Pin = dynamic_cast<SoftBodyAttachment *>(Owner.get())) return Check(Pin->GetTarget());
				if (auto *Body = dynamic_cast<DeformableBody *>(Owner.get())) return Check(Body->GetMaterial());
				return false;
			};
			if (std::any_of(Nodes.begin(), Nodes.end(), Crosses)) return true;
			if (!HasTarget) return false;
			std::vector<std::shared_ptr<Instance>> Scene;
			World.CollectDescendants(Scene);
			return std::any_of(Scene.begin(), Scene.end(), Crosses);
		}

		MutationResult PhysicsReferenceConflict() {
			return {MutationStatus::ValidationFailed, {},
				"Clear physics references crossing the subtree before deletion so Undo can restore them"};
		}

		bool WouldCreateCycle(const std::shared_ptr<Instance> &Child, const std::shared_ptr<Instance> &Parent) {
			for (auto Current = Parent; Current;) {
				if (Current == Child) return true;
				auto Next = Current->GetParent();
				Current = Next ? *Next : nullptr;
			}
			return false;
		}

		WireValue ResolveWireReferences(const WireValue &Value, const AuthoritativeTransactionHistory &History) {
			if (const auto *Reference = std::get_if<WireObjectReference>(&Value)) {
				const auto Resolved = History.ResolveIdentity(Reference->Object.ToObjectId());
				return WireObjectReference{WireObjectId::FromObjectId(Resolved)};
			}
			return Value;
		}

		void PublishCapturedJournal(std::vector<BufferedChangeRecord> Records) {
			for (std::size_t Index = 0; Index < Records.size();) {
				const auto Scope = Records[Index].Scope;
				std::vector<std::pair<ObjectId, ChangePayload>> Changes;
				while (Index < Records.size() && Records[Index].Scope == Scope) {
					Changes.emplace_back(Records[Index].Object, std::move(Records[Index].Payload));
					++Index;
				}
				ChangeJournal::Get().CommitBatch(Scope, std::move(Changes));
			}
		}
	}
	MutationAuthorityContext::MutationAuthorityContext(
		MutationCommandOrigin OriginValue,
		ScriptSecurityContext SecurityContextValue,
		std::optional<ObjectId> ScopeValue,
		std::optional<TransactionId> TransactionValue,
		std::uint64_t TransactionOwnerValue,
		std::uint64_t AuthorValue
	)
		: Origin(OriginValue), SecurityContext(std::move(SecurityContextValue)), Scope(ScopeValue),
		  Transaction(TransactionValue), TransactionOwner(TransactionOwnerValue), Author(AuthorValue) {
		if (Scope && !Scope->IsValid()) throw std::invalid_argument("Mutation authority scope is invalid");
		if (Transaction && (!Transaction->IsValid() || TransactionOwner == 0))
			throw std::invalid_argument("Mutation transaction authority is invalid");
	}

	MutationAuthorityContext MutationAuthorityContext::Local(ScriptSecurityContext SecurityContext) {
		return {MutationCommandOrigin::LocalInternal, std::move(SecurityContext), std::nullopt};
	}

	MutationAuthorityContext MutationAuthorityContext::Studio(ScriptSecurityContext SecurityContext, ObjectId Scope,
		std::optional<TransactionId> Transaction,
		std::uint64_t TransactionOwner, std::uint64_t Author) {
		if (SecurityContext.Domain != ScriptExecutionDomain::Studio)
			throw std::invalid_argument("Studio mutation authority requires the Studio execution domain");
		return {MutationCommandOrigin::Studio, std::move(SecurityContext), Scope, Transaction, TransactionOwner, Author};
	}

	MutationAuthorityContext
	MutationAuthorityContext::AuthenticatedPeer(ScriptSecurityContext SecurityContext, ObjectId Scope) {
		if (SecurityContext.Domain != ScriptExecutionDomain::Client)
			throw std::invalid_argument("Peer mutation authority requires the Client execution domain");
		return {MutationCommandOrigin::AuthenticatedPeer, std::move(SecurityContext), Scope};
	}

	MutationGateway::~MutationGateway() {
		std::deque<PendingMutation> pending;
		{
			std::scoped_lock lock(Mutex);
			pending.swap(Pending);
		}
		for (auto &mutation : pending) {
			mutation.Completion->Complete(
				{MutationStatus::Rejected, std::nullopt, "Mutation gateway shut down before applying command"}
			);
		}
	}

	bool MutationCompletion::IsReady() const {
		std::scoped_lock lock(Mutex);
		return Ready;
	}

	MutationResult MutationCompletion::Wait() {
		std::unique_lock lock(Mutex);
		ReadySignal.wait(lock, [this] { return Ready; });
		return Result;
	}

	void MutationCompletion::Complete(MutationResult result) {
		{
			std::scoped_lock lock(Mutex);
			Result = std::move(result);
			Ready = true;
		}
		ReadySignal.notify_all();
	}

	std::shared_ptr<MutationCompletion>
	MutationGateway::Submit(MutationCommand command, ScriptSecurityContext securityContext) {
		return Submit(std::move(command), MutationAuthorityContext::Local(std::move(securityContext)));
	}

	std::shared_ptr<MutationCompletion>
	MutationGateway::Submit(MutationCommand command, MutationAuthorityContext Authority) {
		auto completion = std::make_shared<MutationCompletion>();
		if (std::holds_alternative<SubmitBlockGridEditCommand>(command)||std::holds_alternative<BlockGridVisualSourceCommand>(command)) {
			completion->Complete({MutationStatus::Rejected, {}, "[BlockGrid:Admission] Grid edits require synchronous Main admission"});
			return completion;
		}
		if (std::holds_alternative<SubmitTerrainEditCommand>(command) ||
			std::holds_alternative<ConfigureWorldVisualsCommand>(command) ||
			std::holds_alternative<CancelTerrainEditCommand>(command) ||
			std::holds_alternative<ConfigureTerrainSourceCommand>(command) ||
			std::holds_alternative<ConfigureTerrainVisualSourceCommand>(command) ||
			std::holds_alternative<CompleteTerrainSourceCommand>(command)) {
			completion->Complete({MutationStatus::Rejected, {}, "Terrain work must enter through Main admission"});
			return completion;
		}
		{
			std::scoped_lock lock(Mutex);
			if (Pending.size() >= MaximumPendingMutations) {
				completion->Complete({MutationStatus::Rejected, std::nullopt, "Mutation queue is full"});
				return completion;
			}
			Pending.push_back({std::move(command), completion, std::move(Authority)});
		}
		return completion;
	}

	MutationResult MutationGateway::Apply(MutationCommand command, ScriptSecurityContext securityContext) {
		return Apply(std::move(command), MutationAuthorityContext::Local(std::move(securityContext)));
	}

	MutationResult MutationGateway::Apply(MutationCommand command, MutationAuthorityContext Authority) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main) {
			return {MutationStatus::WrongExecutionDomain, std::nullopt, "Mutation application requires Main"};
		}
		const auto &securityContext = Authority.GetSecurityContext();
		if (!securityContext.HasCapability(ScriptCapability::MutateDataModel))
			return {MutationStatus::Unauthorized, std::nullopt, "Mutation requires MutateDataModel"};
		if (securityContext.Domain == ScriptExecutionDomain::Client) {
			auto Shared = [](ObjectId Id) {
				const auto Object = ObjectRegistry::Get().Lookup(Id);
				return Object && GetInstanceServicePolicy(*Object) == SchemaServicePolicy::Replicated;
			};
			const bool TargetsSharedState = std::visit([&](const auto &CommandValue) {
				using Command = std::decay_t<decltype(CommandValue)>;
				if constexpr (requires { CommandValue.Object; })
					if (Shared(CommandValue.Object)) return true;
				if constexpr (std::is_same_v<Command, CreateObjectCommand> ||
					std::is_same_v<Command, RestoreSubtreeCommand> || std::is_same_v<Command, ImportGasModelCommand>)
					return Shared(CommandValue.Parent);
				if constexpr (std::is_same_v<Command, ReparentObjectCommand>)
					return CommandValue.Parent && Shared(*CommandValue.Parent);
				return false;
			}, command);
			if (TargetsSharedState)
				return {MutationStatus::Unauthorized, std::nullopt, "[Storage:Authority] Replicated service state is server-authoritative"};
		}

		auto ApplyAuthoringTransaction = [&]<typename Operation, typename BuildChange>(
											 const std::shared_ptr<DataModel> &World,
											 std::string Label,
											 TransactionChange Prototype,
											 Operation &&ApplyOperation,
											 BuildChange &&BuildCommittedChange
										 ) -> MutationResult {
			if (Authority.GetOrigin() != MutationCommandOrigin::Studio)
				return std::forward<Operation>(ApplyOperation)();
			if (!World) return {MutationStatus::Rejected, std::nullopt, "Authoring target has no DataModel"};

			auto &Transactions = World->Transactions;
			const auto Owner = Authority.GetTransactionOwner();
			const bool Implicit = !Authority.GetTransactionId();
			auto Begin = Implicit
								  ? Transactions.BeginImplicit(*World, Owner, std::move(Label), TransactionOrigin::Studio,
										Authority.GetAuthor())
								  : TransactionResult{
										.Status = Transactions.IsOpen(*Authority.GetTransactionId(), Owner)
													  ? TransactionStatus::Success
													  : TransactionStatus::NotFound,
										.Id = *Authority.GetTransactionId(),
									};
			if (!Begin.Succeeded())
				return {
					Begin.Status == TransactionStatus::LimitExceeded ? MutationStatus::TransactionLimit
																	 : MutationStatus::TransactionNotFound,
					std::nullopt,
					Begin.Message.empty() ? "Transaction is not open for this session" : Begin.Message,
				};
			const auto Id = Begin.Id;
			auto Admission = Transactions.ValidateMutation(Id, Owner, EstimateTransactionChangeBytes(Prototype));
			if (!Admission.Succeeded()) {
				if (Implicit) (void)Transactions.Commit(*World, Id, Owner);
				return {MutationStatus::TransactionLimit, std::nullopt, Admission.Message};
			}

			MutationResult Result;
			bool Changed = false;
			std::vector<BufferedChangeRecord> JournalRecords;
			{
				ScopedAuthoritativeRevisionDeferral RevisionDeferral(*World, Changed);
				ScopedChangeJournalCapture JournalCapture;
				try {
					Result = std::forward<Operation>(ApplyOperation)();
				} catch (...) {
					(void)JournalCapture.Take();
					if (Implicit) (void)Transactions.Commit(*World, Id, Owner);
					throw;
				}
				JournalRecords = JournalCapture.Take();
			}
			if (Result.Succeeded() && Changed)
				Transactions.RecordMutation(
					Id, Owner, std::forward<BuildChange>(BuildCommittedChange)(Result), std::move(JournalRecords)
				);
			if (Implicit) {
				auto Commit = Transactions.Commit(*World, Id, Owner);
				if (!Commit.Succeeded())
					return {
						Commit.Status == TransactionStatus::RevisionExhausted ? MutationStatus::RevisionExhausted
																			  : MutationStatus::InternalError,
						std::nullopt,
						Commit.Message,
					};
			}
			return Result;
		};

		try {
			return std::visit(
				[&](auto &CommandValue) -> MutationResult {
					using Command = std::decay_t<decltype(CommandValue)>;
					if constexpr (std::is_same_v<Command, BlockGridVisualSourceCommand>) {
						if(Authority.GetOrigin()!=MutationCommandOrigin::LocalInternal||securityContext.Domain!=ScriptExecutionDomain::Server)
							return {MutationStatus::Unauthorized,{},"[BlockGrid:VisualSource] Server authority required"};
						const auto Grid=std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(CommandValue.Object));
						if(!Grid||Grid->GetDestroyed()||Grid->IsDestroying()||Grid->GetReplicationScopeId()!=CommandValue.ExpectedScope)
							return {MutationStatus::StaleObject,{},"[BlockGrid:VisualSource] Grid lifetime or scope changed"};
						const auto Issuer=std::dynamic_pointer_cast<Script>(ObjectRegistry::Get().Lookup(securityContext.IssuingScript));
						if(!Issuer||!Issuer->IsCurrentExecution(securityContext.ExecutionGeneration)||Issuer->GetDataModel()!=Grid->GetDataModel()||
							SpatialRegion::FindAttachedWorld(*Issuer)!=Grid->GetDataModel())return {MutationStatus::Unauthorized,{},"[BlockGrid:VisualSource] Current same-world Script required"};
						const auto Failure=Grid->ApplyVisualSourceCommand(CommandValue);
						return {Failure.empty()?MutationStatus::Success:MutationStatus::Rejected,CommandValue.Object,Failure};
					} else if constexpr (std::is_same_v<Command, SubmitBlockGridEditCommand>) {
						const bool Gameplay = Authority.GetOrigin() == MutationCommandOrigin::LocalInternal &&
							(securityContext.Domain == ScriptExecutionDomain::Server || securityContext.Domain == ScriptExecutionDomain::Core);
						const bool Editor = Authority.GetOrigin() == MutationCommandOrigin::Studio &&
							securityContext.Domain == ScriptExecutionDomain::Studio &&
							securityContext.HasCapability(ScriptCapability::EditorCommands);
						const bool Replay = CommandValue.Edit && CommandValue.Edit->Replay && Authority.GetOrigin()==MutationCommandOrigin::LocalInternal &&
							(securityContext.Domain==ScriptExecutionDomain::Studio || securityContext.Domain==ScriptExecutionDomain::Core) &&
							securityContext.HasCapability(ScriptCapability::EditorCommands);
						if ((!Gameplay && !Editor && !Replay) || (CommandValue.Edit && CommandValue.Edit->Replay && !Replay))
							return {MutationStatus::Unauthorized, {}, "[BlockGrid:Access] Grid editing authority is required"};
						const auto Grid = std::dynamic_pointer_cast<BlockGrid>(ObjectRegistry::Get().Lookup(CommandValue.Object));
						if (!Grid || Grid->GetDestroyed() || Grid->IsDestroying())
							return {MutationStatus::StaleObject, {}, "[BlockGrid:Edit] Stale grid identity"};
						const auto World = Grid->GetDataModel();
						if (!World || !CommandValue.ExpectedScope.IsValid() || World->GetObjectId() != CommandValue.ExpectedScope ||
							(Editor && Authority.GetScope() != CommandValue.ExpectedScope))
							return {MutationStatus::Unauthorized, {}, "[BlockGrid:Access] Grid belongs to another world"};
						if (!CommandValue.Edit)
							return {MutationStatus::ValidationFailed, {}, "[BlockGrid:Edit] Missing edit"};
						try {
							const auto& Edit = *CommandValue.Edit;
							const auto Categories=unsigned(!Edit.Writes.empty())+unsigned(!Edit.Commands.empty())+
								unsigned(Edit.Binding.has_value())+unsigned(Edit.Channel.has_value())+unsigned(bool(Edit.Replay))+unsigned(Edit.Motion.has_value())+unsigned(Edit.Bilateral.has_value());
							if (Edit.Motion && (!Gameplay || !Edit.ExpectedRevision))
								return {MutationStatus::Unauthorized,{},"[BlockGrid:Motion] A guarded authoritative simulation command is required"};
							if (Categories>1 || (Edit.Binding && Edit.Binding->Replace && !Edit.ExpectedRevision) ||
								(!Edit.Materials.empty() && (!Edit.ExpectedRevision || (Edit.Writes.empty() && Edit.Commands.empty()) ||
									Edit.Materials.size()>blockgrid::MaximumNewMaterials)))
								return {MutationStatus::ValidationFailed,{}, "[BlockGrid:Edit] Invalid mixed command or missing guard"};
							if (Edit.Bilateral) {
								if (!Edit.ExpectedRevision || Authority.GetTransactionId() || !Edit.Materials.empty())
									return {MutationStatus::ValidationFailed,{},"[BlockGrid:Transfer] A standalone guarded transfer is required"};
								return PreparedGridTransfer::Apply(Grid,Edit,Authority);
							}
							if (Replay) {
								const auto& P=*Edit.Replay;
								if (Edit.ExpectedRevision || unsigned(!P.Cells.empty())+unsigned(!P.StateCells.empty())+
									unsigned(P.Binding.has_value())+unsigned(P.Channel.has_value())>1 ||
									(!P.Materials.empty() && (P.StateCells.empty() || P.Materials.size()>blockgrid::MaximumNewMaterials)))
									return {MutationStatus::ValidationFailed,{}, "[BlockGrid:History] Mixed replay command"};
							}
							std::shared_ptr<const blockgrid::Patch> Prepared;
							const auto ApplyEdit = [&]() -> MutationResult {
								return {.Status=MutationStatus::Success, .Object=CommandValue.Object,
									.BlockRevision=Grid->ApplyEdit(Edit,Prepared.get())};
							};
							if (!Editor) return ApplyEdit();
							if (Edit.ExpectedRevision && Grid->GetBlockRevision()!=*Edit.ExpectedRevision)
								return {MutationStatus::Conflict,{}, "[BlockGrid:Conflict] Revision changed"};
							BlockGridTransactionChange History{CommandValue.Object,{}};
							if (!Edit.Materials.empty()) {
								Prepared=Grid->PlanMaterialEdit(Edit);
								History.Delta=Prepared;
							} else if (Edit.Binding) {
								const auto Spec=Grid->ResolveAssetDefinition(Edit.Binding->Spec);
								auto Patch=std::make_shared<blockgrid::Patch>();
								const auto& F=Grid->GetField();
								std::optional<blockgrid::Definition> Before;
								if (const auto Id=F.FindDefinitionId(Spec.Key)) Before=F.GetDefinition(*Id);
								if (!Before || *Before!=Spec) Patch->Binding=blockgrid::BindingDelta{std::move(Before),Spec};
								History.Delta=std::move(Patch);
							} else if (Edit.Channel || !Edit.Commands.empty()) {
								auto Patch=std::make_shared<blockgrid::Patch>();
								const auto& F=Grid->GetField();
								if (Edit.Channel) {
									blockgrid::ValidateChannel(*Edit.Channel);
									bool Existing=false;
									for (std::uint8_t I=0;I<F.GetChannelCount();++I) Existing|=F.GetChannel(I).Spec==*Edit.Channel;
									if (!Existing) Patch->Channel=Edit.Channel;
								} else Patch->StateCells=F.PlanOperations(Edit.Commands);
								History.Delta=std::move(Patch);
							} else History.Delta=blockgrid::CapturePatch(Grid->GetField(),Edit.Writes);
							// Match ordinary authoring owner/transaction checks, including a no-op.
							return ApplyAuthoringTransaction(World,"Edit BlockGrid",History,ApplyEdit,
								[History](const MutationResult&) -> TransactionChange { return History; });
						} catch (const std::domain_error& E) { return {MutationStatus::Conflict,{},E.what()}; }
						  catch (const std::length_error& E) { return {MutationStatus::ResourceLimit,{},E.what()}; }
					} else if constexpr (std::is_same_v<Command, ConfigureWorldVisualsCommand>) {
						if (Authority.GetOrigin() != MutationCommandOrigin::LocalInternal ||
							securityContext.Domain != ScriptExecutionDomain::Server ||
							!securityContext.HasCapability(ScriptCapability::MutateDataModel))
							return {MutationStatus::Unauthorized, {}, "[World:Visuals] Server configuration authority is required"};
						auto Target = std::dynamic_pointer_cast<WorldRoot>(ObjectRegistry::Get().Lookup(CommandValue.Object));
						if (!Target || Target->GetDestroyed() || Target->IsDestroying())
							return {MutationStatus::StaleObject, {}, "[World:Visuals] World identity is unavailable"};
						if (!CommandValue.ExpectedScope.IsValid() || Target->GetReplicationScopeId() != CommandValue.ExpectedScope)
							return {MutationStatus::Unauthorized, {}, "[World:Visuals] World scope changed"};
						if (!CommandValue.Policy.IsValid())
							return {MutationStatus::ValidationFailed, {}, "[World:Visuals] Invalid bounded visual policy"};
						Target->AssertCanMutate();
						const auto Failure = Target->ApplyVisualPolicy(CommandValue.Policy);
						return {Failure.empty() ? MutationStatus::Success : MutationStatus::Rejected, CommandValue.Object, Failure};
					} else if constexpr (std::is_same_v<Command, SubmitTerrainEditCommand> ||
						std::is_same_v<Command, CancelTerrainEditCommand> || std::is_same_v<Command, ConfigureTerrainSourceCommand> ||std::is_same_v<Command,ConfigureTerrainVisualSourceCommand> ||
						std::is_same_v<Command, CompleteTerrainSourceCommand>) {
						const bool Gameplay = Authority.GetOrigin() == MutationCommandOrigin::LocalInternal &&
							securityContext.Domain == ScriptExecutionDomain::Server;
						const bool Studio = Authority.GetOrigin() == MutationCommandOrigin::Studio &&
							securityContext.Domain == ScriptExecutionDomain::Studio &&
							securityContext.HasCapability(ScriptCapability::EditorCommands);
						if (!Gameplay && !Studio)
							return {MutationStatus::Unauthorized, {}, "[Terrain:Access] Terrain editing authority is required"};
						auto Target = std::dynamic_pointer_cast<Terrain>(ObjectRegistry::Get().Lookup(CommandValue.Object));
						if (!Target || Target->GetDestroyed() || Target->IsDestroying())
							return {MutationStatus::StaleObject, {}, "[Terrain:Edit] Terrain identity is unavailable"};
						const auto Scope = Target->GetReplicationScopeId();
						auto World = std::dynamic_pointer_cast<WorldRoot>(Target->GetParent().value_or(nullptr));
						if (!World || !Scope.IsValid() || Scope != CommandValue.ExpectedScope)
							return {MutationStatus::Unauthorized, {}, "[Terrain:Access] Terrain belongs to another world"};
						if (Studio) {
							const auto Model = Target->GetDataModel();
							if (Authority.GetScope() != Scope || !Model)
								return {MutationStatus::Unauthorized, {}, "[Terrain:Access] Studio scope does not own this terrain"};
							if (Authority.GetTransactionId() || Model->Transactions.GetOpenCount() != 0 || Model->HasDeferredRevision())
								return {MutationStatus::Rejected, {}, "[Terrain:Edit] Close the object transaction before editing terrain"};
						}
						if constexpr (std::is_same_v<Command, CompleteTerrainSourceCommand>) {
							if (!Gameplay || !CommandValue.Result || !World->TerrainSourceValue ||
								CommandValue.Result->Token.size() > 80 || CommandValue.Result->Samples.size() > terrain::SourceResult::MaximumPackedBytes)
								return {MutationStatus::Rejected, {}, "[Terrain:Source] Source result is unavailable or exceeds its bound"};
							const SpatialResidencyAudience Issuer{securityContext.IssuingScript, securityContext.ExecutionGeneration};
							const auto &Result = *CommandValue.Result;
							const auto Failure = Result.Failed
								? (World->TerrainSourceValue->FailRequest(Result.Token, Issuer) ? std::string{} : "Stale")
								: World->TerrainSourceValue->Complete(Result.Token, Issuer, Result.Samples);
							return {Failure.empty() ? MutationStatus::Success : MutationStatus::Rejected, CommandValue.Object, Failure};
						} else if constexpr(std::is_same_v<Command,ConfigureTerrainVisualSourceCommand>){
							if(!Gameplay||!CommandValue.Configuration)return {MutationStatus::Unauthorized,{},"[Terrain:VisualSource] Server source configuration is required"};
							const auto Failure=World->ConfigureTerrainVisualSource(*Target,*CommandValue.Configuration);
							return {Failure.empty()?MutationStatus::Success:MutationStatus::Rejected,CommandValue.Object,Failure};
						} else if constexpr (std::is_same_v<Command, ConfigureTerrainSourceCommand>) {
							if (!Gameplay || !CommandValue.Configuration)
								return {MutationStatus::Unauthorized, {}, "[Terrain:Source] Server gameplay configuration is required"};
							const auto Failure = World->ConfigureTerrainSource(*Target, *CommandValue.Configuration);
							return {Failure.empty() ? MutationStatus::Success : MutationStatus::Rejected, CommandValue.Object, Failure};
						} else if constexpr (std::is_same_v<Command, CancelTerrainEditCommand>) {
							if (World->CancelTerrainEdit(*Target, CommandValue.Ticket))
								return {MutationStatus::Success, CommandValue.Object, {}};
							return {MutationStatus::Rejected, {}, "[Terrain:Edit] Ticket is unavailable or no longer cancelable"};
						} else {
							if (!CommandValue.Edit)
								return {MutationStatus::ValidationFailed, {}, "[Terrain:Edit] Edit payload is absent"};
							if (Studio && !CommandValue.Edit->ExpectedRevision)
								return {MutationStatus::ValidationFailed, {}, "[Terrain:Edit] The expected terrain revision is required"};
							auto Ticket = World->SubmitTerrainEdit(*Target, *CommandValue.Edit);
							if (Ticket) return {MutationStatus::Success, CommandValue.Object, {}, *Ticket};
							const auto Error = Ticket.error();
							const auto PublicStatus = terrain::GetEditStatusName(Error);
							const auto Resource = terrain::GetEditResourceName(Error);
							const auto Status = Error == terrain::EditStatus::Stale ? MutationStatus::Conflict :
								(PublicStatus == "LimitExceeded" ||
									Error == terrain::EditStatus::ReopenCapacityExceeded) ? MutationStatus::ResourceLimit :
								Error == terrain::EditStatus::InvalidInput ? MutationStatus::ValidationFailed :
								MutationStatus::Rejected;
							const auto Message = Resource.empty()
								? std::format("[Terrain:Edit] {}. {}", PublicStatus, terrain::GetEditStatusDiagnostic(Error))
								: std::format("[Terrain:Edit] {} (Resource={}). {}", PublicStatus, Resource,
									terrain::GetEditStatusDiagnostic(Error));
							return {Status, {}, Message};
						}
					} else if constexpr (std::is_same_v<Command, ImportGasModelCommand>) {
						if (Authority.GetOrigin() != MutationCommandOrigin::Studio ||
							!securityContext.HasCapability(ScriptCapability::EditorCommands))
							return {MutationStatus::Unauthorized, {}, "GASM insertion requires Studio authoring authority"};
						if (Authority.GetTransactionId())
							return {MutationStatus::Conflict, {}, "GASM insertion uses a single implicit authoring transaction"};
						const auto Parent = ObjectRegistry::Get().Lookup(CommandValue.Parent);
						if (!Parent) return {MutationStatus::StaleObject, {}, "Import parent identity is stale"};
						const auto World = Parent->GetDataModel();
						if (!World || Authority.GetScope() != World->GetObjectId())
							return {MutationStatus::InvalidParent, {}, "Import parent is outside the project scope"};
						if (CommandValue.ExpectedRevision != World->GetAuthoritativeRevision())
							return {MutationStatus::Conflict, {}, "Project changed before GASM insertion"};
						if (World->Transactions.GetOpenCount() != 0 || World->HasDeferredRevision())
							return {MutationStatus::Conflict, {}, "Commit the open transaction before importing a model"};
						World->EnsureAuthoritativeRevisionAvailable();
						const auto &Document = CommandValue.DocumentValue;
						if (!Document || Document->Kind != Gas::DocumentKind::Model || Document->Nodes.empty() ||
							Document->Nodes.size() > Gas::MaximumInstances)
							return {MutationStatus::ValidationFailed, {}, "GASM model document is invalid"};
						const auto RootCount = std::ranges::count(Document->Nodes, std::uint32_t{0}, &Gas::Node::Parent);
						const auto Count = Document->Nodes.size() + static_cast<std::size_t>(RootCount > 1);
						if (!World->CanAdoptInstances(Count))
							return {MutationStatus::ResourceLimit, {}, "GASM insertion exceeds the project object limit"};
						for (const auto &Node : Document->Nodes) {
							const auto *Class = InstanceClassRegistry::GetDefinitionBySchemaId(Node.Class);
							if (!Class || !Class->EditorVisible || !InstanceClassRegistry::IsConstructible(*Class) ||
								World->IsProtectedServiceClass(Node.Class))
								return {MutationStatus::InvalidClass, {}, "GASM contains a class that cannot be inserted"};
							if (Node.Class == SchemaId::FromNativeName("Engine", "FileLink"))
								return {MutationStatus::ValidationFailed, {}, "GASM insertion does not link destination source mounts"};
						}
						const auto Assets = std::dynamic_pointer_cast<AssetService>(
							World->FindFirstChildOfClass("AssetService", false));
						const auto Pins = Gas::ResolveDependencies(*Document, Assets.get(), false);
						if (!Pins || *Pins != Document->Dependencies)
							return {MutationStatus::ValidationFailed, {}, "GASM asset pins do not match the destination catalog"};

						struct StagedModel {
							std::shared_ptr<Instance> Root;
							std::vector<std::shared_ptr<Instance>> Roots;
							bool Committed = false;

							~StagedModel() {
								if (Committed) return;
								auto DestroyDetached = [](const std::shared_ptr<Instance> &Object) {
									if (!Object || Object->GetDestroyed() || Object->GetDataModel()) return;
									try { Object->Destroy(); }
									catch (...) {}
								};
								DestroyDetached(Root);
								for (const auto &Object : Roots) DestroyDetached(Object);
							}
						} Candidate;
						auto &Root = Candidate.Root;
						SubtreeTransactionChange Change;
						{
							ScopedChangeJournalSuppression Suppression;
							auto Staged = InstanceSerialization::MaterializeGasDocument(*Document, false);
							if (!Staged.Succeeded())
								return {MutationStatus::ValidationFailed, {}, "GASM state is incompatible with the active schema"};
							Candidate.Roots = std::move(Staged.Roots);
							if (Candidate.Roots.size() == 1) {
								Root = Candidate.Roots.front();
							} else {
								// Adopt a forest as one subtree so cross-root references become
								// DataModel-owned together using the existing adoption contract.
								Root = std::make_shared<Folder>();
								Root->SetName("Imported Model");
								for (const auto &Child : Candidate.Roots) Child->SetParent(Root);
							}
							Root->MarkPersistenceSubtreeArchivable();
							if (AncestryDepth(Parent) + SubtreeDepth(Root) > MaximumProtocolJsonDepth)
								return {MutationStatus::ResourceLimit, {}, "GASM insertion exceeds the project hierarchy limit"};
							auto Snapshot = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Root);
							if (Snapshot.size() > MaximumTransactionSubtreeBytes)
								return {MutationStatus::TransactionLimit, {}, "GASM insertion exceeds the Undo history size limit"};
							Change = {SubtreeTransactionKind::Create, Root->GetObjectId(), Parent->GetObjectId(), {},
								std::move(Snapshot)};
							std::vector<std::shared_ptr<Instance>> Nodes{Root};
							Root->CollectDescendants(Nodes);
							Change.Objects.reserve(Nodes.size());
							for (const auto &Node : Nodes) Change.Objects.push_back(Node->GetObjectId());
						}
						const auto NewRoot = Change.Root;
						CommittedTransaction Action{
							.Id = AuthoritativeTransactionHistory::AllocatePreparedIdentity(),
							.Label = "Import GAS model",
							.Origin = TransactionOrigin::Studio,
							.StartingRevision = CommandValue.ExpectedRevision,
							.ResultingRevision = CommandValue.ExpectedRevision + 1,
						};
						Action.Changes.emplace_back(std::move(Change));
						Action.SemanticBytes = EstimateTransactionChangeBytes(Action.Changes.front());
						auto History = World->Transactions;
						if (!Action.Id.IsValid() || Action.SemanticBytes > MaximumTransactionSemanticBytes ||
							Action.SemanticBytes > History.RetainedByteLimit)
							return {MutationStatus::TransactionLimit, {}, "GASM insertion exceeds the Undo history bounds"};
						const auto CurrentUndo = World->Transactions.GetUndoTransaction();
						const auto CurrentRedo = World->Transactions.GetRedoTransaction();
						History.Retain(std::move(Action));

						std::vector<BufferedChangeRecord> Records;
						std::vector<std::shared_ptr<Instance>> DeferredNotifications;
						bool Changed = false;
						{
							ScopedAuthoritativeRevisionDeferral DeferRevision(*World, Changed);
							try {
								{
									ScopedChangeJournalSuppression Suppression;
									Root->SetParentInternal(Parent, &DeferredNotifications);
								}
								ScopedChangeJournalCapture Capture;
								Root->PublishReplicationSubtree(World->GetObjectId());
								Records = Capture.Take();
								if (!Changed || Root->GetParent() != Parent || Root->GetDestroyed() ||
									World->Transactions.GetOpenCount() ||
									World->Transactions.GetUndoTransaction() != CurrentUndo ||
									World->Transactions.GetRedoTransaction() != CurrentRedo)
									throw std::invalid_argument("Authoring state changed during model insertion");
								ChangeJournal::PreparedJournalBatch Journal(ChangeJournal::Get(), Records);
								World->Transactions.InstallPrepared(History);
								Journal.Install();
								++World->AuthoritativeRevision;
								Journal.Release();
								Candidate.Committed = true;
							} catch (...) {
								ScopedChangeJournalSuppression Suppression;
								if (Root->GetParent()) Root->SetParentInternal(std::nullopt, &DeferredNotifications);
								Root->Destroy();
								throw;
							}
						}
						for (const auto &Record : Records) {
							try { RenderDirtyAccumulator::Get().RecordChange(Record.Scope, Record.Object, Record.Payload); }
							catch (...) {} // Render recovery can request a full projection after commit.
						}
						try { Root->NotifyParentChanged(Root, nullptr, Parent, DeferredNotifications); }
						catch (...) {} // Observer failure cannot reject already committed history.
						return {MutationStatus::Success, NewRoot, {}};
					} else if constexpr (std::is_same_v<Command, RestoreSubtreeCommand>) {
						if (Authority.GetOrigin() != MutationCommandOrigin::LocalInternal)
							return {MutationStatus::Unauthorized, std::nullopt, "Subtree restoration is internal-only"};
						auto Parent = ObjectRegistry::Get().Lookup(CommandValue.Parent);
						if (!Parent) return {MutationStatus::StaleObject, std::nullopt, "Restore parent identity is stale"};
						auto DataModelValue = Parent->GetDataModel();
						if (!DataModelValue)
							return {MutationStatus::InvalidParent, std::nullopt, "Restore parent is not project-owned"};
						std::istringstream Input(CommandValue.PersistentSnapshot);
						InstanceSerialization::DeserializationState State;
						{
							ScopedChangeJournalSuppression Suppression;
							State = InstanceSerialization::DeserializeDetached(
								InstanceSerialization::InstanceFormat::Json, Input
							);
						}
						if (!State.Ok || !State.Instance)
							return {MutationStatus::ValidationFailed, std::nullopt, "History subtree snapshot is incompatible"};
						const auto Required = SubtreeSize(State.Instance);
						if (CommandValue.ExpectedObjectCount == 0 || Required != CommandValue.ExpectedObjectCount)
							return {MutationStatus::ValidationFailed, std::nullopt, "History subtree shape is incompatible"};
						const auto Existing = SubtreeSize(DataModelValue);
						if (Existing > MaximumPersistenceObjects || Required > MaximumPersistenceObjects - Existing)
							return {MutationStatus::ResourceLimit, std::nullopt, "Restore would exceed the object-count limit"};
						if (AncestryDepth(Parent) + SubtreeDepth(State.Instance) > MaximumProtocolJsonDepth)
							return {MutationStatus::ResourceLimit, std::nullopt, "Restore would exceed the hierarchy depth limit"};
						auto Root = State.Instance;
						Root->MarkPersistenceSubtreeArchivable();
						DataModelValue->BeginAuthoritativeRevisionBatch();
						try {
							{
								ScopedChangeJournalSuppression Suppression;
								Root->SetParent(Parent);
								for (const auto &[Node, Tags] : State.PendingTags)
									for (const auto &Tag : Tags)
										(void)DataModelValue->Tags.Add(
											DataModelValue->GetObjectId(), Node->GetObjectId(), Tag,
											ScriptSecurityContext::CoreTrusted()
										);
							}
							Root->PublishReplicationSubtree(DataModelValue->GetObjectId());
							DataModelValue->CommitAuthoritativeRevisionBatch();
							return {MutationStatus::Success, Root->GetObjectId(), {}};
						} catch (...) {
							{
								ScopedChangeJournalSuppression Suppression;
								Root->Destroy();
							}
							DataModelValue->CancelAuthoritativeRevisionBatch();
							throw;
						}
					} else if constexpr (std::is_same_v<Command, CreateObjectCommand>) {
						if (CommandValue.InitialProperties.size() > MaximumCreateInitialProperties)
							return {
								MutationStatus::ResourceLimit,
								std::nullopt,
								"Create initial-property count exceeds its bound"
							};
						for (std::size_t Left = 0; Left < CommandValue.InitialProperties.size(); ++Left)
							for (std::size_t Right = Left + 1; Right < CommandValue.InitialProperties.size(); ++Right)
								if (CommandValue.InitialProperties[Left].PropertyName ==
									CommandValue.InitialProperties[Right].PropertyName)
									return {
										MutationStatus::ValidationFailed,
										std::nullopt,
										"Create initial properties contain a duplicate name"
									};
						auto *Definition = InstanceClassRegistry::GetDefinitionBySchemaId(CommandValue.ClassSchemaId);
						if (!Definition || Definition->DefinitionVersion != CommandValue.DefinitionVersion ||
							!InstanceClassRegistry::IsConstructible(*Definition) || !Definition->EditorVisible ||
							Definition->ClassName == "DataModel")
							return {
								MutationStatus::InvalidClass,
								std::nullopt,
								"Class is missing, incompatible, or not editor-constructible"
							};
						auto Parent = ObjectRegistry::Get().Lookup(CommandValue.Parent);
						if (!Parent) return {MutationStatus::StaleObject, std::nullopt, "Parent identity is stale"};
						if (Authority.GetScope() && Parent->GetReplicationScopeId() != *Authority.GetScope())
							return {MutationStatus::InvalidParent, std::nullopt, "Parent is outside the project scope"};
						auto DataModelValue = Parent->GetDataModel();
						if (!DataModelValue)
							return {MutationStatus::InvalidParent, std::nullopt, "Parent is not project-owned"};
						const auto Scope = DataModelValue->GetObjectId();
						if (DataModelValue->IsProtectedServiceClass(Definition->Id))
							return {
								MutationStatus::InvalidClass,
								std::nullopt,
								"Service and singleton classes are not editor-constructible"
							};
						if (SubtreeSize(DataModelValue) >= MaximumPersistenceObjects)
							return {
								MutationStatus::ResourceLimit, std::nullopt, "Project object-count limit is reached"
							};
						if (AncestryDepth(Parent) + 1 > MaximumProtocolJsonDepth)
							return {
								MutationStatus::ResourceLimit,
								std::nullopt,
								"Create would exceed the hierarchy depth limit"
							};
						auto InstanceValue = InstanceClassRegistry::Construct(*Definition);
						if (!InstanceValue)
							return {MutationStatus::InternalError, std::nullopt, "Class constructor returned null"};
						auto ScriptValue = std::dynamic_pointer_cast<LuaSourceContainer>(InstanceValue);
						if (CommandValue.InitialSource && !ScriptValue)
							return {
								MutationStatus::InvalidClass,
								std::nullopt,
								"Initial script source requires a LuaSourceContainer class"
							};
						{
							ScopedChangeJournalSuppression Suppression;
							if (InstanceValue->ApplyPropertyMutation(
									"Archivable", true, Enums::Permission::Engine, securityContext
								) != MutationStatus::Success)
								return {
									MutationStatus::ValidationFailed,
									std::nullopt,
									"Created class cannot enter persistent project state"
								};
							if (CommandValue.Name &&
								InstanceValue->ApplyPropertyMutation(
									"Name", *CommandValue.Name, Enums::Permission::Engine, securityContext
								) != MutationStatus::Success)
								return {MutationStatus::ValidationFailed, std::nullopt, "Initial Name is invalid"};
							if (CommandValue.InitialSource) ScriptValue->SetSource(*CommandValue.InitialSource);
							for (const auto &Initial : CommandValue.InitialProperties) {
								auto *Property = InstanceValue->FindProperty(Initial.PropertyName);
								if (!Property || Property->DeclaringSchemaId != Initial.DeclaringClassSchemaId ||
									Property->DeclaringDefinitionVersion != Initial.DeclaringDefinitionVersion ||
									!Property->Editable ||
									Property->SemanticType == InstanceProperty::DataType::Unsupported ||
									Property->SemanticType == InstanceProperty::DataType::ObjectReference ||
									Initial.PropertyName == "Source")
									return {
										MutationStatus::ReadOnly,
										std::nullopt,
										"Create initial property is absent, stale, or not editor-writable"
									};
								const auto Status = InstanceValue->ApplyPropertyWireMutation(
									Initial.PropertyName, Initial.Value, Enums::Permission::None, securityContext
								);
								if (Status != MutationStatus::Success)
									return {
										Status,
										std::nullopt,
										std::format(
											"Cannot initialize {}: {}",
											Initial.PropertyName,
											GetMutationStatusDescription(Status)
										)
									};
							}
						}
						std::string Snapshot;
						if (Authority.GetOrigin() == MutationCommandOrigin::Studio) {
							Snapshot = InstanceSerialization::Serialize(
								InstanceSerialization::InstanceFormat::Json, InstanceValue
							);
							if (Snapshot.size() > MaximumTransactionSubtreeBytes)
								return {
									MutationStatus::TransactionLimit,
									std::nullopt,
									"Created subtree exceeds transaction history limits"
								};
						}
						SubtreeTransactionChange Prototype{
							SubtreeTransactionKind::Create, {}, CommandValue.Parent, {}, Snapshot
						};
						Prototype.Objects.resize(1);
						return ApplyAuthoringTransaction(
							DataModelValue,
							"Create Instance",
							Prototype,
							[&] {
						DataModelValue->BeginAuthoritativeRevisionBatch();
						try {
							{
								ScopedChangeJournalSuppression Suppression;
								InstanceValue->SetParent(Parent);
							}
							const auto Id = InstanceValue->GetObjectId();
							InstanceValue->PublishReplicationSubtree(Scope);
							DataModelValue->CommitAuthoritativeRevisionBatch();
							return MutationResult {MutationStatus::Success, Id, {}};
						} catch (...) {
							{
								ScopedChangeJournalSuppression Suppression;
								InstanceValue->Destroy();
							}
							DataModelValue->CancelAuthoritativeRevisionBatch();
							throw;
						}
							},
							[&](const MutationResult &Result) -> TransactionChange {
								auto Change = Prototype;
								Change.Root = *Result.Object;
								Change.Objects.clear();
								std::vector<std::shared_ptr<Instance>> Nodes{InstanceValue};
								InstanceValue->CollectDescendants(Nodes);
								for (const auto &Node : Nodes)
									Change.Objects.push_back(Node->GetObjectId());
								return Change;
							}
						);
					} else {
						auto InstanceValue = ObjectRegistry::Get().Lookup(CommandValue.Object);
						if (!InstanceValue)
							return {MutationStatus::StaleObject, std::nullopt, "Object identity is stale"};
						if (Authority.GetScope() && InstanceValue->GetReplicationScopeId() != *Authority.GetScope())
							return {MutationStatus::Rejected, std::nullopt, "Object is outside the project scope"};
						if constexpr (std::is_same_v<Command, UpdateWirePropertiesCommand>) {
							if (Authority.GetOrigin() != MutationCommandOrigin::Studio)
								return {MutationStatus::Unauthorized, CommandValue.Object,
									"Atomic property authoring is Studio-only"};
							if (CommandValue.Properties.empty() ||
								CommandValue.Properties.size() > MaximumAtomicPropertyMutations)
								return {MutationStatus::ResourceLimit, CommandValue.Object,
									"Atomic property mutation count is out of range"};
							for (std::size_t Left = 0; Left < CommandValue.Properties.size(); ++Left)
								for (std::size_t Right = Left + 1; Right < CommandValue.Properties.size(); ++Right)
									if (CommandValue.Properties[Left].PropertyName ==
										CommandValue.Properties[Right].PropertyName)
										return {MutationStatus::ValidationFailed, CommandValue.Object,
											"Atomic property mutation contains a duplicate property"};

							auto DataModelValue = InstanceValue->GetDataModel();
							if (!DataModelValue)
								return {MutationStatus::Rejected, CommandValue.Object,
									"Atomic property target has no DataModel"};
							std::vector<PropertyTransactionChange> Changes;
							Changes.reserve(CommandValue.Properties.size());
							std::size_t SemanticBytes = 0;
							for (const auto &Requested : CommandValue.Properties) {
								if (Requested.PropertyName == "Source" &&
									std::dynamic_pointer_cast<LuaSourceContainer>(InstanceValue))
									return {MutationStatus::Unauthorized, CommandValue.Object,
										"Script source requires the dedicated source-authoring operation"};
								auto *Property = InstanceValue->FindProperty(Requested.PropertyName);
								if (!Property || !Property->Editable ||
									Property->SemanticType == InstanceProperty::DataType::Unsupported)
									return {MutationStatus::ReadOnly, CommandValue.Object,
										"Property is not exposed for Studio editing by the frozen schema"};
								const auto Validation = InstanceValue->ValidatePropertyWireMutation(
									Requested.PropertyName, Requested.Value, Enums::Permission::None, securityContext
								);
								if (Validation != MutationStatus::Success)
									return {Validation, CommandValue.Object,
										std::format("Cannot set {}: {}", Requested.PropertyName,
											GetMutationStatusDescription(Validation))};
								auto Before = InstanceValue->ReadPropertyWireValue(Requested.PropertyName)
									.value_or(WireValue(std::monostate{}));
								if (Before == Requested.Value) continue;
								PropertyTransactionChange Change{
									CommandValue.Object, Property->DeclaringSchemaId,
									Property->DeclaringDefinitionVersion, Requested.PropertyName,
									std::move(Before), Requested.Value,
								};
								SemanticBytes += EstimateTransactionChangeBytes(Change);
								Changes.push_back(std::move(Change));
							}
							if (Changes.empty()) return {MutationStatus::Success, CommandValue.Object, {}};

							auto &Transactions = DataModelValue->Transactions;
							const auto Owner = Authority.GetTransactionOwner();
							const bool Implicit = !Authority.GetTransactionId();
							auto Begin = Implicit
								? Transactions.BeginImplicit(*DataModelValue, Owner, "Set Transform",
									TransactionOrigin::Studio, Authority.GetAuthor())
								: TransactionResult{
									.Status = Transactions.IsOpen(*Authority.GetTransactionId(), Owner)
										? TransactionStatus::Success : TransactionStatus::NotFound,
									.Id = *Authority.GetTransactionId(),
								};
							if (!Begin.Succeeded())
								return {
									Begin.Status == TransactionStatus::LimitExceeded ? MutationStatus::TransactionLimit
										: MutationStatus::TransactionNotFound,
									CommandValue.Object,
									Begin.Message.empty() ? "Transaction is not open for this session" : Begin.Message,
								};
							const auto Transaction = Begin.Id;
							auto Admission = Transactions.ValidateMutation(
								Transaction, Owner, SemanticBytes, Changes.size()
							);
							if (!Admission.Succeeded()) {
								if (Implicit) (void)Transactions.Commit(*DataModelValue, Transaction, Owner);
								return {MutationStatus::TransactionLimit, CommandValue.Object, Admission.Message};
							}

							MutationResult Result{MutationStatus::Success, CommandValue.Object, {}};
							bool Changed = false;
							std::vector<BufferedChangeRecord> JournalRecords;
							std::size_t Applied = 0;
							{
								ScopedAuthoritativeRevisionDeferral RevisionDeferral(*DataModelValue, Changed);
								ScopedChangeJournalCapture JournalCapture;
								auto RollBack = [&] {
									ScopedChangeJournalSuppression Suppression;
									while (Applied > 0) {
										--Applied;
										const auto Status = InstanceValue->ApplyPropertyWireMutation(
											Changes[Applied].PropertyName, Changes[Applied].Before,
											Enums::Permission::None, securityContext
										);
										if (Status != MutationStatus::Success)
											throw std::logic_error("Atomic property rollback failed");
									}
								};
								try {
									for (const auto &Change : Changes) {
										const auto Status = InstanceValue->ApplyPropertyWireMutation(
											Change.PropertyName, Change.After, Enums::Permission::None, securityContext
										);
										if (Status != MutationStatus::Success) {
											Result = {Status, CommandValue.Object,
												std::format("Cannot set {}: {}", Change.PropertyName,
													GetMutationStatusDescription(Status))};
											RollBack();
											break;
										}
										++Applied;
									}
								} catch (...) {
									RollBack();
									(void)JournalCapture.Take();
									if (Implicit) (void)Transactions.Commit(*DataModelValue, Transaction, Owner);
									throw;
								}
								JournalRecords = JournalCapture.Take();
							}
							if (Result.Succeeded()) {
								for (std::size_t Index = 0; Index < Changes.size(); ++Index) {
									Changes[Index].After = InstanceValue->ReadPropertyWireValue(Changes[Index].PropertyName)
										.value_or(Changes[Index].After);
									Transactions.RecordMutation(
										Transaction, Owner, Changes[Index],
										Index == 0 ? std::move(JournalRecords) : std::vector<BufferedChangeRecord>{}
									);
								}
							}
							if (Implicit) {
								auto Commit = Transactions.Commit(*DataModelValue, Transaction, Owner);
								if (!Commit.Succeeded())
									return {
										Commit.Status == TransactionStatus::RevisionExhausted
											? MutationStatus::RevisionExhausted : MutationStatus::InternalError,
										CommandValue.Object, Commit.Message,
									};
							}
							return Result;
						} else if constexpr (std::is_same_v<Command, UpdatePropertyCommand> ||
							std::is_same_v<Command, UpdateWirePropertyCommand>) {
							if (CommandValue.PropertyName == "Source" &&
								std::dynamic_pointer_cast<LuaSourceContainer>(InstanceValue))
								return {MutationStatus::Unauthorized, std::nullopt,
									"Script source requires the dedicated source-authoring operation"};
							auto DataModelValue = InstanceValue->GetDataModel();
							auto *Property = InstanceValue->FindProperty(CommandValue.PropertyName);
							if (Authority.GetOrigin() == MutationCommandOrigin::Studio &&
								(!Property || !Property->Editable ||
								 Property->SemanticType == InstanceProperty::DataType::Unsupported))
								return {MutationStatus::ReadOnly, CommandValue.Object,
									"Property is not exposed for Studio editing by the frozen schema"};
							auto Before = InstanceValue->ReadPropertyWireValue(CommandValue.PropertyName)
										  .value_or(WireValue(std::monostate{}));
							auto Requested = [&]() -> WireValue {
								if constexpr (std::is_same_v<Command, UpdateWirePropertyCommand>) return CommandValue.Value;
								else return EncodeNativeWireValue(CommandValue.Value).value_or(Before);
							}();
							PropertyTransactionChange Prototype{
								CommandValue.Object,
								Property ? Property->DeclaringSchemaId : SchemaId{},
								Property ? Property->DeclaringDefinitionVersion : 0,
								CommandValue.PropertyName,
								Before,
								Requested,
							};
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Set " + CommandValue.PropertyName,
								Prototype,
								[&] {
							const auto Status = [&] {
								if constexpr (std::is_same_v<Command, UpdateWirePropertyCommand>)
									return InstanceValue->ApplyPropertyWireMutation(
										CommandValue.PropertyName, CommandValue.Value, Enums::Permission::None, securityContext
									);
								else return InstanceValue->ApplyPropertyMutation(
									CommandValue.PropertyName, CommandValue.Value, Enums::Permission::None, securityContext
								);
							}();
							return MutationResult {
								Status,
								CommandValue.Object,
								Status == MutationStatus::Success ? "" :
									std::format("Cannot set {}: {}", CommandValue.PropertyName, GetMutationStatusDescription(Status))
							};
						},
								[&](const MutationResult &) -> TransactionChange {
									auto Committed = Prototype;
									Committed.After = InstanceValue->ReadPropertyWireValue(CommandValue.PropertyName)
														  .value_or(Committed.After);
									return Committed;
								}
							);
						} else if constexpr (std::is_same_v<Command, UpdateScriptSourceCommand>) {
							auto ScriptValue = std::dynamic_pointer_cast<LuaSourceContainer>(InstanceValue);
							if (!ScriptValue)
								return {MutationStatus::InvalidClass, std::nullopt, "Object is not a supported script"};
							if (CommandValue.ExpectedSourceVersion <= 0 ||
								ScriptValue->GetSourceVersion() != CommandValue.ExpectedSourceVersion)
								return {MutationStatus::Conflict, CommandValue.Object,
									"Authoritative script source changed after it was loaded"};
							auto *Definition = InstanceClassRegistry::GetDefinitionByName("LuaSourceContainer");
							if (!Definition)
								return {MutationStatus::InternalError, std::nullopt, "LuaSourceContainer schema is unavailable"};
							auto DataModelValue = ScriptValue->GetDataModel();
							ScriptSourceTransactionChange Change{
								CommandValue.Object,
								Definition->Id,
								Definition->DefinitionVersion,
								ScriptValue->GetSource(),
								CommandValue.Source,
							};
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Edit Script",
								Change,
								[&] {
									ScriptValue->SetSource(std::move(CommandValue.Source));
									return MutationResult{MutationStatus::Success, CommandValue.Object, {}};
								},
								[Change](const MutationResult &) -> TransactionChange { return Change; }
							);
						} else if constexpr (std::is_same_v<Command, UpdateAttributeCommand>) {
							auto DataModelValue = InstanceValue->GetDataModel();
							AttributeTransactionChange Change{
								CommandValue.Object,
								CommandValue.AttributeName,
								InstanceValue->GetAttributeValue(
									CommandValue.AttributeName, ScriptSecurityContext::CoreTrusted()
								),
								CommandValue.Value,
							};
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Set Attribute",
								Change,
								[&] {
							const auto Status = InstanceValue->ApplyAttributeMutation(
								CommandValue.AttributeName, std::move(CommandValue.Value), securityContext
							);
							return MutationResult {
								Status,
								CommandValue.Object,
								Status == MutationStatus::Success ? "" : "Attribute mutation rejected"
							};
						},
								[Change](const MutationResult &) -> TransactionChange { return Change; }
							);
						} else if constexpr (std::is_same_v<Command, UpdateExtensionPropertyCommand>) {
							auto DataModelValue = InstanceValue->GetDataModel();
							WireValue BeforeExtension = CommandValue.Value;
							try {
								BeforeExtension = InstanceValue->GetExtensionPropertyValue(
									CommandValue.ExtensionSchemaId,
									CommandValue.PropertyName,
									ScriptSecurityContext::CoreTrusted()
								);
							} catch (const std::invalid_argument &) {}
							ExtensionTransactionChange Change{
								CommandValue.Object,
								CommandValue.ExtensionSchemaId,
								CommandValue.DefinitionVersion,
								CommandValue.PropertyName,
								std::move(BeforeExtension),
								CommandValue.Value,
							};
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Set Extension Property",
								Change,
								[&] {
							const auto Status = InstanceValue->ApplyExtensionPropertyMutation(
								CommandValue.ExtensionSchemaId,
								CommandValue.DefinitionVersion,
								CommandValue.PropertyName,
								std::move(CommandValue.Value),
								securityContext
							);
							return MutationResult {
								Status,
								CommandValue.Object,
								Status == MutationStatus::Success ? "" : "Extension property mutation rejected"
							};
								},
								[Change](const MutationResult &) -> TransactionChange { return Change; }
							);
						} else if constexpr (std::is_same_v<Command, AddTagCommand> ||
											 std::is_same_v<Command, RemoveTagCommand>) {
							auto DataModelValue = InstanceValue->GetDataModel();
							if (!DataModelValue)
								return {MutationStatus::Rejected, std::nullopt, "Tag target is not project-owned"};
							const auto Scope = DataModelValue->GetObjectId();
							if (CommandValue.ExpectedScope && *CommandValue.ExpectedScope != Scope)
								return {
									MutationStatus::Rejected, std::nullopt, "Tag target is outside the expected scope"
							};
							const bool Before = DataModelValue->Tags.Has(
								Scope, CommandValue.Object, CommandValue.TagName, ScriptSecurityContext::CoreTrusted()
							);
							const bool After = std::is_same_v<Command, AddTagCommand>;
							TagTransactionChange Change{CommandValue.Object, CommandValue.TagName, Before, After};
							return ApplyAuthoringTransaction(
								DataModelValue,
								After ? "Add Tag" : "Remove Tag",
								Change,
								[&] {
							if constexpr (std::is_same_v<Command, AddTagCommand>)
								(void)DataModelValue->Tags.Add(
									Scope, CommandValue.Object, CommandValue.TagName, securityContext
								);
							else
								(void)DataModelValue->Tags.Remove(
									Scope, CommandValue.Object, CommandValue.TagName, securityContext
								);
							return MutationResult {MutationStatus::Success, CommandValue.Object, {}};
								},
								[Change](const MutationResult &) -> TransactionChange { return Change; }
							);
						} else if constexpr (std::is_same_v<Command, ReparentObjectCommand>) {
							if (!CommandValue.Parent)
								return {
									MutationStatus::InvalidParent, std::nullopt, "Project objects require a parent"
								};
							auto Parent = ObjectRegistry::Get().Lookup(*CommandValue.Parent);
							if (!Parent) return {MutationStatus::StaleObject, std::nullopt, "Parent identity is stale"};
							auto DataModelValue = InstanceValue->GetDataModel();
							if (IsProtectedStructuralObject(DataModelValue, InstanceValue))
								return {
									MutationStatus::ProtectedObject,
									std::nullopt,
									"Protected project objects cannot be reparented"
								};
							if (Parent->GetDataModel() != DataModelValue)
								return {
									MutationStatus::InvalidParent,
									std::nullopt,
									"Parent belongs to a different DataModel"
								};
							if (WouldCreateCycle(InstanceValue, Parent))
								return {
									MutationStatus::InvalidParent,
									std::nullopt,
									"Parent would create a hierarchy cycle"
								};
							if (AncestryDepth(Parent) + SubtreeDepth(InstanceValue) > MaximumProtocolJsonDepth)
								return {
									MutationStatus::ResourceLimit,
									std::nullopt,
									"Reparent would exceed the hierarchy depth limit"
								};
							ChangeJournal::Get().EnsureCanCommit(DataModelValue->GetObjectId(), 1);
							auto OldParent = InstanceValue->GetParent();
							ReparentTransactionChange Change{
								CommandValue.Object,
								OldParent ? std::optional((*OldParent)->GetObjectId()) : std::nullopt,
								CommandValue.Parent,
							};
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Reparent Instance",
								Change,
								[&] {
							DataModelValue->BeginAuthoritativeRevisionBatch();
							try {
								InstanceValue->SetParent(Parent);
								DataModelValue->CommitAuthoritativeRevisionBatch();
							} catch (...) {
								DataModelValue->CancelAuthoritativeRevisionBatch();
								throw;
							}
							return MutationResult {MutationStatus::Success, CommandValue.Object, {}};
								},
								[Change](const MutationResult &) -> TransactionChange { return Change; }
							);
						} else if constexpr (std::is_same_v<Command, DestroyObjectCommand>) {
							auto DataModelValue = InstanceValue->GetDataModel();
							if (IsProtectedStructuralObject(DataModelValue, InstanceValue))
								return {
									MutationStatus::ProtectedObject,
									std::nullopt,
									"Protected project objects cannot be destroyed"
								};
							std::vector<std::shared_ptr<Instance>> DestroyedNodes{InstanceValue};
							InstanceValue->CollectDescendants(DestroyedNodes);
							if (Authority.GetOrigin() == MutationCommandOrigin::Studio &&
								CutsPhysicsReference(*DataModelValue, DestroyedNodes))
								return PhysicsReferenceConflict();
							std::size_t DestroyRecords = 0;
							for (const auto &Node : DestroyedNodes)
								DestroyRecords += 2 + DataModelValue->Tags
														  .GetTags(
															  DataModelValue->GetObjectId(),
															  Node->GetObjectId(),
															  ScriptSecurityContext::CoreTrusted()
														  )
														  .size();
							ChangeJournal::Get().EnsureCanCommit(DataModelValue->GetObjectId(), DestroyRecords);
							std::string Snapshot;
							if (Authority.GetOrigin() == MutationCommandOrigin::Studio) {
								Snapshot = InstanceSerialization::Serialize(
									InstanceSerialization::InstanceFormat::Json, InstanceValue
								);
								if (Snapshot.size() > MaximumTransactionSubtreeBytes)
									return {
										MutationStatus::TransactionLimit,
										std::nullopt,
										"Destroyed subtree exceeds transaction history limits"
									};
							}
							SubtreeTransactionChange Change{
								SubtreeTransactionKind::Destroy,
								CommandValue.Object,
								InstanceValue->GetParent() ? std::optional((*InstanceValue->GetParent())->GetObjectId())
														   : std::nullopt,
								{},
								std::move(Snapshot),
							};
							for (const auto &Node : DestroyedNodes)
								Change.Objects.push_back(Node->GetObjectId());
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Delete Instance",
								Change,
								[&] {
							DataModelValue->BeginAuthoritativeRevisionBatch();
							try {
								InstanceValue->Destroy();
								DataModelValue->CommitAuthoritativeRevisionBatch();
							} catch (...) {
								DataModelValue->CancelAuthoritativeRevisionBatch();
								throw;
							}
							return MutationResult {MutationStatus::Success, CommandValue.Object, {}};
								},
								[Change](const MutationResult &) mutable -> TransactionChange {
									return std::move(Change);
								}
							);
						} else {
							auto DataModelValue = InstanceValue->GetDataModel();
							if (IsProtectedStructuralObject(DataModelValue, InstanceValue))
								return {
									MutationStatus::ProtectedObject,
									std::nullopt,
									"Protected project objects cannot be duplicated"
								};
							auto Parent = InstanceValue->GetParent();
							if (!Parent)
								return {MutationStatus::InvalidParent, std::nullopt, "Duplicate source has no parent"};
							const auto Required = SubtreeSize(InstanceValue);
							const auto Existing = SubtreeSize(DataModelValue);
							if (Existing > MaximumPersistenceObjects ||
								Required > MaximumPersistenceObjects - Existing)
								return {
									MutationStatus::ResourceLimit,
									std::nullopt,
									"Duplicate would exceed the object-count limit"
								};
							if (AncestryDepth(*Parent) + SubtreeDepth(InstanceValue) > MaximumProtocolJsonDepth)
								return {
									MutationStatus::ResourceLimit,
									std::nullopt,
									"Duplicate would exceed the hierarchy depth limit"
								};
							std::string Encoded = InstanceSerialization::Serialize(
								InstanceSerialization::InstanceFormat::Json, InstanceValue
							);
							std::istringstream Input(Encoded);
							InstanceSerialization::DeserializationState State;
							{
								ScopedChangeJournalSuppression Suppression;
								State = InstanceSerialization::DeserializeClone(
									InstanceSerialization::InstanceFormat::Json, Input
								);
							}
							if (!State.Ok || !State.Instance)
								return {
									MutationStatus::ValidationFailed,
									std::nullopt,
									"Persistent source state could not be cloned"
								};
							auto Clone = State.Instance;
							Clone->MarkPersistenceSubtreeArchivable();
							// History restores this duplicate's logical resource identities,
							// rather than reusing the source Script's identities on Redo.
							Encoded = InstanceSerialization::Serialize(InstanceSerialization::InstanceFormat::Json, Clone);
							if (Authority.GetOrigin() == MutationCommandOrigin::Studio &&
								Encoded.size() > MaximumTransactionSubtreeBytes)
								return {
									MutationStatus::TransactionLimit,
									std::nullopt,
									"Duplicated subtree exceeds transaction history limits"
								};
							SubtreeTransactionChange Prototype{
								SubtreeTransactionKind::Duplicate,
								{},
								(*Parent)->GetObjectId(),
								{},
								Authority.GetOrigin() == MutationCommandOrigin::Studio ? Encoded : std::string{}
							};
							Prototype.Objects.resize(Required);
							return ApplyAuthoringTransaction(
								DataModelValue,
								"Duplicate Instance",
								Prototype,
								[&] {
							DataModelValue->BeginAuthoritativeRevisionBatch();
							try {
								{
									ScopedChangeJournalSuppression Suppression;
									Clone->SetParent(*Parent);
								}
								const auto Id = Clone->GetObjectId();
								Clone->PublishReplicationSubtree(DataModelValue->GetObjectId());
								DataModelValue->CommitAuthoritativeRevisionBatch();
								return MutationResult {MutationStatus::Success, Id, {}};
							} catch (...) {
								{
									ScopedChangeJournalSuppression Suppression;
									Clone->Destroy();
								}
								DataModelValue->CancelAuthoritativeRevisionBatch();
								throw;
							}
								},
								[&](const MutationResult &Result) -> TransactionChange {
									auto Change = Prototype;
									Change.Root = *Result.Object;
									Change.Objects.clear();
									std::vector<std::shared_ptr<Instance>> Nodes{Clone};
									Clone->CollectDescendants(Nodes);
									for (const auto &Node : Nodes)
										Change.Objects.push_back(Node->GetObjectId());
									return Change;
								}
							);
						}
					}
				},
				command
			);
		} catch (const std::invalid_argument &error) {
			return {MutationStatus::ValidationFailed, std::nullopt, error.what()};
		} catch (const std::overflow_error &error) {
			return {MutationStatus::RevisionExhausted, std::nullopt, error.what()};
		} catch (const std::exception &error) {
			return {MutationStatus::Rejected, std::nullopt, error.what()};
		} catch (...) {
			return {MutationStatus::InternalError, std::nullopt, "Unknown mutation failure"};
		}
	}

	namespace {
		TransactionResult ExecuteHistory(
			MutationGateway &Gateway, DataModel &World, ScriptSecurityContext SecurityContext, bool Redo
		) {
			auto &History = World.Transactions;
			if (History.GetOpenCount() != 0)
				return {.Status = TransactionStatus::InvalidState, .Message = "History execution is unavailable while a transaction is open"};
			const auto *Transaction = Redo ? History.GetRedoTransaction() : History.GetUndoTransaction();
			if (!Transaction)
				return {.Status = Redo ? TransactionStatus::NothingToRedo : TransactionStatus::NothingToUndo,
					.Message = Redo ? "There is nothing to redo" : "There is nothing to undo"};
			if (Transaction->ReplayPolicy == TransactionReplayPolicy::PreparedPropertyBatch)
				return PreparedPropertyCommit::Replay(World, SecurityContext, Redo);
			if (Transaction->ReplayPolicy == TransactionReplayPolicy::PreparedGridTransfer)
				return PreparedGridTransfer::Replay(World,SecurityContext,Redo);
			try {
				World.EnsureAuthoritativeRevisionAvailable();
			} catch (const std::overflow_error &Error) {
				return {.Status = TransactionStatus::RevisionExhausted, .Id = Transaction->Id, .Message = Error.what()};
			}

			auto ApplyChange = [&](const TransactionChange &Change, bool Forward) -> MutationResult {
				return std::visit([&](const auto &Typed) -> MutationResult {
					using ChangeType = std::decay_t<decltype(Typed)>;
					if constexpr (std::is_same_v<ChangeType, PropertyTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
						if (!InstanceValue) return {MutationStatus::StaleObject, {}, "History property target is stale"};
						auto *Property = InstanceValue->FindProperty(Typed.PropertyName);
						if (!Property || Property->DeclaringSchemaId != Typed.DeclaringSchemaId ||
							Property->DeclaringDefinitionVersion != Typed.DefinitionVersion)
							return {MutationStatus::ValidationFailed, {}, "History property schema is incompatible"};
						const auto Expected = ResolveWireReferences(Forward ? Typed.Before : Typed.After, History);
						if (InstanceValue->ReadPropertyWireValue(Typed.PropertyName) != std::optional<WireValue>(Expected))
							return {MutationStatus::ValidationFailed, {}, "History property state has diverged"};
						auto Value = ResolveWireReferences(Forward ? Typed.After : Typed.Before, History);
						return Gateway.Apply(UpdateWirePropertyCommand{Object, Typed.PropertyName, std::move(Value)},
							MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, BlockGridTransactionChange>) {
						const auto Object = History.ResolveIdentity(Typed.Object);
						if (!Typed.Delta) return {MutationStatus::ValidationFailed,{},"Missing BlockGrid history"};
						auto Input = std::make_shared<blockgrid::EditRequest>();
						Input->Replay = Typed.Delta;
						Input->Forward = Forward;
						return Gateway.Apply(SubmitBlockGridEditCommand{Object,World.GetObjectId(),std::move(Input)},
							MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, ScriptSourceTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto ScriptValue = std::dynamic_pointer_cast<LuaSourceContainer>(ObjectRegistry::Get().Lookup(Object));
						if (!ScriptValue) return {MutationStatus::StaleObject, {}, "History script target is stale"};
						auto *Definition = InstanceClassRegistry::GetDefinitionByName("LuaSourceContainer");
						if (!Definition || Definition->Id != Typed.DeclaringSchemaId ||
							Definition->DefinitionVersion != Typed.DefinitionVersion)
							return {MutationStatus::ValidationFailed, {}, "History script schema is incompatible"};
						const auto &Expected = Forward ? Typed.Before : Typed.After;
						if (ScriptValue->GetSource() != Expected)
							return {MutationStatus::ValidationFailed, {}, "History script source has diverged"};
						return Gateway.Apply(UpdateScriptSourceCommand{
							Object,
							ScriptValue->GetSourceVersion(),
							Forward ? Typed.After : Typed.Before,
						}, MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, AttributeTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
						if (!InstanceValue) return {MutationStatus::StaleObject, {}, "History attribute target is stale"};
						auto Expected = Forward ? Typed.Before : Typed.After;
						if (Expected) Expected = ResolveWireReferences(*Expected, History);
						if (InstanceValue->GetAttributeValue(Typed.AttributeName, ScriptSecurityContext::CoreTrusted()) != Expected)
							return {MutationStatus::ValidationFailed, {}, "History attribute state has diverged"};
						auto Value = Forward ? Typed.After : Typed.Before;
						if (Value) Value = ResolveWireReferences(*Value, History);
						return Gateway.Apply(UpdateAttributeCommand{Object, Typed.AttributeName, std::move(Value)},
							MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, TagTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
						if (!InstanceValue || InstanceValue->GetDataModel().get() != &World)
							return {MutationStatus::StaleObject, {}, "History tag target is stale"};
						const bool Expected = Forward ? Typed.Before : Typed.After;
						if (World.Tags.Has(World.GetObjectId(), Object, Typed.TagName, ScriptSecurityContext::CoreTrusted()) != Expected)
							return {MutationStatus::ValidationFailed, {}, "History tag state has diverged"};
						const bool Value = Forward ? Typed.After : Typed.Before;
						if (Value) return Gateway.Apply(AddTagCommand{Object, Typed.TagName, World.GetObjectId()},
							MutationAuthorityContext::Local(SecurityContext));
						return Gateway.Apply(RemoveTagCommand{Object, Typed.TagName, World.GetObjectId()},
							MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, ExtensionTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
						if (!InstanceValue) return {MutationStatus::StaleObject, {}, "History extension target is stale"};
						try {
							const auto Expected = ResolveWireReferences(Forward ? Typed.Before : Typed.After, History);
							if (InstanceValue->GetExtensionPropertyValue(Typed.ExtensionSchemaId, Typed.PropertyName,
								ScriptSecurityContext::CoreTrusted()) != Expected)
								return {MutationStatus::ValidationFailed, {}, "History extension state has diverged"};
						} catch (...) { return {MutationStatus::ValidationFailed, {}, "History extension schema is incompatible"}; }
						return Gateway.Apply(UpdateExtensionPropertyCommand{Object, Typed.ExtensionSchemaId,
							Typed.DefinitionVersion, Typed.PropertyName,
							ResolveWireReferences(Forward ? Typed.After : Typed.Before, History)},
							MutationAuthorityContext::Local(SecurityContext));
					} else if constexpr (std::is_same_v<ChangeType, ReparentTransactionChange>) {
						auto Object = History.ResolveIdentity(Typed.Object);
						auto InstanceValue = ObjectRegistry::Get().Lookup(Object);
						if (!InstanceValue) return {MutationStatus::StaleObject, {}, "History reparent target is stale"};
						auto ExpectedParent = Forward ? Typed.BeforeParent : Typed.AfterParent;
						if (ExpectedParent) ExpectedParent = History.ResolveIdentity(*ExpectedParent);
						auto CurrentParent = InstanceValue->GetParent();
						const auto Current = CurrentParent ? std::optional((*CurrentParent)->GetObjectId()) : std::nullopt;
						if (Current != ExpectedParent)
							return {MutationStatus::ValidationFailed, {}, "History hierarchy state has diverged"};
						auto Parent = Forward ? Typed.AfterParent : Typed.BeforeParent;
						if (Parent) Parent = History.ResolveIdentity(*Parent);
						return Gateway.Apply(ReparentObjectCommand{Object, Parent}, MutationAuthorityContext::Local(SecurityContext));
					} else {
						const bool Restore = Typed.Kind == SubtreeTransactionKind::Destroy ? !Forward : Forward;
						if (Restore) {
							if (!Typed.Parent) return {MutationStatus::InvalidParent, {}, "History subtree has no restorable parent"};
							auto Result = Gateway.Apply(RestoreSubtreeCommand{Typed.PersistentSnapshot,
								History.ResolveIdentity(*Typed.Parent), Typed.Objects.size()},
								MutationAuthorityContext::Local(SecurityContext));
							if (!Result.Succeeded() || !Result.Object) return Result;
							auto Root = ObjectRegistry::Get().Lookup(*Result.Object);
							std::vector<std::shared_ptr<Instance>> Nodes{Root};
							Root->CollectDescendants(Nodes);
							if (Nodes.size() != Typed.Objects.size())
								throw std::logic_error("Validated history subtree shape changed during attachment");
							for (std::size_t Index = 0; Index < Nodes.size(); ++Index)
								History.RemapIdentity(Typed.Objects[Index], Nodes[Index]->GetObjectId());
							return Result;
						}
						const auto Id = History.ResolveIdentity(Typed.Root);
						if (const auto Root = ObjectRegistry::Get().Lookup(Id)) {
							std::vector<std::shared_ptr<Instance>> Nodes{Root};
							Root->CollectDescendants(Nodes);
							if (CutsPhysicsReference(World, Nodes)) return PhysicsReferenceConflict();
						}
						return Gateway.Apply(DestroyObjectCommand{Id},
							MutationAuthorityContext::Local(SecurityContext));
					}
				}, Change);
			};

			bool Changed = false;
			std::vector<BufferedChangeRecord> JournalRecords;
			std::vector<const TransactionChange *> AppliedChanges;
			{
				ScopedAuthoritativeRevisionDeferral RevisionDeferral(World, Changed);
				ScopedChangeJournalCapture JournalCapture;
				auto RollBack = [&](bool AppliedForward) {
					for (auto It = AppliedChanges.rbegin(); It != AppliedChanges.rend(); ++It) {
						auto RollbackResult = ApplyChange(**It, !AppliedForward);
						if (!RollbackResult.Succeeded())
							throw std::logic_error("History execution rollback failed after preflight divergence");
					}
				};
				if (Redo) {
					for (const auto &Change : Transaction->Changes) {
						auto Result = ApplyChange(Change, true);
						if (!Result.Succeeded()) {
							RollBack(true);
							(void)JournalCapture.Take();
							return {.Status = TransactionStatus::ExecutionFailed, .Id = Transaction->Id, .Message = Result.Message};
						}
						AppliedChanges.push_back(&Change);
					}
				} else {
					for (auto It = Transaction->Changes.rbegin(); It != Transaction->Changes.rend(); ++It) {
						auto Result = ApplyChange(*It, false);
						if (!Result.Succeeded()) {
							RollBack(false);
							(void)JournalCapture.Take();
							return {.Status = TransactionStatus::ExecutionFailed, .Id = Transaction->Id, .Message = Result.Message};
						}
						AppliedChanges.push_back(&*It);
					}
				}
				JournalRecords = JournalCapture.Take();
			}
			if (!Changed) return {.Status = TransactionStatus::ExecutionFailed, .Id = Transaction->Id,
				.Message = "History execution produced no authoritative change"};
			try {
				std::vector<std::pair<ObjectId, std::size_t>> ScopeCounts;
				for (const auto &Record : JournalRecords) {
					auto Found = std::find_if(ScopeCounts.begin(), ScopeCounts.end(), [&](const auto &Entry) { return Entry.first == Record.Scope; });
					if (Found == ScopeCounts.end()) ScopeCounts.emplace_back(Record.Scope, 1); else ++Found->second;
				}
				for (const auto &[Scope, Count] : ScopeCounts) ChangeJournal::Get().EnsureCanCommit(Scope, Count);
				auto Result = Redo ? History.CompleteRedo(World) : History.CompleteUndo(World);
				if (!Result.Succeeded()) return Result;
				PublishCapturedJournal(std::move(JournalRecords));
				return Result;
			} catch (const std::exception &Error) {
				return {.Status = TransactionStatus::ExecutionFailed, .Id = Transaction->Id, .Message = Error.what()};
			}
		}
	}

	TransactionResult MutationGateway::Undo(DataModel &World, ScriptSecurityContext SecurityContext) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main)
			return {.Status = TransactionStatus::InvalidState, .Message = "Undo requires Main"};
		if (!SecurityContext.HasCapability(ScriptCapability::MutateDataModel))
			return {.Status = TransactionStatus::InvalidState, .Message = "Undo requires authoring mutation authority"};
		return ExecuteHistory(*this, World, std::move(SecurityContext), false);
	}

	TransactionResult MutationGateway::Redo(DataModel &World, ScriptSecurityContext SecurityContext) {
		if (GetCurrentExecutionDomain() != ExecutionDomain::Main)
			return {.Status = TransactionStatus::InvalidState, .Message = "Redo requires Main"};
		if (!SecurityContext.HasCapability(ScriptCapability::MutateDataModel))
			return {.Status = TransactionStatus::InvalidState, .Message = "Redo requires authoring mutation authority"};
		return ExecuteHistory(*this, World, std::move(SecurityContext), true);
	}

	std::size_t MutationGateway::Drain(std::size_t maximumCommands) {
		AssertAuthoritativeMutation("MutationGateway::Drain");
		std::size_t count = 0;
		while (count < maximumCommands) {
			std::optional<PendingMutation> pending;
			{
				std::scoped_lock lock(Mutex);
				if (Pending.empty()) break;
				pending.emplace(std::move(Pending.front()));
				Pending.pop_front();
			}
			pending->Completion->Complete(Apply(std::move(pending->Command), std::move(pending->Authority)));
			++count;
		}
		return count;
	}

	std::size_t MutationGateway::GetPendingCount() const {
		std::scoped_lock lock(Mutex);
		return Pending.size();
	}
}
