// Included inside GameSession::Implementation. A pass lives only inside Step.
// The session owns teardown, the coordinator owns prepared membership and the
// scheduler owns accepted bytes. None of these helpers may pump transport events.
struct StructuralPass {
	std::uint64_t SimulationTick;
	bool HasPendingBootstrap = false;
	std::optional<ConnectionId> JournalStartConnection;
	std::optional<ConnectionId> LastServicedConnection;
	std::optional<ConnectionId> LastGrantedConnection;
	std::optional<ConnectionId> LastJournalServicedConnection;
	std::size_t GlobalConsumed = 0;
	std::size_t GlobalJournalConsumed = 0;
	bool MadeProgress = false;

	void RecordTransitions(Peer &PeerValue, std::size_t Count) {
		PeerValue.StructuralTransitionsConsumedThisStep += Count;
		GlobalConsumed += Count;
		MadeProgress = Count != 0;
	}
};

struct StructuralAllowance {
	std::size_t Transitions;
	std::size_t FrameBytes;
};

bool BeginStructuralAdmission() {
	if (!ByteAdmission) return true;
	if (!ByteAdmission->BeginStep(ServiceTime())) {
		FailSession({DisconnectReason::ResourceExhaustion, "Reliable byte admission clock/ownership failed"});
		return false;
	}
	// Snapshot the whole admitted connection envelope, including bootstrap.
	// Scheduler bytes have not reached the provider: count both, not either.
	for (auto &[Connection, PeerValue] : Peers) {
		if (IsPooled()) {
			auto Accepted = detail::ReliableServiceFeedbackAccess::Accepted(Scheduler, Connection);
			if (!Accepted && PeerValue.Phase == PeerPhase::TransportConnected) Accepted = detail::ReliableServiceAcceptedBytes{};
			const auto Sample = detail::ReliableServiceFeedbackAccess::Observe(*Transport, Connection);
			if (!Accepted) {
				FailSession({DisconnectReason::ResourceExhaustion, "Pooled acceptance accounting unavailable"}); return false;
			}
			const auto ObservedNow = ServiceTime();
			const auto Result = PeerValue.ReliableFeedback.Observe(Connection, *Accepted, Sample,
				ObservedNow, ByteAdmission->DebtToken(Connection), ByteAdmission->Debt(Connection));
			RecordCausalDelivery(Connection, PeerValue, Sample, Result.Valid);
			RecordPooledObservation(Connection, *Accepted, Sample, Result, ObservedNow);
			if (!Result.Valid || !ReturnStructuralNativeCapacity(Connection, Result) || (Result.RetiredBytes &&
				!RetireStructural(Connection, Result.RetiredToken, Result.RetiredBytes)) || Result.Terminal) {
				PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::TransportFailure,
					Result.Terminal ? "[Network:PooledService] Native connection terminated before event delivery" :
					"[Network:PooledService] Contradictory native service feedback"});
			}
			if (!ByteAdmission->ObserveService(Connection, detail::ReliableByteAdmission::ServiceObservation{
				.ObservedAtMicroseconds = Result.ObservedAtMicroseconds, .Qualified = Result.Qualified,
				.Available = Result.Valid && Result.Available,
				.OrdinaryDebt = PeerValue.ReliableFeedback.OrdinaryDebt})) {
				FailSession({DisconnectReason::ResourceExhaustion, "Pooled generation envelope failed"}); return false;
			}
			continue;
		}
		const auto Backend = Transport->GetStatistics(Connection);
		const auto Queued = Scheduler.GetStatistics(Connection);
		std::optional<std::uint64_t> Exposure;
		if (Backend && Backend->QueuedReliableBytes && Queued) {
			Exposure = *Backend->QueuedReliableBytes;
			SaturatingAdd(*Exposure, Queued->QueuedReliableBytes);
			SaturatingAdd(*Exposure, Queued->QueuedReliableMessages * ReliableServiceEnvelopeBytes);
		}
		if (!ByteAdmission->Observe(Connection, Exposure)) {
			FailSession({DisconnectReason::ResourceExhaustion, "Reliable byte admission connection envelope failed"});
			return false;
		}
	}
	if (IsPooled() && (!DrainFailures() || !UpdateOrdinaryFunding())) {
		FailSession({DisconnectReason::TransportFailure, "Pooled aggregate funding accounting failed"}); return false;
	}
	return true;
}

