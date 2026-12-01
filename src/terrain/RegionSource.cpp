// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include "gargantuan/persistence/PersistenceProvider.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <limits>

namespace gargantuan::terrain {
    namespace {
        using Json = nlohmann::json;
        using Bytes = std::vector<std::uint8_t>;
        constexpr std::string_view EnvelopeMagic = "GTS1";

        bool ValidText(const std::string &Value, std::size_t Maximum, bool Nonempty = false) {
            return (!Nonempty || !Value.empty()) && Value.size() <= Maximum && IsPersistenceUtf8(Value);
        }
        bool Valid(const RegionSourceDefinition &Value) {
            return Value.Kind <= RegionSourceKind::Procedural && Value.Grid.IsValid() &&
                ValidText(Value.Slot, 64, true) && ValidText(Value.Version, 64, true) &&
                ValidText(Value.Seed, 128) && ValidText(Value.Configuration, 4096) &&
                ValidText(Value.MaterialContract, 128, true);
        }
        Json Describe(const RegionSourceDefinition &Value) {
            return Json{{"Kind", Value.Kind == RegionSourceKind::Authored ? "Authored" : "Procedural"},
                {"Spacing", Value.Grid.SpacingShift}, {"Slot", Value.Slot}, {"Version", Value.Version},
                {"Seed", Value.Seed}, {"Configuration", Value.Configuration}, {"Materials", Value.MaterialContract}};
        }
        Bytes Encode(const Json &Value) {
            const auto Text = Value.dump();
            return {Text.begin(), Text.end()};
        }
        std::optional<std::int64_t> Integer(const Json &Value) {
            if (!Value.is_number_integer() || (Value.is_number_unsigned() &&
                Value.get<std::uint64_t>() > static_cast<std::uint64_t>(INT64_MAX))) return {};
            return Value.get<std::int64_t>();
        }
        std::expected<Bytes, RegionSourceError> Verified(const TerrainArtifactReader &Reader,
            TerrainArtifactId Id, std::size_t Maximum, std::optional<std::size_t> Exact = {}) try {
            if (!Reader || !Id.Digest.IsValid()) return std::unexpected(RegionSourceError::Unavailable);
            auto Result = Reader(Id, Maximum);
            if (!Result) return std::unexpected(RegionSourceError::Unavailable);
            if (Result->size() > Maximum || (Exact && Result->size() != *Exact) ||
                AssetContentId::Hash(*Result) != Id.Digest) return std::unexpected(RegionSourceError::Corrupt);
            return std::move(*Result);
        } catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }
          catch (...) { return std::unexpected(RegionSourceError::Unavailable); }
        Json Root(const RegionSource &Source, const PreparedSourceOverrides *Prepared) {
            Json Entries = Json::array();
            const auto &Regions = Prepared ? Prepared->Regions : Source.GetOverrides();
            for (const auto &[Key, Region] : Regions)
                Entries.push_back(Json::array({Key.X, Key.Y, Key.Z,
                    Region.Bytes ? Region.Digest.ToString() : std::string{},
                    Region.Bytes ? Region.Bytes->size() : 0}));
            return Json{{"Schema", 1}, {"Binding", Source.GetBinding().ToString()},
                {"Revision", Prepared ? Prepared->NextRevision : Source.GetRevision()}, {"Regions", std::move(Entries)}};
        }
    }

    RegionSource::RegionSource(RegionSourceDefinition Value, TerrainManifest Authored, TerrainArtifactReader Input)
        : Definition(std::move(Value)), Baseline(std::move(Authored)), Reader(std::move(Input)) {
        auto Description = Describe(Definition);
        if (Definition.Kind == RegionSourceKind::Authored) {
            // Document project/dataset namespaces bind the envelope separately.
            // Content identity remains stable when a document is captured again.
            Json Leaves = Json::array();
            for (const auto &Leaf : Baseline.Chunks)
                Leaves.push_back(Json::array({Leaf.Key.X, Leaf.Key.Y, Leaf.Key.Z,
                    AssetContentId{Leaf.Digest.Bytes}.ToString(), Leaf.ByteCount}));
            Description["BaselineContent"] = AssetContentId::Hash(Encode(Leaves)).ToString();
        }
        Binding = AssetContentId::Hash(Encode(Description));
    }

    std::expected<std::shared_ptr<RegionSource>, RegionSourceError> RegionSource::Create(
        RegionSourceDefinition Definition, TerrainManifest Baseline, TerrainArtifactReader Reader) try {
        if (!Valid(Definition)) return std::unexpected(RegionSourceError::Invalid);
        if (Definition.Kind == RegionSourceKind::Authored) {
            if (Baseline.Grid != Definition.Grid || !EncodeTerrainManifest(Baseline))
                return std::unexpected(RegionSourceError::Invalid);
            // Reserve a complete future overlay/envelope at source admission,
            // rather than allowing later valid edits to make snapshots unsavable.
            std::size_t Declared = TerrainManifestHeaderBytes + Baseline.Chunks.size() * TerrainManifestEntryBytes;
            constexpr auto BaselineBudget = MaximumTerrainClosureBytes - MaximumSourceOverrideBytes - MaximumSourceEnvelopeBytes;
            for (const auto &Leaf : Baseline.Chunks) {
                if (Leaf.ByteCount > BaselineBudget - Declared) return std::unexpected(RegionSourceError::Budget);
                Declared += Leaf.ByteCount;
            }
        } else if (!Baseline.Chunks.empty()) return std::unexpected(RegionSourceError::Invalid);
        return std::shared_ptr<RegionSource>(new RegionSource(std::move(Definition), std::move(Baseline), std::move(Reader)));
    } catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }

    std::expected<SourceRegion, RegionSourceError> RegionSource::ReadAuthored(ChunkKey Key) const try {
        if (!IsValid(Key)) return std::unexpected(RegionSourceError::Invalid);
        if (Definition.Kind != RegionSourceKind::Authored) return std::unexpected(RegionSourceError::Unavailable);
        const auto At = std::ranges::lower_bound(Baseline.Chunks, Key, {}, &TerrainChunkRef::Key);
        if (At == Baseline.Chunks.end() || At->Key != Key) return SourceRegion{Key, {}};
        auto Bytes = Verified(Reader, {TerrainArtifactPurpose::Chunk, {At->Digest.Bytes}}, At->ByteCount, At->ByteCount);
        if (!Bytes) return std::unexpected(Bytes.error());
        const auto Decoded = DecodeChunk(*Bytes, Key, Definition.Grid);
        if (!Decoded || std::ranges::all_of(Decoded->Writes, [](const auto &Write) { return Write.Value == AirSample; }))
            return std::unexpected(RegionSourceError::Corrupt);
        return SourceRegion{Key, std::make_shared<const std::vector<std::uint8_t>>(std::move(*Bytes)), {At->Digest.Bytes}};
    } catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }

    std::optional<SourceRegion> RegionSource::ReadOverride(ChunkKey Key) const {
        const auto At = Overrides.find(Key);
        return At == Overrides.end() ? std::nullopt : std::optional(At->second);
    }

    std::expected<PreparedSourceOverrides, RegionSourceError> RegionSource::PrepareOverrides(
        const Snapshot &Preview, std::span<const ChangedChunk> Changes) const try {
        if (Changes.empty()) return std::unexpected(RegionSourceError::Invalid);
        if (Preview.GetGrid() != Definition.Grid || LogicalRevision == std::numeric_limits<Revision>::max())
            return std::unexpected(RegionSourceError::Incompatible);
        PreparedSourceOverrides Next{Identity, LogicalRevision, LogicalRevision + 1, Overrides, OverrideBytes};
        for (const auto &Change : Changes) {
            const auto Present = Preview.IsMaterialized(Change.Key);
            if (!Present) return std::unexpected(RegionSourceError::Unavailable);
            SourceRegion Region{Change.Key, {}};
            if (*Present) {
                auto Encoded = EncodeChunk(Preview, Change.Key);
                if (!Encoded) return std::unexpected(RegionSourceError::Failed);
                Region.Bytes = std::make_shared<const Bytes>(std::move(*Encoded));
                Region.Digest = AssetContentId::Hash(*Region.Bytes);
            }
            if (const auto Prior = Next.Regions.find(Change.Key); Prior != Next.Regions.end() && Prior->second.Bytes)
                Next.Bytes -= Prior->second.Bytes->size();
            const auto Size = Region.Bytes ? Region.Bytes->size() : 0;
            if (Size > MaximumSourceOverrideBytes - Next.Bytes) return std::unexpected(RegionSourceError::Budget);
            Next.Bytes += Size;
            Next.Regions.insert_or_assign(Change.Key, std::move(Region));
            if (Next.Regions.size() > MaximumSourceOverrides) return std::unexpected(RegionSourceError::Budget);
        }
        if (!EncodeRoot(&Next)) return std::unexpected(RegionSourceError::Budget);
        return Next;
    } catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }

    bool RegionSource::IsCurrent(const PreparedSourceOverrides &Prepared) const noexcept {
        return LogicalRevision != std::numeric_limits<Revision>::max() &&
            !Prepared.SourceIdentity.owner_before(Identity) && !Identity.owner_before(Prepared.SourceIdentity) &&
            Prepared.BaseRevision == LogicalRevision && Prepared.NextRevision == LogicalRevision + 1;
    }
    bool RegionSource::Install(PreparedSourceOverrides &&Prepared) noexcept {
        if (!IsCurrent(Prepared)) return false;
        Overrides.swap(Prepared.Regions);
        OverrideBytes = Prepared.Bytes;
        LogicalRevision = Prepared.NextRevision;
        return true;
    }
    std::expected<Bytes, RegionSourceError> RegionSource::EncodeRoot(const PreparedSourceOverrides *Prepared) const try {
        if (Prepared && !IsCurrent(*Prepared)) return std::unexpected(RegionSourceError::Stale);
        auto Result = Encode(Root(*this, Prepared));
        if (Result.size() > MaximumSourceRootBytes) return std::unexpected(RegionSourceError::Budget);
        return Result;
    } catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }

    std::expected<void, RegionSourceError> RegionSource::RestoreRoot(
        std::span<const std::uint8_t> Bytes, const TerrainArtifactReader &OverrideReader) {
        if (Bytes.empty() || Bytes.size() > MaximumSourceRootBytes) return std::unexpected(RegionSourceError::Budget);
        try {
            const auto Value = Json::parse(Bytes.begin(), Bytes.end());
            if (!Value.is_object() || Value.size() != 4 || !Value.at("Schema").is_number_unsigned() || Value.at("Schema") != 1 ||
                Value.at("Binding") != GetBinding().ToString()) return std::unexpected(RegionSourceError::Incompatible);
            const auto &Entries = Value.at("Regions");
            if (!Value.at("Revision").is_number_unsigned() || Value.at("Revision").get<Revision>() == 0 ||
                !Entries.is_array() || Entries.size() > MaximumSourceOverrides)
                return std::unexpected(RegionSourceError::Corrupt);
            if (Value.at("Revision").get<Revision>() < LogicalRevision) return std::unexpected(RegionSourceError::Stale);
            if (Value.at("Revision").get<Revision>() == 1 && !Entries.empty())
                return std::unexpected(RegionSourceError::Corrupt);
            if (LogicalRevision > 1 && Value.at("Revision").get<Revision>() == LogicalRevision &&
                Encode(Value) != EncodeRoot().value()) return std::unexpected(RegionSourceError::Incompatible);
            SourceRegionMap Next;
            std::size_t Total{};
            for (const auto &Entry : Entries) {
                if (!Entry.is_array() || Entry.size() != 5 || !Entry[0].is_number_integer() ||
                    !Entry[1].is_number_integer() || !Entry[2].is_number_integer() ||
                    !Entry[3].is_string() || !Entry[4].is_number_unsigned())
                    return std::unexpected(RegionSourceError::Corrupt);
                const auto X = Integer(Entry[0]), Y = Integer(Entry[1]), Z = Integer(Entry[2]);
                if (!X || !Y || !Z) return std::unexpected(RegionSourceError::Corrupt);
                const ChunkKey Key{*X, *Y, *Z};
                if (!IsValid(Key) || (!Next.empty() && !(Next.rbegin()->first < Key)))
                    return std::unexpected(RegionSourceError::Corrupt);
                SourceRegion Region{Key, {}};
                const auto DigestText = Entry[3].get<std::string>();
                const auto Size = Entry[4].get<std::size_t>();
                if (DigestText.empty()) {
                    if (Size) return std::unexpected(RegionSourceError::Corrupt);
                } else {
                    const auto Digest = AssetContentId::Parse(DigestText);
                    if (!Digest || !Size || Size > MaximumChunkArtifactBytes || Size > MaximumSourceOverrideBytes - Total)
                        return std::unexpected(RegionSourceError::Corrupt);
                    auto Data = Verified(OverrideReader, {TerrainArtifactPurpose::Chunk, *Digest}, Size, Size);
                    if (!Data) return std::unexpected(Data.error());
                    const auto Decoded = DecodeChunk(*Data, Key, Definition.Grid);
                    if (!Decoded || std::ranges::all_of(Decoded->Writes, [](const auto &Write) { return Write.Value == AirSample; }))
                        return std::unexpected(RegionSourceError::Corrupt);
                    Total += Size;
                    Region.Bytes = std::make_shared<const std::vector<std::uint8_t>>(std::move(*Data));
                    Region.Digest = *Digest;
                }
                Next.emplace(Key, std::move(Region));
            }
            Overrides.swap(Next);
            OverrideBytes = Total;
            LogicalRevision = Value.at("Revision").get<Revision>();
            return {};
        } catch (const Json::exception &) { return std::unexpected(RegionSourceError::Corrupt); }
          catch (const std::bad_alloc &) { return std::unexpected(RegionSourceError::Budget); }
    }

    bool RegionSource::IsEnvelope(std::span<const std::uint8_t> Bytes) noexcept {
        return Bytes.size() >= EnvelopeMagic.size() && std::equal(EnvelopeMagic.begin(), EnvelopeMagic.end(), Bytes.begin());
    }
    std::size_t RegionSource::GetDeclaredClosureBytes() const noexcept {
        auto Bytes = MaximumSourceEnvelopeBytes + OverrideBytes;
        if (Definition.Kind == RegionSourceKind::Authored) {
            Bytes += TerrainManifestHeaderBytes + Baseline.Chunks.size() * TerrainManifestEntryBytes;
            for (const auto &Leaf : Baseline.Chunks) Bytes += Leaf.ByteCount;
        }
        return Bytes;
    }

    std::expected<TerrainCapture, TerrainPersistenceError> RegionSource::Capture(ProjectId Project, TerrainDatasetId Dataset) const try {
        if (!Project.IsValid() || !Dataset.IsValid()) return std::unexpected(TerrainPersistenceError::InvalidBinding);
        TerrainCapture Result;
        Result.FieldRevision = LogicalRevision;
        Result.Index = {Project, Dataset, Definition.Grid, 0, {}};
        std::map<TerrainArtifactId, std::shared_ptr<const Bytes>> Artifacts;
        const auto Add = [&](TerrainArtifactId Id, Bytes Value) {
            if (Artifacts.contains(Id)) return true;
            if (Value.size() > MaximumTerrainClosureBytes - Result.ClosureBytes) return false;
            Result.ClosureBytes += Value.size();
            Artifacts.emplace(Id, std::make_shared<const Bytes>(std::move(Value)));
            return true;
        };
        std::string BaselineDigest;
        if (Definition.Kind == RegionSourceKind::Authored) {
            // Rebind document/project identity while preserving actual content.
            auto Authored = Baseline;
            Authored.Project = Project;
            Authored.Dataset = Dataset;
            auto Encoded = EncodeTerrainManifest(Authored);
            if (!Encoded) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
            const auto Digest = AssetContentId::Hash(*Encoded);
            BaselineDigest = Digest.ToString();
            if (!Add({TerrainArtifactPurpose::Manifest, Digest}, std::move(*Encoded)))
                return std::unexpected(TerrainPersistenceError::LimitExceeded);
            for (const auto &Reference : Baseline.Chunks) {
                auto Region = ReadAuthored(Reference.Key);
                if (!Region) return std::unexpected(TerrainPersistenceError::ReadFailed);
                if (!Add({TerrainArtifactPurpose::Chunk, {Reference.Digest.Bytes}}, *Region->Bytes))
                    return std::unexpected(TerrainPersistenceError::LimitExceeded);
            }
        }
        for (const auto &[Key, Region] : Overrides) {
            static_cast<void>(Key);
            if (Region.Bytes && !Add({TerrainArtifactPurpose::Chunk, Region.Digest}, *Region.Bytes))
                return std::unexpected(TerrainPersistenceError::LimitExceeded);
        }
        auto RootBytes = EncodeRoot();
        if (!RootBytes) return std::unexpected(TerrainPersistenceError::LimitExceeded);
        auto Description = Describe(Definition);
        Json Envelope{{"Schema", 1}, {"Project", Project.ToString()}, {"DatasetHigh", Dataset.High},
            {"DatasetLow", Dataset.Low}, {"Definition", std::move(Description)},
            {"Baseline", BaselineDigest}, {"Overrides", Json::parse(RootBytes->begin(), RootBytes->end())},
            {"AutomaticDemand", AutomaticDemand}};
        auto Encoded = Encode(Envelope);
        Encoded.insert(Encoded.begin(), EnvelopeMagic.begin(), EnvelopeMagic.end());
        Result.ManifestDigest = AssetContentId::Hash(Encoded);
        if (Encoded.size() > MaximumSourceEnvelopeBytes || !Add({TerrainArtifactPurpose::Manifest, Result.ManifestDigest}, std::move(Encoded)))
            return std::unexpected(TerrainPersistenceError::LimitExceeded);
        for (auto &[Id, Data] : Artifacts) Result.Artifacts.push_back({Id, std::move(Data)});
        return Result;
    } catch (const std::bad_alloc &) { return std::unexpected(TerrainPersistenceError::OutOfMemory); }

    std::expected<std::shared_ptr<RegionSource>, TerrainPersistenceError> RegionSource::Load(
        ProjectId Project, TerrainDatasetId Dataset, AssetContentId Digest, const TerrainArtifactReader &Reader) try {
        auto Bytes = Verified(Reader, {TerrainArtifactPurpose::Manifest, Digest}, MaximumSourceEnvelopeBytes);
        if (!Bytes || !IsEnvelope(*Bytes)) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
        try {
            const auto Value = Json::parse(Bytes->begin() + EnvelopeMagic.size(), Bytes->end());
            if (!Value.is_object() || Value.size() != 8 || !Value.at("Schema").is_number_unsigned() || Value.at("Schema") != 1 ||
                Value.at("Project") != Project.ToString() || !Project.IsValid() || !Dataset.IsValid() ||
                !Value.at("DatasetHigh").is_number_unsigned() || !Value.at("DatasetLow").is_number_unsigned() ||
                Value.at("DatasetHigh").get<std::uint64_t>() != Dataset.High ||
                Value.at("DatasetLow").get<std::uint64_t>() != Dataset.Low || !Value.at("AutomaticDemand").is_boolean())
                return std::unexpected(TerrainPersistenceError::InvalidBinding);
            const auto &Def = Value.at("Definition");
            if (!Def.is_object() || Def.size() != 7 || (Def.at("Kind") != "Authored" && Def.at("Kind") != "Procedural") ||
                !Def.at("Spacing").is_number_integer()) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
            const auto Shift = Integer(Def.at("Spacing"));
            if (!Shift || *Shift < -1 || *Shift > 1) return std::unexpected(TerrainPersistenceError::UnsupportedVersion);
            RegionSourceDefinition Definition{Def.at("Kind") == "Authored" ? RegionSourceKind::Authored : RegionSourceKind::Procedural,
                GridSpec{static_cast<std::int8_t>(*Shift)}, Def.at("Slot").get<std::string>(), Def.at("Version").get<std::string>(),
                Def.at("Seed").get<std::string>(), Def.at("Configuration").get<std::string>(), Def.at("Materials").get<std::string>()};
            TerrainManifest Baseline{Project, Dataset, Definition.Grid, {}};
            const auto BaseText = Value.at("Baseline").get<std::string>();
            if (Definition.Kind == RegionSourceKind::Authored) {
                const auto BaseId = AssetContentId::Parse(BaseText);
                if (!BaseId) return std::unexpected(TerrainPersistenceError::InvalidBinding);
                auto BaseBytes = Verified(Reader, {TerrainArtifactPurpose::Manifest, *BaseId}, MaximumTerrainManifestBytes);
                if (!BaseBytes) return std::unexpected(TerrainPersistenceError::MissingArtifact);
                auto Parsed = DecodeTerrainManifest(*BaseBytes, Project, Dataset);
                if (!Parsed || Parsed->Grid != Definition.Grid) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
                Baseline = std::move(*Parsed);
            } else if (!BaseText.empty()) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
            auto Source = Create(std::move(Definition), std::move(Baseline), Reader);
            if (!Source) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
            (*Source)->SetAutomaticDemand(Value.at("AutomaticDemand").get<bool>());
            const auto RootBytes = Encode(Value.at("Overrides"));
            if (!(*Source)->RestoreRoot(RootBytes, Reader)) return std::unexpected(TerrainPersistenceError::CorruptArtifact);
            return std::move(*Source);
        } catch (const Json::exception &) { return std::unexpected(TerrainPersistenceError::CorruptArtifact); }
    } catch (const std::bad_alloc &) { return std::unexpected(TerrainPersistenceError::OutOfMemory); }
}
