-- SPDX-License-Identifier: MPL-2.0
local function GridParams()
	local Params = RaycastParams.new()
	Params.IncludeBlockGrids = true
	return Params
end

local function Down(Owner, At)
	return Owner:Raycast(At + V(0,5,0), V(0,-10,0), GridParams())
end

local function ChannelGrid()
	local G = Grid()
	G:DefineChannel("mark", {Kind="UInt8", Default=0, Indexed=true, OnCopy="Value"})
	return G
end

local function Along(X)
	return V(X, 0, 0)
end

local function PutRow(G, Values)
	local Edit = G:BeginEdit()
	for Index, Value in Values do
		if Value > 0 then
			Edit:SetBlock(Along(Index-1), "Stone")
			Edit:SetValue(Along(Index-1), "mark", Value)
		end
	end
	Edit:Commit()
end

local function Row(G, Values)
	for Index, Expected in Values do
		local Cell = Along(Index-1)
		if Expected == 0 then
			Eq(G:GetBlock(Cell), nil, "air " .. Index)
		else
			Eq(G:GetBlock(Cell).Definition, "Stone", "geometry " .. Index)
			Eq(G:GetValue(Cell, "mark"), Expected, "state " .. Index)
		end
	end
end

local function Scan(Cursor, Revision)
	local Cells = {}
	for PageIndex = 1, 100 do
		local Page = Cursor:Step(2)
		Eq(Page.Revision, Revision, "cursor view")
		for _, Cell in Page.Cells do table.insert(Cells, Cell) end
		if Page.Status == "Complete" then return Cells end
		Eq(Page.Status, "More", "cursor continuation")
	end
	error("unexpectedly long scan")
end

local function Roster(Data)
	local Scope = Reactive.Scope()
	local Root = Scope:New("ScreenGui", {Parent=game})
	Scope:New("UIListLayout", {Parent=Root})
	local List = Scope:Value(Data)
	local Rows = Scope:Keyed(List, function(Value) return Value.Id end, function(Item, Id, Value, Index)
		return Item:New("TextButton", {
			Name=Id, LayoutOrder=Index, Size=UDim2.fromOffset(90, 30),
			Text=Item:Computed(function(Use) return Use(Value).Label end),
		})
	end)
	Scope:Apply(Root, {[Reactive.Children]=Rows})
	Frame(2)
	return Scope, Root, List
end

local function Starter(Name, Reset)
	local Root = New("ScreenGui", nil, Name)
	Root.ResetOnSpawn = Reset
	Root.Archivable = true
	local Button = New("TextButton", Root, "Child")
	Button.Text = "template"
	Button.Archivable = true
	Root.Parent = game:GetService("StarterGui")
	return Root
end

local function Join()
	local Users = {}
	local Count = Observe(game:GetService("Players").PlayerAdded, function(Player)
		Check(Player.PlayerGui ~= nil, "provisioned at join")
		table.insert(Users, Player)
	end)
	Action("Players")
	Eq(Count(), 2, "two owners")
	return Users[1], Users[2]
end