void PrepareStructuralPass(StructuralPass &Pass) {
	Replication->ProcessPlanning(Pass.SimulationTick);
	auto &StructuralConnections = StructuralConnectionsScratch;
	StructuralConnections.clear();
	if (StructuralConnections.capacity() < Peers.size()) StructuralConnections.reserve(Peers.size());
	for (const auto &[Connection, PeerValue] : Peers) {
		if (PeerValue.Phase != PeerPhase::TransportConnected && !HasCommittedTransfer(PeerValue))
			StructuralConnections.push_back(Connection);
		if (PeerValue.Phase != PeerPhase::TransportConnected)
			runtime_detail::MaximumWork(runtime_detail::WorkCounter::JournalLagBeforeServiceMaximum,
				Replication->GetJournalLag(Connection));
		Pass.HasPendingBootstrap = Pass.HasPendingBootstrap || PeerValue.Phase == PeerPhase::BootstrapPending;
	}
	if (IsPooled() && !StructuralConnections.empty() && StructuralJournalFairnessCursor) {
		const auto Found = std::lower_bound(StructuralConnections.begin(), StructuralConnections.end(),
			*StructuralJournalFairnessCursor);
		Pass.JournalStartConnection = Found == StructuralConnections.end() ? StructuralConnections.front() : *Found;
	}
	if (!StructuralConnections.empty()) {
		std::size_t Start = 0;
		if (StructuralFairnessCursor) {
			auto Found = std::lower_bound(
				StructuralConnections.begin(), StructuralConnections.end(), *StructuralFairnessCursor
			);
			Start = Found == StructuralConnections.end()
						? 0
						: static_cast<std::size_t>(Found - StructuralConnections.begin());
		}
		std::rotate(
			StructuralConnections.begin(),
			StructuralConnections.begin() + static_cast<std::ptrdiff_t>(Start),
			StructuralConnections.end()
		);
		if (Start != 0) Replication->RecordPeerFairnessRotation();
	}
}

bool RefreshStructuralService(ConnectionId Connection, Peer &PeerValue, bool BeforeEligibility) {
	if (!IsPooled()) return true;
	// Reconcile a submitted peer next step to avoid a second grant here.
	if (BeforeEligibility && PeerValue.StructuralSubmittedThisStep) return true;
	const auto Now = ServiceTime();
	const auto &Previous = PeerValue.ReliableFeedback.Previous;
	if (Previous && Previous->ObservedAtMicroseconds <= Now &&
		Now - Previous->ObservedAtMicroseconds <= Configuration.ReliableService->Pooled.FeedbackFreshnessMicroseconds)
		return true;
	// Query native evidence, never retimestamp the earlier envelope.
	// Relevance/planning or a preceding peer's encoding may age it before
	// eligibility; this same reconciliation also protects acceptance.
	const auto Accepted = detail::ReliableServiceFeedbackAccess::Accepted(Scheduler, Connection);
	if (!Accepted) {
		PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::TransportFailure,
			"[Network:PooledService] Acceptance accounting disappeared during preparation"}); return false;
	}
	const auto Sample = detail::ReliableServiceFeedbackAccess::Observe(*Transport, Connection);
	const auto ObservedNow = ServiceTime();
	const auto Result = PeerValue.ReliableFeedback.Observe(Connection, *Accepted, Sample,
		ObservedNow, ByteAdmission->DebtToken(Connection), ByteAdmission->Debt(Connection));
	RecordCausalDelivery(Connection, PeerValue, Sample, Result.Valid);
	RecordPooledObservation(Connection, *Accepted, Sample, Result, ObservedNow);
	if (!Result.Valid || !ReturnStructuralNativeCapacity(Connection, Result) || (Result.RetiredBytes &&
		!RetireStructural(Connection, Result.RetiredToken, Result.RetiredBytes)) || Result.Terminal) {
		PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::TransportFailure,
			"[Network:PooledService] Native evidence failed during preparation"}); return false;
	}
	if (!ByteAdmission->RefreshService(Connection, detail::ReliableByteAdmission::ServiceObservation{
		Result.ObservedAtMicroseconds, Result.Qualified, Result.Available, PeerValue.ReliableFeedback.OrdinaryDebt})) {
		PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::TransportFailure,
			"[Network:PooledService] Structural service evidence could not refresh"}); return false;
	}
	if (!UpdateOrdinaryFunding()) {
		PendingSessionFailure = DisconnectInfo{DisconnectReason::TransportFailure,
			"Pooled ordinary funding became invalid"}; return false;
	}
	return true;
}

SerializationResult<SchedulerSubmitResult>
QueueStructuralFrame(const ReplicationFrame &Frame, std::vector<std::byte> Encoded,
	ConnectionId Connection, const NetworkLimits &Limits, std::uint64_t RetirementToken = 0) {
	runtime_detail::WorkProducerScope Producer(Frame.Kind == ReplicationMessageKind::Baseline ? runtime_detail::WorkProducer::Bootstrap :
		runtime_detail::WorkProducer::Structural);
	if (InjectFailure(detail::GameSessionFailurePoint::StructuralSchedulerAdmission))
		return SchedulerSubmitResult{
			SchedulerSubmitStatus::ReliableBacklogExhausted,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"Injected reliable structural scheduler exhaustion",
			},
		};
	if (!RetirementToken) return QueueEncodedReplicationFrame(Frame.Sequence, std::move(Encoded), Connection, Limits, Scheduler);
	auto Intent = runtime_detail::MeasureWork(runtime_detail::WorkPhase::StructuralIntent, [&] {
		return MakeNetworkMessageIntent(Connection, DeliveryMode::ReliableOrdered,
			TrafficClass::StructuralReplication, ReliableReplicationOrder{Frame.Sequence}, std::move(Encoded), Limits);
	});
	if (!Intent || !detail::ReliableServiceFeedbackAccess::Attribute(*Intent, RetirementToken))
		return SchedulerSubmitResult{SchedulerSubmitStatus::IntentRejected};
	return runtime_detail::MeasureWork(runtime_detail::WorkPhase::StructuralSubmit, [&] { return Scheduler.Submit(std::move(*Intent)); });
}

