# How AS5 finds installed games and apps

1. At start AS5 asks GoldHEN to open the console's folders (`src/sandbox.cpp`).
2. It lists the title folders in `/user/app` and, for extended storage,
   `/mnt/ext0/user/app`. A title without a folder there is not installed.
3. Name, category and version come from the title's `param.sfo`, pictures from its
   `icon0.png`, `pic1.png` or `pic0.png`. `app.db` only fills gaps.
4. Games go to the Games tab, everything else (homebrew, media apps) to Media.

Torbinal and `games.json` are only used when step 1 fails.

## Check on the console (not done yet)

Start GoldHEN, then AS5. `/data/AS5/detect.log` should have:

- `JSON game-library import: not needed, /user/app is read directly (opened through GoldHEN)`
- `/user/app: N title-ID folders`

`GoldHEN did not answer` means GoldHEN is not running or too old for this call.
`/data/AS5/crash.log` exists only after a crash.
