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

> **Concept mockups.** These images show the planned AS5 look. They are design
> mockups, not captures from a real PS4. Game names and artwork in them are made up;
> on a console AS5 only shows the games that are actually installed. Real screenshots
> will replace them once AS5 has been tested on hardware.

<p align="center"><img src="docs/screenshots/as5-concept-sheet.png" width="900" alt="AS5 concept sheet"></p>
<p align="center"><i>Concept sheet: home screen, account select and boot screen.</i></p>

| | |
|---|---|
| <img src="docs/screenshots/boot.png" width="420" alt="Boot"><br><i>Boot: warm light, drifting dust, AS5 logo</i> | <img src="docs/screenshots/account-select.png" width="420" alt="Account select"><br><i>Account select: "Who's playing this AS5?"</i> |
| <img src="docs/screenshots/home.png" width="420" alt="Home"><br><i>Home: Games and Media, title row, artwork, cards</i> | <img src="docs/screenshots/control-center.png" width="420" alt="Control Center"><br><i>Control Center: cards and the bottom icon bar</i> |
| <img src="docs/screenshots/settings.png" width="420" alt="Settings"><br><i>Settings: Sound</i> | |

The mockups are drawn by `tools/make_mockups.py` (Pillow), so they can be redrawn at any time.

## What you need

- A PS4 that runs homebrew (jailbroken, with a homebrew package installer).
- Homebrew file access to `/user/app`, `/user/appmeta`, `/system_data/priv/mms/app.db`
  (read) and `/data` (read and write). AS5 creates `/data/AS5` on first start.
- Games and apps installed on the console. AS5 never ships or invents games: with
  nothing installed it shows "No games found".

## Build

Everything builds on GitHub Actions with `ci/build.sh`: it downloads the OpenOrbis PS4
Toolchain, stb, SQLite and the free Poppins font (SIL OFL), draws the package art with
`ci/make_assets.py`, checks the sounds in `assets/audio` (and regenerates any that are
missing with `tools/gen_audio.py`), compiles, and packages
`IV0000-NGLN00001_00-NGLAUNCHER000000.pkg`.

The workflow file lives at `ci/build.yml`. GitHub only runs workflows from
`.github/workflows/`, so move it there once to switch the build on (open the file on
github.com, Edit, change the path to `.github/workflows/build.yml`, Commit).

Local build on Linux: install clang, lld, make, python3 with Pillow and numpy, set
`OO_PS4_TOOLCHAIN`, then run `bash ci/build.sh` (or `make` once `third_party/` and
`assets/fonts/` are in place).

## Controls

| Button | Action |
|---|---|
| D-pad or left stick | Move focus (dead zone and key repeat are adjustable) |
| Cross | Confirm / select (swappable with Circle in Settings) |
| Circle | Back |
| L1 / R1 | Switch tabs (Games, Media) and Settings sections |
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

**Home.** Games and Media tabs, search, settings, your avatar with a status dot and the
clock. One row of your real installed titles (recently played first, then A to Z) with a
Library tile at the end; the focused tile grows with a white outline and its title, and
its own art (`pic1.png` / `pic0.png` from the console) fills the screen with a crossfade.
Play and More buttons, then cards for your progress on that title, your activity, real
storage use, the controller and what's new. Library shows every installed title in a
grid with sorting (A to Z, recently played, most played) and search.

**Control Center.** Slides up with a card above a row of icons: Home, Switcher (jump
back into recent titles), Notifications (real in-app log), Friends (a local list you
keep on the console), Music (play, pause, next, volume for the AS5 ambient tracks),
Sound (quick volume), Mic (system managed, explained), Controller (status, vibration
test) and Power (log out, restart AS5, standby).

**Settings.** System (boot animation, start-up sound, restart, reset with
confirmation), Accounts (sign-in behaviour, edit, delete, switch), Appearance (accent,
background, reduced motion, glass intensity), Display (safe area for TV overscan, 12 or
24 hour clock), Sound (master, interface, music, mute, menu music, track, start-up
sound), Controllers (swap Confirm and Back, vibration, stick dead zone, repeat speed,
vibration test, button test), Storage (real package sizes per title, rebuild game list,
AS5 data size, export and import accounts), Network, Notifications (on, sounds, do not
disturb, test, clear) and About.

## Real games only

- `src/apps.cpp` reads the system app database (`/system_data/priv/mms/app.db`, read
  only, through SQLite) when it can be opened, and always scans `/user/app/<TITLEID>`.
- For each title it reads `param.sfo` (TITLE, CATEGORY, APP_VER) from
  `/user/appmeta/<TITLEID>/`, with `/user/app/<TITLEID>/sce_sys/` and
  `/system_ex/app/<TITLEID>/sce_sys/` as fallbacks. Patches and add-ons (CATEGORY `gp`,
  `ac` and similar) are hidden.