void DeferStructuralBytes(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	const ReplicationProduceResult &Produced, std::size_t FrameBytes) {
	ByteAdmission->DeferSize(Connection, FrameBytes + ReliableServiceEnvelopeBytes, Produced.DiagnosticFingerprint);
	PeerValue.ByteDeferredThisStep = true;
	// Selection consumed work even though no scheduler slot was granted.
	PeerValue.StructuralTransitionsConsumedThisStep += Produced.SelectedTransitions;
	Pass.GlobalConsumed += Produced.SelectedTransitions;
	Pass.LastServicedConnection = Connection;
}

// The encoded vector moves into the scheduler. Keep only the accounting
// needed after local acceptance, never a second copy of the frame.
struct StructuralSubmission {
	std::size_t CompleteBytes = 0;
	std::optional<detail::ReliableByteAdmission::Reservation> Receipt;
	std::optional<std::uint64_t> CausalAcceptedBefore;
};

bool AcceptStructural(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	const ReplicationProduceResult &Produced, const StructuralSubmission &Submission) {
	const auto &Receipt = Submission.Receipt;
	// The scheduler has accepted the exact grant, but has not sent it.
	// Preparation and a rolled-back reservation are not F1 drain time.
	const auto GrantActivatedAt = IsPooled() && Receipt && PeerValue.Phase == PeerPhase::Ready
		? ServiceTime() : std::numeric_limits<std::uint64_t>::max();
	// Once queued, bytes are charged even if a later semantic invariant
	// terminates the peer. Do not refund already accepted traffic.
	// Bootstrap has no performance activation clock, but separated
	// capacity still needs its exact token/byte offer before ACK.
	const bool OfferPublished = !Receipt || !IsPooled() ||
		(PeerValue.Phase != PeerPhase::Ready && !Configuration.ReliableService->Pooled.SeparateNativeCapacity) ||
		PeerValue.ReliableFeedback.PublishOffer(Receipt->Token, Receipt->Bytes, GrantActivatedAt);
	if (Receipt && (!ByteAdmission->Commit(*Receipt, GrantActivatedAt) ||
		(IsPooled() && !Scheduler.ActivateReliableGrant(Connection, Receipt->Token, GrantActivatedAt)) ||
		!OfferPublished)) {
		PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::ResourceExhaustion,
			"Reliable byte reservation commit failed"});
		return false;
	}
	if (IsPooled() && Receipt && detail::ActivePooledService && detail::ActivePooledService->AcceptedGrant)
		detail::ActivePooledService->AcceptedGrant(detail::ActivePooledService->Context,
			Connection, Receipt->Token, Receipt->Bytes, GrantActivatedAt);
	detail::AcceptedMembership Changes;
	auto Committed = Changes.Commit(*Replication, Connection, Produced.Frame->Sequence);
	if (!Committed.Succeeded()) {
		PendingPeerFailures.try_emplace(
			Connection,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"[Replication:StructuralScheduler] " + Committed.Error,
			}
		);
		return false;
	}
	PeerValue.AcceptedStructuralSequence = Produced.Frame->Sequence.Value();
	if (!PeerValue.PossessionPoses.empty())
		for (const auto &Operation : Produced.Frame->Operations)
			if (std::holds_alternative<UnpublishReplication>(Operation.Intent) ||
				std::holds_alternative<DestroyReplication>(Operation.Intent))
				RetirePossessionPoseBinding(Connection, PeerValue, ReplicationObject(Operation.Intent));
	if (Submission.CausalAcceptedBefore) {
		PeerValue.CausalGrantToken = Receipt ? Receipt->Token : 0;
		PeerValue.CausalGrantSequence = Produced.Frame->Sequence.Value();
		PeerValue.CausalGrantBytes = Submission.CompleteBytes;
		PeerValue.CausalGrantFingerprint = Produced.DiagnosticFingerprint;
		PeerValue.CausalAcceptedBefore = *Submission.CausalAcceptedBefore;
		PeerValue.CausalDeliveryObserved = false;
		detail::RecordStructuralCausal({.Kind = detail::StructuralCausalKind::Accepted,
			.Connection = Connection, .SourceScope = Runtime->DataModel->GetObjectId(),
			.Sequence = Produced.Frame->Sequence.Value(),
			.GrantToken = PeerValue.CausalGrantToken, .CompleteBytes = Submission.CompleteBytes,
			.Fingerprint = Produced.DiagnosticFingerprint});
	}
	// Only an accepted GRPL Leave retires a recipient/object relationship.
	// Preparation, credit deferral and rejected scheduler work do not.
	if (runtime_detail::ActivePublicationLatency)
		for (const auto &Operation : Produced.Frame->Operations)
			if (std::holds_alternative<UnpublishReplication>(Operation.Intent) ||
				std::holds_alternative<DestroyReplication>(Operation.Intent))
				runtime_detail::RecordPublicationLatency({
					.Stage = "RecipientRetired", .Connection = Connection,
					.Object = ReplicationObject(Operation.Intent), .Tick = Pass.SimulationTick,
				});
	if (Remotes && !PeerValue.Interest.Apply(*Remotes, Connection, Changes, PeerValue.Phase == PeerPhase::Ready)) {
		PendingPeerFailures.try_emplace(
			Connection,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"Remote materialization could not follow structural commit",
			}
		);
		return false;
	}
	PeerValue.StructuralSubmittedThisStep = true;
	Pass.LastServicedConnection = Connection;
	Pass.LastGrantedConnection = Connection;
	// An accepted F1 grant is already on its finite first-send clock.
	// Submit it before planning the next peer's large frame; the
	// shared step allowance keeps normal scheduler precedence/bounds.
	if (IsPooled() && Receipt && PeerValue.Phase == PeerPhase::Ready) {
		auto Flushed = PeerValue.SendAllowance.Flush(Scheduler, Connection, PeerValue.Limits);
		if (auto Failure = SchedulerFlushFailure(Flushed)) {
			PendingPeerFailures.try_emplace(Connection, std::move(*Failure));
			return false;
		}
	}
	return true;
}

