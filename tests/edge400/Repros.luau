-- SPDX-License-Identifier: MPL-2.0
-- Auxiliary reductions of plan IDs. These are not counted as additional cases.

-- @034
local A, Seen = Folder(game), {}
local Link = A:GetAttributeChangedSignal("x"):Connect(Watch(function()
	table.insert(Seen, type(A:GetAttribute("x")))
end))
A:SetAttribute("x", false)
A:SetAttribute("x", 0)
A:SetAttribute("x", "0")
Eq(type(A:GetAttribute("x")), "string", "numeric-looking string keeps its type")
Check(#Seen == 3, "stored types " .. table.concat(Seen, ","))
SameList(Seen, {"boolean", "number", "string"}, "typed notifications")
Check(Link.Connected, "observer retained")

-- @049
local Root = Folder(game)
Root.Archivable = true
Folder(Root).Archivable = false
Eq(#Root:Clone():GetChildren(), 0, "excluded child")

-- @076
-- :Server
Pipe:Destroy()
Check(Pipe.Destroyed, "server retired the endpoint")
-- :First
Frame(2)

-- @127
Part(Z)
Eq(workspace:SphereCast(Z, 0.5, V(4,0,0)), nil, "overlap ignored")

-- @152
Part(V(0,-1,0), V(4,2,4))
local Move = workspace:MoveKinematicCapsule(V(0,2,0), 0.5, 2, V(0,-2,0), V(0,-1,0))
Check(Move.HasFloor)
Near(Move.Velocity.Y, 0, 0.001, "floor velocity")

-- @153
Part(V(2,0,0), V(1,6,6))
local Move = workspace:MoveKinematicCapsule(Z, 0.5, 2, V(2,0,1), V(2,0,1))
Check(Move.Collided)
Near(Move.Velocity.X, 0, 0.001, "wall velocity")

-- @199
-- :Author
local Hidden = Folder(workspace, "Hidden")
Folder(Hidden, "HiddenLeaf")
Hidden.Archivable = false
-- :Reopen
Eq(workspace:FindFirstChild("Hidden"), nil, "excluded folder")

-- @254
local A = Terrain:FillBall(Z, Spacing, 1)
local B = Terrain:FillBall(V(96,0,0)*Spacing, Spacing, 2)
Eq(Terminal(A).Status, "Committed", "first brush")
Eq(Terminal(B).Status, "Committed", "second brush")
