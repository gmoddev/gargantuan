-- SPDX-License-Identifier: MPL-2.0

-- @246
local A, B = V(-3,-2,-1), V(2,1,1)
Commit(Terrain:WriteRegion(A,B,Packet(30)))
local Whole = Terrain:ReadRegion(A,B)
local Rows = {}
for K = -1,0 do
	for J = -2,0 do
		local Left = Terrain:ReadRegion(V(-3,J,K),V(0,J+1,K+1))
		local Right = Terrain:ReadRegion(V(0,J,K),V(2,J+1,K+1))
		table.insert(Rows, buffer.tostring(Left) .. buffer.tostring(Right))
	end
end
Eq(buffer.len(Whole),180)
Eq(table.concat(Rows),buffer.tostring(Whole),"row seams")

-- @247
Reject(function() Terrain:ReadRegion(V(-0.25,0,0), Unit) end)
local Data = Terrain:ReadRegion(Z,Unit)
Eq(buffer.len(Data),6)
Eq(buffer.readi16(Data,0),32767)

-- @248
local Revision = Terrain:GetGridInfo().Revision
Reject(function() Terrain:ReadRegion(V(-2,5,0),V(2,4,1)) end)
Eq(Terrain:GetGridInfo().Revision, Revision)

-- @249
local Before = Terrain:GetResourceInfo()
local Limit = Terrain:GetGridInfo().MaximumRegionSamples
Reject(function() Terrain:ReadRegion(Z,V(Limit+1,1,1)) end)
local After = Terrain:GetResourceInfo()
for _, Key in {"FieldBytes","FieldPages","PendingEdits","ActiveChunks"} do
	Eq(After[Key], Before[Key], Key)
end

-- @250
local Base, Data = V(-5,-2,-4), Packet(24)
Commit(Terrain:WriteRegion(Base,Base+V(4,3,2),Data))
for K = 0,1 do
	for J = 0,2 do
		for I = 0,3 do
			local Index = I + 4*J + 12*K
			local Density, Material = Sample(Base+V(I,J,K))
			Eq(Density,-250-Index,"x fast")
			Eq(Material,1+Index%5)
		end
	end
end

-- @251
local Data = Packet(8)
local Copy = buffer.tostring(Data)
local Ticket = Terrain:WriteRegion(Center,Center+Unit*2,Data)
buffer.fill(Data,0,0)
Commit(Ticket)
local Result = Terrain:ReadRegion(Center,Center+Unit*2)
Eq(buffer.tostring(Result),Copy)

-- @252
local Before = Terrain:GetGridInfo().Revision
Reject(function() Terrain:WriteRegion(Center,Center+Unit*2,buffer.create(47)) end)
Frame(3)
Eq(Terrain:GetGridInfo().Revision,Before)
Eq(Sample(Center),32767)

-- @253
local Before, Token = Terrain:ReadRegion(Center, Center+Unit)
local Latest = Commit(Terrain:FillBall(Center*Spacing,2.2*Spacing,2))
Check(Latest ~= Token)
local Ok, Ticket = pcall(function() return Terrain:WriteRegion(Center,Center+Unit,Before,Token) end)
if Ok then Check(not Terminal(Ticket).CollisionReady,"stale edit installed") end
Eq(Terrain:GetGridInfo().Revision, Latest)
Check(Sample(Center) < 0)

-- @254
-- Separate the brush footprints by two 32-sample chunks so their page
-- dependencies and contour halos remain disjoint while both are pending.
local Other = Center + V(64,0,0)
local First = Terrain:FillBall(Center*Spacing,2.2*Spacing,2)
local Second = Terrain:FillBall(Other*Spacing,2.2*Spacing,5)
Check(First ~= Second)
local A, B = Terminal(First), Terminal(Second)
Eq(A.Status .. "/" .. B.Status, "Committed/Committed","disjoint brush dependencies")
Check(A.CollisionReady and B.CollisionReady)
local _, Left = Sample(Center)
local _, Right = Sample(Other)
Eq(Left,2)
Eq(Right,5)

