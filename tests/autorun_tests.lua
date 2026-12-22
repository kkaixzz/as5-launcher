-- Runs the real autorun script against a fake console (no PS4, no Torbinal):
--   lua5.4 tests/autorun_tests.lua assets/autorun/NGLN00001.lua out.json
-- The fake `tb` has only the functions Po's example uses, so any other call fails.
local script, out = arg[1], arg[2]
local GAMES = "/data/AS5/library/games.json"
local LOG = "/data/AS5/library/autorun.log"
local pass, fail = 0, 0
local function check(ok, what)
  if ok then pass = pass + 1 else fail = fail + 1; io.write("FAIL ", what, "\n") end
end

local real_print = print
local function run(folders, opts)
  opts = opts or {}
  local files = { [GAMES] = "OLD" }
  tb = {
    list = function(p) if opts.throw then error("denied") end return folders[p] end,
    mkdir = function() end,
    write = function(p, t)
      if opts.write_fails and p == GAMES then return false end
      files[p] = t
      return true
    end,
  }
  print = function() end
  local ok, err = pcall(dofile, script)
  print = real_print
  check(ok, "script error: " .. tostring(err))
  return files[GAMES], files[LOG] or ""
end
local function json(ids)
  local r = {}
  for i, id in ipairs(ids) do r[i] = '{"title_id":"' .. id .. '","installed":true}' end
  return '{"format":"as5-games-v1","source":"Torbinal","games":[' .. table.concat(r, ",") .. "]}\n"
end

-- sorting, filtering, own ID, leftover folder, external drive, duplicate
local mixed = {
  ["/user/app"] = { "CUSA07402", "CUSA00419", "NGLN00001", "cusa00001", "CUSA0001", "NPXS2000A", "notes.txt", "CUSA99999" },
  ["/user/app/CUSA07402"] = { "app.pkg", "app.json" },
  ["/user/app/CUSA00419"] = { "app.pkg" },
  ["/user/app/CUSA99999"] = { "app.json" },
  ["/mnt/ext0/user/app"] = { "CUSA00419", "CUSA11111/" },
  ["/mnt/ext0/user/app/CUSA00419"] = { "app.pkg" },
  ["/mnt/ext0/user/app/CUSA11111"] = { "app.pkg" },
}
local g, l = run(mixed)
check(g == json({ "CUSA00419", "CUSA07402", "CUSA11111" }), "mixed scan: " .. g)
check(l:find("3 titles", 1, true) and l:find("1 folder(s) without app.pkg", 1, true), "mixed log: " .. l)
local f = assert(io.open(out, "wb")); f:write(g); f:close()

-- failures keep the old list
g, l = run({})
check(g == "OLD" and l:find("could not list", 1, true), "tb.list nil keeps the list")
g = run({}, { throw = true })
check(g == "OLD", "tb.list error keeps the list")
g, l = run({ ["/user/app"] = {} })
check(g == "OLD" and l:find("no installed titles", 1, true), "empty scan keeps the list")
g = run({ ["/user/app"] = { "NGLN00001", "x" } })
check(g == "OLD", "only AS5 itself keeps the list")
g = run({ ["/mnt/ext0/user/app"] = { "CUSA00001" } })
check(g == "OLD", "external drive alone is not trusted")
g, l = run(mixed, { write_fails = true })
check(g == "OLD" and l:find("could not write", 1, true), "failed write is logged")

-- the app.pkg check can't be answered: fall back to folder names
g = run({ ["/user/app"] = { "CUSA00002", "CUSA00001" } })
check(g == json({ "CUSA00001", "CUSA00002" }), "unreadable title folders are kept")
g, l = run({ ["/user/app"] = { "CUSA00001" }, ["/user/app/CUSA00001"] = {} })
check(g == json({ "CUSA00001" }) and l:find("folder names only", 1, true), "app.pkg check unsupported")

print("autorun script self-checks (" .. _VERSION .. "): " .. pass .. " passed, " .. fail .. " failed")
os.exit(fail == 0 and 0 or 1)
