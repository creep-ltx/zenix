-- hello.lua: a Zenith window in Lua (DESIGN D74; zenith-lua hello.lua)
local zt = require "zt"

local presses = 0
local label = zt.label("Not pressed yet")
local button = zt.button("Press me", function()
    presses = presses + 1
    label:text("Pressed " .. presses .. (presses == 1 and " time" or " times"))
end)
button:default()

zt.window("Hello", zt.vbox(zt.head("Hello, Zenith"), label, button))
zt.run()
