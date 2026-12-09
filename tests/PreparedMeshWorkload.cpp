#include "gargantuan/services/AssetService.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/Folder.hpp"
#include "gargantuan/classes/Script.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "gargantuan/services/Lighting.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/filesystem/Project.hpp"
#include "gargantuan/editor/EditorViewport.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/SDLRenderer.hpp"
#include <SDL3/SDL.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <stdexcept>
namespace gargantuan {struct EditorViewportRendererTestAccess {
 static SDLRendererMetrics Metrics(const EditorViewportRenderer &Value){return Value.GetMetricsForTesting();}
};}
using namespace gargantuan;using Json=nlohmann::ordered_json;
namespace {
void Require(bool Value,const char *Message){if(!Value) throw std::runtime_error(Message);}
void Write(const std::filesystem::path &Path,const EditorViewportFrame &Frame){std::ofstream File(Path,std::ios::binary);
 File<<"P6\n"<<Frame.Width<<' '<<Frame.Height<<"\n255\n";File.write(reinterpret_cast<const char *>(Frame.RgbPixels.data()),Frame.RgbPixels.size());Require(bool(File),"capture write");}
RenderPublicationPtr FineControl(RenderPublicationPtr Source){auto Result=std::make_shared<RenderPublication>(*Source);
 Result->Frame.MeshLodEnabled=false;for(auto &Object:Result->Creates) Object.GeometryVariants.reset();for(auto &Object:Result->Updates) Object.GeometryVariants.reset();
 std::erase_if(Result->MeshCreates,[](const auto &Mesh){return IsPreparedMeshDomain(Mesh.Mesh.Domain);});return Result;}
void Run(const std::filesystem::path &Input,const std::filesystem::path &Output){
 std::filesystem::create_directories(Output);auto Game=std::make_shared<DataModel>();auto World=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
 auto Assets=std::dynamic_pointer_cast<AssetService>(Game->GetService("AssetService"));
 DiskFilesystem Filesystem(Input);SourceMount Mount(Filesystem);auto Imported=Assets->ImportProjectAsset(Mount,"Curved.gltf",AssetKind::Mesh);
 Require(Imported.Ok,"glTF source import failed");
 const auto Records=Assets->GetCatalog(false);const auto Mesh=std::ranges::find(Records,AssetKind::Mesh,&AssetRecord::Kind);Require(Mesh!=Records.end(),"imported mesh missing");
 auto Collision=Assets->ResolveCollisionForMesh(Mesh->Reference.Value);Require(bool(Collision),"canonical collision missing");
 const auto Canonical=Assets->GetAsset(Mesh->Reference.Value);
 for(int Y=-2;Y<=2;++Y) for(int X=-2;X<=2;++X){auto Part=std::make_shared<MeshPart>();Part->SetMesh(Mesh->Reference.Value);Part->SetCFrame(CFrame(glm::vec3(X*2.4f,Y*2.4f,0)));Part->SetAnchored(true);Part->SetCastShadow(false);Part->SetParent(World);}
 // Retain an ordinary saved creator source before optional preparation. Later
 // package qualification must run the actual automatic package-time batch.
 const auto SavedRoot=Output/"SavedProject";std::filesystem::create_directories(SavedRoot);
 for(const auto *Name:{"Curved.gltf","Curved.bin"}) std::filesystem::copy_file(Input/Name,SavedRoot/Name);
 DiskFilesystem SavedFilesystem(SavedRoot);Game->Filesystem=&SavedFilesystem;Game->SetName("MeshLodDiagnostic");
 auto Application=std::make_shared<Folder>();Application->SetName("Application");Application->SetParent(Game);
 auto Entry=std::make_shared<Script>();Entry->SetName("ApplicationEntry");Entry->SetRunContext(Enums::RunContext::Client);
 Entry->SetSource("local Menu=Instance.new('ScreenGui'); Menu.Parent=script.Parent; assert(game:SetMainMenu(Menu).Ok)");Entry->SetParent(Application);
 Game->SetApplicationEntry(Entry->GetSourceId());Game->MarkPersistenceSubtreeArchivable();
 auto SavedProject=Project::fromInit(&SavedFilesystem,"MeshLodDiagnostic",Game);
 SavedProject.PersistGameAtomically(SavedProject.CaptureGame(Game,1));
 {auto Reopened=SavedProject.DeserializeGame();Reopened->InitializeLoadedProjectRevision();
  SavedProject.ExportGasPlace(Reopened,SavedRoot/"MeshLodDiagnostic.gasp",std::nullopt);Reopened->Destroy();}
 const auto Start=std::chrono::steady_clock::now();AssetMeshPreparationOptions Options;Options.MeshRoots=Assets->CaptureMeshPreparationRoots(*World);
 const auto Prepared=Assets->PrepareProjectMeshes(Options);Require(Prepared.Prepared==1,"actual source did not prepare");
 const auto CookMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-Start).count();
 const auto Snapshot=Assets->CapturePreparedMeshGeometry();Require(Snapshot.Meshes.size()==1 && Snapshot.Meshes.front().Levels->size()==2,"actual two-level source missing");
 const auto Stats=Assets->ReadMeshPreparationStats();
 Require(Assets->GetAsset(Mesh->Reference.Value)->Asset==Canonical->Asset && Assets->ResolveCollisionForMesh(Mesh->Reference.Value)->Value.Positions==Collision->Value.Positions,"optional preparation changed canonical mesh/collision");
 RenderPublisher Publisher;Publisher.SetMeshLodEnabled(true);const auto Changes=Assets->DrainMeshChanges();Publisher.SetAssetMeshChanges(Changes.Creates,Changes.Removes);
 const auto TextureChanges=Assets->DrainTextureChanges();Publisher.SetUiTextureChanges(TextureChanges.Creates,TextureChanges.Updates,TextureChanges.Removes);
 Require(SDL_InitSubSystem(SDL_INIT_VIDEO),"SDL initialization");struct Guard{~Guard(){SDL_QuitSubSystem(SDL_INIT_VIDEO);}} Video;
 EditorViewportRenderer Candidate(640,480),Fine(640,480);Json Rows=Json::array();
 unsigned CurrentWidth=640,CurrentHeight=480;
 auto Capture=[&](const std::string &Name,float Distance,unsigned Width,unsigned Height,float Fov,bool Reverse){
  Candidate.Resize(Width,Height);Fine.Resize(Width,Height);
  if(Width!=CurrentWidth || Height!=CurrentHeight){Publisher.RequestFullResync();CurrentWidth=Width;CurrentHeight=Height;}
  const auto Camera=MakeLookAtRenderCameraInput({0,0,Distance},{0,0,0},{0,1,0},Fov);
  const auto Publication=Publisher.Publish(*World,Camera,Width,Height);const auto Control=FineControl(Publication);
  const auto Before=EditorViewportRendererTestAccess::Metrics(Candidate),BeforeFine=EditorViewportRendererTestAccess::Metrics(Fine);
  EditorViewportFrame Actual,Expected;if(Reverse){Expected=Fine.Capture(Control);Actual=Candidate.Capture(Publication);}else{Actual=Candidate.Capture(Publication);Expected=Fine.Capture(Control);}
  const auto After=EditorViewportRendererTestAccess::Metrics(Candidate),AfterFine=EditorViewportRendererTestAccess::Metrics(Fine);
  std::uint64_t Sum=0,Changed=0,Above8=0;unsigned Maximum=0;for(std::size_t I=0;I<Actual.RgbPixels.size();++I){const auto Error=unsigned(std::abs(int(Actual.RgbPixels[I])-int(Expected.RgbPixels[I])));Sum+=Error;Changed+=Error!=0;Above8+=Error>8;Maximum=std::max(Maximum,Error);}
  const auto Triangles=After.CameraIndexedTriangles-Before.CameraIndexedTriangles,FineTriangles=AfterFine.CameraIndexedTriangles-BeforeFine.CameraIndexedTriangles;
  Json Row{{"Name",Name},{"Distance",Distance},{"Width",Width},{"Height",Height},{"Fov",Fov},{"Full",Publication->FullResync},{"CameraTriangles",Triangles},{"FineCameraTriangles",FineTriangles},
   {"VariantTriangles",After.GeometryVariantIndexedTriangles-Before.GeometryVariantIndexedTriangles},{"MeanAbsoluteChannelError",double(Sum)/Actual.RgbPixels.size()},
   {"ChangedChannels",Changed},{"Above8Channels",Above8},{"MaxChannelError",Maximum},{"CandidateSubmissionUs",Actual.RenderSubmission.count()},{"FineSubmissionUs",Expected.RenderSubmission.count()},
   {"CandidateReadbackUs",Actual.GpuReadbackWait.count()},{"FineReadbackUs",Expected.GpuReadbackWait.count()},{"ReverseOrder",Reverse}};
  Rows.push_back(Row);std::cout<<"[Render:MeshLOD] "<<Row.dump()<<'\n';
  if(Name.starts_with("capture-")){Write(Output/(Name+"-lod.ppm"),Actual);Write(Output/(Name+"-fine.ppm"),Expected);}
  Require(FineTriangles>0 && Triangles>0,"empty diagnostic frame");
  if(Name=="capture-near") Require(Triangles==FineTriangles && Sum==0,"near fine fallback changed");
  if(Name=="capture-far") Require(Triangles<FineTriangles,"far workload did not reduce actual submitted triangles");
 };
 Capture("capture-near",4,640,480,70,false);Capture("capture-far",24,640,480,70,true);
 Capture("capture-wide",24,1280,720,70,false);Capture("capture-narrow-fov",24,640,480,25,true);
 Capture("capture-return",4,640,480,70,false);
 for(unsigned I=0;I<24;++I) Capture("warm"+std::to_string(I),24,640,480,70,I%2);
 const auto Resource=EditorViewportRendererTestAccess::Metrics(Candidate),FineResource=EditorViewportRendererTestAccess::Metrics(Fine);
 Json Lifecycle;
 Publisher.SetMeshLodEnabled(false);const auto BeforeOff=EditorViewportRendererTestAccess::Metrics(Candidate);
 Capture("capture-off",24,640,480,70,false);
 const auto AfterOff=EditorViewportRendererTestAccess::Metrics(Candidate);
 Require(AfterOff.UploadedBytes==BeforeOff.UploadedBytes && AfterOff.VertexBufferCreations==BeforeOff.VertexBufferCreations,"off full recovery recreated unchanged fine geometry");
 Publisher.SetMeshLodEnabled(true);Capture("capture-on-again",24,640,480,70,true);
 Lifecycle["OffRetiredOptionalClosure"]=true;Lifecycle["OnRecreatedCoarseVertexBuffers"]=EditorViewportRendererTestAccess::Metrics(Candidate).VertexBufferCreations-AfterOff.VertexBufferCreations;
 {
  EditorViewportRenderer Async(640,480);const auto Camera=MakeLookAtRenderCameraInput({0,0,24},{0,0,0},{0,1,0},70);
  RenderProjection Semantic;
  for(unsigned I=0;I<3;++I){Publisher.RequestFullResync();const auto Full=Publisher.Publish(*World,Camera,640,480);
   (void)Semantic.Apply(*Full);Require(bool(Async.TrySubmitPresentation(Full)),"free async LOD slot rejected");}
  const auto BeforeBusy=EditorViewportRendererTestAccess::Metrics(Async);const auto Gap=Publisher.Publish(*World,Camera,640,480);(void)Semantic.Apply(*Gap);
  Require(!Async.TrySubmitPresentation(Gap) && Async.GetPresentationReadiness().RequiresFullResync &&
   EditorViewportRendererTestAccess::Metrics(Async).UploadedBytes==BeforeBusy.UploadedBytes,"busy LOD frame queued native work or failed to request full");
  bool Rejected=false;try{(void)Async.Capture(Gap);}catch(const std::logic_error &){Rejected=true;}Require(Rejected,"broken async LOD delta accepted");
  Publisher.RequestFullResync();const auto Full=Publisher.Publish(*World,Camera,640,480);const auto Recovered=Async.Capture(Full);
  (void)Async.TakeLatestPresentation();EditorViewportRenderer Fresh(640,480);const auto Reference=Fresh.Capture(Full);
  Require(Recovered.RgbPixels==Reference.RgbPixels && !Async.GetReadbackMetrics().Pending && !Async.GetPresentationReadiness().RequiresFullResync,
   "LOD busy recovery differed from fresh independent view or did not drain");
  Require(EditorViewportRendererTestAccess::Metrics(Async).UploadedBytes==BeforeBusy.UploadedBytes,"unchanged full LOD recovery re-uploaded fine/coarse meshes");
  const auto Next=Publisher.Publish(*World,Camera,640,480);Require(bool(Async.TrySubmitPresentation(Next)),"post-recovery LOD submit failed");Async.CancelPresentations();
  Publisher.RequestFullResync();const auto AfterCancel=Publisher.Publish(*World,Camera,640,480);(void)Async.Capture(AfterCancel);(void)Async.TakeLatestPresentation();
  Require(!Async.GetReadbackMetrics().Pending,"cancelled LOD presentation did not retire at explicit barrier");
  Lifecycle["BusyDropNoNativeWork"]=true;Lifecycle["FreshViewExactRecovery"]=true;Lifecycle["UnchangedFullNoMeshReupload"]=true;Lifecycle["CancelDrained"]=true;
 }
 {
  // Real unchanged/changed reimport uses fresh owned source files. The retained
  // ordinary package input and canonical comparison scene are untouched.
  AssetService Reimported;Reimported.LoadProjectAssetSnapshot(Assets->CaptureProjectAssets());
  const auto Before=Reimported.GetAsset(Mesh->Reference.Value);const auto OldGeometry=Reimported.CapturePreparedMeshGeometry();
  const auto Same=Reimported.ReimportProjectAsset(Mount,Mesh->Reference.Value);
  Require(Same.Ok && Reimported.GetAsset(Mesh->Reference.Value)->PreparedMesh==Before->PreparedMesh &&
   Reimported.ReadGeometryPreparationRevision()==OldGeometry.Revision,"unchanged real reimport lost immutable prepared backing");
  const auto ScratchRoot=Output/"ReimportSource";std::filesystem::create_directories(ScratchRoot);
  for(const auto *Name:{"Curved.gltf","Curved.bin"}) std::filesystem::copy_file(Input/Name,ScratchRoot/Name);
  {std::fstream File(ScratchRoot/"Curved.bin",std::ios::in|std::ios::out|std::ios::binary);const float Position=.001f;File.seekp(8);File.write(reinterpret_cast<const char *>(&Position),sizeof(Position));Require(bool(File),"changed source write");}
  DiskFilesystem Scratch(ScratchRoot);SourceMount ChangedMount(Scratch);const auto Changed=Reimported.ReimportProjectAsset(ChangedMount,Mesh->Reference.Value);
  Require(Changed.Ok && Reimported.GetAsset(Mesh->Reference.Value)->ContentId!=Before->ContentId &&
   !Reimported.GetAsset(Mesh->Reference.Value)->PreparedMesh && Reimported.CapturePreparedMeshGeometry().Meshes.empty(),"changed source retained stale prepared witness");
  Require(Reimported.PrepareProjectMeshes(Options).Prepared==1,"changed source could not prepare fresh representation");
  Require(Reimported.CapturePreparedMeshGeometry().Meshes.front().Levels->front().Mesh!=OldGeometry.Meshes.front().Levels->front().Mesh,"changed recipe source reused retired native generation");
  Require(Reimported.DeleteProjectAsset(Mesh->Reference.Value).Ok && Reimported.CapturePreparedMeshGeometry().Meshes.empty(),"source deletion retained published optional availability");
  Lifecycle["UnchangedReimportReuses"]=true;Lifecycle["ChangedReimportRetires"]=true;Lifecycle["FreshGeneration"]=true;Lifecycle["SourceDeletionRetires"]=true;
 }
 std::cout<<"[Render:MeshLOD] native lifecycle "<<Lifecycle.dump()<<'\n';
 Json Levels=Json::array();for(const auto &Level:*Snapshot.Meshes.front().Levels) Levels.push_back({{"Triangles",Level.Value.Mesh.Indices->size()/3},{"Vertices",Level.Value.Mesh.Vertices->size()},{"EstimatedLocalError",Level.Value.EstimatedLocalError}});
 Json Result{{"Adapter",Candidate.GetGpuAdapter()},{"Backend",Candidate.GetGpuBackend()},{"SourceTriangles",Snapshot.Meshes.front().FineIndexCount/3},{"Instances",25},{"CookMs",CookMs},
  {"PreparedCapacityBytes",Stats.PreparedCapacityBytes},{"ArtifactLogicalBytes",Stats.PreparedArtifactBytes},{"ArtifactCapacityBytes",Stats.PreparedArtifactCapacityBytes},
  {"CandidateUploadedBytes",Resource.UploadedBytes},{"FineUploadedBytes",FineResource.UploadedBytes},{"Levels",Levels},{"Rows",Rows},{"Lifecycle",Lifecycle},
  {"Scope","Real bounded glTF import -> asset preparation -> publisher -> native camera. Diagnostic curved mesh, independent fine pixels; CPU submission/readback durations are not GPU timestamps or game FPS. Fine+coarse separately retained."}};
 std::ofstream(Output/"Results.json")<<Result.dump(2);
}
}
int main(int Argc,char **Argv){try{Require(Argc==3,"expected source directory and fresh output directory");BootstrapNativeRuntimeSchema();Run(Argv[1],Argv[2]);return 0;}
catch(const std::exception &Failure){std::cerr<<"[Render:MeshLOD] "<<Failure.what()<<'\n';return 1;}}
