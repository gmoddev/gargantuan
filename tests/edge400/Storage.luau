-- SPDX-License-Identifier: MPL-2.0
local Stores = game:GetService("DataStoreService")
local Bytes = Stores:GetKeyValueStore("Fixture")
local Docs = Stores:GetDocumentStore("Fixture")
local Buf = buffer.fromstring

local function Poll(Operation, Expected)
	for _ = 1, 1500 do
		local Result = Operation:Poll()
		if Result.Status ~= "Pending" then
			if Expected then Eq(Result.Status, Expected, "operation") end
			return Result
		end
		Frame()
	end
	error("local provider did not finish")
end

local function Read(Store, Key)
	local Record = Poll(Store:GetAsync(Key), "Ok").Record
	Eq(Record.Key, Key, "key")
	return Record
end

local function Put(Store, Key, Value, Revision)
	local Result = Poll(Store:PutAsync(Key, Value, Revision), "Ok")
	Check(type(Result.Revision) == "string" and string.match(Result.Revision, "^[1-9]%d*$"), "revision")
	return Result.Revision
end

local function Missing(Store, Key)
	Poll(Store:GetAsync(Key), "Missing")
end

local function BadDocument(Value)
	local Why = Reject(function() Docs:PutAsync("bad", Value) end)
	Note("denied", Why)
	Missing(Docs, "bad")
end
