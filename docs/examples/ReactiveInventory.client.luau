-- SPDX-License-Identifier: MPL-2.0
-- Ordinary function components and an explicit 50-row window over 5000 records.
-- No automatic virtualization, hidden item recycling, or deep mutation tracking.
local Scope=Reactive.Scope()
local Records={}
for Id=1,5000 do Records[Id]=table.freeze({Id=Id,Quantity=1}) end
local Inventory=Scope:Value(table.freeze(Records))
local First=Scope:Value(1)
local Window=Scope:Computed(function(Use)
    local Data,Start=Use(Inventory),Use(First)
    local Result={}
    for Index=Start,math.min(Start+49,#Data) do table.insert(Result,Data[Index]) end
    return table.freeze(Result)
end)
local function InventoryRow(Item,Props)
    return Item:New('TextButton',{
        Name='Item'..tostring(Props.Id),Size=UDim2.fromOffset(200,20),LayoutOrder=Props.Index,
        Position=Item:Computed(function(Use) return UDim2.fromOffset(0,(Use(Props.Index)-1)*20) end),
        Text=Item:Computed(function(Use)
            local Record=Use(Props.Value)
            return 'Item '..tostring(Record.Id)..': '..tostring(Record.Quantity)
        end),
        [Reactive.OnEvent('Activated')]=function()
            local Next=table.clone(Reactive.Peek(Inventory))
            local Previous=Next[Props.Id]
            Next[Props.Id]=table.freeze({Id=Previous.Id,Quantity=Previous.Quantity+1})
            Inventory:Set(table.freeze(Next))
        end,
    })
end
local Rows=Scope:Keyed(Window,function(Record) return Record.Id end,function(Item,Id,Value,Index)
    return InventoryRow(Item,{Id=Id,Value=Value,Index=Index})
end)
local PlayerGui=game:GetService('Players').LocalPlayer.PlayerGui
local Gui=Scope:New('ScreenGui',{Name='ReactiveInventory',Parent=PlayerGui,[Reactive.Children]=Rows})
Scope:New('TextButton',{
    Name='NextPage',Text='Next 25',Position=UDim2.fromOffset(210,0),Size=UDim2.fromOffset(100,30),Parent=Gui,
    [Reactive.OnEvent('Activated')]=function()
        First:Set(if Reactive.Peek(First)+25<=4951 then Reactive.Peek(First)+25 else 1)
    end,
})
