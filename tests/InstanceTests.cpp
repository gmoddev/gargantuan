#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Part.hpp"
#include "gargantuan/classes/WeldConstraint.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/runtime/AttributeValidation.hpp"
#include "gargantuan/runtime/ChangeJournal.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include "gargantuan/runtime/ObjectId.hpp"
#include "gargantuan/runtime/ProtocolInput.hpp"
#include "gargantuan/scripting/ScriptSecurity.hpp"

#include <cstddef>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace {
	using namespace gargantuan;
	using Node = std::shared_ptr<Instance>;
	using Nodes = std::vector<Node>;

	void Check(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	template <class Error> void Reject(auto Operation, const char *Message, const char *Reason = nullptr) {
		try {
			Operation();
		} catch (const Error &Failure) {
			if (Reason) Check(std::string(Failure.what()) == Reason, Message);
			return;
		}
		throw std::runtime_error(Message);
	}

	auto Named(std::string Name, const Node &Parent = {}) {
		auto Value = std::make_shared<Folder>();
		Value->SetName(std::move(Name));
		if (Parent) Value->SetParent(Parent);
		return Value;
	}

	void QueryOrder() {
		auto Root = Named("Root");
		auto Branch = Named("Branch", Root);
		auto Nested = std::make_shared<Part>();
		Nested->SetName("Same");
		Nested->SetParent(Branch);
		auto Direct = std::make_shared<Part>();
		Direct->SetName("Same");
		Direct->SetParent(Root);
		const auto Snapshot = Root->GetDescendants();
		Check(Snapshot == Nodes{Branch, Nested, Direct} && Nested->GetAncestors() == Nodes{Branch, Root} &&
			Nested->GetFullName() == "Root.Branch.Same", "snapshot and path order");
		Check(Root->FindFirstChild("Same", std::nullopt) == Direct && Root->FindFirstDescendant("Same") == Nested &&
			Root->FindFirstChildOfClass("Part", false) == Direct && Root->FindFirstDescendantOfClass("Part") == Nested &&
			!Root->FindFirstDescendantOfClass("BasePart") && Root->FindFirstDescendantWhichIsA("BasePart") == Nested,
			"direct, recursive, exact and inherited lookup differ");
		Check(!Root->FindFirstDescendantWhichIsA("Missing") && !Nested->FindFirstAncestorOfClass("Instance") &&
			Nested->FindFirstAncestorWhichIsA("Instance") == Branch && Nested->FindFirstAncestor("Root") == Root &&
			Nested->IsDescendantOf(Root) && !Root->IsAncestorOf(Root) && !Root->IsAncestorOf(nullptr),
			"nearest ancestor, strict ancestry and miss behavior");

		Nodes Observed;
		auto Disconnect = Root->BindDescendants([&](const Node &Value) { Observed.push_back(Value); });
		Nested->SetParent(Root);
		Disconnect();
		Disconnect();
		Named("Later", Root);
		Check(Snapshot == Nodes{Branch, Nested, Direct} && Observed == Nodes{Branch, Nested, Direct, Nested} &&
			Root->FindFirstDescendant("Same") == Direct, "snapshot stability, append order and unbinding");
	}

	void ReparentOrder() {
		auto World = std::make_shared<DataModel>();
		auto Old = Named("Old", World);
		auto Next = Named("Next", World);
		auto Root = Named("R", Old);
		auto A = Named("A", Root);
		auto Leaf = Named("Leaf", A);
		auto B = Named("B", Root);
		const auto Before = World->GetAuthoritativeRevision();
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		std::vector<std::string> Trace;
		Old->ChildRemoved->Connect([&](const Node &Child) {
			const auto Records = ChangeJournal::Get().Read(Cursor).Records;
			Check(Child == Root && Old->GetChildren().empty() && Next->GetChildren() == Nodes{Root} &&
				Root->GetParent() == Next && World->GetAuthoritativeRevision() == Before &&
				Records.size() == 1 && Records.front().Object == Root->GetObjectId() &&
				std::get<ObjectReparentedChange>(Records.front().Payload).Parent == Next->GetObjectId(),
				"removal callback sees installed edge and journal before revision advance");
			Trace.emplace_back("remove");
		});
		Next->ChildAdded->Connect([&](const Node &) { Trace.emplace_back("add"); });
		Old->DescendantRemoved->Connect([&](const Node &Value) { Trace.push_back("-" + Value->GetName()); });
		World->DescendantRemoved->Connect([&](const Node &Value) { Trace.push_back("W-" + Value->GetName()); });
		Next->DescendantAdded->Connect([&](const Node &Value) { Trace.push_back("+" + Value->GetName()); });
		World->DescendantAdded->Connect([&](const Node &Value) { Trace.push_back("W+" + Value->GetName()); });
		for (const auto &Value : Nodes{Root, A, Leaf, B}) {
			Value->AncestryChanged->Connect([&, Name = Value->GetName()](const auto &Event) {
				Check(std::get<0>(Event) == Root && std::get<1>(Event) == Next, "ancestry reports the moved root");
				Trace.push_back("a" + Name);
			});
			Value->GetPropertyChangedSignal("Parent")->Connect([&, Name = Value->GetName()](auto) {
				Trace.push_back("p" + Name);
			});
		}
		Root->SetParent(Next);
		Root->SetParent(Next);
		Check(Trace == std::vector<std::string>{
			"remove", "-R", "-B", "-A", "-Leaf", "W-R", "W-B", "W-A", "W-Leaf",
			"add", "+R", "+B", "+A", "+Leaf", "W+R", "W+B", "W+A", "W+Leaf",
			"aR", "pR", "aA", "pA", "aLeaf", "pLeaf", "aB", "pB"
		}, "separate descendant worklist and ancestry traversal orders");
		Check(World->GetAuthoritativeRevision() == Before + 1 && ChangeJournal::Get().Read(Cursor).Records.size() == 1,
			"same-parent assignment is silent");
	}

	void ReentrantAncestry() {
		auto World = std::make_shared<DataModel>();
		auto First = Named("First", World);
		auto Last = Named("Last", World);
		auto Root = Named("Root", World);
		auto Child = Named("Child", Root);
		std::vector<std::string> Trace;
		Root->AncestryChanged->Connect([&](const auto &Event) {
			const auto &Parent = std::get<1>(Event);
			Trace.push_back(Parent->GetName());
			if (Parent == First) Root->SetParent(Last);
		});
		Root->GetPropertyChangedSignal("Parent")->Connect([&](auto) { Trace.emplace_back("parent"); });
		Child->AncestryChanged->Connect([&](const auto &Event) {
			Check(std::get<0>(Event) == Root && std::get<1>(Event) == Last, "no stale outer descendant notification");
			Trace.emplace_back("child");
		});
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		Root->SetParent(First);
		const auto Records = ChangeJournal::Get().Read(Cursor).Records;
		Check(Trace == std::vector<std::string>{"First", "Last", "parent", "child"} &&
			Root->GetParent() == Last && Child->GetParent() == Root && Records.size() == 2 &&
			std::get<ObjectReparentedChange>(Records[0].Payload).Parent == First->GetObjectId() &&
			std::get<ObjectReparentedChange>(Records[1].Payload).Parent == Last->GetObjectId(),
			"superseding a move preserves both commits but stops the outer ancestry walk");
	}

	void ReentrantParentSignal() {
		auto World = std::make_shared<DataModel>();
		auto Destination = Named("Destination", World);
		auto Outside = Named("Outside", World);
		auto Root = Named("Root", World);
		auto Branch = Named("Branch", Root);
		auto Leaf = Named("Leaf", Branch);
		auto Sibling = Named("Sibling", Root);
		auto Tail = Named("Tail", Root);
		Node Late;
		std::vector<std::string> Trace;
		const auto Watch = [&](const Node &Receiver) {
			Receiver->AncestryChanged->Connect([&, Name = Receiver->GetName()](const auto &Event) {
				Trace.push_back(Name + "/" + std::get<0>(Event)->GetName());
			});
		};
		Watch(Leaf);
		Watch(Sibling);
		Watch(Tail);
		auto Redirect = Branch->GetPropertyChangedSignal("Parent")->Connect([&](auto) {
			if (Branch->GetParent() != Root) return;
			Trace.emplace_back("redirect");
			Branch->SetParent(Outside);
			Sibling->SetParent(Outside);
			Late = Named("Late", Root);
			Watch(Late);
		});

		Root->SetParent(Destination);
		Redirect->Disconnect();
		// Root's edge stays put. The branch changes its own edge during
		// the Parent callback and a different child leaves the old snapshot.
		Check(Trace == std::vector<std::string>{"redirect", "Leaf/Branch", "Sibling/Sibling", "Tail/Root"} &&
			Root->GetChildren() == Nodes{Tail, Late} && Outside->GetChildren() == Nodes{Branch, Sibling},
			"ancestry must recheck local edges and visit only surviving children from the snapshot");
	}

	void ReentrantRemoval() {
		auto World = std::make_shared<DataModel>();
		auto Old = Named("Old", World);
		auto First = Named("First", World);
		auto Last = Named("Last", World);
		auto Root = Named("Root", Old);
		auto Child = Named("Child", Root);
		std::vector<std::string> Trace;
		Old->ChildRemoved->Connect([&](const Node &Value) {
			Check(Value == Root && Value->GetParent() == First, "reentry sees the outer edge");
			Trace.emplace_back("old-");
			Value->SetParent(Last);
		});
		First->ChildRemoved->Connect([&](const Node &) { Trace.emplace_back("first-"); });
		Last->ChildAdded->Connect([&](const Node &) { Trace.emplace_back("last+"); });
		Root->AncestryChanged->Connect([&](const auto &Event) { Trace.push_back(std::get<1>(Event)->GetName()); });
		Child->AncestryChanged->Connect([&](const auto &Event) { Trace.push_back("child:" + std::get<1>(Event)->GetName()); });
		First->ChildAdded->Connect([&](const Node &Value) {
			Check(Value == Root && Value->GetParent() == Last, "outer child notification follows the nested commit");
			Trace.emplace_back("first+");
		});
		First->DescendantAdded->Connect([&](const Node &Value) { Trace.push_back("+" + Value->GetName()); });
		const auto Revision = World->GetAuthoritativeRevision();
		Root->SetParent(First);
		// Child and descendant events finish the captured move. Ancestry
		// delivery checks the live edge and skips the superseded outer move.
		Check(Trace == std::vector<std::string>{"old-", "first-", "last+", "Last", "child:Last", "first+", "+Root", "+Child"} &&
			First->GetChildren().empty() && Last->GetChildren() == Nodes{Root} &&
			World->GetAuthoritativeRevision() == Revision + 2, "nested removal changed outer delivery or revision order");
	}

	void AdoptionAndClone() {
		auto World = std::make_shared<DataModel>();
		const auto Scope = World->GetObjectId();
		auto Root = Named("Root");
		auto First = Named("First", Root);
		auto Last = Named("Last", Root);
		Root->SetDetachedTagsForAdoption({"Z", "A"});
		Check(Root->ApplyAttributeMutation("Count", WireValue(7)) == MutationStatus::Success, "detached attribute");
		Root->MarkPersistenceSubtreeArchivable();
		const auto Count = World->GetOwnedInstanceCount();
		const auto Cursor = ChangeJournal::Get().CreateCursor(Scope);
		Root->SetParent(World);
		const auto Result = ChangeJournal::Get().Read(Cursor);
		std::vector<ObjectId> Created;
		std::vector<std::string> RootChanges;
		auto Sequence = Cursor.NextSequence;
		for (const auto &Record : Result.Records) {
			Check(Record.Scope == Scope && Record.Sequence == Sequence++ &&
				Record.BatchEndSequence == Result.Cursor.NextSequence, "one ordered initial publication batch");
			if (std::holds_alternative<ObjectCreatedChange>(Record.Payload)) Created.push_back(Record.Object);
			if (Record.Object != Root->GetObjectId()) continue;
			if (std::holds_alternative<ObjectCreatedChange>(Record.Payload)) RootChanges.emplace_back("create");
			if (auto *Property = std::get_if<PropertyUpdatedChange>(&Record.Payload)) RootChanges.push_back(Property->PropertyName);
			if (auto *Attribute = std::get_if<AttributeUpdatedChange>(&Record.Payload)) RootChanges.push_back(Attribute->AttributeName);
			if (auto *Parent = std::get_if<ObjectReparentedChange>(&Record.Payload)) {
				Check(Parent->Parent == Scope, "root parent identity");
				RootChanges.emplace_back("parent");
			}
			if (auto *Tag = std::get_if<TagAddedChange>(&Record.Payload)) RootChanges.push_back(Tag->TagName);
		}
		Check(Created == std::vector<ObjectId>{Root->GetObjectId(), First->GetObjectId(), Last->GetObjectId()} &&
			RootChanges == std::vector<std::string>{"create", "Name", "Count", "parent", "A", "Z"} &&
			World->GetOwnedInstanceCount() == Count + 3 && Root->GetDetachedTagsForAdoption().empty(),
			"publication walks insertion order with values before hierarchy and tags");

		int Notifications = 0;
		Root->GetAttributeSignal("Count")->Connect([&](auto) { ++Notifications; });
		auto Copy = Root->Clone();
		Check(!Copy->GetParent() && !Copy->GetDataModel() && Copy->GetObjectId() != Root->GetObjectId() &&
			Copy->GetAttributeValue("Count") == WireValue(7) && Copy->GetChildren().size() == 2 &&
			Copy->GetChildren()[0] != First && Copy->GetChildren()[0]->GetName() == "First" &&
			Copy->GetChildren()[1]->GetName() == "Last" && Copy->GetChildren()[1]->GetParent() == Copy &&
			Copy->GetDetachedTagsForAdoption() == std::vector<std::string>{"A", "Z"}, "independent detached copy");
		Check(Copy->ApplyAttributeMutation("Count", WireValue(8)) == MutationStatus::Success &&
			Root->GetAttributeValue("Count") == WireValue(7) && Notifications == 0 &&
			ChangeJournal::Get().Read(Result.Cursor).Records.empty(), "clone has independent state and no source publication");
		Copy->SetParent(World);
		const auto CopyId = Copy->GetObjectId();
		Copy->SetParent(nullptr);
		Check(Copy->GetObjectId() == CopyId && Copy->GetDataModel() == World &&
			World->Tags.Has(Scope, CopyId, "Z", ScriptSecurityContext::CoreTrusted()) &&
			World->GetOwnedInstanceCount() == Count + 6, "unparent preserves scope, tags and ownership");
		Copy->Destroy();
		Check(!World->Tags.Has(Scope, CopyId, "Z", ScriptSecurityContext::CoreTrusted()) &&
			World->GetOwnedInstanceCount() == Count + 3, "unparented clone retires its subtree once");
	}

	void WideAdoption() {
		auto World = std::make_shared<DataModel>();
		auto Parent = Named("Parent", World);
		const auto InitialCount = World->GetOwnedInstanceCount();
		constexpr std::size_t Count = 1024;
		std::size_t MovedSlots = 0;
		Nodes Expected;
		for (std::size_t Index = 0; Index < Count; ++Index) {
			const auto Capacity = Parent->Children.capacity();
			Expected.push_back(Named("Child", Parent));
			if (Parent->Children.capacity() != Capacity) MovedSlots += Index;
		}
		Check(MovedSlots <= 4 * Count, "first adoption moved too many existing siblings");
		Check(Parent->GetChildren() == Expected && World->GetOwnedInstanceCount() == InitialCount + Count,
			"wide adoption changed sibling order or ownership");
		const auto Capacity = Parent->Children.capacity();
		Expected.back()->Destroy();
		Expected.back() = Named("Replacement", Parent);
		Check(Parent->Children.capacity() == Capacity && Parent->GetChildren() == Expected &&
			World->GetOwnedInstanceCount() == InitialCount + Count, "vacated sibling slot was not reused");
	}

	void TagAdoptionRollback() {
		auto World = std::make_shared<DataModel>();
		auto Parent = Named("Parent", World);
		auto Root = Named("Root");
		auto Stale = Named("Stale", Root);
		auto Live = Named("Live", Root);
		Root->SetDetachedTagsForAdoption({"RootTag"});
		Stale->SetDetachedTagsForAdoption({"StaleTag"});
		Live->SetDetachedTagsForAdoption({"LiveTag"});

		// Force the tag index to reject a membership after the whole subtree
		// has been charged to the destination. Preflight alone cannot test this rollback.
		const auto Id = Stale->GetObjectId();
		ObjectRegistry::Get().Invalidate(Id);
		const auto Scope = World->GetObjectId();
		const auto Cursor = ChangeJournal::Get().CreateCursor(Scope);
		const auto Count = World->GetOwnedInstanceCount();
		const auto Revision = World->GetAuthoritativeRevision();
		int Added = 0;
		auto Connection = Parent->ChildAdded->Connect([&](const Node &) { ++Added; });
		Reject<std::invalid_argument>([&] { Root->SetParent(Parent); }, "expected the failure inside detached tag adoption",
			"Detached tag target is stale or belongs to another DataModel");
		Check(!Root->GetDataModel() && !Live->GetDataModel() && !Stale->GetDataModel() &&
			!Root->GetParent() && Root->GetChildren() == Nodes{Stale, Live} &&
			Stale->GetParent() == Root && Live->GetParent() == Root && Parent->GetChildren().empty() &&
			World->GetOwnedInstanceCount() == Count && World->GetAuthoritativeRevision() == Revision &&
			Added == 0 && ChangeJournal::Get().Read(Cursor).Records.empty(), "failed tag adoption leaked ownership or effects");
		Check(Root->GetDetachedTagsForAdoption() == std::vector<std::string>{"RootTag"} &&
			Stale->GetDetachedTagsForAdoption() == std::vector<std::string>{"StaleTag"} &&
			Live->GetDetachedTagsForAdoption() == std::vector<std::string>{"LiveTag"}, "rollback consumed detached tags");

		Stale->SetParent(nullptr);
		Root->SetParent(Parent);
		Connection->Disconnect();
		const auto Caller = ScriptSecurityContext::CoreTrusted();
		Check(Added == 1 && World->GetOwnedInstanceCount() == Count + 2 &&
			World->Tags.Has(Scope, Root->GetObjectId(), "RootTag", Caller) &&
			World->Tags.Has(Scope, Live->GetObjectId(), "LiveTag", Caller) &&
			!ObjectRegistry::Get().Lookup(Id), "retry must adopt exactly the remaining live subtree");
	}

	void RejectedChanges() {
		auto World = std::make_shared<DataModel>();
		auto Foreign = std::make_shared<DataModel>();
		auto Owner = Named("Owner", World);
		auto Candidate = Named("Candidate");
		auto Weld = std::make_shared<WeldConstraint>();
		Weld->SetParent(Candidate);
		auto External = std::make_shared<Part>();
		Weld->SetPart0(External);
		Candidate->SetDetachedTagsForAdoption({"Detached"});
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		const auto Revision = World->GetAuthoritativeRevision();
		const auto Count = World->GetOwnedInstanceCount();
		int Calls = 0;
		Owner->ChildAdded->Connect([&](const Node &) { ++Calls; });
		Reject<std::invalid_argument>([&] { Candidate->SetParent(Owner); }, "detached external reference admitted");
		Reject<std::invalid_argument>([&] { Candidate->SetParent(Weld); }, "cycle admitted");
		Reject<std::invalid_argument>([&] { Owner->SetParent(Foreign); }, "foreign world admitted");
		Reject<std::invalid_argument>([&] { Owner->SetParent(Candidate); }, "owned object under detached parent");
		{
			ExecutionDomainScope Worker(ExecutionDomain::Worker);
			Reject<std::logic_error>([&] { Owner->Destroy(); }, "worker destroyed object");
			Reject<std::logic_error>([&] { Owner->SetParent(nullptr); }, "worker reparented object");
			Check(Owner->ApplyPropertyMutation("Name", std::string("Worker")) == MutationStatus::WrongExecutionDomain,
				"worker property admission");
		}
		Check(!Candidate->GetDataModel() && !Weld->GetDataModel() && !Candidate->GetParent() &&
			Candidate->GetDetachedTagsForAdoption() == std::vector<std::string>{"Detached"} &&
			Owner->GetParent() == World && !Owner->GetDestroyed() && Calls == 0 &&
			World->GetOwnedInstanceCount() == Count && World->GetAuthoritativeRevision() == Revision &&
			ChangeJournal::Get().Read(Cursor).Records.empty(), "rejection leaves ownership, journal and callbacks untouched");

		auto Root = Named("Root");
		auto Tip = Root;
		// The DataModel itself contributes one level to the bound.
		for (std::size_t Depth = 2; Depth < MaximumProtocolJsonDepth; ++Depth) Tip = Named("Child", Tip);
		Reject<std::length_error>([&] { Root->SetParent(Owner); }, "over-depth adoption");
		Check(!Root->GetParent() && !Tip->GetDataModel() && Calls == 0 &&
			ChangeJournal::Get().Read(Cursor).Records.empty(), "depth denial published a prefix");
		Root->SetParent(World);
		Check(Tip->GetDataModel() == World && Tip->GetAncestors().size() == MaximumProtocolJsonDepth - 1,
			"exact depth bound must be accepted");
	}

	void ProtectedHierarchy() {
		auto World = std::make_shared<DataModel>();
		auto Shared = World->GetService("ReplicatedStorage");
		auto Child = Named("Child", Shared);
		auto Pending = Named("Pending");
		auto Retired = Named("Retired");
		Retired->Destroy();

		int Calls = 0;
		Child->Destroying->Connect([&](auto) { ++Calls; });
		Child->AncestryChanged->Connect([&](const auto &) { ++Calls; });
		const auto Revision = World->GetAuthoritativeRevision();
		const auto Count = World->GetOwnedInstanceCount();
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		{
			ScriptSecurityScope Client(ScriptSecurityContext::ClientRuntime());
			Reject<std::runtime_error>([&] { Child->SetParent(Shared); }, "same-parent move bypassed service policy");
			Reject<std::runtime_error>([&] { Child->SetParent(nullptr); }, "client detached a shared child");
			Reject<std::runtime_error>([&] { Pending->SetParent(Shared); }, "client added a shared child");
			Reject<std::runtime_error>([&] { Child->Destroy(); }, "client destroyed a shared child");
			Check(Child->ApplyPropertyMutation("Name", std::string("Child")) == MutationStatus::Unauthorized &&
				Child->ApplyPropertyWireMutation("Name", WireValue(std::string("Child"))) == MutationStatus::Unauthorized,
				"unchanged values must pass service admission before property equality");
		}
		Reject<std::runtime_error>([&] { Child->SetParent(Retired); }, "retired parent accepted a live child");
		Check(Calls == 0 && !Child->GetDestroyed() && !Child->IsDestroying() && Child->GetParent() == Shared &&
			!Pending->GetParent() && !Pending->GetDataModel() && World->GetOwnedInstanceCount() == Count &&
			World->GetAuthoritativeRevision() == Revision && ChangeJournal::Get().Read(Cursor).Records.empty(),
			"denied hierarchy changes leaked a lifecycle transition, edge, charge, signal or journal change");
	}

	void MutationVisibility() {
		auto World = std::make_shared<DataModel>();
		auto Value = Named("Initial", World);
		auto &Journal = ChangeJournal::Get();
		const auto Cursor = Journal.CreateCursor(World->GetObjectId());
		const auto Revision = World->GetAuthoritativeRevision();
		const auto Denied = ScriptSecurityContext::PreRunRegistration();
		Check(Value->ApplyPropertyMutation("Name", std::string("Denied"), Enums::Permission::Engine, Denied) ==
			MutationStatus::Unauthorized && Value->ApplyAttributeMutation("Key", WireValue(1), Denied) ==
			MutationStatus::Unauthorized, "Engine permission alone cannot grant caller capabilities");
		Check(Value->ApplyPropertyWireMutation("Name", WireValue(std::string("Initial"))) == MutationStatus::Success &&
			Value->ApplyAttributeMutation("Key", std::nullopt) == MutationStatus::Success &&
			!Value->PropertyChangedSignals.contains("Name") && Journal.Read(Cursor).Records.empty() &&
			World->GetAuthoritativeRevision() == Revision, "no-op and denied writes have no effects");

		std::vector<std::string> Trace;
		Value->GetPropertyChangedSignal("Name")->Connect([&](auto) {
			Check(World->GetAuthoritativeRevision() == Revision + 1 &&
				Journal.Read(Cursor).Records.size() == 1, "property commit precedes observers");
			Trace.push_back(Value->GetName());
			Check(Value->ApplyAttributeMutation("Key", WireValue(1)) == MutationStatus::Success, "nested write");
		});
		Value->GetAttributeSignal("Key")->Connect([&](auto) {
			Trace.push_back(Value->GetAttributeValue("Key") ? "set" : "remove");
		});
		Check(Value->ApplyPropertyWireMutation("Name", WireValue(std::string("Changed"))) == MutationStatus::Success &&
			Value->ApplyAttributeMutation("Key", WireValue(1)) == MutationStatus::Success &&
			Value->ApplyAttributeMutation("Key", std::nullopt) == MutationStatus::Success, "checked writes");
		Reject<std::invalid_argument>([&] {
			Value->ApplyAttributeMutation(std::string(MaximumAttributeNameBytes + 1, 'x'), WireValue(1));
		}, "overlong attribute name");
		const auto Records = Journal.Read(Cursor).Records;
		Check(Trace == std::vector<std::string>{"Changed", "set", "remove"} && Records.size() == 3 &&
			std::get<PropertyUpdatedChange>(Records[0].Payload).Value == WireValue(std::string("Changed")) &&
			std::get<AttributeUpdatedChange>(Records[1].Payload).Value == WireValue(1) &&
			!std::get<AttributeUpdatedChange>(Records[2].Payload).Value &&
			World->GetAuthoritativeRevision() == Revision + 3, "nested writes retain each committed value");
	}

	void AttributeFailureBoundaries() {
		// A stack-owned receiver cannot publish a shared identity. The
		// candidate has been installed by the time GetObjectId fails.
		Folder Unowned;
		int Calls = 0;
		Unowned.GetAttributeSignal("Key")->Connect([&](auto) { ++Calls; });
		Reject<std::bad_weak_ptr>([&] { Unowned.ApplyAttributeMutation("Key", WireValue(3)); },
			"identity publication unexpectedly succeeded");
		Check(Unowned.GetAttributeValues().empty() && Calls == 0, "publication failure leaked candidate state");

		auto World = std::make_shared<DataModel>();
		auto Target = Named("Target", World);
		for (std::size_t Index = 0; Index < MaximumAttributesPerInstance; ++Index)
			Check(Target->ApplyAttributeMutation("Key" + std::to_string(Index), WireValue(1)) == MutationStatus::Success,
				"attribute count limit is inclusive");
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		const auto Revision = World->GetAuthoritativeRevision();
		Target->GetAttributeSignal("Key0")->Connect([&](auto) {
			++Calls;
			throw std::runtime_error("observer failed");
		});
		Reject<std::invalid_argument>([&] { Target->ApplyAttributeMutation("Extra", WireValue(std::monostate{})); },
			"invalid input must precede count overflow", "Attribute WireValue type is unsupported or non-finite");
		Reject<std::invalid_argument>([&] { Target->ApplyAttributeMutation("Extra", WireValue(1)); },
			"attribute overflow was accepted");
		Check(Target->ApplyAttributeMutation("Key0", WireValue(1)) == MutationStatus::Success &&
			Target->ApplyAttributeMutation("Missing", std::nullopt) == MutationStatus::Success &&
			!Target->GetAttributeValue("Extra") && Calls == 0 && World->GetAuthoritativeRevision() == Revision &&
			ChangeJournal::Get().Read(Cursor).Records.empty(), "failed and no-op writes at capacity must be silent");
		Reject<std::runtime_error>([&] { Target->ApplyAttributeMutation("Key0", WireValue(4)); },
			"observer failure was swallowed");
		const auto Records = ChangeJournal::Get().Read(Cursor).Records;
		Check(Calls == 1 && Target->GetAttributeValue("Key0") == WireValue(4) && Records.size() == 1 &&
			std::get<AttributeUpdatedChange>(Records[0].Payload).Value == WireValue(4) &&
			World->GetAuthoritativeRevision() == Revision + 1, "observer failure rolled back a published change");
	}

	void AttributeByteLimits() {
		auto World = std::make_shared<DataModel>();
		auto Target = Named("Target", World);
		const auto Overhead = ValidateAttributeValue(WireValue(std::string{}));
		Check(Overhead + 4 < MaximumAttributeValueBytes, "attribute fixture has no payload space");
		const std::string Full(MaximumAttributeValueBytes - Overhead, 'x');
		const std::string Short = Full.substr(4);
		for (const auto *Name : {"A", "C", "D"})
			Check(Target->ApplyAttributeMutation(Name, WireValue(Full)) == MutationStatus::Success,
				"attribute exactly at the encoded limit was rejected");
		Check(Target->ApplyAttributeMutation("B", WireValue(Short)) == MutationStatus::Success &&
			ValidateAttributeCollection(Target->GetAttributeValues()) == MaximumAttributeBytesPerInstance,
			"four one-byte names and their values should fill the aggregate budget");

		int Calls = 0;
		Target->GetAttributeSignal("B")->Connect([&](auto) { ++Calls; });
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		const auto Revision = World->GetAuthoritativeRevision();
		auto Escaped = Short;
		Escaped.front() = '"';
		Reject<std::invalid_argument>([&] { Target->ApplyAttributeMutation("B", WireValue(Escaped)); },
			"one extra encoded byte passed the aggregate limit", "Instance exceeds its aggregate attribute byte limit");
		auto TooLong = Full;
		TooLong.front() = '"';
		Reject<std::invalid_argument>([&] { Target->ApplyAttributeMutation("B", WireValue(TooLong)); },
			"value overflow must precede aggregate overflow", "Attribute value exceeds its encoded byte limit");
		Check(Target->GetAttributeValue("B") == WireValue(Short) && Calls == 0 &&
			World->GetAuthoritativeRevision() == Revision && ChangeJournal::Get().Read(Cursor).Records.empty(),
			"rejected replacement changed an attribute, signal, revision or record");
		Check(Target->ApplyAttributeMutation("C", std::nullopt) == MutationStatus::Success &&
			Target->ApplyAttributeMutation("B", WireValue(Escaped)) == MutationStatus::Success &&
			Target->GetAttributeValue("B") == WireValue(Escaped) && Calls == 1 &&
			ChangeJournal::Get().Read(Cursor).Records.size() == 2, "deletion failed to release the encoded budget");
	}

	void SubtreeLimit() {
		// Detached trees separate the move's traversal budget from DataModel admission.
		auto Destination = std::make_shared<Folder>();
		auto Root = std::make_shared<Folder>();
		std::shared_ptr<Folder> Last;
		for (std::size_t Index = 1; Index < MaximumPersistenceObjects; ++Index) {
			Last = std::make_shared<Folder>();
			Last->SetParent(Root);
		}
		std::size_t Added = 0;
		Destination->DescendantAdded->Connect([&](const Node &) { ++Added; });

		// The last child is visited first, with all its siblings still pending.
		auto Extra = Named("Extra", Last);
		Reject<std::length_error>([&] { Root->SetParent(Destination); }, "pending siblings omitted from the move budget");
		Check(!Root->GetParent() && Last->GetParent() == Root && Extra->GetParent() == Last && Added == 0,
			"over-budget nested move must preserve all edges and publish nothing");
		Extra->SetParent(Root);
		Reject<std::length_error>([&] { Root->SetParent(Destination); }, "move budget must include the root");
		Check(!Root->GetParent() && Extra->GetParent() == Root && Destination->GetChildren().empty() && Added == 0,
			"over-budget wide move must publish nothing");

		Extra->SetParent(nullptr);
		Root->SetParent(Destination);
		Check(Root->GetParent() == Destination && Last->GetParent() == Root && Added == MaximumPersistenceObjects,
			"the exact subtree bound must be accepted and delivered in full");
	}

	void IdentityPublication() {
		auto Value = std::make_shared<Folder>();
		Check(!Value->Id.IsValid(), "construction published a detached identity");
		{
			ExecutionDomainScope Worker(ExecutionDomain::Worker);
			Reject<std::logic_error>([&] { (void)Value->GetObjectId(); }, "worker published an identity");
		}
		Check(!Value->Id.IsValid(), "failed publication left a partial identity");
		const auto Id = Value->GetObjectId();
		Check(Id.IsValid() && ObjectRegistry::Get().Lookup(Id) == Value, "Main did not publish a live identity");
		auto World = std::make_shared<DataModel>();
		Value->SetParent(World);
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		{
			ExecutionDomainScope Worker(ExecutionDomain::Worker);
			Check(Value->GetObjectId() == Id, "an already published ID cannot require mutation authority");
		}
		Check(Value->GetObjectId() == Id && ChangeJournal::Get().Read(Cursor).Records.empty(),
			"reading an ID after adoption published a second creation");
		Value->Destroy();
		Check(Value->GetObjectId() == Id && !ObjectRegistry::Get().Lookup(Id),
			"reading a retired ID must not publish a replacement generation");
	}

	void OwnershipEdges() {
		auto World = std::make_shared<DataModel>();
		const auto Initial = World->GetOwnedInstanceCount();
		auto Child = Named("Child", World);
		const auto Id = Child->GetObjectId();
		std::weak_ptr<Instance> WeakChild = Child;
		Child.reset();
		auto Held = WeakChild.lock();
		Check(Held && Held->GetParent() == World && World->GetOwnedInstanceCount() == Initial + 1,
			"the parent owns a child without external handles");

		Held->SetParent(nullptr);
		Check(Held->GetDataModel() == World && World->GetOwnedInstanceCount() == Initial + 1,
			"detaching must retain scope and the adoption charge");
		Held.reset();
		Check(WeakChild.expired() && !ObjectRegistry::Get().Lookup(Id) && World->GetOwnedInstanceCount() == Initial,
			"the last handle releases a detached child and invalidates its identity without Destroy");

		auto Survivor = Named("Child", World);
		std::weak_ptr<DataModel> WeakWorld = World;
		Check(Survivor->GetObjectId() != Id && !ObjectRegistry::Get().Lookup(Id),
			"a new child cannot revive an old generation");
		World.reset();
		Check(WeakWorld.expired() && !Survivor->GetParent() && !Survivor->GetDataModel() &&
			!Survivor->GetReplicationScopeId().IsValid(), "neither weak edge may keep the owner alive");
	}

	void ReleaseOwnerInPropertySignal() {
		auto World = std::make_shared<DataModel>();
		auto Child = Named("Child", World);
		std::weak_ptr<DataModel> Owner = World;
		const auto Scope = World->GetObjectId();
		const auto Cursor = ChangeJournal::Get().CreateCursor(Scope);
		const auto Revision = World->GetAuthoritativeRevision();
		Child->GetPropertyChangedSignal("Name")->Once([&](auto) {
			const auto Records = ChangeJournal::Get().Read(Cursor).Records;
			Check(World->GetAuthoritativeRevision() == Revision + 1 && Records.size() == 1 &&
				Records[0].Scope == Scope && Records[0].Object == Child->GetObjectId() &&
				std::get<PropertyUpdatedChange>(Records[0].Payload).Value == WireValue(std::string("Outer")),
				"the property and revision must commit to the original world before delivery");
			World.reset();
			Check(Owner.expired() && !Child->GetDataModel(), "property publication retained the realm during dispatch");
			Child->SetName("Detached");
		});
		Child->SetName("Outer");
		Check(Owner.expired() && Child->GetName() == "Detached" && !Child->GetReplicationScopeId().IsValid(),
			"a reentrant property write must resolve its own current scope");
	}

	void RetirementOrder() {
		auto World = std::make_shared<DataModel>();
		auto Root = Named("Root", World);
		auto Child = Named("Child", Root);
		const auto Id = Root->GetObjectId();
		const auto ChildId = Child->GetObjectId();
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		std::vector<std::string> Trace;
		Root->Destroying->Connect([&](auto) {
			Check(Child->GetParent() == Root && !Child->GetDestroyed(), "children still present in Destroying");
			Trace.emplace_back("destroying");
			Root->Destroy();
		});
		Root->GetPropertyChangedSignal("Destroyed")->Connect([&](auto) { Trace.emplace_back("property"); });
		Root->OnceRetiring([&](auto) {
			Check(Root->GetDestroyed() && !ObjectRegistry::Get().Lookup(Id) &&
				ChangeJournal::Get().Read(Cursor).Records.size() == 1, "retirement after invalidation and property commit");
			Trace.emplace_back("cleanup");
		});
		auto Canceled = Root->OnceRetiring([&](auto) { Trace.emplace_back("canceled"); });
		Canceled->Disconnect();
		Child->Destroying->Connect([&](auto) { Trace.emplace_back("child"); });
		World->ChildRemoved->Connect([&](const Node &) { Trace.emplace_back("detach"); });
		Root->Destroy();
		Root->Destroy();
		const auto Records = ChangeJournal::Get().Read(Cursor).Records;
		Check(Trace == std::vector<std::string>{"cleanup", "property", "destroying", "child", "detach"} &&
			Records.size() == 4 && Records[0].Object == Id && Records[1].Object == ChildId &&
			std::get<PropertyUpdatedChange>(Records[0].Payload).PropertyName == "Destroyed" &&
			std::get<PropertyUpdatedChange>(Records[1].Payload).PropertyName == "Destroyed" &&
			Records[2].Object == ChildId && Records[3].Object == Id &&
			std::holds_alternative<ObjectDestroyedChange>(Records[2].Payload) &&
			std::holds_alternative<ObjectDestroyedChange>(Records[3].Payload) &&
			!Root->GetDataModel() && !Child->GetDataModel() && World->GetOwnedInstanceCount() == 1,
			"preorder invalidation, postorder destruction and idempotent reentry");

		auto Deferred = Named("Deferred", World);
		Trace.clear();
		Deferred->Destroying->Connect([&](auto) { Trace.emplace_back("ordinary"); });
		Deferred->OnceRetiring([&](auto) { Trace.emplace_back("cleanup"); });
		ScopedSignalDeferral Signals;
		Deferred->Destroy();
		Check(Trace == std::vector<std::string>{"cleanup"}, "reference cleanup cannot wait for deferred delivery");
		Signals.Commit();
		Check(Trace == std::vector<std::string>{"cleanup", "detach"}, "disconnected callbacks do not revive");
	}

	void RetireInParentSignal() {
		auto World = std::make_shared<DataModel>();
		auto Destination = Named("Target", World);
		auto Child = Named("Child", World);
		const auto Initial = World->GetOwnedInstanceCount();
		const auto Id = Child->GetObjectId();
		Reject<std::runtime_error>([&] { Child->GetPropertyChangedSignal("Missing"); }, "unknown property accepted");
		Check(Child->PropertyChangedSignals.empty(), "failed lookup installed a public signal");

		// No external owner keeps the signal alive. Destroy clears its map
		// entry while the outer dispatch still has work to do.
		std::weak_ptr<Signal<std::monostate>> Parent = Child->GetPropertyChangedSignal("Parent");
		std::vector<std::string> Trace;
		auto First = Child->GetPropertyChangedSignal("Parent")->Connect([&](auto) {
			if (Child->GetDestroyed()) {
				Check(!Child->GetParent(), "nested retirement did not detach the edge");
				Trace.emplace_back("detached");
				return;
			}
			Check(Child->GetParent() == Destination, "outer parent was not installed");
			Trace.emplace_back("entered");
			Child->Destroy();
			Check(!Parent.expired() && Child->PropertyChangedSignals.empty(),
				"retiring in a callback must pin the firing signal beyond map removal");
			Trace.emplace_back("returned");
		});
		auto Second = Child->GetPropertyChangedSignal("Parent")->Connect([&](auto) { Trace.emplace_back("second"); });
		auto Destroyed = Child->GetPropertyChangedSignal("Destroyed")->Connect([&](auto) { Trace.emplace_back("retired"); });
		auto Destroying = Child->Destroying->Connect([&](auto) { Trace.emplace_back("destroying"); });

		Child->SetParent(Destination);
		Check(Trace == std::vector<std::string>{"entered", "retired", "destroying", "detached", "second", "returned"} &&
			Parent.expired() && !First->Connected && !Second->Connected && !Destroyed->Connected && !Destroying->Connected &&
			!ObjectRegistry::Get().Lookup(Id) && Destination->GetChildren().empty() &&
			World->GetOwnedInstanceCount() == Initial - 1,
			"outer dispatch revived a disconnected callback, signal, edge or adoption charge");
	}

	void RetireInAttributeSignal() {
		auto World = std::make_shared<DataModel>();
		auto Child = Named("Child", World);
		const auto Id = Child->GetObjectId();
		const auto Count = World->GetOwnedInstanceCount();
		const auto Cursor = ChangeJournal::Get().CreateCursor(World->GetObjectId());
		auto External = Child->GetAttributeSignal("Count");
		std::weak_ptr<Signal<std::monostate>> Firing = External;
		std::vector<std::string> Trace;
		External->Connect([&](auto) {
			Check(Child->GetAttributeValue("Count") == WireValue(1), "attribute was not visible at dispatch");
			Trace.emplace_back("changed");
			Child->Destroy();
			// On an unpinned build keep the last owner until Fire returns.
			// This lets the regression fail safely after dispatch.
			if (External.use_count() > 1) External.reset();
			Trace.emplace_back("returned");
		});
		External->Connect([&](auto) {
			Check(Child->GetDestroyed() && !Firing.expired(), "retirement lost the attribute snapshot");
			Trace.emplace_back("second");
		});
		Child->Destroying->Connect([&](auto) { Trace.emplace_back("destroying"); });
		Check(Child->ApplyAttributeMutation("Count", WireValue(1)) == MutationStatus::Success,
			"committed attribute was rejected during notification");
		const auto Records = ChangeJournal::Get().Read(Cursor).Records;
		Check(Trace == std::vector<std::string>{"changed", "destroying", "returned", "second"} &&
			!ObjectRegistry::Get().Lookup(Id) && World->GetOwnedInstanceCount() == Count - 1 &&
			Records.size() == 3 && Records[0].Object == Id && Records[1].Object == Id && Records[2].Object == Id &&
			std::get<AttributeUpdatedChange>(Records[0].Payload).AttributeName == "Count" &&
			std::get<PropertyUpdatedChange>(Records[1].Payload).PropertyName == "Destroyed" &&
			std::holds_alternative<ObjectDestroyedChange>(Records[2].Payload), "attribute retirement order changed");
		Check(!External && Firing.expired(), "attribute dispatch required an external signal owner");
	}

	void ClearSnapshot() {
		auto Root = Named("Root");
		auto First = Named("First", Root);
		auto Last = Named("Last", Root);
		Node Added;
		First->Destroying->Connect([&](auto) {
			Last->SetParent(nullptr);
			Added = Named("Added", Root);
		});
		Root->ClearAllChildren();
		Check(First->GetDestroyed() && Last->GetDestroyed() && Added && !Added->GetDestroyed() &&
			Root->GetChildren() == Nodes{Added}, "clear destroys exactly the initial direct child snapshot");
	}
}

int main() {
	try {
		gargantuan::BootstrapNativeRuntimeSchema();
		QueryOrder();
		ReparentOrder();
		ReentrantAncestry();
		ReentrantParentSignal();
		ReentrantRemoval();
		AdoptionAndClone();
		WideAdoption();
		TagAdoptionRollback();
		RejectedChanges();
		ProtectedHierarchy();
		MutationVisibility();
		AttributeFailureBoundaries();
		AttributeByteLimits();
		IdentityPublication();
		OwnershipEdges();
		ReleaseOwnerInPropertySignal();
		RetirementOrder();
		RetireInParentSignal();
		RetireInAttributeSignal();
		ClearSnapshot();
		SubtreeLimit();
		std::cout << "[Instance:Contract] Passed\n";
		return 0;
	} catch (const std::exception &Error) {
		std::cerr << "[Instance:Contract] " << Error.what() << '\n';
		return 1;
	}
}
