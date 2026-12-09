#include "PopulationEmbodimentAssets.hpp"
#include "gargantuan/reflection/RuntimeSchemaLifecycle.hpp"

namespace {
using namespace AI2ATest;
constexpr unsigned Warmup = 120, Samples = 600;
Json CallbackFailureDetails(ScriptEngine &Script) {
	Json Result=Json::array();auto L=Script.L;
	lua_getglobal(L,"Bench");lua_getfield(L,-1,"CallbackFailureDetails");
	const auto Count=std::min<std::size_t>(4,lua_objlen(L,-1));
	for(std::size_t Index=1;Index<=Count;++Index) {
		lua_rawgeti(L,-1,static_cast<int>(Index));Json Entry;
		for(const auto *Field:{"Category","Message"}) {
			lua_getfield(L,-1,Field);const auto *Value=lua_tostring(L,-1);Entry[Field]=Value?Value:"";lua_pop(L,1);
		}
		Result.push_back(std::move(Entry));lua_pop(L,1);
	}
	lua_pop(L,2);return Result;
}
void RequireCallbacks(ScriptEngine &Script) {
	if(Number(Script.L,"CallbackFailures")!=0)
		throw std::runtime_error("[AI:EmbodimentBenchmark] Guarded callback failure: "+CallbackFailureDetails(Script).dump());
}
void Run(unsigned Records, unsigned Active, unsigned Bodies, unsigned Complexity, unsigned Moving,
	unsigned Churn, unsigned Spacing, unsigned Partitions, unsigned Trial, unsigned Rigged, unsigned Animated, unsigned BurstSize,
	const std::string &CallbackProbe) {
	Require(Records >= Bodies && Records <= 100000 && Active <= Records && Bodies <= 500 && Complexity <= 32 &&
		Moving <= 1 && Churn <= 1 && Rigged<=1 && Animated<=Rigged && BurstSize<=500 && Spacing >= 3 && Spacing <= 32 && Partitions >= 1 && Partitions <= 64,
		"[AI:EmbodimentBenchmark] Invalid parameters");
	Require(CallbackProbe!="Animation" || Rigged!=0,"[AI:EmbodimentBenchmark] Animation callback probe requires a rigged case");
	const auto ProcessStart = PrivateBytes(); Host Test; InstallModules(Test.World); auto ScriptOwner = Test.Runtime.Script; auto &Script = *ScriptOwner;
	Execute(Script, R"(
		Bench={Handles={},Events=0,Now=0,Due={},PartitionByHandle={},PopulationTimes={},MovementTimes={},
			Lateness={},QueueAges={},TransitionAges={},PartitionCounts={},LastQueueAge=0,Tick=0,ChurnDemotions=0,ChurnPromotions=0,
			ChurnPending={},ChurnLatencies={},PromotionRequested={},InitialLatencies={},Moves=0,Progress=0,Arrivals=0,Obstructions=0,
			CallbackFailures=0,CallbackFailureDetails={},ChurnCursor=1,ChurnTransitionAttempts=0,ChurnMaximumAttempts=0,
			ChurnPlacementBlocked=0,ChurnRevisionConflicts=0,ChurnCooldowns=0,ChurnDependencyWaits=0,ChurnBlockedRecoveryLatencies={},ChurnAttemptSamples={}}
		Bench.InvokeCallback=function(Category,Callback,...)
			if Bench.CallbackProbe==Category and Bench.Admitted then error('controlled callback failure: '..Category) end
			return Callback(...)
		end
		Bench.Guard=function(Category,Callback)
			return function(...)
				if Bench.CallbackFailures>0 then return end
				local Ok,Detail=pcall(Bench.InvokeCallback,Category,Callback,...)
				if not Ok then
					Bench.CallbackFailures+=1
					if #Bench.CallbackFailureDetails<4 then table.insert(Bench.CallbackFailureDetails,{
						Category=Category,Message=string.sub(if type(Detail)=='string' then Detail else '<nonstring callback error>',1,512)}) end
				end
			end
		end
		local Floor=Instance.new('Part');Floor.Name='BenchmarkFloor';Floor.Anchored=true;Floor.Size=Vector3.new(8192,1,8192)
		Floor.CFrame=CFrame.new(0,-1,0);Floor.Parent=game.Workspace
		local Character=Instance.new('KinematicCharacter');Character.Name='ResidentTemplate';Character.Archivable=true;Character.Parent=game.ReplicatedStorage.PopulationAssets
		local Root=Instance.new('Part');Root.Name='Root';Root.Anchored=true;Root.CanCollide=false;Root.CanTouch=false
		Root.Size=Vector3.new(2,4,2);Root.Archivable=true;Root.Parent=Character;Character.RootPart=Root;Bench.Template=Character
	)");
	if(!CallbackProbe.empty()) Execute(Script,"Bench.CallbackProbe="+Json(CallbackProbe).dump());
	std::optional<RigFixture> Rig;
	if (Rigged) Rig.emplace(SetupRig(Test, Animated != 0));
	for (unsigned Index = 0; Index < Complexity; ++Index)
		Execute(Script, "local Part=Instance.new('Part');Part.Name='Detail" + std::to_string(Index) +
			"';Part.Archivable=true;Part.Anchored=true;Part.CanCollide=false;Part.CanTouch=false;Part.Size=Vector3.new(.2,.2,.2);Part.Parent=Bench.Template");
	lua_gc(Script.L, LUA_GCCOLLECT, 0); const auto EnginePrivate = PrivateBytes(); const auto EngineLua = lua_gc(Script.L, LUA_GCCOUNT, 0);
	const auto EngineInstances = Test.World->GetOwnedInstanceCount();
	const auto Created = Clock::now();
	Execute(Script, "local Records=" + std::to_string(Records) + ";local Active=" + std::to_string(Active) + ";local Bodies=" + std::to_string(Bodies) +
		";local Spacing=" + std::to_string(Spacing) + ";local Partitions=" + std::to_string(Partitions) + R"(
		Bench.P=Population.new(Records,math.max(64,Active),Partitions)
		for Index=1,Partitions do Bench.PartitionCounts[Index]=0 end
		for Index=1,Records do
			local Status,Handle=Bench.P:Create('0000000000000047',string.format('%016x',Index),{
				Partition=(Index-1)%Partitions,Position={X=((Index-1)%25)*Spacing,Y=1.5,Z=math.floor((Index-1)/25)*Spacing},
				Fidelity=if Index<=math.max(Active,Bodies) then 'Full' else 'Dormant'})
			assert(Status=='Ok')
			if Index<=math.max(Active,Bodies) then Bench.Handles[Index]=Handle end
			if Index<=Active then
				local Due=Index*.001;Bench.Due[Handle]=Due;Bench.PartitionByHandle[Handle]=(Index-1)%Partitions+1
				assert(Bench.P:Schedule(Handle,Bench.P:Get(Handle).Revision,0,Due,'0000000000000001',false,false)=='Ok')
			end
		end
	)");
	const auto CreationMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - Created).count();
	lua_gc(Script.L, LUA_GCCOLLECT, 0); const auto RecordsPrivate = PrivateBytes(); const auto RecordsLua = lua_gc(Script.L, LUA_GCCOUNT, 0);
	Require(Test.World->GetOwnedInstanceCount() == EngineInstances, "[AI:EmbodimentBenchmark] Population records created Instances");
	Execute(Script, "Bench.Bodies=" + std::to_string(Bodies) + ";Bench.Moving=" + std::to_string(Moving) + ";Bench.Churn=" + std::to_string(Churn) + R"(
		Bench.Locomotion=require('@game/ReplicatedStorage/PopulationAssets/PopulationLocomotion')(Bench.P,{Gravity=game.Workspace.Gravity})
		Bench.SampleQueue=function()
			local P=Bench.P;local Now=P:GetDiagnostics().SimulationTime;Bench.Now=Now;Bench.LastQueueAge=0
			for _,Due in Bench.Due do Bench.LastQueueAge=math.max(Bench.LastQueueAge,Now-Due) end
			local Diagnostics=P:GetEmbodimentDiagnostics();table.insert(Bench.TransitionAges,Diagnostics.PendingOldestSeconds)
		end
		Bench.Connection=game:GetService('RunService').PreSimulation:Connect(Bench.Guard('Population',function(Delta)
			if Delta<=0 or not Bench.Admitted then return end
			local P=Bench.P;Bench.Tick+=1;Bench.Now=P:GetDiagnostics().SimulationTime
			local Started=os.clock()
			assert(P:Process(function(Batch)
				for _,Event in Batch do
					assert(P:Complete(Event.Token,'Complete')=='Ok')
					local Due=Event.ServiceTime+.1;Bench.Due[Event.Handle]=Due
					assert(P:Schedule(Event.Handle,P:Get(Event.Handle).Revision,0,Due,Event.Payload,false,false)=='Ok')
					Bench.Events+=1;Bench.PartitionCounts[Event.Partition+1]+=1
					if #Bench.Lateness<20000 then table.insert(Bench.Lateness,Event.ServiceTime-Event.DueTime) end
				end
			end,128,1000000)=='Ok')
			table.insert(Bench.PopulationTimes,os.clock()-Started)
			Started=os.clock()
			assert(Bench.Locomotion.Step(Delta,256)=='Ok')
			assert(Bench.Locomotion.Step(Delta,256)=='Ok')
			table.insert(Bench.MovementTimes,os.clock()-Started)
		end))
		Bench.NextPromotion=1
		Bench.QueuePromotion=function(Burst)
			for Index=Bench.NextPromotion,math.min(Bench.Bodies,Bench.NextPromotion+Burst-1) do
				local Handle=Bench.Handles[Index]
				local View=Bench.P:RequestEmbodiment(Handle,Bench.P:Get(Handle).Revision,Bench.Template,game.Workspace)
				assert(View.Status=='Ok');Bench.PromotionRequested[Handle]=Bench.Now
				Bench.NextPromotion=Index+1
			end
		end
	)");
	if (!BurstSize) BurstSize=Bodies;
	const auto AssemblyStarted = Clock::now(); unsigned PreparationTicks = 0;
	std::vector<double> InitialSteps,InitialRequestTimes,InitialRequestSizes;unsigned RequestedBodies=0;
	for (; PreparationTicks < 3000; ++PreparationTicks) {
		if(RequestedBodies<Bodies) {
			const auto Count=std::min(BurstSize,Bodies-RequestedBodies);const auto RequestStarted=Clock::now();
			Execute(Script,"Bench.QueuePromotion("+std::to_string(Count)+")");
			InitialRequestTimes.push_back(std::chrono::duration<double,std::micro>(Clock::now()-RequestStarted).count());
			InitialRequestSizes.push_back(Count);RequestedBodies+=Count;
		}
		const auto Started=Clock::now();Test.Tick();InitialSteps.push_back(std::chrono::duration<double,std::micro>(Clock::now()-Started).count());
		RequireCallbacks(Script);
		const auto Data = InspectPopulationEmbodiments(Script);
		if(!Data.empty() && Data[0].Denials) Execute(Script,R"(
			for Index=1,Bench.Bodies do local View=Bench.P:InspectEmbodiment(Bench.Handles[Index])
				if View.State=='Denied' then print('[AI:EmbodimentBenchmark] AdmissionFailure',Index,View.State,View.Status) end
			end
		)");
		Require(!Data.empty() && Data[0].Denials == 0, "[AI:EmbodimentBenchmark] Initial physical admission denied");
		if (Data[0].Physical == Bodies && Data[0].Preparing == 0) break;
	}
	Require(PreparationTicks < 3000, "[AI:EmbodimentBenchmark] Physical preparation failed to converge");
	const auto AssemblyWallMilliseconds = std::chrono::duration<double, std::milli>(Clock::now() - AssemblyStarted).count();
	Execute(Script, R"(
		Bench.Admitted=true
		for Index=1,Bench.Bodies do
			local Handle=Bench.Handles[Index];local View=Bench.P:InspectEmbodiment(Handle)
			assert(View.State=='Embodied')
			table.insert(Bench.InitialLatencies,View.LastTransitionSeconds)
			assert(Bench.P:SetMovementIntent(Handle,View.Epoch,{Kind=if Bench.Moving==1 then 'Direction' else 'Stop',
				Vector={X=1,Y=0,Z=0},Speed=1,ArrivalRadius=.1})=='Ok')
		end
	)");
	Test.Tick(Warmup);RequireCallbacks(Script); lua_gc(Script.L, LUA_GCCOLLECT, 0);
	const auto BodiesPrivate = PrivateBytes(); const auto BodiesLua = lua_gc(Script.L, LUA_GCCOUNT, 0);
	const auto BodyInstances = Test.World->GetOwnedInstanceCount(); const auto Before = InspectPopulationEmbodiments(Script)[0];
	Execute(Script, R"(
		Bench.PopulationTimes={};Bench.MovementTimes={};Bench.Lateness={};Bench.TransitionAges={};Bench.ChurnLatencies={};Bench.Events=0
		Bench.Locomotion.ResetDiagnostics();if Bench.AnimationPolicyTimes then Bench.AnimationPolicyTimes={} end
		for Index in Bench.PartitionCounts do Bench.PartitionCounts[Index]=0 end
		Bench.ChurnCohort=if Bench.Bodies>0 then math.max(1,math.floor(Bench.Bodies/10)) else 0
		Bench.ChurnConnection=game:GetService('RunService').PreSimulation:Connect(Bench.Guard('Churn',function(Delta)
			if Delta<=0 or Bench.Churn==0 then return end
			local P=Bench.P;local Now=P:GetDiagnostics().SimulationTime
			local Dependencies=P:GetEmbodimentDiagnostics()
			local Movement=Bench.Locomotion.GetDiagnostics().AcceptedDistance
			if Bench.Tick%60==0 then
				for Index=1,Bench.ChurnCohort do
					local Handle=Bench.Handles[Index];local View=P:InspectEmbodiment(Handle)
					if View.State=='Embodied' and not Bench.ChurnPending[Handle] then
						Bench.ChurnPending[Handle]={Phase='WantDemotion',Started=Now,NextAttempt=Now}
					end
				end
			end
			local Attempts=0;local LastAttemptIndex=nil
			for _=1,Bench.ChurnCohort do
				local Index=Bench.ChurnCursor;Bench.ChurnCursor=Index%Bench.ChurnCohort+1
				local Handle=Bench.Handles[Index];local Entry=Bench.ChurnPending[Handle]
				if not Entry then continue end
				local View=P:InspectEmbodiment(Handle);local Record=P:Get(Handle)
				assert(Record,'Churn denial or retirement deleted an individual')
				if Entry.Phase=='Retiring' and View.State=='Abstract' then
					Entry.Phase='WantPromotion';Entry.NextAttempt=View.CompletedAt+.25
				elseif Entry.Phase=='Preparing' and View.State=='Embodied' then
					Bench.ChurnPending[Handle]=nil;Bench.ChurnPromotions+=1;table.insert(Bench.ChurnLatencies,Now-Entry.Started)
					if Entry.FirstBlockedAt then table.insert(Bench.ChurnBlockedRecoveryLatencies,Now-Entry.FirstBlockedAt) end
					assert(P:SetMovementIntent(Handle,View.Epoch,{Kind=if Bench.Moving==1 then 'Direction' else 'Stop',
						Vector={X=1,Y=0,Z=0},Speed=1,ArrivalRadius=.1})=='Ok')
					continue
				elseif Entry.Phase=='Preparing' and View.State=='Denied' then
					if View.Status=='PlacementBlocked' then
						Bench.ChurnPlacementBlocked+=1;Entry.FirstBlockedAt=Entry.FirstBlockedAt or Now
					elseif View.Status=='RevisionConflict' then Bench.ChurnRevisionConflicts+=1
					else error('Unexpected churn admission denial: '..View.Status) end
					Entry.Phase='WantPromotion';Entry.Reason=View.Status;Entry.NextAttempt=Now+.25
					Entry.Movement=Movement;Entry.Promotions=Dependencies.Promotions;Entry.Demotions=Dependencies.Demotions
				end
				if Attempts>=8 or Now<Entry.NextAttempt then continue end
				if Entry.Phase=='WantDemotion' then
					assert(View.State=='Embodied','Unexpected state before churn retirement: '..View.State)
					Attempts+=1;LastAttemptIndex=Index;local Result=P:RequestAbstraction(Handle,View.Epoch)
					Entry.NextAttempt=Now+.25
					if Result.Status=='Ok' then Entry.Phase='Retiring';Bench.ChurnDemotions+=1
					elseif Result.Status=='Cooldown' then Bench.ChurnCooldowns+=1
					else error('Unexpected churn retirement status: '..Result.Status) end
				elseif Entry.Phase=='WantPromotion' then
					local Changed=Entry.Reason==nil or
						(Entry.Reason=='RevisionConflict' and Record.Revision~=Entry.RequestRevision) or
						(Entry.Reason=='PlacementBlocked' and (Movement>Entry.Movement+.000001 or
							Dependencies.Promotions~=Entry.Promotions or Dependencies.Demotions~=Entry.Demotions))
					if not Changed then Bench.ChurnDependencyWaits+=1;continue end
					Attempts+=1;LastAttemptIndex=Index;local Result=P:RequestEmbodiment(Handle,Record.Revision,Bench.Template,game.Workspace)
					Entry.NextAttempt=Now+.25
					if Result.Status=='Ok' then Entry.Phase='Preparing';Entry.RequestRevision=Record.Revision
					elseif Result.Status=='Cooldown' then Bench.ChurnCooldowns+=1
					else error('Unexpected churn promotion request status: '..Result.Status) end
				end
			end
			if LastAttemptIndex then Bench.ChurnCursor=LastAttemptIndex%Bench.ChurnCohort+1 end
			Bench.ChurnTransitionAttempts+=Attempts;Bench.ChurnMaximumAttempts=math.max(Bench.ChurnMaximumAttempts,Attempts)
			table.insert(Bench.ChurnAttemptSamples,Attempts)
		end))
	)");
	Script.GameplayExecutionBudget = std::chrono::milliseconds(250);
	std::vector<double> Steps, QueueAges, QueueObservers, NativeService, Assembly, Placement, Destruction, Synchronization;
	std::vector<double> AnimationEvaluation, AnimationTrackAdvance, AnimationPoseEvaluations, AnimationTracks, AnimationHeadlessSkips;
	std::vector<double> PhysicalCounts,PreparingCounts,RetiringCounts;
	auto PreviousAnimation=Test.Runtime.Animation->GetMetrics();
	auto Previous = Before; const auto WindowStarted = Clock::now();
	for (unsigned Tick = 0; Tick < Samples; ++Tick) {
		const auto Started = Clock::now(); Test.Tick(); Steps.push_back(std::chrono::duration<double, std::micro>(Clock::now() - Started).count());
		const auto Data = InspectPopulationEmbodiments(Script)[0];
		PhysicalCounts.push_back(Data.Physical);PreparingCounts.push_back(Data.Preparing);RetiringCounts.push_back(Data.Retiring);
		NativeService.push_back((Data.ServiceNanoseconds - Previous.ServiceNanoseconds) / 1000.0);
		Assembly.push_back((Data.AssemblyNanoseconds - Previous.AssemblyNanoseconds) / 1000.0);
		Placement.push_back((Data.PlacementNanoseconds - Previous.PlacementNanoseconds) / 1000.0);
		Destruction.push_back((Data.DestructionNanoseconds - Previous.DestructionNanoseconds) / 1000.0);
		Synchronization.push_back((Data.SynchronizationNanoseconds - Previous.SynchronizationNanoseconds) / 1000.0); Previous = Data;
		const auto Animation=Test.Runtime.Animation->GetMetrics();
		AnimationEvaluation.push_back((Animation.EvaluationCpuNanoseconds-PreviousAnimation.EvaluationCpuNanoseconds)/1000.0);
		AnimationTrackAdvance.push_back((Animation.TrackAdvanceCpuNanoseconds-PreviousAnimation.TrackAdvanceCpuNanoseconds)/1000.0);
		AnimationPoseEvaluations.push_back(Animation.PoseEvaluations-PreviousAnimation.PoseEvaluations);
		AnimationTracks.push_back(Animation.ActiveTracks);
		AnimationHeadlessSkips.push_back(Animation.HeadlessVisualPoseSkips-PreviousAnimation.HeadlessVisualPoseSkips);
		PreviousAnimation=Animation;
		const auto Observed = Clock::now(); Execute(Script, "Bench.SampleQueue()");
		QueueObservers.push_back(std::chrono::duration<double, std::micro>(Clock::now() - Observed).count()); QueueAges.push_back(Number(Script.L, "LastQueueAge"));
	}
	const auto WindowWallSeconds = std::chrono::duration<double>(Clock::now() - WindowStarted).count();
	RequireCallbacks(Script);
	Require(Test.Errors == 0, "[AI:EmbodimentBenchmark] Runtime errors");
	auto PopulationTimes = Array(Script.L, "PopulationTimes"), MovementTimes = Array(Script.L, "MovementTimes");
	for (auto &Value : PopulationTimes) Value *= 1e6; for (auto &Value : MovementTimes) Value *= 1e6;
	Require(PopulationTimes.size() == Samples && MovementTimes.size() == Samples, "[AI:EmbodimentBenchmark] Driver cadence mismatch");
	Execute(Script, R"(
		local P=Bench.P
		Bench.ChurnPendingCount=0;Bench.ChurnPendingBlockedAges={}
		local Now=P:GetDiagnostics().SimulationTime
		for Handle,Entry in Bench.ChurnPending do
			assert(P:Get(Handle),'Pending denied individual disappeared')
			Bench.ChurnPendingCount+=1
			if Entry.FirstBlockedAt then table.insert(Bench.ChurnPendingBlockedAges,Now-Entry.FirstBlockedAt) end
		end
		local Diagnostics=Bench.Locomotion.GetDiagnostics()
		Bench.MovementAdmissions=Diagnostics.Admissions;Bench.AcceptedDistance=Diagnostics.AcceptedDistance
		Bench.MaximumMovementGap=Diagnostics.MaximumServiceGapSeconds
		for Index=1,Bench.Bodies do
			local Handle=Bench.Handles[Index];local Progress=Bench.Locomotion.InspectProgress(Handle)
			if Progress then
				Bench.Moves+=1;Bench.Progress+=Progress.Distance
				if Progress.Status=='Arrived' then Bench.Arrivals+=1 elseif Progress.Status=='Obstructed' then Bench.Obstructions+=1 end
			end
		end
	)");
	const auto Native = InspectPopulationBindings(Script)[0]; const auto BodiesState = InspectPopulationEmbodiments(Script)[0];
	Require(Native.LiveRecords == Records && Native.PendingActivities == Active && Native.ClaimedActivities == 0,
		"[AI:EmbodimentBenchmark] Record/activity conservation failed");
	Require(Number(Script.L,"ChurnMaximumAttempts")<=8,"[AI:EmbodimentBenchmark] Churn transition attempt cap exceeded");
	Require(BodiesState.Denials==Number(Script.L,"ChurnPlacementBlocked")+Number(Script.L,"ChurnRevisionConflicts"),
		"[AI:EmbodimentBenchmark] Native denial attribution mismatch");
	Require(Active == 0 || Number(Script.L, "Events") > 0, "[AI:EmbodimentBenchmark] Scheduled work did not progress");
	Require(!Churn || Bodies == 0 || Number(Script.L, "ChurnPromotions") > 0, "[AI:EmbodimentBenchmark] Churn made no complete cycle");
	Require(Bodies == 0 || Number(Script.L, "MovementAdmissions") > 0, "[AI:EmbodimentBenchmark] No physical movement admissions");
	Require(!Moving || Bodies == 0 || Number(Script.L, "AcceptedDistance") > 0, "[AI:EmbodimentBenchmark] Requested moving workload did not move");
	Require(!Animated || Bodies==0 || (PreviousAnimation.ActiveTracks>0 && std::accumulate(AnimationPoseEvaluations.begin(),AnimationPoseEvaluations.end(),0.0)>0),
		"[AI:EmbodimentBenchmark] Animated workload did not evaluate actual semantic poses");
	Json Result = {{"SchemaVersion", 2}, {"BenchmarkRevision","R9GuardedBoundedDenialPolicy"}, {"Records", Records}, {"Active", Active}, {"PhysicalCharacters", Bodies}, {"DetailParts", Complexity},
		{"Moving", Moving}, {"Churn", Churn}, {"Spacing", Spacing}, {"Partitions", Partitions}, {"Trial", Trial}, {"Rigged",Rigged},{"Animated",Animated},{"BurstSize",BurstSize},
		{"WarmupTicks", Warmup}, {"SampleTicks", Samples}, {"SimulationDeltaSeconds", .016666667},
		{"Scope", "Actual headless Engine and Server Luau; resident static Parts, capsule templates; optional canonical 2-joint semantic rig; no GPU/network"},
		{"PhysicalCharactersMeaning","Requested physical pool; actual concurrent bodies are measured separately. Occupied dense placements may remain logical; the fixture does not guarantee the requested simultaneous physical count during churn."},
		{"DetailPartsScope","Additional anchored noncolliding hierarchy nodes measure assembly/serialization/retirement complexity; only RootPart follows Character motion; not an articulated accessory/crowd benchmark"},
		{"EngineStepMicroseconds", Distribution(Steps)}, {"EngineStepSamplesMicroseconds", Steps},
		{"LuaPopulationServiceMicroseconds", Distribution(PopulationTimes)}, {"LuaPopulationServiceSamplesMicroseconds", PopulationTimes},
		{"LuaMovementServiceMicroseconds", Distribution(MovementTimes)}, {"LuaMovementServiceSamplesMicroseconds", MovementTimes},
		{"NativeEmbodimentServiceMicroseconds", Distribution(NativeService)}, {"NativeEmbodimentServiceSamplesMicroseconds", NativeService},
		{"AssemblyMicroseconds", Distribution(Assembly)}, {"PlacementMicroseconds", Distribution(Placement)},
		{"DestructionMicroseconds", Distribution(Destruction)}, {"SynchronizationMicroseconds", Distribution(Synchronization)},
		{"DeliveredLatenessSeconds", Distribution(Array(Script.L, "Lateness"))}, {"PartitionCompletions", Array(Script.L, "PartitionCounts")},
		{"CompletedDuringWindow", Number(Script.L, "Events")}, {"QueueAgeSeconds", Distribution(QueueAges)},
		{"PendingTransitionAgeSeconds", Distribution(Array(Script.L, "TransitionAges"))},
		{"ChurnRoundTripLatencySeconds", Distribution(Array(Script.L, "ChurnLatencies"))},
		{"ChurnDemotionRequests", Number(Script.L, "ChurnDemotions")}, {"ChurnCompletedPromotions", Number(Script.L, "ChurnPromotions")},
		{"CallbackFailures",Number(Script.L,"CallbackFailures")},{"CallbackFailureDetails",CallbackFailureDetails(Script)},
		{"ChurnTransitionAttempts",Number(Script.L,"ChurnTransitionAttempts")},{"ChurnMaximumTransitionAttemptsPerTick",Number(Script.L,"ChurnMaximumAttempts")},
		{"ChurnTransitionAttemptSamples",Array(Script.L,"ChurnAttemptSamples")},
		{"ChurnAdmissionDenialsByReason",{{"PlacementBlocked",Number(Script.L,"ChurnPlacementBlocked")},{"RevisionConflict",Number(Script.L,"ChurnRevisionConflicts")}}},
		{"ChurnCooldownOutcomes",Number(Script.L,"ChurnCooldowns")},{"ChurnUnchangedDependencyWaitVisits",Number(Script.L,"ChurnDependencyWaits")},
		{"ChurnPendingTransitionsAtEnd",Number(Script.L,"ChurnPendingCount")},
		{"ChurnBlockedRecoveryWaitSeconds",Distribution(Array(Script.L,"ChurnBlockedRecoveryLatencies"))},
		{"ChurnPendingBlockedWaitAgeSeconds",Distribution(Array(Script.L,"ChurnPendingBlockedAges"))},
		{"ChurnRetryScope","At most eight transition attempts per gameplay tick, including unsuccessful requests; at least .25 simulation seconds between attempts. Blocked retries require advanced accepted-motion total or physical promotion/demotion counters; revision conflicts require changed record revision. Geometry is static in this fixture. No logical teleport or reservation guarantees admission."},
		{"InitialAssemblyWallMilliseconds", AssemblyWallMilliseconds}, {"InitialPreparationTicks", PreparationTicks + 1},
		{"InitialEngineStepMicroseconds",Distribution(InitialSteps)},{"InitialEngineStepSamplesMicroseconds",InitialSteps},
		{"InitialRequestBatchMicroseconds",Distribution(InitialRequestTimes)},{"InitialRequestBatchSamplesMicroseconds",InitialRequestTimes},
		{"InitialRequestBatchSizes",InitialRequestSizes},{"InitialTransitionLatencySeconds",Distribution(Array(Script.L,"InitialLatencies"))},
		{"InitialRequestScope","Host invokes bounded Luau batches; includes compilation/load/call; outside InitialEngineStep, included in InitialAssemblyWallMilliseconds"},
		{"CreationMilliseconds", CreationMilliseconds}, {"ObservedWindowWallSeconds", WindowWallSeconds},
		{"QueueObserverMicroseconds", Distribution(QueueObservers)},
		{"ObserverScope", "O(active) queue observer and constant diagnostics after EngineStep; excluded from EngineStep; compile cost is included in observer only"},
		{"LastProgressEntries", Number(Script.L, "Moves")}, {"LastProgressDistance", Number(Script.L, "Progress")},
		{"PhysicalMovementAdmissions", Number(Script.L, "MovementAdmissions")}, {"AcceptedHorizontalDistance", Number(Script.L, "AcceptedDistance")},
		{"MaximumMovementServiceGapSeconds", Number(Script.L, "MaximumMovementGap")},
		{"ActualPhysicalCharacters",Distribution(PhysicalCounts)},{"ActualPhysicalCharacterSamples",PhysicalCounts},
		{"ActualPreparingCharacters",Distribution(PreparingCounts)},{"ActualRetiringCharacters",Distribution(RetiringCounts)},
		{"AnimationEvaluationMicroseconds",Distribution(AnimationEvaluation)},{"AnimationEvaluationSamplesMicroseconds",AnimationEvaluation},
		{"AnimationTrackAdvanceMicroseconds",Distribution(AnimationTrackAdvance)}, {"AnimationPoseEvaluationsPerTick",Distribution(AnimationPoseEvaluations)},
		{"AnimationActiveTracks",Distribution(AnimationTracks)}, {"AnimationHeadlessVisualPoseSkipsPerTick",Distribution(AnimationHeadlessSkips)},
		{"AnimationTrackedBeforeShutdown",PreviousAnimation.TrackedAnimators},
		{"NativePopulation", {{"OwnedCapacityBytes", Native.OwnedCapacityBytes}, {"GameDataBytes", Native.GameDataBytes},
			{"SelectionVisits", Native.SelectionVisits}, {"RejectedOperations", Native.RejectedOperations}}},
		{"NativeEmbodiment", {{"Entries", BodiesState.Entries}, {"PhysicalAtEnd", BodiesState.Physical}, {"PreparingAtEnd", BodiesState.Preparing},
			{"RetiringAtEnd", BodiesState.Retiring}, {"Promotions", BodiesState.Promotions}, {"Demotions", BodiesState.Demotions},
			{"Denials", BodiesState.Denials}, {"OwnedCapacityBytes", BodiesState.OwnedCapacityBytes}, {"MetadataBytes", BodiesState.MetadataBytes},
			{"MaximumTransitionLatencySeconds", BodiesState.MaximumTransitionLatencySeconds}}},
		{"Instances", {{"EngineBaseline", EngineInstances}, {"WithRecords", EngineInstances}, {"WithCharacters", BodyInstances}}},
		{"Memory", {{"ProcessStartPrivateBytes", ProcessStart}, {"EnginePrivateBytes", EnginePrivate}, {"WithRecordsPrivateBytes", RecordsPrivate},
			{"WithCharactersPrivateBytes", BodiesPrivate}, {"AfterSamplingPrivateBytes", PrivateBytes()}, {"EngineLuaHeapKiB", EngineLua},
			{"WithRecordsLuaHeapKiB", RecordsLua}, {"WithCharactersLuaHeapKiB", BodiesLua}, {"AfterSamplingLuaHeapKiB", lua_gc(Script.L, LUA_GCCOUNT, 0)}}}};
	if (Rig) {
		Result["RigFixture"]=Rig->Description;auto Times=Array(Script.L,"AnimationPolicyTimes");for(auto &Value:Times) Value*=1e6;
		Result["LuaAnimationPolicyMicroseconds"]=Distribution(Times);Result["AnimationClipLoads"]=Number(Script.L,"RigLoads");
	}
	Execute(Script, "Bench.Connection:Disconnect();Bench.ChurnConnection:Disconnect();if Bench.AnimationConnection then Bench.AnimationConnection:Disconnect() end;Bench.P:Close()");
	const auto ShutdownStarted = Clock::now(); Test.Stop();
	Result["ShutdownMilliseconds"] = std::chrono::duration<double, std::milli>(Clock::now() - ShutdownStarted).count();
	Result["PopulationOwnersAfterShutdown"] = InspectPopulationBindings(Script).size();
	Result["EmbodimentOwnersAfterShutdown"] = InspectPopulationEmbodiments(Script).size();
	Result["AnimationTrackedAfterShutdown"]=Test.Runtime.Animation?Test.Runtime.Animation->GetMetrics().TrackedAnimators:0;
	lua_gc(Script.L,LUA_GCCOLLECT,0);
	Result["Memory"]["AfterShutdownPostGCPrivateBytes"]=PrivateBytes();
	Result["Memory"]["AfterShutdownPostGCLuaHeapKiB"]=lua_gc(Script.L,LUA_GCCOUNT,0);
	Result["Memory"]["RemainingMemoryScope"]="Native population/embodiment owners and animation registrations retired; ScriptOwner pins VM and Bench globals; Host retains service/asset pointers; allocator working sets remain. Not a full physical-heap leak test.";
	Require(Result["PopulationOwnersAfterShutdown"] == 0 && Result["EmbodimentOwnersAfterShutdown"] == 0,
		"[AI:EmbodimentBenchmark] Owners survived shutdown");
	Require(Result["AnimationTrackedAfterShutdown"]==0,"[AI:EmbodimentBenchmark] Animation registrations survived shutdown");
	std::cout << "[AI:EmbodimentBenchmark] " << Result.dump() << '\n';
}
}
int main(int ArgumentCount, char **Arguments) {
	try {
		DisableErrorDialogs();std::string CallbackProbe;
		constexpr std::string_view ProbePrefix="--callback-failure=";
		if(ArgumentCount>1 && std::string_view(Arguments[ArgumentCount-1]).starts_with(ProbePrefix)) {
			CallbackProbe=std::string_view(Arguments[--ArgumentCount]).substr(ProbePrefix.size());
			Require(CallbackProbe=="Population" || CallbackProbe=="Churn" || CallbackProbe=="Animation","[AI:EmbodimentBenchmark] Unknown callback failure probe");
		}
		Require(ArgumentCount == 10 || ArgumentCount==12 || ArgumentCount==13, "Usage: embodiment-benchmark Records Active Bodies DetailParts Moving Churn Spacing Partitions Trial [Rigged Animated [BurstSize]] [--callback-failure=Population|Churn|Animation]");
		gargantuan::BootstrapNativeRuntimeSchema(); Run(std::stoul(Arguments[1]), std::stoul(Arguments[2]), std::stoul(Arguments[3]),
			std::stoul(Arguments[4]), std::stoul(Arguments[5]), std::stoul(Arguments[6]), std::stoul(Arguments[7]), std::stoul(Arguments[8]), std::stoul(Arguments[9]),
			ArgumentCount>=12?std::stoul(Arguments[10]):0,ArgumentCount>=12?std::stoul(Arguments[11]):0,ArgumentCount>=13?std::stoul(Arguments[12]):0,CallbackProbe);
	} catch (const std::exception &Error) { std::cerr << "[AI:EmbodimentBenchmark] " << Error.what() << '\n'; return 1; }
	return 0;
}
