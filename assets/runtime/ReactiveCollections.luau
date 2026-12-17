-- SPDX-License-Identifier: MPL-2.0
-- Engine-shipped collection policy over the native reactive graph. No component
-- registration, alternative scheduler, or mutation authority is introduced.
return function(Reactive, Native)
    local Methods = {}
    local NaN = {}
    local function Token(Value)
        return if type(Value) == 'number' and Value ~= Value then NaN else Value
    end
    local function Same(A, B)
        return rawequal(A, B) or (type(A) == 'number' and A ~= A and type(B) == 'number' and B ~= B)
    end
    local function Changed(A, B)
        return (type(B) == 'table' and not table.isfrozen(B)) or not Same(A, B)
    end
    local function ValidKey(Key)
        local Kind = type(Key)
        return (Kind == 'string' and #Key <= 256) or
            (Kind == 'number' and Key == Key and math.abs(Key) < math.huge)
    end
    local function Build(Entries, Mode, Read)
        local Result, Seen = {}, {}
        for Index, Entry in Entries do
            local Key, Value
            if Mode == 'Keyed' then
                Key, Value = Index, Read(Entry.OutputValue)
            elseif Mode == 'ForValues' then
                Key, Value = Read(Entry.KeyState), Read(Entry.OutputValue)
            elseif Mode == 'ForKeys' then
                Key, Value = Read(Entry.OutputKey), Read(Entry.ValueState)
            else
                Key, Value = Read(Entry.OutputKey), Read(Entry.OutputValue)
            end
            if Key ~= nil and Value ~= nil then
                assert(ValidKey(Key), '[Reactive:Collection] Invalid mapped key')
                assert(not Seen[Key], '[Reactive:Collection] Duplicate mapped key')
                Seen[Key], Result[Key] = true, Value
            end
        end
        return table.freeze(Result)
    end
    local function Collection(Scope, Input, Factory, Mode, Selector)
        assert(type(Factory) == 'function', '[Reactive:Collection] Expected item factory')
        if Mode == 'Keyed' then assert(type(Selector) == 'function', '[Reactive:Collection] Expected pure key selector') end
        local Inner = Scope:Scope()
        local Manager = {Entries = {}, Active = true}
        -- Register first, so native reverse retirement disposes item scopes
        -- before explicit metadata cleanup. Implicit retirement owns no Lua work.
        Inner:OnCleanup(function() Manager.Active = false; Manager.Entries = {} end)
        local Ok, Output = pcall(function()
            local Shape = Inner:Value({})
            local OutputState = Inner:Computed(function(Use)
                return Build(Use(Shape), Mode, Use)
            end)
            local Snapshot = Inner:Computed(function(Use)
                local Success, Rows = pcall(function()
                    local Data = Use(Input)
                    local Keys = Native.Keys(Data, Mode == 'Keyed')
                    local Rows, Ids = {}, {}
                    for Index, Key in Keys do
                        local Value = Data[Key]
                        local Id = if Mode == 'Keyed' then Selector(Value, Index) else Key
                        if Mode == 'Keyed' then
                            assert(ValidKey(Id), '[Reactive:Collection] Invalid item identity')
                            assert(not Ids[Id], '[Reactive:Collection] Duplicate item identity')
                            Ids[Id] = true
                        end
                        Rows[Index] = {Key = Key, Value = Value, Id = Id}
                    end
                    return Rows
                end)
                return if Success then {Rows = Rows} else {Error = tostring(Rows)}
            end)
            local function Reconcile()
                if not Native.Alive(Inner) then return end
                local View = Reactive.Peek(Snapshot)
                if View.Error then
                    Manager.Error = View.Error; Native.Diagnose(View.Error); return
                end
                local Old, Plan, Used, Created, Updates = Manager.Entries, {}, {}, {}, {}
                local ById, Buckets = {}, {}
                for _, Entry in Old do
                    ById[Entry.Id] = Entry
                    if Mode == 'ForValues' then
                        local Key = Token(Entry.CurrentValue)
                        local Bucket = Buckets[Key]
                        if not Bucket then Bucket = {Next = 1}; Buckets[Key] = Bucket end
                        table.insert(Bucket, Entry)
                    end
                end
                -- Reserve exact-key matches before roaming can consume them.
                for Index, Row in View.Rows do
                    local Entry = ById[Row.Id]
                    if Entry and (Mode ~= 'ForValues' or Same(Entry.CurrentValue, Row.Value)) then
                        Plan[Index], Used[Entry] = Entry, true
                    end
                end
                local Committed = false
                local Success, Error = pcall(function()
                    for Index, Row in View.Rows do
                        local Entry = Plan[Index]
                        if not Entry and Mode == 'ForValues' then
                            local Bucket = Buckets[Token(Row.Value)]
                            if Bucket then
                                while Bucket.Next <= #Bucket and Used[Bucket[Bucket.Next]] do Bucket.Next += 1 end
                                Entry = Bucket[Bucket.Next]
                                if Entry then Bucket.Next += 1 end
                            end
                        end
                        if not Entry then
                            local Item = Inner:Scope()
                            Entry = {Scope = Item, Id = Row.Id, CurrentKey = Row.Key, CurrentValue = Row.Value, CurrentIndex = Index}
                            table.insert(Created, Entry)
                            Entry.ValueState, Entry.IndexState = Item:Value(Row.Value), Item:Value(Index)
                            if Mode == 'ForValues' then
                                Entry.KeyState = Item:Value(Row.Key)
                                Entry.OutputValue = Factory(Item, Entry.ValueState, Entry.KeyState, Entry.IndexState)
                            elseif Mode == 'ForKeys' then Entry.OutputKey = Factory(Item, Row.Key, Entry.IndexState)
                            elseif Mode == 'ForPairs' then
                                Entry.OutputKey, Entry.OutputValue = Factory(Item, Row.Key, Entry.ValueState, Entry.IndexState)
                            else Entry.OutputValue = Factory(Item, Row.Id, Entry.ValueState, Entry.IndexState) end
                            assert(Native.Alive(Item) and Native.Alive(Inner), '[Reactive:Collection] Factory retired its scope')
                        end
                        Plan[Index], Used[Entry] = Entry, true
                        table.insert(Updates, {Entry = Entry, Row = Row, Index = Index,
                            Value = Reactive.Peek(Entry.ValueState), Key = Entry.KeyState and Reactive.Peek(Entry.KeyState),
                            PreviousIndex = Reactive.Peek(Entry.IndexState)})
                    end
                    Reactive.Batch(function()
                        for _, Change in Updates do
                            local Entry, Row = Change.Entry, Change.Row
                            if Changed(Change.Value, Row.Value) then Entry.ValueState:Set(Row.Value) end
                            if Entry.KeyState and not Same(Change.Key, Row.Key) then Entry.KeyState:Set(Row.Key) end
                            if Change.PreviousIndex ~= Change.Index then Entry.IndexState:Set(Change.Index) end
                        end
                    end)
                    Build(Plan, Mode, Reactive.Peek) -- validate before retiring old entries
                    assert(Native.Alive(Inner), '[Reactive:Collection] Collection retired during reconciliation')
                    local Different = #Old ~= #Plan
                    for Index, Entry in Plan do if Old[Index] ~= Entry then Different = true; break end end
                    if Different then Shape:Set(Plan) end
                    Reactive.Peek(OutputState)
                    for _, Change in Updates do
                        local Entry, Row = Change.Entry, Change.Row
                        Entry.Id, Entry.CurrentKey, Entry.CurrentValue, Entry.CurrentIndex = Row.Id, Row.Key, Row.Value, Change.Index
                    end
                    Manager.Entries, Manager.Error, Committed = Plan, nil, true
                    for _, Entry in Old do if not Used[Entry] then Entry.Scope:Destroy() end end
                end)
                if not Success and Native.Alive(Inner) then
                    if not Committed then
                        for _, Change in Updates do
                            if Native.Alive(Change.Entry.Scope) then
                                Change.Entry.ValueState:Set(Change.Value)
                                if Change.Entry.KeyState then Change.Entry.KeyState:Set(Change.Key) end
                                Change.Entry.IndexState:Set(Change.PreviousIndex)
                            end
                        end
                        Shape:Set(Old)
                        for _, Entry in Created do Entry.Scope:Destroy() end
                    end
                    Manager.Error = tostring(Error); Native.Diagnose(Manager.Error)
                end
            end
            Inner:Observer(Snapshot):OnBind(Reconcile)
            if Manager.Error then error(Manager.Error, 0) end
            Reactive.Peek(OutputState) -- initial failure cannot leak an admitted collection
            return OutputState
        end)
        if not Ok then Inner:Destroy(); error(Output, 0) end
        return Output
    end
    function Methods.ForValues(Scope, Input, Factory) return Collection(Scope, Input, Factory, 'ForValues') end
    function Methods.ForKeys(Scope, Input, Factory) return Collection(Scope, Input, Factory, 'ForKeys') end
    function Methods.ForPairs(Scope, Input, Factory) return Collection(Scope, Input, Factory, 'ForPairs') end
    function Methods.Keyed(Scope, Input, Selector, Factory) return Collection(Scope, Input, Factory, 'Keyed', Selector) end
    function Methods.When(Scope, Condition, Factory)
        assert(type(Factory) == 'function', '[Reactive:Collection] Expected conditional factory')
        local View = Scope:Computed(function(Use) return if Use(Condition) then {true} else {} end)
        return Methods.Keyed(Scope, View, function() return 'Content' end, function(Item) return Factory(Item) end)
    end
    return table.freeze(Methods)
end
