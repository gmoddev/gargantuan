--!optimize 2
-- SPDX-License-Identifier: MPL-2.0
-- A small single-player gathering game. Components are ordinary Luau functions.
-- Gameplay state belongs to this Script; mounting a new interface preserves it.
local Root = Reactive.Scope()
local RunService = game:GetService("RunService")
local InputService = game:GetService("InputService")
local TweenService = game:GetService("TweenService")
local Workspace = game:GetService("Workspace")
local Palette = {
    Ink = Color3.fromRGB(19, 22, 41), Panel = Color3.fromRGB(34, 40, 69),
    Muted = Color3.fromRGB(181, 192, 225), Paper = Color3.fromRGB(246, 245, 255),
    Mint = Color3.fromRGB(124, 234, 218), Gold = Color3.fromRGB(255, 185, 117),
    Danger = Color3.fromRGB(230, 112, 100),
}
local Health, Energy = Root:Value(75), Root:Value(100)
local Inventory = Root:Value(table.freeze({
    table.freeze({Id = "Tonic", Label = "Field tonic", Quantity = 1}),
}))
local Notices = Root:Value(table.freeze({}))
local Backpack, Settings, ReducedMotion = Root:Value(false), Root:Value(false), Root:Value(false)
local Finished = Root:Value(false)
local Elapsed, NoticeId, Ui = 0, 0, nil
local Notify, MountInterface

local function Count(Id)
    for _, Item in Reactive.Peek(Inventory) do
        if Item.Id == Id then return Item.Quantity end
    end
    return 0
end

local function ChangeItem(Id, Label, Delta)
    local Next, Found = {}, false
    for _, Item in Reactive.Peek(Inventory) do
        if Item.Id == Id then
            Found = true
            if Item.Quantity + Delta > 0 then
                table.insert(Next, table.freeze({Id = Id, Label = Label, Quantity = Item.Quantity + Delta}))
            end
        else table.insert(Next, Item) end
    end
    if not Found and Delta > 0 then table.insert(Next, table.freeze({Id = Id, Label = Label, Quantity = Delta})) end
    Inventory:Set(table.freeze(Next))
end

Notify = function(Text)
    NoticeId += 1
    local Next = table.clone(Reactive.Peek(Notices))
    table.insert(Next, table.freeze({Id = NoticeId, Text = Text, Until = Elapsed + 4}))
    if #Next > 3 then table.remove(Next, 1) end
    Notices:Set(table.freeze(Next))
end

-- These helpers only supply presentation defaults. Native New/Apply own effects.
local function Text(Scope, Parent, Name, Value, Position, Size, FontSize, Color, Wrapped)
    return Scope:New("TextLabel", {
        Name = Name, Parent = Parent, Text = Value, Position = Position, Size = Size,
        TextSize = FontSize or 16, TextColor3 = Color or Palette.Paper,
        TextXAlignment = Enum.TextXAlignment.Left, BackgroundTransparency = 1, TextWrapped = Wrapped == true,
    })
end

local function Button(Scope, Parent, Name, Caption, Position, Size, Activated)
    return Scope:New("TextButton", {
        Name = Name, Parent = Parent, Text = Caption, Position = Position, Size = Size,
        TextSize = 15, TextColor3 = Palette.Ink, BackgroundColor3 = Palette.Mint,
        [Reactive.OnEvent("Activated")] = Activated,
    })
end

local function Meter(Scope, Parent, Name, State, Offset, Color, Compact, Column)
    local function Layout(Small, Wide)
        return Scope:Computed(function(Use) return if Use(Compact) then Small else Wide end)
    end
    Text(Scope, Parent, Name .. "Caption", Scope:Computed(function(Use)
        return Name .. "   " .. tostring(math.floor(Use(State))) .. " / 100"
    end), Layout(UDim2.fromOffset(Column, 3), UDim2.fromOffset(20, Offset)),
        Layout(UDim2.fromOffset(148, 24), UDim2.fromOffset(220, 24)), 14, Palette.Muted)
    local Track = Scope:New("Frame", {
        Name = Name .. "Track", Parent = Parent, Position = Layout(UDim2.fromOffset(Column, 29), UDim2.fromOffset(20, Offset + 28)),
        Size = Layout(UDim2.fromOffset(140, 5), UDim2.new(1, -40, 0, 7)), BackgroundColor3 = Palette.Ink,
    })
    -- Numeric motion stays inside its property bounds; no overshooting color/fraction.
    local Goal = Scope:Computed(function(Use) return math.clamp(Use(State) / 100, 0, 1) end)
    local MotionInfo = Scope:Computed(function(Use)
        return TweenInfo.new(if Use(ReducedMotion) then 0 else .18, Enum.EasingStyle.Quad, Enum.EasingDirection.Out)
    end)
    local Fill = Scope:Tween(Goal, MotionInfo)
    Scope:New("Frame", {Name = Name .. "Fill", Parent = Track, BackgroundColor3 = Color,
        Size = Scope:Computed(function(Use) return UDim2.new(Use(Fill), 0, 1, 0) end)})
