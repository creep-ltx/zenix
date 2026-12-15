-- canvas.lua: drawing of one's own in a kit window (DESIGN D74; zenith-lua canvas.lua). paint gets only the part
-- to draw; a click asks for just the new dot's square (redraw with a rectangle), never the whole canvas.
local zt = require "zt"

local dots = {}
local r = zt.px(1)
local label = zt.label("Click to draw"):grow()
local canvas
canvas = zt.canvas(zt.px(80), zt.px(50), function(c, x, y, w, h)
    c:rect(x, y, w, h, "field")
    local gw, gh = c:dimensions()
    for gx = 0, gw, zt.px(8) do c:rect(gx, y, 1, h, "border") end
    for gy = 0, gh, zt.px(8) do c:rect(x, gy, w, 1, "border") end
    for _, d in ipairs(dots) do c:rect(d[1] - r, d[2] - r, 2 * r, 2 * r, "accent") end
end, function(c, e)
    if e.kind ~= "press" then return false end
    dots[#dots + 1] = { e.x, e.y }
    c:redraw(e.x - r, e.y - r, 2 * r, 2 * r)
    label:text(#dots .. (#dots == 1 and " dot" or " dots"))
    return true
end)
local clear = zt.button("Clear", function() dots = {}; canvas:redraw(); label:text("Click to draw") end)
zt.window("Canvas", zt.vbox(canvas, zt.hbox(label, clear):fill()))
zt.run()
