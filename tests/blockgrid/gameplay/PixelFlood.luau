-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0

local V, P, Zero = Vector3.new, Vector2.new, Vector2.new(0, 0)
local Grid = Instance.new("BlockGrid")
Grid.CFrame = CFrame.new(2, 5, 4) * CFrame.Angles(.2, .4, .8)
Grid.Parent = game.Workspace
Grid:DefineChannel("wear", {Kind = "UInt8", Default = 0, Indexed = true, Persistent = true})
local Layout = PixelGrid.tiled(Grid, V(-10, -9, -7), P(800, 400), P(8, 8), "XZ")
local Size, Center = P(20, 14), P(9, 7)
local Layer = Layout:GetWindow(Zero, Size)

local function Reject(Fn, Reason)
	local Before = Grid:GetRevision()
	local Ok, Error = pcall(Fn)
	assert(not Ok and Before == Grid:GetRevision(), "failed operation leaked a mutation")
	if Reason then assert(string.find(tostring(Error), Reason, 1, true), tostring(Error)) end
end

local function Drain(Job, Budget, Changed)
	local Before, Work, Count = Grid:GetRevision(), 0, 0
	repeat
		local Page = Job:Step(Budget)
		assert(Page.Status == "More" or Page.Status == "Ready")
		assert(Page.Revision == Before and Grid:GetRevision() == Before and Page.Changed >= Count)
		assert(Page.Work >= 1 and Page.Work <= Budget)
		Work += Page.Work
		Count = Page.Changed
		assert(Work <= 2 * Size.X * Size.Y)
	until Page.Status == "Ready"
	local Final = Job:Step(1)
	assert(Final.Work == 0 and Final.Status == "Ready" and Count == Changed and Final.Changed == Count)
	assert(not pcall(function() Final.Status = "More" end))
end

-- Match exact definition and orientation. Preserve an island, its wear and
-- the adjacent layer even though the packed patch crosses both tile seams.
Layer:Fill(Zero, Size, "Stone")
Layer:SetPixel(Center, "Stone", { Up = "+X", Front = "-Z" })
Layer:SetValue(Center, "wear", 18)
Layer:SetValue(Zero, "wear", 9)
local Above = Layer:PixelToCell(Center) + V(0, 1, 0)
Grid:SetBlock(Above, "Brick")
local Before = Grid:GetRevision()
local Job = Layer:BeginFloodFill(Zero, "Brick", nil, false, Before)
Drain(Job, 7, 279)
assert(Layout:GetPixel(Zero).Definition == "Stone" and Layout:GetValue(Zero, "wear") == 9)
local After = Job:Commit()
assert(After ~= Before and Grid:GetRevision() == After)
assert(Layout:GetPixel(Zero).Definition == "Brick" and Layout:GetValue(Zero, "wear") == 0)
assert(Layout:GetPixel(Center).Definition == "Stone" and Layout:GetValue(Center, "wear") == 18)
assert(Grid:GetBlock(Above).Definition == "Brick")
Reject(function() Job:Commit() end, "Expired")
Reject(function() Job:Step(1) end, "Expired")
Job:Cancel()
local Same = Layer:BeginFloodFill(Zero, "Brick")
Drain(Same, 1, 0)
assert(Same:Commit() == After)
Reject(function() Layer:BeginFloodFill(Zero, "Brick", nil, false, Before) end, "Conflict")

-- No partial progress, including cancellation during packing and when ready.
for _, Budget in { 1, 285, 1024 } do
	local Stop = Layer:BeginFloodFill(Zero, nil)
	local Page = Stop:Step(Budget)
	assert(Page.Work == math.min(Budget, 560) and Page.Changed > 0)
	Stop:Cancel()
	Stop:Cancel()
	Reject(function() Stop:Commit() end, "Expired")
	assert(Grid:GetRevision() == After and Layer:GetPixel(Zero).Definition == "Brick")
end

-- A yield can interleave another miner before a later step or after Ready.
local Stale = Layer:BeginFloodFill(Zero, nil)
local Worker = coroutine.create(function()
	coroutine.yield(Stale:Step(2).Status)
	Stale:Step(2)
end)
local Started, Status = coroutine.resume(Worker)
assert(Started and Status == "More")
Layout:BreakPixel(Zero, After)
local Revision = Grid:GetRevision()
local Resumed, Problem = coroutine.resume(Worker)
assert(not Resumed and string.find(tostring(Problem), "Conflict", 1, true) and Grid:GetRevision() == Revision)
Reject(function() Stale:Commit() end, "Expired")
local Winner = Layer:BeginFloodFill(Zero, "Stone")
local Loser = Layer:BeginFloodFill(P(1, 0), nil)
Drain(Winner, 1, 1)
Drain(Loser, 13, 278)
Winner:Commit()
Reject(function() Loser:Commit() end, "Conflict")
assert(Layer:GetPixel(P(1,0)).Definition == "Brick")

local Early = Layer:BeginFloodFill(Zero, "Brick")
Reject(function() Early:Commit() end, "Pending")
Reject(function() Early:Step(1) end, "Expired")
for _, Bad in { 0, 1025, 2.5, math.huge, "1" } do
	local Invalid = Layer:BeginFloodFill(Center, nil)
	Reject(function() Invalid:Step(Bad) end)
	Reject(function() Invalid:Step(1) end, "Expired")
end
Reject(function() Layer:BeginFloodFill(Size, "Stone") end)
Reject(function() Layer:BeginFloodFill(Zero) end)
Reject(function() Layer:BeginFloodFill(Zero, nil, {}) end)
Reject(function() Layer:BeginFloodFill(Zero, "Stone", nil, 1) end)

local Pool = {Layer:BeginEdit(), Grid:BeginEdit(), Layer:BeginFloodFill(Zero, nil), Layer:BeginFloodFill(Center, nil)}
Reject(function() Layer:BeginFloodFill(Zero, "Stone") end, "Limit")
Reject(function() Pool[3].Commit(Pool[1]) end)
for _, Handle in Pool do Handle:Cancel() end
local Moved = Layer:BeginFloodFill(Zero, "Brick")
Grid.CFrame = CFrame.new(-5, 3, 4)
Reject(function() Moved:Step(1) end, "Expired")

Layer:Clear(Zero, Size)
Layer:SetPixel(Zero, "Brick")
Layer:SetPixel(P(1,1), "Brick")
local Four = Layer:BeginFloodFill(Zero, nil)
Drain(Four, 1, 1)
Four:Cancel()
local Eight = Layer:BeginFloodFill(Zero, nil, nil, true)
Drain(Eight, 1, 2)
Eight:Commit()
assert(not Layer:GetPixel(Zero) and not Layer:GetPixel(P(1,1)))
local Air = Layer:BeginFloodFill(Zero, "Brick")
Drain(Air, 1, 280)
Air:Commit()
assert(Layout:GetPixel(P(19,13)).Definition == "Brick")
local Final = Layer:BeginFloodFill(Zero, nil)
Grid:Destroy()
assert(not pcall(function() Final:Step(1024) end) and not pcall(function() Final:Commit() end))
Final:Cancel()
