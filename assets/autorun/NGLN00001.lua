-- AS5-AUTORUN-SCRIPT v2
-- Tells AS5 which games are really installed. Torbinal (by Po) runs this file
-- by itself every time AS5 starts: /data/torbinal/autorun/NGLN00001.lua
-- AS5 installs and updates it. Remove the first line to keep your own version.
-- Based on Po's example script. Uses only tb.list, tb.mkdir, tb.write, print,
-- and tb.wait, which the Lua pack's own welcome.lua uses.

local OWN_ID = "NGLN00001"
local GAMES = "/data/AS5/library/games.json"
local LOG = "/data/AS5/library/autorun.log"
local ROOTS = { "/user/app", "/mnt/ext0/user/app", "/mnt/ext1/user/app" }
local TRIES = 20   -- AS5 watches games.json for longer than this (WATCH_SECONDS)
local PAUSE = 1    -- seconds between tries

local log = {}
local function note(text) log[#log + 1] = text end
local function say(text)
  print("AS5 autorun: " .. text)
  note(text)
end
local function save_log()
  pcall(tb.write, LOG, table.concat(log, "\n") .. "\n")
end

-- Names in a folder, or nil and what tb.list answered.
local function list(path)
  local ok, names, extra = pcall(tb.list, path)
  if ok and type(names) == "table" then return names end
  local why = (ok and "returned " or "error: ") .. tostring(names)
  if extra ~= nil then why = why .. ", " .. tostring(extra) end
  return nil, why
end

local function pause()
  if type(tb.wait) ~= "function" then
    note("tb.wait is missing, not trying again")
    return false
  end
  local ok, err = pcall(tb.wait, PAUSE)
  if not ok then note("tb.wait error: " .. tostring(err)) end
  return ok
end

-- Other folders, to tell "no access yet" from "tb.list does not work".
local function compare_folders()
  for _, path in ipairs({ "/", "/data", "/user" }) do
    local names, why = list(path)
    note("  compare " .. path .. ": " .. (names and (#names .. " names") or why))
  end
end

-- /user/app may not be readable yet right after AS5 starts, so try for a while.
local function read_user_app()
  for try = 1, TRIES do
    local names, why = list(ROOTS[1])
    if names and #names > 0 then
      note("/user/app read on try " .. try .. ", " .. #names .. " names")
      return names
    end
    note("try " .. try .. " of " .. TRIES .. ": /user/app " .. (why or "returned an empty list"))
    if try == 1 then
      print("AS5 autorun: /user/app not readable yet, trying again")
      compare_folders()
    end
    save_log()
    if try == TRIES or not pause() then break end
  end
  compare_folders()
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
  local first = read_user_app()
  if not first then return nil end
  local found, no_pkg, saw_pkg = {}, {}, false
  for i, root in ipairs(ROOTS) do
    local names = i == 1 and first or list(root)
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
  note("script v2 started")
  save_log()
  local ids = installed_ids()
  if not ids then
    say("could not read /user/app, games.json left as it was")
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
  save_log()
end

run()
