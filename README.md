<p align="center"><img src="assets/branding/as5-logo.svg" width="260" alt="AS5"></p>

# AS5

AS5 is a console home screen homebrew for **jailbroken PS4 consoles**: a warm start-up
sequence, a "Who's playing this AS5?" account screen, a home screen built around your
real installed games, a Control Center, full settings, original sounds and music, and
accounts that keep their own settings, recently played list and playtime.

It is a native C++ app built with the OpenOrbis PS4 Toolchain and packaged as a `.pkg`
by GitHub Actions. It started as Next-Gen Launcher 1.00 and keeps its renderer, font
code, title discovery and title ID, so it installs as an update.

**made by abr@ham**

> AS5 is an independent fan project. It is not affiliated with or endorsed by any
> console maker, and it contains no console maker logos, fonts, sounds or artwork.

## Screenshots

> **Concept mockups.** These images show an earlier AS5 look. They are design
> mockups, not captures from a real PS4. Game names and artwork in them are made up;
> on a console AS5 only shows the games that are actually installed.

<p align="center"><img src="docs/screenshots/as5-concept-sheet.png" width="900" alt="AS5 concept sheet"></p>
<p align="center"><i>Concept sheet: home screen, account select and boot screen.</i></p>

| | |
|---|---|
| <img src="docs/screenshots/boot.png" width="420" alt="Boot"><br><i>Boot: warm light, drifting dust, AS5 logo</i> | <img src="docs/screenshots/account-select.png" width="420" alt="Account select"><br><i>Account select: "Who's playing this AS5?"</i> |
| <img src="docs/screenshots/home.png" width="420" alt="Home"><br><i>Home (before 2.2.7)</i> | <img src="docs/screenshots/control-center.png" width="420" alt="Control Center"><br><i>Control Center: cards and the bottom icon bar</i> |
| <img src="docs/screenshots/settings.png" width="420" alt="Settings"><br><i>Settings: Sound</i> | |

The mockups are drawn by `tools/make_mockups.py` (Pillow), so they can be redrawn at any time.

## What you need

- A jailbroken PS4 with GoldHEN running. AS5 asks GoldHEN for access to the folders
  that say what is installed; without it the games list stays empty.
- Games and apps installed on the console. AS5 never ships or invents games.

AS5 creates `/data/AS5` on first start.

## Build

Everything builds on GitHub Actions with `ci/build.sh`: it runs the checks in `tests/`,
downloads the OpenOrbis PS4 Toolchain, stb, SQLite and the free Poppins font (SIL OFL),
draws the package art with `ci/make_assets.py`, makes the interface sounds with
`tools/gen_ui_sounds.py`, compiles, and packages
`IV0000-NGLN00001_00-NGLAUNCHER000000.pkg`.

The active workflow is `.github/workflows/build.yml`. It builds on pushes and on
demand and publishes the development package from `as5-rebuild`. The older
`ci/build.yml` is not the active GitHub Actions workflow.

Local build on Linux: install clang, lld, make, python3 with Pillow and numpy, set
`OO_PS4_TOOLCHAIN`, then run `bash ci/build.sh` (or `make` once `third_party/` and
`assets/fonts/` are in place).

## Controls

| Button | Action |
|---|---|
| D-pad or left stick | Move focus (dead zone and key repeat are adjustable) |
| Cross | Confirm / select (swappable with Circle in Settings) |
| Circle | Back |
| L1 / R1 | Switch tabs (Games, Media, Homebrew) and Settings sections |
| Square | Move the focused title to another tab |
| Triangle | Details for the focused title (playtime, size, version) |
| Options or touchpad press | Open or close the Control Center |
| Options on the account screen | Edit or delete the focused account |

The PS button belongs to the system and can't be read by homebrew, so the Control
Center uses Options and the touchpad. A USB keyboard or mouse is not used.

## Features

**Boot.** Near-black screen, a soft warm light beam from the top left, slow golden dust
particles, the white AS5 logo fading in with a light sweep, and the AS5 audio logo.
Boot animation and start-up sound can each be turned off. Any button skips.

