-- SPDX-License-Identifier: MPL-2.0
-- Authored scalar reference against the documented ODE and TweenService curves;
-- this is not an imported Fusion animation implementation.
local S=require('@game/AnimationStore')
local Scope=Reactive.Scope()
local Goal=Scope:Value(0)
local Outputs,Records={},{}
local Native=S.Lane=='Native'
local Info=TweenInfo.new(.25,Enum.EasingStyle.Quad,Enum.EasingDirection.Out)
for First=1,S.Population,50 do
    for Index=First,math.min(First+49,S.Population) do
        if Native then
            local Source=if Index<=16 then Goal else 0
            Outputs[Index]=if S.Kind=='Spring' then Scope:Spring(Source,3,1) else Scope:Tween(Source,Info)
        else
            Outputs[Index]=Scope:Value(0)
            if Index<=16 then Records[Index]={Position=0,Velocity=0,Start=0,Elapsed=0} end
        end
    end
    task.wait(0)
end
local Gui=Scope:New('ScreenGui',{Name='AnimationGui',Parent=game})
for Index=1,16 do
    Scope:New('TextButton',{
        Name=tostring(Index),Parent=Gui,Size=UDim2.fromOffset(100,20),Position=UDim2.fromOffset(0,(Index-1)*20),Rotation=Outputs[Index],
        Text=Scope:Computed(function(Use) return tostring(math.round(Use(Outputs[Index])*1000)) end),
    })
end
S.Active=false;S.Samples=0
if not Native then
    Scope:Observer(Goal):OnChange(function()
        for _,Record in Records do Record.Start=Record.Position;Record.Elapsed=0 end
        S.Active=true
    end)
end
local Connection=game:GetService('RunService').PreSimulation:Connect(function(Delta)
    if Native or not S.Active then return end
    local Target=Reactive.Peek(Goal);local Settled=true
    local W=2*math.pi*3;local E=math.exp(-W*Delta)
    for Index,Record in Records do
        if S.Kind=='Spring' then
            local Y,V=Record.Position-Target,Record.Velocity
            Record.Position=Target+E*((1+W*Delta)*Y+Delta*V)
            Record.Velocity=E*((1-W*Delta)*V-W*W*Delta*Y)
            local Tolerance=.00001*math.max(1,math.abs(Target))
            if math.abs(Record.Position-Target)<=Tolerance and math.abs(Record.Velocity)<=Tolerance*W then
                Record.Position=Target;Record.Velocity=0
            else Settled=false end
        else
            Record.Elapsed+=Delta
            local Alpha=game:GetService('TweenService'):GetValue(math.min(Record.Elapsed/.25,1),Enum.EasingStyle.Quad,Enum.EasingDirection.Out)
            Record.Position=Record.Start+(Target-Record.Start)*Alpha
            if Record.Elapsed<.25 then Settled=false end
        end
        Outputs[Index]:Set(Record.Position);S.Samples+=1
    end
    S.Active=not Settled
end)
Scope:OnCleanup(function() Connection:Disconnect() end)
S.Goal=Goal
S.Check=function(Final)
    local Target=Reactive.Peek(Goal)
    for Index=1,S.Population do
        local Value=Reactive.Peek(Outputs[Index])
        if Index>16 then assert(Value==0) elseif Final then assert(Value==Target) end
        if Index<=16 then assert(Gui:FindFirstChild(tostring(Index)).Rotation==Value) end
    end
end
S.Command=Scope:Value('None')
Scope:Observer(S.Command):OnChange(function() if Reactive.Peek(S.Command)=='Destroy' then Scope:Destroy();game:SetAttribute('AnimationDestroyed',true) end end)
S.Clear=function() S.Check=nil;S.Goal=nil;S.Command=nil end
game:SetAttribute('AnimationReady',true)
