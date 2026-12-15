-- list.lua: a list with a field, Add and Remove (DESIGN D74; zenith-lua list.lua)
local zt = require "zt"

local names = { "Amiga 500", "Amiga 1200", "Amiga 3000", "Amiga 4000" }
local status = zt.label(""):dim():fill()
local list
local function count() status:text(#names .. " names") end
list = zt.list(names, function(l) status:text("Chosen: " .. names[l:value()]) end)
local field
local function add()
    local t = field:value()
    if t == "" then return end
    names[#names + 1] = t
    list:items(names)
    list:set(#names)
    field:text("")
    count()
end
field = zt.field("", add):grow()
local function remove()
    local i = list:value()
    if not i then return end
    table.remove(names, i)
    list:items(names)
    count()
end
count()
zt.window("List", zt.vbox(list, zt.hbox(field, zt.button("Add", add):default(), zt.button("Remove", remove)):fill(), status))
zt.run()