**Accounts.** "Welcome back to AS5" with "Who's playing this AS5?" under it. Large round
avatars with a glowing ring and a player 1 marker on the focused one, Add User, Guest
(nothing saved), and a power button. Create, edit and delete accounts (with
confirmation). Each account has a name, an avatar (8 original generated avatars, or your
own PNG or JPG pictures from `/data/AS5/avatars`), a background, an accent colour, its
own sound, controller, display and notification settings, a recently played list, and
playtime per title. The last user is remembered and can be signed in automatically.

**Home.** Games, Media and Homebrew tabs, search, settings, your avatar with a status dot
and the clock. One row of your real installed titles (recently played first, then A to Z)
with a Library tile at the end. The focused tile grows, its name appears large with Play
and More under it, and its own art (`pic1.png` / `pic0.png` from the console) fills the
screen. A row of dark cards shows information, activity, storage, the controller and
what's new. Library shows every installed title in a grid with a tab filter, sorting
(A to Z, recently played, most played) and search.

**Tabs.** Retail games start in Games, media and system apps in Media, everything else in
Homebrew. Press Square on any title to put it in another tab. The choice survives
restarts and updates.

**My games.** A separate library for each AS5 account, opened from the library icon in
the Home top bar. Add games manually with a name, a title ID you read from your own
console, installed version and region. IDs and version formats are validated; duplicate
IDs are refused. Entries can be edited or deleted with confirmation. A manually added
game is never assumed installed: it becomes Installed only after a fresh scan finds the
exact ID on the console, and remains Unverified when the scan could not look. AS5 only
launches entries verified as installed.

Custom covers and backgrounds are PNG or JPEG files copied into `/data/AS5/artwork/`;
enter the file name in the game form. Without one, the console's own icon is used.

**Control Center.** Slides up with a card above a row of icons: Home, Switcher (jump
back into recent titles), Notifications (real in-app log), Friends (a local list you
keep on the console), Music (play, pause, next, volume for the AS5 ambient tracks),
Sound (quick volume), Mic (system managed, explained), Controller (status, vibration
test) and Power (log out, restart AS5, standby).

**Settings.** System, Accounts, Appearance, Display, Sound, Controllers, Storage (package
sizes, GoldHEN status of the installed-game scan, rebuild game list, export and import
accounts), Notifications, Updates and About.

## Real games only

`docs/INSTALLED_GAMES.md` explains the scan and what to do when a title is missing.

- Tile art is the title's own `icon0.png`. A clean AS5 tile with the title's initials is
  used when art is missing. No game art is stored in this repository.
- Sizes come from the real `app.pkg` and `patch.pkg` files.
- The list is cached in `/data/AS5/library.cache`, so the home screen fills in at once,
  and it is rebuilt in the background on every start and from Settings > Storage >
  Rebuild game list.
- Launching uses the system launcher service (`sceSystemServiceLaunchApp`). If the
  system refuses, AS5 shows the error code and nothing is recorded.
- Playtime is approximate: it is the time from launching a title until AS5 is back in
  front (capped at 12 hours), because homebrew can't see exactly when a game closes.

## What AS5 does and what belongs to the system

| Implemented in AS5 | Needs system-level access (not done by AS5) |
|---|---|
| Installed title list, art, versions, real package sizes | Downloads and the download queue |
| Launching titles through the system launcher | Network status and connection info |
| Accounts, settings, playtime, recently played in `/data/AS5` | Free disk space of the console |
| Controller input, vibration, light bar colour, connection info | Controller battery level |
| Original sounds and music through the console's audio output | Trophies and achievements |
| Standby screen (AS5 goes dark until a button is pressed) | Real power off or rest mode |
| Local friends list and in-app notifications | Online friends, messages, the mic |

## Credits

