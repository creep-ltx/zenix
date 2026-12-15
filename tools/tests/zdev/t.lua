-- tools/zdev-test.sh: zenith-lua's module zt: a window, a default button, a repeating timer, quit
local zt = require "zt"
local n = 0
local b = zt.button("Quit", function() print("zdev: pressed after " .. n .. " ticks") zt.quit() end):default()
zt.timer(300, function() n = n + 1 print("zdev: timer " .. n) end, true)
zt.window("Lua test", zt.vbox(zt.label("zenith-lua's test"), b))
print("zdev: window open, theme " .. zt.theme().name .. ", accent " .. string.format("%06x", zt.colour("accent")))
zt.run()
print("zdev: after run")
print(string.format("zdev: floats %.3f", math.pi))