bool SubmitStructural(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue, ReplicationProduceResult &Produced) {
	StructuralSubmission Submission;
	Submission.CompleteBytes = Produced.EncodedFrame.size() + ReliableServiceEnvelopeBytes;
	auto &Receipt = Submission.Receipt;
	if (ByteAdmission) {
		if (!RefreshStructuralService(Connection, PeerValue, false)) return false;
		if (IsPooled()) {
			// The encoded demand and its immediate eligibility check share
			// one timestamp. Sampling twice can put eligibility before the
			// exact demand by one microsecond in the evidence stream.
			const auto AdmissionAt = ServiceTime();
			(void)ByteAdmission->Allowance(Connection, AdmissionAt);
			ByteAdmission->ObserveExactDemand(Connection,
				Submission.CompleteBytes, AdmissionAt,
				Produced.DiagnosticFingerprint);
		}
		Receipt = ByteAdmission->Reserve(Connection, Submission.CompleteBytes);
		if (!Receipt) {
			if (IsPooled() && Replication->DiscardSchedulerPreparation(Connection, Produced.Frame->Sequence).Succeeded()) {
				DeferStructuralBytes(Pass, Connection, PeerValue, Produced, Produced.EncodedFrame.size());
				return false;
			}
			// No yield or second producer exists between quote and reserve.
			// A failed invariant is terminal, never acceptance without credit.
			PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::ResourceExhaustion,
				"Reliable structural byte reservation changed during preparation"});
			return false;
		}
	}
	if (detail::ActiveAdmissionEvidence || detail::ActiveStructuralCausalEvidence) {
		const auto Before = detail::ReliableServiceFeedbackAccess::Accepted(Scheduler, Connection);
		Submission.CausalAcceptedBefore = Before ? Before->Structural : 0;
	}
	auto Queued = QueueStructuralFrame(*Produced.Frame, std::move(Produced.EncodedFrame), Connection,
		PeerValue.Limits, IsPooled() && Receipt ? Receipt->Token : 0);
	if (!Queued || !Queued->Accepted()) {
		detail::RecordStructuralCausal({.Kind = detail::StructuralCausalKind::Rejected,
			.Connection = Connection, .SourceScope = Runtime->DataModel->GetObjectId(),
			.Sequence = Produced.Frame->Sequence.Value()});
		if (Receipt) (void)ByteAdmission->Rollback(*Receipt);
		PendingPeerFailures.try_emplace(
			Connection,
			Queued && Queued->TerminalDisconnect
				? *Queued->TerminalDisconnect
				: DisconnectInfo{
					  DisconnectReason::ResourceExhaustion,
					  "Structural transition was rejected by the reliable scheduler",
				  }
		);
		return false;
	}
	return AcceptStructural(Pass, Connection, PeerValue, Produced, Submission);
}

bool DeferStructuralCandidate(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	const ReplicationProduceResult &Produced) {
	if (!Produced.DeferredForBytes) return false;
	DeferStructuralBytes(Pass, Connection, PeerValue, Produced, Produced.RequiredFrameBytes);
	return true;
}