end

local function InventoryRow(Scope, Record, Index)
    local Row = Scope:New("Frame", {
        Name = "InventoryRow", BackgroundColor3 = Palette.Ink, Size = UDim2.new(1, 0, 0, 46),
        Position = Scope:Computed(function(Use) return UDim2.fromOffset(0, (Use(Index) - 1) * 54) end),
    })
    Text(Scope, Row, "ItemName", Scope:Computed(function(Use) return Use(Record).Label end),
        UDim2.fromOffset(12, 4), UDim2.new(1, -80, 0, 22), 15)
    Text(Scope, Row, "Quantity", Scope:Computed(function(Use) return "x" .. tostring(Use(Record).Quantity) end),
        UDim2.fromOffset(12, 25), UDim2.fromOffset(70, 16), 12, Palette.Gold)
    Scope:When(Scope:Computed(function(Use) return Use(Record).Id == "Tonic" end), function(Inner)
        return Button(Inner, Row, "UseTonic", "Use", UDim2.new(1, -65, 0, 9), UDim2.fromOffset(55, 28), function()
            if Count("Tonic") == 0 then return end
            Reactive.Batch(function()
                ChangeItem("Tonic", "Field tonic", -1)
                Health:Set(math.min(100, Reactive.Peek(Health) + 35))
            end)
            Notify("Field tonic used. Health restored.")
        end)
    end)
    return Row
end

-- The authored ScreenGui is provisioned once by StarterGui. Each
-- mount owns its display root and a copy of the authored panel. The original
-- stays hidden so removal of this Script also removes the interactive layer.
local Terminal, Page, Row = Root:Value(false), Root:Value(1), Root:Value(1)
local Confirming, Feedback = Root:Value(false), Root:Value("")
local ResetAt = 0
local DisplayNumber = 0
local function OpenTerminal(Open)
    Reactive.Batch(function()
        Backpack:Set(false)
        Settings:Set(false)
        Feedback:Set("")
        Confirming:Set(false)
        Terminal:Set(Open)
    end)
end

