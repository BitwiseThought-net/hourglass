# Hourglass simulation & screensaver

[![CI](badges/ci-badge.svg)](https://github.com/BitwiseThought-net/hourglass/actions/workflows/ci.yml)
[![Secret scan](https://github.com/BitwiseThought-net/hourglass/actions/workflows/secret-scan.yml/badge.svg)](https://github.com/BitwiseThought-net/hourglass/actions/workflows/secret-scan.yml)
[![Coverage](badges/coverage-badge.svg)](https://github.com/BitwiseThought-net/hourglass/actions/workflows/ci.yml)
[![Tests Passing](badges/tests-badge.svg)](https://github.com/BitwiseThought-net/hourglass/actions/workflows/ci.yml)

A native C++17 program that draws a 2D hourglass in its own window and simulates the
sand as thousands of individual grains (friction, bounce, air drag, viscosity, moisture,
static charge, vibration, tilt). It runs from a command prompt on **Windows** and
**Ubuntu Linux**, is configured with a **JSON file**, and can use a **local GPU** for
both the physics and the drawing.

* **Timer mode**: give a duration (hours, minutes, seconds, `"1h30m"`, or a future date
  and time). The program works out how many grains are needed, fills the upper bulb and
  meters the flow so the sand runs out at the requested time.
* **Particle mode**: give a number of grains and watch them fall. The physics settings
  decide how they behave.
* **Screensaver**: the same program, fullscreen, started by Windows or Ubuntu when the
  computer is idle (section 9).

> **Note on "Unreal".** This is a standalone application with its own physics engine and
> window (C++ and SDL2). It is not an Unreal Engine project, so it needs no engine, editor
> or launcher. It builds with CMake and a normal C++ compiler.

## 1. Requirements

| | |
|---|---|
| Compiler | C++17: GCC 9+, Clang 10+ or Visual Studio 2019+ (MSVC 19.2x) |
| Build tool | CMake 3.16 or newer |
| Window | SDL2 development files (optional at build time; without it the program is headless only) |
| GPU (optional) | Any GPU with an OpenCL 1.2 driver (NVIDIA, AMD, Intel). Nothing to install at build time |
| OS | Windows 10/11, Ubuntu 20.04, 22.04, 24.04 |

The core of the program has no third party dependencies. SDL2 is only used to open a window
and draw. OpenCL is found at run time by loading the driver library, so the same binary
runs with or without a GPU.

## 2. Building

`build.sh` (Ubuntu/Debian) and `build.bat` (Windows) install every prerequisite that is
missing and then build the program and run the tests. Run them from the project folder.

### Ubuntu Linux

```bash
./build.sh
```

If you cloned from a system that does not keep the executable bit (for example on Windows), run
`chmod +x *.sh scripts/*.sh tests/scripts/*.sh` once, or start the scripts with `bash`, as in
`bash build.sh`.

It asks for your sudo password once, installs `build-essential`, `cmake`, `pkg-config`,
`libsdl2-dev` and the OpenCL loader (`ocl-icd-libopencl1`) if they are missing, configures a
Release build in `build/`, compiles it and runs the tests. Options: `--no-tests`, and
`--no-install` to build without touching the system.

For GPU use also install your vendor's OpenCL driver (NVIDIA proprietary driver,
`mesa-opencl-icd` or `rocm-opencl-runtime` for AMD, `intel-opencl-icd` for Intel) and check
it with `./build/hourglass --list-gpus`.

### Windows (Command Prompt)

```bat
build.bat
```

It uses `winget` (included with Windows 10/11) to install Git, CMake and Visual Studio Build
Tools with the C++ workload if they are missing (the Build Tools are several GB and Windows
may ask for permission), then fetches SDL2 through vcpkg into `.vcpkg\`, builds a Release
build in `build\` and runs the tests. If a tool was installed during the run and the script
cannot find it afterwards, open a new Command Prompt and run `build.bat` again. Pass `notests`
to skip the tests.

The executable is `build\Release\hourglass.exe`, with `SDL2.dll` beside it. GPU drivers from
NVIDIA, AMD and Intel already include `OpenCL.dll`.

### By hand

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/hourglass_tests
```

### CMake options

| Option | Default | Meaning |
|---|---|---|
| `HOURGLASS_WITH_SDL` | `AUTO` | `AUTO` uses SDL2 if found, `ON` requires it, `OFF` builds headless only |
| `HOURGLASS_BUILD_TESTS` | `ON` | Build `hourglass_tests` |
| `HOURGLASS_COVERAGE` | `OFF` | Instrument for gcov line coverage (see Testing) |

## 3. Running

```bash
./run.sh                 # Linux: the section of config.json named by "active"
./run.sh wet_sand        # another section of config.json
./run.sh other.json      # another config file
run.bat                  # Windows, same arguments
```

`run.sh` and `run.bat` build first if needed, then start `build/hourglass` (or
`build\Release\hourglass.exe`) with `config.json`. Any further arguments are passed on, for
example `./run.sh wet_sand --gpu off`. You can also call the program directly:
`./build/hourglass -c config.json -p wet_sand`. Without `-c` the built-in defaults are used
(a one minute timer).

Command line options (all optional, they override the file):

| Option | Meaning |
|---|---|
| `-c, --config FILE` | JSON configuration (a bare `FILE` argument works too) |
| `-p, --profile NAME` | Section of a combined config file to run (default: the file's `"active"`) |
| `--list-profiles` | List the sections of the config file (the active one is marked `*`), then exit |
| `-s, --set KEY=VALUE` | Override one setting, e.g. `--set physics.moisture=0.4` (repeatable) |
| `--mode MODE` | `timer` or `particles` |
| `--duration TEXT` | Timer length: `90s`, `5m`, `1h30m`, `01:30:00` |
| `--until DATETIME` | Timer end, local time, e.g. `"2030-01-01 18:30:00"` |
| `--particles N` | Grain count (particle mode) |
| `--seed N` | Random seed for repeatable runs |
| `--gpu MODE` | GPU physics: `auto`, `on`, `off` |
| `--gpu-render MODE` | GPU drawing: `auto`, `on`, `off` |
| `--screensaver` | Run as a screensaver: fullscreen, no cursor, any key, click or mouse movement ends it (Windows also passes `/s`, `/c`, `/p`) |
| `--ticks N` | Run N physics ticks (1/60 s each), then quit. Also bounds a window run |
| `--list-gpus` | List the GPUs OpenCL can use, then exit |
| `--print-config` | Print the full effective configuration, then exit |
| `--check` | Build the world, print what would run, then exit |
| `--headless` | No window. Use with `--ticks N` or `--seconds S`, and `--screenshot FILE.png` |
| `--bench N` | Time N physics ticks and print the speed |

Examples:

```bash
hourglass --duration 3m
hourglass --until "2030-12-31 23:59:00"
hourglass --mode particles --particles 4000 --set physics.tilt=15
hourglass -c config.json -p wet_sand --seed 1
hourglass -c config.json -p timer_1min --check
hourglass -c config.json -p particles_demo --headless --seconds 20 --screenshot shot.png
hourglass -c config.json --set display.fullscreen=true --set display.hud_displayed=true
```

Exit codes: 0 success, 1 configuration error, 2 any other error (for example no display).

### Keys in the window

| Key | Action |
|---|---|
| `Space` | Pause or resume (the timer pauses too) |
| `F` | Flip the hourglass (animated). In timer mode the run restarts with the time still in the upper bulb |
| `R` | Reset and start again |
| `Left` / `Right` | Tilt the glass 5 degrees either way |
| `H` | Show or hide the on-screen text (hidden by default, see `display.hud_displayed`) |
| `F11` | Fullscreen |
| `Esc` or `Q` | Quit |

## 4. Using the GPU

The `gpu` section of the configuration controls it:

| Setting | Default | Meaning |
|---|---|---|
| `gpu.physics` | `"auto"` | `auto`: use an OpenCL GPU for the physics when one is found and the simulation is large enough, otherwise the CPU. `on`: require a GPU (an error if none). `off`: CPU only |
| `gpu.render` | `"auto"` | Hardware accelerated drawing through SDL (falls back to software drawing) |
| `gpu.device` | `0` | Which GPU, as numbered by `--list-gpus` |
| `gpu.min_particles` | `800` | In `auto` mode, simulations with fewer grains stay on the CPU, where they are faster |

The GPU runs the whole physics step (integration, grid binning, contacts, walls, throat
control) as OpenCL kernels, so grains stay in video memory. The CPU implementation is kept
as a reference and as the fallback: if the GPU fails at run time a warning is printed once
and the simulation continues on the CPU. The startup text and the on-screen display say which
one is running. GPU results are statistically the same as the CPU but not identical
bit for bit, because floating point work order differs.

The `gpu_large_pile` section of `config.json` is a 5000 grain example. Compare speeds with:

```bash
hourglass -c config.json -p gpu_large_pile --gpu off --bench 600
hourglass -c config.json -p gpu_large_pile --gpu on  --bench 600
```

## 5. Configuration

All settings live in **`config.json`** at the project root. It is a *combined* file: every
top-level object is a named section ("profile") holding one complete setup, and two special
keys sit beside them:

```json
{
  "active": "timer_1min",
  "display": { "fullscreen": false, "hud_displayed": false, "auto_flip": false },
  "timer_1min":  { "mode": "timer", "timer": { "minutes": 1 } },
  "wet_sand":    { "mode": "particles", "physics": { "moisture": 0.6 } }
}
```

* `"active"` names the section that runs. Override it with `--profile NAME`
  (or `./run.sh NAME`). `--list-profiles` shows what is in the file.
* `"display"` holds the window and GUI settings shared by every section (section 5.9). A
  section can carry its own `"display"` object to override individual values.
* Each section has the layout described below. **Every setting is optional**; anything left
  out uses its default. The section `reference_all_options` lists every setting with its
  default, and `hourglass --print-config` prints the effective settings of the chosen section.
* A single-setup file with no `"active"` key (just `{ "mode": ..., "timer": ... }`) also
  works with `-c FILE`.
* Keys that start with `_` (such as `"_comment"`) are ignored, and `//` or `/* */` comments
  are tolerated.
* Unknown keys print a warning (this catches typos). Out of range numbers are clamped with a
  warning. Unusable values stop the program with a clear message.
* Positions and sizes are world units; the glass is 1000 units tall by default whatever the
  window size. Times are in seconds.
* Colors can be `"#rrggbb"`, `"#rrggbbaa"`, `"#rgb"`, `[r, g, b]`, `[r, g, b, a]` or a name.

```json
{ "mode": "timer",     "timer": { "hours": 1, "minutes": 30, "seconds": 0 } }
{ "mode": "timer",     "timer": { "until": "2030-12-31 23:59:00" } }
{ "mode": "particles", "particles": { "count": 2000 } }
```

### 5.1 `mode`

`"timer"` (default) or `"particles"`.

### 5.2 `timer`

The duration comes from the first of these that is set: `until`, then `duration`, then
`hours` + `minutes` + `seconds`.

| Setting | Default | Description |
|---|---|---|
| `hours`, `minutes`, `seconds` | 0, 1, 0 | Duration parts, added together |
| `duration` | `null` | Text such as `"1h30m15s"`, `"90s"`, `"01:30:00"` |
| `until` | `null` | Future local date and time. An error if it is in the past |
| `time_scale` | 1 | Run the timer clock this many times faster (60 = an hour in a minute) |
| `grains_per_second` | 10 | Grain count = duration x this, limited by `min_grains` and `performance.max_particles` |
| `min_grains` | 60 | Fewest grains for very short timers |
| `on_finish` | `"hold"` | `hold` (stay on the finished glass) or `exit` (quit after 1.5 s). To flip automatically use `display.auto_flip` |
| `finish_sound` | `true` | Beep when time is up |
| `flip_duration` | 1.5 | Seconds the flip animation takes |

**How the timer works.** The grain count follows from the duration. The grain size is chosen
so that many grains fill the upper bulb to `particle.fill_fraction`. The neck is sized for
reliable flow, and a feedback controller applies a viscous plug in the throat so that the
grains left in the upper bulb fall in a straight line to zero at the target time. The sand
flows naturally and still empties on time. If the machine is too slow for real time, the
controller opens the neck wider to keep to the schedule.

### 5.3 `particles`

| Setting | Default | Description |
|---|---|---|
| `count` | 1500 | Number of grains, limited by `performance.max_particles` |

### 5.4 `particle` (both modes)

| Setting | Default | Description |
|---|---|---|
| `size` | `"auto"` | Grain radius in world units, or `"auto"` to fit the count to the upper bulb |
| `size_variation` | 0.12 | Random fraction of radius variation |
| `fill_fraction` | 0.85 | How full the upper bulb is when `size` is `"auto"` |
| `initial_speed` | 0 | Random starting speed of each grain |
| `max_speed` | 1000 | Speed limit (also keeps the simulation stable) |
| `friction` | 0.45 | Grain to grain friction (sets the angle of repose) |
| `restitution` | 0.12 | Bounciness |

### 5.5 `hourglass`

| Setting | Default | Description |
|---|---|---|
| `height` | 1000 | Glass height |
| `width` | 520 | Widest inner width of the bulbs |
| `neck_width` | `"auto"` | Neck width in world units, or `"auto"`. A number is kept exactly: with automatic grain size the grains shrink to pass through it (see `allow_clogging`) |
| `neck_length` | 14 | Straight section of the neck |
| `bulb_shape` | `"classic"` | `classic`, `conical` (uses `bulb_angle`), `bell`, `round`, `parabolic` |
| `bulb_angle` | 42 | Conical only: wall angle from vertical in degrees |
| `allow_clogging` | `false` | Room the automatic grains keep in a neck you set: false gives them 2.8 grain diameters (no jams), true only 1.6, so the sand falls as a thin single-file stream (try `neck_width` 5 to 10). Grains whose `size` you set by hand are never shrunk, so a neck too narrow for them is widened unless this is true |

### 5.6 `physics`

| Setting | Default | Description |
|---|---|---|
| `gravity` | 1 | Multiplier (0.165 is about the Moon, 0 is weightless) |
| `tilt` | 0 | Tilt in degrees, clockwise. 180 is upside down |
| `viscosity` | 0 | Viscous drag of the medium (about 5 oil, 25 or more syrup) |
| `air_resistance` | 1 | Multiplier on quadratic air drag |
| `air_pressure` | 1 | Atmospheres, scales air drag (0 is a vacuum) |
| `bulb_friction` | 0.35 | Grain to glass friction |
| `moisture` | 0 | 0 to 1: liquid bridges, clumping, slower and clustered flow |
| `static_electricity` | 0 | 0 to 1: grains repel each other and cling to the glass |
| `vibration.amplitude` | 0 | Shake strength as a multiple of gravity (try 0.3 to 2) |
| `vibration.frequency` | 25 | Shake frequency in Hz |
| `vibration.axis` | `"both"` | `horizontal`, `vertical`, `both`, `random` |

### 5.7 `performance`

| Setting | Default | Description |
|---|---|---|
| `max_particles` | 6000 | Upper limit on grains |
| `substeps` | 3 | Physics sub steps per frame |
| `iterations` | 4 | Contact solver iterations per sub step |
| `sdf_resolution` | 2.5 | Collision grid cell size in world units |
| `seed` | `null` | Integer for repeatable runs (a fixed default is used when unset) |

### 5.8 `appearance`

| Setting | Default | Description |
|---|---|---|
| `background_color` | `"#14161c"` | Window background |
| `background_color2` | `null` | If set, a vertical gradient to this color |
| `outline_color`, `outline_width` | `"#e6e9ef"`, 6 | Glass outline |
| `glass_color` | `"#9fc4ff"` | Glass fill (hourglass background) |
| `glass_opacity` | 0.12 | Glass transparency, 0 invisible to 1 solid |
| `glass_highlights` | `true` | Reflection streaks |
| `cap_color`, `cap_height` | `null`, 26 | Top and bottom plates (null uses the outline color, 0 hides them) |
| `particle_color` | `"#f0c36a"` | Sand color |
| `particle_opacity` | 1 | Grain transparency |
| `particle_color_variation` | 0.12 | Per grain brightness variation |
| `particle_shading` | `true` | Small highlight on each grain |
| `shadows.enabled` | `true` | Shadows on or off |
| `shadows.color`, `shadows.opacity` | `"#000000"`, 0.4 | Shadow color and strength |
| `shadows.offset`, `shadows.blur` | `[18, 22]`, 8 | Offset and softness in pixels |
| `shadows.particle_shadows` | `true` | Each grain casts a small shadow |

### 5.9 `display` (window and GUI)

| Setting | Default | Description |
|---|---|---|
| `fullscreen` | `false` | Start in fullscreen (`F11` toggles) |
| `hud_displayed` | `false` | Show the on-screen text (time left or grain counts, GPU/CPU, fps). `H` toggles |
| `hud_color` | `null` | Text color; null picks light or dark text to contrast with the background |
| `auto_flip` | `false` | Flip the glass by itself once all the sand has run out. Works in both modes: in timer mode when the timer finishes, in particle mode when the upper bulb is empty |
| `auto_flip_pause_seconds` | 3 | Wait this long after the sand has run out before flipping |
| `auto_flip_pause_milliseconds` | 0 | Added to the seconds above (`2` s and `250` ms wait 2.25 s) |
| `width`, `height` | 800, 900 | Window size in pixels |
| `title` | `"Hourglass"` | Window title |
| `resizable` | `true` | Allow resizing the window |
| `fps` | 60 | Frame rate limit |
| `vsync` | `true` | Request vertical sync where supported |

### 5.10 `gpu`

See section 4.

### Live reload

The window and the screensaver watch the config file they were started with. When it is saved
with new content, the settings are re-read and applied within about half a second: the glass
restarts with the new sand, physics, look and timer, the window title and fullscreen setting
follow, and a windowed glass takes the new `display.width` and `display.height`. If the saved file
does not parse, a message goes to the console and the settings in use are kept until the next save.
`gpu.render` and `display.vsync` are read at start-up only. Command line `--set` overrides still
apply after a reload, and in a combined file the `active` (or `screensaver`) section is chosen again,
so you can switch sections by editing the file.

## 6. Sections in `config.json`

| Section | Shows |
|---|---|
| `timer_1min` | One minute timer (the default `"active"`) |
| `timer_90min_preview` | 1 h 30 m timer previewed at 90x speed |
| `timer_until` | Timer to a date and time (**edit the date, it must be in the future**) |
| `timer_loop` | 20 s timer that beeps, flips itself after 2 s and repeats (`display.auto_flip`) |
| `particles_demo` | 1500 grains, defaults |
| `particles_big_grains` | Few large bouncy grains |
| `wet_sand` | Moisture and clumping |
| `static_electricity` | Charged grains |
| `moon_vacuum` | Low gravity, no air |
| `syrup` | High viscosity medium |
| `shaken` | Vibration and tilt |
| `conical_light_theme` | Conical bulbs, light colors, no shadows |
| `gpu_large_pile` | 5000 grains, GPU physics when available |
| `reference_all_options` | Every option with its default |

## 7. Testing

```bash
./build/hourglass_tests          # all tests
./build/hourglass_tests -q       # quiet
```

The suite covers the JSON parser, configuration, geometry, physics, timer accuracy, the
renderer and PNG writer, the app and command line, and the GPU pipeline. The GPU kernels are
run on the CPU through an emulation layer and compared with the CPU reference, and the OpenCL
loader is exercised against a fake driver library, so none of the tests need a GPU or a display.

Line coverage with gcc and gcov:

```bash
scripts/coverage.sh --missing            # report, listing uncovered lines
scripts/coverage.sh --fail-under 95      # for CI
```

## 8. Troubleshooting

| Problem | What to do |
|---|---|
| `SDL2 not found, building WITHOUT a window` | Install `libsdl2-dev` (Ubuntu) or SDL2 through vcpkg (Windows) and re-run CMake |
| `cannot open the window` | No display is available (for example over SSH). Use `--headless --screenshot` |
| The screensaver never starts (Linux) | Run `hourglass-idle --verbose --delay 5` in a terminal and read what it says. It needs GNOME's idle monitor or `xprintidle` |
| Windows does not list the screensaver | Run `install_screensaver.bat` again, or start it by hand with `hourglass.scr /s`. The installer sets it for your account in the registry |
| `--list-gpus` finds nothing | Install the vendor OpenCL driver. The program still runs on the CPU |
| `gpu.physics is "on" but no GPU` | Use `"auto"`, or fix the driver |
| Timer runs late on a slow machine | Lower `grains_per_second` or `max_particles`, or enable the GPU |
| Sand clogs the neck | Leave `allow_clogging` false, or widen `neck_width` |

## 9. Screensaver

The screensaver is the same program in fullscreen with the cursor hidden. Any key press, mouse
click or real mouse movement ends it (the first half second and small jiggles are ignored). It
reads the same `config.json` and uses every setting in it, so the physics, colors, timer and
`display` options all apply. `display.fullscreen` is always on in this mode.

**Which config and section.** Without `-c` the screensaver looks, in this order, for
`$HOURGLASS_CONFIG`, the per-user config (`%APPDATA%\Hourglass\config.json` on Windows,
`~/.config/hourglass/config.json` on Linux), `config.json` next to the program, then
`config.json` in the current folder. The installers create the per-user copy for you, so you can
edit it without touching the project. In that file a top-level `"screensaver": "section_name"`
picks the section the screensaver runs (the project's file uses `screensaver_loop`, an endless
fall-and-flip using `display.auto_flip`, section 5.9). Without that key the `"active"` section runs.

### Windows

```bat
build.bat
install_screensaver.bat 10       :: start after 10 minutes of inactivity (default 5)
uninstall_screensaver.bat        :: remove it again
```

`build.bat` also builds `build\Release\hourglass.scr`, the same program for the Windows GUI
subsystem (no console window). The installer needs no administrator rights: it copies the
program and `SDL2.dll` to `%LOCALAPPDATA%\Hourglass`, creates `%APPDATA%\Hourglass\config.json`
if it is missing, and selects the screensaver for your account. Windows starts it as
`hourglass.scr /s`; `/p` (the tiny preview in the settings dialog) shows nothing, and `/c` (the
Settings button) opens your `config.json` in your default editor. Try it by hand with
`"%LOCALAPPDATA%\Hourglass\hourglass.scr" /s`. Only the primary monitor is used.

### Ubuntu Linux

Ubuntu's GNOME has no plug-in screensavers, so a small idle watcher starts the program when
you have been inactive:

```bash
./build.sh
./install_screensaver.sh --minutes 10     # default 5; add --dry-run to preview, --uninstall to remove
```

This installs `hourglass` and `hourglass-idle` to `~/.local/bin`, creates
`~/.config/hourglass/config.json` if missing, and runs the watcher at every login as a systemd
user service (or a login autostart entry with `--autostart`, or when systemd user services are
not available). The idle time comes from GNOME's idle monitor (Wayland and X11) or from
`xprintidle` on other X11 desktops (`sudo apt install xprintidle`). Try it by hand with
`~/.local/bin/hourglass --screensaver`. GNOME's own "Screen Blank" time should be longer than
the delay so the screen is not turned off first.

**XScreenSaver** (experimental): `./install_screensaver.sh --xscreensaver` installs a wrapper and
a description file, then add the line `hourglass -root` to the programs list of
`~/.xscreensaver`. XScreenSaver names its window in `$XSCREENSAVER_WINDOW`, and the program draws
into that window instead of opening its own.

## 10. Continuous integration and badges

`.github/workflows/ci.yml` runs on every push and pull request:

1. **test**: builds with SDL2 on Ubuntu and on Windows, runs the whole test suite, a headless
   screenshot, and a short run in a real SDL window (SDL's `dummy` video driver, no display
   needed) in normal and screensaver mode. On Ubuntu it also runs the Python badge tests and the
   shell tests of the idle watcher and installer.
2. **screensaver-windows**: builds `hourglass.scr` and runs it like Windows does (`/p`, then `/s`).
   Informational: it does not turn the main badge red.
3. **coverage**: builds with gcov instrumentation, runs the tests, and fails below 95 percent line
   coverage (`scripts/coverage.sh`). The report is uploaded as an artifact.
4. **badges** (pushes to `main` only): `scripts/make_badges.py` writes `badges/ci-badge.svg`,
   `badges/tests-badge.svg` and `badges/coverage-badge.svg` from the test log and the coverage
   result, and commits them with `[skip ci]`. A failed job turns the badges red instead of leaving
   them stale.

The badges are plain SVG files in `badges/`, referenced by relative path at the top of this README.
They do not use any external badge service. The links assume the repository is
`github.com/BitwiseThought-net/hourglass`; change the three links at the top if yours differs.
