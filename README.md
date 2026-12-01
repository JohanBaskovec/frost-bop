# Frost Bop

## Build and play

Needs a C compiler, CMake (3.20+; 3.25+ for the presets), Ninja (or make)
and SDL3. If CMake finds no installed SDL3, it downloads SDL3 and builds it
with the game (this needs git and a network connection the first time).

```sh
cmake --preset default            # or: cmake -S . -B build -G Ninja
cmake --build --preset default
./build/frostbop                  # finds data/ by itself, or pass the game directory
```

Add `-DCMAKE_PREFIX_PATH=<SDL3 prefix>` if CMake can't find an installed
SDL3. The game looks for its data in the directory given as argument, else
`$FB_DATA`, else `data/` in the current directory, next to the program or
one level up from it.

Presets (`CMakePresets.json`): `default` (`build/`), `debug`, `asan`
(AddressSanitizer and UBSan), `ci` (warnings as errors) and `web`.

### Playing

Player 1: arrows, Space to fire, Return. Player 2: E S D F, Shift to fire.
Player 3: I J K L, H to fire. Player 4: the keypad's 8 4 5 6, 0 to fire.
Gamepads 1 to 4 control players 1 to 4. Alt+Enter toggles fullscreen.
Escape leaves a game.

The game opens on its logo for two and a half seconds (from black and back: its cloud puffs out, the title pops up and the balls fly out of the cloud), then the menu: UN JOUEUR, MULTIJOUEUR (LOCAL: 2 to 4 players on this computer,
JOUEURS says how many; or EN LIGNE, 2 to 4 players), OPTIONS (sounds, music,
and CONFIGURATION DES TOUCHES: each player's left, up, down, right and fire
keys; pick one, then press its new key, or Escape to keep it) and QUITTER.
A one-player or local game has its difficulty (NIVEAU) and a password,
which sets the level it starts from (DEPART; an empty one goes back to
level 1). Players 3 and 4 wear player 2's hat in red and in blue. Pick items with
the mouse, or with player 1's keys or the first gamepad: up and down to
move, fire or Return to pick, left and right to change a setting; Escape
goes back (and quits from the main screen). Lines in green are only text
(DEPART, the room's code, its players...); a greyed item can't be picked
for now (COMMENCER until the other player is ready). The menu has its
sounds: moving to an item, picking one, and quitting.

The weapon bonuses add up, each with its own time: the grapple (harpoons
that stay in the ceiling a while), the double shot (two harpoons at a
time) and the laser (three bullets per shot). With the double shot, the
laser fires six bullets; with the grapple, each laser shot also fires a
grapple, as fast as the bullets. Picking up a weapon again starts its time
again.

In a game, picking up a bonus shows its badge and name over the player's
head for a moment (BOUCLIER, GRAPPIN, DOUBLE TIR, GELEE, LASER, DIVISION).
The bottom of the screen has a quarter per player (in the order of the
scores at the top: 1, 3, 4, 2), with a badge for each bonus they have:
the shield, the grapple, the double shot, the laser and the freeze
(the player's who picked it up). Each badge grows darker clockwise, like
a clock, as its time runs out.

On touch screens, the web version has on-screen buttons beside the picture
(under it, held upright, with a hint to turn the phone): a pad on the left
(slide between arrows; the diagonals press two), a fire button on the
right (it shows the shot: the harpoon, or three bullets while the player
has the laser bonus), fullscreen and the buttons' settings (size, opacity, left-handed:
kept in the browser) at the top left, and a cross at the top right (tap it
twice: Escape, which leaves the game, or quits from the menu back to the
start page). They play player 1 and work the menu (as do taps on the
picture), and a text field brings up the phone's keyboard for passwords
and room codes.
Being hit makes the phone vibrate (where the browser can), and the screen
stays on while the game is open.

The web version can be installed as an app (the start page's button, or on
an iPhone, Share then Add to Home Screen). Its service worker
(`web/sw.js`) keeps the game in the browser after the first visit, so it
starts at once, even offline; a new version is fetched in the background
and used from the next start.

**Online (web version):** MULTIJOUEUR, EN LIGNE, then CREER UNE SALLE,
which gives a room code and COPIER LE LIEN a link to send (PARTAGER LE LIEN
on phones: the share sheet); the other players open the link, or pick
REJOINDRE UNE SALLE and type the code. In the room, its creator (player 1)
sets the difficulty, a password (the starting level) and how many play
(JOUEURS: 2 to 4, never fewer than are already there), and sees who's
there; each of the others (players 2 to 4, in the order they came) says
they're ready with PRET (a new level or difficulty makes them say it
again), and once the room is full and they all are, the creator starts
with COMMENCER. If a player leaves before that, someone else can join.
Each plays with their own player 1 keys or first gamepad. Inputs take
effect a few frames later (more on slower connections); the game pauses
when a player's input is late, and ends after 30 seconds without it, or 3
minutes if they've switched to another app, or if a player leaves. All the
players need the same version of the game (else: VERSIONS DIFFERENTES :
RECHARGEZ; reloading the page gets the new one).

