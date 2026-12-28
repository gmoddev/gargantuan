-- SPDX-License-Identifier: MPL-2.0
local Storage = game:GetService("ReplicatedStorage")
local Players = game:GetService("Players")
local People = Players:GetPlayers()
local Pipe, Rpc = Storage.Pipe, Storage.Rpc
local Loose, Aim, AimB = Storage.Loose, Storage.Aim, Storage.AimB

local function Collect(Signal)
	local Packets = {}
	Signal:Connect(Watch(function(...)
		table.insert(Packets,table.pack(...))
	end))
	return Packets
end

local function Received(Packets, Count)
	WaitFor(function() return #Packets >= Count end, "packets " .. Count)
	Frame(5)
	Eq(#Packets,Count,"received")
	return Packets[Count]
end

local function FromClient()
	local Packet = Received(Collect(Pipe.OnServerEvent),1)
	Check(type(Packet[1]) == "table", "peer context")
	return table.unpack(Packet,2,Packet.n)
end

local function FromServer()
	local Packet = Received(Collect(Pipe.OnClientEvent),1)
	return table.unpack(Packet,1,Packet.n)
end

local function Accepted(Ok, Code)
	Eq(Code,"accepted","local admission")
	Eq(Ok,true,"submitted")
end

-- Both programming errors and operational refusals exist. Keep their actual
-- diagnostics in the evidence and send a positive control on the same route.
local function Refused(Call)
	local Ok, Result, Code = pcall(Call)
	if Ok then
		Eq(Result,false,"invalid admission")
		Check(type(Code) == "string")
		Note("refusal",Code)
	else
		local Text = tostring(Result)
		Check(not string.find(Text,"attempt to",1,true), "invalid test call " .. Text)
		Note("raised",string.sub(Text,-48))
	end
end

local function Invalid(Call)
	Refused(Call)
	Accepted(Pipe:TryFireServer("marker"))
end

local function Marker()
	local Packet = table.pack(FromClient())
	Eq(Packet.n,1)
	Eq(Packet[1],"marker","positive control")
end

local function NoRequest()
	local Calls = 0
	Rpc:SetServerHandler(function() Calls += 1 return true end)
	Frame(20)
	Eq(Calls,0,"handler entries")
end

local function Echo()
	Rpc:SetServerHandler(function(_,...) return ... end)
end

local function ReportRows()
	local Tags = game:GetService("Tags")
	for Round = 1,8 do
		WaitFor(function() return Storage.Rows:GetAttribute("Round")==Round end,"round " .. Round)
		Frame(2)
		local Values = {}
		for _, Node in Storage.Rows:GetChildren() do
			Values[Node:GetAttribute("Id")] = {
				Name=Node.Name, Value=Node:GetAttribute("Value"), Marked=Tags:Has(Node,"Mark"),
			}
		end
		Eq(#Values,4)
		Accepted(Pipe:TryFireServer(Round,Values))
	end
end
