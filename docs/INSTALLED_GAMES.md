# How AS5 finds installed games and apps

1. At start AS5 asks GoldHEN to open the console's folders (`src/sandbox.cpp`).
   Without GoldHEN there is no list; AS5 says so on the home screen.
2. It lists the title folders in `/user/app` and, for extended storage,
   `/mnt/ext0/user/app` and `/mnt/ext1/user/app`.
3. Name, category and version come from the title's `param.sfo`, pictures from its
   `icon0.png`, `pic1.png` or `pic0.png`.
4. `src/titles.cpp` picks the default tab: retail games go to Games, media and
   system apps to Media, everything else to Homebrew.

## Why GTA V was missing

Once a game has an update, the console's `param.sfo` for it says `CATEGORY gp`
(patch). Up to 2.2.6 AS5 hid every `gp` title. A title folder with its package is
now listed whatever the category says.

## If a title is still missing

`/data/AS5/detect.log` has one line for every folder that was not listed, with
the reason, the place, the category and the `param.sfo` that was read.

## Tabs

Square on a title opens the tab chooser. Choices are kept in
`/data/AS5/tabs.cfg`, apart from the account and settings files, so restarts,
updates and account changes leave them alone.