void PrepareStructuralBootstrap(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	StructuralAllowance Allowance) {
	if (!Replication->IsPlanningReady(Connection)) {
		if (ByteAdmission) ByteAdmission->DeferSource(Connection);
		return;
	}
	const auto CriticalTransitions = Replication->GetPendingCriticalTransitionCount(Connection);
	if (CriticalTransitions == 0) {
		PendingPeerFailures.try_emplace(
			Connection,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"Structural bootstrap has no required transition",
			}
		);
		return;
	}
	if (CriticalTransitions > Allowance.Transitions) {
		if (ByteAdmission) ByteAdmission->DeferSource(Connection);
		return;
	}
	const auto ReplicationMetricsBefore = Replication->GetCumulativeMetrics();
	auto Produced = Replication->ProducePendingBaseline(Connection, Allowance.Transitions, Pass.SimulationTick,
		PeerValue.Limits.MaximumReliableMessageBytes, Allowance.FrameBytes);
	if (DeferStructuralCandidate(Pass, Connection, PeerValue, Produced)) return;
	const auto ReplicationMetricsAfter = Replication->GetCumulativeMetrics();
	Metrics.BaselineSnapshotCpuNanoseconds +=
		ReplicationMetricsAfter.SnapshotCaptureCpuNanoseconds -
		ReplicationMetricsBefore.SnapshotCaptureCpuNanoseconds;
	Metrics.BaselineDiscoveryCpuNanoseconds +=
		ReplicationMetricsAfter.BaselineDiscoveryCpuNanoseconds -
		ReplicationMetricsBefore.BaselineDiscoveryCpuNanoseconds;
	Metrics.BaselineEncodeCpuNanoseconds +=
		ReplicationMetricsAfter.BaselineEncodeCpuNanoseconds -
		ReplicationMetricsBefore.BaselineEncodeCpuNanoseconds;
	// A world revision can obsolete a queued bootstrap while its
	// peer awaits bounded 3E service. Defer, never accept stale work.
	if (Produced.Error == "No replication relevance changes are available") {
		if (ByteAdmission) ByteAdmission->DeferSource(Connection);
		return;
	}
	if (!Produced.Succeeded() || !Produced.Frame) {
		PendingPeerFailures.try_emplace(
			Connection,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"[Replication:StructuralScheduler] " + Produced.Error,
			}
		);
		return;
	}
	if (!SubmitStructural(Pass, Connection, PeerValue, Produced)) return;
	if (!QueueSession(
			Connection,
			GameSessionServerAccepted{
				.Nonce = PeerValue.Nonce,
				.SessionEpoch = PeerValue.SessionEpoch,
				.Replication = PeerValue.Replication,
				.Player = PeerValue.PlayerObject,
				.PlayerId = PeerValue.PlayerId,
				.Identity = IsAuthenticatedGameSessionVersion(PeerValue.ProtocolVersion)
					? SessionIdentityKind::Authenticated : SessionIdentityKind::DevelopmentLocal,
				.NegotiatedLimits = PeerValue.Limits,
				.TerrainBinding = GetTerrainBinding(),
				.RuntimeDistributionIdentity = Configuration.RuntimeDistributionIdentity,
				.SpatialContent = Configuration.SpatialContent,
				.AuthorizedSpatialRegion = PeerValue.AuthorizedSpatialRegion,
				.Version = PeerValue.ProtocolVersion,
				.Origin = Configuration.Origin,
			},
			PeerValue.Limits
		)) {
		PendingPeerFailures.try_emplace(
			Connection,
			DisconnectInfo{
				DisconnectReason::ResourceExhaustion,
				"Server bootstrap acceptance could not be queued",
			}
		);
		return;
	}
	PeerValue.Phase = PeerPhase::Accepted;
	++Metrics.AcceptedPeers;
	Pass.RecordTransitions(PeerValue, Produced.SelectedTransitions);
}

// Return true once a source claims this turn, including deferral or failure.
bool PrepareStructuralRelevance(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	StructuralAllowance Allowance) {
	if (!Replication->HasPendingRelevance(Connection)) return false;
	auto Produced = Replication->ProducePendingRelevance(Connection, Allowance.Transitions, Pass.SimulationTick,
		PeerValue.Limits.MaximumReliableMessageBytes, Allowance.FrameBytes);
	if (DeferStructuralCandidate(Pass, Connection, PeerValue, Produced)) return true;
	if (Produced.Succeeded() && Produced.Frame) {
		if (SubmitStructural(Pass, Connection, PeerValue, Produced)) {
			Pass.RecordTransitions(PeerValue, Produced.SelectedTransitions);
			PeerValue.PreferPendingRelevance = false;
		}
		return true;
	}
	if (Produced.Error == "No replication relevance changes are available") return false;
	PendingPeerFailures.try_emplace(
		Connection,
		DisconnectInfo{
			DisconnectReason::ResourceExhaustion,
			"[Replication:StructuralScheduler] " + Produced.Error,
		}
	);
	return true;
}

