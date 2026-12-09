// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/terrain/ExteriorHeightArchive.hpp"
#include "gargantuan/terrain/RegionSource.hpp"
#include "gargantuan/terrain/ChunkCodec.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

using namespace gargantuan;
using namespace gargantuan::terrain;
namespace {
    using Bytes=std::vector<std::uint8_t>;
    void Require(bool Value,const char*Message){if(!Value)throw std::runtime_error(Message);}
    template<class T,class E>T Take(std::expected<T,E>Value){Require(Value.has_value(),"expected archive operation success");return std::move(*Value);}
    AssetContentId Digest(std::uint8_t Value){return AssetContentId::Hash(std::array{Value});}
    struct Files {
        std::map<TerrainArtifactId,Bytes>Values;
        TerrainArtifactReader Reader(){return [this](const TerrainArtifactId&Id,std::size_t Maximum)->std::expected<Bytes,TerrainPersistenceError>{
            const auto At=Values.find(Id);if(At==Values.end())return std::unexpected(TerrainPersistenceError::MissingArtifact);
            if(At->second.size()>Maximum)return std::unexpected(TerrainPersistenceError::LimitExceeded);return At->second;
        };}
        void Store(const TerrainCapture&Capture){for(const auto&Artifact:Capture.Artifacts)Values[Artifact.Id]=*Artifact.Bytes;}
    };
    ExteriorHeightDefinition Definition(){return {ExteriorHeightProvider::Baked,"baked-top-v1",-256,-256,256,256,-16,64,4,1,0,1,Digest(3)};}
    ExteriorHeightPayload Payload(){ExteriorHeightPayload Out;Out.MaximumError=.25;Out.Cells.fill(1);
        for(auto&Node:Out.Nodes)Node={20.25,7};return Out;}
    void ArchiveAndSource(){
        const auto Project=*ProjectId::Parse("00112233445566778899aabbccddeeff");
        const auto Dataset=GetTerrainDatasetId(Project);Files Storage;
        auto Source=Take(RegionSource::Create({RegionSourceKind::Authored,{},"map","map-v1","","","materials-v1"},
            TerrainManifest{Project,Dataset,{},{}},Storage.Reader()));
        const auto Canonical=Source->GetBinding();const auto Revision=Source->GetRevision();auto Descriptor=Definition();
        const ExteriorHeightKey Key{0,0,0};const auto P=Payload();
        auto Leaf=Take(EncodeExteriorHeightPatch(Key,P));Require(Leaf.size()==ExteriorHeightPatchBytes,"token-free patch retained runtime header");
        const auto LeafDigest=AssetContentId::Hash(Leaf);
        ExteriorHeightArchive Index{Canonical,Take(BindExteriorHeightArchive(Canonical,{},Descriptor)),{{Key,LeafDigest}}};
        auto Manifest=Take(EncodeExteriorHeightArchive(Index));Descriptor.Manifest=AssetContentId::Hash(Manifest);
        Require(Take(BindExteriorHeightArchive(Canonical,{},Descriptor))==Index.DefinitionBinding,"manifest address caused a metadata self-hash cycle");
        auto Parsed=Take(DecodeExteriorHeightArchive(Manifest,Canonical,{},Descriptor));
        Require(Parsed.Entries==Index.Entries&&Parsed.GetClosureBytes()==Manifest.size()+Leaf.size()&&Parsed.GetResidentBytes()>=sizeof(Parsed),"archive size/accounting changed");
        Storage.Values[{TerrainArtifactPurpose::ExteriorManifest,Descriptor.Manifest}]=Manifest;
        Storage.Values[{TerrainArtifactPurpose::ExteriorPatch,LeafDigest}]=Leaf;
        const auto Visual=Take(Source->ConfigureExteriorHeight(Descriptor));
        Require(Canonical==Source->GetBinding()&&Revision==Source->GetRevision()&&Source->GetExteriorArchiveResidentBytes()>0,"baked attachment changed canonical authority or hid index memory");
        ExteriorHeightRequest Request{Key,Canonical,Visual,Digest(4),0x100000011ULL,0x200000009ULL};
        const auto Frame=Take(Source->ReadExteriorHeight(Request));const std::array<MaterialId,1>Materials{7};
        const auto Decoded=Take(DecodeExteriorHeight(Frame,Request,Descriptor,{},Materials));
        Require(Decoded.Nodes==P.Nodes&&Decoded.Cells==P.Cells,"baked retrieval changed numerical values");
        ++Request.Generation;const auto NewFrame=Take(Source->ReadExteriorHeight(Request));
        Require(NewFrame!=Frame&&Take(DecodeExteriorHeight(NewFrame,Request,Descriptor,{},Materials)).Nodes==P.Nodes,"native baked retrieval retained old generation");
        auto Stale=Request;Stale.VisualBinding=Digest(11);Require(!Source->ReadExteriorHeight(Stale),"old visual binding escaped native retrieval fence");
        auto Missing=Request;Missing.Key.X=1;Require(!Source->ReadExteriorHeight(Missing),"missing baked patch became empty terrain");
        std::stop_source Stop;Stop.request_stop();Require(!Source->ReadExteriorHeight(Request,Stop.get_token()),"canceled retrieval was admitted");
        auto Capture=Take(Source->Capture(Project,Dataset));Storage.Store(Capture);
        Require(Capture.Artifacts.size()==4&&Capture.ClosureBytes<=Source->GetDeclaredClosureBytes(),"captured closure omitted baked artifacts or overflowed declaration");
        auto Loaded=Take(RegionSource::Load(Project,Dataset,Capture.ManifestDigest,Storage.Reader()));
        Require(Loaded->GetBinding()==Canonical&&Loaded->GetRevision()==Revision&&Loaded->GetExteriorHeight()==Descriptor&&
            Loaded->GetExteriorHeightBinding()==Visual&&Loaded->VerifyExteriorHeightArchive().has_value(),"save/reopen lost source/sidecar binding");
        Require(Take(Loaded->ReadExteriorHeight(Request))==NewFrame,"reopen changed current request framing");
        Storage.Values[{TerrainArtifactPurpose::ExteriorPatch,LeafDigest}][40]^=1;
        Require(!Loaded->ReadExteriorHeight(Request)&&!Loaded->VerifyExteriorHeightArchive()&&!Loaded->Capture(Project,Dataset),"corrupt nonresident archive leaf survived read/capture verification");
        Require(GetTerrainArtifactPath({TerrainArtifactPurpose::ExteriorPatch,LeafDigest})->ends_with(".ghp")&&
            GetTerrainArtifactPath({TerrainArtifactPurpose::ExteriorManifest,Descriptor.Manifest})->ends_with(".ghm"),"baked artifacts share a canonical GTCH namespace");
    }
    void MalformedAndLegacy(){
        auto Descriptor=Definition();const auto Canonical=Digest(9);const ExteriorHeightKey Key{-1,-2,1};auto P=Payload();
        const auto Leaf=Take(EncodeExteriorHeightPatch(Key,P));
        auto Short=Leaf;Short.pop_back();Require(!DecodeExteriorHeightPatch(Short,Key,Descriptor,{}),"truncated baked patch accepted");
        Short=Leaf;Short.push_back(0);Require(!DecodeExteriorHeightPatch(Short,Key,Descriptor,{}),"trailing baked bytes accepted");
        Require(!DecodeExteriorHeightPatch(Leaf,{0,0,0},Descriptor,{}),"baked key mismatch accepted");
        P.Nodes[0].Height=std::numeric_limits<double>::quiet_NaN();Require(!EncodeExteriorHeightPatch(Key,P),"nonfinite baked node encoded");
        ExteriorHeightArchive Index{Canonical,Take(BindExteriorHeightArchive(Canonical,{},Descriptor)),{{Key,AssetContentId::Hash(Leaf)}}};
        auto Encoded=Take(EncodeExteriorHeightArchive(Index));Descriptor.Manifest=AssetContentId::Hash(Encoded);
        Require(!DecodeExteriorHeightArchive(Encoded,Digest(10),{},Descriptor),"canonical source mismatch accepted");
        auto Wrong=Descriptor;Wrong.Version="changed";Require(!DecodeExteriorHeightArchive(Encoded,Canonical,{},Wrong),"descriptor mismatch accepted");
        Wrong=Descriptor;Wrong.Manifest=Digest(11);Require(!DecodeExteriorHeightArchive(Encoded,Canonical,{},Wrong),"content address mismatch accepted");
        Index.Entries.push_back(Index.Entries[0]);Require(!EncodeExteriorHeightArchive(Index),"duplicate archive key accepted");
        Index.Entries.pop_back();Index.Entries[0].ByteCount++;Require(!EncodeExteriorHeightArchive(Index),"variable unchecked leaf length accepted");
        const auto Project=*ProjectId::Parse("11223344556677889900aabbccddeeff");const auto Dataset=GetTerrainDatasetId(Project);Files Storage;
        auto Source=Take(RegionSource::Create({RegionSourceKind::Procedural,{},"proc","proc-v1","871904","","materials-v1"}));
        auto Legacy=Take(Source->Capture(Project,Dataset));Storage.Store(Legacy);
        auto Loaded=Take(RegionSource::Load(Project,Dataset,Legacy.ManifestDigest,Storage.Reader()));
        Require(!Loaded->GetExteriorHeight()&&Loaded->GetBinding()==Source->GetBinding(),"legacy envelope behavior changed");
        auto Procedural=Definition();Procedural.Provider=ExteriorHeightProvider::Procedural;Procedural.Manifest={};
        const auto Bound=Take(Source->ConfigureExteriorHeight(Procedural));auto New=Take(Source->Capture(Project,Dataset));Storage.Store(New);
        Loaded=Take(RegionSource::Load(Project,Dataset,New.ManifestDigest,Storage.Reader()));
        Require(Loaded->GetExteriorHeight()==Procedural&&Loaded->GetExteriorHeightBinding()==Bound&&Loaded->GetExteriorArchiveResidentBytes()==0,"procedural descriptor sidecar required a baked artifact");
        const auto&Root=Storage.Values.at({TerrainArtifactPurpose::Manifest,New.ManifestDigest});
        auto Json=nlohmann::json::parse(Root.begin()+4,Root.end());Json["Exterior"]["Unexpected"]=true;
        const auto Text=std::string("GTS1")+Json.dump();Bytes Bad(Text.begin(),Text.end());const auto BadDigest=AssetContentId::Hash(Bad);
        Storage.Values[{TerrainArtifactPurpose::Manifest,BadDigest}]=Bad;
        Require(!RegionSource::Load(Project,Dataset,BadDigest,Storage.Reader()),"unversioned sidecar fields accepted");
    }
    void VersionedGroundworkFloor(){
        const auto Project=*ProjectId::Parse("32145678901234567890aabbccddeeff");const auto Dataset=GetTerrainDatasetId(Project);
        const RegionSourceDefinition CanonicalDefinition{RegionSourceKind::Procedural,{},"GroundworkTerrain",
            "GWI1-GlobalGeography1-32mRegions-1mSamples","871904","Y=-16:64;SixByteSamplesV1","materials-v1"};
        auto Legacy=Definition();Legacy.Provider=ExteriorHeightProvider::Procedural;Legacy.Manifest={};
        Legacy.Version="GWI1-ExteriorSurfaceLayers1";Legacy.MinimumY=0;Legacy.MaximumY=48;
        Legacy.MaximumError=44;Legacy.ErrorLinear=1.04;Legacy.ErrorQuadratic=0;Legacy.ClosedShellDepth=1;
        auto Current=Legacy;Current.Version="GWI1-ExteriorSurfaceLayers2";Current.MinimumY=1;
        std::array<AssetContentId,2>Bindings{};std::array<Bytes,2>Frames{};
        const std::array<MaterialId,1>Materials{7};auto P=Payload();P.MaximumError=0;
        for(auto&Node:P.Nodes)Node.Height=2;
        for(std::size_t N=0;N<2;++N){const auto&D=N?Current:Legacy;Files Storage;
            auto Source=Take(RegionSource::Create(CanonicalDefinition));const auto Canonical=Source->GetBinding();const auto Revision=Source->GetRevision();
            Bindings[N]=Take(Source->ConfigureExteriorHeight(D));
            Require(Source->GetBinding()==Canonical&&Source->GetRevision()==Revision,"floor calibration changed canonical source authority");
            Require(Take(Source->ConfigureExteriorHeight(D))==Bindings[N]&&!Source->ConfigureExteriorHeight(N?Legacy:Current)&&Source->GetExteriorHeight()==D,
                "known saved descriptor was upgraded or lost exact idempotence");
            const auto Capture=Take(Source->Capture(Project,Dataset));Storage.Store(Capture);
            auto Loaded=Take(RegionSource::Load(Project,Dataset,Capture.ManifestDigest,Storage.Reader()));
            Require(Loaded->GetDefinition()==CanonicalDefinition&&Loaded->GetBinding()==Canonical&&Loaded->GetRevision()==Revision&&
                Loaded->GetExteriorHeight()==D&&Loaded->GetExteriorHeightBinding()==Bindings[N]&&Take(Loaded->ConfigureExteriorHeight(D))==Bindings[N],
                "versioned floor did not survive exact native capture/reopen");
            const ExteriorHeightRequest Request{{0,0,0},Canonical,Bindings[N],Digest(4),1,1};
            Frames[N]=Take(EncodeExteriorHeight(Request,P));const auto Decoded=Take(DecodeExteriorHeight(Frames[N],Request,D,{},Materials));
            Require(Decoded.Nodes==P.Nodes&&Decoded.Cells==P.Cells&&Decoded.MaximumError==0,"floor calibration changed numerical body");
            auto Bad=P;Bad.Nodes[0].Height=1.5;
            Require(DecodeExteriorHeight(Take(EncodeExteriorHeight(Request,Bad)),Request,D,{},Materials).has_value()==(N==0),
                "new eligible shell floor was weakened or legacy shell behavior changed");
            Bad=P;Bad.Cells.fill(0);Bad.Nodes[0].Height=.75;
            Require(DecodeExteriorHeight(Take(EncodeExteriorHeight(Request,Bad)),Request,D,{},Materials).has_value()==(N==0),
                "new floor omitted rejected-node validation or changed legacy node behavior");
        }
        Require(Bindings[0]!=Bindings[1]&&Frames[0]!=Frames[1]&&Frames[0].size()==Frames[1].size()&&
            std::equal(Frames[0].begin()+140,Frames[0].end(),Frames[1].begin()+140),
            "versioned visual binding failed to discriminate identical numerical bodies");
        std::cout<<"[Terrain:ExteriorFloor] legacy0/new1 exact bindings/capture/reopen/body parity/stricter node+shell denial PASS\n";
    }
    void PurposeAndClosureBounds(){
        const auto Project=*ProjectId::Parse("12345678901234567890aabbccddeeff");const auto Dataset=GetTerrainDatasetId(Project);
        auto Descriptor=Definition();Descriptor.MinX=Descriptor.MinZ=-MaximumSampleCoordinate;
        Descriptor.MaxXExclusive=Descriptor.MaxZExclusive=MaximumSampleCoordinate;
        ExteriorHeightArchive Archive;
        for(std::size_t Index=0;Index<MaximumExteriorHeightArchiveEntries;++Index)
            Archive.Entries.push_back({{std::int64_t(Index),0,0},Digest(1)});
        const auto ArchiveBytes=Archive.GetClosureBytes();
        const auto BaselineBytes=MaximumTerrainClosureBytes-MaximumSourceOverrideBytes-MaximumSourceEnvelopeBytes-ArchiveBytes;
        std::size_t Count=1;
        while(TerrainManifestHeaderBytes+Count*(TerrainManifestEntryBytes+MaximumChunkArtifactBytes)<BaselineBytes)++Count;
        const auto LeafBytes=BaselineBytes-TerrainManifestHeaderBytes-Count*TerrainManifestEntryBytes;
        const auto LastBytes=LeafBytes-(Count-1)*MaximumChunkArtifactBytes;
        Require(LastBytes>=ChunkArtifactHeaderBytes+6&&LastBytes<MaximumChunkArtifactBytes,"closure boundary fixture is outside canonical entry bounds");
        TerrainManifest Baseline{Project,Dataset,{}, {}};
        for(std::size_t Index=0;Index<Count;++Index)Baseline.Chunks.push_back({{std::int64_t(Index),0,0},{Digest(2).Bytes},
            std::uint32_t(Index+1==Count?LastBytes:MaximumChunkArtifactBytes)});
        Files Storage;
        const auto Configure=[&](TerrainManifest Value){
            auto Source=Take(RegionSource::Create({RegionSourceKind::Authored,{},"budget","budget-v1","","","materials-v1"},std::move(Value),Storage.Reader()));
            Archive.CanonicalBinding=Source->GetBinding();Archive.DefinitionBinding=Take(BindExteriorHeightArchive(Source->GetBinding(),{},Descriptor));
            auto Index=Take(EncodeExteriorHeightArchive(Archive));Descriptor.Manifest=AssetContentId::Hash(Index);
            Storage.Values[{TerrainArtifactPurpose::ExteriorManifest,Descriptor.Manifest}]=Index;
            return std::pair{Source,Source->ConfigureExteriorHeight(Descriptor)};
        };
        auto [Exact,Accepted]=Configure(Baseline);
        Require(Accepted.has_value()&&Exact->GetDeclaredClosureBytes()+MaximumSourceOverrideBytes==MaximumTerrainClosureBytes,
            "exact whole-document closure admission lost its future override reservation");
        ++Baseline.Chunks.back().ByteCount;auto [Over,Denied]=Configure(Baseline);
        Require(!Denied&&Denied.error()==RegionSourceError::Budget&&!Over->GetExteriorHeight(),"one byte over closure ceiling was accepted or partially installed");
        auto TooMany=Archive;TooMany.Entries.push_back({{std::int64_t(MaximumExteriorHeightArchiveEntries),0,0},Digest(1)});
        Require(!EncodeExteriorHeightArchive(TooMany),"archive directory count grew beyond its bound");
        auto Unsorted=Archive;std::swap(Unsorted.Entries[0],Unsorted.Entries[1]);
        Require(!EncodeExteriorHeightArchive(Unsorted),"unsorted archive index was accepted");
        Files WrongPurpose;
        auto Source=Take(RegionSource::Create({RegionSourceKind::Procedural,{},"purpose","purpose-v1","871904","","materials-v1"}, {},WrongPurpose.Reader()));
        Archive.CanonicalBinding=Source->GetBinding();Archive.DefinitionBinding=Take(BindExteriorHeightArchive(Source->GetBinding(),{},Descriptor));
        auto Index=Take(EncodeExteriorHeightArchive(Archive));Descriptor.Manifest=AssetContentId::Hash(Index);
        WrongPurpose.Values[{TerrainArtifactPurpose::Manifest,Descriptor.Manifest}]=Index;
        Require(!Source->ConfigureExteriorHeight(Descriptor),"canonical manifest purpose could satisfy an exterior artifact read");
        std::cout<<"[Terrain:ExteriorArchive] boundary count="<<Archive.Entries.size()<<" archiveBytes="<<ArchiveBytes<<" futureOverrideBytes="<<MaximumSourceOverrideBytes<<'\n';
    }
}
int main()try{
    ArchiveAndSource();MalformedAndLegacy();VersionedGroundworkFloor();PurposeAndClosureBounds();
    std::cout<<"[Terrain:ExteriorArchive] PASS typed token-free framing, current runtime reframe, source/grid/metadata identities, complete capture/reopen, corruption/cancellation and legacy envelopes\n";
}catch(const std::exception&Error){std::cerr<<"[Terrain:ExteriorArchive] "<<Error.what()<<'\n';return 1;}