-- @255
local Old = Terrain:GetGridInfo().Revision
local Ticket = Terrain:FillBlock(Center*Spacing,Unit*(5.5*Spacing),7)
Eq(Terrain:GetEditStatus(Ticket).Status,"Pending")
local Accepted = Terrain:CancelEdit(Ticket)
local Final = Terminal(Ticket)
Note("cancel",Accepted)
if Accepted then
	Eq(Final.Status,"Canceled")
	Check(not Final.CollisionReady)
	Eq(Sample(Center),32767)
	Eq(Terrain:GetGridInfo().Revision,Old)
else
	Check(Final.CollisionReady and Sample(Center)<0)
end

-- @256
local Done = Terrain:FillBall(Center*Spacing,2.5*Spacing,1)
Commit(Done)
local Other = Center+V(10,0,0)
local Pending = Terrain:FillBall(Other*Spacing,2.5*Spacing,3)
Eq(Terrain:CancelEdit(Done),false)
Commit(Pending)
Check(Sample(Center) < 0 and Sample(Other) < 0)

-- @257
local Point = V(-32,-3,-4)
Commit(Terrain:FillBall(Point*Spacing,3.25*Spacing,9))
Check(Sample(Point)<0)
local Left, Right = Sample(Point-V(2,0,0)), Sample(Point+V(2,0,0))
Check(Left < 0)
Eq(Right,Left)
Check(Sample(Point+Unit*5)>0)

-- @258
Commit(Terrain:FillBlock(Center*Spacing,Unit*(11.5*Spacing),4))
Check(Sample(Center)<0)
Commit(Terrain:RemoveBall(Center*Spacing,2.25*Spacing))
Check(Sample(Center)>0)
Check(Sample(Center+V(4,0,0))<0)

-- @259
Commit(Terrain:FillBall(Center*Spacing,5.2*Spacing,2))
local Before = Terrain:ReadRegion(Center-Unit*3,Center+Unit*4)
Commit(Terrain:PaintBall(Center*Spacing,1.8*Spacing,4))
local After = Terrain:ReadRegion(Center-Unit*3,Center+Unit*4)
for I = 0, 342 do Eq(buffer.readi16(After,6*I),buffer.readi16(Before,6*I),"density") end
local _, Inside = Sample(Center)
local _, Outside = Sample(Center+V(3,0,0))
Eq(Inside,4)
Eq(Outside,2)

-- @260
Commit(Terrain:WriteRegion(Center,Center+V(2,1,1),Packet(2)))
local Original = Sample(Center)
local Neighbor = Sample(Center+V(1,0,0))
Commit(Terrain:SmoothRegion(Center,Center+Unit,0.75))
Check(Sample(Center) ~= Original)
Eq(Sample(Center+V(1,0,0)),Neighbor)

-- @261
Commit(Terrain:WriteRegion(-Unit*2,Unit*3,Packet(125)))
local Outside = Sample(V(-2,0,0))
Commit(Terrain:ClearRegion(-Unit,Unit))
local Density, Material = Sample(Z)
Eq(Density,32767)
Eq(Material,0)
Eq(Sample(V(-2,0,0)),Outside)
Check(Sample(V(1,0,0))<0)

-- @262
local Data, Token = Terrain:ReadRegion(-Unit,Unit)
buffer.fill(Data,0,0)
local Fresh, Latest = Terrain:ReadRegion(-Unit,Unit)
Eq(Token,Latest)
Eq(buffer.readi16(Fresh,0),32767)
Eq(buffer.readu32(Fresh,2),0)

-- @263
local Original = Terrain:GetGridInfo()
local Captured = Original.Revision
local First = Commit(Terrain:WriteRegion(Center,Center+Unit,Packet(1)))
local Last = Commit(Terrain:ClearRegion(Center,Center+Unit))
Eq(Original.Revision,Captured)
Check(First ~= Captured and Last ~= First)
Eq(Terrain:GetGridInfo().Revision,Last)

