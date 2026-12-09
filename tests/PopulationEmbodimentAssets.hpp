#pragma once
#include "PopulationEmbodimentHarness.hpp"
#include "gargantuan/classes/Animator.hpp"
#include "gargantuan/classes/Attachment.hpp"
#include "gargantuan/classes/KinematicCharacter.hpp"
#include "gargantuan/classes/MeshPart.hpp"
#include "gargantuan/classes/ProximityPrompt.hpp"
#include "gargantuan/filesystem/DiskFilesystem.hpp"
#include "gargantuan/filesystem/SourceMount.hpp"
#include "gargantuan/services/AssetService.hpp"

namespace AI2ATest {
struct RigFixture {
	Json Description;
	std::unique_ptr<DiskFilesystem> Filesystem;
};
// Test-only canonical import and ordinary authored definition. No GPU or F8 seam.
inline RigFixture SetupRig(Host &Test, bool Animated) {
	const auto Started = Clock::now();
	const auto PrivateBefore=PrivateBytes();
	const auto LuaBefore=lua_gc(Test.Runtime.Script->L,LUA_GCCOUNT,0);
	const auto Root = std::filesystem::path(AI2A_SOURCE_ROOT) / ".validation" /
		("AI2ARig-" + std::to_string(Clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(Root / "assets");
	std::filesystem::copy_file(std::filesystem::path(AI2A_SOURCE_ROOT) / "tests" / "fixtures" /
		"animation-preview-rig.gltf", Root / "assets" / "rig.gltf");
	RigFixture Result; Result.Filesystem = std::make_unique<DiskFilesystem>(Root);
	SourceMount Mount(*Result.Filesystem);
	const auto Imported = Test.Runtime.Assets->ImportProjectAsset(Mount, "assets/rig.gltf", AssetKind::Mesh, "AI2A Beacon");
	Require(Imported.Ok, "[AI:EmbodimentAssets] Canonical rig import failed");
	std::optional<AssetRecord> Mesh, Clip;
	for (const auto &Record : Imported.Records) {
		if (Record.Kind == AssetKind::Mesh) Mesh = Record;
		if (Record.Kind == AssetKind::Animation && Record.Name == "BeaconPulse") Clip = Record;
	}
	Require(Mesh && Clip && Mesh->State == AssetState::Ready && Clip->State == AssetState::Ready,
		"[AI:EmbodimentAssets] Missing Ready mesh/clip");
	const auto Resource = Test.Runtime.Assets->ResolveMeshResource(Mesh->Reference.Value);
	Require(Resource && Resource->Value.Skeleton && Resource->Value.Skeleton->Joints && Resource->Value.Vertices && Resource->Value.SkinInfluences,
		"[AI:EmbodimentAssets] Missing canonical skinned resource");
	auto Template = std::make_shared<KinematicCharacter>(); Template->SetName("RiggedTemplate"); Template->SetArchivable(true);
	auto Body = std::make_shared<MeshPart>(); Body->SetName("RigBody"); Body->SetArchivable(true);
	Body->SetMesh(Mesh->Reference.Value); Body->SetAnchored(true); Body->SetCanCollide(false); Body->SetCanTouch(false);
	Body->SetSize({2,4,2}); Body->SetParent(Template); Template->SetRootPart(Body);
	auto AnimatorValue = std::make_shared<Animator>(); AnimatorValue->SetName("Animator");
	AnimatorValue->SetArchivable(true); AnimatorValue->SetParent(Body);
	// Same semantic composition in rest/animated cases: headless policy must retain
	// actual joint pose availability for an enabled joint-bound gameplay Prompt.
	auto Anchor = std::make_shared<Attachment>(); Anchor->SetName("SemanticAnchor"); Anchor->SetArchivable(true);
	Anchor->SetJointPath(Resource->Value.Skeleton->Joints->back().Path); Anchor->SetParent(Body);
	auto Prompt = std::make_shared<ProximityPrompt>(); Prompt->SetName("SemanticPrompt"); Prompt->SetArchivable(true);
	Prompt->SetParent(Anchor);
	Template->SetParent(Test.World->GetService("ReplicatedStorage")->FindFirstChild("PopulationAssets", false));
	const auto L = Test.Runtime.Script->L;
	lua_getglobal(L,"Bench"); StackValue<std::shared_ptr<Instance>>::Push(L,Template); lua_setfield(L,-2,"Template"); lua_pop(L,1);
	Execute(*Test.Runtime.Script, "Bench.RigAnimated=" + std::string(Animated?"true":"false") +
		";Bench.RigClip=" + Json(Clip->Reference.Value).dump() + R"(
		Bench.RigTracks={};Bench.AnimationPolicyTimes={};Bench.RigLoads=0;Bench.RigCursor=nil
		Bench.AnimationConnection=game:GetService('RunService').PreSimulation:Connect(Bench.Guard('Animation',function(Delta)
			if Delta<=0 or not Bench.P then return end
			local Started=os.clock()
			local Status,Page=Bench.P:ReadEmbodiments(Bench.RigCursor,256)
			if Status=='StaleEpoch' then Bench.RigCursor=nil;return end
			assert(Status=='Ok');Bench.RigCursor=Page.Cursor
			for _,Entry in Page.Entries do
				if Entry.State=='Embodied' and Entry.Character then
					local Existing=Bench.RigTracks[Entry.Handle]
					if not Existing or Existing.Epoch~=Entry.Epoch then
						local Track=nil
						if Bench.RigAnimated then
							Track=Entry.Character.RootPart.Animator:LoadAnimation(Bench.RigClip)
							Track.Looped=true;Track:Play();Bench.RigLoads+=1
						end
						Bench.RigTracks[Entry.Handle]={Epoch=Entry.Epoch,Track=Track}
					end
				end
			end
			table.insert(Bench.AnimationPolicyTimes,os.clock()-Started)
		end))
	)");
	Result.Description = {{"Fixture","tests/fixtures/animation-preview-rig.gltf"},
		{"Mesh",Mesh->Reference.Value},{"MeshContent",Mesh->ContentId.ToString()},
		{"Animation",Clip->Reference.Value},{"AnimationContent",Clip->ContentId.ToString()},
		{"Joints",Resource->Value.Skeleton->Joints->size()},{"Vertices",Resource->Value.Vertices->size()},
		{"Animated",Animated},{"SemanticJointPrompt",true},{"GPUQualified",false},
		{"PreparationPrivateBytesBefore",PrivateBefore},{"PreparationPrivateBytesAfter",PrivateBytes()},
		{"PreparationLuaHeapKiBBefore",LuaBefore},{"PreparationLuaHeapKiBAfter",lua_gc(L,LUA_GCCOUNT,0)},
		{"CanonicalVertexBytes",Resource->Value.Vertices->size()*sizeof(RenderVertex)},
		{"CanonicalSkinInfluenceBytes",Resource->Value.SkinInfluences->size()*sizeof(ImportedSkinInfluence)},
		{"CanonicalJointStructBytes",Resource->Value.Skeleton->Joints->size()*sizeof(ImportedSkeletonJoint)},
		{"PreparationMilliseconds",std::chrono::duration<double,std::milli>(Clock::now()-Started).count()}};
	return Result;
}
}
