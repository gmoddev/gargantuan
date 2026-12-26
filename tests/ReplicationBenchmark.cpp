#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/network/ReplicaApplier.hpp"
#include "gargantuan/network/ReplicationCoordinator.hpp"
#include "gargantuan/network/ReplicationTransport.hpp"
#include "gargantuan/network/Transport.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "../src/runtime/RuntimeWorkDiagnostics.hpp"

#include <array>
#include <chrono>
#include <iostream>
#include <span>
#include <string_view>
#include <vector>

namespace {
	using namespace gargantuan;
	using namespace gargantuan::network;

	class MeasuringTransport final : public IGameTransport {
	  public:
		TransportOperationResult Start(const TransportStartConfiguration &) override {
			return {.Status = TransportOperationStatus::Succeeded};
		}
		TransportOperationResult Stop(DisconnectInfo Information) override {
			return {.Status = TransportOperationStatus::Succeeded, .TerminalDisconnect = std::move(Information)};
		}
		TransportOperationResult Disconnect(ConnectionId, DisconnectInfo Information) override {
			return {.Status = TransportOperationStatus::Succeeded, .TerminalDisconnect = std::move(Information)};
		}
		TransportOperationResult Send(const NetworkMessageIntent &Message) override {
			Bytes += Message.Payload().size();
			++Messages;
			return {.Status = TransportOperationStatus::Succeeded};
		}
		std::size_t PollEvents(std::span<TransportEvent>) override {
			return 0;
		}
		std::optional<std::size_t> GetAvailableDatagramBytes(ConnectionId) const override {
			return 1200;
		}
		std::optional<NetworkStatistics> GetStatistics(ConnectionId) const override {
			return std::nullopt;
		}
		std::size_t Bytes = 0;
		std::size_t Messages = 0;
	};

	double Milliseconds(auto Start, auto End) {
		return std::chrono::duration<double, std::milli>(End - Start).count();
	}