local function MountTerminal(Scope, Screen)
    local Shell = Screen.Shell
    local Panel, Dialog = Shell.Console, Shell.Confirm
    -- Read the starting styles and picture from this authored clone before binding.
    local Art = {Panel.Artwork.Image, "asset://5fc90b46dea62a609d0eb06d8608ece6", "asset://2fccb494302f3a4568033729156cdc33"}
    local ActiveTab, InactiveTab = Shell.Gear.BackgroundColor3, Shell.Mission.BackgroundColor3
    local SelectedRow, IdleRow = Panel.First.BackgroundColor3, Panel.Second.BackgroundColor3
    local Accent, Normal = Panel.First.TextColor3, Panel.Second.TextColor3
    DisplayNumber += 1
    print("[Terminal:Display] Mounted PlayerGui.TerminalDisplay", DisplayNumber)
    local function Read(Function)
        return Scope:Computed(Function)
    end
    local function Listen(Control, Callback)
        Scope:Apply(Control, {[Reactive.OnEvent("Activated")] = Callback})
    end
    local function Choose(Tab, Index)
        if Reactive.Peek(Confirming) then return end
        print("[Terminal:Selection] Display, page, row", DisplayNumber, Tab, Index)
        Reactive.Batch(function() Page:Set(Tab) Row:Set(Index) Feedback:Set("") end)
    end
    local Cells = Read(function(Use)
        if Use(Finished) then return 3 end
        for _, Item in Use(Inventory) do if Item.Id == "Amber" then return Item.Quantity end end
        return 0
    end)
    local Names = {
        {"Field tonic", "Amber cell", "Relay kit"},
        {"Gather", "Rest", "Repair"},
        {"Motion", "Interface", "Controls"},
    }
    Scope:Bind(Screen, "Enabled", Terminal)
    Scope:Bind(Dialog, "Visible", Confirming)
    Scope:Bind(Panel, "Visible", Read(function(Use) return not Use(Confirming) end))
    Listen(Shell.Close, function() OpenTerminal(false) end)
    for Index, Tab in {Shell.Gear, Shell.Mission, Shell.Options} do
        Scope:Apply(Tab, {
            Visible = Read(function(Use) return not Use(Confirming) end),
            BackgroundColor3 = Read(function(Use) return if Use(Page) == Index then ActiveTab else InactiveTab end),
            TextColor3 = Read(function(Use) return if Use(Page) == Index then Palette.Ink else Palette.Paper end),
            [Reactive.OnEvent("Activated")] = function() Choose(Index, 1) end,
        })
    end
    for Index, ButtonView in {Panel.First, Panel.Second, Panel.Third} do
        Scope:Apply(ButtonView, {
            Text = Read(function(Use) return Names[Use(Page)][Index] end),
            BackgroundColor3 = Read(function(Use) return if Use(Row) == Index then SelectedRow else IdleRow end),
            TextColor3 = Read(function(Use) return if Use(Row) == Index then Accent else Normal end),
            [Reactive.OnEvent("Activated")] = function() Choose(Reactive.Peek(Page), Index) end,
        })
    end
    local Card = Read(function(Use)
        local Tab, Index = Use(Page), Use(Row)
        local Total = Use(Cells)
        local Repaired = Use(Finished)
        if Tab == 1 then
            if Index == 1 then
                local Quantity = 0
                for _, Item in Use(Inventory) do if Item.Id == "Tonic" then Quantity = Item.Quantity end end
                return {"Field tonic  /  0" .. Quantity, "Restores 35 health", if Quantity > 0 then "Use tonic" else "Empty", 1}
            elseif Index == 2 then
                return {"Amber  /  0" .. (if Repaired then 0 else Total), "Relay power source", "View route", 2}
            end
            return {"Relay kit", if Repaired then "Installed" else "Fit at the north gate", "View gate", 3}
        elseif Tab == 2 then
            if Index == 1 then return {"Collect cells", "Press E near a gold cell", "Return to field", 2} end
            if Index == 2 then return {"Field station", "Rest at the mint block", "Return to field", 1} end
            return {"North gate", if Repaired then "Relay online" else "Bring 3 cells and use E", "Return to field", 3}
        end
        if Index == 1 then return {"Reduced motion", if Use(ReducedMotion) then "Enabled" else "Disabled", "Toggle motion", 3} end
        if Index == 2 then return {"Reload HUD", "Keeps your supplies", "Rebuild interface", 3} end
        return {"WASD   /   E", "Move and interact", "Return to field", 3}
    end)
    Scope:Bind(Panel.Item, "Text", Read(function(Use) return Use(Card)[1] end))
    Scope:Bind(Panel.Detail, "Text", Read(function(Use) return Use(Card)[2] end))
    Scope:Bind(Panel.Artwork, "Image", Read(function(Use) return Art[Use(Card)[4]] end))
    Scope:Bind(Panel.Action, "Text", Read(function(Use)
        return if Use(Feedback) ~= "" then Use(Feedback) else Use(Card)[3]
    end))
    Scope:Bind(Shell.Progress, "Text", Read(function(Use)
        return if Use(Finished) then "RELAY ONLINE    /    Outpost secured" else "NORTH RELAY    /    " .. Use(Cells) .. " of 3 cells"
    end))
    local Fraction = Scope:Tween(Read(function(Use) return Use(Cells) / 3 end), Read(function(Use)
        return TweenInfo.new(if Use(ReducedMotion) then 0 else .24, Enum.EasingStyle.Quad, Enum.EasingDirection.Out)
    end))
    Scope:Bind(Shell.Track.Fill, "Size", Read(function(Use) return UDim2.new(Use(Fraction), 0, 1, 0) end))
    Listen(Panel.Action, function()
        if Reactive.Peek(Confirming) then return end
        local Tab, Index = Reactive.Peek(Page), Reactive.Peek(Row)
        if Tab == 1 then
            if Index == 1 then
                if Count("Tonic") > 0 then Confirming:Set(true) end
            else Choose(2, if Index == 2 then 1 else 3) end
        elseif Tab == 3 and Index == 1 then ReducedMotion:Set(not Reactive.Peek(ReducedMotion))
        elseif Tab == 3 and Index == 2 then
            MountInterface()
            Feedback:Set("HUD restored")
            ResetAt = Elapsed + 1.5
        else OpenTerminal(false) end
    end)
    Listen(Dialog.Cancel, function() Confirming:Set(false) end)
    Listen(Dialog.Accept, function()
        if not Reactive.Peek(Confirming) or Count("Tonic") < 1 then return end
        Reactive.Batch(function()
            ChangeItem("Tonic", "Field tonic", -1)
            Health:Set(math.min(100, Reactive.Peek(Health) + 35))
            Confirming:Set(false)
            Feedback:Set("Tonic used")
        end)
        -- Reactive handlers cannot wait. Expire feedback on the existing clock.
        ResetAt = Elapsed + 1.5
    end)