The look of the home screen follows the PS5 home screen as
[Orbita](https://github.com/kiabi-design/Ps5-ui-) by kiabi-design shows it. Access to the
console's folders uses the call of the GoldHEN Plugin SDK (MIT). Details and licences:
`docs/THIRD_PARTY.md`.

All sounds and music are **original and made for AS5**, synthesised by
`tools/gen_audio.py` and `tools/gen_ui_sounds.py` (see `assets/audio/README.md`).
Menu music: "Low Orbit" and "Night Shift".

Font: Poppins, SIL Open Font License, downloaded at build time.

## Data files

| Path | Contents |
|---|---|
| `/data/AS5/system.cfg` | System settings, last user, launch in progress |
| `/data/AS5/profiles.cfg` | Accounts with their settings, recent list, playtime, friends |
| `/data/AS5/tabs.cfg` | The tab you chose for each moved title |
| `/data/AS5/library.cache` | Cached installed-game list (rebuilt automatically) |
| `/data/AS5/library/<account id>.lib` | That AS5 account's My games |
| `/data/AS5/artwork/` | Custom covers and backgrounds |
| `/data/AS5/avatars/` | Your own avatar pictures (PNG or JPG) |
| `/data/AS5/export/`, `/data/AS5/import/` | Account export and import |
| `/data/AS5/detect.log` | Report of the last scan, with a reason for every skipped folder |

2.2.6 and older also wrote `/data/AS5/rawg/`, FTP settings and `games.json`. AS5 no
longer reads them and does not delete them.

## Project layout

| File | Role |
|---|---|
| `src/main.cpp` | Entry point |
| `src/app.cpp`, `src/app.h` | Main loop, screens, sessions, tabs, notifications, backgrounds |
| `src/apps.cpp`, `src/apps.h` | Installed-title scan and cache |
| `src/titles.cpp`, `src/titles.h` | Rules: what is installed, default tab, tab choices |
| `src/sandbox.cpp`, `src/sandbox.h` | Access to the console's folders through GoldHEN |
| `src/screen_boot.cpp` | Boot sequence and standby |
| `src/screen_accounts.cpp` | Account screen and account editor |
| `src/screen_home.cpp` | Home, installed Library and search |
| `src/screen_games.cpp`, `src/games_ui.h` | My games grid, details, manual Add/Edit and artwork |
| `src/user_library.*`, `src/library_core.*` | Per-account library files, validation and install status |
| `src/library_db.*` | AS5's own database of scan results |
| `src/screen_settings.cpp` | Settings and button test |
| `src/control_center.cpp` | Control Center |
| `src/overlays.cpp` | Dialogs, on-screen keyboard, title details, tab chooser, power menu |
| `src/ui.cpp`, `src/ui.h` | Drawing kit: icons, controls, avatars, logo, warm backdrop |
| `src/focus.h` | Spatial focus engine with per-row memory |
| `src/input.cpp`, `src/audio.cpp`, `src/store.cpp`, `src/platform.cpp` | Controller, sound mixer, saved data, system calls |
| `src/gfx.*`, `src/font.*`, `src/stb_impl.cpp` | Renderer and fonts from 1.00 |
| `src/updater*` | Update check and download |
| `tools/` | Sound and mockup generators |
| `tests/` | Checks that run on the build machine |
| `ci/` | Build script, package art, release notes |

## Updates

The on-demand updater in Settings > Updates checks the GitHub release tagged
`as5-rebuild-latest`, downloads the PKG over HTTPS into `/data/AS5/updates/AS5.pkg`,
checks the response length and PS4 PKG header, then offers an installation handoff. It
does not disable TLS certificate checks and does not install silently: complete the
install with the console's package installer. The release title and updater version come
from the Makefile's single `AS5_VERSION` value.

## Test on real hardware

2.2.6-dev ran on a PS4 and listed games. Not tested on a console yet:

1. Updated games (GTA V) and games on extended storage appear.
2. The new home screen: focus, tabs, cards, Library filter, smooth frame rate.
3. Square moves a title, also after a restart and after installing a newer PKG.
4. The new sounds.
5. My games: old entries keep their pictures; add, edit and delete work.
6. With GoldHEN not running, AS5 starts and explains why the list is empty.

## Known limits

- Free disk space, network state, downloads, trophies, battery and real power off are
  left to the system.
- Text input uses AS5's own on-screen keyboard (Latin letters and digits).
