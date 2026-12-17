-- SPDX-License-Identifier: MPL-2.0
-- Complete native Instances; Fusion's pinned graph uses an explicit native
-- property/signal adapter, not its Roblox-only Instance construction package.
local S = require('@game/ReactiveInterfaceStore')
local Fusion = require('@game/FusionReference/Adapter')
local Native = S.Lane == 'Native'
local IsFusion = S.Lane == 'Fusion'
local Scope = if Native then Reactive.Scope() elseif IsFusion then Fusion.Scope() else nil
local Connections = {}
local Models, Buttons = {}, {}
S.Events = 0
S.Flush = if IsFusion then Fusion.Flush else function() end
local Start = os.clock()
local Root, Gui
if Native then
    Root = Scope:New('Folder', {Name = 'InterfaceModels', Parent = game})
    Gui = Scope:New('ScreenGui', {Name = 'InterfaceGui', Parent = game})
else
    Root = Instance.new('Folder'); Root.Name = 'InterfaceModels'; Root.Parent = game
    Gui = Instance.new('ScreenGui'); Gui.Name = 'InterfaceGui'; Gui.Parent = game
end
local Creation = os.clock() - Start
for First = 1, S.Population, 50 do
    Start = os.clock()
    for Index = First, math.min(First + 49, S.Population) do
        local Model, Button
        local function Activated()
            S.Events += 1
            Model.Name = tostring(tonumber(Model.Name) + 1)
        end
        if Native then
            Model = Scope:New('Folder', {Name = '0', Parent = Root})
            local Value = Scope:FromProperty(Model, 'Name')
            local Text = Scope:Computed(function(Use) return 'Count: ' .. Use(Value) end)
            Button = Scope:New('TextButton', {
                Text = Text, Size = UDim2.fromOffset(100, 20), Parent = Gui,
                [Reactive.OnEvent('Activated')] = Activated,
            })
        else
            Model = Instance.new('Folder'); Model.Name = '0'; Model.Parent = Root
            Button = Instance.new('TextButton'); Button.Size = UDim2.fromOffset(100, 20); Button.Parent = Gui
            if IsFusion then
                local Value = Scope:Value(Model.Name)
                table.insert(Connections, Model:GetPropertyChangedSignal('Name'):Connect(function()
                    Fusion.Set(Value, Model.Name)
                end))
                local Text = Scope:Computed(function(Use) return 'Count: ' .. Use(Value) end)
                local function Apply() Button.Text = Fusion.Peek(Text) end
                Apply(); Fusion.Observe(Scope, Text, Apply)
            else
                Button.Text = 'Count: ' .. Model.Name
                table.insert(Connections, Model:GetPropertyChangedSignal('Name'):Connect(function()
                    Button.Text = 'Count: ' .. Model.Name
                end))
            end
            table.insert(Connections, Button.Activated:Connect(Activated))
        end
        Models[Index], Buttons[Index] = Model, Button
    end
    Creation += os.clock() - Start
    task.wait(0)
end
S.Update = function(Round)
    for Index = 1, 16 do Models[Index].Name = tostring(Round) end
    S.Flush()
end
S.Check = function(Round)
    for Index = 1, S.Population do
        local Expected = if Index <= 16 then Round else 0
        assert(Models[Index].Name == tostring(Expected))
        assert(Buttons[Index].Text == 'Count: ' .. tostring(Expected), 'delivered text mismatch')
        assert(Buttons[Index].AbsoluteSize == Vector2.new(100, 20), 'native layout did not reconcile')
    end
end
game:SetAttribute('InterfaceCreateSeconds', Creation)
game:SetAttribute('InterfaceReady', true)
while game:GetAttribute('InterfaceAction') ~= 'Destroy' do
    game:GetAttributeChangedSignal('InterfaceAction'):Wait()
end
if Native then Scope:Destroy() else
    for _, Connection in Connections do Connection:Disconnect() end
    if IsFusion then Fusion.Destroy(Scope) end
    Gui:Destroy(); Root:Destroy()
end
for Index = 1, S.Population do assert(Models[Index].Destroyed and Buttons[Index].Destroyed) end
assert(Gui.Destroyed and Root.Destroyed)
S.Update, S.Check, S.Flush = nil, nil, nil
game:SetAttribute('InterfaceDestroyed', true)