end

MountInterface = function()
    if Ui then
        Ui:Destroy()
        print("[Terminal:Display] Retired previous display", DisplayNumber)
    end
    Ui = Root:Scope()
    local Scope = Ui
    local Gui = Scope:New("ScreenGui", {Name = "BeaconOutpostInterface", Parent = game, DisplayOrder = 20, Enabled = Scope:Computed(function(Use) return not Use(Terminal) end)})
    local Player = game:GetService("Players"):GetPlayers()[1]
    local Template = Player.PlayerGui.FieldTerminal
    Template.Enabled = false
    local Display = Scope:New("ScreenGui", {Parent = Player.PlayerGui, Name = "TerminalDisplay", DisplayOrder = Template.DisplayOrder})
    Template.Shell:Clone().Parent = Display
    MountTerminal(Scope, Display)
    local ViewSize = Scope:FromProperty(Gui, "AbsoluteSize")
    local Compact = Scope:Computed(function(Use) return Use(ViewSize).X < 1100 end)
    local Hud = Scope:New("Frame", {Name = "FieldCard", Parent = Gui,
        Position = Scope:Computed(function(Use) return UDim2.fromOffset(24, if Use(Compact) then 90 else 24) end),
        Visible = Scope:Computed(function(Use) return not Use(Compact) or (not Use(Backpack) and not Use(Settings)) end),
        Size = Scope:Computed(function(Use)
            return if Use(Compact) then UDim2.fromOffset(320, 42) else UDim2.fromOffset(280, 222)
        end), BackgroundColor3 = Palette.Panel})
    Scope:New("Frame", {Parent = Hud, Size = UDim2.new(1, 0, 0, 3), BackgroundColor3 = Palette.Mint})
    local Heading = Scope:New("Frame", {Parent = Hud, BackgroundTransparency = 1, Size = UDim2.fromOffset(280, 80),
        Visible = Scope:Computed(function(Use) return not Use(Compact) end)})
    Text(Scope, Heading, "Eyebrow", "FIELD STATION / 07", UDim2.fromOffset(20, 14), UDim2.fromOffset(240, 20), 12, Palette.Mint)
    Text(Scope, Heading, "Title", "Beacon Outpost", UDim2.fromOffset(20, 40), UDim2.fromOffset(240, 30), 26)
    Meter(Scope, Hud, "Health", Health, 84, Palette.Mint, Compact, 12)
    Meter(Scope, Hud, "Energy", Energy, 143, Palette.Gold, Compact, 168)
    Text(Scope, Gui, "Objective", Scope:Computed(function(Use)
        if Use(Finished) then return "RELAY ONLINE  /  The outpost is safe." end
        local Amber = 0
        for _, Item in Use(Inventory) do if Item.Id == "Amber" then Amber = Item.Quantity end end
        return "REPAIR THE RELAY  /  Amber cells " .. tostring(Amber) .. " / 3"
    end), UDim2.new(.5, -170, 0, 6), UDim2.fromOffset(340, 40), 16, Palette.Gold)
    -- The standard proximity prompt occupies y = height - 128 .. height - 40.
    local function Footer(X, Width)
        local Position = Scope:Computed(function(Use)
            return UDim2.new(1, X, 1, if Use(Compact) then -36 else -66)
        end)
        local Size = Scope:Computed(function(Use)
            return UDim2.fromOffset(Width, if Use(Compact) then 32 else 42)
        end)
        return Position, Size
    end
    local PackPosition, PackSize = Footer(-242, 102)
    local SettingsPosition, SettingsSize = Footer(-130, 118)
    local DockPosition, DockSize = Footer(-354, 102)
    Button(Scope, Gui, "TerminalToggle", "Terminal [T]", DockPosition, DockSize, function() OpenTerminal(true) end)
    Button(Scope, Gui, "BackpackToggle", "Backpack [B]", PackPosition, PackSize, function()
        Backpack:Set(not Reactive.Peek(Backpack))
    end)
    Button(Scope, Gui, "SettingsToggle", "Settings [P]", SettingsPosition, SettingsSize, function()
        Settings:Set(not Reactive.Peek(Settings))
    end)
    local Help = Text(Scope, Gui, "Help", "WASD move  /  E interact  /  T terminal  /  gather amber and repair",
        UDim2.new(0, 24, 1, -66), UDim2.fromOffset(620, 42), 14, Palette.Paper)
    Help.BackgroundColor3 = Palette.Ink
    Help.BackgroundTransparency = .06
    Scope:Bind(Help, "Visible", Scope:Computed(function(Use) return not Use(Compact) end))

    -- The panel remains mounted while sliding; rows are a keyed Children slot.
    local PanelGoal = Scope:Computed(function(Use)
        if not Use(Backpack) then return UDim2.new(1, 18, 0, 90) end
        return if Use(Compact) then UDim2.fromOffset(24, 90) else UDim2.new(1, -304, 0, 90)
    end)
    local Position = Scope:Spring(PanelGoal, 4, 1)
    Scope:Observer(ReducedMotion):OnChange(function()
        if Reactive.Peek(ReducedMotion) then Position:SetPosition(Reactive.Peek(PanelGoal)) end
    end)
    local Pack = Scope:New("Frame", {Name = "Backpack", Parent = Gui, Position = Position,
        Visible = Scope:Computed(function(Use) return not (Use(Compact) and Use(Settings)) end),
        Size = Scope:Computed(function(Use)
            return if Use(Compact) then UDim2.new(1, -48, 1, -180) else UDim2.fromOffset(280, 290)
        end), BackgroundColor3 = Palette.Panel})
    Text(Scope, Pack, "Title", "FIELD PACK", UDim2.fromOffset(18, 12), UDim2.fromOffset(240, 28), 17, Palette.Mint)
    Text(Scope, Pack, "Description", "Gather nearby amber cells.", UDim2.fromOffset(18, 44), UDim2.fromOffset(240, 22), 13, Palette.Muted)
    local RowHost = Scope:New("Frame", {Parent = Pack, BackgroundTransparency = 1,
        Position = UDim2.fromOffset(18, 84), Size = UDim2.new(1, -36, 1, -100), ClipsDescendants = true})
    local Rows = Scope:Keyed(Inventory, function(Item) return Item.Id end, function(ItemScope, Id, Value, Index)
        local Row = InventoryRow(ItemScope, Value, Index)
        Row.Name = "Item_" .. Id
        return Row
    end)
    Scope:Apply(RowHost, {[Reactive.Children] = Rows})

    local Options = Scope:When(Settings, function(Inner)
        local Panel = Inner:New("Frame", {Name = "Settings", Size = UDim2.fromOffset(340, 234),
            Position = UDim2.new(.5, -170, .5, -117), BackgroundColor3 = Palette.Panel})
        Text(Inner, Panel, "Title", "MAKE YOURSELF AT HOME", UDim2.fromOffset(20, 16), UDim2.fromOffset(300, 32), 17, Palette.Mint)
        Button(Inner, Panel, "ReduceMotion", Inner:Computed(function(Use)
            return "Reduced meter motion: " .. (if Use(ReducedMotion) then "On" else "Off")
        end), UDim2.fromOffset(20, 68), UDim2.fromOffset(300, 36), function()
            ReducedMotion:Set(not Reactive.Peek(ReducedMotion))
        end)
        Button(Inner, Panel, "RecreateInterface", "Rebuild interface / keep progress", UDim2.fromOffset(20, 116), UDim2.fromOffset(300, 36), function()
            MountInterface()
            Notify("Interface replaced. Your pack and progress were retained.")
        end)
        Button(Inner, Panel, "CloseSettings", "Back to the outpost", UDim2.fromOffset(20, 164), UDim2.fromOffset(300, 36), function() Settings:Set(false) end)
        return Panel
    end)
    Scope:New("Frame", {Name = "ConditionalLayer", Parent = Gui, BackgroundTransparency = 1,
        Size = UDim2.fromScale(1, 1), ClipsDescendants = false, [Reactive.Children] = Options})
    local Toasts = Scope:Keyed(Notices, function(Notice) return Notice.Id end, function(Inner, Id, Value, Index)
        local Notice = Inner:New("Frame", {Name = "Notice" .. tostring(Id), BackgroundColor3 = Palette.Ink,
            Position = Inner:Computed(function(Use)
                -- Reserve a single line between the objective and the compact panels.
                if Use(Compact) or Use(Settings) then return UDim2.new(.5, -170, 0, 50) end
                return UDim2.new(.5, -170, 1, -120 - Use(Index) * 42)
            end),
            Visible = Inner:Computed(function(Use)
                return (not Use(Compact) and not Use(Settings)) or Use(Index) == #Use(Notices)
            end),
            Size = UDim2.fromOffset(340, 34)})
        Text(Inner, Notice, "Message", Inner:Computed(function(Use) return Use(Value).Text end),
            UDim2.fromOffset(12, 0), UDim2.fromOffset(316, 34), 13, Palette.Paper)
        return Notice
    end)
    local ToastHost = Scope:New("Frame", {Name = "Notifications", Parent = Gui, Size = UDim2.fromScale(1, 1),
        BackgroundTransparency = 1, ClipsDescendants = false})
    Scope:Apply(ToastHost, {[Reactive.Children] = Toasts})
