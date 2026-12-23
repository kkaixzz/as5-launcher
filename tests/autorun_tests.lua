-- Runs the real autorun script against a fake console (no PS4, no Torbinal):
--   lua5.4 tests/autorun_tests.lua assets/autorun/NGLN00001.lua out.json
-- The fake `tb` has only the functions the script may use, so any other call fails.
local script, out = arg[1], arg[2]
local GAMES = "/data/AS5/library/games.json"
local LOG = "/data/AS5/library/autorun.log"
local pass, fail = 0, 0
local function check(ok, what)
  if ok then pass = pass + 1 else fail = fail + 1; io.write("FAIL ", what, "\n") end
end

local real_print = print
local waited, tries   -- fake seconds spent in tb.wait, reads of /user/app
local function run(folders, opts)
  opts = opts or {}
  local files = { [GAMES] = "OLD" }
  waited, tries = 0, 0
  tb = {
    list = function(p)
      if p == "/user/app" then
        tries = tries + 1
        if tries <= (opts.fail_first or 0) then
          if opts.fail_how == "empty" then return {} end
          if opts.fail_how == "throw" then error("denied") end
          return nil, "EPERM"
        end
      end
      if opts.throw then error("denied") end
      return folders[p]
    end,
    mkdir = function() end,
    wait = function(s) if opts.wait_throws then error("no wait") end waited = waited + s end,
    write = function(p, t)
      if opts.write_fails and p == GAMES then return false end
      files[p] = t
      return true
    end,
  }
  if opts.no_wait then tb.wait = nil end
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
local function has(text, what) return text:find(what, 1, true) ~= nil end

-- sorting, filtering, own ID, leftover folder, external drive, duplicate
local mixed = {
  ["/data"] = { "AS5", "torbinal" },
  ["/user/app"] = { "CUSA07402", "CUSA00419", "NGLN00001", "cusa00001", "CUSA0001", "NPXS2000A", "notes.txt", "CUSA99999" },
  ["/user/app/CUSA07402"] = { "app.pkg", "app.json" },
  ["/user/app/CUSA00419"] = { "app.pkg" },
  ["/user/app/CUSA99999"] = { "app.json" },
  ["/mnt/ext0/user/app"] = { "CUSA00419", "CUSA11111/" },
  ["/mnt/ext0/user/app/CUSA00419"] = { "app.pkg" },
  ["/mnt/ext0/user/app/CUSA11111"] = { "app.pkg" },
}
local good = json({ "CUSA00419", "CUSA07402", "CUSA11111" })
local g, l = run(mixed)
check(g == good, "mixed scan: " .. g)
check(has(l, "3 titles") and has(l, "1 folder(s) without app.pkg"), "mixed log: " .. l)
check(tries == 1 and waited == 0, "no waiting when the first read works")
local f = assert(io.open(out, "wb")); f:write(g); f:close()

-- /user/app fails several times, then works
g, l = run(mixed, { fail_first = 5 })
check(g == good and tries == 6 and waited == 5, "works on try 6")
check(has(l, "try 1 of 20: /user/app returned nil, EPERM") and has(l, "try 5 of 20") and
      has(l, "read on try 6") and has(l, "3 titles"), "every failed try is logged: " .. l)
check(has(l, "compare /data: 2 names") and has(l, "compare /user: returned nil"), "comparison folders are logged")
g, l = run(mixed, { fail_first = 3, fail_how = "throw" })
check(g == good and has(l, "try 3 of 20: /user/app error: ") and has(l, "denied"), "works after errors")
g, l = run(mixed, { fail_first = 3, fail_how = "empty" })
check(g == good and has(l, "try 3 of 20: /user/app returned an empty list"), "works after empty lists")
g = run(mixed, { fail_first = 19 })
check(g == good and tries == 20, "works on the last try")

-- it never works: stops, keeps the old list
g, l = run({})
check(g == "OLD" and tries == 20 and has(l, "try 20 of 20") and has(l, "could not read /user/app"), "tb.list nil keeps the list")
local a = assert(io.open("src/app.cpp", "rb")); local window = tonumber(a:read("*a"):match("WATCH_SECONDS = (%d+)")); a:close()
check(window and window >= waited + 15, "AS5 watches longer than the script tries")
g = run({}, { throw = true })
check(g == "OLD" and tries == 20, "tb.list error keeps the list")
g = run({ ["/user/app"] = {} })
check(g == "OLD" and tries == 20, "empty scan keeps the list")
-- no usable wait: one try only, never a busy loop
g, l = run({}, { no_wait = true })
check(g == "OLD" and tries == 1 and has(l, "tb.wait is missing"), "no tb.wait means one try")
g, l = run({}, { wait_throws = true })
check(g == "OLD" and tries == 1 and has(l, "tb.wait error"), "failing tb.wait means one try")

g, l = run({ ["/user/app"] = { "NGLN00001", "x" } })
check(g == "OLD" and tries == 1 and has(l, "no installed titles"), "only AS5 itself keeps the list")
g = run({ ["/mnt/ext0/user/app"] = { "CUSA00001" } })
check(g == "OLD", "external drive alone is not trusted")
g, l = run(mixed, { write_fails = true })
check(g == "OLD" and has(l, "could not write"), "failed write is logged")

-- the app.pkg check can't be answered: fall back to folder names
g = run({ ["/user/app"] = { "CUSA00002", "CUSA00001" } })
check(g == json({ "CUSA00001", "CUSA00002" }), "unreadable title folders are kept")
g, l = run({ ["/user/app"] = { "CUSA00001" }, ["/user/app/CUSA00001"] = {} })
check(g == json({ "CUSA00001" }) and has(l, "folder names only"), "app.pkg check unsupported")

print("autorun script self-checks (" .. _VERSION .. "): " .. pass .. " passed, " .. fail .. " failed")
os.exit(fail == 0 and 0 or 1)
