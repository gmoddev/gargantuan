--!strict
--!nolint LocalUnused
--!nolint LocalShadow
local task = nil -- Disable usage of Roblox's task scheduler

--[[
	Creates an empty scope with the same metatables as the original scope. Used
	for preserving access to constructors when creating inner scopes.

	This is the public version of the function, which implements external
	debugging hooks.
]]
-- ModuleScript path adaptation; see ../README.md.
local Types = require("@game/FusionReference/Types")
local ExternalDebug = require("@game/FusionReference/ExternalDebug")
local deriveScopeImpl = require("@game/FusionReference/Memory/deriveScopeImpl")

local function deriveScope(...)
	local scope = deriveScopeImpl(...)
	ExternalDebug.trackScope(scope)
	return scope
end

return deriveScope :: Types.DeriveScopeConstructor
