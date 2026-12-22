-- AS5-AUTORUN-SCRIPT v1
-- Tells AS5 which games are really installed. Torbinal (by Po) runs this file
-- by itself every time AS5 starts: /data/torbinal/autorun/NGLN00001.lua
-- AS5 installs and updates it. Remove the first line to keep your own version.
-- Based on Po's example script. Uses only tb.list, tb.mkdir, tb.write, print.

local OWN_ID = "NGLN00001"
local GAMES = "/data/AS5/library/games.json"
local LOG = "/data/AS5/library/autorun.log"
local ROOTS = { "/user/app", "/mnt/ext0/user/app", "/mnt/ext1/user/app" }

local log = {}
local function say(text)
  print("AS5 autorun: " .. text)
  log[#log + 1] = text
end

-- Names in a folder, or nil when Torbinal cannot read it.
local function list(path)
  local ok, names = pcall(tb.list, path)
  if ok and type(names) == "table" then return names end
  return nil
end

local function clean(name)
  return (tostring(name):gsub("/+$", ""))
end

-- true or false when the folder can be read, nil when it cannot.
local function has_app_pkg(folder)
  local names = list(folder)
  if not names then return nil end
  for _, name in ipairs(names) do
    if clean(name):lower() == "app.pkg" then return true end
  end
  return false
end

local function installed_ids()
  local found, no_pkg, saw_pkg = {}, {}, false
  for i, root in ipairs(ROOTS) do
    local names = list(root)
    if not names and i == 1 then return nil end
    for _, name in ipairs(names or {}) do
      local id = clean(name)
      if id:match("^[A-Z][A-Z][A-Z][A-Z]%d%d%d%d%d$") and id ~= OWN_ID then
        local pkg = has_app_pkg(root .. "/" .. id)
        if pkg then saw_pkg = true end
        if pkg == false then no_pkg[#no_pkg + 1] = id else found[id] = true end
      end
    end
  end
  -- No app.pkg seen anywhere means the check itself does not work here, so
  -- trust the folder names instead of dropping every game.
  if #no_pkg > 0 and not saw_pkg then
    say("app.pkg check not possible, using folder names only")
    for _, id in ipairs(no_pkg) do found[id] = true end
  elseif #no_pkg > 0 then
    say(#no_pkg .. " folder(s) without app.pkg ignored")
  end
  local ids = {}
  for id in pairs(found) do ids[#ids + 1] = id end
  table.sort(ids)
  return ids
end

local function run()
  pcall(tb.mkdir, "/data/AS5")
  pcall(tb.mkdir, "/data/AS5/library")
  local ids = installed_ids()
  if not ids then
    say("could not list /user/app, games.json left as it was")
  elseif #ids == 0 then
    say("no installed titles found, games.json left as it was")
  else
    local rows = {}
    for i, id in ipairs(ids) do
      rows[i] = '{"title_id":"' .. id .. '","installed":true}'
    end
    local json = '{"format":"as5-games-v1","source":"Torbinal","games":['
      .. table.concat(rows, ",") .. "]}\n"
    local ok, result = pcall(tb.write, GAMES, json)
    if ok and result then
      say("games.json written, " .. #ids .. " titles")
    else
      say("could not write games.json: " .. tostring(result))
    end
  end
  pcall(tb.write, LOG, table.concat(log, "\n") .. "\n")
end

run()
