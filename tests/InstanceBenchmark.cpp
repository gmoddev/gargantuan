// Manual Release comparison. No timing threshold participates in CTest.
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"

#ifdef GARGANTUAN_INSTANCE_ALLOCATION_PROBE
#include "BenchmarkAllocationProbe.hpp"
#endif

#include <chrono>
#include <cstddef>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
	using namespace gargantuan;
	using Clock = std::chrono::steady_clock;

	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	// Return observable work, including hits on the expected object. The
	// untimed warmup executes the same number of operations as each sample.
	constexpr int Samples = 5;
	void Measure(std::string_view Name, int Count, auto Operation) {
		for (int Sample = 0; Sample <= Samples; ++Sample) {
			int Completed = 0;
#ifdef GARGANTUAN_INSTANCE_ALLOCATION_PROBE
			BenchmarkAllocationProbe::Counts Totals;
			{
				BenchmarkAllocationProbe::Scope Probe(Totals);
				for (int Index = 0; Index < Count; ++Index) Completed += Operation(Index);
			}
#else
			const auto Start = Clock::now();
			for (int Index = 0; Index < Count; ++Index) Completed += Operation(Index);
			const auto Elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - Start);
#endif
			if (Completed != Count) throw std::runtime_error("Unexpected result in " + std::string(Name));
#ifdef GARGANTUAN_INSTANCE_ALLOCATION_PROBE
			if (Sample) std::cout << "[Instance:Allocations] " << Name << ' ' << Sample << ' '
				<< Completed << ' ' << Totals.Calls << ' ' << Totals.Bytes << '\n';
#else
			if (Sample) std::cout << "[Instance:Benchmark] " << Name << ' ' << Sample << ' '
				<< Completed << ' ' << Elapsed.count() << '\n';
#endif
		}
	}

	auto AddFolder(const std::shared_ptr<Instance> &Parent) {
		auto Child = std::make_shared<Folder>();
		Child->SetParent(Parent);
		return Child;
	}

	void Queries() {
		auto Root = std::make_shared<Folder>();
		auto Direct = AddFolder(Root);
		Direct->SetName("Direct");
		for (int Index = 0; Index < 12; ++Index) {
			auto Branch = AddFolder(Root);
			for (int Depth = 0; Depth < 7; ++Depth) Branch = AddFolder(Branch);
		}
		auto Target = std::make_shared<Part>();
		const std::string Name = "LastMatchingDescendant";
		Target->SetName(Name);
		Target->SetParent(Root->GetDescendants().back());
		Measure("DirectName", 500'000, [&](int) { return Root->FindFirstChild("Direct", false) == Direct; });
		Measure("DirectClass", 100'000, [&](int) { return Root->FindFirstChildWhichIsA("Folder", false) == Direct; });
		Measure("RecursiveName", 8'000, [&](int) { return Root->FindFirstDescendant(Name) == Target; });
		Measure("MissingName", 20'000, [&](int) { return !Root->FindFirstDescendant("Missing"); });
		Measure("ExactClass", 2'000, [&](int) { return Root->FindFirstDescendantOfClass("Part") == Target; });
		Measure("InheritedClass", 2'000, [&](int) { return Root->FindFirstDescendantWhichIsA("BasePart") == Target; });
		Measure("AncestorMiss", 20'000, [&](int) { return !Target->FindFirstAncestorWhichIsA("BasePart"); });
		Measure("Descendants", 10'000, [&](int) { return Root->GetDescendants().size() == 98; });
	}

	void Writes() {
		auto World = std::make_shared<DataModel>();
		auto Target = AddFolder(World);
		const auto Id = Target->GetObjectId();
		Measure("PublishedId", 500'000, [&](int) { return Target->GetObjectId() == Id; });
		Measure("NativeName", 20'000, [&](int Index) {
			Target->SetName(Index % 2 ? "A" : "B");
			return Target->GetName() == (Index % 2 ? "A" : "B");
		});
		Require(Target->PropertyChangedSignals.empty(), "unobserved writes allocated signals");
		int Calls = 0;
		auto Connection = Target->GetPropertyChangedSignal("Name")->Connect([&](auto) { ++Calls; });
		const WireValue A = std::string("A"), B = std::string("B");
		constexpr int WritesPerSample = 10'000;
		Measure("ObservedWireName", WritesPerSample, [&](int Index) {
			return Target->ApplyPropertyWireMutation("Name", Index % 2 ? A : B) == MutationStatus::Success;
		});
		Connection->Disconnect();
		Require(Calls == (Samples + 1) * WritesPerSample, "missing property callbacks");

		for (int Index = 0; Index < 16; ++Index)
			Require(Target->ApplyAttributeMutation("Key" + std::to_string(Index), WireValue(Index)) ==
				MutationStatus::Success, "attribute fixture failed");
		const auto Scope = World->GetObjectId();
		const auto Before = ChangeJournal::Get().CreateCursor(Scope);
		Measure("EqualAttribute16", 12'000, [&](int) {
			return Target->ApplyAttributeMutation("Key8", WireValue(8)) == MutationStatus::Success;
		});
		Measure("MissingAttribute16", 12'000, [&](int) {
			return Target->ApplyAttributeMutation("Missing", std::nullopt) == MutationStatus::Success;
		});
		Require(ChangeJournal::Get().Read(Before).Records.empty(), "no-op attribute published a change");
		constexpr int Changes = 1'000;
		Measure("ChangeAttribute16", Changes, [&](int Index) {
			return Target->ApplyAttributeMutation("Key8", WireValue(Index % 2)) == MutationStatus::Success;
		});
		Require(ChangeJournal::Get().CreateCursor(Scope).NextSequence == Before.NextSequence + (Samples + 1) * Changes &&
			Target->GetAttributeValue("Key8") == WireValue(1), "attribute commit count or final state changed");

		int AttributeCalls = 0;
		auto AttributeConnection = Target->GetAttributeSignal("Key8")->Connect([&](auto) { ++AttributeCalls; });
		const auto Observed = ChangeJournal::Get().CreateCursor(Scope);
		Measure("ObservedAttribute16", Changes, [&](int Index) {
			return Target->ApplyAttributeMutation("Key8", WireValue(Index % 2)) == MutationStatus::Success;
		});
		AttributeConnection->Disconnect();
		Require(AttributeCalls == (Samples + 1) * Changes &&
			ChangeJournal::Get().CreateCursor(Scope).NextSequence == Observed.NextSequence + AttributeCalls &&
			Target->GetAttributeValue("Key8") == WireValue(1), "observed attribute delivery or commit changed");
	}

	void Hierarchy() {
		auto World = std::make_shared<DataModel>();
		auto A = AddFolder(World);
		auto B = AddFolder(World);
		auto Root = AddFolder(A);
		for (int Index = 0; Index < 7; ++Index) AddFolder(Root);
		Root->MarkPersistenceSubtreeArchivable();
		int Added = 0;
		auto Observer = World->DescendantAdded->Connect([&](const auto &) { ++Added; });
		constexpr int Moves = 2'000;
		Measure("Reparent8", Moves, [&](int Index) {
			const auto &Parent = Index % 2 ? A : B;
			Root->SetParent(Parent);
			return Root->GetParent() == Parent;
		});
		Observer->Disconnect();
		Require(Added == (Samples + 1) * Moves * 8, "descendant count changed");

		const auto Owned = World->GetOwnedInstanceCount();
		Measure("AdoptDestroy8", 500, [&](int) {
			auto Group = std::make_shared<Folder>();
			for (int Index = 0; Index < 7; ++Index) AddFolder(Group);
			Group->SetParent(A);
			Group->Destroy();
			return Group->GetDestroyed() && Group->GetChildren().empty() && World->GetOwnedInstanceCount() == Owned;
		});
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		Measure("Clone8", 150, [&](int) {
			auto Copy = Root->Clone();
			return !Copy->GetDataModel() && Copy->GetChildren().size() == 7;
		});
		Require(ChangeJournal::Get().Read(Cursor).Records.empty(), "clone published into the original scope");
	}
}

int main() {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		Queries();
		Writes();
		Hierarchy();
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Instance:Benchmark] " << Error.what() << '\n';
		return 1;
	}
}