bool PrepareStructuralJournal(StructuralPass &Pass, ConnectionId Connection, Peer &PeerValue,
	StructuralAllowance Allowance) {
	auto &JournalConsumed = PeerValue.JournalRecordsConsumedThisStep;
	const auto JournalAllowance = std::min(
		Configuration.StructuralReplication.MaximumJournalRecordsPerPeerTick - JournalConsumed,
		Configuration.StructuralReplication.MaximumJournalRecordsPerTick - Pass.GlobalJournalConsumed);
	if (JournalAllowance == 0) {
		if (Replication->GetJournalLag(Connection) != 0) SaturatingAdd(Metrics.JournalBudgetDeferrals, 1);
		return false;
	}
	auto Produced = Replication->ProduceIncremental(Connection, Allowance.Transitions,
		PeerValue.Limits.MaximumReliableMessageBytes, JournalAllowance, Allowance.FrameBytes);
	JournalConsumed += Produced.JournalRecordsExamined;
	Pass.GlobalJournalConsumed += Produced.JournalRecordsExamined;
	if (DeferStructuralCandidate(Pass, Connection, PeerValue, Produced)) return true;
	if (Produced.JournalRecordsExamined != 0) {
		Pass.LastServicedConnection = Connection;
		Pass.LastJournalServicedConnection = Connection;
	}
	if (Produced.Succeeded() && Produced.Frame) {
		if (SubmitStructural(Pass, Connection, PeerValue, Produced)) {
			Pass.RecordTransitions(PeerValue, Produced.SelectedTransitions);
			PeerValue.PreferPendingRelevance = true;
		}
		return true;
	}
	if (Produced.Error == "No replication changes are available" ||
		Produced.Error == "No relevant replication changes are available")
		return false;
	PendingPeerFailures.try_emplace(
		Connection,
		DisconnectInfo{
			DisconnectReason::ResourceExhaustion,
			"[Replication:StructuralScheduler] " + Produced.Error,
		}
	);
	return true;
}

bool ProduceStructuralFrames(StructuralPass &Pass) {
	const auto &StructuralConnections = StructuralConnectionsScratch;
	// A deferred bootstrap must not repeatedly miss its turn behind an
	// already-ready peer's bulk journal. Reserve up to a quarter of the
	// existing global cap, then run the ordinary rotating pass unchanged.
	for (const bool BootstrapOnly : {true, false}) {
		if (BootstrapOnly && !Pass.HasPendingBootstrap) continue;
		const auto GlobalLimit = Configuration.StructuralReplication.MaximumTransitionsPerTick;
		const auto BootstrapLimit = GlobalLimit - GlobalLimit / 4 >= Configuration.StructuralReplication.PeerQuantum
			? GlobalLimit / 4 : 0;
		const auto PassLimit = BootstrapOnly ? BootstrapLimit : GlobalLimit;
		Pass.MadeProgress = true;
		while (Pass.MadeProgress && Pass.GlobalConsumed < PassLimit) {
			Pass.MadeProgress = false;
			for (const auto Connection : StructuralConnections) {
				if (PendingSessionFailure) { (void)DrainFailures(); return false; }
				auto Peer = Peers.find(Connection);
				if (Peer == Peers.end() || PendingPeerFailures.contains(Connection)) continue;
				if (Peer->second.ByteDeferredThisStep) continue;
				if (BootstrapOnly && Peer->second.Phase != PeerPhase::BootstrapPending) continue;
				const auto Consumed = Peer->second.StructuralTransitionsConsumedThisStep;
				if (Consumed >= Configuration.StructuralReplication.MaximumTransitionsPerPeerTick) continue;
				const auto Allowance = std::min({
					Configuration.StructuralReplication.PeerQuantum,
					Configuration.StructuralReplication.MaximumTransitionsPerPeerTick - Consumed,
					PassLimit - Pass.GlobalConsumed,
				});
				if (Allowance == 0) break;
				std::size_t AvailableFrameBytes = MaximumReplicationFrameBytes;
				if (ByteAdmission) {
					if (!Replication->HasPendingStructuralWork(Connection)) {
						if (!ByteAdmission->NoWork(Connection, true, ServiceTime())) {
							FailSession({DisconnectReason::ResourceExhaustion, "Reliable source-empty clock/ownership failed"}); return false;
						}
						continue;
					}
					if (!RefreshStructuralService(Connection, Peer->second, true)) {
						if (PendingSessionFailure) { (void)DrainFailures(); return false; }
						continue;
					}
					if (IsPooled() && !UpdateOrdinaryFunding()) {
						FailSession({DisconnectReason::TransportFailure, "Pooled ordinary funding became invalid"}); return false;
					}
					const auto Bytes = ByteAdmission->Allowance(Connection, ServiceTime());
					if (Bytes < 36 + ReliableServiceEnvelopeBytes) continue;
					AvailableFrameBytes = static_cast<std::size_t>(Bytes - ReliableServiceEnvelopeBytes);
				}
				const StructuralAllowance Budget{Allowance, AvailableFrameBytes};
				auto &PeerValue = Peer->second;
				if (PeerValue.Phase == PeerPhase::BootstrapPending) {
					PrepareStructuralBootstrap(Pass, Connection, PeerValue, Budget);
					continue;
				}
				if (PeerValue.PreferPendingRelevance) {
					if (PrepareStructuralRelevance(Pass, Connection, PeerValue, Budget)) continue;
					if (PrepareStructuralJournal(Pass, Connection, PeerValue, Budget)) continue;
				} else {
					if (PrepareStructuralJournal(Pass, Connection, PeerValue, Budget)) continue;
					if (PrepareStructuralRelevance(Pass, Connection, PeerValue, Budget)) continue;
				}
				// No frame can mean exhausted journal allowance or unfinished
				// planning. Neither may erase the exact candidate or fair wait.
				if (ByteAdmission) {
					if (!Replication->HasPendingStructuralWork(Connection)) {
						if (!ByteAdmission->NoWork(Connection, true, ServiceTime())) {
							FailSession({DisconnectReason::ResourceExhaustion, "Reliable source-empty clock/ownership failed"}); return false;
						}
					} else ByteAdmission->DeferSource(Connection);
				}
			}
		}
	}
	return true;
}

