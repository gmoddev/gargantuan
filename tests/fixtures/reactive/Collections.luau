-- SPDX-License-Identifier: MPL-2.0
-- Matched row implementation; Rebuild is an explicit RX2-style full rebuild
-- control, not a claim about Fusion's collection implementation.
local S=require('@game/CollectionStore')
local Scope=Reactive.Scope()
local Data={}
for Index=1,S.Population do Data[Index]=table.freeze({Id=Index,Quantity=1}) end
local Input=Scope:Value(Data)
local Gui=Scope:New('ScreenGui',{Name='CollectionGui',Parent=game})
local ListScope,Rows,Output
S.Created,S.Dead,S.TextEvaluations,S.Events=0,0,0,0
local function Row(Item,Id,Value,Index)
    S.Created+=1
    Item:OnCleanup(function() S.Dead+=1 end)
    return Item:New('TextButton',{
        Name=tostring(Id),LayoutOrder=Index,Size=UDim2.fromOffset(180,20),
        Position=Item:Computed(function(Use) return UDim2.fromOffset(0,(Use(Index)-1)*20) end),
        Text=Item:Computed(function(Use)
            S.TextEvaluations+=1
            return 'Item '..tostring(Id)..': '..tostring(Use(Value).Quantity)
        end),
        [Reactive.OnEvent('Activated')]=function() S.Events+=1 end,
    })
end
if S.Lane=='Keyed' then
    Output=Scope:Keyed(Input,function(Value) return Value.Id end,Row)
    Scope:Apply(Gui,{[Reactive.Children]=Output})
else
    local function Rebuild()
        if ListScope then ListScope:Destroy() end
        ListScope=Scope:Scope(); Rows={}
        for Index,Record in Data do
            local Item=ListScope:Scope()
            local Button=Row(Item,Record.Id,Item:Value(Record),Item:Value(Index))
            Button.Parent=Gui; Rows[Index]=Button
        end
    end
    Scope:Observer(Input):OnBind(Rebuild)
end
local function Current() return if Output then Reactive.Peek(Output) else Rows end
S.Check=function()
    local CurrentRows=Current()
    assert(#CurrentRows==#Data and #Gui:GetChildren()==#Data)
    for Index,Record in Data do
        local Button=CurrentRows[Index]
        assert(Button.Name==tostring(Record.Id) and Button.Text=='Item '..tostring(Record.Id)..': '..tostring(Record.Quantity))
        assert(Button.LayoutOrder==Index and Button.Parent==Gui and Button.AbsoluteSize==Vector2.new(180,20))
    end
end
S.Previous={}
local function Remember()
    S.Previous={}
    for _,Button in Current() do S.Previous[Button.Name]=Button end
end
Remember()
S.Action=Scope:Value('None')
Scope:Observer(S.Action):OnChange(function()
    local Action=Reactive.Peek(S.Action)
    if Action=='Destroy' then
        Scope:Destroy(); assert(Gui.Destroyed); game:SetAttribute('CollectionDestroyed',true); return
    end
    local Next=table.clone(Data)
    if Action=='Quantity' then
        local R=Next[1]; Next[1]=table.freeze({Id=R.Id,Quantity=R.Quantity+1})
    elseif Action=='Insert' then table.insert(Next,2,table.freeze({Id=S.Population+1,Quantity=1}))
    elseif Action=='Remove' then table.remove(Next,2)
    elseif Action=='Reorder' then
        local Reversed={}; for Index=#Next,1,-1 do table.insert(Reversed,Next[Index]) end; Next=Reversed
    elseif Action=='Partial' then
        for Index=1,math.min(50,#Next) do Next[Index]=table.freeze({Id=10000+Index,Quantity=1}) end
    else error('unknown collection action') end
    Data=Next; Input:Set(Data)
end)
S.CheckReuse=function()
    if S.Lane=='Keyed' then
        for _,Button in Current() do
            local Previous=S.Previous[Button.Name]
            if Previous then assert(Previous==Button,'retained identity changed') end
        end
    end
    Remember()
end
S.Root=Gui
S.Clear=function() S.Check=nil; S.CheckReuse=nil; S.Previous=nil; S.Root=nil; S.Action=nil end
game:SetAttribute('CollectionReady',true)
