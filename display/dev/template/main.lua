-- @NAME@: a Zenith program in Lua, made by zenith-new -l (the guide: /usr/share/doc/zenith-dev/guide.md)
local zt = require "zt"

local presses = 0
local label = zt.label("Not pressed yet")
local button = zt.button("Press me", function()
    presses = presses + 1
    label:text("Pressed " .. presses .. (presses == 1 and " time" or " times"))
end)
button:default()

zt.window("@NAME@", zt.vbox(zt.head("@NAME@"), label, button))
zt.run()