void AdvanceSkippedJournalRecords(StructuralPass &Pass) {
	const auto &StructuralConnections = StructuralConnectionsScratch;
	// Complete READY batches can keep the operation budget saturated for
	// many ticks. Preserve independent progress for journal prefixes that
	// provably cannot emit structural work, under the unchanged read caps.
	if (ByteAdmission || Pass.GlobalConsumed >= Configuration.StructuralReplication.MaximumTransitionsPerTick) {
		const auto JournalStart = Pass.JournalStartConnection
			? static_cast<std::size_t>(std::ranges::find(StructuralConnections, *Pass.JournalStartConnection) - StructuralConnections.begin())
			: std::size_t{0};
		for (std::size_t Offset = 0; Offset < StructuralConnections.size(); ++Offset) {
			const auto Connection = StructuralConnections[(JournalStart + Offset) % StructuralConnections.size()];
			if (Pass.GlobalJournalConsumed >= Configuration.StructuralReplication.MaximumJournalRecordsPerTick) break;
			auto Peer = Peers.find(Connection);
			if (Peer == Peers.end() || PendingPeerFailures.contains(Connection) ||
				Peer->second.Phase == PeerPhase::TransportConnected || Peer->second.Phase == PeerPhase::BootstrapPending) continue;
			auto &Consumed = Peer->second.JournalRecordsConsumedThisStep;
			const auto Allowance = std::min(Configuration.StructuralReplication.MaximumJournalRecordsPerPeerTick - Consumed,
				Configuration.StructuralReplication.MaximumJournalRecordsPerTick - Pass.GlobalJournalConsumed);
			if (!Allowance) continue;
			auto Produced = Replication->ProduceIncremental(Connection, 0, Peer->second.Limits.MaximumReliableMessageBytes, Allowance);
			Consumed += Produced.JournalRecordsExamined;
			Pass.GlobalJournalConsumed += Produced.JournalRecordsExamined;
			if (Produced.JournalRecordsExamined) Pass.LastJournalServicedConnection = Connection;
			if (Produced.Error != "No replication changes are available" && Produced.Error != "No relevant replication changes are available")
				PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::ResourceExhaustion,
					"[Replication:StructuralScheduler] " + Produced.Error});
		}
	}
}

