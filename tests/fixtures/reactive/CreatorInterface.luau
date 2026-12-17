-- SPDX-License-Identifier: MPL-2.0
-- Same small composed UI in all lanes. Fusion is the pinned graph plus the
-- explicit Engine Instance adapter, not its Roblox-specific Instance package.
-- No animation-kernel comparison is claimed here; RX4 retains that control.
local S = require('@game/ReactiveInterfaceStore')
local Fusion = require('@game/FusionReference/Adapter')
local Native, IsFusion = S.Lane == 'Native', S.Lane == 'Fusion'
local Owner = if Native then Reactive.Scope() elseif IsFusion then Fusion.Scope() else nil
local Model = table.freeze({Health=75, Energy=100, Open=false, Settings=false, Notice='Ready',
    Items=table.freeze({table.freeze({Id='Tonic',Quantity=1})})})
local State = if Owner then Owner:Value(Model) else nil
local Ui, Gui, Rows, Menu, Effects, RowHost, OptionsHost
local RetainedAmber
local Read = if Native then Reactive.Peek elseif IsFusion then Fusion.Peek else function() return Model end
local Flush = if IsFusion then Fusion.Flush else function() end

local function New(Class, Props)
    if Native then return Ui:New(Class, Props) end
    local Object = Instance.new(Class)
    for Key, Value in Props do if Key ~= 'Parent' then Object[Key] = Value end end
    Object.Parent = Props.Parent
    return Object
end
local function Bind(Object, Key, Processor)
    if Native then Ui:Bind(Object, Key, Ui:Computed(function(Use) return Processor(Use(State)) end))
    elseif IsFusion then
        local Derived = Ui:Computed(function(Use) return Processor(Use(State)) end)
        Object[Key] = Fusion.Peek(Derived)
        Fusion.Observe(Ui, Derived, function() Object[Key] = Fusion.Peek(Derived) end)
    else
        local Apply = function() Object[Key] = Processor(Model) end
        table.insert(Effects, Apply); Apply()
    end
end
local function Row(Parent, Id, Quantity, Index)
    local Object = New('TextLabel', {Name='Item_'..Id, Parent=Parent, Text=Id..' x'..tostring(Quantity),
        Position=UDim2.fromOffset(0,(Index-1)*28), Size=UDim2.fromOffset(220,24)})
    return Object
end
local function Reconcile()
    local Data = Read(State)
    local Seen = {}
    for Index, Item in Data.Items do
        local Object = Rows[Item.Id]
        if not Object then Object=Row(RowHost,Item.Id,Item.Quantity,Index); Rows[Item.Id]=Object end
        Object.Text=Item.Id..' x'..tostring(Item.Quantity)
        Object.Position=UDim2.fromOffset(0,(Index-1)*28)
        Seen[Item.Id]=true
    end
    for Id, Object in Rows do if not Seen[Id] then Object:Destroy(); Rows[Id]=nil end end
    if Data.Settings and not Menu then Menu=New('TextButton',{Name='Settings',Parent=OptionsHost,Text='Resume',Size=UDim2.fromOffset(200,40)})
    elseif not Data.Settings and Menu then Menu:Destroy(); Menu=nil end
end
local function Unmount()
    if not Gui then return end
    if Native then Ui:Destroy() else
        if IsFusion then Fusion.Destroy(Ui) end
        Gui:Destroy()
    end
    Gui,Ui,Rows,Menu,Effects,RowHost,OptionsHost=nil,nil,nil,nil,nil,nil,nil