end

-- World interaction uses the ordinary TweenService, not reactive property claims.
local function WorldPart(Name, Position, Size, Color)
    return Root:New("Part", {Name = Name, Parent = Workspace, Anchored = true,
        CanCollide = true, CanTouch = false, Position = Position, Size = Size, Color = Color})
end
local OldCourse = Workspace:FindFirstChild("CollectionCourse")
if OldCourse then OldCourse:Destroy() end -- replace the copied starter course in Play only
local OldGui = game:FindFirstChild("CollectionGui")
if OldGui then OldGui:Destroy() end
WorldPart("OutpostGround", Vector3.new(0, -.5, 0), Vector3.new(44, 1, 44), Color3.fromRGB(49, 72, 67))
WorldPart("RelayPlinth", Vector3.new(0, .5, -12), Vector3.new(10, 1, 6), Color3.fromRGB(36, 52, 61))
WorldPart("StationRoof", Vector3.new(0, 7, -13), Vector3.new(14, .6, 8), Palette.Ink)
for _, X in {-5, 5} do
    WorldPart("StationColumn", Vector3.new(X, 3.3, -12), Vector3.new(.7, 6, .7), Palette.Panel)
    WorldPart("StationAccent", Vector3.new(X, 5.6, -11.6), Vector3.new(.75, .18, .12), Palette.Mint)