void FinishStructuralPass(const StructuralPass &Pass) {
	const auto &StructuralConnections = StructuralConnectionsScratch;
	if (ByteAdmission) ByteAdmission->EndStep();
	if (!StructuralConnections.empty()) {
		if (IsPooled()) {
			// Slot opportunity rotates only after accepted work. A shadow
			// journal reader must not redirect the next free structural slot.
			if (Pass.LastGrantedConnection) {
				auto Last = std::ranges::find(StructuralConnections, *Pass.LastGrantedConnection);
				StructuralFairnessCursor = ++Last == StructuralConnections.end() ? StructuralConnections.front() : *Last;
			}
			if (Pass.LastJournalServicedConnection) {
				auto Last = std::ranges::find(StructuralConnections, *Pass.LastJournalServicedConnection);
				StructuralJournalFairnessCursor = ++Last == StructuralConnections.end() ? StructuralConnections.front() : *Last;
			}
		} else {
			auto Last = Pass.LastServicedConnection
				? std::ranges::find(StructuralConnections, *Pass.LastServicedConnection) : StructuralConnections.begin();
			// Coalesced/skipped records consume service even with no frame.
			// Continue after the last reader when the journal budget binds.
			if (Pass.GlobalJournalConsumed >= Configuration.StructuralReplication.MaximumJournalRecordsPerTick &&
				Pass.LastJournalServicedConnection)
				Last = std::ranges::find(StructuralConnections, *Pass.LastJournalServicedConnection);
			if (Last == StructuralConnections.end() || ++Last == StructuralConnections.end())
				StructuralFairnessCursor = StructuralConnections.front();
			else
				StructuralFairnessCursor = *Last;
		}
	}
	if (Pass.GlobalConsumed >= Configuration.StructuralReplication.MaximumTransitionsPerTick &&
		Replication->HasPendingStructuralWork())
		Replication->RecordGlobalBudgetExhaustion();
	Metrics.StructuralMaximumTransitionsSelectedPerTick = std::max<std::uint64_t>(
		Metrics.StructuralMaximumTransitionsSelectedPerTick, Pass.GlobalConsumed
	);
	SaturatingAdd(Metrics.JournalRecordsExamined, Pass.GlobalJournalConsumed);
	Metrics.JournalRecordsPerTickHighWater = std::max<std::uint64_t>(Metrics.JournalRecordsPerTickHighWater, Pass.GlobalJournalConsumed);
	Metrics.JournalBacklogRecords = 0;
	Metrics.JournalOldestBacklogEpisodeAgeTicks = 0;
	Metrics.JournalStagingBytes = Peers.size() * (sizeof(std::size_t) + sizeof(std::optional<std::uint64_t>));
	for (const auto Connection : StructuralConnections) {
		auto Peer = Peers.find(Connection);
		if (Peer != Peers.end()) {
			Metrics.JournalRecordsPerPeerTickHighWater = std::max<std::uint64_t>(
				Metrics.JournalRecordsPerPeerTickHighWater, Peer->second.JournalRecordsConsumedThisStep);
			const auto Lag = Replication->GetJournalLag(Connection);
			runtime_detail::MaximumWork(runtime_detail::WorkCounter::JournalLagAfterServiceMaximum, Lag);
			SaturatingAdd(Metrics.JournalBacklogRecords, Lag);
			auto &PendingSince = Peer->second.JournalPendingSinceTick;
			if (Lag == 0) PendingSince.reset();
			else {
				if (!PendingSince) PendingSince = Pass.SimulationTick;
				Metrics.JournalOldestBacklogEpisodeAgeTicks = std::max(Metrics.JournalOldestBacklogEpisodeAgeTicks,
					Pass.SimulationTick >= *PendingSince ? Pass.SimulationTick - *PendingSince : 0);
			}
		}
		if (Peer == Peers.end() || PendingPeerFailures.contains(Connection) ||
			!Peer->second.StructuralSubmittedThisStep)
			continue;
		auto Flushed = Peer->second.SendAllowance.Flush(Scheduler, Connection, Peer->second.Limits);
		if (auto Failure = SchedulerFlushFailure(Flushed))
			PendingPeerFailures.try_emplace(Connection, std::move(*Failure));
	}
	Metrics.JournalBacklogRecordsHighWater = std::max(Metrics.JournalBacklogRecordsHighWater, Metrics.JournalBacklogRecords);
	Metrics.JournalMaximumBacklogEpisodeAgeTicks = std::max(Metrics.JournalMaximumBacklogEpisodeAgeTicks, Metrics.JournalOldestBacklogEpisodeAgeTicks);
}

bool CompleteStructuralAdmission() {
	if (!IsPooled()) return true;
	for (auto &[Connection, PeerValue] : Peers) {
		if (PeerValue.Phase != PeerPhase::Ready || PendingPeerFailures.contains(Connection)) continue;
		const bool WorkReady = Replication->HasPendingRelevance(Connection) ||
			Replication->IsPlanningReady(Connection) || Replication->GetJournalLag(Connection) != 0;
		const auto CompletedAt = ServiceTime();
		const auto ExecutionBefore = detail::ActivePooledService && detail::ActivePooledService->CaptureExecution
			? detail::CapturePooledExecution(PeerValue.ReliableFeedback) : detail::PooledExecutionState{};
		const bool Fits = PeerValue.ReliableFeedback.CompleteAdmissionOpportunity(CompletedAt, WorkReady);
		const auto Accepted = detail::ReliableServiceFeedbackAccess::Accepted(Scheduler, Connection);
		if (!Accepted) {
			RecordPooledExecutionWithoutAcceptance(Connection, PeerValue.ReliableFeedback,
				detail::PooledObservationPoint::AdmissionComplete, ExecutionBefore, CompletedAt, WorkReady);
			FailSession({DisconnectReason::TransportFailure, "[Network:PooledService] Completed opportunity lost acceptance accounting"});
			return false;
		}
		const auto Result = PeerValue.ReliableFeedback.Observe(Connection, *Accepted, {}, CompletedAt,
			ByteAdmission->DebtToken(Connection), ByteAdmission->Debt(Connection));
		RecordPooledObservation(Connection, *Accepted, {}, Result, CompletedAt,
			detail::PooledObservationPoint::AdmissionComplete, ExecutionBefore, !Fits, WorkReady);
		if (!Fits)
			PendingPeerFailures.try_emplace(Connection, DisconnectInfo{DisconnectReason::TransportFailure,
				"[Network:PooledService] Structural retirement or completed admission opportunity exceeded its product budget"});
	}
	return true;
}

bool ServiceStructuralFrames(std::uint64_t SimulationTick) {
	if (!BeginStructuralAdmission()) return false;
	StructuralPass Pass{};
	Pass.SimulationTick = SimulationTick;
	PrepareStructuralPass(Pass);
	if (!ProduceStructuralFrames(Pass)) return false;
	AdvanceSkippedJournalRecords(Pass);
	FinishStructuralPass(Pass);
	return CompleteStructuralAdmission() && DrainFailures();
}
