// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "terrain/SourceDurability.hpp"
#include "terrain/ThroughputTrace.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstring>

namespace gargantuan::terrain {
    namespace {
        constexpr std::string_view Store = "TerrainSourcesV1";
        using Bytes = std::vector<std::uint8_t>;
        Bytes Payload(const PersistenceResult &Result) {
            if (!Result.Record) return {};
            const auto *Data = std::get_if<PersistenceBytes>(&Result.Record->Payload);
            if (!Data) return {};
            Bytes Value(Data->size());
            if (!Value.empty()) std::memcpy(Value.data(), Data->data(), Value.size());
            return Value;
        }
    }

    SourceDurability::SourceDurability(std::shared_ptr<RegionSource> Source, std::weak_ptr<PersistenceRuntime> Runtime)
        : Source(std::move(Source)), Runtime(std::move(Runtime)) {
        const auto &Slot = this->Source->GetDefinition().Slot;
        SlotKey = AssetContentId::Hash(std::span(reinterpret_cast<const std::uint8_t *>(Slot.data()), Slot.size())).ToString();
        RootKey = "root/" + SlotKey;
    }
    std::shared_ptr<SourceDurability> SourceDurability::Start(
        std::shared_ptr<RegionSource> Source, const std::shared_ptr<PersistenceRuntime> &Runtime) {
        if (!Source || !Runtime || !Runtime->Capabilities().KeyValue) return {};
        auto Owner = std::shared_ptr<SourceDurability>(new SourceDurability(std::move(Source), Runtime));
        if (!Runtime->RegisterWriteSource(Owner)) return {};
        return Owner;
    }
    void SourceDurability::Fail(PersistenceStatus Status) {
        Failure = Status;
        Current = Phase::Failed;
        // Retain source overrides and any dispatched immutable snapshot. Neither
        // failure nor uncertainty is an acknowledgement or a retry permission.
        Pending.reset();
    }
    void SourceDurability::Submit(PersistenceOperation Operation, std::string Key,
        std::span<const std::uint8_t> Bytes, std::optional<std::uint64_t> Expected) {
        const auto Owner = Runtime.lock();
        if (!Owner) { Fail(PersistenceStatus::Unavailable); return; }
        PersistenceRequest Request;
        Request.Operation = Operation;
        Request.Store = Store;
        Request.Key = std::move(Key);
        Request.ExpectedRevision = Expected;
        if (Operation == PersistenceOperation::Put) {
            PersistenceBytes Data(Bytes.size());
            if (!Data.empty()) std::memcpy(Data.data(), Bytes.data(), Bytes.size());
            Request.Payload = std::move(Data);
        }
        Pending = Owner->Submit(std::move(Request));
    }
    std::string SourceDurability::PartKey() const {
        return LeafPartKey(Leaves[LeafIndex].Digest, PartIndex);
    }
    std::string SourceDurability::LeafPartKey(AssetContentId Digest, std::size_t Part) const {
        // Source-slot namespacing permits safe post-CAS reclamation without
        // deleting leaves still referenced by a different source root.
        return "leaf/" + SlotKey + "/" + Digest.ToString() + "/" + std::to_string(Part);
    }
    std::span<const std::uint8_t> SourceDurability::WritePart() const {
        const auto &Leaf = Leaves[LeafIndex];
        const auto Offset = PartIndex * PersistenceMaxValueBytes;
        return std::span(*Leaf.Data).subspan(Offset, std::min(PersistenceMaxValueBytes, Leaf.Bytes - Offset));
    }
    void SourceDurability::BeginWrite() {
        auto Encoded = Source->EncodeRoot();
        if (!Encoded) { Fail(PersistenceStatus::StorageFull); return; }
        RootBytes = std::move(*Encoded);
        WriteRevision = Source->GetRevision();
        Leaves.clear(); LeafIndex = PartIndex = 0;
        WritingLeaves.clear();
        for (const auto &[Key, Region] : Source->GetOverrides()) {
            static_cast<void>(Key);
            if (Region.Bytes) WritingLeaves.emplace(Region.Digest, Region.Bytes->size());
            if (Region.Bytes && !DurableLeaves.contains(Region.Digest))
                Leaves.push_back({Region.Digest, Region.Bytes->size(), Region.Bytes});
        }
        Current = Leaves.empty() ? Phase::WriteRoot : Phase::WriteLeaf;
    }