end
for Index = 1, 5 do
    WorldPart("RelayPath" .. tostring(Index), Vector3.new(0, .06, -Index * 1.8),
        Vector3.new(3, .12, 1.3), Color3.fromRGB(98, 117, 112))
end
for _, Corner in {Vector3.new(-17, 0, -17), Vector3.new(17, 0, -17), Vector3.new(-17, 0, 17), Vector3.new(17, 0, 17)} do
    WorldPart("BoundaryMarker", Corner + Vector3.new(0, 1, 0), Vector3.new(.7, 2, .7), Palette.Panel)
    WorldPart("BoundaryCap", Corner + Vector3.new(0, 2.2, 0), Vector3.new(.85, .4, .85), Palette.Gold)
end
local Door = WorldPart("RelayGate", Vector3.new(0, 3, -12), Vector3.new(6, 5, .5), Palette.Gold)
local GateMotion = TweenService:Create(Door, TweenInfo.new(1.1, Enum.EasingStyle.Sine, Enum.EasingDirection.InOut), {
    Position = Vector3.new(0, 8, -12), Color = Palette.Mint,
})
Root:OnCleanup(function() GateMotion:Destroy() end)
local DoorPosition = Root:FromProperty(Door, "Position")
local GateNotified = false
Root:Observer(DoorPosition):OnChange(function()
    if not GateNotified and Reactive.Peek(DoorPosition).Y > 7.9 then
        GateNotified = true
        Notify("Relay gate is open. Welcome home.")
    end
end)
Root:New("ProximityPrompt", {Name = "RepairRelay", Parent = Door, ActionText = "Repair relay", ObjectText = "Outpost gate",
    Enabled = Root:Computed(function(Use) return not Use(Finished) and not Use(Terminal) end),
    MaxActivationDistance = 8, [Reactive.OnEvent("Triggered")] = function()
        if Reactive.Peek(Finished) then return end
        if Count("Amber") < 3 then Notify("Find three amber cells to repair the relay.") return end
        Reactive.Batch(function() ChangeItem("Amber", "Amber cell", -3) Finished:Set(true) end)
        GateMotion:Play()
        Notify("Relay restored. The gate is opening.")
    end})
