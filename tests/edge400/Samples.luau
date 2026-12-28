-- SPDX-License-Identifier: MPL-2.0
local Terrain = workspace.Terrain
local Unit = V(1,1,1)
local Center = V(12,12,12)
local Spacing = Terrain:GetGridInfo().SampleSpacing

local function Terminal(Ticket, Owner)
	Owner = Owner or Terrain
	local Status
	WaitFor(function()
		Status = Owner:GetEditStatus(Ticket)
		return Status and Status.Status ~= "Pending"
	end, "terrain edit terminal status", 4000)
	return Status
end

local function Commit(Ticket, Owner)
	local Status = Terminal(Ticket, Owner)
	Eq(Status.Status, "Committed", Status.Diagnostic or "commit")
	Check(Status.CollisionReady and Status.Revision, "collision revision")
	return Status.Revision
end

local function Sample(Point, Owner)
	local Data = (Owner or Terrain):ReadRegion(Point,Point+Unit)
	return buffer.readi16(Data,0), buffer.readu32(Data,2)
end

local function Packet(Count, Offset)
	local Data = buffer.create(6*Count)
	for N = 0, Count-1 do
		buffer.writei16(Data, N*6, -250 - N - (Offset or 0))
		buffer.writeu32(Data, N*6+2, 1 + N%5)
	end
	return Data
end

local Lo, Hi = V(7,3,7), V(9,6,9)
local function Configure(Owner)
	Owner:ConfigureSource({Kind="Procedural", Slot="edge", Version="case1", Seed="516",
		Configuration="dry", AutomaticDemand=false})
end

local function Demand()
	Configure(Terrain)
	return assert(workspace:RequestCollisionArea(Lo,Hi,30,"Interactive"))
end

local function Claim()
	local Request
	WaitFor(function()
		Request = Terrain:TakeSourceRequest(false)
		return Request ~= nil
	end, "physical source request", 1500)
	return Request
end

local function Air()
	local Data = buffer.create(32768*6)
	for I = 0, 32767 do buffer.writei16(Data,6*I,32767) end
	return Data
end