    void SourceDurability::Step() try {
        trace::Scope Trace("DurableSourceProgress");
        if (!Active) return;
        if (Current == Phase::Failed) return;
        if (Pending) {
            const auto &Result = Pending->Poll();
            if (Result.Status == PersistenceStatus::Pending) return;
            if (Result.Status == PersistenceStatus::Busy) { Pending.reset(); return; }
            if (Current == Phase::ReadRoot && Result.Status == PersistenceStatus::Missing) {
                Pending.reset(); BeginWrite(); return;
            }
            if (Current == Phase::CollectGarbage && Result.Status == PersistenceStatus::Missing) {
                // Definite absence is the desired postcondition for obsolete
                // unreferenced content. No current root refers to this part.
                Pending.reset(); ++PartIndex;
                if (PartIndex * PersistenceMaxValueBytes >= Garbage[GarbageIndex].second) {
                    PartIndex = 0; ++GarbageIndex;
                }
            } else {
            if (Current == Phase::WriteLeaf && Result.Status == PersistenceStatus::Conflict) {
                Pending.reset(); Current = Phase::CheckLeaf; return;
            }
            if (Result.Status != PersistenceStatus::Ok) { Fail(Result.Status); return; }
            if (Current == Phase::ReadRoot) {
                RootBytes = Payload(Result);
                if (!Result.Record || RootBytes.empty() || RootBytes.size() > MaximumSourceRootBytes) {
                    Fail(PersistenceStatus::Invalid); return;
                }
                StoreRevision = Result.Record->Revision;
                const auto Value = nlohmann::json::parse(RootBytes);
                if (!Value.is_object() || Value.value("Binding", std::string{}) != Source->GetBinding().ToString() ||
                    !Value.contains("Regions") || !Value["Regions"].is_array() || Value["Regions"].size() > MaximumSourceOverrides) {
                    Fail(PersistenceStatus::Conflict); return;
                }
                std::size_t Total{};
                for (const auto &Row : Value["Regions"]) {
                    if (!Row.is_array() || Row.size() != 5 || !Row[3].is_string() || !Row[4].is_number_unsigned()) {
                        Fail(PersistenceStatus::Invalid); return;
                    }
                    const auto Text = Row[3].get<std::string>();
                    const auto Size = Row[4].get<std::uint64_t>();
                    if (Text.empty() && Size == 0) continue;
                    const auto Digest = AssetContentId::Parse(Text);
                    if (!Digest || !Size || Size > MaximumChunkArtifactBytes || Size > MaximumSourceOverrideBytes - Total) {
                        Fail(PersistenceStatus::Invalid); return;
                    }
                    Total += static_cast<std::size_t>(Size);
                    Leaves.push_back({*Digest, static_cast<std::size_t>(Size), {}});
                }
                Current = Phase::ReadLeaf;
            } else if (Current == Phase::ReadLeaf) {
                const auto &Leaf = Leaves[LeafIndex];
                auto Part = Payload(Result);
                const auto Wanted = std::min(PersistenceMaxValueBytes, Leaf.Bytes - Reading.size());
                if (Part.size() != Wanted) { Fail(PersistenceStatus::Invalid); return; }
                Reading.insert(Reading.end(), Part.begin(), Part.end());
                ++PartIndex;
                if (Reading.size() == Leaf.Bytes) {
                    if (AssetContentId::Hash(Reading) != Leaf.Digest) { Fail(PersistenceStatus::Invalid); return; }
                    Fetched.insert_or_assign(TerrainArtifactId{TerrainArtifactPurpose::Chunk, Leaf.Digest}, std::move(Reading));
                    Reading.clear(); PartIndex = 0; ++LeafIndex;
                }
            } else if (Current == Phase::WriteLeaf || Current == Phase::CheckLeaf) {
                if (Current == Phase::CheckLeaf) {
                    const auto Existing = Payload(Result);
                    const auto Expected = WritePart();
                    if (!std::ranges::equal(Existing, Expected)) { Fail(PersistenceStatus::Conflict); return; }
                    Current = Phase::WriteLeaf;
                }
                ++PartIndex;
                if (PartIndex * PersistenceMaxValueBytes >= Leaves[LeafIndex].Bytes) {
                    PartIndex = 0; ++LeafIndex;
                }
                if (LeafIndex == Leaves.size()) Current = Phase::WriteRoot;
            } else if (Current == Phase::WriteRoot) {
                StoreRevision = Result.Revision;
                DurableRevision = WriteRevision;
                Garbage.clear(); GarbageIndex = PartIndex = 0;
                for (const auto &[Digest, Size] : DurableLeaves)
                    if (!WritingLeaves.contains(Digest)) Garbage.emplace_back(Digest, Size);
                DurableLeaves.swap(WritingLeaves); WritingLeaves.clear();
                Leaves.clear(); RootBytes.clear();
                Initialized = true; Failure = PersistenceStatus::Ok;
                Current = Garbage.empty() ? Phase::Idle : Phase::CollectGarbage;
            } else if (Current == Phase::CollectGarbage) {
                ++PartIndex;
                if (PartIndex * PersistenceMaxValueBytes >= Garbage[GarbageIndex].second) {
                    PartIndex = 0; ++GarbageIndex;
                }
            }
            Pending.reset();
            }
        }
        if (Current == Phase::ReadLeaf && LeafIndex == Leaves.size()) {
            const auto Reader = [&](const TerrainArtifactId &Id, std::size_t Maximum)
                -> std::expected<Bytes, TerrainPersistenceError> {
                const auto At = Fetched.find(Id);
                if (At == Fetched.end() || At->second.size() > Maximum) return std::unexpected(TerrainPersistenceError::MissingArtifact);
                return At->second;
            };
            auto Restored = Source->RestoreRoot(RootBytes, Reader);
            if (!Restored) { Fail(PersistenceStatus::Conflict); return; }
            DurableRevision = Source->GetRevision();
            for (const auto &Leaf : Leaves) DurableLeaves.emplace(Leaf.Digest, Leaf.Bytes);
            Leaves.clear(); Fetched.clear(); RootBytes.clear();
            Initialized = true; Failure = PersistenceStatus::Ok; Current = Phase::Idle;
        }
        if (Current == Phase::CollectGarbage && GarbageIndex == Garbage.size()) {
            Garbage.clear(); Current = Phase::Idle;
        }
        if (Current == Phase::Idle && IsDirty()) BeginWrite();
        if (Current == Phase::ReadRoot) Submit(PersistenceOperation::Get, RootKey);
        else if (Current == Phase::ReadLeaf) Submit(PersistenceOperation::Get, PartKey());
        else if (Current == Phase::WriteLeaf) Submit(PersistenceOperation::Put, PartKey(), WritePart(), 0);
        else if (Current == Phase::CheckLeaf) Submit(PersistenceOperation::Get, PartKey());
        else if (Current == Phase::WriteRoot) Submit(PersistenceOperation::Put, RootKey, RootBytes, StoreRevision);
        else if (Current == Phase::CollectGarbage)
            Submit(PersistenceOperation::Delete, LeafPartKey(Garbage[GarbageIndex].first, PartIndex));
    } catch (...) { Fail(PersistenceStatus::Unavailable); }

    PersistenceStatus SourceDurability::Flush() {
        if (!Active) return PersistenceStatus::Ok;
        Step();
        if (Current == Phase::Failed) return Failure;
        return Initialized && !IsDirty() && Current == Phase::Idle ? PersistenceStatus::Ok : PersistenceStatus::Pending;
    }
    std::size_t SourceDurability::GetRetainedWriteBytes() const noexcept {
        std::size_t Total = RootBytes.size() + Reading.size();
        for (const auto &Leaf : Leaves) if (Leaf.Data) Total += Leaf.Data->size();
        for (const auto &[Id, Data] : Fetched) { static_cast<void>(Id); Total += Data.size(); }
        return Total;
    }
}
