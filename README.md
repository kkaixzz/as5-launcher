# Next-Gen Launcher (NGLN00001)

A fan-made, PS5-style home screen for jailbroken PS4 consoles, in the spirit of XMB Launcher.

**made by abr@ham**

## What it does
- Dark blue home screen; the background changes to the selected game's art (`/user/appmeta/<ID>/pic1.png` or `pic0.png`).
- Top bar: **Games** / **Media** tabs, clock, small profile badge.
- One row of rounded tiles; the selected tile grows, with smooth slide/scale animations.
- Big title, info line and a **Play** button for the selected game.
- Titles come from the system app database (`/system_data/priv/mms/app.db`) when readable, plus the folders in `/user/app`. Missing icons show a placeholder tile.

## Controls
| Button | Action |
|---|---|
| D-pad / left stick left-right | Move |
| X | Launch selected title |
| Triangle | About |
| Circle | Close panel |
| L1 / R1 | Games / Media |

## Building
Everything is built by GitHub Actions (`ci/build.sh`): it downloads the OpenOrbis PS4 Toolchain, stb, SQLite and the free Poppins font (SIL OFL), generates the icon/background art with Python, compiles, and packages `IV0000-NGLN00001_00-NGLAUNCHER000000.pkg`.

The workflow file lives at `ci/build.yml`. To switch it on, move it to `.github/workflows/build.yml` (open the file on github.com > edit > rename it > commit).

## Notes
- Not tested on real hardware yet; firmware compatibility is unverified.
- No Sony logos, fonts, sounds or UI images are included. Not affiliated with Sony Interactive Entertainment.
- No network access, no ads, no telemetry.