for Index, Point in {Vector3.new(-9, 1, -2), Vector3.new(8, 1, 4), Vector3.new(-5, 1, 11)} do
    local Cell = WorldPart("AmberCell" .. tostring(Index), Point, Vector3.new(1, 2, 1), Palette.Gold)
    Cell.CanCollide = false
    local Gathered = Root:Value(false)
    Root:New("ProximityPrompt", {Name = "Gather", Parent = Cell, ActionText = "Gather", ObjectText = "Amber cell",
        Enabled = Root:Computed(function(Use) return not Use(Gathered) and not Use(Terminal) end),
        MaxActivationDistance = 6, [Reactive.OnEvent("Triggered")] = function()
            if Reactive.Peek(Gathered) then return end
            if Reactive.Peek(Energy) < 20 then Notify("Catch your breath before gathering.") return end
            Gathered:Set(true)
            Cell.Transparency = 1
            Reactive.Batch(function() ChangeItem("Amber", "Amber cell", 1) Energy:Set(Reactive.Peek(Energy) - 20) end)
            Notify("Amber cell gathered. Check your field pack.")
        end})
end
local Camp = WorldPart("FieldStation", Vector3.new(10, 1, -8), Vector3.new(3, 2, 3), Palette.Mint)
Root:New("ProximityPrompt", {Name = "Rest", Parent = Camp, ActionText = "Rest + terminal", ObjectText = "Field station",
    Enabled = Root:Computed(function(Use) return not Use(Terminal) end),
    MaxActivationDistance = 6, [Reactive.OnEvent("Triggered")] = function()
        Reactive.Batch(function() Health:Set(100) Energy:Set(100) end)
        OpenTerminal(true)
    end})

MountInterface()
Root:Apply(RunService, {[Reactive.OnEvent("PreSimulation")] = function(Delta)
    Elapsed += Delta
    if ResetAt > 0 and Elapsed >= ResetAt then ResetAt = 0 Feedback:Set("") end
    if Reactive.Peek(Energy) < 100 then Energy:Set(math.min(100, Reactive.Peek(Energy) + Delta * 5)) end
    local Current = Reactive.Peek(Notices)
    if #Current > 0 and Current[1].Until <= Elapsed then
        local Next = {}
        for _, Notice in Current do if Notice.Until > Elapsed then table.insert(Next, Notice) end end
        Notices:Set(table.freeze(Next))
    end
end})
-- Scope-owned input Instances retire even when implicit retirement skips user cleanup.
local Controls = Root:New("InputContext", {Name = "OutpostControls", Parent = InputService, Priority = 100, Consume = false})
local function MenuKey(Name, Key, State)
    local Action = Root:New("InputAction", {Name = Name, Parent = Controls,
        [Reactive.OnEvent("Pressed")] = function()
            if State == Terminal then OpenTerminal(not Reactive.Peek(Terminal))
            elseif not Reactive.Peek(Terminal) then State:Set(not Reactive.Peek(State)) end
        end})
    Root:New("InputBinding", {Name = Name .. "Key", Parent = Action, KeyCode = Key, Consume = false})
end
MenuKey("Terminal", Enum.KeyCode.T, Terminal)
MenuKey("Backpack", Enum.KeyCode.B, Backpack)
MenuKey("Settings", Enum.KeyCode.P, Settings)
-- The engine retires all native scopes, owned Instances and animation on Script stop.
print("[Outpost:Gameplay] Ready: gather three amber cells, repair the relay, and return to camp")