end
local function Mount()
    Unmount()
    Ui=if Native then Owner:Scope() elseif IsFusion then Fusion.Scope() else nil
    Rows,Effects={},{}
    Gui=New('ScreenGui',{Name='CreatorComparisonGui',Parent=game})
    for _, Name in {'Health','Energy'} do
        local Label=New('TextLabel',{Name=Name,Parent=Gui,Size=UDim2.fromOffset(220,24)})
        Bind(Label,'Text',function(Data) return Name..' '..tostring(Data[Name]) end)
        local Fill=New('Frame',{Name=Name..'Fill',Parent=Gui})
        Bind(Fill,'Size',function(Data) return UDim2.new(Data[Name]/100,0,0,8) end)
    end
    local Notice=New('TextLabel',{Name='Notice',Parent=Gui,Size=UDim2.fromOffset(240,24)})
    Bind(Notice,'Text',function(Data) return Data.Notice end)
    local Pack=New('Frame',{Name='Pack',Parent=Gui,Size=UDim2.fromOffset(240,200)})
    Bind(Pack,'Visible',function(Data) return Data.Open end)
    RowHost=New('Frame',{Name='Rows',Parent=Pack,Size=UDim2.fromOffset(240,200)})
    OptionsHost=New('Frame',{Name='Options',Parent=Gui,Size=UDim2.fromOffset(240,200)})
    if Native then
        local Items=Ui:Computed(function(Use) return Use(State).Items end)
        local Mapped=Ui:Keyed(Items,function(Item) return Item.Id end,function(ItemScope,Id,Record,Index)
            local Object=ItemScope:New('TextLabel',{Name='Item_'..Id,Size=UDim2.fromOffset(220,24),
                Text=ItemScope:Computed(function(Use) return Id..' x'..tostring(Use(Record).Quantity) end),
                Position=ItemScope:Computed(function(Use) return UDim2.fromOffset(0,(Use(Index)-1)*28) end)})
            return Object
        end)
        Ui:Apply(RowHost,{[Reactive.Children]=Mapped})
    else Reconcile() end
    local Condition=if Native then Ui:Computed(function(Use) return Use(State).Settings end) else nil
    if Native then
        local Options=Ui:When(Condition,function(Inner)
            return Inner:New('TextButton',{Name='Settings',Text='Resume',Size=UDim2.fromOffset(200,40)})
        end)
        Ui:Apply(OptionsHost,{[Reactive.Children]=Options})
    end
end
local function Update(Round)
    local Replace=Round%4==0
    RetainedAmber=if not Replace then Gui:FindFirstChild('Item_Amber',true) else nil
    -- Normalize replacement work: no lane updates the discarded interface.
    -- Otherwise eager Fusion/imperative delivery would do work native deferred
    -- sinks can coalesce away before Mount retires the old child scope.
    if Replace then Unmount() end
    local Items=if Round%3==0 then {table.freeze({Id='Amber',Quantity=Round})}
        else {table.freeze({Id='Tonic',Quantity=1}),table.freeze({Id='Amber',Quantity=Round})}
    Model=table.freeze({Health=100-Round%50,Energy=100-Round%80,Open=Round%2==1,
        Settings=Round%4<2,Notice='Notice '..tostring(Round),Items=table.freeze(Items)})
    if Native then State:Set(Model) elseif IsFusion then Fusion.Set(State,Model) elseif not Replace then
        for _, Apply in Effects do Apply() end
    end
    Flush()
    if Replace then Mount() elseif not Native then Reconcile() end
end
S.Check=function()
    assert(Gui:FindFirstChild('Health').Text=='Health '..tostring(Model.Health))
    assert(Gui:FindFirstChild('Energy').Text=='Energy '..tostring(Model.Energy))
    assert(Gui:FindFirstChild('Notice').Text==Model.Notice)
    assert(Gui:FindFirstChild('Pack').Visible==Model.Open)
    assert(math.abs(Gui:FindFirstChild('HealthFill').Size.X.Scale-Model.Health/100)<1e-6)
    assert(math.abs(Gui:FindFirstChild('EnergyFill').Size.X.Scale-Model.Energy/100)<1e-6)
    if RetainedAmber then assert(Gui:FindFirstChild('Item_Amber',true)==RetainedAmber,'retained row identity changed') end
    assert((Gui:FindFirstChild('Settings',true)~=nil)==Model.Settings)
    local Expected={}
    for Index, Item in Model.Items do
        local Object=Gui:FindFirstChild('Item_'..Item.Id,true)
        assert(Object and Object.Text==Item.Id..' x'..tostring(Item.Quantity))
        assert(Object.Position.Y.Offset==(Index-1)*28)
        Expected[Item.Id]=true
    end
    for _, Id in {'Tonic','Amber'} do assert((Gui:FindFirstChild('Item_'..Id,true)~=nil)==(Expected[Id]==true)) end
end
local RoundConnection, RetireConnection
local function Destroy()
    RoundConnection:Disconnect(); RetireConnection:Disconnect()
    Unmount()
    if Native then Owner:Destroy() elseif IsFusion then Fusion.Destroy(Owner) end
    State=nil; Model=nil; S.Update=nil; S.Check=nil; S.Destroy=nil
end
Mount()
-- The benchmark's fresh control Scripts may request work, but new scopes and
-- effects must be registered by this creating Script execution. Use the same
-- ordinary captured signal path in every lane, preserving the native guard.
RoundConnection=game:GetAttributeChangedSignal('CreatorComparisonRound'):Connect(function()
    Update(game:GetAttribute('CreatorComparisonRound'))
end)
RetireConnection=game:GetAttributeChangedSignal('CreatorComparisonRetire'):Connect(Destroy)
S.Update=function(Round) game:SetAttribute('CreatorComparisonRound',Round) end
S.Destroy=function() game:SetAttribute('CreatorComparisonRetire',true) end