-- @264
local Ticket = Terrain:WriteRegion(Center,Center+Unit*2,Packet(8))
local Snapshot = Terrain:GetResourceInfo()
Check(Snapshot.PendingEdits > 0)
Reject(function() Snapshot.PendingEdits = 0 end)
Commit(Ticket)
Eq(Terrain:GetResourceInfo().PendingEdits,0)
Check(Snapshot.PendingEdits > 0)

-- @265
local Far = V(-1200,500,999)
Check(Terrain:IsAreaReady(Far,Far+Unit*5))
Eq(Sample(Far),32767)
Eq(Terrain:GetResourceInfo().FieldPages,0)

-- @266
local Status = Terrain:GetSourceStatus()
Eq(Status.SourceAvailable,false)
for Name in Status do Eq(Name,"SourceAvailable") end
Reject(function() Status.Fake = "x" end)
Eq(Terrain:GetSourceStatus().Fake,nil)

-- @267
Commit(Terrain:WriteRegion(Center,Center+Unit,Packet(1)))
local Revision = Terrain:GetGridInfo().Revision
Reject(function() Configure(Terrain) end)
Eq(Terrain:GetSourceStatus().SourceAvailable,false)
Eq(Terrain:GetGridInfo().Revision,Revision)
Eq(Sample(Center),-250)

-- @268
local Room = New("SpatialRegion",workspace)
Configure(Terrain)
Reject(function() Configure(Room.Terrain) end)
Eq(Terrain:GetSourceStatus().Slot,"edge")
Eq(Room.Terrain:GetSourceStatus().SourceAvailable,false)

-- @269
Configure(Terrain)
Frame(5)
Check(not Terrain:GetSourceStatus().AutomaticDemand)
Eq(Terrain:TakeSourceRequest(),nil)
Eq(Terrain:IsAreaReady(Lo,Hi),false)
Eq(Terrain:GetSourceStatus().Required,0)

-- @270
local Handle = Demand()
local Job = Claim()
Eq(Job.Representation,"VolumeV1")
Eq(Job.Visual,false)
Eq(Job.MaxExclusive-Job.Min,V(32,32,32))
Eq(Job.Seed,"516")
Eq(Job.Configuration,"dry")
Check(Terrain:FailSourceRequest(Job.Token))
Handle:Release()

-- @271
local Handle = Demand()
local Job = Claim()
Check(Terrain:FailSourceRequest(Job.Token))
Frame(2)
Check(Terrain:GetSourceStatus().Failed >= 1)
Check(not Terrain:IsAreaReady(Lo,Hi))
Check(Handle:GetStatus().Collision ~= "Ready")
Reject(function() Terrain:ReadRegion(Job.Min,Job.Min+Unit) end)
Handle:Release()

-- @272
local Handle = Demand()
local Old = Claim()
Check(Terrain:FailSourceRequest(Old.Token))
Check(Terrain:RetrySourceFailures() > 0)
local Fresh
local Held = {}
for _ = 1, 64 do
	local Candidate = Claim()
	if Candidate.Min == Old.Min then Fresh = Candidate break end
	table.insert(Held,Candidate)
end
Check(Fresh and Fresh.Token ~= Old.Token, "retry same bounds")
local Accepted = Terrain:CompleteSourceRequest(Old.Token,Air())
Check(not Accepted and Handle:GetStatus().Collision ~= "Ready")
Handle:Release()

-- @273
local Handle = Demand()
local Job = Claim()
local Ok, Accepted = pcall(function() return Terrain:CompleteSourceRequest(Job.Token,buffer.create(32768*6+1)) end)
Check(not Ok or Accepted == false)
Check(not Terrain:IsAreaReady(Lo,Hi))
Check(Handle:GetStatus().Collision ~= "Ready")
Handle:Release()

