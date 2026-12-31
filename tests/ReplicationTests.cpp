#include "gargantuan/classes/Character.hpp"
#include "gargantuan/classes/SpatialRegion.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/Player.hpp"
#include "gargantuan/classes/RemoteEvent.hpp"
#include "gargantuan/classes/RemoteFunction.hpp"
#include "gargantuan/classes/WeldConstraint.hpp"
#include "gargantuan/network/RemoteManager.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/network/ReplicationTransport.hpp"
#include "gargantuan/network/SimulatedTransport.hpp"
#include "../src/network/GameSessionTestAccess.hpp"
#include "../src/runtime/RuntimeWorkDiagnostics.hpp"
#include "../src/network/ReliableByteAdmission.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderDirtyAccumulator.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/services/Players.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "ProtocolUtf8ParityFixture.hpp"
#include "BoundedReplicationEncodingFixture.hpp"
#include "FarmRecoveryObservationFixture.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <map>
#include <span>
#include <vector>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;
	using namespace std::chrono_literals;

	int Failures = 0;

	void Check(bool Condition, const char *Message) {
		if (!Condition) {
			std::cerr << "FAIL: " << Message << '\n';
			++Failures;
		}
	}

	std::vector<TransportEvent> Drain(const std::shared_ptr<SimulatedTransport> &Transport) {
		std::array<TransportEvent, 64> Buffer;
		std::vector<TransportEvent> Result;
		for (;;) {
			const auto Count = Transport->PollEvents(Buffer);
			Result.insert(
				Result.end(),
				std::make_move_iterator(Buffer.begin()),
				std::make_move_iterator(Buffer.begin() + static_cast<std::ptrdiff_t>(Count))
			);
			if (Count < Buffer.size()) return Result;
		}
	}

	ConnectionId ConnectedId(const std::vector<TransportEvent> &Events) {
		for (const auto &Event : Events)
			if (const auto *State = std::get_if<ConnectionStateEvent>(&Event);
				State && State->Current == ConnectionState::Connected)
				return State->Connection;
		return {};
	}

	bool Deliver(
		const ReplicationFrame &Frame,
		ConnectionId ServerConnection,
		const NetworkLimits &Limits,
		NetworkScheduler &Scheduler,
		const std::shared_ptr<SimulatedNetwork> &Network,
		const std::shared_ptr<SimulatedTransport> &Client,
		ReplicaApplier &Applier
	) {
		auto Queued = QueueReplicationFrame(Frame, ServerConnection, Limits, Scheduler);
		if (!Queued || !Queued->Accepted()) return false;
		auto Flushed = Scheduler.Flush(ServerConnection, SchedulerTickBudget::FromNetworkLimits(Limits));
		if (Flushed.Status != SchedulerFlushStatus::Drained) return false;
		(void)Network->Advance(10ms);
		Network->Pump();
		for (const auto &Event : Drain(Client))
			if (const auto *Message = std::get_if<ReceivedMessageEvent>(&Event);
				Message && Message->Traffic == TrafficClass::StructuralReplication) {
				auto Applied = Applier.ApplyBytes(Message->Payload);
				if (!Applied.Succeeded()) std::cerr << "replication delivery rejected: " << Applied.Message << '\n';
				return Applied.Succeeded();
			}
		return false;
	}

	const PreparedPublishReplication *FindPreparedPublish(const ReplicationFrame &Frame, ObjectId Object) {
		for (const auto &Operation : Frame.Operations)
			if (const auto *Publish = std::get_if<PreparedPublishReplication>(&Operation.Intent);
				Publish && Publish->Object == Object)
				return Publish;
		return nullptr;
	}

	void TestSourceOwnedAdmissionEmptiness() {
		using Admission = gargantuan::network::detail::ReliableByteAdmission;
		using Kind = gargantuan::network::detail::AdmissionEvidenceKind;
		using Reason = gargantuan::network::detail::AdmissionEvidenceReason;
		struct Capture {
			std::array<gargantuan::network::detail::AdmissionEvidenceEvent, 64> Events{};
			std::size_t Count = 0;
			gargantuan::network::detail::AdmissionEvidenceSink Sink{this, Record};
			gargantuan::network::detail::AdmissionEvidenceSink *Previous = gargantuan::network::detail::ActiveAdmissionEvidence;
			Capture() { gargantuan::network::detail::ActiveAdmissionEvidence = &Sink; }
			~Capture() { gargantuan::network::detail::ActiveAdmissionEvidence = Previous; }
			static void Record(void *Context, const gargantuan::network::detail::AdmissionEvidenceEvent &Event) noexcept {
				auto &Value = *static_cast<Capture *>(Context);
				if (Value.Count < Value.Events.size()) Value.Events[Value.Count++] = Event;
			}
		} Evidence;
		auto World = std::make_shared<DataModel>();
		auto Object = std::make_shared<Folder>(); Object->SetParent(World);
		const ConnectionId Connection{87, 3};
		StructuralReplicationConfiguration Configuration;
		Configuration.PlanningWorkPerTick = 2; Configuration.PlanningPeerQuantum = 1;
		ReplicationCoordinator Coordinator(World, {}, true, Configuration);
		PeerRelevanceSelection Selection{.RequiredObjects = {World->GetObjectId()},
			.DesiredObjects = {World->GetObjectId(), Object->GetObjectId()}};
		std::ranges::sort(Selection.DesiredObjects);
		auto Input = std::make_shared<const PeerRelevanceSelection>(Selection);
		Check(Coordinator.RegisterPeerPlanned(Connection, ReplicationEpoch(1), Input).Succeeded(), "source-empty fixture registers actual bounded planner");
		std::uint64_t Tick = 0;
		for (int Attempt = 0; Attempt < 2000 && !Coordinator.IsPlanningReady(Connection); ++Attempt)
			Coordinator.ProcessPlanning(++Tick);
		auto Deferred = Coordinator.ProducePendingBaseline(Connection, 8, Tick, MaximumReplicationFrameBytes, 0);
		Check(Deferred.DeferredForBytes && Deferred.RequiredFrameBytes != 0, "source-empty fixture obtains real encoded baseline candidate");
		if (!Deferred.DeferredForBytes) { Coordinator.RemovePeer(Connection); World->Destroy(); return; }
		Admission Account(ReliableServiceProfile::PooledService());
		const ConnectionId ReadyPeer{88, 3};
		const std::array<ConnectionId, 4> WarmupPeers{{{89, 3}, {90, 3}, {91, 3}, {92, 3}}};
		auto Step = [&](std::uint64_t At) {
			Check(Account.BeginStep(At) && Account.ObserveService(Connection, Admission::ServiceObservation{At, true, true}),
				"source-empty fixture retains complete generation-valid service");
			Check(Account.ObserveService(ReadyPeer, Admission::ServiceObservation{At, true, true}), "ready competing peer has fresh service");
			for (const auto Peer : WarmupPeers)
				Check(Account.ObserveService(Peer, Admission::ServiceObservation{At, true, true}), "prior ACK consumers retain fresh full-generation service");
			Account.SetOrdinaryFunding(224 * 1024);
			(void)Account.Allowance(Connection, At);
			(void)Account.Allowance(ReadyPeer, At);
			for (const auto Peer : WarmupPeers) (void)Account.Allowance(Peer, At);
		};
		Step(0);
		Account.DeferSize(Connection, Deferred.RequiredFrameBytes + ReliableServiceEnvelopeBytes, Deferred.DiagnosticFingerprint);
		Account.EndStep(); Step(250'000); Account.EndStep();
		// Four previously serviced peers consume the actual pooled burst. Their
		// exact ACK retirement releases every slot before the two subject peers
		// compete, without changing rates, credits or admission ownership.
		for (const auto Peer : WarmupPeers) {
			auto Receipt = Account.Reserve(Peer, MaximumReliableServiceGroupBytes);
			Check(Receipt && Account.Commit(*Receipt) && Account.Retire(Peer, Receipt->Token, Receipt->Bytes) &&
				Account.RefreshService(Peer, Admission::ServiceObservation{250'000, true, true}), "prior exact grants drain funded credit and retire ACK-owned slots");
		}
		Check(Account.GlobalCredit() == 0 && Account.Allowance(Connection, 250'000) == 0,
			"real encoded candidate owns global refill turn after prior exact service");
		const auto Eligible = std::ranges::find_if(Evidence.Events.begin(), Evidence.Events.begin() + Evidence.Count,
			[](const auto &Event) { return Event.Kind == Kind::CreditEligible; });
		Check(Eligible != Evidence.Events.begin() + Evidence.Count, "real exact baseline candidate becomes credit eligible");
		const auto DemandId = Eligible != Evidence.Events.begin() + Evidence.Count ? Eligible->DemandId : 0;
		const auto Since = Eligible != Evidence.Events.begin() + Evidence.Count ? Eligible->EligibleSinceMicroseconds : 0;
		// Replacing a selection invalidates the completed plan without creating
		// journal history. One charged planning slice cannot finish its disposal.
		auto Replacement = std::make_shared<const PeerRelevanceSelection>(*Input);
		Check(Coordinator.RequestPlanning(Connection, Replacement, Tick + 1).Succeeded(), "source-empty fixture replaces actual planning input");
		Coordinator.ProcessPlanning(++Tick);
		auto NoPlan = Coordinator.ProducePendingBaseline(Connection, 8, Tick);
		Check(!Coordinator.IsPlanningReady(Connection) && Coordinator.GetJournalLag(Connection) == 0 &&
			NoPlan.Error == "No replication relevance changes are available" && Coordinator.HasPendingStructuralWork(Connection),
			"zero journal lag and no frame do not erase bounded planning ownership");
		Step(260'000);
		Account.DeferSource(ReadyPeer);
		Check(Account.Allowance(ReadyPeer, 260'000) == 0,
			"another generation-valid peer cannot release the retained candidate funding turn");
		if (!Coordinator.HasPendingStructuralWork(Connection)) (void)Account.NoWork(Connection, true, 260'000);
		else if (!Coordinator.IsPlanningReady(Connection)) Account.DeferSource(Connection);
		const auto Ready = Account.Reserve(ReadyPeer, 128);
		Check(Ready && Account.Commit(*Ready) && Account.Retire(ReadyPeer, Ready->Token, Ready->Bytes) &&
			Account.RefreshService(ReadyPeer, Admission::ServiceObservation{260'000, true, true}),
			"actual non-ready planning yields only the funding turn so a ready competing peer accepts and retires");
		Account.EndStep();
		Check(Evidence.Count == 2 && DemandId != 0 && Since == 250'000,
			"bounded planning funding yield preserves exact demand identity and original eligibility without disposal");
		Check(Account.GetMetrics().OldestWaitMicroseconds == 260'000 &&
			Account.GlobalCredit() == 671088 - 128 && Account.Debt(Connection) == 0,
			"funding yield retains original admission wait and leaves credit/debt unchanged except ready peer exact grant");
		for (int Attempt = 0; Attempt < 2000 && !Coordinator.IsPlanningReady(Connection); ++Attempt)
			Coordinator.ProcessPlanning(++Tick);
		auto Baseline = Coordinator.ProducePendingBaseline(Connection, 8, Tick);
		Check(Baseline.Frame.has_value() && Coordinator.HasPendingStructuralWork(Connection), "unaccepted prepared baseline remains source-owned work");
		if (!Baseline.Frame) { Coordinator.RemovePeer(Connection); World->Destroy(); return; }
		Check(Coordinator.CommitSchedulerAcceptance(Connection, Baseline.Frame->Sequence).Succeeded(), "actual baseline acceptance commits planning work");
		for (int Attempt = 0; Attempt < 2000 && Coordinator.HasPendingRelevance(Connection); ++Attempt) Coordinator.ProcessPlanning(++Tick);
		Check(!Coordinator.HasPendingStructuralWork(Connection), "accepted baseline and completed planning disposal establish actual empty source");
		Step(270'000);
		if (!Coordinator.HasPendingStructuralWork(Connection)) Check(Account.NoWork(Connection, true, 270'000), "actual source-empty end supplies fresh time");
		Account.EndStep();
		Check(Evidence.Count == 3 && Evidence.Events[2].Kind == Kind::DemandDisposed && Evidence.Events[2].Reason == Reason::SourceEmpty &&
			Evidence.Events[2].DemandId == DemandId && Evidence.Events[2].EligibleSinceMicroseconds == Since &&
			Account.GetMetrics().AcceptedBytes == 4 * MaximumReliableServiceGroupBytes + 128,
			"source-empty end closes original eligibility without manufacturing candidate delivery");
		// A capped no-frame journal read consumes only one irrelevant record.
		// Remaining source records and an exact current Name candidate survive.
		for (int Index = 0; Index < 3; ++Index)
			ChangeJournal::Get().Commit(World->GetObjectId(), Object->GetObjectId(), PropertyUpdatedChange{"Archivable", WireValue(Index != 0), false});
		Object->SetName("source-budget-final");
		auto Name = Coordinator.ProduceIncremental(Connection, 8, MaximumReplicationFrameBytes, 32, 0);
		Check(Name.DeferredForBytes, "journal fixture gets a real deferred current Name candidate");
		Step(280'000); Account.DeferSize(Connection, Name.RequiredFrameBytes + ReliableServiceEnvelopeBytes, Name.DiagnosticFingerprint); Account.EndStep();
		const auto BeforeCapped = Evidence.Count;
		auto Capped = Coordinator.ProduceIncremental(Connection, 0, MaximumReplicationFrameBytes, 2);
		Check(!Capped.Frame && Capped.JournalRecordsExamined == 1 && Coordinator.GetJournalLag(Connection) == 3 &&
			Coordinator.HasPendingStructuralWork(Connection), "capped no-frame read cannot certify remaining source empty");
		Step(290'000);
		if (!Coordinator.HasPendingStructuralWork(Connection)) (void)Account.NoWork(Connection, true, 290'000);
		else if (!Capped.Frame) Account.DeferSource(Connection);
		Account.EndStep();
		Check(Evidence.Count == BeforeCapped, "insufficient journal budget retains exact demand and eligible clock");
		auto Final = Coordinator.ProduceIncremental(Connection, 8, MaximumReplicationFrameBytes, 32);
		Check(Final.Frame.has_value(), "remaining journal candidate eventually prepares under unchanged bounded read allowance");
		if (Final.Frame) {
			Step(300'000);
			Account.ObserveExactDemand(Connection, Final.EncodedFrame.size() + ReliableServiceEnvelopeBytes, 300'000, Final.DiagnosticFingerprint);
			auto Receipt = Account.Reserve(Connection, Final.EncodedFrame.size() + ReliableServiceEnvelopeBytes);
			Check(Receipt && Account.Commit(*Receipt) && Coordinator.CommitSchedulerAcceptance(Connection, Final.Frame->Sequence).Succeeded(),
				"unchanged admission and source owners accept eventual exact journal frame");
			if (Receipt) Check(Account.Retire(Connection, Receipt->Token, Receipt->Bytes) &&
				Account.RefreshService(Connection, Admission::ServiceObservation{300'000, true, true}), "exact eventual grant retires and releases");
			Account.EndStep();
		}
		Check(!Coordinator.HasPendingStructuralWork(Connection) && Coordinator.HasPendingStructuralWork({87, 4}),
			"actual drained source is empty and unknown full generation fails closed");
		std::string FrozenError;
		auto Frozen = Coordinator.CaptureFrozenQuote(FrozenError);
		Check(Frozen && FrozenError.empty() && !Frozen->HasPendingStructuralWork(Connection),
			"actual drained source captures an independently empty cessation frontier");
		Object->SetName("source-frontier-final");
		Check(Coordinator.GetJournalLag(Connection) == 0 && Coordinator.HasPendingStructuralWork(Connection),
			"fresh committed Name cannot be declared empty by a stale catalog cursor");
		Check(Frozen && !Frozen->HasPendingStructuralWork(Connection), "later live mutation cannot invent work in the frozen cessation frontier");
		auto Fresh = Coordinator.ProduceIncremental(Connection, 8, MaximumReplicationFrameBytes, 32);
		Check(Fresh.Frame && Coordinator.HasPendingStructuralWork(Connection) &&
			Coordinator.CommitSchedulerAcceptance(Connection, Fresh.Frame->Sequence).Succeeded() &&
			!Coordinator.HasPendingStructuralWork(Connection),
			"fresh source suffix prepares and accepts through unchanged bounded production ownership before empty proof");
		{
			Admission ClockAccount(ReliableServiceProfile::PooledService());
			auto ClockStep = [&](std::uint64_t At) {
				Check(ClockAccount.BeginStep(At) && ClockAccount.ObserveService(Connection,
					Admission::ServiceObservation{At, true, true}), "source-empty clock fixture observes complete service");
				ClockAccount.SetOrdinaryFunding(224 * 1024);
				(void)ClockAccount.Allowance(Connection, At);
			};
			ClockStep(0); ClockAccount.DeferSize(Connection, 100, {7, 8}); ClockAccount.EndStep();
			ClockStep(100); ClockAccount.EndStep();
			ClockStep(1'181'350); ClockAccount.EndStep();
			const auto Before = Evidence.Count;
			const auto Credit = ClockAccount.GlobalCredit();
			Check(!ClockAccount.NoWork(Connection, true) && !ClockAccount.NoWork(Connection, true, 1'181'349) &&
				Evidence.Count == Before && ClockAccount.GlobalCredit() == Credit && ClockAccount.Debt(Connection) == 0,
				"missing or backward source-empty time cannot dispose the obligation or alter funding/debt");
			if (!Coordinator.HasPendingStructuralWork(Connection))
				Check(ClockAccount.NoWork(Connection, true, 1'181'351), "actual empty source end advances to its fresh observed time");
			Check(Evidence.Count == Before + 1 && Evidence.Events[Before].Reason == Reason::SourceEmpty &&
				Evidence.Events[Before].AtMicroseconds == 1'181'351 && Evidence.Events[Before].EligibleSinceMicroseconds == 100 &&
				Evidence.Events[Before].AtMicroseconds - Evidence.Events[Before].EligibleSinceMicroseconds == 1'181'251,
				"cached exact-bound time cannot conceal source-empty end one microsecond beyond the unchanged fair deadline");
			Check(ClockAccount.Allowance(Connection, 1'181'350) == 0 && ClockAccount.GetMetrics().AcceptedBytes == 0,
				"fresh source-empty time remains monotonic and creates no delivery");
		}
		Coordinator.RemovePeer(Connection); World->Destroy();
	}

	void TestClientReplicaIdentityObservations() {
		using Access = gargantuan::network::detail::GameSessionTestAccess;
		auto World = std::make_shared<DataModel>();
		auto First = std::make_shared<Part>(), Second = std::make_shared<Part>();
		First->SetName("same"); Second->SetName("same");
		First->SetParent(World); Second->SetParent(World);
		const auto FirstSource = First->GetObjectId(), SecondSource = Second->GetObjectId();
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		auto Baseline = Coordinator.AddPeer({703, 1}, ReplicationEpoch(11));
		Check(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(),
			"identity observation establishes an actual live source-to-replica map");
		const auto FirstLocal = Replica.Resolve(FirstSource), SecondLocal = Replica.Resolve(SecondSource);
		if (!FirstLocal || !SecondLocal) { Check(false, "identity observation requires both actual live replicas"); return; }
		auto LocalOnly = std::make_shared<Folder>();
		LocalOnly->SetParent(Replica.GetReplicaRoot());
		Check(Replica.GetSourceObject(*FirstLocal) == FirstSource &&
			Replica.GetSourceObject(*SecondLocal) == SecondSource &&
			!Replica.GetSourceObject(*First) && !Replica.GetSourceObject(*LocalOnly),
			"reverse wire mapping admits current replicas and denies authoritative or client-only objects");
		LocalOnly->Destroy();
		const std::array Observed{SecondLocal, FirstLocal};
		for (const auto Domain : {ExecutionDomain::Worker, ExecutionDomain::IO, ExecutionDomain::Simulation}) {
			ExecutionDomainScope Scope(Domain);
			Check(!Access::ReadClientReplicaIdentities(Replica, Observed),
				"non-Main qualification caller is rejected before traversing the live replica");
			Check(!Replica.GetSourceObject(*FirstLocal), "reverse wire mapping is restricted to Main");
		}
		const auto Identities = Access::ReadClientReplicaIdentities(Replica, Observed);
		Check(FirstLocal->GetObjectId() != FirstSource && SecondLocal->GetObjectId() != SecondSource &&
			FirstLocal->GetName() == SecondLocal->GetName() && Identities && Identities->size() == 2 &&
			(*Identities)[0].Source == SecondSource && (*Identities)[0].Local == SecondLocal->GetObjectId() &&
			(*Identities)[1].Source == FirstSource && (*Identities)[1].Local == FirstLocal->GetObjectId() &&
			(*Identities)[0].Epoch == ReplicationEpoch(11) && (*Identities)[1].Epoch == ReplicationEpoch(11),
			"distinct local/source generations are joined by exact live binding, never duplicate Name or array order");
		if (!Identities || Identities->size() != 2) return;
		Check(Access::VerifyClientReplicaIdentities(Replica, Observed, *Identities),
			"immutable cut verifies exact current forward bindings despite equal Names");
		for (const auto Domain : {ExecutionDomain::Worker, ExecutionDomain::IO, ExecutionDomain::Simulation}) {
			ExecutionDomainScope Scope(Domain);
			Check(!Access::VerifyClientReplicaIdentities(Replica, Observed, *Identities),
				"forward cut rejects non-Main calls before reading replica state");
		}
		auto RejectIdentity = [&](auto &&Change, const char *Reason) {
			auto Wrong = *Identities; Change(Wrong);
			Check(!Access::VerifyClientReplicaIdentities(Replica, Observed, Wrong), Reason);
		};
		RejectIdentity([](auto &Ids) { std::swap(Ids[0].Source, Ids[1].Source); },
			"same-Name aliases cannot swap their authoritative source witnesses");
		RejectIdentity([](auto &Ids) { Ids[0].Source = Ids[1].Source; }, "duplicate source witness fails the cut");
		RejectIdentity([](auto &Ids) { Ids[0].Local = Ids[1].Local; }, "duplicate local witness fails the cut");
		RejectIdentity([](auto &Ids) { ++Ids[0].Source.Generation; }, "wrong full source generation fails the cut");
		RejectIdentity([](auto &Ids) { ++Ids[0].Local.Generation; }, "wrong full local generation fails the cut");
		RejectIdentity([](auto &Ids) { Ids[0].Epoch = ReplicationEpoch(12); }, "stale or forecast replica epoch fails the cut");
		RejectIdentity([](auto &Ids) { Ids[0].Source = {}; }, "missing source identity fails the cut");
		const std::array Duplicate{FirstLocal, FirstLocal};
		const std::array<std::shared_ptr<Instance>, 1> Null{nullptr};
		const std::array<std::shared_ptr<Instance>, 1> Foreign{First};
		std::array<std::shared_ptr<Instance>, 33> Oversized{};
		Check(!Access::ReadClientReplicaIdentities(Replica, Duplicate) && !Access::ReadClientReplicaIdentities(Replica, Null) &&
			!Access::ReadClientReplicaIdentities(Replica, Foreign) && !Access::ReadClientReplicaIdentities(Replica, Oversized) &&
			!Access::ReadClientReplicaIdentities(Replica, {}),
			"duplicate/ambiguous observations, null, foreign scope and empty/oversized batches fail closed");
		Check(!Access::VerifyClientReplicaIdentities(Replica, Duplicate, *Identities) &&
			!Access::VerifyClientReplicaIdentities(Replica, Null, std::span(*Identities).first(1)) &&
			!Access::VerifyClientReplicaIdentities(Replica, Foreign, std::span(*Identities).first(1)) &&
			!Access::VerifyClientReplicaIdentities(Replica, Oversized, *Identities) &&
			!Access::VerifyClientReplicaIdentities(Replica, {}, {}) &&
			!Access::VerifyClientReplicaIdentities(Replica, Observed, std::span(*Identities).first(1)),
			"forward cut rejects duplicate pointers, null/foreign targets and missing or excessive bindings");
		ReplicationFrame Remove{ReplicationProtocolVersion, ReplicationMessageKind::Incremental, ReplicationEpoch(11),
			ReliableReplicationSequence(2), {}, {{ReplicationEpoch(11), UnpublishReplication{FirstSource}}}};
		Check(Replica.ApplyFrame(Remove).Succeeded() && !Replica.Resolve(FirstSource) &&
			!Replica.GetSourceObject(*FirstLocal) &&
			!Access::ReadClientReplicaIdentities(Replica, std::array{FirstLocal}),
			"unpublished source cannot retain an observation through its stale local replica pointer");
		Check(!Access::VerifyClientReplicaIdentities(Replica, Observed, *Identities),
			"servicing that unpublishes a previously discovered replica invalidates the final cohort cut");
		// A complete subsequent epoch reuses the same wire slot with a new
		// generation. It constructs a new live object and cannot bind the old one.
		const ObjectId ReusedSource{FirstSource.Slot, static_cast<std::uint32_t>(FirstSource.Generation + 1)};
		// Coordinator baselines retain immutable PreparedPublish templates.
		// ApplyFrame normalizes them through this actual wire codec; mutate the
		// resulting Publish representation rather than a template or absent arm.
		const auto EncodedBaseline = EncodeReplicationFrame(*Baseline.Frame);
		Check(EncodedBaseline.has_value(), "identity fixture encodes its actual prepared baseline");
		if (!EncodedBaseline) return;
		const auto DecodedBaseline = DecodeReplicationFrame(*EncodedBaseline);
		Check(DecodedBaseline.has_value(), "identity fixture decodes the actual source-ID wire representation");
		if (!DecodedBaseline) return;
		auto Reused = *DecodedBaseline;
		Reused.Epoch = ReplicationEpoch(12);
		bool ReusedPublication = false;
		for (auto &Operation : Reused.Operations) {
			Operation.Epoch = Reused.Epoch;
			if (auto *Publish = std::get_if<PublishReplication>(&Operation.Intent); Publish && Publish->Object == FirstSource) {
				Publish->Object = ReusedSource; ReusedPublication = true;
			}
		}
		Check(ReusedPublication, "reused-generation fixture changes the actual baseline source identity");
		Check(Replica.ApplyFrame(Reused).Succeeded() && !Replica.Resolve(FirstSource),
			"fresh epoch accepts only the full reused source generation");
		const auto ReusedLocal = Replica.Resolve(ReusedSource);
		Check(ReusedLocal && Replica.GetSourceObject(*ReusedLocal) == ReusedSource &&
			!Replica.GetSourceObject(*FirstLocal) && !Replica.GetSourceObject(*SecondLocal),
			"only the new replica lifetime maps to a wire source after epoch replacement");
		const auto ReusedIdentity = ReusedLocal ? Access::ReadClientReplicaIdentities(Replica, std::array{ReusedLocal}) : std::nullopt;
		Check(ReusedIdentity && (*ReusedIdentity)[0].Source == ReusedSource &&
			(*ReusedIdentity)[0].Local == ReusedLocal->GetObjectId() && (*ReusedIdentity)[0].Epoch == ReplicationEpoch(12) &&
			!Access::ReadClientReplicaIdentities(Replica, std::array{FirstLocal}) &&
			!Access::ReadClientReplicaIdentities(Replica, std::array{SecondLocal}),
			"epoch replacement invalidates every old replica binding even while a test retains its old Instance");
		Check(!Access::VerifyClientReplicaIdentities(Replica, Observed, *Identities) && ReusedIdentity &&
			Access::VerifyClientReplicaIdentities(Replica, std::array{ReusedLocal}, *ReusedIdentity),
			"fresh epoch and source generation validate only the new live replica at the final cut");
		if (ReusedLocal) {
			ReusedLocal->Destroy();
			Check(!Replica.GetSourceObject(*ReusedLocal), "destroyed local replica loses its outgoing wire identity");
			Check(!Access::ReadClientReplicaIdentities(Replica, std::array{ReusedLocal}),
				"destroyed local target cannot certify a source binding");
			Check(!ReusedIdentity || !Access::VerifyClientReplicaIdentities(Replica, std::array{ReusedLocal}, *ReusedIdentity),
				"destroyed target invalidates a previously captured forward witness");
		}
		Replica.Reset();
		Check(!Replica.GetSourceObject(*FirstLocal), "reset replica rejects retained pointers");
		Check(!Replica.GetEpoch().IsValid() && !Access::ReadClientReplicaIdentities(Replica, Observed),
			"reset replica owns no epoch or valid historical source/local witness");
		Check(!Access::VerifyClientReplicaIdentities(Replica, Observed, *Identities),
			"reset invalidates every immutable-cut epoch and generation witness");
	}

	void TestRepeatedReplicaPropertyPreflight() {
		auto World = std::make_shared<DataModel>();
		auto PartValue = std::make_shared<Part>();
		PartValue->SetCFrame(CFrame(glm::vec3(5, 6, 7)));
		PartValue->SetParent(World);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		auto Baseline = Coordinator.AddPeer({702, 1}, ReplicationEpoch(1));
		Check(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(),
			"repeated-property regression establishes a fully validated baseline");
		auto ReplicaPart = std::dynamic_pointer_cast<Part>(Replica.Resolve(PartValue->GetObjectId()));
		if (!ReplicaPart) return;
		const auto Root = Replica.GetReplicaRoot();
		const auto LoadedBefore = Replica.GetMetrics().ValidationLoad.ConstructionNanoseconds;
		const auto Expected = CaptureSnapshotObject(PartValue).Properties.at("CFrame");
		ReplicaPart->SetCFrame(CFrame(glm::vec3(40, 50, 60)));
		ReplicationFrame Repeated{
			ReplicationProtocolVersion, ReplicationMessageKind::Incremental, ReplicationEpoch(1),
			ReliableReplicationSequence(2), {},
			{{ReplicationEpoch(1), PropertyReplicationUpdate{PartValue->GetObjectId(), "CFrame", Expected}}}};
		auto Bytes = EncodeReplicationFrame(Repeated);
		Check(Bytes && Replica.ApplyBytes(*Bytes).Succeeded() &&
			Replica.GetReplicaRoot() == Root && Replica.Resolve(PartValue->GetObjectId()) == ReplicaPart &&
			ReplicaPart->GetCFrame().FuzzyEq(PartValue->GetCFrame()) &&
			Replica.GetMetrics().ValidationLoad.ConstructionNanoseconds == LoadedBefore,
			"identical semantic values reuse preflight but still correct live replica state without replacing identity");
		Check(Replica.ApplyFrame(Repeated).Status == ReplicaApplyStatus::StaleSequence,
			"repeated property fast path cannot bypass reliable sequence validation");
		auto Invalid = Repeated;
		Invalid.Sequence = ReliableReplicationSequence(3);
		Invalid.Operations.push_back({ReplicationEpoch(1),
			PropertyReplicationUpdate{PartValue->GetObjectId(), "CFrame", std::string("wrong-native-type")}});
		Check(Replica.ApplyFrame(Invalid).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetReplicaRoot() == Root && ReplicaPart->GetCFrame().FuzzyEq(PartValue->GetCFrame()) &&
			Replica.GetNextSequence() == ReliableReplicationSequence(3),
			"a repeated prefix cannot mask an invalid changed property or advance the sequence");
		auto Changed = Repeated;
		Changed.Sequence = ReliableReplicationSequence(3);
		PartValue->SetCFrame(CFrame(glm::vec3(8, 9, 10)));
		std::get<PropertyReplicationUpdate>(Changed.Operations.front().Intent).Value =
			CaptureSnapshotObject(PartValue).Properties.at("CFrame");
		Check(Replica.ApplyFrame(Changed).Succeeded() && ReplicaPart->GetCFrame().FuzzyEq(PartValue->GetCFrame()) &&
			Replica.GetMetrics().ValidationLoad.ConstructionNanoseconds > LoadedBefore,
			"changed property values require fresh full native preflight");
		// Equal floating-point values can still require a new rollback image.
		Changed.Sequence = Replica.GetNextSequence();
		auto &Value = std::get<PropertyReplicationUpdate>(Changed.Operations.front().Intent).Value;
		auto &Components = std::get<WireCFrame>(Value).Components;
		const auto Zero = std::ranges::find(Components, 0.0f);
		if (Zero == Components.end()) throw std::runtime_error("translation must contain a zero rotation component");
		*Zero = -*Zero;
		runtime_detail::WorkSample SignedZero{};
		{
			runtime_detail::WorkCapture Capture(&SignedZero);
			Check(Replica.ApplyFrame(Changed).Succeeded(), "signed-zero change is a valid native assignment");
		}
		Check(SignedZero.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientPreflightIdentities)] ==
			Baseline.Frame->Operations.size(), "signed-zero representation changes cannot reuse the old rollback image");
		Replica.Reset();
		Check(Replica.ApplyFrame(Repeated).Status == ReplicaApplyStatus::StaleEpoch && !Replica.GetReplicaRoot(),
			"validation reuse cannot survive replica reset");
		World->Destroy();
	}

	void TestChangedReplicaPreflight() {
		auto World = std::make_shared<DataModel>();
		auto A = std::make_shared<Part>();
		auto B = std::make_shared<Part>();
		A->SetName("First");
		B->SetName("Second");
		A->SetParent(World);
		for (int Index = 0; Index < 32; ++Index) std::make_shared<Folder>()->SetParent(World);
		B->SetParent(World);
		const auto First = A->GetObjectId(), Second = B->GetObjectId();
		const auto Epoch = ReplicationEpoch(13);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		const auto Baseline = Coordinator.AddPeer({705, 1}, Epoch);
		if (!Baseline.Succeeded() || !Replica.ApplyFrame(*Baseline.Frame).Succeeded()) {
			Check(false, "changed properties require a validated replica");
			return;
		}
		const auto Root = Replica.GetReplicaRoot();
		const auto Left = std::dynamic_pointer_cast<Part>(Replica.Resolve(First));
		const auto Right = std::dynamic_pointer_cast<Part>(Replica.Resolve(Second));
		if (!Root || !Left || !Right) throw std::runtime_error("Missing preflight targets");
		const auto Frame = [&](std::initializer_list<PropertyReplicationUpdate> Updates) {
			ReplicationFrame Result{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
				Epoch, Replica.GetNextSequence()};
			for (const auto &Update : Updates) Result.Operations.push_back({Epoch, Update});
			return Result;
		};
		std::string Events;
		const auto NameSignal = Right->GetPropertyChangedSignal("Name")->Connect(
			[&](std::monostate) { Events += 'N'; });
		const auto ValueSignal = Left->GetPropertyChangedSignal("Transparency")->Connect(
			[&](std::monostate) { Events += 'T'; });
		const auto FirstSequence = Replica.GetNextSequence();
		const auto Invalid = Frame({{Second, "Name", std::string("Denied")}, {First, "Transparency", WireFloat{2.0f}}});
		Check(Replica.ApplyFrame(Invalid).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == FirstSequence && Replica.GetReplicaRoot() == Root &&
			Replica.Resolve(First) == Left && Replica.Resolve(Second) == Right &&
			Right->GetName() == "Second" && Left->GetTransparency() == 0.0f && Events.empty(),
			"a native range rejection preserves both untouched identities and the valid prefix");

		const auto Batch = Frame({{Second, "Name", std::string("Intermediate")},
			{First, "Transparency", WireFloat{0.25f}}, {Second, "Name", std::string("Committed")}});
		const auto Bytes = EncodeReplicationFrame(Batch);
		runtime_detail::WorkSample Work{};
		{
			runtime_detail::WorkCapture Capture(&Work);
			Check(Bytes && Replica.ApplyBytes(*Bytes).Succeeded(), "valid retry can update a target twice");
		}
		Check(Work.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientCopiedIdentities)] == 2,
			"an ordered batch copies only the two distinct native property maps");
		Check(Work.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientPreflightIdentities)] ==
			Baseline.Frame->Operations.size() && Events == "NTN" && Replica.Resolve(First) == Left &&
			Replica.Resolve(Second) == Right && Right->GetName() == "Committed" && Left->GetTransparency() == 0.25f,
			"changed values preflight every identity and live setters keep wire order");
		const auto Next = Replica.GetNextSequence();
		Events.clear();
		// The final value is valid at preflight. An invalid intermediate
		// operation still reaches the live setter in its original position.
		const auto Abort = Frame({{Second, "Name", std::string("Never published")},
			{First, "Transparency", std::string("wrong type")}, {First, "Transparency", WireFloat{0.75f}}});
		const auto Result = Replica.ApplyFrame(Abort);
		const auto Restored = std::dynamic_pointer_cast<Part>(Replica.Resolve(First));
		const auto Other = Replica.Resolve(Second);
		Check(Result.Status == ReplicaApplyStatus::SemanticRejection && Result.AppliedOperations == 0 &&
			Replica.GetNextSequence() == Next && Events.empty() && Restored && Other &&
			Restored->GetTransparency() == 0.25f && Other->GetName() == "Committed" &&
			Replica.GetSourceObject(*Restored) == First && Replica.GetSourceObject(*Other) == Second,
			"late failure restores the last accepted maps, cancels queued notifications and leaves a retry");
		NameSignal->Disconnect();
		ValueSignal->Disconnect();
		Check(Replica.ApplyFrame(Frame({{First, "Transparency", WireFloat{0.75f}}})).Succeeded() &&
			Restored && Restored->GetTransparency() == 0.75f && Replica.Resolve(Second) == Other,
			"rollback preserves the next valid update and unrelated bindings");

		// A synchronous observer can replace the receiver with the same
		// epoch, sequence and layout. Its new local identities must win.
		Replica.Reset();
		const bool Ready = Replica.ApplyFrame(*Baseline.Frame).Succeeded();
		const auto Previous = Replica.Resolve(Second);
		if (!Ready || !Previous) throw std::runtime_error("Missing replacement target");
		const auto OriginalSequence = Replica.GetNextSequence();
		bool Replaced = false;
		const auto Replace = Previous->GetPropertyChangedSignal("Name")->Once([&](std::monostate) {
			Replica.Reset();
			Replaced = Replica.ApplyFrame(*Baseline.Frame).Succeeded();
		});
		const auto Superseded = Replica.ApplyFrame(Frame({{Second, "Name", std::string("Superseded")}}));
		Replace->Disconnect();
		const auto Current = Replica.Resolve(Second);
		Check(Replaced && Current && Current != Previous && Current->GetName() == "Second" &&
			Superseded.Status == ReplicaApplyStatus::SemanticRejection && Superseded.AppliedOperations == 0 &&
			Replica.GetNextSequence() == OriginalSequence && Replica.GetSourceObject(*Current) == Second,
			"an obsolete outer frame cannot commit offsets or advance the replacement stream");
		Check(Replica.ApplyFrame(Frame({{Second, "Name", std::string("Next")}})).Succeeded() &&
			Current && Replica.Resolve(Second) == Current && Current->GetName() == "Next",
			"the replacement receiver accepts its own next property exactly once");

		// A nested write to the same live stream cannot consume the sequence
		// twice or leave a value that a later rollback silently erases.
		if (!Current) throw std::runtime_error("Missing replacement receiver");
		const auto Entering = Replica.GetNextSequence();
		std::optional<ReplicaApplyResult> Nested;
		const auto Inner = Current->GetPropertyChangedSignal("Name")->Once([&](std::monostate) {
			Nested = Replica.ApplyFrame(Frame({{First, "Transparency", WireFloat{0.5f}}}));
		});
		const auto Outer = Replica.ApplyFrame(Frame({{Second, "Name", std::string("Outer")}}));
		Inner->Disconnect();
		const auto Live = std::dynamic_pointer_cast<Part>(Replica.Resolve(First));
		Check(Nested && Nested->Status == ReplicaApplyStatus::SemanticRejection && !Nested->AppliedOperations &&
			Outer.Succeeded() && Current->GetName() == "Outer" && Live && Live->GetTransparency() == 0.0f &&
			Replica.GetNextSequence() == Entering.TryNext(),
			"only the outer incremental may consume the in-flight sequence");
		const auto Fail = Replica.ApplyFrame(Frame({{First, "Transparency", std::string("wrong type")},
			{First, "Transparency", WireFloat{0.25f}}}));
		const auto AfterFailure = std::dynamic_pointer_cast<Part>(Replica.Resolve(First));
		const auto Surviving = Replica.Resolve(Second);
		Check(!Fail.Succeeded() && AfterFailure && AfterFailure->GetTransparency() == 0.0f &&
			Surviving && Surviving->GetName() == "Outer" && Replica.GetNextSequence() == Entering.TryNext(),
			"late recovery agrees with the values accepted during synchronous dispatch");

		// The deferred surface delivers signals after the outer transaction.
		// It must allow the following sequence against the same root.
		if (!Surviving || !AfterFailure) throw std::runtime_error("Missing recovered observer targets");
		Nested.reset();
		const auto Deferred = Surviving->GetPropertyChangedSignal("Name")->Once([&](std::monostate) {
			Nested = Replica.ApplyFrame(Frame({{First, "Transparency", WireFloat{0.5f}}}));
		});
		const auto Delivered = Replica.ApplyFrameWithDeferredSignals(
			Frame({{Second, "Name", std::string("Deferred")}}), {}
		);
		Deferred->Disconnect();
		Check(Delivered.Succeeded() && Nested && Nested->Succeeded() && AfterFailure->GetTransparency() == 0.5f &&
			Replica.Resolve(Second) == Surviving && Surviving->GetName() == "Deferred",
			"committed observers may apply the following frame without an in-flight rejection");
		Replica.Reset();
		World->Destroy();
	}

	void TestReplicaAttributeRecovery() {
		auto World = std::make_shared<DataModel>();
		auto Source = std::make_shared<Part>();
		Source->SetParent(World);
		const auto Id = Source->GetObjectId();
		const auto Epoch = ReplicationEpoch(14);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		const auto Baseline = Coordinator.AddPeer({706, 1}, Epoch);
		if (!Baseline.Succeeded() || !Replica.ApplyFrame(*Baseline.Frame).Succeeded())
			throw std::runtime_error("Missing attribute recovery baseline");
		const auto Frame = [&](int Score) {
			ReplicationFrame Result{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
				Epoch, Replica.GetNextSequence()};
			Result.Operations.push_back({Epoch, AttributeReplicationUpdate{Id, "Score", WireValue(Score)}});
			return Result;
		};
		const auto First = Replica.Resolve(Id);
		if (!First) throw std::runtime_error("Missing attribute recovery target");
		const auto Sequence = Replica.GetNextSequence();
		int Calls = 0;
		const auto Canceled = First->GetAttributeSignal("Score")->Connect([&](std::monostate) { ++Calls; });
		// Preflight sees a valid final value. Live application must cancel the
		// queued attribute signal when the intermediate property write fails.
		const auto Retry = Frame(7);
		auto Bad = Retry;
		Bad.Operations.push_back({Epoch, PropertyReplicationUpdate{Id, "Transparency", std::string("invalid")}});
		Bad.Operations.push_back({Epoch, PropertyReplicationUpdate{Id, "Transparency", WireFloat{0.25f}}});
		runtime_detail::WorkSample Work{};
		ReplicaApplyResult Failed;
		{
			runtime_detail::WorkCapture Capture(&Work);
			Failed = Replica.ApplyFrame(Bad);
		}
		Canceled->Disconnect();
		const auto Restored = std::dynamic_pointer_cast<Part>(Replica.Resolve(Id));
		if (!Restored) throw std::runtime_error("Missing restored attribute target");
		Check(Failed.Status == ReplicaApplyStatus::SemanticRejection && !Failed.AppliedOperations &&
			Work[static_cast<std::size_t>(runtime_detail::WorkPhase::ReplicaLiveOperations)].Calls &&
			!Calls && !Restored->GetAttributeValue("Score") && Restored->GetTransparency() == 0.f &&
			Replica.GetSourceObject(*Restored) == Id && Replica.GetNextSequence() == Sequence,
			"mixed rollback preserves the accepted attributes and cancels provisional delivery");

		std::optional<ReplicaApplyResult> Nested;
		const auto Synchronous = Restored->GetAttributeSignal("Score")->Once([&](std::monostate) {
			++Calls;
			Nested = Replica.ApplyFrame(Frame(8));
		});
		const auto Accepted = Replica.ApplyFrame(Retry);
		Synchronous->Disconnect();
		Check(Accepted.Succeeded() && Calls == 1 && Nested && Nested->Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == Sequence.TryNext() && Restored->GetAttributeValue("Score") == WireValue(7),
			"attribute retry fires once without reusing its in-flight sequence");

		Nested.reset();
		const auto BeforeDeferred = Replica.GetNextSequence();
		const auto Deferred = Restored->GetAttributeSignal("Score")->Once([&](std::monostate) {
			++Calls;
			Nested = Replica.ApplyFrame(Frame(9));
		});
		const auto Delivered = Replica.ApplyFrameWithDeferredSignals(Frame(8), {});
		Deferred->Disconnect();
		Check(Delivered.Succeeded() && Calls == 2 && Nested && Nested->Succeeded() &&
			BeforeDeferred.TryNext() && Replica.GetNextSequence() == BeforeDeferred.TryNext()->TryNext() &&
			Replica.Resolve(Id) == Restored && Restored->GetAttributeValue("Score") == WireValue(9),
			"an attribute observer after commit can apply the next frame on the same receiver");

		const AttributeReplicationUpdate Remove{Id, "Score", std::nullopt};
		auto Mixed = Frame(10);
		Mixed.Operations.push_back({Epoch, PropertyReplicationUpdate{Id, "Transparency", WireFloat{0.5f}}});
		Mixed.Operations.push_back({Epoch, Remove});
		const auto Unchanged = Replica.GetNextSequence();
		auto Duplicate = Mixed;
		Duplicate.Operations.push_back({Epoch, Remove});
		std::string Order;
		const auto TestScore = Restored->GetAttributeSignal("Score")->Connect([&](std::monostate) { Order += 'A'; });
		const auto TestValue = Restored->GetPropertyChangedSignal("Transparency")->Connect(
			[&](std::monostate) { Order += 'P'; });
		Check(Replica.ApplyFrame(Duplicate).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == Unchanged && Order.empty() && Replica.Resolve(Id) == Restored &&
			Restored->GetAttributeValue("Score") == WireValue(9) && Restored->GetTransparency() == 0.f,
			"a repeated removal rejects the entire candidate before live mutation");
		const auto MixedBytes = EncodeReplicationFrame(Mixed);
		runtime_detail::WorkSample Staged{};
		{
			runtime_detail::WorkCapture Capture(&Staged);
			Check(MixedBytes && Replica.ApplyBytes(*MixedBytes).Succeeded(), "the corrected mixed frame applies");
		}
		TestScore->Disconnect();
		TestValue->Disconnect();
		Check(Staged.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientCopiedIdentities)] == 1 &&
			Staged.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientPreflightIdentities)] ==
				Baseline.Frame->Operations.size() &&
			!Restored->GetAttributeValue("Score") && Restored->GetTransparency() == 0.5f && Order == "APA",
			"both maps share one edited identity, full preflight and ordered live delivery");
		auto Missing = Frame(11);
		Missing.Operations.front().Intent = Remove;
		Check(Replica.ApplyFrame(Missing).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.Resolve(Id) == Restored, "a committed empty map replaces its nonempty predecessor");
		const auto Late = Replica.GetNextSequence();
		auto Interrupted = Frame(12);
		Interrupted.Operations.push_back({Epoch, PropertyReplicationUpdate{Id, "Transparency", WireFloat{2.f}}});
		Interrupted.Operations.push_back({Epoch, PropertyReplicationUpdate{Id, "Transparency", WireFloat{0.75f}}});
		const auto InterruptedResult = Replica.ApplyFrame(Interrupted);
		const auto Recovered = std::dynamic_pointer_cast<Part>(Replica.Resolve(Id));
		Check(InterruptedResult.Status == ReplicaApplyStatus::SemanticRejection && Replica.GetNextSequence() == Late &&
			Recovered && !Recovered->GetAttributeValue("Score") && Recovered->GetTransparency() == 0.5f,
			"late rejection restores both maps from the last committed mixed frame");
		Replica.Reset();
		World->Destroy();
	}

	void TestReplicaAttributePreflight() {
		auto World = std::make_shared<DataModel>();
		auto Body = std::make_shared<Part>();
		auto Owner = std::make_shared<Folder>();
		auto Event = std::make_shared<RemoteEvent>();
		auto Other = std::make_shared<RemoteFunction>();
		Body->SetParent(World);
		Owner->SetParent(World);
		Event->SetParent(Owner);
		Other->SetParent(World);
		const auto Epoch = ReplicationEpoch(16);
		ReplicationCoordinator Coordinator(World);
		const auto Baseline = Coordinator.AddPeer({708, 1}, Epoch);
		ReplicaApplier Replica, Reference;
		if (!Baseline.Succeeded() || !Replica.ApplyFrame(*Baseline.Frame).Succeeded() ||
			!Reference.ApplyFrame(*Baseline.Frame).Succeeded())
			throw std::runtime_error("Missing Attribute preflight baseline");
		const auto A = Body->GetObjectId(), B = Owner->GetObjectId(), C = Event->GetObjectId(), D = Other->GetObjectId();
		const auto Original = Replica.Resolve(A);
		if (!Original || !Replica.Resolve(B) || !Replica.Resolve(C) || !Replica.Resolve(D))
			throw std::runtime_error("Missing Attribute projection targets");
		const auto Key = ScriptSecurityContext::CoreTrusted();
		const auto Frame = [&] {
			return ReplicationFrame{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
				Epoch, Replica.GetNextSequence()};
		};
		const auto Add = [&](ReplicationFrame &F, ObjectId Id, std::string Name, std::optional<WireValue> Value) {
			F.Operations.push_back({Epoch, AttributeReplicationUpdate{Id, std::move(Name), std::move(Value)}});
		};
		// An equal native property mixed into the reference forces the ordinary
		// full projection. Compare the observable maps and stream position.
		const auto Compare = [&](ReplicationFrame F, bool Accept, std::size_t Checked) {
			runtime_detail::WorkSample Work{};
			const auto Bytes = EncodeReplicationFrame(F);
			if (!Bytes) throw std::runtime_error("Attribute frame was not locally valid");
			ReplicaApplyResult Actual;
			{
				runtime_detail::WorkCapture Capture(&Work);
				Actual = Replica.ApplyBytes(*Bytes);
			}
			F.Operations.push_back({Epoch, PropertyReplicationUpdate{A, "Transparency", WireFloat{0.f}}});
			const auto Expected = Reference.ApplyFrame(F);
			Check(Actual.Succeeded() == Accept && Actual.Status == Expected.Status &&
				Replica.GetNextSequence() == Reference.GetNextSequence(), "Attribute reference status and sequence");
			if (Accept)
				Check(Work.Counters[static_cast<std::size_t>(runtime_detail::WorkCounter::ClientPreflightIdentities)] ==
					Checked, "only eligible native Attribute maps use independent preflight");
			for (const auto Id : {A, B, C, D}) {
				auto First = Replica.Resolve(Id), Second = Reference.Resolve(Id);
				Check(First && Second && First->GetAttributeValues(Key) == Second->GetAttributeValues(Key),
					"independent and complete Attribute projection agree");
			}
			Check(Replica.Resolve(A) == Original, "rejection before commit and accepted edits retain live identity");
		};
		std::string Order;
		auto HeardA = Original->GetAttributeSignal("Value")->Connect([&](std::monostate) { Order += 'A'; });
		auto HeardB = Replica.Resolve(B)->GetAttributeSignal("Value")->Connect([&](std::monostate) { Order += 'B'; });
		auto First = Frame();
		Add(First, A, "Value", WireValue(1));
		Add(First, B, "Value", WireValue(2));
		Add(First, C, "Value", WireValue(3));
		Add(First, A, "Value", WireValue(4));
		Compare(First, true, 3);
		Check(Order == "ABA", "independent preflight preserves interleaved notifications");
		const auto Position = Replica.GetNextSequence();
		auto Overflow = Frame();
		Add(Overflow, A, "Value", WireValue(6));
		for (std::size_t I = 0; I < MaximumAttributesPerInstance; ++I)
			Add(Overflow, B, "N" + std::to_string(I), WireValue(static_cast<int>(I)));
		Compare(Overflow, false, 0);
		auto TooManyBytes = Frame();
		Add(TooManyBytes, A, "Value", WireValue(5));
		for (int I = 0; I < 5; ++I)
			Add(TooManyBytes, C, "S" + std::to_string(I), WireValue(std::string(3900, 'x')));
		Compare(TooManyBytes, false, 0);
		Check(Order == "ABA" && Replica.GetNextSequence() == Position &&
			Original->GetAttributeValue("Value") == WireValue(4), "invalid final maps do not expose a live prefix");
		// A fresh validation target and a full projection must agree exactly at
		// the limits, including the encoded payload and names charged per key.
		const auto EmptyBytes = ValidateAttributeValue(WireValue(std::string{}));
		const auto Length = MaximumAttributeBytesPerInstance / 4 - 1 - EmptyBytes;
		auto AtLimit = Frame();
		Add(AtLimit, B, "Value", std::nullopt);
		for (const auto Letter : std::string("ABCD"))
			Add(AtLimit, B, std::string(1, Letter), WireValue(std::string(Length, 'x')));
		Compare(AtLimit, true, 1);
		Check(ValidateAttributeCollection(Replica.Resolve(B)->GetAttributeValues(Key)) == MaximumAttributeBytesPerInstance,
			"independent Attribute preflight accepts the last available byte");
		auto OneMore = Frame();
		Add(OneMore, B, "D", WireValue(std::string(Length + 1, 'x')));
		Compare(OneMore, false, 0);
		auto Empty = Frame();
		for (const auto Letter : std::string("ABCD")) Add(Empty, B, std::string(1, Letter), std::nullopt);
		Compare(Empty, true, 1);
		const std::array<WireValue, 11> Kinds{
			true, 42, 2.5, WireFloat{1.5f}, std::string("escaped\n\t\""), WireVector2{1, 2}, WireVector3{1, 2, 3},
			WireColor3{0, .5f, 1}, WireUDim{.5f, -1}, WireUDim2{{0, 4}, {1, -5}},
			WireCFrame{{1, 2, 3, 1, 0, 0, 0, 1, 0, 0, 0, 1}}
		};
		auto AtCount = Frame(), Clear = Frame();
		for (std::size_t I = 0; I < MaximumAttributesPerInstance; ++I) {
			auto Name = I ? "K" + std::to_string(I) : std::string(MaximumAttributeNameBytes, 'X');
			Add(AtCount, B, Name, Kinds[I % Kinds.size()]);
			Add(Clear, B, Name, std::nullopt);
		}
		Compare(AtCount, true, 1);
		Clear.Sequence = Replica.GetNextSequence();
		Compare(Clear, true, 1);
		Check(Order == "ABAB" && Replica.Resolve(B)->GetAttributeValues(Key).empty(),
			"boundary edits expose one live Value removal and clear every supported kind");
		// The incremental sequence below removes Value before replacing it.
		// A clear leaves no such key, so verify that rejection separately and
		// restore the original precondition in both projections.
		auto Absent = Frame();
		Add(Absent, B, "Value", std::nullopt);
		Compare(Absent, false, 0);
		auto Restore = Frame();
		Add(Restore, B, "Value", WireValue(2));
		Compare(Restore, true, 1);
		Check(Order == "ABABB" && Replica.Resolve(B)->GetAttributeValue("Value") == WireValue(2),
			"recreating the missing key delivers only the successful notification");
		for (int I = 0; I < 32; ++I) {
			auto Increment = Frame();
			Add(Increment, A, "Value", WireValue(I));
			Add(Increment, B, "Value", std::nullopt);
			Add(Increment, B, "Value", WireValue(I + 1));
			Add(Increment, C, "K" + std::to_string(I), WireValue(I + 2));
			Compare(Increment, true, 3);
		}
		auto Full = Frame();
		Add(Full, A, "Value", WireValue(73));
		Add(Full, D, "Value", WireValue(74));
		Compare(Full, true, Baseline.Frame->Operations.size());
		HeardA->Disconnect();
		HeardB->Disconnect();
		auto Intermediate = Frame();
		Add(Intermediate, A, "Value", WireValue(75));
		for (int I = 0; I < 5; ++I)
			Add(Intermediate, B, "S" + std::to_string(I), WireValue(std::string(3900, 'y')));
		Add(Intermediate, B, "S4", std::nullopt);
		const auto Prior = Replica.GetNextSequence();
		Check(Replica.ApplyFrame(Intermediate).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == Prior && Replica.Resolve(A) && Replica.Resolve(B) && Replica.Resolve(A) != Original &&
			Replica.Resolve(A)->GetAttributeValue("Value") == WireValue(73) &&
			!Replica.Resolve(B)->GetAttributeValue("S0"),
			"temporary Attribute overflow in a valid final map still rejects and restores the committed snapshot");
		auto Retry = Frame();
		Add(Retry, A, "Value", WireValue(76));
		Check(Replica.ApplyFrame(Retry).Succeeded() && Replica.Resolve(A)->GetAttributeValue("Value") == WireValue(76),
			"Attribute preflight follows the committed state after recovery");

		// Live objects can be detached or locally edited. Only the committed
		// snapshot proves which keys exist and what rollback must restore.
		auto Detached = Replica.Resolve(A);
		if (!Detached || Detached->ApplyAttributeMutation("Local", WireValue(8), Key) != MutationStatus::Success)
			throw std::runtime_error("Missing local Attribute fixture");
		Detached->SetParent(std::nullopt);
		auto RemoveLocal = Frame();
		Add(RemoveLocal, A, "Local", std::nullopt);
		const auto Sequence = Replica.GetNextSequence();
		Check(Replica.ApplyFrame(RemoveLocal).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == Sequence && Detached->GetAttributeValue("Local") == WireValue(8),
			"a local key cannot justify a removal from committed state");
		auto Update = Frame();
		Add(Update, A, "Value", WireValue(77));
		Check(Replica.ApplyFrame(Update).Succeeded() && Replica.Resolve(A) == Detached && !Detached->GetParent() &&
			Detached->GetAttributeValue("Local") == WireValue(8) && Detached->GetAttributeValue("Value") == WireValue(77),
			"live delivery retains independent local edits");
		for (int I = 0; I < 4; ++I)
			if (Detached->ApplyAttributeMutation("Local" + std::to_string(I), WireValue(std::string(3900, 'x')), Key)
				!= MutationStatus::Success) throw std::runtime_error("Local Attribute population failed");
		auto LocalOverflow = Frame();
		Add(LocalOverflow, B, "Value", WireValue(78));
		Add(LocalOverflow, A, "Network", WireValue(std::string(3900, 'y')));
		const auto Before = Replica.GetNextSequence();
		int Fired = 0;
		auto Pending = Replica.Resolve(B)->GetAttributeSignal("Value")->Connect([&](std::monostate) { ++Fired; });
		const auto Failed = Replica.ApplyFrameWithDeferredSignals(LocalOverflow, {});
		Pending->Disconnect();
		auto Restored = Replica.Resolve(A);
		Check(Failed.Status == ReplicaApplyStatus::SemanticRejection && !Fired && Replica.GetNextSequence() == Before &&
			Restored && Restored != Detached && Restored->GetParent() && !Restored->GetAttributeValue("Local") &&
			Restored->GetAttributeValue("Value") == WireValue(77) && !Restored->GetAttributeValue("Network") &&
			Replica.Resolve(B)->GetAttributeValue("Value") == WireValue(32),
			"a local capacity collision discards deferred signals and restores the authoritative snapshot");
		Check(Replica.ApplyFrame(LocalOverflow).Succeeded() && Replica.Resolve(A) == Restored &&
			Restored->GetAttributeValue("Network") == WireValue(std::string(3900, 'y')),
			"identical retry succeeds against the restored world");

		bool Reloaded = false;
		auto Replace = Restored->GetAttributeSignal("Value")->Once([&](std::monostate) {
			Replica.Reset();
			Reloaded = Replica.ApplyFrame(*Baseline.Frame).Succeeded();
		});
		auto Interrupted = Frame();
		Add(Interrupted, A, "Value", WireValue(79));
		const auto Superseded = Replica.ApplyFrame(Interrupted);
		Replace->Disconnect();
		auto Missing = Frame();
		Add(Missing, A, "Value", std::nullopt);
		Check(Reloaded && Superseded.Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.Resolve(A) && Replica.Resolve(A) != Restored && !Replica.Resolve(A)->GetAttributeValue("Value") &&
			Replica.ApplyFrame(Missing).Status == ReplicaApplyStatus::SemanticRejection,
			"an invalidated outer preflight cannot change a replacement baseline");
		auto Reused = Frame();
		Add(Reused, C, "Value", WireValue(80));
		Check(Replica.ApplyFrame(Reused).Succeeded() && Replica.Resolve(C)->GetAttributeValue("Value") == WireValue(80),
			"a replacement baseline starts its own validated history");
		Replica.Reset();
		Reference.Reset();
		World->Destroy();
	}

	void TestReplicaTransactionLayout() {
		auto World = std::make_shared<DataModel>();
		auto Parent = std::make_shared<Folder>();
		auto Sibling = std::make_shared<Folder>();
		auto Child = std::make_shared<Folder>();
		Parent->SetParent(World);
		Sibling->SetParent(World);
		Child->SetParent(Parent);
		const auto Id = Child->GetObjectId();
		const auto Root = World->GetObjectId();
		const auto Epoch = ReplicationEpoch(12);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		const auto Baseline = Coordinator.AddPeer({704, 1}, Epoch);
		if (!Baseline.Succeeded() || !Replica.ApplyFrame(*Baseline.Frame).Succeeded()) {
			Check(false, "layout transaction establishes its baseline");
			return;
		}
		const auto Original = Replica.Resolve(Id);
		const auto Frame = [&](std::initializer_list<ReplicationIntent> Intents) {
			ReplicationFrame Result{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
				Epoch, Replica.GetNextSequence()};
			for (const auto &Intent : Intents) Result.Operations.push_back({Epoch, Intent});
			return Result;
		};
		const auto Rename = PropertyReplicationUpdate{Id, "Name", std::string("Edited")};
		Check(Original && Replica.ApplyFrame(Frame({Rename})).Succeeded(), "first write establishes semantic value");
		if (!Original) return;
		Original->SetName("Local");
		runtime_detail::WorkSample Sample{};
		const auto Count = [&](runtime_detail::WorkCounter Counter) {
			return Sample.Counters[static_cast<std::size_t>(Counter)];
		};
		{
			runtime_detail::WorkCapture Capture(&Sample);
			Check(Replica.ApplyFrame(Frame({Rename, Rename})).Succeeded(), "repeated native frame succeeds");
		}
		Check(Original->GetName() == "Edited" && !Count(runtime_detail::WorkCounter::ClientCopiedIdentities) &&
			!Count(runtime_detail::WorkCounter::ClientIndexedIdentities) &&
			!Count(runtime_detail::WorkCounter::ClientPreflightIdentities),
			"warm identical writes correct live state without world copy, reindex or reload");
		auto Repeated = Frame({Rename});
		auto Bytes = EncodeReplicationFrame(Repeated);
		if (Bytes) {
			// Property names must be valid UTF-8, even on the repeat path.
			const std::string Name = "Name";
			const auto Found = std::search(Bytes->begin(), Bytes->end(), Name.begin(), Name.end(),
				[](std::byte Byte, char Letter) { return Byte == static_cast<std::byte>(Letter); });
			if (Found == Bytes->end()) throw std::runtime_error("Missing native property name in encoded frame");
			*Found = std::byte{0xff};
			Check(Replica.ApplyBytes(*Bytes).Status == ReplicaApplyStatus::MalformedFrame &&
				Replica.GetNextSequence() == Repeated.Sequence && Replica.Resolve(Id) == Original,
				"malformed property bytes cannot reuse a previously validated value");
		} else Check(false, "repeated native frame encodes");
		const auto Sequence = Replica.GetNextSequence();
		const auto Cycle = Frame({ReparentReplication{Parent->GetObjectId(), Id}, DestroyReplication{Id}});
		Check(Replica.ApplyFrame(Cycle).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.GetNextSequence() == Sequence && Replica.Resolve(Id) == Original,
			"cyclic removal rejects before live commit and cannot walk indefinitely");
		// Model a relationship setter retiring a live replica before its
		// structural Leave. The receiver must still clear the occupied slot.
		const auto Other = Sibling->GetObjectId();
		const auto Retired = Replica.Resolve(Other);
		const auto *Publish = FindPreparedPublish(*Baseline.Frame, Other);
		if (!Retired || !Publish) throw std::runtime_error("Missing prepared sibling for retirement");
		Retired->Destroy();
		Check(Replica.ApplyFrame(Frame({UnpublishReplication{Other}})).Succeeded() &&
			Replica.ApplyFrame(Frame({*Publish})).Succeeded() && Replica.Resolve(Other) &&
			Replica.Resolve(Other) != Retired && !Replica.GetSourceObject(*Retired),
			"an already destroyed replica releases its mapping before same-identity re-entry");
		const auto Batch = Frame({ReparentReplication{Id, Root}, UnpublishReplication{Parent->GetObjectId()},
			DestroyReplication{Sibling->GetObjectId()}, Rename});
		Sample = {};
		{
			runtime_detail::WorkCapture Capture(&Sample);
			Check(Replica.ApplyFrame(Batch).Succeeded(), "reparent preserves the survivor through contiguous removals");
		}
		Check(Count(runtime_detail::WorkCounter::ClientRemovalVisits) == Baseline.Frame->Operations.size() &&
			!Replica.Resolve(Parent->GetObjectId()) && !Replica.Resolve(Sibling->GetObjectId()) &&
			Replica.Resolve(Id) == Original && Original->GetParent().value_or(nullptr) == Replica.GetReplicaRoot(),
			"two distinct removals visit each receiver mapping once");
		auto Stale = Rename;
		++Stale.Object.Generation;
		Check(Replica.ApplyFrame(Frame({Rename, Stale})).Status == ReplicaApplyStatus::SemanticRejection &&
			Replica.ApplyFrame(Frame({Rename})).Succeeded() && Replica.Resolve(Id) == Original,
			"compaction rebuilds lookup by full identity and a stale suffix cannot poison retry");
		Replica.Reset();
		World->Destroy();
	}

	void TestDeferredReplicaObserverFailure() {
		auto World = std::make_shared<DataModel>();
		auto Source = std::make_shared<Part>();
		Source->SetName("Before");
		Source->SetParent(World);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier Replica;
		const ConnectionId Peer{703, 1};
		const auto Baseline = Coordinator.AddPeer(Peer, ReplicationEpoch(1));
		if (!Baseline.Succeeded() || !Replica.ApplyFrame(*Baseline.Frame).Succeeded()) {
			Check(false, "deferred observer regression requires a valid baseline");
			return;
		}
		const auto Original = Replica.Resolve(Source->GetObjectId());
		if (!Original) { Check(false, "baseline contains the observed Part"); return; }
		unsigned Calls = 0;
		const auto BeforePublish = Original->GetPropertyChangedSignal("Name")->Connect([&](std::monostate) { ++Calls; });
		Source->SetName("After");
		auto Child = std::make_shared<Folder>();
		Child->SetParent(World);
		const auto Batch = Coordinator.ProduceIncremental(Peer);
		if (!Batch.Succeeded()) { Check(false, "source emits the mixed update and publication"); return; }
		const auto Rejected = Replica.ApplyFrameWithDeferredSignals(*Batch.Frame,
			[](ObjectId, const std::shared_ptr<Instance> &) { throw std::runtime_error("injected preparation failure"); });
		BeforePublish->Disconnect();
		const auto Current = std::dynamic_pointer_cast<Part>(Replica.Resolve(Source->GetObjectId()));
		Check(Rejected.Status == ReplicaApplyStatus::SemanticRejection && Rejected.AppliedOperations == 0 && Calls == 0 &&
			Replica.GetNextSequence() == Batch.Frame->Sequence && !Replica.Resolve(Child->GetObjectId()) &&
			Current && Current->GetName() == "Before", "failed preparation restores the receiver and cancels queued observers");
		if (!Current || !Replica.GetReplicaRoot()) return;

		const auto Scope = Replica.GetReplicaRoot()->GetObjectId();
		auto &Journal = ChangeJournal::Get();
		const auto Cursor = Journal.CreateCursor(Scope);
		bool SawCommit = false;
		const auto Observer = Current->GetPropertyChangedSignal("Name")->Once([&](std::monostate) {
			++Calls;
			SawCommit = Replica.GetNextSequence() == ReliableReplicationSequence(3) && Current->GetName() == "After" &&
				Replica.Resolve(Child->GetObjectId()) != nullptr;
			Current->SetTransparency(0.5f);
			throw std::monostate{}; // Native observers may also throw outside the standard exception hierarchy.
		});
		const auto FramesBefore = Replica.GetMetrics().FramesApplied;
		const auto Result = Replica.ApplyFrameWithDeferredSignals(*Batch.Frame, {});
		Observer->Disconnect();
		Check(Result.Status == ReplicaApplyStatus::CommittedObserverFailure && Calls == 1 && SawCommit &&
			Result.AppliedOperations == Batch.Frame->Operations.size() && Replica.GetMetrics().FramesApplied == FramesBefore + 1 &&
			Current->GetTransparency() == 0.5f && Journal.Read(Cursor).Records.empty(),
			"a throwing native observer sees the published batch exactly once inside the replica journal guard");
		Check(Replica.ApplyFrameWithDeferredSignals(*Batch.Frame, {}).Status == ReplicaApplyStatus::StaleSequence && Calls == 1,
			"a committed frame cannot be replayed after a local observer fails");
		Current->SetTransparency(0.0f);
		Check(!Journal.Read(Cursor).Records.empty(), "ordinary local writes resume after observer failure");
		Replica.Reset();
		World->Destroy();
	}

	void TestReplicaCharacterTransferWithPendingPossessionRelease() {
		auto World = std::make_shared<DataModel>();
		auto PlayersValue = std::dynamic_pointer_cast<Players>(World->GetService("Players"));
		auto WorkspaceValue = std::dynamic_pointer_cast<Workspace>(World->GetService("Workspace"));
		auto Actor = std::make_shared<KinematicCharacter>();
		Actor->SetParent(WorkspaceValue);
		auto PreviousOwner = PlayersValue->CreateSessionPlayer({"test", "previous"});
		PreviousOwner->SetPossession(Actor);

		const auto ActorId = Actor->GetObjectId();
		const auto PreviousId = PreviousOwner->GetObjectId();
		PeerRelevanceSelection Selection;
		Selection.DesiredObjects = {World->GetObjectId(), PlayersValue->GetObjectId(), WorkspaceValue->GetObjectId(),
			ActorId, PreviousId};
		Selection.RequiredObjects = Selection.DesiredObjects;
		const ConnectionId Peer{704, 1};
		const ReplicationEpoch Epoch(4);
		ReplicationCoordinator Coordinator(World);
		ReplicaApplier SplitReplica, CombinedReplica;
		const auto Baseline = Coordinator.AddPeer(Peer, Epoch, Selection);
		const bool Initialized = Baseline.Succeeded() && SplitReplica.ApplyFrame(*Baseline.Frame).Succeeded() &&
			CombinedReplica.ApplyFrame(*Baseline.Frame).Succeeded();
		Check(Initialized, "Character transfer replicas start from the real coordinator baseline");
		if (!Initialized) return;
		auto SplitPrevious = std::dynamic_pointer_cast<Player>(SplitReplica.Resolve(PreviousId));
		auto SplitActor = SplitReplica.Resolve(ActorId);
		const bool HasPossession = SplitPrevious && SplitActor && SplitPrevious->GetPossessedEntity() == SplitActor;
		Check(HasPossession, "baseline contains the previous owner's materialized soft possession");
		if (!HasPossession) return;

		auto NewOwner = PlayersValue->CreateSessionPlayer({"test", "new"});
		const auto NewId = NewOwner->GetObjectId();
		bool DuplicateServerOwnerRejected = false;
		try {
			NewOwner->SetCharacter(Actor);
		} catch (const std::invalid_argument &) {
			DuplicateServerOwnerRejected = true;
		}
		Check(DuplicateServerOwnerRejected && !NewOwner->GetCharacter() && PreviousOwner->GetPossessedEntity() == Actor,
			"the authoritative model rejects Character assignment while another Player possesses its target");
		PreviousOwner->SetPossession(std::nullopt);
		NewOwner->SetCharacter(Actor);
		Selection.DesiredObjects.push_back(NewId);
	Check(!SplitReplica.Resolve(NewId), "the new Player is absent from the baseline replica");
		const auto IsPreviousPossessionRelease = [&](const ReplicationOperation &Operation) {
			const auto *Update = std::get_if<PropertyReplicationUpdate>(&Operation.Intent);
			return Update && Update->Object == PreviousId && Update->PropertyName == "PossessedEntity" &&
				std::holds_alternative<std::monostate>(Update->Value);
		};
		const auto Enter = Coordinator.UpdateRelevance(Peer, Selection);
	Check(Enter.Succeeded(), "relevance produces the new Player frame");
		if (!Enter.Succeeded()) return;
		const auto Release = Coordinator.ProduceIncremental(Peer);
		Check(Release.Succeeded() && std::ranges::any_of(Release.Frame->Operations, IsPreviousPossessionRelease),
			"the journal separately delivers the previous owner's soft possession release");
		if (!Release.Succeeded()) return;

		const bool Entered = SplitReplica.ApplyFrame(*Enter.Frame).Succeeded();
		auto SplitNew = std::dynamic_pointer_cast<Player>(SplitReplica.Resolve(NewId));
		Check(Entered && SplitNew && SplitNew->GetCharacter().value_or(nullptr) == SplitActor &&
				SplitPrevious->GetPossessedEntity() == SplitActor,
			"new hard ownership materializes before the older soft possession clears across frames");
		if (!Entered) return;
		Check(SplitReplica.ApplyFrame(*Release.Frame).Succeeded() && !SplitPrevious->GetPossessedEntity() &&
				SplitNew && SplitNew->GetCharacter().value_or(nullptr) == SplitActor,
			"the later soft release preserves the new Character relationship and live replica identity");

		auto Combined = *Enter.Frame;
		Combined.Operations.insert(Combined.Operations.end(), Release.Frame->Operations.begin(), Release.Frame->Operations.end());
		const bool AppliedTogether = CombinedReplica.ApplyFrame(Combined).Succeeded();
		auto CombinedPrevious = std::dynamic_pointer_cast<Player>(CombinedReplica.Resolve(PreviousId));
		auto CombinedNew = std::dynamic_pointer_cast<Player>(CombinedReplica.Resolve(NewId));
		Check(AppliedTogether && CombinedPrevious && !CombinedPrevious->GetPossessedEntity() && CombinedNew &&
				CombinedNew->GetCharacter().value_or(nullptr) == CombinedReplica.Resolve(ActorId),
			"the same-frame hard publication and soft clear commit in wire order");

		const auto Root = SplitReplica.GetReplicaRoot();
		const auto NextSequence = SplitReplica.GetNextSequence();
		const ReplicationFrame Duplicate{
			ReplicationProtocolVersion, ReplicationMessageKind::Incremental, Epoch, NextSequence, {},
			{{Epoch, PropertyReplicationUpdate{PreviousId, "Character",
				WireObjectReference{WireObjectId::FromObjectId(ActorId)}}}}};
		Check(SplitReplica.ApplyFrame(Duplicate).Status == ReplicaApplyStatus::SemanticRejection &&
				SplitReplica.GetNextSequence() == NextSequence && SplitReplica.GetReplicaRoot() == Root &&
				!SplitPrevious->GetCharacter() && SplitNew && SplitNew->GetCharacter().value_or(nullptr) == SplitActor,
			"duplicate hard Character ownership still fails preflight before changing the live replica");
		SplitReplica.Reset();
		CombinedReplica.Reset();
		World->Destroy();
	}

	void TestReplicaRenderDirtiness() {
		auto World = std::make_shared<DataModel>();
		ReplicationCoordinator Coordinator(World);
		const ConnectionId Peer{701, 1};
		ReplicaApplier Replica;
		auto Baseline = Coordinator.AddPeer(Peer, ReplicationEpoch(1));
		Check(Baseline.Succeeded() && Replica.ApplyFrame(*Baseline.Frame).Succeeded(),
			"render-dirty regression establishes a replica baseline");
		if (!Replica.GetReplicaRoot()) return;
		auto &Dirty = RenderDirtyAccumulator::Get();
		const auto Scope = Replica.GetReplicaRoot()->GetObjectId();
		const auto Cursor = ChangeJournal::Get().CreateCursor(Scope);
		const auto Consumer = Dirty.CreateConsumer();
		struct ConsumerLifetime {
			RenderDirtyConsumerId Id;
			~ConsumerLifetime() { RenderDirtyAccumulator::Get().ReleaseConsumer(Id); }
		} Lifetime{Consumer};
		Dirty.Acknowledge(Dirty.Capture(Scope, Consumer));
		auto PartValue = std::make_shared<Part>();
		PartValue->SetParent(World);
		auto Publish = Coordinator.ProduceIncremental(Peer);
		Check(Publish.Succeeded() && Replica.ApplyFrame(*Publish.Frame).Succeeded(),
			"live replica publication succeeds with render dirtiness enabled");
		auto ReplicaPart = Replica.Resolve(PartValue->GetObjectId());
		if (!ReplicaPart) return;
		const auto ReplicaId = ReplicaPart->GetObjectId();
		auto Batch = Dirty.Capture(Scope, Consumer);
		Check(std::ranges::any_of(Batch.Records, [&](const auto &Record) {
			return Record.Object == ReplicaId && HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Hierarchy);
		}), "ordinary GRPL publication marks the live replica for render extraction");
		Dirty.Acknowledge(Batch);
		PartValue->SetCFrame(CFrame(glm::vec3(5, 6, 7)));
		auto Update = Coordinator.ProduceIncremental(Peer);
		Check(Update.Succeeded() && Replica.ApplyFrame(*Update.Frame).Succeeded(),
			"replica transform update succeeds");
		Batch = Dirty.Capture(Scope, Consumer);
		Check(std::ranges::any_of(Batch.Records, [&](const auto &Record) {
			return Record.Object == ReplicaId && HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Transform);
		}), "ordinary GRPL transform reaches the live render-dirty scope");
		Dirty.Acknowledge(Batch);
		PartValue->Destroy();
		auto Removal = Coordinator.ProduceIncremental(Peer);
		Check(Removal.Succeeded() && Replica.ApplyFrame(*Removal.Frame).Succeeded(),
			"replica destroy succeeds");
		Batch = Dirty.Capture(Scope, Consumer);
		Check(std::ranges::any_of(Batch.Records, [&](const auto &Record) {
			return Record.Object == ReplicaId && HasRenderUpdateDomain(Record.Domains, RenderUpdateDomain::Hierarchy);
		}), "ordinary GRPL destroy retires the old render lifetime");
		Check(ChangeJournal::Get().Read(Cursor).Records.empty(),
			"live replica rendering does not feed back into journal history");
		Replica.Reset();
		World->Destroy();
	}

	void TestRevisionedStructuralMaterialization() {
		auto World = std::make_shared<DataModel>();
		auto Shared = std::make_shared<Folder>();
		Shared->SetName("SharedBeforeRevision");
		Shared->SetParent(World);
		auto Hidden = std::make_shared<Part>();
		Hidden->SetName("PeerSpecificReferenceTarget");
		Hidden->SetParent(World);
		auto Referrer = std::make_shared<WeldConstraint>();
		Referrer->SetName("PeerSpecificReferrer");
		Referrer->SetPart0(Hidden);
		Referrer->SetParent(World);

		ReplicationCoordinator Coordinator(World);
		auto First = Coordinator.AddPeer({101, 1}, ReplicationEpoch(1));
		auto Second = Coordinator.AddPeer({102, 1}, ReplicationEpoch(1));
		Check(First.Succeeded() && Second.Succeeded(), "shared structural baselines are prepared for two peers");
		if (!First.Succeeded() || !Second.Succeeded()) return;
		auto FirstBytes = EncodeReplicationFrame(*First.Frame);
		auto SecondBytes = EncodeReplicationFrame(*Second.Frame);
		Check(
			FirstBytes && SecondBytes && *FirstBytes == *SecondBytes,
			"shared structural templates preserve byte-identical baseline encoding"
		);
		for (const auto &Operation : First.Frame->Operations) {
			const auto *FirstPublish = std::get_if<PreparedPublishReplication>(&Operation.Intent);
			const auto *SecondPublish = FirstPublish ? FindPreparedPublish(*Second.Frame, FirstPublish->Object)
													 : nullptr;
			Check(
				FirstPublish && SecondPublish && FirstPublish->Template == SecondPublish->Template,
				"unchanged peers share the same immutable structural revision"
			);
		}
		const auto SharedBefore = FindPreparedPublish(*First.Frame, Shared->GetObjectId());
		const auto MetricsAfterReuse = Coordinator.GetMetrics();
		Check(
			MetricsAfterReuse.StructuralTemplateBuilds == First.Frame->Operations.size() &&
				MetricsAfterReuse.StructuralTemplateMisses == First.Frame->Operations.size() &&
				MetricsAfterReuse.StructuralTemplateHits == Second.Frame->Operations.size() &&
				MetricsAfterReuse.StructuralBytesReused > 0,
			"template build, miss, hit, and reused-byte metrics distinguish shared work"
		);

		Shared->SetName("SharedAfterRevision");
		auto Incremental = Coordinator.ProduceIncremental({101, 1});
		auto Third = Coordinator.AddPeer({103, 1}, ReplicationEpoch(1));
		const auto SharedAfter = Third.Succeeded() ? FindPreparedPublish(*Third.Frame, Shared->GetObjectId()) : nullptr;
		Check(
			Incremental.Succeeded() && Third.Succeeded() && SharedBefore && SharedAfter &&
				SharedBefore->Template != SharedAfter->Template &&
				SharedBefore->Template->Publication.Name == "SharedBeforeRevision" &&
				SharedAfter->Template->Publication.Name == "SharedAfterRevision" &&
				SharedBefore->Template->Key.StructuralRevision < SharedAfter->Template->Key.StructuralRevision,
			"a structural mutation atomically replaces the revision while prepared old work remains valid"
		);
		const auto InvalidationsBeforeNonReplicated = Coordinator.GetMetrics().StructuralTemplateInvalidations;
		const auto RevisedTemplate = SharedAfter ? SharedAfter->Template : nullptr;
		Shared->SetArchivable(false);
		auto Fourth = Coordinator.AddPeer({104, 1}, ReplicationEpoch(1));
		const auto SharedAfterNonReplicated = Fourth.Succeeded()
												  ? FindPreparedPublish(*Fourth.Frame, Shared->GetObjectId())
												  : nullptr;
		Check(
			Fourth.Succeeded() && SharedAfterNonReplicated && SharedAfterNonReplicated->Template == RevisedTemplate &&
				Coordinator.GetMetrics().StructuralTemplateInvalidations == InvalidationsBeforeNonReplicated,
			"a non-replicated property mutation does not invalidate a structural template"
		);

		PeerRelevanceSelection HiddenSelection{
			.RequiredObjects = {World->GetObjectId()},
			.DesiredObjects = {World->GetObjectId(), Referrer->GetObjectId()},
		};
		PeerRelevanceSelection VisibleSelection{
			.RequiredObjects = {World->GetObjectId()},
			.DesiredObjects = {World->GetObjectId(), Hidden->GetObjectId(), Referrer->GetObjectId()},
		};
		auto HiddenPeer = Coordinator.AddPeer({105, 1}, ReplicationEpoch(1), HiddenSelection);
		auto VisiblePeer = Coordinator.AddPeer({106, 1}, ReplicationEpoch(1), VisibleSelection);
		auto HiddenDecoded = HiddenPeer.Succeeded()
								 ? DecodeReplicationFrame(*EncodeReplicationFrame(*HiddenPeer.Frame))
								 : SerializationResult<ReplicationFrame>(SerializationFailure(
									   SerializationErrorCode::InternalFailure, "missing hidden frame"
								   ));
		auto VisibleDecoded = VisiblePeer.Succeeded()
								  ? DecodeReplicationFrame(*EncodeReplicationFrame(*VisiblePeer.Frame))
								  : SerializationResult<ReplicationFrame>(SerializationFailure(
										SerializationErrorCode::InternalFailure, "missing visible frame"
									));
		auto FindDecodedValue = [&](const SerializationResult<ReplicationFrame> &Frame) -> const WireValue * {
			if (!Frame) return nullptr;
			for (const auto &Operation : Frame->Operations)
				if (const auto *Publish = std::get_if<PublishReplication>(&Operation.Intent);
					Publish && Publish->Object == Referrer->GetObjectId()) {
					auto Value = Publish->Properties.find("Part0");
					return Value == Publish->Properties.end() ? nullptr : &Value->second;
				}
			return nullptr;
		};
		const auto *HiddenValue = FindDecodedValue(HiddenDecoded);
		const auto *VisibleValue = FindDecodedValue(VisibleDecoded);
		Check(
			HiddenPeer.Succeeded() && VisiblePeer.Succeeded() && HiddenValue && VisibleValue &&
				std::holds_alternative<std::monostate>(*HiddenValue) &&
				std::holds_alternative<WireObjectReference>(*VisibleValue) &&
				Coordinator.GetMetrics().ReferencePatchOperations > 0,
			"peer-specific reference visibility patches a shared template without leaking hidden identity"
		);

		ReplicationCoordinator UncachedCoordinator(World, {}, false);
		auto UncachedPeer = UncachedCoordinator.AddPeer({107, 1}, ReplicationEpoch(1), HiddenSelection);
		auto PreparedBytes = HiddenPeer.Succeeded()
								 ? EncodeReplicationFrame(*HiddenPeer.Frame)
								 : SerializationResult<std::vector<std::byte>>(SerializationFailure(
									   SerializationErrorCode::InternalFailure, "missing prepared frame"
								   ));
		auto UncachedBytes = UncachedPeer.Succeeded()
								 ? EncodeReplicationFrame(*UncachedPeer.Frame)
								 : SerializationResult<std::vector<std::byte>>(SerializationFailure(
									   SerializationErrorCode::InternalFailure, "missing uncached frame"
								   ));
		Check(
			UncachedPeer.Succeeded() && PreparedBytes && UncachedBytes && *PreparedBytes == *UncachedBytes &&
				std::ranges::none_of(
					UncachedPeer.Frame->Operations,
					[](const auto &Operation) {
						return std::holds_alternative<PreparedPublishReplication>(Operation.Intent);
					}
				) &&
				UncachedCoordinator.GetMetrics().StructuralTemplateHits == 0,
			"prepared and explicitly uncached structural publication paths are byte-equivalent"
		);

		const auto InvalidationsBeforeStructuralMutations = Coordinator.GetMetrics().StructuralTemplateInvalidations;
		Shared->SetParent(Hidden);
		Check(
			Shared->ApplyAttributeMutation("Revisioned", WireValue(7), ScriptSecurityContext::CoreTrusted()) ==
				MutationStatus::Success,
			"revisioned structural Attribute mutation is accepted"
		);
		(void)World->Tags.Add(
			World->GetObjectId(), Shared->GetObjectId(), "Revisioned", ScriptSecurityContext::CoreTrusted()
		);
		Referrer->SetPart0(std::nullopt);
		auto MutationPeer = Coordinator.AddPeer({108, 1}, ReplicationEpoch(1));
		const auto RevisedShared = MutationPeer.Succeeded()
									   ? FindPreparedPublish(*MutationPeer.Frame, Shared->GetObjectId())
									   : nullptr;
		const auto RevisedReferrer = MutationPeer.Succeeded()
										 ? FindPreparedPublish(*MutationPeer.Frame, Referrer->GetObjectId())
										 : nullptr;
		Check(
			MutationPeer.Succeeded() && RevisedShared && RevisedReferrer &&
				RevisedShared->Template->Publication.Parent == std::optional(Hidden->GetObjectId()) &&
				RevisedShared->Template->Publication.Attributes.contains("Revisioned") &&
				std::ranges::find(RevisedShared->Template->Publication.Tags, "Revisioned") !=
					RevisedShared->Template->Publication.Tags.end() &&
				std::holds_alternative<std::monostate>(RevisedReferrer->Template->Publication.Properties.at("Part0")) &&
				Coordinator.GetMetrics().StructuralTemplateInvalidations == InvalidationsBeforeStructuralMutations + 2,
			"hierarchy, Attribute, Tag, and reference mutations rebuild only affected object revisions"
		);
	}

	void TestNameOnlyCatalogRevision() {
		auto World = std::make_shared<DataModel>();
		auto FolderValue = std::make_shared<Folder>();
		FolderValue->SetName("BeforeRename");
		FolderValue->SetParent(World);
		Check(FolderValue->ApplyAttributeMutation("Stable", WireValue(7), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success, "name revision fixture accepts a retained attribute");
		(void)World->Tags.Add(World->GetObjectId(), FolderValue->GetObjectId(), "StableTag",
			ScriptSecurityContext::CoreTrusted());
		ReplicationCoordinator Prepared(World);
		ReplicationCoordinator Uncached(World, {}, false);
		auto Existing = Prepared.AddPeer({301, 1}, ReplicationEpoch(1));
		const auto *Before = Existing.Succeeded() ? FindPreparedPublish(*Existing.Frame, FolderValue->GetObjectId())
			: nullptr;
		Check(Existing.Succeeded() && Before, "name revision fixture admits its existing peer");
		if (!Existing.Succeeded() || !Before) return;
		const auto OriginalTemplate = Before->Template;
		FolderValue->SetName("IntermediateRename");
		FolderValue->SetName("FinalRename");
		auto ExistingUpdate = Prepared.ProduceIncremental({301, 1});
		auto Renamed = Prepared.AddPeer({302, 1}, ReplicationEpoch(1));
		auto RenamedUncached = Uncached.AddPeer({302, 1}, ReplicationEpoch(1));
		const auto *After = Renamed.Succeeded() ? FindPreparedPublish(*Renamed.Frame, FolderValue->GetObjectId())
			: nullptr;
		auto RenamedBytes = Renamed.Succeeded() ? EncodeReplicationFrame(*Renamed.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing renamed frame"));
		auto UncachedBytes = RenamedUncached.Succeeded() ? EncodeReplicationFrame(*RenamedUncached.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing uncached renamed frame"));
		Check(ExistingUpdate.Succeeded() && Renamed.Succeeded() && RenamedUncached.Succeeded() &&
			After && RenamedBytes && UncachedBytes && *RenamedBytes == *UncachedBytes &&
			OriginalTemplate->Publication.Name == "BeforeRename" &&
			After->Template->Publication.Name == "FinalRename" &&
			After->Template->Publication.Attributes.contains("Stable") &&
			std::ranges::find(After->Template->Publication.Tags, "StableTag") !=
				After->Template->Publication.Tags.end(),
			"coalesced rename retains structural data, old revision, and peer progress");
		FolderValue->SetName("MixedRename");
		Check(FolderValue->ApplyAttributeMutation("Stable", WireValue(8), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success, "mixed name revision fixture accepts attribute change");
		auto MixedUpdate = Prepared.ProduceIncremental({301, 1});
		auto Mixed = Prepared.AddPeer({303, 1}, ReplicationEpoch(1));
		auto MixedUncached = Uncached.AddPeer({303, 1}, ReplicationEpoch(1));
		const auto *MixedPublish = Mixed.Succeeded() ? FindPreparedPublish(*Mixed.Frame, FolderValue->GetObjectId())
			: nullptr;
		auto MixedBytes = Mixed.Succeeded() ? EncodeReplicationFrame(*Mixed.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing mixed frame"));
		auto MixedUncachedBytes = MixedUncached.Succeeded() ? EncodeReplicationFrame(*MixedUncached.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing uncached mixed frame"));
		Check(MixedUpdate.Succeeded() && Mixed.Succeeded() && MixedUncached.Succeeded() && MixedPublish &&
			MixedBytes && MixedUncachedBytes && *MixedBytes == *MixedUncachedBytes &&
			MixedPublish->Template->Publication.Name == "MixedRename" &&
			MixedPublish->Template->Publication.Attributes.at("Stable") == WireValue(8),
			"mixed rename and attribute revision reaches peers and matches uncached publication");
		Check(FolderValue->ApplyAttributeMutation("Stable", WireValue(11), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success, "attribute-only revision fixture accepts an update");
		auto AttributeUpdate = Prepared.ProduceIncremental({301, 1});
		auto AttributePeer = Prepared.AddPeer({305, 1}, ReplicationEpoch(1));
		auto AttributeUncached = Uncached.AddPeer({305, 1}, ReplicationEpoch(1));
		const auto *AttributePublish = AttributePeer.Succeeded()
			? FindPreparedPublish(*AttributePeer.Frame, FolderValue->GetObjectId()) : nullptr;
		auto AttributeBytes = AttributePeer.Succeeded() ? EncodeReplicationFrame(*AttributePeer.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing attribute frame"));
		auto AttributeUncachedBytes = AttributeUncached.Succeeded() ? EncodeReplicationFrame(*AttributeUncached.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing uncached attribute frame"));
		Check(AttributeUpdate.Succeeded() && AttributePeer.Succeeded() && AttributeUncached.Succeeded() &&
			std::ranges::any_of(AttributeUpdate.Frame->Operations, [&](const ReplicationOperation &Operation) {
				const auto *Update = std::get_if<AttributeReplicationUpdate>(&Operation.Intent);
				return Update && Update->Object == FolderValue->GetObjectId() &&
					Update->AttributeName == "Stable" && Update->Value == WireValue(11);
			}) &&
			AttributePublish && AttributeBytes && AttributeUncachedBytes && *AttributeBytes == *AttributeUncachedBytes &&
			AttributePublish->Template->Publication.Name == "MixedRename" &&
			AttributePublish->Template->Publication.Attributes.at("Stable") == WireValue(11) &&
			MixedPublish->Template->Publication.Attributes.at("Stable") == WireValue(8),
			"attribute-only revision reaches existing peer and preserves the previous immutable publication");
		Check(FolderValue->ApplyAttributeMutation("Stable", std::nullopt, ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success, "attribute revision fixture accepts removal");
		auto RemovedUpdate = Prepared.ProduceIncremental({301, 1});
		auto RemovedPeer = Prepared.AddPeer({306, 1}, ReplicationEpoch(1));
		auto RemovedUncached = Uncached.AddPeer({306, 1}, ReplicationEpoch(1));
		const auto *RemovedPublish = RemovedPeer.Succeeded()
			? FindPreparedPublish(*RemovedPeer.Frame, FolderValue->GetObjectId()) : nullptr;
		auto RemovedBytes = RemovedPeer.Succeeded() ? EncodeReplicationFrame(*RemovedPeer.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing removed attribute frame"));
		auto RemovedUncachedBytes = RemovedUncached.Succeeded() ? EncodeReplicationFrame(*RemovedUncached.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing uncached removed attribute frame"));
		Check(RemovedUpdate.Succeeded() && RemovedPeer.Succeeded() && RemovedUncached.Succeeded() &&
			std::ranges::any_of(RemovedUpdate.Frame->Operations, [&](const ReplicationOperation &Operation) {
				const auto *Update = std::get_if<AttributeReplicationUpdate>(&Operation.Intent);
				return Update && Update->Object == FolderValue->GetObjectId() &&
					Update->AttributeName == "Stable" && !Update->Value;
			}) && RemovedPublish && RemovedBytes &&
			RemovedUncachedBytes && *RemovedBytes == *RemovedUncachedBytes &&
			!RemovedPublish->Template->Publication.Attributes.contains("Stable") &&
			RemovedPublish->Template->Publication.Name == "MixedRename" &&
			AttributePublish->Template->Publication.Attributes.at("Stable") == WireValue(11),
			"attribute removal matches uncached publication without modifying the previous revision");
		for (int Index = 0; Index < 4097; ++Index)
			FolderValue->SetName("BoundedRename" + std::to_string(Index));
		Check(FolderValue->ApplyAttributeMutation("Stable", WireValue(9), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success, "bounded journal fixture accepts a later attribute change");
		FolderValue->SetName("AfterBoundedJournal");
		auto Bounded = Prepared.AddPeer({304, 1}, ReplicationEpoch(1));
		auto BoundedUncached = Uncached.AddPeer({304, 1}, ReplicationEpoch(1));
		const auto *BoundedPublish = Bounded.Succeeded() ? FindPreparedPublish(*Bounded.Frame, FolderValue->GetObjectId())
			: nullptr;
		auto BoundedBytes = Bounded.Succeeded() ? EncodeReplicationFrame(*Bounded.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing bounded frame"));
		auto BoundedUncachedBytes = BoundedUncached.Succeeded() ? EncodeReplicationFrame(*BoundedUncached.Frame)
			: SerializationResult<std::vector<std::byte>>(SerializationFailure(
				SerializationErrorCode::InternalFailure, "missing uncached bounded frame"));
		Check(Bounded.Succeeded() && BoundedUncached.Succeeded() && BoundedPublish && BoundedBytes &&
			BoundedUncachedBytes && *BoundedBytes == *BoundedUncachedBytes &&
			BoundedPublish->Template->Publication.Name == "AfterBoundedJournal" &&
			BoundedPublish->Template->Publication.Attributes.at("Stable") == WireValue(9) &&
			MixedPublish->Template->Publication.Name == "MixedRename",
			"bounded multi-batch rename and mixed property history preserves final publication and old revision");
	}

	void TestLargeAttributeCatalogRevision() {
		auto World = std::make_shared<DataModel>();
		auto FolderValue = std::make_shared<Folder>();
		FolderValue->SetParent(World);
		for (int Index = 0; Index < 64; ++Index)
			Check(FolderValue->ApplyAttributeMutation("Profile" + std::to_string(Index), WireValue(Index),
				ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
				"large Attribute catalog fixture accepts a bounded initial map");
		ReplicationCoordinator Prepared(World);
		ReplicationCoordinator Uncached(World, {}, false);
		auto Existing = Prepared.AddPeer({401, 1}, ReplicationEpoch(1));
		const auto *Initial = Existing.Succeeded()
			? FindPreparedPublish(*Existing.Frame, FolderValue->GetObjectId()) : nullptr;
		Check(Existing.Succeeded() && Initial, "large Attribute catalog fixture admits its existing peer");
		if (!Initial) return;
		auto Expected = FolderValue->GetAttributeValues(ScriptSecurityContext::CoreTrusted());
		std::string ExpectedName = FolderValue->GetName();
		auto PriorTemplate = Initial->Template;
		auto PriorAttributes = Expected;
		auto PriorName = ExpectedName;
		auto CheckRevision = [&](int Step) {
			auto Update = Prepared.ProduceIncremental({401, 1});
			const ConnectionId Connection{static_cast<std::uint32_t>(401 + Step), 1};
			auto Peer = Prepared.AddPeer(Connection, ReplicationEpoch(1));
			auto Reference = Uncached.AddPeer(Connection, ReplicationEpoch(1));
			Check(Update.Succeeded() && Peer.Succeeded() && Reference.Succeeded(),
				"large Attribute revision reaches the existing peer and admits matching new peers");
			if (!Update.Succeeded() || !Peer.Succeeded() || !Reference.Succeeded()) return;
			const auto *Publish = FindPreparedPublish(*Peer.Frame, FolderValue->GetObjectId());
			Check(Publish, "large Attribute revision publishes the touched object");
			if (!Publish) return;
			auto PeerBytes = EncodeReplicationFrame(*Peer.Frame);
			auto ReferenceBytes = EncodeReplicationFrame(*Reference.Frame);
			Check(PeerBytes && ReferenceBytes && *PeerBytes == *ReferenceBytes &&
				Publish->Template->Publication.Attributes == Expected &&
				Publish->Template->Publication.Name == ExpectedName &&
				PriorTemplate->Publication.Attributes == PriorAttributes &&
				PriorTemplate->Publication.Name == PriorName,
				"large sparse Attribute revision matches uncached bytes and preserves the prior publication");
			PriorTemplate = Publish->Template;
			PriorAttributes = Expected;
			PriorName = ExpectedName;
		};
		Check(FolderValue->ApplyAttributeMutation("Profile0", WireValue(100),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts a sparse update");
		Expected["Profile0"] = WireValue(100);
		CheckRevision(1);
		Check(FolderValue->ApplyAttributeMutation("Profile63", std::nullopt,
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts removal");
		Expected.erase("Profile63");
		CheckRevision(2);
		Check(FolderValue->ApplyAttributeMutation("Profile63", WireValue(163),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts reinsertion at its count limit");
		Expected["Profile63"] = WireValue(163);
		CheckRevision(3);
		FolderValue->SetName("MixedLargeRevision");
		ExpectedName = "MixedLargeRevision";
		Check(FolderValue->ApplyAttributeMutation("Profile1", WireValue(101),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts a mixed Name and Attribute revision");
		Expected["Profile1"] = WireValue(101);
		CheckRevision(4);
		Check(FolderValue->ApplyAttributeMutation("Profile2", WireValue(202),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts a revision after mixed history");
		Expected["Profile2"] = WireValue(202);
		CheckRevision(5);
		const WireValue LargeValue(std::string(3000, 'A'));
		Check(FolderValue->ApplyAttributeMutation("Profile3", LargeValue,
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts a bounded string value");
		Expected["Profile3"] = LargeValue;
		CheckRevision(6);
		for (int Index = 0; Index < 4097; ++Index)
			FolderValue->SetName("BoundedLargeRevision" + std::to_string(Index));
		ExpectedName = "BoundedLargeRevision4096";
		Check(FolderValue->ApplyAttributeMutation("Profile4", WireValue(404),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"large Attribute fixture accepts an edit after a bounded journal read");
		Expected["Profile4"] = WireValue(404);
		CheckRevision(7);
	}

	void TestAttributePublicationPreservesObjectReference() {
		auto World = std::make_shared<DataModel>();
		auto Target = std::make_shared<Part>();
		Target->SetParent(World);
		auto Referrer = std::make_shared<WeldConstraint>();
		Referrer->SetPart0(Target);
		Referrer->SetParent(World);
		Check(Referrer->ApplyAttributeMutation("Revision", WireValue(1),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"reference fixture accepts its initial Attribute");
		ReplicationCoordinator Prepared(World);
		ReplicationCoordinator Uncached(World, {}, false);
		auto Initial = Prepared.AddPeer({501, 1}, ReplicationEpoch(1));
		const auto *Before = Initial.Succeeded()
			? FindPreparedPublish(*Initial.Frame, Referrer->GetObjectId()) : nullptr;
		Check(Before, "referenced object has an initial immutable publication");
		if (!Before) return;
		auto PriorTemplate = Before->Template;
		const WireValue ExpectedReference(WireObjectReference{
			WireObjectId::FromObjectId(Target->GetObjectId())});
		Check(PriorTemplate->Publication.Properties.contains("Part0") &&
			PriorTemplate->Publication.Properties.at("Part0") == ExpectedReference,
			"initial publication includes the native object reference");
		Check(Referrer->ApplyAttributeMutation("Revision", WireValue(2),
			ScriptSecurityContext::CoreTrusted()) == MutationStatus::Success,
			"reference fixture accepts a sparse Attribute update");
		auto Existing = Prepared.ProduceIncremental({501, 1});
		auto Fresh = Prepared.AddPeer({502, 1}, ReplicationEpoch(1));
		auto Reference = Uncached.AddPeer({502, 1}, ReplicationEpoch(1));
		Check(Existing.Succeeded() && Fresh.Succeeded() && Reference.Succeeded(),
			"Attribute revision with a native reference reaches existing and fresh peers");
		if (!Existing.Succeeded() || !Fresh.Succeeded() || !Reference.Succeeded()) return;
		const auto *After = FindPreparedPublish(*Fresh.Frame, Referrer->GetObjectId());
		auto FreshBytes = EncodeReplicationFrame(*Fresh.Frame);
		auto ReferenceBytes = EncodeReplicationFrame(*Reference.Frame);
		Check(After && FreshBytes && ReferenceBytes && *FreshBytes == *ReferenceBytes &&
			After->Template->Publication.Properties == PriorTemplate->Publication.Properties &&
			After->Template->Publication.Attributes.at("Revision") == WireValue(2) &&
			PriorTemplate->Publication.Attributes.at("Revision") == WireValue(1),
			"Attribute refresh preserves native reference, uncached bytes and the prior revision");
	}

	void TestStructuralTemplateDifferential() {
		auto World = std::make_shared<DataModel>();
		std::vector<std::shared_ptr<Folder>> Folders;
		for (std::size_t Index = 0; Index < 16; ++Index) {
			auto FolderValue = std::make_shared<Folder>();
			FolderValue->SetName("DifferentialFolder" + std::to_string(Index));
			FolderValue->SetParent(World);
			Folders.push_back(std::move(FolderValue));
		}
		auto MovingLeaf = std::make_shared<Part>();
		MovingLeaf->SetName("DifferentialLeaf");
		MovingLeaf->SetParent(Folders.front());
		auto ReferenceTarget = std::make_shared<Part>();
		ReferenceTarget->SetName("DifferentialReferenceTarget");
		ReferenceTarget->SetParent(World);
		auto Reference = std::make_shared<WeldConstraint>();
		Reference->SetName("DifferentialReference");
		Reference->SetParent(World);
		auto PlayerValue = std::make_shared<Player>();
		PlayerValue->SetName("DifferentialPlayer");
		PlayerValue->SetParent(World);
		auto CharacterValue = std::make_shared<Character>();
		CharacterValue->SetName("DifferentialCharacter");
		CharacterValue->SetParent(World);
		std::shared_ptr<Folder> Ephemeral;
		ReplicationCoordinator PreparedCoordinator(World);
		ReplicationCoordinator UncachedCoordinator(World, {}, false);
		std::uint64_t State = 0x9e3779b97f4a7c15ULL;
		bool Tagged = false;
		for (std::uint32_t Iteration = 0; Iteration < 64; ++Iteration) {
			State = State * 6364136223846793005ULL + 1442695040888963407ULL;
			const auto Index = static_cast<std::size_t>((State >> 32) % Folders.size());
			switch (Iteration % 8) {
			case 0:
				Folders[Index]->SetName("DifferentialRevision" + std::to_string(State));
				break;
			case 1:
				(void)Folders[Index]->ApplyAttributeMutation(
					"Revision", WireValue(static_cast<int>(Iteration)), ScriptSecurityContext::CoreTrusted()
				);
				break;
			case 2:
				if (Tagged)
					(void)World->Tags.Remove(
						World->GetObjectId(),
						MovingLeaf->GetObjectId(),
						"Differential",
						ScriptSecurityContext::CoreTrusted()
					);
				else
					(void)World->Tags.Add(
						World->GetObjectId(),
						MovingLeaf->GetObjectId(),
						"Differential",
						ScriptSecurityContext::CoreTrusted()
					);
				Tagged = !Tagged;
				break;
			case 3:
				MovingLeaf->SetParent(Folders[Index]);
				break;
			case 4:
				if (Ephemeral) {
					Ephemeral->Destroy();
					Ephemeral.reset();
				} else {
					Ephemeral = std::make_shared<Folder>();
					Ephemeral->SetName("DifferentialEphemeral" + std::to_string(State));
					Ephemeral->SetParent(Folders[Index]);
				}
				break;
			case 5:
				Reference->SetPart0((State & 1) != 0 ? std::optional(ReferenceTarget) : std::nullopt);
				break;
			case 6:
				PlayerValue->SetCharacter((State & 1) != 0 ? std::optional(CharacterValue) : std::nullopt);
				break;
			default:
				ReferenceTarget->SetName("DifferentialReferenceRevision" + std::to_string(State));
				break;
			}
			PeerRelevanceSelection Selection{
				.RequiredObjects = {World->GetObjectId()},
				.DesiredObjects = {
					World->GetObjectId(),
					MovingLeaf->GetObjectId(),
					Reference->GetObjectId(),
					PlayerValue->GetObjectId()
				},
			};
			if ((State & 2) != 0) Selection.DesiredObjects.push_back(ReferenceTarget->GetObjectId());
			if ((State & 4) != 0) Selection.DesiredObjects.push_back(CharacterValue->GetObjectId());
			if (Ephemeral) Selection.DesiredObjects.push_back(Ephemeral->GetObjectId());
			for (std::size_t Offset = 0; Offset < 6; ++Offset)
				Selection.DesiredObjects.push_back(Folders[(Index + Offset * 3) % Folders.size()]->GetObjectId());
			std::ranges::sort(Selection.DesiredObjects);
			const ConnectionId Connection{static_cast<std::uint32_t>(200 + Iteration), 1};
			auto Prepared = PreparedCoordinator.AddPeer(Connection, ReplicationEpoch(1), Selection);
			auto Uncached = UncachedCoordinator.AddPeer(Connection, ReplicationEpoch(1), Selection);
			auto PreparedBytes = Prepared.Succeeded()
									 ? EncodeReplicationFrame(*Prepared.Frame)
									 : SerializationResult<std::vector<std::byte>>(SerializationFailure(
										   SerializationErrorCode::InternalFailure, "missing prepared differential"
									   ));
			auto UncachedBytes = Uncached.Succeeded()
									 ? EncodeReplicationFrame(*Uncached.Frame)
									 : SerializationResult<std::vector<std::byte>>(SerializationFailure(
										   SerializationErrorCode::InternalFailure, "missing uncached differential"
									   ));
			Check(
				Prepared.Succeeded() && Uncached.Succeeded() && PreparedBytes && UncachedBytes &&
					*PreparedBytes == *UncachedBytes,
				"deterministic structural mutation and relevance differential matches the uncached path"
			);
		}
		Check(
			PreparedCoordinator.GetMetrics().StructuralTemplateInvalidations > 0 &&
				PreparedCoordinator.GetMetrics().StructuralTemplateHits > 0,
			"differential workload exercises both template invalidation and reuse"
		);
	}

	void TestMixedSimulatorComposition() {
		auto World = std::make_shared<DataModel>();
		auto Event = std::make_shared<RemoteEvent>();
		auto Function = std::make_shared<RemoteFunction>();
		Event->SetParent(World);
		Function->SetParent(World);
		const auto Limits = NetworkLimits::NativeCeilings();
		SimulatedTransportConfiguration Configuration;
		Configuration.BaseLatency = 2ms;
		Configuration.MaximumJitter = 3ms;
		Configuration.MaximumReorderDelay = 5ms;
		Configuration.UnreliableReorderProbability = 1.0;
		auto Network = SimulatedNetwork::Create(Configuration);
		auto ServerTransport = Network->CreateTransport();
		auto ClientTransport = Network->CreateTransport();
		Check(
			ServerTransport->Start({TransportRole::Server, {"mixed-composition", 1}, Limits, {}}).Succeeded() &&
				ClientTransport->Start({TransportRole::Client, {"mixed-composition", 1}, Limits, {}}).Succeeded(),
			"mixed simulator endpoints start"
		);
		Network->Pump();
		const auto ServerConnection = ConnectedId(Drain(ServerTransport));
		const auto ClientConnection = ConnectedId(Drain(ClientTransport));
		NetworkScheduler ServerScheduler(*ServerTransport);
		NetworkScheduler ClientScheduler(*ClientTransport);
		Check(
			ServerScheduler.RegisterConnection(ServerConnection, Limits) &&
				ClientScheduler.RegisterConnection(ClientConnection, Limits),
			"mixed simulator schedulers share one connection session"
		);
		ReplicationCoordinator Coordinator(World);
		auto Baseline = Coordinator.AddPeer(ServerConnection, ReplicationEpoch(1));
		ReplicaApplier ClientReplica;
		Check(
			Baseline.Succeeded() &&
				Deliver(
					*Baseline.Frame, ServerConnection, Limits, ServerScheduler, Network, ClientTransport, ClientReplica
				),
			"mixed simulator establishes the replication baseline"
		);
		auto ServerVisibility = [&](ConnectionId Connection, ObjectId Object) {
			const auto *View = Coordinator.GetView(Connection);
			return View && View->Knows(Object);
		};
		auto ClientVisibility = [&](ConnectionId, ObjectId Object) { return ClientReplica.Resolve(Object) != nullptr; };
		RemoteManager ServerRemotes(RemoteManagerRole::Server, ServerScheduler, ServerVisibility, [](ObjectId Object) {
			return ObjectRegistry::Get().Lookup(Object);
		});
		RemoteManager ClientRemotes(RemoteManagerRole::Client, ClientScheduler, ClientVisibility, [&](ObjectId Object) {
			return ClientReplica.Resolve(Object);
		});
		Check(
			ServerRemotes.AddPeer(ServerConnection, ReplicationEpoch(1), Limits) &&
				ClientRemotes.AddPeer(ClientConnection, ReplicationEpoch(1), Limits),
			"mixed simulator RemoteManagers bind the baseline epoch"
		);
		for (const auto [Object, Kind] : {
				 std::pair{Event->GetObjectId(), RemoteInstanceKind::ReliableEvent},
				 std::pair{Function->GetObjectId(), RemoteInstanceKind::Function},
			 }) {
			Check(
				ServerRemotes.RegisterRemote(Object, Kind) && ClientRemotes.RegisterRemote(Object, Kind) &&
					ServerRemotes.PublishRemote(ServerConnection, Object) &&
					ClientRemotes.PublishRemote(ClientConnection, Object),
				"mixed simulator publishes replicated Remote identity"
			);
		}

		auto NewObject = std::make_shared<Folder>();
		NewObject->SetParent(World);
		auto Publication = Coordinator.ProduceIncremental(ServerConnection);
		Check(Publication.Succeeded(), "mixed simulator produces a new Object publication");
		if (Publication.Succeeded()) {
			auto Queued = QueueReplicationFrame(*Publication.Frame, ServerConnection, Limits, ServerScheduler);
			Check(Queued && Queued->Accepted(), "mixed simulator queues publication on shared scheduler");
		}
		bool EventResolved = false;
		bool RequestHandled = false;
		std::optional<RemoteRequestTerminalStatus> RequestStatus;
		ClientRemotes.SetEventHandler(Event->GetObjectId(), [&](const RemoteInvocation &Invocation) {
			const auto *Reference = std::get_if<WireObjectReference>(&Invocation.Arguments.front());
			EventResolved = Reference && ClientReplica.Resolve(Reference->Object.ToObjectId()) != nullptr;
		});
		ServerRemotes.SetRequestHandler(
			Function->GetObjectId(), [&](const RemoteInvocation &, RemoteManager::RequestReply Reply) {
				RequestHandled = Reply({42}, std::nullopt);
			}
		);
		Check(
			ServerRemotes
					.SendEvent(
						ServerConnection,
						Event->GetObjectId(),
						{WireObjectReference{WireObjectId::FromObjectId(NewObject->GetObjectId())}}
					)
					.Status == RemoteSendStatus::DeferredForMaterialization,
			"mixed simulator reliable event waits on explicit publication"
		);
		Check(
			ClientRemotes
				.StartRequest(
					ClientConnection,
					Function->GetObjectId(),
					{},
					[&](RemoteRequestResult Result) { RequestStatus = Result.Outcome.Status; },
					1s
				)
				.Accepted(),
			"mixed simulator request starts beside replication traffic"
		);
		bool PublicationApplied = false;
		for (int Tick = 0; Tick < 20 && (!EventResolved || !RequestStatus); ++Tick) {
			(void)ServerScheduler.Flush(ServerConnection, SchedulerTickBudget::FromNetworkLimits(Limits));
			(void)ClientScheduler.Flush(ClientConnection, SchedulerTickBudget::FromNetworkLimits(Limits));
			(void)Network->Advance(10ms);
			Network->Pump();
			for (const auto &TransportEventValue : Drain(ServerTransport))
				(void)ServerRemotes.HandleTransportEvent(TransportEventValue);
			for (const auto &TransportEventValue : Drain(ClientTransport)) {
				if (const auto *Received = std::get_if<ReceivedMessageEvent>(&TransportEventValue);
					Received && Received->Traffic == TrafficClass::StructuralReplication) {
					PublicationApplied = ClientReplica.ApplyBytes(Received->Payload).Succeeded();
					if (PublicationApplied) {
						(void)ServerRemotes.MarkMaterialized(ServerConnection, NewObject->GetObjectId());
						(void)ClientRemotes.MarkMaterialized(ClientConnection, NewObject->GetObjectId());
					}
				} else {
					(void)ClientRemotes.HandleTransportEvent(TransportEventValue);
				}
			}
			ServerRemotes.Pump();
			ClientRemotes.Pump();
		}
		Check(
			PublicationApplied && EventResolved && RequestHandled &&
				RequestStatus == RemoteRequestTerminalStatus::Success,
			"mixed simulator composes replication, dependency-gated RemoteEvent, and request/response"
		);
	}
}

namespace {
	void TestSpatialDomainAudience() {
		auto Game = std::make_shared<DataModel>();
		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Private = std::make_shared<SpatialRegion>();
		Private->SetParent(Space);
		auto Outside = std::make_shared<Part>();
		Outside->SetParent(Space);
		auto Assigned = std::make_shared<Part>();
		Assigned->SetParent(Space);
		Assigned->SetSpatialRegion(Private);
		auto Inside = std::make_shared<Part>();
		Inside->SetParent(Private);
		auto PrivateEvent = std::make_shared<RemoteEvent>();
		PrivateEvent->SetParent(Private);
		auto PlayerA = std::make_shared<Player>(), PlayerB = std::make_shared<Player>();
		PlayerA->SetParent(Game->GetService("Players"));
		PlayerB->SetParent(Game->GetService("Players"));
		const std::vector<ObjectId> All{Outside->GetObjectId(), Inside->GetObjectId(), Assigned->GetObjectId(),
			PrivateEvent->GetObjectId(), Private->GetObjectId()};
		StructuralReplicationConfiguration Options;
		Options.ScopeSpatialDomains = true;
		ReplicationCoordinator Coordinator(Game, {}, true, Options);
		PeerRelevanceSelection Selection;
		Selection.DesiredObjects = All;
		Selection.LocalPlayer = PlayerA->GetObjectId();
		auto Exterior = Coordinator.AddPeer({701,2},ReplicationEpoch(2),Selection);
		auto ExteriorView = Coordinator.GetView({701,2});
		Check(Exterior.Succeeded() && ExteriorView && ExteriorView->Knows(Outside->GetObjectId()) &&
			!ExteriorView->Knows(Private->GetObjectId()) && !ExteriorView->Knows(Inside->GetObjectId()) &&
			!ExteriorView->Knows(Assigned->GetObjectId()) && !ExteriorView->Knows(PrivateEvent->GetObjectId()),
			"Workspace grant excludes coincident interior geometry, explicit members and a private Remote");
		Selection.LocalPlayer = PlayerB->GetObjectId();
		Selection.AuthorizedSpatialRegion = Private->GetObjectId();
		auto Interior = Coordinator.AddPeer({702,2},ReplicationEpoch(2),Selection);
		auto InteriorView = Coordinator.GetView({702,2});
		Check(Interior.Succeeded() && InteriorView && InteriorView->Knows(Private->GetObjectId()) &&
			InteriorView->Knows(Inside->GetObjectId()) && InteriorView->Knows(Assigned->GetObjectId()) &&
			InteriorView->Knows(PrivateEvent->GetObjectId()) && !InteriorView->Knows(Outside->GetObjectId()),
			"server grant publishes interior hierarchy and explicit members through final structural selection");
		Check(!Coordinator.AddPeer({703,2},ReplicationEpoch(3),Selection).Succeeded(), "a second connection cannot borrow the player's grant");
		Selection.AuthorizedSpatialRegion = {};
		Check(!Coordinator.RecordDesiredState({702,2},Selection,3).Succeeded(), "an active audience cannot be changed by a new focus");
		Game->Destroy();
	}
}

int main() {
	using namespace gargantuan;
	using namespace gargantuan::network;
	try {
		BootstrapNativeRuntimeSchema();
	} catch (const std::exception &Error) {
		std::cerr << Error.what() << '\n';
		return 1;
	}
	TestMixedSimulatorComposition();
	TestSpatialDomainAudience();
	Check(test::RunProtocolUtf8ParityTests(), "UTF-8 scalar parity and exact GRPL encoding pass");
	Check(test::RunBoundedReplicationEncodingTests(), "bounded GRPL encoding preserves bytes, bounds and error precedence");
	Check(test::RunFarmRecoveryObservationTests(), "farm recovery stage comes from the replicated DataModel");
	TestReplicaRenderDirtiness();
	TestRepeatedReplicaPropertyPreflight();
	TestChangedReplicaPreflight();
	TestReplicaAttributeRecovery();
	TestReplicaAttributePreflight();
	TestReplicaTransactionLayout();
	TestDeferredReplicaObserverFailure();
	TestReplicaCharacterTransferWithPendingPossessionRelease();
	TestClientReplicaIdentityObservations();
	TestSourceOwnedAdmissionEmptiness();
	TestRevisionedStructuralMaterialization();
	TestNameOnlyCatalogRevision();
	TestLargeAttributeCatalogRevision();
	TestAttributePublicationPreservesObjectReference();
	TestStructuralTemplateDifferential();

	auto Game = std::make_shared<DataModel>();
	Game->SetName("ServerWorld");
	auto FolderValue = std::make_shared<Folder>();
	FolderValue->SetName("ReplicatedFolder");
	FolderValue->SetParent(Game);
	auto FirstPart = std::make_shared<Part>();
	FirstPart->SetName("FirstPart");
	FirstPart->SetParent(FolderValue);
	auto SecondPart = std::make_shared<Part>();
	SecondPart->SetName("SecondPart");
	SecondPart->SetParent(FolderValue);
	auto Weld = std::make_shared<WeldConstraint>();
	Weld->SetName("ReferenceWeld");
	Weld->SetPart0(FirstPart);
	Weld->SetPart1(SecondPart);
	Weld->SetParent(FolderValue);
	Check(
		FirstPart->ApplyAttributeMutation("Health", WireValue(100), ScriptSecurityContext::CoreTrusted()) ==
			MutationStatus::Success,
		"authoritative Attribute setup succeeds"
	);
	(void)Game->Tags.Add(
		Game->GetObjectId(), FirstPart->GetObjectId(), "Replicated", ScriptSecurityContext::CoreTrusted()
	);
	ChangeJournal::Get().Clear();

	SimulatedTransportConfiguration Configuration;
	Configuration.BaseLatency = 1ms;
	Configuration.MaximumJitter = 2ms;
	Configuration.MaximumReorderDelay = 5ms;
	Configuration.UnreliableDuplicationProbability = 1.0;
	Configuration.UnreliableReorderProbability = 1.0;
	Configuration.BandwidthBytesPerSecond = 1024 * 1024;
	auto Network = SimulatedNetwork::Create(Configuration);
	auto Server = Network->CreateTransport();
	auto Client = Network->CreateTransport();
	const auto Limits = NetworkLimits::NativeCeilings();
	Check(
		Server->Start({TransportRole::Server, {"replication-test", 1}, Limits, {}}).Succeeded() &&
			Client->Start({TransportRole::Client, {"replication-test", 1}, Limits, {}}).Succeeded(),
		"simulated server/client endpoints start"
	);
	Network->Pump();
	auto ServerConnection = ConnectedId(Drain(Server));
	auto ClientConnection = ConnectedId(Drain(Client));
	Check(ServerConnection.IsValid() && ClientConnection.IsValid(), "simulated replication connection becomes active");
	NetworkScheduler Scheduler(*Server);
	Check(
		Scheduler.RegisterConnection(ServerConnection, Limits), "production scheduler registers replication connection"
	);
	ReplicationCoordinator Coordinator(Game);
	auto Baseline = Coordinator.AddPeer(ServerConnection, ReplicationEpoch(1));
	Check(
		Baseline.Succeeded() && Baseline.Frame->Kind == ReplicationMessageKind::Baseline,
		"coordinator produces a bounded schema-carrying baseline"
	);
	auto BaselineBytes = Baseline.Succeeded()
							 ? EncodeReplicationFrame(*Baseline.Frame)
							 : SerializationResult<std::vector<std::byte>>(
								   SerializationFailure(SerializationErrorCode::InternalFailure, "missing baseline")
							   );
	Check(BaselineBytes && DecodeReplicationFrame(*BaselineBytes).has_value(), "binary baseline codec round-trips");
	if (Baseline.Succeeded()) {
		auto DuplicateSchema = *Baseline.Frame;
		DuplicateSchema.Schema.push_back(DuplicateSchema.Schema.front());
		Check(!EncodeReplicationFrame(DuplicateSchema), "duplicate schema identities fail before encoding");
	}
	std::vector<std::byte> OversizedFrame(MaximumReplicationFrameBytes + 1);
	Check(!DecodeReplicationFrame(OversizedFrame), "oversized replication frames fail before structural parsing");
	if (BaselineBytes) {
		ReplicaApplier Direct;
		auto Mutable = DecodeReplicationFrame(*BaselineBytes);
		if (Mutable && !Mutable->Operations.empty()) {
			Mutable->Operations.front().Epoch = ReplicationEpoch(9);
			Check(Direct.ApplyFrame(*Mutable).Status == ReplicaApplyStatus::MalformedFrame &&
				Direct.ApplyFrameWithDeferredSignals(*Mutable, {}).Status == ReplicaApplyStatus::MalformedFrame &&
				!Direct.GetReplicaRoot(), "mutable native frames never inherit the decoder's validation");
		}
		if (Baseline.Frame->Schema.size() > 1) {
			auto Duplicate = *BaselineBytes;
			constexpr auto Header = 36, Entry = 21;
			std::copy_n(Duplicate.begin() + Header, Entry, Duplicate.begin() + Header + Entry);
			Check(Direct.ApplyBytes(Duplicate).Status == ReplicaApplyStatus::MalformedFrame &&
				!Direct.GetReplicaRoot(), "byte application rejects duplicate schema identities");
		}
		auto InvalidSequence = *BaselineBytes;
		std::fill_n(InvalidSequence.begin() + 16, 8, std::byte{0});
		Check(Direct.ApplyBytes(InvalidSequence).Status == ReplicaApplyStatus::MalformedFrame &&
			!Direct.GetReplicaRoot(), "validated handoff requires a nonzero sequence");
		auto Truncated = std::span<const std::byte>(*BaselineBytes).first(BaselineBytes->size() - 1);
		Check(!DecodeReplicationFrame(Truncated), "truncated replication frames fail closed");
		auto ForgedLength = *BaselineBytes;
		ForgedLength[32] = static_cast<std::byte>(0xff);
		Check(!DecodeReplicationFrame(ForgedLength), "forged replication payload lengths fail closed");
		auto CountBomb = std::vector<std::byte>(BaselineBytes->begin(), BaselineBytes->begin() + 36);
		for (std::size_t Index = 24; Index < 36; ++Index)
			CountBomb[Index] = std::byte{0};
		CountBomb[30] = std::byte{1};
		Check(
			!DecodeReplicationFrame(CountBomb),
			"payload-infeasible operation counts fail before attacker-directed reserve allocation"
		);
	}
	ReplicationFrame AggregateOversized{
		ReplicationProtocolVersion,
		ReplicationMessageKind::Incremental,
		ReplicationEpoch(1),
		ReliableReplicationSequence(2)
	};
	for (std::size_t Index = 0; Index < 132; ++Index)
		AggregateOversized.Operations.push_back(
			{ReplicationEpoch(1),
			 PropertyReplicationUpdate{
				 FolderValue->GetObjectId(), "Name", std::string(MaximumProtocolStringBytes, 'x')
			 }}
		);
	Check(
		!EncodeReplicationFrame(AggregateOversized),
		"aggregate frame limits stop encoding before an oversized payload is materialized"
	);
	ReplicaApplier ClientReplica;
	(void)Network->Advance(10ms);
	Check(
		Baseline.Succeeded() &&
			Deliver(*Baseline.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica),
		"baseline traverses production scheduler and deterministic transport into the replica applicator"
	);
	auto ReplicaFolder = ClientReplica.GetReplicaRoot()->FindFirstChild("ReplicatedFolder", false);
	auto ReplicaPart = ReplicaFolder ? ReplicaFolder->FindFirstChild("FirstPart", false) : nullptr;
	auto StableReplicaPart = ClientReplica.Resolve(FirstPart->GetObjectId());
	auto StableSecondReplicaPart = ClientReplica.Resolve(SecondPart->GetObjectId());
	Check(
		ReplicaFolder && ReplicaPart && ReplicaPart->GetAttributeValue("Health") == WireValue(100),
		"baseline materializes hierarchy, properties, and Attributes"
	);
	auto ReplicaGame = std::dynamic_pointer_cast<DataModel>(ClientReplica.GetReplicaRoot());
	Check(
		ReplicaPart && ReplicaGame &&
			ReplicaGame->Tags.GetTags(
				ReplicaGame->GetObjectId(), ReplicaPart->GetObjectId(), ScriptSecurityContext::CoreTrusted()
			) == std::vector<std::string>{"Replicated"},
		"baseline materializes replica Tag indexes"
	);
	auto BeforeRejectedRoot = ClientReplica.GetReplicaRoot();
	ReplicationFrame RejectedBatch{
		ReplicationProtocolVersion,
		ReplicationMessageKind::Incremental,
		ReplicationEpoch(1),
		ReliableReplicationSequence(2),
		{},
		{
			{ReplicationEpoch(1),
			 PropertyReplicationUpdate{FolderValue->GetObjectId(), "Name", std::string("PartialMutation")}},
			{ReplicationEpoch(1), ReparentReplication{FirstPart->GetObjectId(), ObjectId{999999, 1}}},
		}
	};
	Check(
		ClientReplica.ApplyFrame(RejectedBatch).Status == ReplicaApplyStatus::SemanticRejection &&
			ClientReplica.GetReplicaRoot() == BeforeRejectedRoot &&
			ClientReplica.GetReplicaRoot()->FindFirstChild("ReplicatedFolder", false),
		"a rejected grouped frame cannot commit a valid prefix or partially replace the live replica"
	);

	FolderValue->SetName("RenamedFolder");
	FirstPart->ApplyAttributeMutation("Health", WireValue(75), ScriptSecurityContext::CoreTrusted());
	(void)Game->Tags.Remove(
		Game->GetObjectId(), FirstPart->GetObjectId(), "Replicated", ScriptSecurityContext::CoreTrusted()
	);
	SecondPart->SetParent(Game);
	auto Incremental = Coordinator.ProduceIncremental(ServerConnection);
	(void)Network->Advance(10ms);
	Check(
		Incremental.Succeeded() &&
			Deliver(*Incremental.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica),
		"reliable property, Attribute, Tag, and reparent operations apply as one coherent frame"
	);
	ReplicaFolder = ClientReplica.GetReplicaRoot()->FindFirstChild("RenamedFolder", false);
	ReplicaPart = ReplicaFolder ? ReplicaFolder->FindFirstChild("FirstPart", false) : nullptr;
	Check(
		ReplicaFolder && ReplicaPart && ReplicaPart->GetAttributeValue("Health") == WireValue(75) &&
			ClientReplica.GetReplicaRoot()->FindFirstChild("SecondPart", false) &&
			ClientReplica.Resolve(FirstPart->GetObjectId()) == StableReplicaPart &&
			ClientReplica.Resolve(SecondPart->GetObjectId()) == StableSecondReplicaPart,
		"incremental replica state matches authoritative mutations"
	);

	auto Unpublish = Coordinator.SetRelevant(ServerConnection, FirstPart->GetObjectId(), false);
	(void)Network->Advance(10ms);
	Check(
		Unpublish.Succeeded() &&
			Deliver(*Unpublish.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica) &&
			!ClientReplica.Resolve(FirstPart->GetObjectId()),
		"Unpublish removes only peer knowledge while the server object remains alive"
	);
	Check(!FirstPart->GetDestroyed(), "Unpublish is not authoritative destruction");
	auto HiddenDependentPublish = Coordinator.SetRelevant(ServerConnection, Weld->GetObjectId(), true);
	Check(
		!HiddenDependentPublish.Succeeded() &&
			HiddenDependentPublish.Error.find("references an object not materialized") != std::string::npos,
		"republishing cannot expose a reference to a peer-hidden object"
	);
	auto HiddenReferenceWeld = std::make_shared<WeldConstraint>();
	HiddenReferenceWeld->SetName("HiddenReferenceWeld");
	HiddenReferenceWeld->SetPart0(FirstPart);
	HiddenReferenceWeld->SetPart1(SecondPart);
	HiddenReferenceWeld->SetParent(FolderValue);
	auto HiddenCreation = Coordinator.ProduceIncremental(ServerConnection);
	Check(
		!HiddenCreation.Succeeded() &&
			HiddenCreation.Error.find("references an object not materialized") != std::string::npos,
		"new-object publication cannot bypass peer reference visibility"
	);
	auto Republish = Coordinator.SetRelevant(ServerConnection, FirstPart->GetObjectId(), true);
	(void)Network->Advance(10ms);
	Check(
		Republish.Succeeded() &&
			Deliver(*Republish.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica) &&
			ClientReplica.Resolve(FirstPart->GetObjectId()),
		"a live authoritative identity can be republished"
	);
	auto VisibleCreation = Coordinator.ProduceIncremental(ServerConnection);
	(void)Network->Advance(10ms);
	Check(
		VisibleCreation.Succeeded() &&
			Deliver(*VisibleCreation.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica) &&
			ClientReplica.Resolve(HiddenReferenceWeld->GetObjectId()),
		"a deferred new object publishes after all of its references become visible"
	);

	const auto StaleFrame = *Incremental.Frame;
	Weld->SetPart0(std::nullopt);
	HiddenReferenceWeld->SetPart0(std::nullopt);
	FirstPart->Destroy();
	auto DestroyFrame = Coordinator.ProduceIncremental(ServerConnection);
	(void)Network->Advance(10ms);
	Check(
		DestroyFrame.Succeeded() &&
			Deliver(*DestroyFrame.Frame, ServerConnection, Limits, Scheduler, Network, Client, ClientReplica) &&
			!ClientReplica.Resolve(FirstPart->GetObjectId()),
		"authoritative destruction removes the known replica"
	);
	Check(
		ClientReplica.ApplyFrame(StaleFrame).Status == ReplicaApplyStatus::StaleSequence,
		"stale reliable operations cannot mutate a newer replica"
	);

	ReplicationCoordinator ReconnectCoordinator(Game);
	auto Rebaseline = ReconnectCoordinator.AddPeer({ServerConnection.Slot + 1, 1}, ReplicationEpoch(2));
	Check(
		Rebaseline.Succeeded() && ClientReplica.ApplyFrame(*Rebaseline.Frame).Succeeded() &&
			ClientReplica.GetEpoch() == ReplicationEpoch(2),
		"reconnect establishes a clean new replication epoch"
	);
	Check(
		ClientReplica.ApplyFrame(*DestroyFrame.Frame).Status == ReplicaApplyStatus::StaleEpoch,
		"operations from an old epoch cannot mutate the rebaselined replica"
	);
	Check(
		ClientReplica.ApplyFrame(*Baseline.Frame).Status == ReplicaApplyStatus::StaleEpoch,
		"a replayed old baseline cannot replace a newer replica epoch"
	);

	if (Rebaseline.Succeeded()) {
		auto Mismatch = *Rebaseline.Frame;
		++Mismatch.Schema.front().DefinitionVersion;
		ReplicaApplier RejectedReplica;
		Check(
			RejectedReplica.ApplyFrame(Mismatch).Status == ReplicaApplyStatus::SchemaMismatch &&
				!RejectedReplica.GetReplicaRoot(),
			"schema mismatch fails closed before partial baseline publication"
		);
	}

	ReplicationFrame ClientForged{
		ReplicationProtocolVersion,
		ReplicationMessageKind::Incremental,
		ReplicationEpoch(99),
		ReliableReplicationSequence(1),
		{},
		{{ReplicationEpoch(99), DestroyReplication{Game->GetObjectId()}}}
	};
	auto ForgedBytes = EncodeReplicationFrame(ClientForged);
	Check(
		ForgedBytes && Game->GetName() == "ServerWorld" && !Game->GetDestroyed(),
		"client-creatable protocol bytes have no path into authoritative server mutation"
	);

	if (BaselineBytes) {
		NetworkLimits PressureLimits{
			.MaximumReliableMessageBytes = BaselineBytes->size(),
			.MaximumUnreliableMessageBytes = 1,
			.MaximumQueuedReliableBytes = BaselineBytes->size(),
			.MaximumInFlightRemoteRequests = 1,
			.MaximumDecodedMessageBytes = BaselineBytes->size(),
			.MaximumSendBytesPerTick = BaselineBytes->size(),
			.MaximumReceiveBytesPerTick = BaselineBytes->size(),
			.MaximumMessagesPerTick = 2,
		};
		NetworkScheduler PressureScheduler(*Server);
		PressureScheduler.RegisterConnection(ServerConnection, PressureLimits);
		auto FirstQueued = QueueReplicationFrame(*Baseline.Frame, ServerConnection, PressureLimits, PressureScheduler);
		auto OverflowQueued = QueueReplicationFrame(
			*Baseline.Frame, ServerConnection, PressureLimits, PressureScheduler
		);
		Check(
			FirstQueued && FirstQueued->Accepted() && OverflowQueued &&
				OverflowQueued->Status == SchedulerSubmitStatus::ReliableBacklogExhausted &&
				OverflowQueued->IsTerminal(),
			"reliable replication queue pressure terminates structurally instead of growing without bound"
		);
	}

	{
		SimulatedTransportConfiguration InterruptedConfiguration;
		InterruptedConfiguration.BaseLatency = 100ms;
		InterruptedConfiguration.BandwidthBytesPerSecond = MaximumSimulatedBandwidthBytesPerSecond;
		auto InterruptedNetwork = SimulatedNetwork::Create(InterruptedConfiguration);
		auto InterruptedServer = InterruptedNetwork->CreateTransport();
		auto InterruptedClient = InterruptedNetwork->CreateTransport();
		InterruptedServer->Start({TransportRole::Server, {"interrupted-baseline", 2}, Limits, {}});
		InterruptedClient->Start({TransportRole::Client, {"interrupted-baseline", 2}, Limits, {}});
		InterruptedNetwork->Pump();
		auto InterruptedServerConnection = ConnectedId(Drain(InterruptedServer));
		(void)Drain(InterruptedClient);
		NetworkScheduler InterruptedScheduler(*InterruptedServer);
		InterruptedScheduler.RegisterConnection(InterruptedServerConnection, Limits);
		auto InterruptedQueued = QueueReplicationFrame(
			*Baseline.Frame, InterruptedServerConnection, Limits, InterruptedScheduler
		);
		InterruptedScheduler.Flush(InterruptedServerConnection, SchedulerTickBudget::FromNetworkLimits(Limits));
		InterruptedServer->Disconnect(
			InterruptedServerConnection, {DisconnectReason::LocalShutdown, "Interrupt replication baseline"}
		);
		(void)InterruptedNetwork->Advance(200ms);
		InterruptedNetwork->Pump();
		bool ReceivedBaseline = false;
		for (const auto &Event : Drain(InterruptedClient))
			ReceivedBaseline = ReceivedBaseline || std::holds_alternative<ReceivedMessageEvent>(Event);
		Check(
			InterruptedQueued && InterruptedQueued->Accepted() && !ReceivedBaseline,
			"disconnecting during an in-flight baseline never exposes a partial client replica frame"
		);
	}

	auto SchedulerStats = Scheduler.GetStatistics(ServerConnection);
	Check(
		SchedulerStats && SchedulerStats->MessagesSubmittedToTransport >= 5 &&
			Coordinator.GetMetrics().BaselineObjects >= 5 && Coordinator.GetMetrics().ObjectsUnpublished >= 1,
		"replication, scheduler, and transport accounting remain independently observable"
	);

	if (Failures == 0) std::cout << "All basic client replication tests passed\n";
	return Failures == 0 ? 0 : 1;
}
