-- form.lua: a settings page (DESIGN D74; zenith-lua form.lua): a group of controls, Apply and Revert, the values in
-- ~/.config/form-example/settings as "setting value" lines (the same file as the C example's)
local zt = require "zt"

local home = os.getenv("HOME") or "/"
local path = home .. "/.config/form-example/settings"
local sound = zt.check("Play sounds", true)
local big = zt.check("Big icons", false)
local sizes = { zt.radio("Small", 1, false), zt.radio("Medium", 1, true), zt.radio("Large", 1, false) }
local volume = zt.slider(0, 100, 50):fill()
local name = zt.field("Amiga"):fill()
local note = zt.label(""):grow():dim()

local function load()
    local v = { sound = "yes", ["big-icons"] = "no", size = "1", volume = "50", name = "Amiga" }
    local f = io.open(path)
    if f then
        for line in f:lines() do
            local k, val = line:match("^(%S+)%s+(.*)$")
            if k and not k:match("^#") then v[k] = val end
        end
        f:close()
    end
    sound:set(v.sound == "yes")
    big:set(v["big-icons"] == "yes")
    for i, r in ipairs(sizes) do r:set(i - 1 == tonumber(v.size) % 3) end
    volume:set(tonumber(v.volume) or 50)
    name:text(v.name)
end
local function apply()
    os.execute("mkdir -p '" .. home .. "/.config/form-example'")
    local f, err = io.open(path, "w")
    if not f then note:text(err); return end
    local size = 0
    for i, r in ipairs(sizes) do if r:value() then size = i - 1 end end
    f:write("# form-example's settings\n", "sound ", sound:value() and "yes" or "no", "\n",
            "big-icons ", big:value() and "yes" or "no", "\n", "size ", size, "\n",
            "volume ", volume:value(), "\n", "name ", name:value(), "\n")
    f:close()
    note:text("Saved")
end

local group = zt.group(zt.head("Example settings"), sound, big, zt.label("Window size"),
                       zt.hbox(sizes[1], sizes[2], sizes[3]), zt.label("Volume"), volume, zt.label("Name"), name):fill()
load()
zt.window("Form", zt.vbox(group, zt.hbox(note, zt.button("Revert", function() load(); note:text("Reverted") end),
                                         zt.button("Apply", apply):default()):fill()))
zt.run()