	bool RunJournalRead() {
		auto World = std::make_shared<DataModel>();
		auto &Journal = ChangeJournal::Get();
		const auto Scope = World->GetObjectId();
		const auto Cursor = Journal.CreateCursor(Scope);
		const std::string Name(24 * 1024, 'N');
		for (std::size_t Index = 0; Index < 4'096; ++Index)
			(void)Journal.Commit(Scope, Scope, PropertyUpdatedChange{"Name", Name, true});
		const auto PinnedStart = std::chrono::steady_clock::now();
		auto Pinned = Journal.ReadPinned(Cursor, 4'096);
		const auto PinnedEnd = std::chrono::steady_clock::now();
		const auto CopiedStart = std::chrono::steady_clock::now();
		auto Copied = Journal.Read(Cursor, 4'096);
		const auto CopiedEnd = std::chrono::steady_clock::now();
		if (Pinned.Records.size() != 4'096 || Copied.Records.size() != 4'096 ||
			Pinned.Cursor.NextSequence != Copied.Cursor.NextSequence) return false;
		std::cout << "[Replication:JournalRead] records=4096 value_bytes=" << Name.size()
			<< " pinned_ms=" << Milliseconds(PinnedStart, PinnedEnd)
			<< " copied_ms=" << Milliseconds(CopiedStart, CopiedEnd) << '\n';
		return true;
	}

	bool MeasureUpdate(ReplicaApplier &Applier, const ReplicationFrame &Frame, std::size_t Count,
		std::size_t Trial, bool Transactions, std::string_view Shape, bool Parts = false) {
		std::vector<std::byte> Bytes;
		if (Transactions) {
			auto Encoded = EncodeReplicationFrame(Frame);
			if (!Encoded) return false;
			Bytes = std::move(*Encoded);
		}
		const auto Before = Applier.GetMetrics();
		runtime_detail::WorkSample Sample{};
		const auto Started = std::chrono::steady_clock::now();
		ReplicaApplyResult Applied;
		{
			runtime_detail::WorkCapture Capture(&Sample);
			Applied = Transactions ? Applier.ApplyBytes(Bytes) : Applier.ApplyFrame(Frame);
		}
		const auto Ended = std::chrono::steady_clock::now();
		if (!Applied.Succeeded() || Applied.AppliedOperations != Frame.Operations.size()) {
			std::cerr << "[Replication:Benchmark] " << Applied.Message << '\n';
			return false;
		}
		const auto &After = Applier.GetMetrics();
		auto Counter = [&](runtime_detail::WorkCounter Value) { return Sample.Counters[static_cast<std::size_t>(Value)]; };
		std::cout << (Parts ? "[Replication:Part]" : Transactions ? "[Replication:Transaction]" : "[Replication:IncrementalScaling]")
			<< " objects=" << Count + 1 << " trial=" << Trial
			<< " removal=" << (Shape == "batch-remove" || Shape == "remove")
			<< " operations=" << Frame.Operations.size() << " totalMs=" << Milliseconds(Started, Ended)
			<< " copyMs=" << (After.CandidateCopyNanoseconds - Before.CandidateCopyNanoseconds) / 1e6
			<< " semanticMs=" << (After.SemanticValidationNanoseconds - Before.SemanticValidationNanoseconds) / 1e6
			<< " preflightMs=" << (After.ValidationLoadNanoseconds - Before.ValidationLoadNanoseconds) / 1e6
			<< " liveMs=" << (After.LiveApplyNanoseconds - Before.LiveApplyNanoseconds) / 1e6
			<< " copied=" << Counter(runtime_detail::WorkCounter::ClientCopiedIdentities)
			<< " indexed=" << Counter(runtime_detail::WorkCounter::ClientIndexedIdentities)
			<< " preflightObjects=" << Counter(runtime_detail::WorkCounter::ClientPreflightIdentities)
			<< " receiverVisits=" << Counter(runtime_detail::WorkCounter::ClientReceiverVisits)
			<< " removalVisits=" << Counter(runtime_detail::WorkCounter::ClientRemovalVisits);
		if (Transactions)
			std::cout << " shape=" << Shape << " bytes=" << Bytes.size()
				<< " parentingMs=" << (After.ValidationLoad.ParentingNanoseconds -
					Before.ValidationLoad.ParentingNanoseconds) / 1e6
				<< " decodeMs=" << Sample[static_cast<std::size_t>(runtime_detail::WorkPhase::ClientDecode)].Nanoseconds / 1e6;
		const auto &Old = Before.ValidationLoad;
		const auto &New = After.ValidationLoad;
		std::cout << " validationMs=" << (New.ValidationNanoseconds - Old.ValidationNanoseconds) / 1e6
			<< " constructionMs=" << (New.ConstructionNanoseconds - Old.ConstructionNanoseconds) / 1e6
			<< " propertiesMs=" << (New.PropertiesNanoseconds - Old.PropertiesNanoseconds) / 1e6
			<< " releaseMs=" << Sample[static_cast<std::size_t>(runtime_detail::WorkPhase::ReplicaPreflightRelease)].Nanoseconds / 1e6
			<< '\n';
		return true;
	}

	// Compare one changed scalar with the same property on 128 distinct
	// objects. Touch the last object first to exercise non-snapshot order.
	bool RunPropertyPreflight(std::size_t Count) {
		auto World = std::make_shared<DataModel>();
		std::vector<ObjectId> Ids;
		for (std::size_t Index = 0; Index < Count; ++Index) {
			auto Value = std::make_shared<Part>();
			Value->SetParent(World);
			Ids.push_back(Value->GetObjectId());
		}
		const auto Epoch = ReplicationEpoch(1);
		ReplicationCoordinator Coordinator(World);
		const auto Baseline = Coordinator.AddPeer({1, 1}, Epoch);
		ReplicaApplier Applier;
		if (!Baseline.Succeeded() || !Applier.ApplyFrame(*Baseline.Frame).Succeeded()) return false;
		for (const auto Width : {1u, 128u}) {
			for (std::size_t Trial = 0; Trial < 10; ++Trial) {
				const float Expected = Trial % 2 ? 0.25f : 0.75f;
				ReplicationFrame Frame{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
					Epoch, Applier.GetNextSequence()};
				for (std::size_t Index = 0; Index < Width; ++Index)
					Frame.Operations.push_back({Epoch, PropertyReplicationUpdate{
						Ids[Count - 1 - Index], "Transparency", WireFloat{Expected}}});
				if (!MeasureUpdate(Applier, Frame, Count, Trial, true, Width == 1 ? "single" : "many", true))
					return false;
				for (std::size_t Index = 0; Index < Width; ++Index) {
					auto Value = std::dynamic_pointer_cast<Part>(Applier.Resolve(Ids[Count - 1 - Index]));
					if (!Value || Value->GetTransparency() != Expected) return false;
				}
			}
		}
		Applier.Reset();
		World->Destroy();
		return true;
	}

	bool RunIncrementalScaling(std::size_t Count, bool Transactions) {
		std::vector<ObjectId> Leaves;
		auto World = std::make_shared<DataModel>();
		std::shared_ptr<Folder> Target;
		for (std::size_t Index = 0; Index < Count; ++Index) {
			auto Object = std::make_shared<Folder>();
			Object->SetName("FixedWidthName");
			Object->SetParent(World);
			Target = Object;
			if (Transactions) Leaves.push_back(Object->GetObjectId());
		}
		ReplicationCoordinator Coordinator(World);
		auto Baseline = Coordinator.AddPeer({1, 1}, ReplicationEpoch(1));
		ReplicaApplier Applier;
		if (!Baseline.Succeeded() || !Applier.ApplyFrame(*Baseline.Frame).Succeeded()) return false;
		const auto Id = Target->GetObjectId();
		const auto Epoch = Applier.GetEpoch();
		for (std::size_t Trial = 0; Trial <= (Transactions ? 32u : 10u); ++Trial) {
			ReplicationFrame Frame{ReplicationProtocolVersion, ReplicationMessageKind::Incremental,
				Epoch, Applier.GetNextSequence()};
			const char *Shape = "change";
			if (!Transactions && Trial == 10) {
				Shape = "remove";
				Frame.Operations.push_back({Epoch, DestroyReplication{Id}});
			} else if (Transactions && Trial == 32) {
				Shape = "batch-remove";
				for (std::size_t Index = 0; Index < 32; ++Index)
					Frame.Operations.push_back({Epoch, DestroyReplication{Leaves[Index]}});
			} else if (Transactions && Trial == 31) {
				Shape = "reparent";
				Frame.Operations.push_back({Epoch, ReparentReplication{Id, Leaves[Count - 2]}});
			} else {
				const bool Repeat = Trial >= 10;
				const bool Batch = Trial >= 20;
				if (Repeat) Shape = Batch ? "repeat-batch" : "repeat";
				const std::string Name = !Repeat && Trial % 2 == 0 ? "ChangedNameAA" : "ChangedNameBB";
				Frame.Operations.assign(Batch ? 512 : 1, {Epoch, PropertyReplicationUpdate{Id, "Name", Name}});
			}
			if (!MeasureUpdate(Applier, Frame, Count, Trial, Transactions, Shape)) return false;
		}
		Applier.Reset();
		World->Destroy();
		return true;
	}

	bool Run(std::size_t Count) {
		auto Game = std::make_shared<DataModel>();
		Game->SetName("BenchmarkWorld");
		for (std::size_t Index = 0; Index < Count; ++Index) {
			auto Child = std::make_shared<Folder>();
			Child->SetName("Object" + std::to_string(Index));
			Child->SetParent(Game);
		}
		const ConnectionId Connection{1, 1};
		const auto StartGenerate = std::chrono::steady_clock::now();
		ReplicationCoordinator Coordinator(Game);
		auto Baseline = Coordinator.AddPeer(Connection, ReplicationEpoch(1));
		const auto EndGenerate = std::chrono::steady_clock::now();
		if (!Baseline.Succeeded()) {
			std::cerr << Baseline.Error << '\n';
			return false;
		}
		const auto StartEncode = std::chrono::steady_clock::now();
		auto Bytes = EncodeReplicationFrame(*Baseline.Frame);
		const auto EndEncode = std::chrono::steady_clock::now();
		if (!Bytes) {
			std::cerr << Bytes.error().Format() << '\n';
			return false;
		}
		const auto StartDecode = std::chrono::steady_clock::now();
		auto Decoded = DecodeReplicationFrame(*Bytes);
		const auto EndDecode = std::chrono::steady_clock::now();
		if (!Decoded) {
			std::cerr << Decoded.error().Format() << '\n';
			return false;
		}
		MeasuringTransport Transport;
		NetworkScheduler Scheduler(Transport);
		const auto Limits = NetworkLimits::NativeCeilings();
		Scheduler.RegisterConnection(Connection, Limits);
		const auto StartAdmission = std::chrono::steady_clock::now();
		auto Queued = QueueReplicationFrame(*Baseline.Frame, Connection, Limits, Scheduler);
		auto Flushed = Scheduler.Flush(Connection, SchedulerTickBudget::FromNetworkLimits(Limits));
		const auto EndAdmission = std::chrono::steady_clock::now();
		if (!Queued || !Queued->Accepted() || Flushed.Status != SchedulerFlushStatus::Drained) return false;
		ReplicaApplier Applier;
		const auto StartApply = std::chrono::steady_clock::now();
		auto Applied = Applier.ApplyFrame(*Decoded);
		const auto EndApply = std::chrono::steady_clock::now();
		if (!Applied.Succeeded()) {
			std::cerr << Applied.Message << '\n';
			return false;
		}
		std::cout << "ReplicationBaseline," << Count << ',' << Bytes->size() << ','
				  << Milliseconds(StartGenerate, EndGenerate) << ',' << Milliseconds(StartEncode, EndEncode) << ','
				  << Milliseconds(StartDecode, EndDecode) << ',' << Milliseconds(StartAdmission, EndAdmission) << ','
				  << Milliseconds(StartApply, EndApply) << '\n';
		return true;
	}
}

int main(int ArgumentCount, char **Arguments) {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
	} catch (const std::exception &Error) {
		std::cerr << Error.what() << '\n';
		return 1;
	}
	std::cout << "Workload,Objects,Bytes,GenerateMs,EncodeMs,DecodeMs,SchedulerTransportMs,ApplyMs\n";
	if (ArgumentCount > 1 && std::string_view(Arguments[1]) == "--journal-read") return RunJournalRead() ? 0 : 1;
	if (ArgumentCount == 2 && std::string_view(Arguments[1]) == "--property-preflight") {
		for (const auto Count : {128u, 1024u}) if (!RunPropertyPreflight(Count)) return 1;
		return 0;
	}
	const bool Transactions = ArgumentCount == 2 && std::string_view(Arguments[1]) == "--transaction-scaling";
	if (Transactions || (ArgumentCount > 1 && std::string_view(Arguments[1]) == "--incremental-scaling")) {
		for (const auto Count : {64u, 512u, 2048u, 8192u}) if (!RunIncrementalScaling(Count, Transactions)) return 1;
		return 0;
	}
	if (!Run(1000)) return 1;
	if (ArgumentCount > 1 && std::string_view(Arguments[1]) == "--full" && !Run(10000)) return 1;
	return 0;
}
