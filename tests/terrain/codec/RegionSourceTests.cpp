// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <nlohmann/json.hpp>
#include <array>
#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    using Bytes = std::vector<std::uint8_t>;
    using Json = nlohmann::json;
    constexpr ProjectId Project{{4, 2, 6, 1}};
    constexpr ProjectId OtherProject{{5, 2, 6, 1}};
    constexpr TerrainDatasetId Dataset{(1ULL << 54) + 3, 9};
    void Require(bool Value, const char *Message) { if (!Value) throw std::runtime_error(Message); }
    template<class T, class E> T Take(std::expected<T, E> Value) {
        Require(Value.has_value(), "expected successful source operation");
        return std::move(*Value);
    }
    Bytes Encode(const Json &Value) { const auto Text = Value.dump(); return {Text.begin(), Text.end()}; }
    RegionSourceDefinition Definition(RegionSourceKind Kind = RegionSourceKind::Procedural) {
        return {Kind, {}, "main-terrain", "valley-v1", "1937", "{}", "materials-v1"};
    }
    struct Archive {
        std::map<TerrainArtifactId, Bytes> Files;
        std::size_t Reads{};
        void Add(const TerrainCapture &Capture) {
            for (const auto &Artifact : Capture.Artifacts) Files.emplace(Artifact.Id, *Artifact.Bytes);
        }
        TerrainArtifactReader Reader() {
            return [this](const TerrainArtifactId &Id, std::size_t Maximum)
                -> std::expected<Bytes, TerrainPersistenceError> {
                ++Reads;
                const auto At = Files.find(Id);
                if (At == Files.end()) return std::unexpected(TerrainPersistenceError::MissingArtifact);
                if (At->second.size() > Maximum) return std::unexpected(TerrainPersistenceError::LimitExceeded);
                return At->second;
            };
        }
    };
    PreparedEdit Change(Field &Field, ChunkKey Key, Sample Value) {
        auto Base = Take(Field.Capture(std::array{Key}));
        const std::array Writes{SampleWrite{{Key.X * 32 + 2, Key.Y * 32 + 2, Key.Z * 32 + 2}, Value}};
        return Take(Field::Prepare(std::move(Base), Writes));
    }
    void AuthoredAndOverrides() {
        Archive Files;
        Field Author;
        constexpr std::array Keys{ChunkKey{-60, 0, 0}, ChunkKey{0, 0, 0}, ChunkKey{45, 3, 8}, ChunkKey{100, 1, -90}};
        MaterialId Material = 1;
        for (const auto Key : Keys) Take(Author.Commit(Change(Author, Key, {-1024, Material++})));
        const auto Captured = Take(CaptureTerrain(Author, Project, Dataset));
        Files.Add(Captured);
        const auto Manifest = Take(DecodeTerrainManifest(Files.Files.at({TerrainArtifactPurpose::Manifest, Captured.ManifestDigest}), Project, Dataset));
        auto Source = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest, Files.Reader()));
        Require(Files.Reads == 0, "source admission reads metadata without materializing authored leaves");
        const auto Revision = Source->GetRevision();
        const auto Landmark = Take(Source->ReadAuthored(Keys[2]));
        Require(Files.Reads == 1 && Landmark.Bytes, "only requested authored landmark is retrieved");
        const auto Decoded = Take(DecodeChunk(*Landmark.Bytes, Keys[2], {}));
        const auto Point = SamplePoint{Keys[2].X * 32 + 2, Keys[2].Y * 32 + 2, Keys[2].Z * 32 + 2};
        const auto Sample = std::ranges::find(Decoded.Writes, Point, &SampleWrite::Point);
        Require(Sample != Decoded.Writes.end() && Sample->Value.Material == 3, "unique authored landmark survives nonresidency");
        Require(!Take(Source->ReadAuthored({200, 0, 0})).Bytes, "missing complete authored directory entry is known air");
        Require(Source->GetRevision() == Revision, "retrieval does not fabricate a logical edit");

        auto Edit = Change(Author, Keys[2], {-2048, 17});
        auto Prepared = Take(Source->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges()));
        auto Replacement = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest, Files.Reader()));
        Require(!Replacement->IsCurrent(Prepared), "same binding and revision cannot accept another source lifetime's work");
        Require(!Replacement->Install(PreparedSourceOverrides(Prepared)), "cross-source install leaves replacement unchanged");
        Require(Source->Install(std::move(Prepared)), "current reserved overlay installs");
        Take(Author.Commit(std::move(Edit)));
        Require(Source->GetRevision() == 2 && Source->ReadOverride(Keys[2])->Bytes, "logical overlay records authoritative edit");
        const auto Snapshot = Take(Source->Capture(OtherProject, {7, 8}));
        Files.Add(Snapshot);
        auto Reopened = Take(RegionSource::Load(OtherProject, {7, 8}, Snapshot.ManifestDigest, Files.Reader()));
        Require(Reopened->GetBinding() == Source->GetBinding() && Reopened->GetRevision() == 2,
            "envelope namespaces rebind without changing immutable baseline content identity");
        Require(Reopened->ReadOverride(Keys[2])->Digest == Source->ReadOverride(Keys[2])->Digest,
            "nonresident authoritative edit survives source-only snapshot");
        Require(Take(Reopened->ReadAuthored(Keys[3])).Bytes != nullptr, "unloaded original landmark remains in complete snapshot");
        Require(!RegionSource::Load(Project, Dataset, Snapshot.ManifestDigest, Files.Reader()), "wrong snapshot namespace denied");
        auto Incompatible = Definition(RegionSourceKind::Authored); Incompatible.Version = "valley-v2";
        auto Other = Take(RegionSource::Create(Incompatible, Manifest, Files.Reader()));
        Require(!Other->RestoreRoot(Take(Source->EncodeRoot()), Files.Reader()), "generator/source version mismatch cannot reinterpret overrides");

        Field Empty;
        auto AirPreview = Change(Empty, Keys[2], AirSample);
        // A known-air override is still a logical replacement, even though an
        // empty materialized field itself has no changed page to enumerate.
        const std::array Changes{ChangedChunk{Keys[2], true, true}};
        auto Cleared = Take(Source->PrepareOverrides(AirPreview.GetPreview(), Changes));
        Require(Source->Install(std::move(Cleared)), "canonical-air logical override installs");
        const auto AirSnapshot = Take(Source->Capture(Project, Dataset)); Files.Add(AirSnapshot);
        auto AirReopen = Take(RegionSource::Load(Project, Dataset, AirSnapshot.ManifestDigest, Files.Reader()));
        Require(AirReopen->ReadOverride(Keys[2]).has_value() && !AirReopen->ReadOverride(Keys[2])->Bytes,
            "known-air override is distinct from absent override after reopen");
        Require(!AirReopen->ReadOverride(Keys[0]), "untouched authored leaf is not fabricated as an override");
    }
    void ValidationAndBounds() {
        auto Source = Take(RegionSource::Create(Definition()));
        Archive Files;
        auto Root = Json::parse(Take(Source->EncodeRoot()));
        Root["Revision"] = 2;
        Root["Regions"] = Json::array({Json::array({UINT64_MAX, 0, 0, "", 0})});
        Require(!Source->RestoreRoot(Encode(Root), Files.Reader()), "unsigned coordinate cannot narrow into a valid negative key");
        Require(Source->GetRevision() == 1 && Source->GetOverrides().empty(), "rejected root is failure-atomic");

        auto Long = Definition(); Long.Configuration = std::string(4096, '\x01');
        auto Bounded = Take(RegionSource::Create(Long));
        Root = Json::parse(Take(Bounded->EncodeRoot())); Root["Revision"] = 2;
        for (int I = 0; I < 512; ++I) Root["Regions"].push_back(Json::array({I, 0, 0, "", 0}));
        Require(Bounded->RestoreRoot(Encode(Root), Files.Reader()).has_value(), "bounded complete override root restores");
        const auto Captured = Take(Bounded->Capture(Project, Dataset)); Files.Add(Captured);
        Require(RegionSource::Load(Project, Dataset, Captured.ManifestDigest, Files.Reader()).has_value(),
            "maximum escaped configuration and complete root remain snapshotable");
        Field Storage;
        auto Edit = Change(Storage, {600, 0, 0}, {-100, 1});
        Require(!Bounded->PrepareOverrides(Edit.GetPreview(), Edit.GetChanges()), "513th override denied before logical or physical mutation");
        Require(Bounded->GetRevision() == 2 && Storage.GetRevision() == 0, "capacity denial retains both prior states");

        auto Envelope = Json::parse(Files.Files.at({TerrainArtifactPurpose::Manifest, Captured.ManifestDigest}).begin() + 4,
            Files.Files.at({TerrainArtifactPurpose::Manifest, Captured.ManifestDigest}).end());
        const auto RejectEnvelope = [&](Json Modified) {
            auto Bytes = Encode(Modified); Bytes.insert(Bytes.begin(), {'G', 'T', 'S', '1'});
            const auto Digest = AssetContentId::Hash(Bytes); Files.Files[{TerrainArtifactPurpose::Manifest, Digest}] = Bytes;
            Require(!RegionSource::Load(Project, Dataset, Digest, Files.Reader()), "malformed envelope identity must be rejected");
        };
        auto Bad = Envelope; Bad["Definition"]["Spacing"] = 4294967296ULL; RejectEnvelope(Bad);
        Bad = Envelope; Bad["DatasetHigh"] = static_cast<double>(Dataset.High); RejectEnvelope(Bad);
        Bad = Envelope; Bad["Schema"] = 1.0; RejectEnvelope(Bad);

        Field Authored;
        Take(Authored.Commit(Change(Authored, {0, 0, 0}, {-100, 1})));
        const auto Capture = Take(CaptureTerrain(Authored, Project, Dataset)); Files.Add(Capture);
        auto Manifest = Take(DecodeTerrainManifest(Files.Files.at({TerrainArtifactPurpose::Manifest, Capture.ManifestDigest}), Project, Dataset));
        auto Throwing = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest,
            [](const TerrainArtifactId &, std::size_t) -> std::expected<Bytes, TerrainPersistenceError> { throw std::runtime_error("injected"); }));
        Require(!Throwing->ReadAuthored({0, 0, 0}), "reader exception becomes explicit source failure");
        Require(!Throwing->Capture(Project, Dataset), "missing nonresident artifact prevents a truncated successful snapshot");

        Manifest.Chunks.front().Key = {1, 0, 0};
        auto Mismatched = Take(RegionSource::Create(Definition(RegionSourceKind::Authored), Manifest, Files.Reader()));
        const auto Read = Mismatched->ReadAuthored({1, 0, 0});
        Require(!Read && Read.error() == RegionSourceError::Corrupt, "matching hash does not excuse a wrong leaf key");

        Field Empty;
        const auto Air = Take(EncodeChunk(Take(Empty.Capture(std::array{ChunkKey{}})), {}));
        const auto Digest = AssetContentId::Hash(Air);
        Files.Files[{TerrainArtifactPurpose::Chunk, Digest}] = Air;
        Root = Json::parse(Take(Source->EncodeRoot()));
        Root["Revision"] = 2;
        Root["Regions"] = Json::array({Json::array({0, 0, 0, Digest.ToString(), Air.size()})});
        const auto Restored = Source->RestoreRoot(Encode(Root), Files.Reader());
        Require(!Restored && Restored.error() == RegionSourceError::Corrupt &&
            Source->GetRevision() == 1 && Source->GetOverrides().empty(),
            "explicit air must use the empty reference even if the artifact is canonical");
    }
}
int main() try {
    AuthoredAndOverrides(); ValidationAndBounds();
    std::cout << "[Terrain:Source] Logical sources, nonresident snapshots, overrides and denial passed\n";
    return 0;
} catch (const std::exception &Error) {
    std::cerr << "[Terrain:Source] " << Error.what() << '\n'; return 1;
}