- Tile art is the title's own `icon0.png`; the backdrop is its `pic1.png` or `pic0.png`.
  A clean AS5 tile with the title's initials is used when art is missing. No game art
  is stored in this repository.
- Sizes come from the real `app.pkg` and `patch.pkg` files in `/user/app/<TITLEID>/`.
- The list is cached in `/data/AS5/library.cache`, so the home screen fills in at once,
  and it is rebuilt in the background on every start and from Settings > Storage >
  Rebuild game list.
- Launching uses the system launcher service (`sceSystemServiceLaunchApp`). If the
  system refuses, AS5 shows the error code and nothing is recorded.
- Recently played and playtime are saved per account. Playtime is approximate: it is the
  time from launching a title until AS5 is back in front (capped at 12 hours), because
  homebrew can't see exactly when a game closes.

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

Where a feature belongs to the system, AS5 says so in the screen itself instead of
showing a button that does nothing.

## Audio credits

All sounds and music are **original and made for AS5**. They are synthesised by
`tools/gen_audio.py` (see `assets/audio/README.md`) and are not sampled from, or
modelled on, any console maker's sounds. The start-up sound uses AS5's own three-note
motif (A, E, F#). Menu music: "Low Orbit" and "Night Shift".

Font: Poppins, SIL Open Font License, downloaded at build time.

## Data files

| Path | Contents |
|---|---|
| `/data/AS5/system.cfg` | System settings, last user, launch in progress |
| `/data/AS5/profiles.cfg` | Accounts with their settings, recent list, playtime, friends |
| `/data/AS5/library.cache` | Cached game list (rebuilt automatically) |
| `/data/AS5/avatars/` | Your own avatar pictures (PNG or JPG) |
| `/data/AS5/export/`, `/data/AS5/import/` | Account export and import |

Files are versioned (`as5-format=1`), written atomically, and read defensively: unknown
keys are ignored and every value is range checked.

## Project layout

| File | Role |
|---|---|
| `src/main.cpp` | Entry point |
| `src/app.cpp`, `src/app.h` | Main loop, screens, sessions, notifications, backgrounds |
| `src/screen_boot.cpp` | Boot sequence and standby |
| `src/screen_accounts.cpp` | Account screen and account editor |
| `src/screen_home.cpp` | Home, Library and search |
| `src/screen_settings.cpp` | Settings and button test |
| `src/control_center.cpp` | Control Center |
| `src/overlays.cpp` | Dialogs, on-screen keyboard, title details, power menu |
| `src/ui.cpp`, `src/ui.h` | Drawing kit: icons, controls, avatars, logo, warm backdrop |
| `src/focus.h` | Spatial focus engine with per-row memory |
| `src/input.cpp`, `src/audio.cpp`, `src/store.cpp`, `src/platform.cpp` | Controller, sound mixer, saved data, system calls |
| `src/gfx.*`, `src/font.*`, `src/apps.*`, `src/stb_impl.cpp` | Renderer, fonts and title discovery from 1.00 (apps extended) |
| `tools/gen_audio.py` | Sound and music generator |
| `ci/` | Build script, workflow, package art, release notes |
| `docs/AUDIT.md` | Audit of the project before the AS5 rebuild |

## Updates

The development branch includes an on-demand updater in Settings > Updates. It checks
the GitHub release tagged `as5-rebuild-latest`, downloads the PKG over HTTPS into
`/data/AS5/updates/AS5.pkg`, checks the response length and PS4 PKG header, then
offers an installation handoff. It does not disable TLS certificate checks.

The direct internal installer APIs require system privileges that are not part of the
normal OpenOrbis app environment. This build therefore does not attempt a privileged
silent install. Complete the install using the console's supported package-installation
flow. Development releases are published automatically from `as5-rebuild`.

## Test on real hardware

The code has not run on a console yet. Please check:

1. The `.pkg` installs over Next-Gen Launcher and starts.
2. Boot: light, particles, logo and start-up sound; turning each off in Settings works.
3. Sound plays at all (SceAudioOut port opens) and volume sliders and mute work.
4. `/data/AS5` is created and accounts survive a restart of AS5 and of the console.
5. The game list: all installed games appear, patches and add-ons don't, names and
   icons are right, backdrop art crossfades, sizes look right.
6. Second start loads the cached list at once and then refreshes it.
7. Launching a game works; a refused launch shows the error dialog.
8. After returning from a game, playtime and recently played update for that account.
9. Controller: dead zone, repeat, swap Confirm and Back, vibration test, light bar.
10. Options and touchpad open the Control Center; every card works.
11. Custom avatars from `/data/AS5/avatars` show up.
12. Export and import of accounts.
13. Frame rate stays smooth on the home screen with many titles.

## Known limits

- Firmware compatibility is unverified.
- Playtime is approximate (see above).
- Free disk space, network state, downloads, trophies, battery and real power off are
  left to the system.
- Text input uses AS5's own on-screen keyboard (Latin letters and digits).
