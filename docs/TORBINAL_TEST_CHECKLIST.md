# On-console checklist for Torbinal V1.3.1

Nothing here has been run on a PS4 yet. Install V1.3.1 and the Lua pack as Po describes, add the in-game terminal to AS5 (NGLN00001), and check that `autoload` lists the Lua pack. Skip copying the script by hand: AS5 does that.

| # | Do this | Expected | Log |
|---|---|---|---|
| 1 | First start of the new AS5, with no script in `/data/torbinal/autorun/` | AS5 writes the script. The list appears within about 15 seconds, or AS5 asks you to close and reopen it once | `/data/AS5/games-sync.log` says `installed, v1` |
| 2 | Hold Options + Touchpad in AS5 | The Torbinal panel is painted over AS5. `ls /user/app` works, `exit` closes it | `/data/torbinal/mini.log`: `STAMP-VO: VideoOut-path CPU paint live`. A `STAMP-VO: refusing` line gives the reason |
| 3 | Close AS5 and start it again, touch nothing | The script runs by itself | `mini.log`: `AUTORUN: running /data/torbinal/autorun/NGLN00001.lua` |
| 4 | Look at `/data/AS5/library/games.json` over FTP | New time, `"source":"Torbinal"`, one row per installed title | `/data/AS5/library/autorun.log`: `games.json written, N titles` |
| 5 | Compare the AS5 list with the PS4 home screen | Same titles, no uninstalled ones, AS5 itself not listed | `/data/AS5/detect.log`, line `JSON game-library import` |
| 6 | Install a game, then start AS5 | It appears within about 15 seconds, and the selected game stays selected | `games-sync.log`: `list changed, reloading` |
| 7 | Delete a game, then start AS5 | It may show for a moment, then disappears | `games-sync.log`: `list changed, reloading` |
| 8 | Put half a file in games.json, take the Lua pack off autoload, start AS5 | The last good list stays, no crash | `games-sync.log`: `games.json ignored` |
| 9 | Put the Lua pack back on autoload, start AS5 | The file is repaired and the list is right again | `autorun.log` and `games-sync.log` |
| 10 | Rename `/data/torbinal`, `/data/AS5/library/games.json` and `/data/AS5/library.cache`, start AS5 | A short message that AS5 needs Torbinal, not about 240 titles. No `/data/torbinal` folder is created | `games-sync.log`: `Torbinal not found` |

Undo the renames after step 10. If something fails, send `mini.log`, `games-sync.log`, `autorun.log` and `detect.log`.
