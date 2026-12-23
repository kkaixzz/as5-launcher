# AS5 installed games list

A normal PS4 app can't look inside `/user/app`, so AS5 can't see by itself which games are installed. Torbinal (the in-game terminal by Po) can. AS5 and Torbinal share one file:

`/data/AS5/library/games.json`

```json
{"format":"as5-games-v1","source":"Torbinal","games":[{"title_id":"CUSA00419","installed":true}]}
```

## How it works, without any manual step

1. AS5 carries the script `assets/autorun/NGLN00001.lua`. At every start it copies it to `/data/torbinal/autorun/NGLN00001.lua` when it is missing or older. A file there without AS5's marker line is never touched. Nothing is written when `/data/torbinal` does not exist.
2. Torbinal V1.3.1 or newer runs that script each time AS5 starts. It needs the Lua pack, installed and on autoload.
3. The script lists `/user/app` (and external storage) and writes games.json. If `/user/app` can't be read yet, it tries up to 20 times, one second apart, and logs each answer. If it never can, or finds nothing, it leaves the old file alone.
4. AS5 looks at games.json once a second for about 45 seconds after start, longer than the script keeps trying, and reloads the list when the titles changed. A half-written or damaged file is ignored and tried again.

On the very first start Torbinal may look for the script before AS5 has written it. The list then arrives at the second start, and AS5 says so on screen.

## Rules

- A valid games.json alone decides what is installed. app.db only adds names, sizes and artwork to those titles.
- `source` is required. Files made by `tools/export_games.py` have none, because they copy app.db, which also lists titles that are not installed. AS5 no longer accepts them as proof of installation.
- Without a valid games.json AS5 keeps the last good list, or shows a short setup message when there is none.
- Settings > Storage > Scan installed games via FTP still writes the same file and is optional.
- AS5 reads at most 4 MB, checks every title ID, and never runs anything from the file.

## Logs

- `/data/AS5/games-sync.log`: script copy and what AS5 saw in games.json after start
- `/data/AS5/detect.log`: the full game scan
- `/data/AS5/library/autorun.log`: every try and the result of the last script run
- `/data/torbinal/mini.log`: Torbinal's own log, look for `AUTORUN`