The keys set in the menu are saved in `controls.json` in the save
directory (`$FB_SAVE`, else `~/.local/share/frostbop/` on Linux,
`~/Library/Application Support/frostbop/` on macOS, `%APPDATA%\frostbop\`
on Windows; in the browser, its storage), which can also be edited:
`{"player1": {"fire": "Left Ctrl", "enter": ["Return", "Keypad Enter"]}, ...}`,
`player1` to `player4`, actions `left right up down fire enter escape`. A
key does one thing: given to another action in the menu, it leaves the
one it had. With the cheat on, O gives every player their lives back and
P skips the level. The game saves nothing else: the menu's choices and
the high score last until it quits.

`FB_SCALE=n` sets the window's starting size (n × 640×480, default 2).
`FB_SCALE_MODE` picks how the picture fills the window: `sharp` (default:
equal-sized pixels, blended only at their edges), `integer` (whole multiples
only, with borders) or `nearest`.

### Tests

```sh
cmake --build --preset default && ctest --preset default
```

- `unit`: `build/frostbop_tests`, C tests without SDL: the JSON reader,
  random numbers, object pools, ball movement and collisions, input events,
  key bindings and `controls.json` (read and saved), files, PNG decoding,
  and loading the shipped data (plus the messages for broken data files;
  and that with 1 to 4 players, nobody starts a level in a wall).
  `build/frostbop_tests ball json` runs only tests with those words in
  their name.
- `replay_<name>` (label `replay`): the game plays the recorded input
  `tests/golden/<name>.rep` without a window or sound, and every frame's
  picture and sound must match `tests/golden/<name>.fl` (a frame log). The
  first frame that differs fails the test and is named; rerun it with
  `FB_SCREENSHOT=<frame>:shot.bmp` to see it. The replays cover the menu
  (passwords, sound and music, the keys), one to four players, normal and
  expert, game over, and all 50 levels (skipped with the cheat) with two
  and with four players, and the harder second round after them, with the
  menu worked by mouse and by keys. Each has its own save directory,
  emptied first. `ctest --preset default -LE replay` leaves them out.

After a change that's *meant* to change what the game shows or plays, the
replay tests fail; `cmake --build --preset default --target golden`
re-records the frame logs (check what changed before keeping them). The
replays themselves come from `tests/golden/make_replay.py` (scripted menu
input plus seeded random play); `FB_RECORD=path.rep ./build/frostbop`
records one by playing.

`-DFB_TESTS=OFF` leaves the tests out.

The room server for online play (`server/`) has its own tests, which run
it locally with `wrangler dev` (needs Node.js 22+; Wrangler is downloaded
the first time). The online play tests run the web version (build it
first, see below) in headless Chrome: two players (and three) create and join rooms
through the game's menu, play, and must see the same game throughout
(their state hashes are compared every second); also the room before the
game (settings, ready, start, a player leaving and another joining), links,
a player leaving, and rooms that are full or don't exist. Other tests there check
the on-screen buttons on emulated phones and tablets (never over the
picture, they press the game's keys, the cross, settings, keyboard and
sharing, the menu by the on-screen buttons), and the app: offline starts, the version check, the other player
away, the screen kept on, keys changed in the menu kept in the browser:

```sh
node --test server/test/*.test.mjs
node --test --test-concurrency=1 tests/web/*.test.mjs   # needs Chrome (CHROME=path) and build-web/
```

(Each game page renders in software, so the files go one at a time: side
by side, a busy machine can make the timing-sensitive ones fail. The tests
shorten the waits for the other player with `FB_NET_STALL` and
`FB_NET_AWAY`, in seconds, passed as `?env=FB_NET_STALL=3,FB_NET_AWAY=20`,
and skip the splash screen with `FB_SPLASH=0`: its length, in frames.)

### In the browser

Needs Emscripten 4 (SDL3 comes with it).

```sh
export EMSDK=/path/to/emsdk && source "$EMSDK/emsdk_env.sh"
cmake --preset web && cmake --build --preset web
ctest --preset web                # optional, needs Chrome
```

Then open `build-web/frostbop.html` in the browser (double-click works).
It needs `frostbop-data.js` next to it: the game data and the music
(9 MB), which a `<script>` tag loads, so no web server is needed. After
editing a file in `data/`, `cmake --build --preset web` (it only remakes
the data script) and a page reload show the change.

### On Cloudflare

`web/deploy.sh` builds the web version, puts it in `build-web/site/`
(`web/stage.mjs`: `index.html`, `frostbop-data.js`, the service worker,
the app manifest and icons, with the game's version, a hash of the page and
its data, in the page and the service worker) and deploys it with `wrangler deploy`
as the `frost-bop` Worker in Workers & Pages (`wrangler.jsonc`: the static
files, plus the online rooms under `/api/`). It needs Node.js and a
one-time `npx wrangler login`; `EMSDK` defaults to `~/emsdk`.
`web/deploy.sh --dry-run` checks everything without uploading. To use your own domain, add it in the Worker's settings
or as a `routes` entry in `wrangler.jsonc`.

GitHub Actions (`.github/workflows/deploy.yml`) runs the tests on every
push and pull request, and after a push to `main` deploys with
`web/deploy.sh` (pull requests get a dry run). It needs the repository
secrets `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID`.

## Layout

| Path | What |
|---|---|
| `game/` | the game: `src/` (logic, drawing, menus, data loading, key bindings), `platform/` (video, sound, entry point on SDL3), `include/` |
| `host/` | frame scheduler, virtual clock, SDL window and input, audio mixer, files; `third_party/stb_vorbis.c` (Ogg) |
| `data/` | the game data: `*.png` pictures (the menu's: `menu_bg.png`, the background, `logo_parts.png`, the logo in parts for the splash screen's animation, and `logo.png`, all of them in place, half the size on the menu: both from `tools/logo_parts.py`), `lNN.json` level maps, `tiles.json` (the tile set), `levels.json`, `sprites.json`, `bonus_hud.png` (the bonuses' badges and names, from `tools/bonus_icons.py`), `sound_n.ogg` (9 and 10: the menu's, from `tools/menu_sounds.py`) |
| `data/music/` | the music: `menu.ogg` (menu), `game.ogg` (playing); `.wav` works too. Each loops |
| `web/` | the browser page (`shell.html`), `web_data.py`, which packs `data/` for it, the app's service worker (`sw.js`), manifest and icons (`icons/`, from `data/logo.png`), `stage.mjs` (the site's files) and `deploy.sh` (Cloudflare) |
| `tools/` | `menu_sounds.py`: makes the menu's sounds (`data/sound_9.ogg`, `sound_10.ogg`) from scratch; `bonus_icons.py`: draws `data/bonus_hud.png` (needs Pillow); `logo_parts.py`: draws the logo's cloud and balls, cuts its title out of `logo_src.png` (the original logo), and makes `data/logo_parts.png`, its frames in `sprites.json`, and `data/logo.png` (needs Pillow, numpy and scipy) |
| `server/` | the Cloudflare Worker for online play: `worker.js` (routes), `room.js` (a room, one Durable Object each, and its messages), `protocol.js`, `test/` |
| `tests/` | the unit tests (`test_*.c`, list in `tests.h`); `web/`: the web version's tests in headless Chrome (`online`, `touch`, `app`; `browser.mjs` drives it, `menu.mjs` works the game's menu, `wrangler.mjs` runs the room server) |
