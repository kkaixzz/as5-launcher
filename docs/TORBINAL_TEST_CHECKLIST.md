# On-console checklist for Torbinal V1.3.1

First PS4 run (script v1): the panel painted inside AS5, the Lua pack loaded and the script started by itself, but it could not read `/user/app`. Script v2 tries for about 20 seconds and logs every answer. Script v2 has not been run on a PS4 yet.

Install V1.3.1 and the Lua pack as Po describes, add the in-game terminal to AS5 (NGLN00001), and check that `autoload` lists the Lua pack. Skip copying the script by hand: AS5 does that.

| # | Do this | Expected | Log |
|---|---|---|---|
| 1 | First start of the new AS5 | AS5 writes the script, or replaces its own v1. The list appears within about 45 seconds, or AS5 asks you to close and reopen it once | `/data/AS5/games-sync.log` says `installed, v2` or `updated to v2` |
| 2 | Hold Options + Touchpad in AS5 | The Torbinal panel is painted over AS5. `ls /user/app` works, `exit` closes it | `/data/torbinal/mini.log`: `STAMP-VO: VideoOut-path CPU paint live`. A `STAMP-VO: refusing` line gives the reason |
| 3 | Close AS5 and start it again, touch nothing for 45 seconds | The script runs by itself | `mini.log`: `AUTORUN: running /data/torbinal/autorun/NGLN00001.lua`. `/data/AS5/library/autorun.log` starts with `script v2 started` |
| 4 | Look at `/data/AS5/library/games.json` over FTP | New time, `"source":"Torbinal"`, one row per installed title | `autorun.log`: `/user/app read on try N`, then `games.json written, N titles` |
| 5 | Compare the AS5 list with the PS4 home screen | Same titles, no uninstalled ones, AS5 itself not listed | `/data/AS5/detect.log`, line `JSON game-library import` |
| 6 | Install a game, then start AS5 | It appears within about 45 seconds, and the selected game stays selected | `games-sync.log`: `list changed, reloading` |
| 7 | Delete a game, then start AS5 | It may show for a moment, then disappears | `games-sync.log`: `list changed, reloading` |
| 8 | Put half a file in games.json, take the Lua pack off autoload, start AS5 | The last good list stays, no crash | `games-sync.log`: `games.json ignored` |
| 9 | Put the Lua pack back on autoload, start AS5 | The file is repaired and the list is right again | `autorun.log` and `games-sync.log` |
| 10 | Rename `/data/torbinal`, `/data/AS5/library/games.json` and `/data/AS5/library.cache`, start AS5 | A short message that AS5 needs Torbinal, not about 240 titles. No `/data/torbinal` folder is created | `games-sync.log`: `Torbinal not found` |

Undo the renames after step 10.

## If step 4 still fails

`autorun.log` shows why:

- `/user/app` fails on all 20 tries, but `compare /data` gives names: `tb.list` works, and the script has no access to `/user/app`. Waiting does not help, Po has to change it.
- Every compare line fails too: `tb.list` does not work during autorun.
- `tb.wait is missing` or `tb.wait error`: the script tried only once.

Then type `lua /data/torbinal/autorun/NGLN00001.lua` once in the panel inside AS5. This is a test only, not part of normal use. If it works there, the difference is autorun itself. The run replaces `autorun.log`, so copy the first one before.

Send `mini.log`, `games-sync.log`, `autorun.log` and `detect.log`.
