// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#pragma once
#include "gargantuan/persistence/PersistenceRuntime.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include <set>

namespace gargantuan::terrain {
    // One native CAS writer per logical source. No Script/VM/profile path is
    // retained; the existing host-selected runtime owns provider execution.
    class SourceDurability final : public PersistenceWriteSource {
    public:
        [[nodiscard]] static std::shared_ptr<SourceDurability> Start(
            std::shared_ptr<RegionSource> Source, const std::shared_ptr<PersistenceRuntime> &Runtime);
        void Step();
        // Registration reserves lifetime/slot ownership during native prepare;
        // no provider work starts until the authoritative owner commits it.
        void Activate() noexcept { Active = true; }
        [[nodiscard]] bool UsesRuntime(const std::shared_ptr<PersistenceRuntime> &Value) const noexcept {
            return Runtime.lock() == Value;
        }
        [[nodiscard]] PersistenceStatus Flush() override;
		[[nodiscard]] bool CanRetire() const noexcept override { return !Active || (Initialized && !IsDirty() && Current == Phase::Idle); }
		[[nodiscard]] std::string_view GetWriteIdentity() const noexcept override { return RootKey; }
        [[nodiscard]] bool IsInitialized() const noexcept { return Initialized; }
        [[nodiscard]] bool IsDirty() const noexcept { return DurableRevision < Source->GetRevision(); }
        [[nodiscard]] PersistenceStatus GetFailure() const noexcept { return Failure; }
        [[nodiscard]] Revision GetDurableRevision() const noexcept { return DurableRevision; }
        [[nodiscard]] std::size_t GetRetainedWriteBytes() const noexcept;

    private:
        SourceDurability(std::shared_ptr<RegionSource> Source, std::weak_ptr<PersistenceRuntime> Runtime);
        enum class Phase { ReadRoot, ReadLeaf, Idle, WriteLeaf, CheckLeaf, WriteRoot, CollectGarbage, Failed };
        void BeginWrite();
        void Fail(PersistenceStatus Status);
        void Submit(PersistenceOperation Operation, std::string Key, std::span<const std::uint8_t> Bytes = {},
            std::optional<std::uint64_t> Expected = {});
        [[nodiscard]] std::string PartKey() const;
        [[nodiscard]] std::string LeafPartKey(AssetContentId Digest, std::size_t Part) const;
        [[nodiscard]] std::span<const std::uint8_t> WritePart() const;

        struct Leaf {
            AssetContentId Digest;
            std::size_t Bytes{};
            std::shared_ptr<const std::vector<std::uint8_t>> Data;
        };
        std::shared_ptr<RegionSource> Source;
        std::weak_ptr<PersistenceRuntime> Runtime;
        Phase Current{Phase::ReadRoot};
        std::shared_ptr<PersistenceHandle> Pending;
        std::string RootKey;
        std::string SlotKey;
        std::vector<std::uint8_t> RootBytes, Reading;
        std::vector<Leaf> Leaves;
        std::map<TerrainArtifactId, std::vector<std::uint8_t>> Fetched;
        std::map<AssetContentId, std::size_t> DurableLeaves, WritingLeaves;
        std::vector<std::pair<AssetContentId, std::size_t>> Garbage;
        std::size_t GarbageIndex{};
        std::size_t LeafIndex{}, PartIndex{};
        std::uint64_t StoreRevision{};
        Revision WriteRevision{}, DurableRevision{};
        PersistenceStatus Failure{PersistenceStatus::Pending};
        bool Initialized{};
        bool Active{};
    };
}
