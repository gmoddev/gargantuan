-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
local V, P = Vector3.new, Vector2.new
local function Reject(Grid, Action, Reason)
	local Prior = Grid:GetRevision()
	local Ok, Error = pcall(Action)
	assert(not Ok and Grid:GetRevision() == Prior, "rejected edit changed state or succeeded")
	if Reason then assert(string.find(tostring(Error), Reason, 1, true), tostring(Error)) end
end

local Grid = Instance.new("BlockGrid")
Grid.CellSize = .5
Grid.CFrame = CFrame.new(5, 9, -4) * CFrame.Angles(.31, 1.26, -.44)
Grid.Parent = game.Workspace
Grid:DefineChannel("wear", {Kind = "UInt8", Default = 0, Indexed = true})
local Layer = PixelGrid.new(Grid, V(-10, -1, -8), P(20, 4))
local Tile, Cell = P(1, 1), V(-9, 0, -8)
local Options = RaycastParams.new()
Options.IncludeBlockGrids = true
local Empty = Layer:GetRevision()
local First = Layer:PlacePixel(Tile, "Stone", Empty)
assert(First == Grid:GetRevision() and First ~= Empty)
Reject(Grid, function() Grid:PlaceBlock(Cell, "Brick", First) end, "Occupied")
Reject(Grid, function() Grid:BreakBlock(Cell, Empty) end, "Conflict")
Reject(Grid, function() Grid:ReplaceBlock(Cell, "Brick", nil) end, "string")
Reject(Grid, function() Layer:BreakPixel(P(-1, 1), First) end, "Bounds")
Reject(Grid, function() Grid:PlaceBlock(Cell + V(1,0,0), "project:missing", First) end)
local Center = Grid:CellToWorld(Cell)
for _, Delta in {V(1,0,0), V(-1,0,0), V(0,1,0), V(0,-1,0), V(0,0,1), V(0,0,-1)} do
	local Offset = Grid:CellToWorld(Cell + Delta) - Center
	local Eye, Cast = Center + Offset * 4, -Offset * 6
	local Hit, Flat = Grid:Raycast(Eye, Cast), Layer:Raycast(Eye, Cast)
	local Other = game.Workspace:Raycast(Eye, Cast, Options)
	assert(Other and Other.Instance == Grid, "missing rotated owner")
	for _, H in {Hit, Flat, Other.GridHit} do
		assert(H.Cell == Cell and H.FaceNormal == Delta and H.AdjacentCell == Cell + Delta, "rotated grid face")
		assert((H.Normal - Offset.Unit).Magnitude < .001 and H.Block.Definition == "Stone")
		assert(not pcall(function() H.AdjacentCell = V(0,0,0) end))
	end
	assert(Flat.Pixel == Tile and Flat.AdjacentPixel == Layer:CellToPixel(Cell + Delta))
	local Placed = Grid:PlaceBlock(Hit.AdjacentCell, "Brick", Hit.Revision)
	Reject(Grid, function() Grid:BreakBlock(Cell, Hit.Revision) end, "Conflict")
	local Front = Grid:Raycast(Eye, Cast)
	assert(Front.Cell == Cell + Delta and Front.Revision == Placed)
	if Delta.Z ~= 0 then assert(Layer:Raycast(Eye, Cast) == nil, "looked through nearer layer") end
	Grid:BreakBlock(Front.Cell, Front.Revision)
end
local Edit = Grid:BeginEdit()
Edit:SetValue(Cell, "wear", 14)
local Worn = Edit:Commit()
local Oriented = Layer:ReplacePixel(Tile, "Stone", Worn, {Up = "+X", Front = "-Z"})
assert(Grid:GetValue(Cell, "wear") == 14 and Oriented ~= Worn)
local Replaced = Grid:ReplaceBlock(Cell, "Brick", Oriented)
assert(Layer:GetValue(Tile, "wear") == 0)
local Cleared = Layer:BreakPixel(Tile, Replaced)
Reject(Grid, function() Grid:BreakBlock(Cell, Cleared) end, "Empty")
Reject(Grid, function() Layer:ReplacePixel(Tile, "Stone", Cleared) end, "Empty")
assert(Layer:GetPixel(Tile) == nil and not Layer:Raycast(Center, V(0,0,1)))
local Initial, Total = Layer:ReplaceRegion(P(0,0), P(20,4), nil, "Stone", Cleared)
assert(Total == 80 and Grid:GetBlock(Cell).Definition == "Stone")
local Next, Changed = Grid:ReplaceRegion(V(-9,-1,-8), V(9,3,-7), "Stone", "Brick", Initial)
assert(Changed == 72 and Layer:GetPixel(P(0,0)).Definition == "Stone")
local Same, None = Layer:ReplaceRegion(P(1,0), P(19,4), "Stone", nil, Next)
assert(None == 0 and Next == Same)
local Final, Removed = Layer:ReplaceRegion(P(0,0), P(20,4), "Brick", nil, Same)
assert(Removed == 72 and not Grid:GetBlock(Cell) and #Layer:ReadRegion().Cells == 8)
Reject(Grid, function() Grid:ReplaceRegion(V(0,0,0), V(32769,1,1), nil, "Brick", Final) end)
Reject(Grid, function() Layer:ReplaceRegion(P(0,0), P(21,4), "Stone", nil, Final) end)
Reject(Grid, function() Grid:ReplaceRegion(V(0,0,0), V(1,1,1), nil, nil, Final) end)
Reject(Grid, function() Layer:ReplaceRegion(P(0,0), P(20,4), "Stone", nil, Next) end, "Conflict")
local Other = Instance.new("BlockGrid")
Other.Parent = game.Workspace
Reject(Other, function() Other:PlaceBlock(V(0,0,0), "Stone", Final) end, "Conflict")
-- A face at the coordinate limit still has a normal. There is no legal neighbor.
Other.CanCollide = false
Other:PlaceBlock(V(1048575,0,0), "Stone", Other:GetRevision())
local Edge = Other:Raycast(V(1048578, .5, .5), V(-4,0,0))
assert(Edge.FaceNormal == V(1,0,0) and Edge.AdjacentCell == nil)
