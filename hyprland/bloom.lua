-- bloom-shell: Hyprland rules and possible keybinds for this shell.
-- Loaded from ~/.config/hypr/hyprland.lua (see the "bloom" block there). Edit here, then `hyprctl reload`.

local ROOT = (debug.getinfo(1, "S").source:match("^@(.*)/hyprland/[^/]*$")) or (os.getenv("HOME") .. "/Projects/bloom-shell")
local E = ROOT .. "/build/bloom"   -- the shell binary (also acts as its own CLI)

-- The shell's layers and windows (blur, animations, floating windows): hyprland/surfaces.lua.
do
    local ok, err = pcall(dofile, ROOT .. "/hyprland/surfaces.lua")
    if not ok then print("bloom surfaces: " .. tostring(err)) end
end

------------------------------------------------------------------------------------------------------------------
-- Keybinds: all of them (the shell's, the apps', windows, workspaces, media...) are one table that Tools > Keybinds edits.
-- See hyprland/binds.lua. Your own Lua binds can still go in hypr/custom/keybinds.lua.
------------------------------------------------------------------------------------------------------------------
do
    local ok, err = pcall(dofile, ROOT .. "/hyprland/binds.lua")
    if not ok then print("bloom keybinds: " .. tostring(err)) end
end

-- Window rules made in Settings > Hyprland > Rules: a table (~/.config/hypr/windowrules.tsv). See hyprland/rules.lua.
do
    local ok, err = pcall(dofile, ROOT .. "/hyprland/rules.lua")
    if not ok then print("bloom rules: " .. tostring(err)) end
end
-- (Loaded after the rules of the shell's own windows above: the last rule that matches wins, so a rule made here can change what they set, like the blur.)

-- Start the shell with the session.
hl.on("hyprland.start", function()
    hl.exec_cmd(ROOT .. "/build/bloom")
end)

-- Settings that only make sense on one machine go in hyprland/local.lua (not in git): this file is the same for everybody.
do
    local path = ROOT .. "/hyprland/local.lua"
    local f = io.open(path, "r")
    if f then
        f:close()
        local ok, err = pcall(dofile, path)
        if not ok then print("bloom: " .. tostring(err)) end
    end
end

-- Options saved from the Hyprland page of the settings (the same files end4-pC writes). hyprland.lua of end4-pC already
-- requires them; if yours does not, they are loaded here.
do
    local home = os.getenv("HOME")
    local f = io.open(home .. "/.config/hypr/hyprland.lua", "r")
    local main = f and f:read("*a") or ""
    if f then f:close() end
    if not main:find("shellOverrides", 1, true) then
        for _, name in ipairs({"main", "animations"}) do
            local path = home .. "/.config/hypr/hyprland/shellOverrides/" .. name .. ".lua"
            local o = io.open(path, "r")
            if o then
                o:close()
                local ok, err = pcall(dofile, path)
                if not ok then print("bloom: " .. tostring(err)) end
            end
        end
    end
end
