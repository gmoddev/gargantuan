-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
local P, V = Vector2.new, Vector3.new
local Zero = P(0, 0)
local function Reject(Action, Reason)
	local Ok, Message = pcall(Action)
	assert(not Ok, "expected rejection")
	if Reason then
		assert(string.find(tostring(Message), Reason, 1, true), tostring(Message))
	end
end

local G = Instance.new("BlockGrid")
G.Name = "Mural"
G.CellSize = 0.5
G.CFrame = CFrame.new(8, 2, -4) * CFrame.Angles(0, math.pi / 2, 0)
G.Parent = game.Workspace
G:DefineBlock("project:ink", { Shape = "Cube", Color = Color3.fromRGB(234, 103, 65) })
G:DefineChannel("active", { Kind = "Bool", Default = false, OnCopy = "Value" })
G:DefineChannel("score", { Kind = "UInt8", Default = 0, OnCopy = "Default" })

local Size = P(17, 13)
local Origin = V(-9, -8, -1)
local Board = PixelGrid.new(G, Origin, Size)
assert(Board:GetSize() == Size and Board:GetRevision() == G:GetRevision())
assert(Board:IsRegionAvailable() and Board:GetPixel(Zero) == nil)

for _, Entry in {
	{ "XY", V(16, 12, 0), V(0, 0, 1), V(17, 13, 1) },
	{ "XZ", V(16, 0, 12), V(0, 1, 0), V(17, 1, 13) },
	{ "YZ", V(0, 16, 12), V(1, 0, 0), V(1, 17, 13) },
} do
	local X = PixelGrid.new(G, Origin, Size, Entry[1])
	local Last = P(16, 12)
	local Corner = Origin + Entry[2]
	assert(X:PixelToCell(Last) == Corner and X:CellToPixel(Corner) == Last)
	assert(X:CellToPixel(Corner + Entry[3]) == nil)
	assert(X:WorldToPixel(G:CellToWorld(Origin - Entry[3])) == nil)
	assert(X:WorldToPixel(X:PixelToWorld(Last)) == Last)
	assert(X:PixelToWorld(Zero) == G:CellToWorld(Origin))
	local Center = X:PixelToWorld(Last)
	local Normal = G:CellToWorld(Corner + Entry[3]) - Center
	assert(X:PickPixel(Center + Normal, Normal * -2) == Last)
	assert(X:PickPixel(Center - Normal, Normal * 2) == Last)
	assert(not X:PickPixel(Center - Normal, Normal * 0.25))
	assert(not X:PickPixel(Center + Normal, Normal))
	G:SetBlock(Origin + Entry[3], "Stone")
	X:SetPixel(Last, "Brick")
	assert(G:GetBlock(Corner).Definition == "Brick")
	local Sparse = X:ReadRegion(Zero, Size, { Definitions = { "Brick" } })
	assert(#Sparse.Cells == 1 and Sparse.Revision == G.BlockRevision)
	assert(Sparse.Cells[1].Pixel == Last and Sparse.Cells[1].Position == Corner)
	assert(#X:ReadRegion(Zero, Size, { Definitions = { "Stone" } }).Cells == 0)
	local Copy = X:ReadPacked()
	assert(Copy.Size == Entry[4] and Copy.Revision == G:GetRevision())
	assert(buffer.readu16(Copy.Cells, 2 * (12 * 17 + 16)) == 1 and Copy.Palette[1].Definition == "Brick")
	X:Clear(Zero, Size)
	X:WritePacked(Zero, Size, Copy)
	assert(X:GetPixel(Last).Definition == "Brick" and G:GetBlock(Origin + Entry[3]).Definition == "Stone")
	X:RemovePixel(Last)
	G:RemoveBlock(Origin + Entry[3])
end

local Before = Board:GetRevision()
local Edit = Board:BeginEdit(Before)
Edit:DrawRect(P(2, 1), P(15, 11), "Stone")
Edit:FloodFill(P(5, 5), "project:ink")
Edit:DrawLine(P(14, 10), P(2, 1), "Brick")
assert(Board:GetRevision() == Before and Board:GetPixel(P(2, 1)) == nil)
local Committed = Edit:Commit()
assert(Committed ~= Before and Committed == G.BlockRevision)
assert(Board:GetPixel(P(3, 4)).Definition == "project:ink")
assert(Board:GetPixel(P(2, 1)).Definition == "Brick" and not Board:GetPixel(P(15, 10)))
assert(Board:DrawLine(P(2, 1), P(14, 10), "Brick") == Committed)
Reject(function() Edit:Commit() end)
Reject(function() Board:BeginEdit(Before) end, "Conflict")
local Erase = Board:BeginEdit()
Erase:DrawLine(P(2, 1), P(14, 10), nil)
Erase:Cancel()
Erase:Cancel()
assert(G.BlockRevision == Committed)
Board:DrawLine(P(2, 1), P(14, 10), nil)
assert(not Board:GetPixel(P(2, 1)))
Board:Clear(Zero, Size)

-- Fill compares definition and orientation. Adjacent layers and disjoint diagonals stay independent.
local Turn = { Up = "+Y", Front = "+X" }
Board:SetPixel(Zero, "Stone")
Board:SetPixel(P(1, 0), "Stone", Turn)
Board:SetPixel(P(1, 1), "Stone")
Board:FloodFill(Zero, "Brick")
assert(Board:GetPixel(P(1, 1)).Definition == "Stone")
Board:SetPixel(Zero, "Stone")
Board:FloodFill(Zero, "Brick", nil, true)
assert(Board:GetPixel(P(1, 1)).Definition == "Brick" and Board:GetPixel(P(1, 0)).Orientation.Front == "+X")
Board:FloodFill(Zero, nil, nil, true)
assert(Board:GetPixel(Zero) == nil and not Board:GetPixel(P(1, 1)))
Board:Clear(Zero, Size)
Board:FillCircle(P(5, 5), 4, "Brick")
Board:DrawCircle(P(5, 5), 4, "Stone")
assert(Board:GetPixel(P(5, 5)).Definition == "Brick" and Board:GetPixel(P(5, 9)).Definition == "Stone")
assert(not Board:GetPixel(P(9, 9)))
Board:DrawCircle(P(5, 5), 0, nil)
assert(not Board:GetPixel(P(5, 5)))
Board:Clear(Zero, Size)

-- Overlap reads from one staged source, including holes and per-channel copy policies.
local Transfer = Board:BeginEdit()
Transfer:SetPixel(Zero, "Stone")
Transfer:SetValue(Zero, "active", true)
Transfer:SetValue(Zero, "score", 27)
Transfer:SetPixel(P(2, 0), "Brick")
Transfer:CopyRegion(Zero, P(3, 1), P(1, 0))
Transfer:Commit()
assert(Board:GetValue(P(1, 0), "active") and Board:GetValue(P(1, 0), "score") == 0)
assert(#Board:ReadRegion(Zero, Size, { Where = { Channel = "active", Equals = true } }).Cells == 2)
assert(not Board:GetPixel(P(2, 0)) and Board:GetPixel(P(3, 0)).Definition == "Brick")
Board:SetValue(P(1, 0), "score", 41)
Board:MoveRegion(P(1, 0), P(4, 1), Zero)
assert(Board:GetValue(Zero, "score") == 41 and Board:GetValue(Zero, "active"))
assert(not Board:GetPixel(P(1, 0)) and Board:GetPixel(P(2, 0)).Definition == "Brick" and not Board:GetPixel(P(3, 0)))
Board:SetPixel(Zero, "Stone", Turn)
assert(Board:GetValue(Zero, "score") == 41)
Board:SetPixel(Zero, "Brick")
assert(Board:GetValue(Zero, "score") == 0)

local Stale = Board:BeginEdit()
Stale:Fill(P(5, 5), P(7, 7), "Stone")
G:SetBlock(Origin - V(0, 0, 1), "Brick")
Reject(function() Stale:Commit() end, "Conflict")
assert(not Board:GetPixel(P(5, 5)))
local BadPacked = Board:ReadPacked(Zero, P(3, 1))
BadPacked.Bindings.Brick = "wrong-digest"
for _, Invalid in {
	function(E) E:MoveRegion(Zero, P(3, 1), P(15, 2)) end,
	function(E) E:CopyRegion(Zero, P(3, 1), P(16, 0)) end,
	function(E) E:DrawLine(Zero, Size, "Stone") end,
	function(E) E:DrawLine(Zero, P(2, 1)) end,
	function(E) E:DrawRect(P(2, 2), P(2, 8), "Brick") end,
	function(E) E:FillCircle(Zero, 1, "Stone") end,
	function(E) E:DrawCircle(P(2, 2), 1.5, "Stone") end,
	function(E) E:FloodFill(Zero, "Stone", nil, "diagonal") end,
	function(E) E:SetPixel(P(0.5, 0), "Brick") end,
	function(E) E:SetPixel(P(0 / 0, 1), "Brick") end,
	function(E) E:Clear(P(-1, 0), Size) end,
	function(E) E:SetValue(P(5, 7), "active", true) end,
	function(E) E:WritePacked(Zero, P(3, 1), BadPacked) end,
	function(E) E:WritePacked(Zero, P(2, 1), BadPacked) end,
} do
	local Prior = Board:GetRevision()
	Reject(function() Invalid(Board) end)
	assert(Board:GetRevision() == Prior)
	local Attempt = Board:BeginEdit()
	Attempt:SetPixel(P(16, 12), "Brick")
	Reject(function() Invalid(Attempt) end)
	Reject(function() Attempt:Commit() end)
	assert(Board:GetRevision() == Prior and not Board:GetPixel(P(16, 12)))
end

Reject(function() PixelGrid.new(G, Origin, Size, "ZX") end)
Reject(function() PixelGrid.new(G, Origin, P(257, 128)) end)
Reject(function() PixelGrid.new(G, Origin, P(0, 1)) end)
Reject(function() PixelGrid.new(G, V(1048575, 0, 0), P(2, 1)) end)
Reject(function() PixelGrid.new(game.Workspace, Origin, Size) end)
Reject(function() Board:GetPixel(V(1, 0, 0)) end)
Reject(function() Board:ReadPacked(Zero, P(1, 0)) end)
Reject(function() Board:PixelToCell(P(math.huge, 1)) end)
Reject(function() Board:PickPixel(Vector3.zero, Vector3.zero) end)
Reject(function() Board:PickPixel(V(0, math.huge, 0), V(0, 0, 1)) end)
Reject(function() PixelGrid.new = nil end)
assert(PixelGrid.new(G, V(1048575, -1048576, 0), P(1, 1)):PixelToCell(Zero) == V(1048575, -1048576, 0))

local Pool = { G:BeginEdit(), Board:BeginEdit(), G:BeginEdit(), Board:BeginEdit() }
Reject(function() Board:BeginEdit() end, "Limit")
Reject(function() Board:DrawLine(Zero, P(2, 0), "Brick") end, "Limit")
for _, H in Pool do H:Cancel() end

-- A batch has a fixed revision even before its first staged write.
local Early = Board:BeginEdit()
Board:DrawLine(Zero, P(2, 0), "Brick")
Board:DrawLine(Zero, P(2, 0), "Stone")
Reject(function() Early:SetPixel(Zero, "Brick") end, "Conflict")
assert(Board:GetPixel(Zero).Definition == "Stone")
Early:Cancel()

local Detached = Instance.new("BlockGrid")
Detached.Parent = game.Workspace
local Layer = PixelGrid.new(Detached, Vector3.zero, P(256, 128))
local Edge = Detached.CellSize
assert(Layer:PickPixel(V(0, 0, -Edge), V(0, 0, Edge * 2)) == Zero)
assert(not Layer:PickPixel(V(256 * Edge, 0, -Edge), V(0, 0, Edge * 2)))
assert(not Layer:PickPixel(V(0, 0, Edge / 2), V(1, 0, 0)))
Reject(function() Layer:ReadRegion() end, "Limit")
local TooMuch = Layer:BeginEdit()
TooMuch:SetPixel(Zero, "Stone")
Reject(function() TooMuch:FloodFill(P(1, 1), "Brick") end, "Limit")
assert(not Layer:GetPixel(Zero))
Layer:FloodFill(Zero, "Stone")
assert(Layer:GetPixel(P(255, 127)).Definition == "Stone")
local Pending = Layer:BeginEdit()
Pending:RemovePixel(Zero)
Detached:Destroy()
Reject(function() Pending:Commit() end)
Reject(function() Layer:GetPixel(Zero) end)
Reject(function() Layer:SetPixel(Zero, "Brick") end)

-- Moving the owner follows its new frame, but invalidates an older edit.
do
	local Surface = Instance.new("BlockGrid")
	Surface.Parent = game.Workspace
	local Picture = PixelGrid.new(Surface, V(-2, -2, 0), P(5, 5))
	local Focus = P(2, 2)
	local Previous = Picture:BeginEdit()
	Previous:SetPixel(Focus, "Stone")
	local Start = Picture:PixelToWorld(Focus)
	Surface.CFrame = CFrame.new(-20, 15, -16) * CFrame.Angles(0, math.pi / 4, 0)
	Reject(function() Previous:Commit() end, "Expired")
	local Center = Picture:PixelToWorld(Focus)
	assert(Center ~= Start and Picture:WorldToPixel(Center) == Focus)
	local Normal = Surface:CellToWorld(V(0, 0, 1)) - Center
	local Eye, Cast = Center + 2 * Normal, -4 * Normal
	assert(Picture:PickPixel(Eye, Cast) == Focus and not Surface:Raycast(Eye, Cast))
	local Publish = Picture:BeginEdit()
	Publish:DrawLine(P(1, 2), P(3, 2), "Stone")
	Publish:SetPixel(Focus, "Brick")
	local Calls, Closed, Seen = 0, false, nil
	local Observer = Surface:GetPropertyChangedSignal("BlockRevision"):Connect(function()
		Calls += 1
		Closed = not pcall(function() Publish:Commit() end)
		Seen = Picture:GetPixel(Focus).Definition
	end)
	local Result = Publish:Commit()
	assert(Calls == 1 and Closed and Seen == "Brick", "observer should see the closed, published batch")
	assert(Picture:SetPixel(Focus, "Brick") == Result and Calls == 1)
	Observer:Disconnect()
	local Hit = Surface:Raycast(Eye, Cast)
	assert(Hit.Block.Definition == "Brick" and Hit.Revision == Result and Picture:CellToPixel(Hit.Cell) == Focus)
	local Params = RaycastParams.new()
	Params.IncludeBlockGrids = true
	local HitWorld = game.Workspace:Raycast(Eye, Cast, Params)
	assert(HitWorld and HitWorld.Instance == Surface and HitWorld.GridHit.Cell == Hit.Cell)
	Surface.CanQuery = false
	assert(not Surface:Raycast(Eye, Cast) and Picture:PickPixel(Eye, Cast) == Focus)
	Surface.CanQuery = true
	Picture:RemovePixel(Focus)
	assert(not Surface:Raycast(Eye, Cast) and not game.Workspace:Raycast(Eye, Cast, Params))
	Surface:Destroy()
end

-- Each nondegenerate rectangle consumes four distinct runs. Exactly 1,024 are allowed.
do
	local Surface = Instance.new("BlockGrid")
	Surface.Parent = game.Workspace
	local Picture = PixelGrid.new(Surface, Vector3.zero, P(5, 5))
	local function FullBatch()
		local Batch = Picture:BeginEdit()
		for _ = 1, 256 do Batch:DrawRect(Zero, P(5, 5), "Stone") end
		return Batch
	end
	local Token = Picture:GetRevision()
	local Over = FullBatch()
	Reject(function() Over:SetPixel(P(2, 2), "Brick") end, "Limit")
	Reject(function() Over:Commit() end, "Expired")
	assert(Token == Picture:GetRevision() and #Picture:ReadRegion().Cells == 0)
	assert(FullBatch():Commit() ~= Token and #Picture:ReadRegion().Cells == 16)
	Surface:Destroy()
end

-- Cursor projection keeps BlockGrid's pinned snapshot, status and budget.
for _, Axis in {
	{ "XY", V(0, 0, 1), "+X", "-X" },
	{ "XZ", V(0, 1, 0), "+X", "-X" },
	{ "YZ", V(1, 0, 0), "+Y", "-Y" },
} do
	local Grid = Instance.new("BlockGrid")
	Grid.Parent = game.Workspace
	Grid:DefineBlock("project:wire", { Ports = { Axis[3], Axis[4] } })
	Grid:DefineChannel("lit", { Kind = "Bool", Default = false, Indexed = true })
	local Layer = PixelGrid.new(Grid, Origin, P(8, 8), Axis[1])
	local Next, Diagonal, End = P(1, 0), P(2, 1), P(2, 2)
	local Seed = Layer:BeginEdit()
	Seed:DrawLine(Zero, Next, "project:wire")
	Seed:SetPixel(Diagonal, "Brick")
	Seed:SetPixel(End, "Stone")
	Seed:SetValue(Zero, "lit", true)
	Seed:SetValue(End, "lit", true)
	Seed:Commit()
	local Above = Origin + Axis[2]
	local Other = Grid:BeginEdit()
	Other:SetBlock(Above, "Stone")
	Other:SetValue(Above, "lit", true)
	Other:Commit()
	local Version = Layer:GetRevision()
	local function Drain(Search, Expected, Status, Match)
		local Count = 0
		for _ = 1, 200 do
			local Page = Search:Step(1)
			assert(#Page.Cells <= 1 and Version == Page.Revision)
			for _, Position in Page.Cells do
				Count += 1
				assert(Position == Expected[Count], "unexpected pixel or ordering")
			end
			if Page.Status ~= "More" then
				assert(Count == #Expected and Page.Status == Status and Page.Match == Match)
				return
			end
		end
		error("no terminal page")
	end
	Drain(Layer:FindConnected({ Zero }), { Zero, Next }, "Complete")
	Drain(Layer:FindConnected({ Zero }, { UsePorts = true }), { Zero, Next }, "Complete")
	Drain(Layer:FindConnected({ Zero }, { MaxVisited = 1 }), { Zero }, "Limit")
	Drain(Layer:FindConnected({ Zero }, { Adjacency = "Edge", StopAt = { "Brick" } }),
		{ Zero, Next, Diagonal }, "Found", Diagonal)
	Drain(Layer:FindConnected({ Zero }, { Adjacency = "Corner" }), { Zero, Next, Diagonal, End }, "Complete")
	Drain(Layer:FindConnected({ Zero }, { Filter = { Where = { Channel = "lit", Equals = true } } }), { Zero }, "Complete")
	local Window = { Min = Zero, MaxExclusive = P(1, 1) }
	Drain(Layer:FindConnected({ Zero }, { Bounds = Window }), { Zero }, "Complete")
	Drain(Layer:FindActive("lit", Window), { Zero }, "Complete")
	Reject(function() Layer:FindConnected({ Zero, Zero }) end, "Duplicate")
	Reject(function() Layer:FindConnected({ Next }, { Bounds = Window }) end)
	Reject(function() Layer:FindConnected({ Zero }, { Bounds = { Min = Zero, MaxExclusive = P(9, 1) } }) end)
	Reject(function() Layer:FindActive("lit", { Min = Origin, MaxExclusive = Origin + V(1, 1, 1) }) end)
	local Waiting = Layer:FindConnected({ Zero })
	local Active = Layer:FindActive("lit")
	local GridSearch = Grid:FindActive("lit", { Min = Origin, MaxExclusive = Origin + V(2, 2, 2) })
	local Abandoned = Layer:FindConnected({ Next })
	Reject(function() Layer:FindConnected({ Zero }) end, "Limit")
	Abandoned:Cancel()
	assert(Abandoned:Step(1).Status == "Cancelled")
	GridSearch:Cancel()
	Layer:Clear(Zero, P(8, 8))
	Drain(Waiting, { Zero, Next }, "Complete")
	Drain(Active, { Zero, End }, "Complete")
	Reject(function() Layer:BeginEdit(Version) end, "Conflict")
	local Retired = Layer:FindConnected({ Zero })
	Grid:Destroy()
	assert(Retired:Step(1).Status == "Expired")
end

-- A direct tool and the same command in a batch must give identical geometry and state.
do
	local Grid = Instance.new("BlockGrid")
	Grid.Parent = game.Workspace
	Grid:DefineChannel("heat", { Kind = "UInt8", Default = 7, OnCopy = "Value" })
	local A = PixelGrid.new(Grid, V(-4, -4, -1), P(8, 8))
	local B = PixelGrid.new(Grid, V(-4, -4, 0), P(8, 8))
	local All, Center = P(8, 8), P(4, 4)
	local function Compare(Action)
		Action(A)
		local E = B:BeginEdit()
		Action(E)
		E:Commit()
		for Y = 0, 7 do
			for X = 0, 7 do
				local At = P(X, Y)
				local Left, Right = A:GetPixel(At), B:GetPixel(At)
				if Left then
					assert(Right and Left.Definition == Right.Definition)
					assert(Left.Orientation.Up == Right.Orientation.Up and Left.Orientation.Front == Right.Orientation.Front)
					assert(A:GetValue(At, "heat") == B:GetValue(At, "heat"))
				else
					assert(Right == nil)
				end
			end
		end
	end
	Compare(function(T) T:Fill(Zero, All, "Stone") end)
	Compare(function(T) T:SetValue(Center, "heat", 92) end)
	Compare(function(T) T:DrawLine(Zero, P(7, 7), "Stone", Turn) end)
	assert(A:GetValue(Center, "heat") == 92)
	Compare(function(T) T:DrawCircle(Center, 3, "Brick") end)
	Compare(function(T) T:FloodFill(Center, "Brick", nil, true) end)
	assert(A:GetValue(Center, "heat") == 7)
	Compare(function(T) T:SetValue(Center, "heat", 83) end)
	Compare(function(T) T:CopyRegion(P(3, 3), P(6, 6), P(4, 4)) end)
	Compare(function(T) T:MoveRegion(P(3, 3), P(6, 6), P(2, 2)) end)
	local Stamp = A:ReadPacked()
	Compare(function(T) T:FillCircle(Center, 2, nil) end)
	Compare(function(T) T:WritePacked(Zero, All, Stamp) end)
	Grid:Destroy()
end
