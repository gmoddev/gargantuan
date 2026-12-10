local Richterm = require("@batteries/richterm")
local Color = Richterm.combine(Richterm.brightRed, Richterm.dim)

return function(Label: string?, Length: number?): string
	local Width = Length or 60
	local Result
	if Label then
		local Left = math.floor((Width - #Label - 2) / 2)
		local Right = Left + (#Label % 2)
		Result = string.rep("─", Left) .. " " .. Label .. " " .. string.rep("─", Right)
	else
		Result = string.rep("─", Width)
	end
	return Color(Result)
end
