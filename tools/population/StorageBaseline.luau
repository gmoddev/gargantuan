-- Standalone Luau storage experiment. It does not measure EngineStep,
-- native/Luau transitions, persistence, scheduling, or complete population AI.
-- Run each case in a fresh process:
-- luau -O2 tools/population/StorageBaseline.luau -a Columns 100000

local Mode, CountText = ...
local Count = tonumber(CountText)
assert(Mode == "Records" or Mode == "Columns", "[AI:Storage] Mode must be Records or Columns")
assert(Count and Count >= 1 and Count <= 100000 and Count % 1 == 0, "[AI:Storage] Count outside experiment envelope")

local function Measure(Operation)
	local Started = os.clock()
	Operation()
	return (os.clock() - Started) * 1000000
end

local function Memory()
	return gcinfo() * 1024
end

local Before = Memory()
local Store = {}
local Fields = {
	"World", "Id", "Slot", "Generation", "Revision", "OwnershipEpoch", "Template", "Group",
	"Partition", "SchemaVersion", "X", "Y", "Z", "Fidelity", "CharacterSlot", "CharacterGeneration",
}
local Creation = Measure(function()
	if Mode == "Records" then
		Store = table.create(Count)
		for Index = 1, Count do
			Store[Index] = {
				World = 71, Id = Index, Slot = Index, Generation = 1, Revision = 1,
				OwnershipEpoch = 1, Template = 1, Group = Index % 16, Partition = Index % 4,
				SchemaVersion = 1, X = Index, Y = 0, Z = 0, Fidelity = 3,
				CharacterSlot = 0, CharacterGeneration = 0,
			}
		end
	else
		for _, Field in Fields do
			Store[Field] = table.create(Count, 0)
		end
		for Index = 1, Count do
			Store.World[Index] = 71
			Store.Id[Index] = Index
			Store.Slot[Index] = Index
			Store.Generation[Index] = 1
			Store.Revision[Index] = 1
			Store.OwnershipEpoch[Index] = 1
			Store.Template[Index] = 1
			Store.Group[Index] = Index % 16
			Store.Partition[Index] = Index % 4
			Store.SchemaVersion[Index] = 1
			Store.X[Index] = Index
			Store.Fidelity[Index] = 3
		end
	end
end)
local Live = Memory()

local Accesses = math.max(Count, 10000)
local Checksum = 0
local Seed = 17
local RandomLookup = Measure(function()
	if Mode == "Records" then
		for _ = 1, Accesses do
			Seed = (Seed * 48271) % 2147483647
			local Index = Seed % Count + 1
			Checksum += Store[Index].X
		end
	else
		local X = Store.X
		for _ = 1, Accesses do
			Seed = (Seed * 48271) % 2147483647
			local Index = Seed % Count + 1
			Checksum += X[Index]
		end
	end
end)

local Sequential = Measure(function()
	if Mode == "Records" then
		for Index = 1, Count do
			Checksum += Store[Index].Id
		end
	else
		local Id = Store.Id
		for Index = 1, Count do
			Checksum += Id[Index]
		end
	end
end)

local Mutation = Measure(function()
	if Mode == "Records" then
		for Index = 1, Count do
			local Record = Store[Index]
			Record.X += 1
			Record.Revision += 1
		end
	else
		local X, Revision = Store.X, Store.Revision
		for Index = 1, Count do
			X[Index] += 1
			Revision[Index] += 1
		end
	end
end)

-- Clearing fields makes records unreachable. It does not prove GC completion
-- or memory return to the OS. Column retirement must clear every field.
local Removal = Measure(function()
	if Mode == "Records" then
		for Index = 1, Count do
			Store[Index] = nil
		end
	else
		for _, Field in Fields do
			local Column = Store[Field]
			for Index = 1, Count do
				Column[Index] = nil
			end
		end
	end
end)

print(string.format(
	"%s\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%.0f\t%.0f\t%.0f\t%.0f",
	Mode, Count, Accesses, Creation, RandomLookup, Sequential, Mutation, Removal,
	Before, Live, Live - Before, Checksum
))
