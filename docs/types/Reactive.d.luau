-- SPDX-License-Identifier: MPL-2.0
-- Optional RX4+ language definitions, supplied through Studio's verified
-- STUDIO_LUI_LSP_DEFINITIONS_PATH / SHA256 owner. No runtime registration.
-- Native opaque states do not expose a synthetic payload field. The current
-- Luau external-type syntax has no generic parameters; payload/property/type
-- compatibility therefore remains dynamically checked by the native runtime.
declare extern type ReactiveReadable with
end
declare extern type ReactiveEventKey with
end
declare extern type ReactiveChildrenKey with
end
declare extern type ReactiveValue extends ReactiveReadable with
    Set: (self: ReactiveValue, Value: any) -> ()
end
declare extern type ReactiveTween extends ReactiveReadable with
    Pause: (self: ReactiveTween) -> ()
    Resume: (self: ReactiveTween) -> ()
    Stop: (self: ReactiveTween) -> ()
    SetPosition: (self: ReactiveTween, Position: any) -> ()
    IsAnimating: (self: ReactiveTween) -> boolean
end
declare extern type ReactiveSpring extends ReactiveTween with
    GetVelocity: (self: ReactiveSpring) -> any
    SetVelocity: (self: ReactiveSpring, Velocity: any) -> ()
    AddVelocity: (self: ReactiveSpring, Velocity: any) -> ()
end
declare extern type ReactiveObserver with
    OnChange: (self: ReactiveObserver, Callback: () -> ()) -> (() -> ())
    OnBind: (self: ReactiveObserver, Callback: () -> ()) -> (() -> ())
end
declare extern type ReactiveBinding with
    Disconnect: (self: ReactiveBinding) -> ()
end
declare extern type ReactiveScope with
    Value: (self: ReactiveScope, Initial: any?) -> ReactiveValue
    Computed: (self: ReactiveScope, Processor: ((any) -> any) -> any) -> ReactiveReadable
    Tween: (self: ReactiveScope, Goal: any, Info: any?) -> ReactiveTween
    Spring: (self: ReactiveScope, Goal: any, Frequency: any?, Damping: any?) -> ReactiveSpring
    Scope: (self: ReactiveScope) -> ReactiveScope
    OnCleanup: (self: ReactiveScope, Callback: () -> ()) -> ()
    Destroy: (self: ReactiveScope) -> ()
    Observer: (self: ReactiveScope, State: ReactiveReadable) -> ReactiveObserver
    FromProperty: (self: ReactiveScope, Target: Instance, Property: string) -> ReactiveReadable
    Bind: (self: ReactiveScope, Target: Instance, Property: string, State: ReactiveReadable) -> ReactiveBinding
    New: (self: ReactiveScope, ClassName: string, Properties: {[any]: any}) -> Instance
    Apply: (self: ReactiveScope, Target: Instance, Properties: {[any]: any}) -> Instance
    When: (self: ReactiveScope, Condition: any, Factory: (ReactiveScope) -> any) -> ReactiveReadable
    Keyed: (self: ReactiveScope, Input: any, Selector: (any, number) -> (string | number), Factory: (ReactiveScope, any, ReactiveReadable, ReactiveReadable) -> any) -> ReactiveReadable
    ForValues: (self: ReactiveScope, Input: any, Factory: (ReactiveScope, ReactiveReadable, ReactiveReadable, ReactiveReadable) -> any) -> ReactiveReadable
    ForKeys: (self: ReactiveScope, Input: any, Factory: (ReactiveScope, any, ReactiveReadable) -> any) -> ReactiveReadable
    ForPairs: (self: ReactiveScope, Input: any, Factory: (ReactiveScope, any, ReactiveReadable, ReactiveReadable) -> (any, any)) -> ReactiveReadable
end
declare Reactive: {
    Scope: () -> ReactiveScope,
    Peek: (Value: any) -> any,
    Use: (Value: any) -> any,
    Batch: (Callback: () -> ()) -> (),
    OnEvent: (EventName: string) -> ReactiveEventKey,
    Children: ReactiveChildrenKey,
}
