// Copyright (c) 2026 Team Fireworks
// SPDX-License-Identifier: MPL-2.0
#include "gargantuan/blockgrid/Edit.hpp"
#include "gargantuan/blockgrid/VisualSource.hpp"
#include "gargantuan/classes/BlockGrid.hpp"
#include "gargantuan/classes/DataModel.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"
#include "gargantuan/render/RenderExtractor.hpp"
#include "gargantuan/render/RenderProjection.hpp"
#include "gargantuan/runtime/MutationGateway.hpp"
#include "gargantuan/services/Workspace.hpp"
#include "render/BlockGridFaceMaterial.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace gargantuan;

namespace gargantuan {
	struct WorldRootTestAccess {
		static void Visuals(WorldRoot &World,WorldVisualPolicy Policy){World.VisualPolicy=std::make_unique<const WorldVisualPolicy>(Policy);++World.VisualPolicyRevision;}
	};
	// Trusted immutable-source fixture. Public Lua admission/authority has its
	// separate binding regression; this fixture isolates CPU publication reuse.
	struct LogicalVisualPublicationTestAccess {
		static void Bind(BlockGrid &Grid,const std::shared_ptr<blockgrid::VisualSource> &Source,WorldRoot &World){
			Grid.LogicalVisualSource=Source;(void)Grid.EnsureAssetBindings();World.NoteLogicalVisualSource();
			Grid.VisualSourceContext={World.GetSpatialActivation(),Grid.GetDomainMembershipRevision(),Grid.GetConfigurationRevision(),Grid.GetAssetPublicationRevision(),Grid.GetField().GetPublicRevision()};
		}
		static void Resident(BlockGrid &Source,const std::shared_ptr<BlockGrid> &Grid){
			Source.VisualResidents.emplace(BlockGrid::VisualResidentKey{Grid->GetObjectId(),{0,0,0,8,8,8}},BlockGrid::VisualResident{Grid,{{0,0,0},{8,8,8}},Grid->GetDomainMembershipRevision(),Grid->GetConfigurationRevision()});
		}
		static bool Prepare(RenderPublisher &Publisher,WorldRoot &World,RenderPublication &Packet,std::size_t Budget=64*1024*1024,bool OrdinaryLod=false,std::size_t *Attempts=nullptr){
			RenderPublisher::LogicalTiles Next;RenderPublisher::LogicalDescriptors Descriptors;RenderPublisher::LogicalReuseState Reuse;RenderPublisher::GridMeshes Grids;
			if(OrdinaryLod&&!Publisher.PublishedLogicalDescriptors.empty()){
				RenderPublisher::PublishedGrid Grid;Grid.LodWorld=World.GetObjectId();Grid.LodWorldActivation=World.GetSpatialActivation();
				auto Pages=std::make_shared<std::map<std::array<std::int32_t,3>,RenderPublisher::PublishedGrid::Page>>();
				RenderPublisher::PublishedGrid::Page Page;Page.LodResource=Publisher.PublishedLogicalDescriptors.begin()->second.Resource;Pages->emplace(std::array<std::int32_t,3>{0,0,0},std::move(Page));Grid.Pages=std::move(Pages);Grids.emplace(ObjectId{987,1},std::move(Grid));
			}
			const bool Changed=Publisher.PrepareLogicalBlockGrids(World,Grids,Packet,Budget,Next,Descriptors,Reuse);
			if(Attempts)*Attempts=Reuse.DescriptorPreparations;
			if(Changed){Publisher.PublishedLogicalTiles=std::move(Next);Publisher.PublishedLogicalDescriptors=std::move(Descriptors);Publisher.PublishedLogicalReuse=std::move(Reuse);}
			if(Packet.BlockGridDraws)Publisher.LastBlockGridDraws=Packet.BlockGridDraws;return Changed;
		}
		static const void *Instances(const RenderPublisher &Publisher){return Publisher.PublishedLogicalTiles.empty()?nullptr:Publisher.PublishedLogicalTiles.begin()->second.Instances.data();}
		static std::size_t InstanceCapacity(const RenderPublisher &Publisher){std::size_t Count{};for(const auto &[Key,T]:Publisher.PublishedLogicalTiles)Count+=T.Instances.capacity();return Count;}
		static bool Complete(const RenderPublisher &Publisher){return Publisher.PublishedLogicalReuse&&Publisher.PublishedLogicalReuse->Complete;}
		static bool Retrying(const RenderPublisher &Publisher){return Publisher.PublishedLogicalReuse&&Publisher.PublishedLogicalReuse->RetryWithoutChange;}
		static std::size_t EmptyProofs(const RenderPublisher&Publisher){return std::ranges::count_if(Publisher.PublishedLogicalDescriptors,[](const auto&V){return V.second.Empty;});}
		static std::size_t ProofBytes(const RenderPublisher&Publisher){std::size_t N{};for(const auto&[K,D]:Publisher.PublishedLogicalDescriptors)if(D.Empty)N+=D.Bytes;return N;}
		static bool CapacityDenied(std::span<const RenderExtractionDiagnostic> Denials,ObjectId Owner){return RenderPublisher::HasLogicalCapacityDenial(Denials,Owner);}
	};
}

namespace {
	void Require(bool Condition, const char *Message) {
		if (!Condition) throw std::runtime_error(Message);
	}

