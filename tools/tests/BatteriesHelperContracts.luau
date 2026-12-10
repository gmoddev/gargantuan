local Divider = require("../batteries/divider")
local Configuration = require("@std/luau").loadModule("tools/batteries/.config.luau")
local Richterm = require("@batteries/richterm")
local Color = Richterm.combine(Richterm.brightRed, Richterm.dim)
assert(Configuration.luau.languagemode == "nocheck" and Configuration.luau.lint["*"] == false)
assert(Divider() == Color(string.rep("─", 60)))
local Cases = 0
for _, Width in {0, 1, 2, 3, 4, 5, 10, 11, 60, 61, 100} do
    assert(Divider(nil, Width) == Color(string.rep("─", Width)))
    for _, Label in {"", "A", "AB", "ABC", "é", "a─b", "\27[31mX"} do
        local Left = math.floor((Width - #Label - 2) / 2)
        local Right = Left + #Label % 2
        local ExpectedOk, Expected = pcall(function()
            return Color(string.rep("─", Left) .. " " .. Label .. " " .. string.rep("─", Right))
        end)
        local ActualOk, Actual = pcall(Divider, Label, Width)
        assert(ActualOk == ExpectedOk)
        if ExpectedOk then assert(Actual == Expected) end
        Cases += 1
    end
end
print("[Tools:Batteries] helper contracts passed", Cases)
