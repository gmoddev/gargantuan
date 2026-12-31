-- Copyright (c) 2026 Team Fireworks
-- SPDX-License-Identifier: MPL-2.0
-- The production server module is loaded by the mixed fixture. Actors provide
-- server-owned poses in place of controller input for these deterministic races.
local V, P = Vector3.new, Vector2.new
local Grid = Instance.new("BlockGrid")
Grid.Name = "Mine"
Grid.CFrame = CFrame.new(4, 7, -2) * CFrame.Angles(0, math.pi / 2, 0)
Grid.Parent = game.Workspace
Grid:Fill(V(-9, 0, -10), V(-6, 2, -7), "Stone")
local Face = PixelGrid.new(Grid, V(-9,0,-8), P(3,2))
local Cell = V(-8, 0, -8)
local Center = Grid:CellToWorld(Cell)
local Into = Center - Grid:CellToWorld(Cell + V(0, 0, 1))
local A, B = {Eye = Center - Into * 5, Allowed = true}, {Eye = Center - Into * 4, Allowed = true}
local Time = 0
local Tool = Mining.new(Grid, {
	Reach = 6, Power = 2, Interval = .2, Hardness = {Stone = 4, Brick = 2},
	Min = V(-9, 0, -10), MaxExclusive = V(-6, 2, -6), Material = "Brick",
	Allowed = function(Actor) return Actor.Allowed end,
	View = function(Actor) return Actor.Eye, Into, Actor.Avatar end,
	Clock = function() return Time end,
})
local function Denied(Actor, Seq, Action, Code)
	local Ticket, Result = Tool:Prepare(Actor, Seq, Action)
	assert(not Ticket and Result == Code, tostring(Result))
end
local First = assert(Tool:Prepare(A, 1, "Mine"))
local Second = assert(Tool:Prepare(B, 1, "Mine"))
assert(Tool:Confirm(B, First) == "Expired")
local Hit, Target, Progress = Tool:Confirm(A, First)
assert(Hit == "Damaged" and Target == Cell and Progress == .5)
assert(Face:GetValue(P(1,0), "wear") == 2)
local Worn = Grid:GetRevision()
assert(Tool:Confirm(A, First) == "Expired" and Tool:Confirm(B, Second) == "Stale")
Denied(A, 1, "Mine", "Duplicate")
Denied(A, 2, "Mine", "Cooldown")
Denied(B, 2, "Other", "BadTool")
assert(Grid:GetRevision() == Worn)

Time += 1
local Last = assert(Tool:Prepare(B, 2, "Mine"))
local Late = assert(Tool:Prepare(A, 3, "Mine"))
assert(Tool:Confirm(B, Last) == "Broken")
assert(Tool:Confirm(A, Late) == "Stale" and not Face:GetPixel(P(1,0)))
assert(Grid:Raycast(A.Eye, Into * 6).Cell == Cell - V(0,0,1), "old collision survived")
Time += 1
local Fill = assert(Tool:Prepare(A, 4, "Place"))
local Rival = assert(Tool:Prepare(B, 3, "Place"))
assert(Tool:Confirm(A, Fill) == "Placed" and Face:GetPixel(P(1,0)).Definition == "Brick")
assert(Tool:Confirm(B, Rival) == "Stale" and not Grid:GetBlock(Cell + V(0,0,1)))
assert(Face:GetValue(P(1,0), "wear") == 0)

Time += 1
local Waiting = assert(Tool:Prepare(A, 5, "Mine"))
local Stop = Instance.new("Part")
Stop.Size = V(1, 1, 1)
Stop.Anchored = true
Stop.Position = Center - Into * 2
Stop.Parent = game.Workspace
assert(Tool:Confirm(A, Waiting) == "NoTarget", "failed to recheck occlusion")
Denied(B, 4, "Mine", "NoTarget")
Stop:Destroy()
Time += 1
A.Eye = Center - Into * 10
Denied(A, 6, "Mine", "NoTarget")
A.Eye = Center - Into * 5
local Ticket = assert(Tool:Prepare(B, 5, "Mine"))
B.Allowed = false
assert(Tool:Confirm(B, Ticket) == "Denied")
Time += 1
Denied(B, 6, "Mine", "Denied")
local Timeout = assert(Tool:Prepare(A, 7, "Mine"))
Time += 3
assert(Tool:Confirm(A, Timeout) == "Expired")
local Leaving = assert(Tool:Prepare(A, 8, "Mine"))
Tool:Forget(A)
assert(Tool:Confirm(A, Leaving) == "Expired")
assert(Face:GetPixel(P(1,0)).Definition == "Brick")
local New = assert(Tool:Prepare(A, 1, "Mine"))
assert(New ~= Leaving and Tool:Confirm(A, New) == "Broken")
Time += 1
local Swap = assert(Tool:Prepare(A, 2, "Replace"))
assert(Tool:Confirm(A, Swap) == "Replaced" and Grid:GetBlock(Cell - V(0,0,1)).Definition == "Brick")
Time += 1
local Prior = Grid:GetRevision()
local OldLife = assert(Tool:Prepare(A, 3, "Mine"))
A.Avatar = Instance.new("Folder")
A.Avatar.Parent = game.Workspace
assert(Tool:Confirm(A, OldLife) == "Stale", "ticket survived a respawn")
Time += 1
local Obstacle = Instance.new("Part")
Obstacle.Size = V(.2, .2, .2)
Obstacle.Anchored = true
Obstacle.Position = Center + V(0, .3, 0)
Obstacle.Parent = game.Workspace
Denied(A, 4, "Place", "Blocked")
assert(Grid:GetRevision() == Prior)
Obstacle:Destroy()
A.Avatar:Destroy()
print("[GridWorkshop:Test] competing miners, occlusion, reach, permissions and generation passed")