	void Run() {
		// Two MASK cubes retain both authored front faces, but their redundant
		// double-sided backs must not compete at the same shared plane.
		for (bool CoveredPixels:{false,true}) {
			blockgrid::Field Faces;
			auto Binding=std::make_shared<blockgrid::AssetBinding>();
			Binding->Material=std::string(32,'1');
			Binding->Pins.push_back({Binding->Material,std::string(64,'2'),static_cast<std::uint8_t>(AssetKind::Material)});
			auto View=std::make_shared<blockgrid::ResolvedBlockAssets>();
			RenderMaterialState Material;Material.OpacityMode=RenderOpacityMode::Masked;Material.DoubleSided=true;
			View->Material=Material;View->FullyOpaque=false;View->FullPixelCoverage.fill(CoveredPixels);Binding->Resolved=View;
			blockgrid::Definition Definition;Definition.Key="project:leaf";Definition.Assets=Binding;
			Require(Faces.Define(Definition),"leaf definition");
			const auto Id=Faces.GetDefinitionId(Definition.Key);
			const blockgrid::Write Pair{{{0,0,0},{2,1,1}},{Id,0}};
			Require(Faces.Apply(std::span(&Pair,1)),"leaf pair");
			Require(BlockGridCubeFaceMaterial(Faces,{0,0,0},0,Material).DoubleSided==!CoveredPixels &&
				BlockGridCubeFaceMaterial(Faces,{1,0,0},1,Material).DoubleSided==!CoveredPixels,
				"shared covered plane must have one authored front per side, cutouts retain backs");
			Require(BlockGridCubeFaceMaterial(Faces,{0,0,0},1,Material)==Material,
				"outside leaf silhouette/back material changed");
			const blockgrid::Write Remove{{{1,0,0},{2,1,1}},{}};
			Require(Faces.Apply(std::span(&Remove,1)),"leaf removal");
			Require(BlockGridCubeFaceMaterial(Faces,{0,0,0},0,Material)==Material,
				"removed neighbor must restore authored back without camera-owned state");
			if (CoveredPixels) for (unsigned Rotation=0;Rotation<24;++Rotation) {
				View->FullPixelCoverage.fill(false);View->FullPixelCoverage[0]=true;
				for (unsigned Face=0;Face<6;++Face) {
					std::array<int,3> Position{};Position[Face/2]=(Face&1)?-1:1;
					const blockgrid::Cell Neighbor{Position[0],Position[1],Position[2]};
					const blockgrid::Write Put{blockgrid::SingleCell(Neighbor),{Id,static_cast<std::uint8_t>(Rotation)}};
					Require(Faces.Apply(std::span(&Put,1)),"oriented neighbor seed");
					const auto FaceMaterial=BlockGridCubeFaceMaterial(Faces,{0,0,0},Face,Material);
					Require(FaceMaterial.DoubleSided==(blockgrid::RotateFace(0,Rotation)!=(Face^1)),
						"coverage must follow the opposing authored face through every cube orientation");
					const blockgrid::Write Clear{blockgrid::SingleCell(Neighbor),{}};
					Require(Faces.Apply(std::span(&Clear,1)),"oriented neighbor cleanup");
				}
			}
		}
		BootstrapNativeRuntimeSchema();
		auto Game = std::make_shared<DataModel>();
		auto Space = std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		auto Grid = std::make_shared<BlockGrid>();
		blockgrid::Field Field;
		std::vector<blockgrid::Write> Writes;
		for (int Z = 0; Z < 32; ++Z)
			for (int X = 0; X < 16; ++X)
				if ((X + Z) % 2 == 0) Writes.push_back({blockgrid::SingleCell({X,0,Z}),{blockgrid::Stone,0}});
		Require(Field.Apply(Writes), "checkerboard seed");
		Grid->RestoreField(std::move(Field));
		Grid->SetParent(Space);
		RenderProjection Projection;
		RenderPublisher Publisher;
		const auto Camera = MakeLookAtRenderCameraInput({10,17,47},{8,1,12},{0,1,0},75);
		const auto Publish = [&] {
			auto Packet = Publisher.Publish(*Space,Camera,320,240);
			Require(Packet && Packet->VisualAttachmentsComplete,"incomplete render publication");
			(void)Projection.Apply(*Packet);
			return Packet;
		};
		const auto Edit = [&](blockgrid::Cell Cell, std::uint16_t Value) {
			auto Request = std::make_shared<blockgrid::EditRequest>();
			Request->Writes.push_back({blockgrid::SingleCell(Cell),{Value,0}});
			MutationGateway Gateway;
			Require(Gateway.Apply(SubmitBlockGridEditCommand{Grid->GetObjectId(),Game->GetObjectId(),Request},
				ScriptSecurityContext::CoreTrusted()).Succeeded(),"cell mutation failed");
		};
		const auto Cold = Publish();
		Require(Cold->MeshCreates.size() == 1, "missing initial grid mesh");
		Edit({4,0,4},blockgrid::Air);
		const auto Deleted = Publish();
		Require(Deleted->MeshCreates.empty() && Deleted->MeshRemoves.empty() && Deleted->MeshVertexUpdates.size() == 1,
			"isolated deletion replaced the grid");
		const auto &Patch = Deleted->MeshVertexUpdates.front();
		Require(Patch.Vertices->size() == 24 && Patch.FirstVertex > 0 &&
			std::ranges::all_of(*Patch.Vertices,[&](const RenderVertex &Vertex) { return Vertex.Position == Patch.Vertices->front().Position; }),
			"removed cell still has a visible face");
		Edit({4,0,4},blockgrid::Brick);
		const auto Restored = Publish();
		Require(Restored->MeshCreates.empty() && Restored->MeshVertexUpdates.size() == 1,"restoration replaced the grid");
		const auto &New = Restored->MeshVertexUpdates.front();
		for (std::size_t I = 0; I < New.Vertices->size(); ++I)
			Require(New.Vertices->at(I).Position == Cold->MeshCreates.front().Vertices->at(Patch.FirstVertex + I).Position &&
				New.Vertices->at(I).Tint[0] == 150,"restored face or tint differs from source");
		Edit({4,0,4},blockgrid::Air);
		(void)Publish();
		Publisher.RequestFullResync();
		const auto Full = Publish();
		Require(Full->FullResync && Full->MeshCreates.size() == 1 &&
			Full->MeshCreates.front().Vertices->size() == 255 * 24,"full resync resurrected removed cells");
		Edit({1,0,0},blockgrid::Stone);
		const auto Joined = Publish();
		Require(Joined->MeshCreates.size() == 1 && Joined->MeshVertexUpdates.empty(),"new shared faces need a topology rebuild");
		Game->Destroy();
	}
	void LogicalReuse() {
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","reuse-v1","seed","fixture"});
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,2}};const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};
		const auto Fill=[&](bool Large){
			Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());const std::size_t Total=Large?20480:1;
			for(std::size_t Start=0;Start<Total;Start+=4096){const auto R=Source->Take(Issuer,blockgrid::VisualSource::Clock::now());Require(bool(R),"reuse source fixture request missing");
				auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=R->Token;Result->More=Start+4096<Total;
				for(auto I=Start;I<std::min(Start+4096,Total);++I){const glm::vec3 P{float(I%32)*2+1,float(I/(32*32))*2+1,float((I/32)%32)*2+1};Result->Features.push_back({P,P+glm::vec3(1),{Large?blockgrid::Stone:blockgrid::Brick,0}});}
				Require(Source->Complete(Result,Issuer,Grid->GetField(),blockgrid::VisualSource::Clock::now()).empty(),"reuse source fixture admission failed");
			}
		};
		Fill(true);Plan.Roots.push_back({1,0,0,2});Plan.Leaves=Plan.Roots;Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());
		const auto AirRequest=Source->Take(Issuer,blockgrid::VisualSource::Clock::now());Require(bool(AirRequest),"empty root fixture request missing");
		auto Air=std::make_shared<blockgrid::VisualSourceResult>();Air->Token=AirRequest->Token;Require(Source->Complete(Air,Issuer,Grid->GetField(),blockgrid::VisualSource::Clock::now()).empty(),"empty root fixture admission failed");
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);
		RenderPublisher Publisher;RenderPublication Initial;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Initial)&&Initial.MeshCreates.size()==1,"large shared logical descriptor was not prepared");
		RenderPublication Warm;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Warm)&&Warm.BlockGridDraws&&Warm.BlockGridDraws->size()==20480,"complete large logical cohort was not admitted");
		Require(Warm.LogicalBlockGridCoverage&&Warm.LogicalBlockGridCoverage->Required==2&&Warm.LogicalBlockGridCoverage->Held==2&&Warm.LogicalBlockGridCoverage->Incomplete==0,"certified empty root was missing from actual held renderer coverage");
		Require(LogicalVisualPublicationTestAccess::Complete(Publisher),"prepared logical closure was not reusable");
		Require(LogicalVisualPublicationTestAccess::InstanceCapacity(Publisher)==20480,"known cube closure retained avoidable geometric capacity padding");
		Plan.Roots.push_back({2,0,0,2});Plan.Leaves=Plan.Roots;Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());RenderPublication SourcePending;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,SourcePending)&&SourcePending.LogicalBlockGridCoverage&&SourcePending.LogicalBlockGridCoverage->Required==3&&SourcePending.LogicalBlockGridCoverage->Held==2&&SourcePending.LogicalBlockGridCoverage->Incomplete==1&&SourcePending.LogicalBlockGridCoverage->CapacityBlocked==0,"renderer coverage mistook pending source demand for held or capacity-blocked geometry");
		Plan.Roots.pop_back();Plan.Leaves=Plan.Roots;Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());RenderPublication DemandRetire;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,DemandRetire)&&DemandRetire.LogicalBlockGridCoverage->Required==2&&DemandRetire.LogicalBlockGridCoverage->Held==2,"source-demand retirement did not update copied coverage");
		const auto *Instances=LogicalVisualPublicationTestAccess::Instances(Publisher);
		for(unsigned I=0;I<100;++I){RenderPublication Quiet;
			Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Quiet)&&!Quiet.BlockGridDraws&&Quiet.MeshCreates.empty()&&Quiet.MeshRemoves.empty()&&LogicalVisualPublicationTestAccess::Instances(Publisher)==Instances,
				"stable opportunity rebuilt/copied the large logical instance closure");
		}
		std::ranges::reverse(Plan.Roots);Plan.Leaves=Plan.Roots;Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());RenderPublication PriorityOnly;
		Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,PriorityOnly)&&!PriorityOnly.BlockGridDraws&&LogicalVisualPublicationTestAccess::Instances(Publisher)==Instances,"camera request-priority change rebuilt an unchanged source set");
		RenderObjectCreate Legacy;Legacy.Item.Object=Grid->GetObjectId();Legacy.Mesh=RenderMeshIdentity{900000,1,RenderMeshDomain::BlockGrid};
		RenderPublication Ordinary;Ordinary.BlockGridDraws=std::make_shared<const RenderTerrainDraws>(RenderTerrainDraws{Legacy});
		Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Ordinary)&&Ordinary.BlockGridDraws->size()==20481&&!Ordinary.BlockGridDraws->front().LogicalInstance&&Ordinary.BlockGridDraws->back().LogicalInstance&&LogicalVisualPublicationTestAccess::Instances(Publisher)==Instances,
			"ordinary draw delta lost the prior logical closure or copied logical maps");
		RenderPublication RemoveOrdinary;RemoveOrdinary.BlockGridDraws=std::make_shared<const RenderTerrainDraws>();
		Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,RemoveOrdinary)&&RemoveOrdinary.BlockGridDraws->size()==20480,"ordinary retirement reused an obsolete merged draw vector");
		RenderPublication Full;Full.FullResync=true;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Full)&&Full.MeshCreates.size()==1&&Full.BlockGridDraws&&Full.BlockGridDraws->size()==20480,"full resync skipped retained logical mesh republication");
		auto Resident=std::make_shared<BlockGrid>();Resident->SetCanCollide(false);Resident->SetCanQuery(false);Resident->SetParent(Space);
		LogicalVisualPublicationTestAccess::Resident(*Grid,Resident);RenderPublication Clipped;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Clipped)&&Clipped.BlockGridDraws&&Clipped.BlockGridDraws->size()==20416,"new exact resident bounds failed to invalidate logical reuse");
		Resident->Destroy();RenderPublication Unclipped;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Unclipped)&&Unclipped.BlockGridDraws&&Unclipped.BlockGridDraws->size()==20480,"retired exact owner left cached suppression");
		Policy.DetailedDistance=64;WorldRootTestAccess::Visuals(*Space,Policy);RenderPublication PolicyChange;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,PolicyChange),"policy revision did not invalidate logical reuse");
		RenderPublication LodChange;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,LodChange,64*1024*1024,true),"ordinary LOD budget usage did not invalidate logical reuse");
		RenderPublication LodRetire;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,LodRetire),"ordinary LOD budget retirement did not invalidate logical reuse");
		auto SmallPolicy=Policy;SmallPolicy.ResidentGeometryBudget=1024*1024;WorldRootTestAccess::Visuals(*Space,SmallPolicy);
		RenderPublication Shrink;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Shrink)&&!LogicalVisualPublicationTestAccess::Complete(Publisher),"small resident policy incorrectly certified the large cohort");
		// One changed-state withdrawal can progress; settle to the actual denial.
		for(unsigned I=0;I<4&&LogicalVisualPublicationTestAccess::Retrying(Publisher);++I){RenderPublication Denied;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Denied),"pending renderer progress was frozen");}
		Require(!LogicalVisualPublicationTestAccess::Retrying(Publisher)&&!LogicalVisualPublicationTestAccess::Complete(Publisher),"persistent capacity denial remained an unconditional retry");
		for(unsigned I=0;I<100;++I){RenderPublication Blocked;Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Blocked)&&!Blocked.BlockGridDraws&&!Blocked.Diagnostics.empty()&&!LogicalVisualPublicationTestAccess::Complete(Publisher),"unchanged denied cohort rebuilt its large closure or hid its denial");
			Require(Blocked.LogicalBlockGridCoverage&&Blocked.LogicalBlockGridCoverage->Required==2&&Blocked.LogicalBlockGridCoverage->Held==1&&Blocked.LogicalBlockGridCoverage->Incomplete==1&&Blocked.LogicalBlockGridCoverage->CapacityBlocked==1,"source-ready roots were falsely reported as renderer-held under capacity denial");}
		WorldRootTestAccess::Visuals(*Space,Policy);RenderPublication MoreBudget;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,MoreBudget)&&(LogicalVisualPublicationTestAccess::Complete(Publisher)||LogicalVisualPublicationTestAccess::Retrying(Publisher)),"restored policy budget did not resume bounded preparation");
		RenderPublication FinishedBudget;if(!LogicalVisualPublicationTestAccess::Complete(Publisher))Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,FinishedBudget),"remaining prepared descriptor work was frozen");
		const auto FinishedDraws=FinishedBudget.BlockGridDraws?FinishedBudget.BlockGridDraws:MoreBudget.BlockGridDraws;
		Require(LogicalVisualPublicationTestAccess::Complete(Publisher)&&FinishedDraws&&FinishedDraws->size()==20480,"partial progress did not finish after the denial cleared");
		RenderPublication Limited;Limited.BlockGridDraws=std::make_shared<const RenderTerrainDraws>();
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Limited,1)&&Limited.BlockGridDraws&&Limited.BlockGridDraws->empty()&&!LogicalVisualPublicationTestAccess::Complete(Publisher),"ordinary delta bypassed logical closure publication budget");
		RenderPublication Recovering;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Recovering)&&!LogicalVisualPublicationTestAccess::Complete(Publisher)&&!Recovering.BlockGridDraws,
			"first recovery opportunity bypassed complete two-root cohort admission");
		RenderPublication Recovered;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Recovered)&&LogicalVisualPublicationTestAccess::Complete(Publisher)&&Recovered.BlockGridDraws&&Recovered.BlockGridDraws->size()==20480,"failed replacement was incorrectly cached as complete");
		Plan.Roots=Plan.Leaves={{0,0,0,2}};Source->Invalidate();Fill(false);RenderPublication Edit;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Edit)&&Edit.BlockGridDraws&&Edit.BlockGridDraws->size()==1,"logical edit replayed the old large closure");
		Grid->SetParent(Game);RenderPublication Retire;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Retire)&&Retire.BlockGridDraws&&Retire.BlockGridDraws->empty()&&!Retire.MeshRemoves.empty(),"retired logical source retained its closure");
		Require(Retire.LogicalBlockGridCoverage&&Retire.LogicalBlockGridCoverage->SourceCount==0&&Retire.LogicalBlockGridCoverage->Required==0,"retired source retained renderer coverage counters");
		Grid->SetParent(Space);RenderPublication StaleMembership;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,StaleMembership)&&!StaleMembership.BlockGridDraws,"reassigned source bypassed native membership context");
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublication Rebind;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Rebind)&&Rebind.BlockGridDraws&&Rebind.BlockGridDraws->size()==1,"valid rebind failed to leave the stale membership cache");
		Game->Destroy();std::cout<<"[BlockGrid:RenderReuse] stable20480-instance closure, ordinary deltas, resync, policy, budgets, edits and retirement passed\n";
	}
	void RegionalVisualEdit(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","regional-render","seed",""});
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0},{1,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};
		Source->SetDemand(&Plan,1,Now);
		for(unsigned I=0;I<2;++I){const auto R=Source->Take(Issuer,Now);Require(bool(R),"regional renderer source request missing");auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;
			const auto P=glm::vec3(R->Key.Minimum(1))+glm::vec3(1);V->Features.push_back({P,P+glm::vec3(1),{blockgrid::Stone,0}});Require(Source->Complete(V,Issuer,Grid->GetField(),Now).empty(),"regional renderer source failed");}
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;RenderPublication A,B;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,A),"regional initial preparation missing");
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,B)&&B.BlockGridDraws&&B.BlockGridDraws->size()==2,"regional two-root render cohort missing");
		const auto Far=std::ranges::find_if(*B.BlockGridDraws,[](const auto&D){return D.Item.ModelMatrix[3].x>=32;});Require(Far!=B.BlockGridDraws->end(),"regional far instance missing");
		const auto FarIdentity=Far->LogicalInstance;const auto FarMesh=Far->Mesh;const auto Revision=Source->GetInfo().Revision;
		Source->InvalidateRegion({{1,1,1},{2,2,2}});RenderPublication Edited;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Edited)&&Edited.BlockGridDraws&&Edited.BlockGridDraws->size()==1,"regional edit failed to withdraw stale edited geometry");
		Require(Edited.BlockGridDraws->front().LogicalInstance==FarIdentity&&Edited.BlockGridDraws->front().Mesh==FarMesh&&Edited.MeshCreates.empty()&&Edited.MeshRemoves.empty()&&Source->GetInfo().Revision==Revision,"regional edit recreated unrelated instance/mesh/source epoch");
		Require(Edited.LogicalBlockGridCoverage&&Edited.LogicalBlockGridCoverage->Required==2&&Edited.LogicalBlockGridCoverage->Held==1&&Edited.LogicalBlockGridCoverage->Incomplete==1,"regional edit fabricated readiness for edited root");
		const auto R=Source->Take(Issuer,Now);Require(bool(R),"edited renderer root could not regenerate");auto Empty=std::make_shared<blockgrid::VisualSourceResult>();Empty->Token=R->Token;
		Require(Source->Complete(Empty,Issuer,Grid->GetField(),Now).empty(),"edited empty source result rejected");RenderPublication Repaired;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Repaired)&&Repaired.MeshCreates.empty()&&Repaired.MeshRemoves.empty()&&!Repaired.BlockGridDraws&&Repaired.LogicalBlockGridCoverage->Held==2,"edited air certificate replaced distant mesh or failed complete renderer coverage");
		RenderPublication Quiet;Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Quiet),"completed regional edit left perpetual closure rebuild");
		Game->Destroy();
	}
	void RefinedRegionalVisualEdit(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","refined-regional-render","seed",""});
		VisualTilePlan Plan;const VisualTileKey Parent{0,0,0,1};Plan.Roots={Parent};const auto Children=Parent.Children();Plan.Leaves.assign(Children.begin(),Children.end());
		const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};Source->SetDemand(&Plan,1,Now);
		for(unsigned I=0;I<9;++I){const auto R=Source->Take(Issuer,Now);Require(bool(R),"refined renderer source request missing");auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;
			const auto P=glm::vec3(R->Key.Minimum(1))+glm::vec3(1);V->Features.push_back({P,P+glm::vec3(1),{blockgrid::Stone,0}});Require(Source->Complete(V,Issuer,Grid->GetField(),Now).empty(),"refined renderer source failed");}
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;std::shared_ptr<const RenderTerrainDraws> Before;
		for(unsigned I=0;I<8;++I){RenderPublication Packet;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Packet),"refined initial renderer preparation missing");if(Packet.BlockGridDraws)Before=Packet.BlockGridDraws;}
		Require(Before&&Before->size()==8&&LogicalVisualPublicationTestAccess::Complete(Publisher),"refined complete renderer cohort missing");
		std::set<std::uint64_t> Preserved;for(const auto &D:*Before)if(D.Item.ModelMatrix[3]!=glm::vec4(1,1,1,1))Preserved.insert(D.LogicalInstance);
		Require(Preserved.size()==7,"refined edited child fixture was not unique");
		Source->InvalidateRegion({{1,1,1},{2,2,2}});RenderPublication Edited;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Edited)&&Edited.BlockGridDraws&&Edited.BlockGridDraws->size()==7,"one edited fine child withdrew unrelated sibling GPU closures");
		for(const auto &D:*Edited.BlockGridDraws)Require(Preserved.contains(D.LogicalInstance),"fine sibling instance identity changed");
		Require(Edited.MeshCreates.empty()&&Edited.MeshRemoves.empty()&&Edited.LogicalBlockGridCoverage->Required==8&&Edited.LogicalBlockGridCoverage->Held==7&&Edited.LogicalBlockGridCoverage->Incomplete==1,"partial edited cohort recreated sibling meshes or hid incomplete coverage");
		const auto R=Source->Take(Issuer,Now);Require(R&&R->Key==VisualTileKey{0,0,0,0},"edited fine child was delayed behind coarse re-generation");
		auto Empty=std::make_shared<blockgrid::VisualSourceResult>();Empty->Token=R->Token;Require(Source->Complete(Empty,Issuer,Grid->GetField(),Now).empty(),"edited fine air certificate rejected");RenderPublication Repaired;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Repaired)&&!Repaired.BlockGridDraws&&Repaired.MeshCreates.empty()&&Repaired.MeshRemoves.empty()&&Repaired.LogicalBlockGridCoverage->Held==8,"repaired fine cohort replaced unrelated sibling GPU resources");
		Game->Destroy();
	}
	void LogicalRotationContinuity(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;Policy.BlockGridLodErrorPixels=4;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","rotation-continuity","seed",""});
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};Source->SetDemand(&Plan,1,Now);
		const auto R=Source->Take(Issuer,Now);auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;
		V->Features={{{1,1,1},{2,2,2},{blockgrid::Stone,0}},{{2.25f,1,1},{3.25f,2,2},{blockgrid::Stone,0}}};Require(Source->Complete(V,Issuer,Grid->GetField(),Now).empty(),"rotation source failed");
		blockgrid::VisualVariantView View{{10000,0,0}};Source->UpdateVariants(Grid->GetField(),View,4,{});Source->UpdateVariants(Grid->GetField(),View,4,{});
		const auto Tile=Source->Capture().front();Require(Tile->Recipe->size()==1,"rotation fixture did not prepare cheaper native recipe");
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;RenderPublication Initial;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Initial)&&Initial.BlockGridDraws&&Initial.BlockGridDraws->size()==1,"rotation fixture did not publish actual logical mesh");
		const auto Draw=Initial.BlockGridDraws->front();View.Forward={-1,0,0};Source->UpdateVariants(Grid->GetField(),View,4,{});RenderPublication Turned;
		Require(Source->Capture().front()==Tile&&Source->Owns(Tile->Key,Tile->Identity)&&!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Turned)&&!Turned.BlockGridDraws&&Turned.MeshCreates.empty()&&Turned.MeshRemoves.empty(),"rapid camera turn withdrew or rebuilt stable logical GPU closure");
		Require(Draw.Mesh.has_value()&&Turned.LogicalBlockGridCoverage->Held==1&&Turned.LogicalBlockGridCoverage->Incomplete==0,"turn lost actual held visual coverage");
		Game->Destroy();
	}
	void LogicalApproachContinuity(){
		for(bool MissDeadline:{false,true}){
			auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
			WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;Policy.BlockGridLodErrorPixels=4;WorldRootTestAccess::Visuals(*Space,Policy);
			auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);
			auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","approach-continuity","seed",""});
			VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};Source->SetDemand(&Plan,1,Now);
			const auto R=Source->Take(Issuer,Now);auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;float X=1;
			for(unsigned I=0;I<70;++I){const float Width=.1f+.001f*(I+1);V->Features.push_back({{X,1,1},{X+Width,2,2},{blockgrid::Stone,0}});X+=Width+.01f;}
			Require(Source->Complete(V,Issuer,Grid->GetField(),Now).empty(),"approach source failed");const auto Exact=Source->Capture().front();
			const auto ViewAt=[&](double Allowance){blockgrid::VisualVariantView View{{16,16,33}};const auto Unit=blockgrid::VisualVariantAllowance(Plan.Roots.front(),View,4);View.Position.z=32+Allowance/Unit;return View;};
			Source->UpdateVariants(Grid->GetField(),ViewAt(.3),4,{});Source->UpdateVariants(Grid->GetField(),ViewAt(.3),4,{});const auto Coarse=Source->Capture().front();
			Require(Coarse->Recipe->size()==1,"approach fixture did not generate cheaper recipe");LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;RenderPublication Initial;
			Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Initial)&&Initial.BlockGridDraws&&Initial.BlockGridDraws->size()==1,"approach fixture did not publish coarse GPU representation");
			Source->UpdateVariants(Grid->GetField(),ViewAt(.16),4,{});
			Require(Source->Capture().front()==Exact&&Source->Owns(Coarse->Key,Coarse->Identity),"exact replacement did not begin ahead of proxy expiry");
			if(MissDeadline){
				RenderPublication Deferred;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Deferred,1)&&!Deferred.BlockGridDraws&&Deferred.LogicalBlockGridCoverage->Held==1,"deadline fixture did not retain its initially valid fallback");
				RenderPublication Quiet;Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Quiet,1),"deadline fixture failed to cache unchanged pressure");
				Source->UpdateVariants(Grid->GetField(),ViewAt(.1),4,{});RenderPublication Expired;
				Require(!Source->Owns(Coarse->Key,Coarse->Identity)&&LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Expired,1)&&Expired.BlockGridDraws&&Expired.BlockGridDraws->empty()&&Expired.LogicalBlockGridCoverage->Held==0&&Expired.LogicalBlockGridCoverage->Incomplete==1,"resource deadline miss silently retained over-bound GPU proxy");
				Game->Destroy();continue;
			}
			RenderPublication Blocked;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Blocked,1)&&!Blocked.BlockGridDraws&&Blocked.MeshCreates.empty()&&Blocked.MeshRemoves.empty()&&Blocked.LogicalBlockGridCoverage->Held==1,"temporary publication backpressure withdrew valid prior GPU closure");
			for(unsigned I=0;I<3;++I){RenderPublication Quiet;Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Quiet,1)&&!Quiet.BlockGridDraws&&Quiet.MeshCreates.empty()&&Quiet.MeshRemoves.empty(),"unchanged blocked fallback repeated preparation");}
			for(unsigned I=0;I<3;++I){RenderPublication Progress;std::size_t Attempts{};
				Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Progress,64*1024*1024,false,&Attempts)&&Attempts<=32,"approach replacement exceeded bounded descriptor attempts");
				Require(Progress.LogicalBlockGridCoverage->Held==1&&Progress.LogicalBlockGridCoverage->Incomplete==0,"bounded replacement introduced a visible terrain-scene hole");
				if(I<2)Require(Attempts==32&&!Progress.BlockGridDraws&&Progress.MeshRemoves.empty(),"valid GPU fallback or its descriptor preparation progress was discarded");
				else Require(Progress.BlockGridDraws&&Progress.BlockGridDraws->size()==70,"bounded exact replacement failed to complete after retained progress");
			}
			Source->UpdateVariants(Grid->GetField(),ViewAt(.1),4,{});RenderPublication Arrived;
			Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Arrived),"unused historical tier expiry rebuilt the exact GPU closure");
			Require(!Source->Owns(Coarse->Key,Coarse->Identity)&&!Arrived.BlockGridDraws&&Arrived.MeshCreates.empty()&&Arrived.MeshRemoves.empty()&&Arrived.LogicalBlockGridCoverage->Held==1,"expiry after successful ahead-preparation lost exact GPU coverage");
			Source->UpdateVariants(Grid->GetField(),ViewAt(.3),4,{});Source->UpdateVariants(Grid->GetField(),ViewAt(.3),4,{});RenderPublication Reversed;
			Require(Source->Capture().front()->Identity==Coarse->Identity&&LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Reversed)&&Reversed.BlockGridDraws&&Reversed.BlockGridDraws->size()==1,"reversal lost deterministic tier identity or failed cheaper replacement");
			const auto ReversedIdentity=Reversed.BlockGridDraws->front().LogicalInstance;
			auto Resident=std::make_shared<BlockGrid>();Resident->SetParent(Space);LogicalVisualPublicationTestAccess::Resident(*Grid,Resident);const auto Residents=Grid->CaptureVisualResidents();
			Source->UpdateVariants(Grid->GetField(),ViewAt(.3),4,Residents);RenderPublication Protected;
			(void)LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Protected);
			Require(!Source->Owns(Coarse->Key,Coarse->Identity)&&Protected.BlockGridDraws&&std::ranges::none_of(*Protected.BlockGridDraws,[&](const auto&D){return D.LogicalInstance==ReversedIdentity;}),"resident fence retained an unsafe previous GPU derivation");
			Source->InvalidateRegion({{9,1,1},{10,2,2}});RenderPublication Edited;(void)LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Edited);
			Require(!Source->Owns(Exact->Key,Exact->Identity)&&!Source->Owns(Coarse->Key,Coarse->Identity)&&Edited.BlockGridDraws&&Edited.BlockGridDraws->empty()&&Edited.LogicalBlockGridCoverage->Held==0,"regional edit left stale exact/derived GPU fallback authority");
			Game->Destroy();
		}
	}
	void LogicalPrefetchReuse(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","prefetch-reuse","seed",""});
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0},{1,0,0,0}};const std::array<VisualTileKey,1> Required{{{0,0,0,0}}};const auto Now=blockgrid::VisualSource::Clock::now();const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};Source->SetDemand(&Plan,1,Now,std::span<const VisualTileKey>(Required));
		const auto Fill=[&](){const auto R=Source->Take(Issuer,Now);auto V=std::make_shared<blockgrid::VisualSourceResult>();V->Token=R->Token;const auto P=glm::vec3(R->Key.Minimum(1))+glm::vec3(1);V->Features.push_back({P,P+glm::vec3(1),{blockgrid::Stone,0}});Require(Source->Complete(V,Issuer,Grid->GetField(),Now).empty(),"prefetch reuse source failed");};Fill();
		LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;RenderPublication Initial;Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Initial)&&Initial.BlockGridDraws&&Initial.BlockGridDraws->size()==1,"prefetch reuse fixture failed to render");
		const auto Instances=LogicalVisualPublicationTestAccess::Instances(Publisher);Fill();RenderPublication Warmed;
		Require(Source->GetInfo().Ready==2&&!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Warmed)&&!Warmed.BlockGridDraws&&Warmed.MeshCreates.empty()&&Warmed.MeshRemoves.empty()&&LogicalVisualPublicationTestAccess::Instances(Publisher)==Instances,"optional CPU prefetch admission rebuilt unchanged GPU instance closure");
		Game->Destroy();
	}
	void AuthoredExactVisual(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);Grid->SetParent(Space);blockgrid::Field Map;
		const blockgrid::Write Fill{{{0,0,0},{32,16,16}},{blockgrid::Stone,0}};Require(Map.Apply(std::span(&Fill,1)),"authored render union map fixture failed");
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Authored","exact-map-render","",""});Source->SetAuthored(std::make_shared<const blockgrid::Field>(Map));
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,0}};Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);RenderPublisher Publisher;RenderPublication Packet;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Packet)&&Packet.BlockGridDraws&&Packet.BlockGridDraws->size()==1&&Packet.LogicalBlockGridCoverage->Held==1,"authored exact coalescing did not reach actual one-instance GPU closure");
		Require(Source->GetInfo().AuthoredRawFeatures==16&&Source->GetInfo().AuthoredExactFeatures==1&&Grid->GetField().GetOccupiedCount()==0&&Source->GetAuthored()->GetOccupiedCount()==0,"authored source fabricated optimization counters or far authority");
		Game->Destroy();
	}
	void EmptyDescriptorProgress(){
		auto Game=std::make_shared<DataModel>();auto Space=std::dynamic_pointer_cast<Workspace>(Game->GetService("Workspace"));
		WorldVisualPolicy Policy;Policy.Enabled=true;Policy.BlockGridLod=true;WorldRootTestAccess::Visuals(*Space,Policy);
		auto Grid=std::make_shared<BlockGrid>();Grid->SetCanCollide(false);Grid->SetCanQuery(false);
		blockgrid::Field Field;blockgrid::Definition Definition;Definition.Key="project:empty";Definition.Geometry=blockgrid::Shape::Slab;
		Require(Field.Define(Definition),"empty descriptor definition");const auto Id=Field.GetDefinitionId(Definition.Key);
		Grid->RestoreField(std::move(Field));Grid->SetParent(Space);
		auto Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","empty-v1","seed","fixture"});
		VisualTilePlan Plan;Plan.Roots=Plan.Leaves={{0,0,0,2}};const SpatialResidencyAudience Issuer{Grid->GetObjectId(),1};
		const auto Fill=[&]{
			Source->SetDemand(&Plan,1,blockgrid::VisualSource::Clock::now());const auto R=Source->Take(Issuer,blockgrid::VisualSource::Clock::now());Require(bool(R),"empty proof source request");
			auto Result=std::make_shared<blockgrid::VisualSourceResult>();Result->Token=R->Token;
			for(unsigned I=0;I<70;++I){const glm::vec3 P{float(I%8)*2+1,0,float(I/8)*2+1};
				blockgrid::VisualFeature F{P+glm::vec3(0,.6f+I*.003f,0),P+glm::vec3(1),{Id,0},true,P,P+glm::vec3(1)};Result->Features.push_back(F);}
			Require(Source->Complete(Result,Issuer,Grid->GetField(),blockgrid::VisualSource::Clock::now()).empty(),"empty proof source admission");
			LogicalVisualPublicationTestAccess::Bind(*Grid,Source,*Space);
		};
		Fill();RenderPublisher Publisher;
		for(unsigned Opportunity=0;Opportunity<3;++Opportunity){RenderPublication Packet;std::size_t Attempts{};
			Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Packet,64*1024*1024,false,&Attempts),"empty proof preparation froze");
			Require(Attempts==(Opportunity<2?32u:6u),"certified empty attempts bypassed the32per-opportunity quota");
			Require(LogicalVisualPublicationTestAccess::EmptyProofs(Publisher)==std::min(70u,(Opportunity+1)*32),"bounded empty proof progress was discarded");
			Require(Packet.MeshCreates.empty()&&Packet.MeshRemoves.empty()&&(!Packet.BlockGridDraws||Packet.BlockGridDraws->empty()),"empty proof fabricated a renderer resource or visible instance");
			Require(LogicalVisualPublicationTestAccess::Complete(Publisher)==(Opportunity==2),"partial empty proof cohort claimed completion");
		}
		Require(LogicalVisualPublicationTestAccess::ProofBytes(Publisher)>70*sizeof(void*)&&LogicalVisualPublicationTestAccess::ProofBytes(Publisher)<Policy.ResidentGeometryBudget/2,"retained empty proof identity/storage was uncharged or unbounded");
		for(unsigned I=0;I<8;++I){RenderPublication Quiet;std::size_t Attempts=999;
			Require(!LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Quiet,64*1024*1024,false,&Attempts)&&Attempts==0,"stable certified empties repeated expensive clipping");}
		Source->Invalidate();Fill();RenderPublication Revised;std::size_t Attempts{};
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Revised,64*1024*1024,false,&Attempts)&&Attempts==32&&LogicalVisualPublicationTestAccess::EmptyProofs(Publisher)==32,"source revision reused stale empty proofs");
		Grid->SetParent(Game);RenderPublication Retired;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Retired)&&LogicalVisualPublicationTestAccess::EmptyProofs(Publisher)==0,"retired membership retained empty proof ownership");
		Grid->SetParent(Space);Source=std::make_shared<blockgrid::VisualSource>(blockgrid::VisualSourceConfiguration{"Procedural","empty-v1","seed","fixture"});Fill();RenderPublication Rebound;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Rebound,64*1024*1024,false,&Attempts)&&Attempts==32,"replacement source lifetime reused old proofs");
		Policy.BlockGridLod=false;WorldRootTestAccess::Visuals(*Space,Policy);RenderPublication Disabled;
		Require(LogicalVisualPublicationTestAccess::Prepare(Publisher,*Space,Disabled)&&LogicalVisualPublicationTestAccess::EmptyProofs(Publisher)==0,"disabled logical policy retained empty proof work");
		const ObjectId Unsupported{80,1},Blocked{81,1};
		const std::array<RenderExtractionDiagnostic,2> Denials{{{RenderExtractionIssue::UnsupportedGeometry,Unsupported,"unsupported shape"},{RenderExtractionIssue::PublicationOverflow,Blocked,"owner capacity"}}};
		Require(!LogicalVisualPublicationTestAccess::CapacityDenied(Denials,Unsupported)&&LogicalVisualPublicationTestAccess::CapacityDenied(Denials,Blocked),"another owner's capacity denial relabeled unsupported geometry");
		const std::array<RenderExtractionDiagnostic,1> Global{{{RenderExtractionIssue::PublicationOverflow,{},"global closure capacity"}}};
		Require(LogicalVisualPublicationTestAccess::CapacityDenied(Global,Unsupported)&&LogicalVisualPublicationTestAccess::CapacityDenied(Global,Blocked),"global closure denial was incorrectly restricted to one owner");
		Game->Destroy();std::cout<<"[BlockGrid:EmptyDescriptor]32attempt bound,70proof completion, charged reuse/lifetime retirement and owner-scoped capacity passed\n";
	}
}

int main() {
	try { Run(); LogicalReuse(); RegionalVisualEdit(); RefinedRegionalVisualEdit(); LogicalRotationContinuity(); LogicalApproachContinuity(); LogicalPrefetchReuse(); AuthoredExactVisual(); EmptyDescriptorProgress(); return 0; }
	catch (const std::exception &Error) { std::cerr << "[BlockGrid:RenderTest] " << Error.what() << '\n'; return 1; }
}
