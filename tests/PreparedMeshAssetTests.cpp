#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "assets/AssetImporter.hpp"
#include "gargantuan/runtime/ExecutionDomain.hpp"
#include <nlohmann/json.hpp>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <chrono>
#include <future>
#include <iostream>
#include <new>
#include <stdexcept>
#include <thread>
// One-shot allocator fault in this executable only, inside an actual worker.
// No production failure-injection switch or additional job scheduler is added.
std::atomic_bool FailWorkerAllocation=false;
std::atomic_bool PauseWorkerAllocation=false,WorkerAllocationPaused=false,ReleaseWorkerAllocation=false;
void *operator new(std::size_t Size) {
 if (gargantuan::GetCurrentExecutionDomain()==gargantuan::ExecutionDomain::Worker && PauseWorkerAllocation.exchange(false)) {
  WorkerAllocationPaused=true;while(!ReleaseWorkerAllocation) std::this_thread::yield();
 }
 if (gargantuan::GetCurrentExecutionDomain()==gargantuan::ExecutionDomain::Worker && FailWorkerAllocation.exchange(false)) throw std::bad_alloc();
 if (auto *Pointer=std::malloc(Size?Size:1)) return Pointer;throw std::bad_alloc();
}
void operator delete(void *Pointer) noexcept {std::free(Pointer);}
void operator delete(void *Pointer,std::size_t) noexcept {std::free(Pointer);}
using namespace gargantuan;
using Json=nlohmann::ordered_json;
namespace {
void Require(bool Value,const char *Message) {if(!Value) throw std::runtime_error(Message);}
struct Fixture {
 AssetProjectSnapshot Snapshot;std::array<AssetId,2> Ids{AssetId::New(),AssetId::New()};
 Fixture(unsigned Size=32) {
  auto Vertices=std::make_shared<std::vector<RenderVertex>>();auto Indices=std::make_shared<std::vector<std::uint32_t>>();
  for(unsigned Y=0;Y<=Size;++Y) for(unsigned X=0;X<=Size;++X) {
   const auto U=float(X)/Size,V=float(Y)/Size,Z=.08f*std::sin(U*6.283185f)*std::sin(V*6.283185f);
   Vertices->push_back({.Position={U*2-1,V*2-1,Z},.Normal=glm::normalize(glm::vec3(-.251327f*std::cos(U*6.283185f)*std::sin(V*6.283185f),-.251327f*std::sin(U*6.283185f)*std::cos(V*6.283185f),1)),.TextureCoordinate={U,V}});
  }
  for(unsigned Y=0;Y<Size;++Y) for(unsigned X=0;X<Size;++X) {
   const auto A=Y*(Size+1)+X;for(auto Index:{A,A+1,A+Size+2,A,A+Size+2,A+Size+1}) Indices->push_back(Index);
  }
  ImportedMesh Mesh;Mesh.Vertices=Vertices;Mesh.Indices=Indices;Mesh.Bounds={{-1,-1,-.08f},{1,1,.08f}};
  Mesh.Primitives=std::make_shared<const std::vector<ImportedMeshPrimitive>>(std::vector<ImportedMeshPrimitive>{{0,std::uint32_t(Indices->size()),{}}});Mesh.SubmeshCount=1;
  auto Encoded=EncodeAssetArtifact(ImportedAsset(Mesh),AssetKind::Mesh);Require(bool(Encoded),"canonical fixture encoding");
  const auto Content=AssetContentId::Hash(**Encoded);Snapshot.Artifacts.push_back({".gargantuan/assets/artifacts/"+Content.ToString()+".gasset",*Encoded});
  Json Records=Json::array();
  for(auto Id:Ids) Records.push_back({{"AssetId",Id.ToString()},{"Reference",AssetReference::FromAssetId(Id).Value},{"Kind","Mesh"},
   {"Name","CurvedGrid"},{"Source","assets/grid.glb"},{"ContentId",Content.ToString()},{"ContentRevision",1},{"State","Ready"},{"Diagnostic",nullptr},
   {"SourceGroupId",Id.ToString()},{"LogicalKey","asset"},{"PrimarySourceAsset",true},{"Dependencies",Json::array()}});
  Snapshot.CatalogJson=Json{{"Version",2},{"Assets",Records}}.dump();
 }
};
std::string Ref(AssetId Id){return AssetReference::FromAssetId(Id).Value;}
void Controls() {
 Fixture Data;auto Game=std::make_shared<DataModel>();auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
 auto Assets=std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));Assets->LoadProjectAssetSnapshot(Data.Snapshot);
 const auto Canonical=Assets->GetAsset(Ref(Data.Ids[0]));auto First=std::make_shared<MeshPart>();First->SetMesh(Ref(Data.Ids[0]));First->SetParent(World);
 RenderPublisher Publisher;RenderProjection Projection;
 const auto Publish=[&]{const auto Changes=Assets->DrainMeshChanges();Publisher.SetAssetMeshChanges(Changes.Creates,Changes.Removes);
  auto Packet=Publisher.Publish(*World,MakeLookAtRenderCameraInput({0,0,16},{0,0,0},{0,1,0}),256,256);(void)Projection.Apply(*Packet);return Packet;};
 auto Packet=Publish();Require(Packet->Creates.size()==1 && !Packet->Creates.front().GeometryVariants,"default changed");
 const auto Prepared=Assets->PrepareProjectMeshes();
 Require(Prepared.Prepared==1 && Prepared.Reused==1,"alias preparation/reuse");
 const auto A=Assets->GetAsset(Ref(Data.Ids[0])),B=Assets->GetAsset(Ref(Data.Ids[1]));
 Require(A->PreparedMesh && A->PreparedMesh==B->PreparedMesh && A->Asset==Canonical->Asset && A->ContentRevision==Canonical->ContentRevision,"canonical mutation or duplicate derived backing");
 const auto Stats=Assets->ReadMeshPreparationStats();const auto Snapshot=Assets->CapturePreparedMeshGeometry();
 Require(Snapshot.Meshes.size()==2 && Snapshot.Meshes[0].Levels->front().Mesh!=Snapshot.Meshes[1].Levels->front().Mesh,"alias native identities collide");
 const auto Warm=Assets->PrepareProjectMeshes();Require(Warm.Reused==2 && Assets->ReadGeometryPreparationRevision()==Stats.Revision,"warm availability revision churn");
 Packet=Publish();Require(!Packet->FullResync && Packet->MeshCreates.empty(),"disabled owner polled or coarse published");
 Publisher.SetMeshLodEnabled(true);Packet=Publish();
 Require(Packet->FullResync && Packet->Frame.MeshLodEnabled && Packet->Creates.front().GeometryVariants && Packet->MeshCreates.size()==4,"full source closure missing");
 const auto Binding=Packet->Creates.front().GeometryVariants;
 Packet=Publish();Require(!Packet->FullResync && Packet->MeshCreates.empty() && Packet->Creates.empty(),"warm source publication rebuilt");
 First->SetSize({2,1,1});Packet=Publish();Require(!Packet->FullResync && Packet->Updates.size()==1 && Packet->Updates.front().GeometryVariants==Binding,"transform lost immutable binding/hysteresis");
 First->SetTransparency(.5f);Packet=Publish();Require(!Packet->Updates.front().GeometryVariants,"transparent object retained coarse binding");
 First->SetTransparency(0);Packet=Publish();Require(bool(Packet->Updates.front().GeometryVariants),"opaque restoration failed");
 Publisher.SetMeshLodEnabled(false);Packet=Publish();Require(Packet->FullResync && !Packet->Creates.front().GeometryVariants && Packet->MeshCreates.size()==2,"off did not retire coarse closure");
 const auto Project=Assets->CaptureProjectAssets();AssetService Reload;Reload.LoadProjectAssetSnapshot(Project);
 Require(Reload.ReadMeshPreparationStats().PreparedRecords==2,"project mesh persistence");
 AssetService Runtime;Runtime.LoadRuntimeAssetSnapshot(Assets->CaptureRuntimeAssets());Require(Runtime.ReadMeshPreparationStats().PreparedRecords==2,"runtime mesh persistence");
 auto Damaged=Project;auto Catalog=Json::parse(Damaged.CatalogJson);const auto PreparedId=Catalog["Assets"][0]["PreparedContentId"].get<std::string>();
 std::erase_if(Damaged.Artifacts,[&](const auto &Artifact){return Artifact.RelativePath.ends_with(PreparedId+".gasset");});
 AssetService Fallback;Fallback.LoadProjectAssetSnapshot(Damaged);Require(Fallback.IsAvailable(Ref(Data.Ids[0])) && Fallback.ReadMeshPreparationStats().PreparedRecords==0,"missing optional did not preserve fine");
 AssetMeshPreparationOptions Empty;Empty.MeshRoots=std::vector<AssetId>{};(void)Assets->PrepareProjectMeshes(Empty);
 Require(Assets->ReadMeshPreparationStats().PreparedRecords==0 && Assets->ReadGeometryPreparationRevision()>Stats.Revision,"empty demand did not retire source availability");
 (void)Assets->PrepareProjectMeshes();const auto NewSnapshot=Assets->CapturePreparedMeshGeometry();
 Require(NewSnapshot.Meshes.front().Levels->front().Mesh!=Snapshot.Meshes.front().Levels->front().Mesh,"re-admission reused retired generation");
 AssetService Pressure;Pressure.LoadProjectAssetSnapshot(Data.Snapshot);AssetMeshPreparationOptions Tiny;Tiny.MaximumPreparedBytes=1;
 const auto Denied=Pressure.PrepareProjectMeshes(Tiny),Again=Pressure.PrepareProjectMeshes(Tiny);
 Require(Denied.Prepared==0 && Again.SkippedUnchanged==2 && Pressure.ReadGeometryPreparationRevision()==0,"unchanged denial retried or changed revision");
 AssetCancellationToken Cancelled;Cancelled.Cancel();Require(Pressure.PrepareProjectMeshes({},Cancelled).Cancelled,"pre-cancellation");
 Require(Pressure.PrepareProjectMeshes().Prepared==1,"quota relief did not retry");
 AssetService Transient;Transient.LoadProjectAssetSnapshot(Data.Snapshot);AssetMeshPreparationOptions One;One.MeshRoots=std::vector<AssetId>{Data.Ids[0]};
 FailWorkerAllocation=true;const auto Failed=Transient.PrepareProjectMeshes(One);
 Require(!FailWorkerAllocation && Failed.Prepared==0 && Failed.Deferred==1 && Transient.IsAvailable(Ref(Data.Ids[0])),"worker allocation failure was not exercised/fine fallback lost");
 const auto Retried=Transient.PrepareProjectMeshes(One);Require(Retried.Prepared==1 && Retried.SkippedUnchanged==0,"transient failure poisoned unchanged source retry");
 const auto HandoffValue=Transient.GetAsset(Ref(Data.Ids[0]))->PreparedMesh;
 One.MeshRoots=std::vector<AssetId>{Data.Ids[1]};const auto Handoff=Transient.PrepareProjectMeshes(One);
 Require(Handoff.Prepared==0 && Handoff.Reused==1 && Transient.GetAsset(Ref(Data.Ids[1]))->PreparedMesh==HandoffValue &&
  !Transient.GetAsset(Ref(Data.Ids[0]))->PreparedMesh && Transient.ReadMeshPreparationStats().PreparedRecords==1,"scoped alias handoff recooked or retained undemanded owner");
 First->SetTransparency(.5f);Publisher.SetMeshLodEnabled(true);Packet=Publish();
 Require(Packet->FullResync && !Packet->Creates.front().GeometryVariants,"initial nonopaque source was admitted");
 First->SetTransparency(0);Packet=Publish();Require(Packet->FullResync && Packet->Creates.front().GeometryVariants,"new opaque eligibility did not retry source admission");
 std::cout<<"[Assets:MeshLOD] aliases/currentness/warm/transform/opacity/off/project/runtime/missing optional/generation/pressure/cancel passed retainedCapacity="<<Stats.PreparedCapacityBytes<<" artifactBytes="<<Stats.PreparedArtifactBytes<<'\n';
}
void PublicationPressure() {
 Fixture Data;auto Game=std::make_shared<DataModel>();auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
 auto Assets=std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));Assets->LoadProjectAssetSnapshot(Data.Snapshot);
 Require(Assets->DeleteProjectAsset(Ref(Data.Ids[1])).Ok,"remove unused alias");(void)Assets->PrepareProjectMeshes();
 auto Part=std::make_shared<MeshPart>();Part->SetMesh(Ref(Data.Ids[0]));Part->SetParent(World);
 const auto Resource=Assets->ResolveMeshResource(Ref(Data.Ids[0]));Require(bool(Resource),"pressure source missing");
 const RenderMeshCreate Fine{Resource->Mesh,Resource->ContentRevision,Resource->ContentRevision,Resource->Value.Vertices,Resource->Value.Indices,Resource->Value.Bounds};
 for (const std::size_t Limit:{std::size_t(90000),std::size_t(256000)}) {
  RenderDirtyLimits Limits;Limits.MaximumPublicationBytes=Limit;RenderDirtyAccumulator Dirty(Limits);RenderPublisher Publisher(&Dirty);Publisher.SetMeshLodEnabled(true);Publisher.SetAssetMeshChanges({Fine},{});
  RenderProjection Projection;const auto Publish=[&]{auto Packet=Publisher.Publish(*World,{},256,256);(void)Projection.Apply(*Packet);return Packet;};
  auto Packet=Publish();Require(Packet->Creates.size()==1,"pressure object missing");
  if (Limit==90000) {
   Require(!Packet->Creates.front().GeometryVariants && Packet->MeshCreates.size()==1,"full over-capacity bundle did not preserve complete fine");
   for(int I=0;I<4;++I){Part->SetColor(Color3(float(I)/4, .4f,.2f));Dirty.Mark(Game->GetObjectId(),Part->GetObjectId(),RenderUpdateDomain::Material);
    Publisher.SetUiFrame(RenderUiFrame{256,256,1,{}});Require(!Publish()->FullResync,"unchanged denied source/color/UI spun full publication");}
  } else {
   Require(bool(Packet->Creates.front().GeometryVariants),"pressure fixture was not initially admitted");
   RenderUiBatch Batch;Batch.Vertices.resize((Limit-sizeof(RenderPublication)-sizeof(RenderObjectUpdate)-sizeof(RenderUiBatch)-12-128)/sizeof(RenderUiVertex));Batch.Indices={0,1,2};
   Publisher.SetUiFrame(RenderUiFrame{256,256,1,{Batch}});Dirty.Mark(Game->GetObjectId(),Part->GetObjectId(),RenderUpdateDomain::Transform);
   Packet=Publish();Require(!Packet->FullResync && Packet->Updates.size()==1 && !Packet->Updates.front().GeometryVariants,"raw-fits optional-overflow did not drop metadata to fine");
   for(int I=0;I<4;++I){Batch.Vertices[0].Color.r=float(I)/4;Publisher.SetUiFrame(RenderUiFrame{256,256,1,{Batch}});
    Dirty.Mark(Game->GetObjectId(),Part->GetObjectId(),RenderUpdateDomain::Material);Packet=Publish();
    Require(!Packet->FullResync && !Packet->Updates.front().GeometryVariants,"same-size UI/color resurrected omitted variant or spun full");}
   Publisher.SetUiFrame(RenderUiFrame{256,256,1,{}});Packet=Publish();Require(Packet->FullResync && Packet->Creates.front().GeometryVariants,"actual freed UI capacity did not retry full admission");
  }
 }
 std::cout<<"[Assets:MeshLOD] full denial, incremental raw-fit optional overflow, stable omission, unchanged-color/UI no-spin and actual UI relief passed\n";
}
void LoadAndDrainBounds() {
 Fixture Data;AssetService Producer,Empty;Producer.LoadProjectAssetSnapshot(Data.Snapshot);(void)Producer.PrepareProjectMeshes();
 auto Snapshot=Producer.CaptureProjectAssets();const auto Owner=Producer.ReadMeshPreparationStats();
 const auto EmptyCpu=Empty.ReadTexturePreparationStats().CanonicalDecodedBytes;
 const auto PerMesh=(Producer.ReadTexturePreparationStats().CanonicalDecodedBytes-EmptyCpu)/2;
 const auto Descriptors=2*sizeof(AssetMeshLodResource);
 const auto Optional=Owner.PreparedCapacityBytes-2*Descriptors+Owner.PreparedArtifactCapacityBytes;
 const auto Approximate=(AssetLimits::MaximumCpuCacheBytes-EmptyCpu)/PerMesh;
 const auto Count=(AssetLimits::MaximumCpuCacheBytes-EmptyCpu-Optional-Approximate*Descriptors/2)/PerMesh;
 auto Catalog=Json::parse(Snapshot.CatalogJson);const Json Template=Catalog["Assets"][0];Catalog["Assets"]=Json::array();
 for(std::size_t I=0;I<Count;++I){auto Record=Template;const auto Id=AssetId::New();Record["AssetId"]=Id.ToString();Record["Reference"]=Ref(Id);Record["SourceGroupId"]=Id.ToString();Catalog["Assets"].push_back(std::move(Record));}
 Snapshot.CatalogJson=Catalog.dump();AssetService Loaded;Loaded.LoadProjectAssetSnapshot(Snapshot);
 const auto Stats=Loaded.ReadMeshPreparationStats();const auto Cpu=Loaded.ReadTexturePreparationStats().CanonicalDecodedBytes;
 Require(Stats.PreparedRecords>0 && Stats.PreparedRecords<Count && !Stats.DescriptorReservedBytes &&
  Cpu+Stats.PreparedCapacityBytes+Stats.PreparedArtifactCapacityBytes<=AssetLimits::MaximumCpuCacheBytes &&
  Stats.PreparedCapacityBytes+Stats.PreparedArtifactCapacityBytes<=16*1024*1024,"aliased load did not accumulate future descriptors/retain fine under tight CPU bound");
 Require(std::ranges::count_if(Loaded.GetCatalog(false),[](const auto &Record){return Record.State==AssetState::Ready;})==Count,"optional descriptor pressure damaged canonical source");
 std::cout<<"[Assets:MeshLOD] tight alias load records="<<Count<<" prepared="<<Stats.PreparedRecords<<" combinedCpu="<<Cpu+Stats.PreparedCapacityBytes+Stats.PreparedArtifactCapacityBytes<<'\n';
 for(bool Cancel:{false,true}) {
  AssetService Service;Service.LoadProjectAssetSnapshot(Data.Snapshot);AssetMeshPreparationOptions One;One.MeshRoots=std::vector<AssetId>{Data.Ids[0]};AssetCancellationToken Token;
  WorkerAllocationPaused=false;ReleaseWorkerAllocation=false;PauseWorkerAllocation=true;
  struct ReleaseGuard{~ReleaseGuard(){ReleaseWorkerAllocation=true;PauseWorkerAllocation=false;}};
  auto Work=std::async(std::launch::async,[&]{return Service.PrepareProjectMeshes(One,Token);});
  ReleaseGuard Release;
  const auto Deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
  while(!WorkerAllocationPaused && Work.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready && std::chrono::steady_clock::now()<Deadline) std::this_thread::yield();
  if(!WorkerAllocationPaused){ReleaseWorkerAllocation=true;Require(false,"real worker allocation pause not observed");}
  Require(Service.ReadMeshPreparationStats().InFlightReservedBytes>0,"paused immutable worker lost its charged reservation");
  if(Cancel) Token.Cancel();else Require(Service.DeleteProjectAsset(Ref(Data.Ids[0])).Ok,"source deletion during prepared worker failed");
  ReleaseWorkerAllocation=true;const auto Result=Work.get();
  Require((Cancel?Result.Cancelled:Result.Stale==1) && Service.ReadMeshPreparationStats().PreparedRecords==0 &&
   Service.ReadMeshPreparationStats().InFlightReservedBytes==0,"cancelled/stale completion admitted or failed to drain");
 }
 std::cout<<"[Assets:MeshLOD] actual worker source deletion/currentness, cancellation and charged drain passed\n";
}
}
int main(){try{BootstrapNativeRuntimeSchema();Controls();PublicationPressure();LoadAndDrainBounds();return 0;}catch(const std::exception &Failure){std::cerr<<"[Assets:MeshLOD] "<<Failure.what()<<'\n';return 1;}}