-- @274
local Handle = Demand()
local Revision = Terrain:GetSourceStatus().Revision
local Job = Claim()
local Accepted, Why = Terrain:CompleteSourceRequest(Job.Token,Air())
Check(Accepted,"volume submission " .. tostring(Why))
Frame(5)
Eq(Terrain:GetSourceStatus().Revision,Revision)
Handle:Release()
Frame(4)
Eq(Terrain:GetSourceStatus().Revision,Revision)

-- @275
local Handle, Data = Demand(), Air()
local Served, Current = 0, nil
WaitFor(function()
	if Handle:GetStatus().Collision == "Ready" then return true end
	Current = Current or Terrain:TakeSourceRequest(false)
	if Current then
		local Ok, Why = Terrain:CompleteSourceRequest(Current.Token,Data)
		if Ok then
			Served += 1
			Current = nil
		else
			Eq(Why,"Busy","volume admission")
		end
	end
	return false
end,"canonical air coverage",5000)
Check(Served > 0)
Note("served",Served)
Check(Terrain:IsAreaReady(Lo,Hi))
local Density, Material = Sample(V(8,4,8))
Eq(Density,32767)
Eq(Material,0)
Handle:Release()

-- @276
local A = assert(workspace:RequestCollisionArea(Z,V(2,2,2)))
local B = assert(workspace:RequestCollisionArea(Z,V(2,2,2)))
A:Release()
Eq(A:GetStatus().Life,"Released")
Eq(B:GetStatus().Life,"Active")
WaitFor(function() return B:GetStatus().Collision=="Ready" end,"retained coverage")
B:Release()

-- @277
local Handle = assert(workspace:RequestCollisionArea(Z,V(2,2,2),5,"Background"))
WaitFor(function() return Handle:GetStatus().Collision=="Ready" end,"initial")
local Before = Handle:GetStatus().Revision
Check(Handle:SetArea(V(-32,-3,4),V(-24,4,6)))
Check(Handle:SetPriority("Interactive"))
Check(Handle:Renew(30))
Eq(Handle:GetStatus().Life,"Active")
Check(Handle:GetStatus().Revision ~= Before,"updated proof")
WaitFor(function() return Handle:GetStatus().Collision=="Ready" end,"changed bounds")
Handle:Release()

-- @278
local Denied, Reason = workspace:RequestCollisionArea(V(2,0,0),V(1,4,4))
Eq(Denied,nil)
Check(type(Reason)=="string")
local Handles = {}
for I = 1,8 do Handles[I] = assert(workspace:RequestCollisionArea(Z,V(I,4,4))) end
Eq(#Handles,8)
for _, Handle in Handles do Handle:Release() end

-- @279
local Handle = assert(workspace:RequestCollisionArea(Z,V(1,1,1),0.02))
WaitFor(function() return Handle:GetStatus().Life=="Expired" end,"lease expiry",2000)
Eq(Handle:Renew(10),false)
Eq(Handle:GetStatus().Life,"Expired")

-- @280
local Pick, Model = Sequence(51611), {}
local Base = V(29,8,9)
for Turn = 1, 24 do
	Progress(Turn)
	local Start, Width = Pick(5)-1, Pick(4)
	local Low, High = Base+V(Start,0,0), Base+V(Start+Width,1,1)
	if Pick(3) == 1 then
		Commit(Terrain:ClearRegion(Low,High))
		for I = Start,Start+Width-1 do Model[I] = nil end
	else
		Commit(Terrain:WriteRegion(Low,High,Packet(Width,Turn)))
		for I = 0, Width-1 do Model[I+Start] = {-250-I-Turn, 1+I%5} end
	end
	for I = 0,7 do
		local Density, Material = Sample(Base+V(I,0,0))
		Eq(Density,if Model[I] then Model[I][1] else 32767,"field sample")
		Eq(Material,if Model[I] then Model[I][2] else 0,"material")
	end
end
