--!strict
--!nolint LocalUnused
--!nolint LocalShadow
local task = nil -- Disable usage of Roblox's task scheduler

--[[
	Creates cleanup tables with access to constructors as methods.
]]

-- ModuleScript path adaptation; see ../README.md.
local Types = require("@game/FusionReference/Types")
local ExternalDebug = require("@game/FusionReference/ExternalDebug")
local merge = require("@game/FusionReference/Utility/merge")

local function scoped(
	...: {[unknown]: unknown}
): any
	local metatable = {__index = merge(false, {}, ...)}
	local scope = setmetatable({}, metatable) :: any
	ExternalDebug.trackScope(scope)
	return scope
end

return (scoped :: any) :: Types.ScopedConstructor
