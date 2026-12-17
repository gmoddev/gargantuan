-- SPDX-License-Identifier: MPL-2.0
local Scope=Reactive.Scope()
local Expanded=Scope:Value(false)
local SizeGoal=Scope:Computed(function(Use)
    return if Use(Expanded) then UDim2.fromOffset(260,70) else UDim2.fromOffset(200,50)
end)
local AngleGoal=Scope:Computed(function(Use) return if Use(Expanded) then 10 else 0 end)
local Size=Scope:Spring(SizeGoal,4,1)
local Angle=Scope:Tween(AngleGoal,TweenInfo.new(.25,Enum.EasingStyle.Quad,Enum.EasingDirection.Out))
local Gui=Scope:New('ScreenGui',{
    Name='ReactiveMotion',Parent=game:GetService('Players').LocalPlayer.PlayerGui,
})
Scope:New('TextButton',{
    Name='Expand',Parent=Gui,Size=Size,Rotation=Angle,
    Text=Scope:Computed(function(Use) return if Use(Expanded) then 'Expanded' else 'Expand' end),
    [Reactive.OnEvent('Activated')]=function() Expanded:Set(not Reactive.Peek(Expanded)) end,
})
-- The creating Script owns the animation states, Instances and bindings.
