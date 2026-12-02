<img width="1400" height="840" alt="image" src="https://github.com/user-attachments/assets/5810f01d-ec76-4cd3-a164-2a44443afc71" />

# Hourglass – 2D sand physics simulation

A 2D hourglass drawn in its own window, with sand simulated as thousands of
individual grains (particle physics with friction, bounce, air drag, cohesion,
static charge, vibration and tilt).  It runs from a command prompt on **Windows**
and **Ubuntu Linux** and is configured with a **JSON file**.

* **Timer mode** – give it a duration (hours / minutes / seconds, `"1h30m"`, or a
  future date and time).  The program works out how many grains are needed, fills
  the upper bulb and meters the flow so the sand runs out *at the requested time*.
* **Particle mode** – give it a number of grains and watch them fall; the
  physics settings decide how they behave.

> **Note on "Unreal".**  This is a standalone program (Python + pygame + numpy),
> not an Unreal Engine project.  It has its own window and physics engine, so it
> installs and runs with two `pip` packages and no engine or editor.

---

## 1. Requirements

| | |
|---|---|
| Python | 3.9 or newer (64-bit) |
| Packages | `pygame` ≥ 2.5, `numpy` ≥ 1.23 (listed in `requirements.txt`) |
| OS | Windows 10/11, Ubuntu 20.04 / 22.04 / 24.04 (any desktop session) |
| Hardware | Any CPU from the last ~10 years. No GPU needed (software rendering) |

## 2. Setup

### Windows (Command Prompt or PowerShell)

1. Install Python from <https://www.python.org/downloads/> – tick
   **"Add python.exe to PATH"** in the installer.
2. Open a command prompt in the project folder (the one containing this README) and run:

```bat
python -m venv .venv
.venv\Scripts\activate
python -m pip install --upgrade pip
pip install -r requirements.txt
```

Or just double-click / run **`run.bat`**, which does all of the above the first
time and then starts the program (see [Running](#3-running)).

### Ubuntu Linux

```bash
sudo apt update
sudo apt install -y python3 python3-venv python3-pip
cd path/to/hourglass_sim
python3 -m venv .venv
source .venv/bin/activate
pip install --upgrade pip
pip install -r requirements.txt
```

Or run **`./run.sh`** (make it executable once with `chmod +x run.sh build_exe.sh`),
which does this automatically the first time.

The pygame wheels bundle SDL2, so no extra system libraries are normally needed.
If the window fails to open, see [Troubleshooting](#9-troubleshooting).

## 3. Running

Always run from the project folder, with the virtual environment active
(`run.bat` / `run.sh` activate it for you).

```bash
# Windows:   python run_hourglass.py configs\timer_1min.json
# Ubuntu:    python3 run_hourglass.py configs/timer_1min.json
python run_hourglass.py configs/timer_1min.json
```

Equivalent forms: `python -m hourglass configs/timer_1min.json`.

With no config file the built-in defaults are used (a 1 minute timer).

### Command line options

Options override the same settings in the JSON file.

| Option | Meaning |
|---|---|
| `config` | Path to a JSON config file (optional) |
| `--time DURATION` | Timer mode with this duration: `90s`, `5m`, `1h30m`, `01:30:00` |
| `--until "YYYY-MM-DD HH:MM:SS"` | Timer mode ending at this local date/time (must be in the future) |
| `--particles N` | Particle mode with N grains |
| `--mode timer\|particles` | Force the mode |
| `--time-scale X` | Run the timer clock X times faster (preview long timers) |
| `--tilt DEG` | Tilt the glass (degrees, clockwise) |
| `--seed N` | Repeatable random start |
| `--check` | Validate the config, print the plan (grain count, neck size, flow rate), exit – no window |
| `--frames N`, `--screenshot out.png` | Run N frames at a fixed 60 fps step, optionally save a PNG, then exit |
| `--version`, `-h` | Version / help |

Examples:

```bash
python run_hourglass.py --time 3m
python run_hourglass.py --until "2026-12-31 23:59:00"
python run_hourglass.py --particles 2000 --tilt 15
python run_hourglass.py configs/wet_sand.json --seed 1
python run_hourglass.py configs/timer_1min.json --check
```

### Keyboard controls (in the window)

| Key | Action |
|---|---|
| `Space` | Pause / resume (the timer pauses too) |
| `F` | Flip the hourglass (animated). In timer mode the timer restarts; flipping mid-run returns only the time that is still in the upper bulb, like a real hourglass |
| `R` | Re-read the config file and restart – edit the JSON, press `R` |
| `← / →` | Tilt the glass 5° either way; `↑` levels it |
| `H` | Show / hide the on-screen text |
| `S` | Toggle shadows |
| `F11` | Fullscreen |
| `Esc` or `Q` | Quit |

The window can be resized by dragging its edges.

## 4. Building a standalone executable (optional)

Nothing needs compiling – Python runs the program directly.  If you want a single
file you can copy to a machine without Python, use PyInstaller:

```bat
:: Windows
build_exe.bat
```

```bash
# Ubuntu
./build_exe.sh
```

The result is `dist/hourglass.exe` (Windows) or `dist/hourglass` (Ubuntu).  Run it
exactly like the script, passing a config path: `dist\hourglass.exe configs\timer_1min.json`.
An executable only runs on the OS it was built on.  Copy the `configs` folder next
to it if you want the samples.

## 5. Configuration

A config file is a JSON object.  **Every setting is optional** – anything you
leave out uses the default.  Sections: `timer`, `particles`, `particle`,
`hourglass`, `physics`, `performance`, `appearance`, `window`, plus the top-level
`"mode"`.

* `configs/reference_all_options.json` lists every setting with its default value –
  copy it and delete what you don't need.
* Keys starting with `_` (e.g. `"_comment"`) are ignored, so you can annotate files.
  `//` and `/* */` comments are also tolerated.
* Unknown keys print a warning (catches typos); out-of-range numbers are clamped
  with a warning; unusable values stop the program with a clear message.
* **Units:** positions and sizes are *world units*; the glass is 1000 units tall by
  default, whatever the window size.  Times are seconds.
* **Colours** can be `"#rrggbb"`, `"#rrggbbaa"`, `"#rgb"`, `[r, g, b]`, `[r, g, b, a]`
  or a name (`"gold"`, `"navy"`, `"sand"` …).

Minimal examples:

```json
{ "mode": "timer",     "timer": { "hours": 1, "minutes": 30, "seconds": 0 } }
```
```json
{ "mode": "timer",     "timer": { "until": "2026-12-31 23:59:00" } }
```
```json
{ "mode": "particles", "particles": { "count": 2000 } }
```

### 5.1 Mode

| Setting | Default | Description |
|---|---|---|
| `mode` | `"timer"` | `"timer"` or `"particles"` |

### 5.2 `timer` (timer mode)

The duration is taken from the first of these that is set: `until`, then
`duration`, then `hours` + `minutes` + `seconds` (fractions allowed, e.g. `"minutes": 2.5`).

| Setting | Default | Description |
|---|---|---|
| `hours`, `minutes`, `seconds` | 0, 1, 0 | Duration parts, added together |
| `duration` | `null` | Text such as `"1h30m15s"`, `"90s"`, `"01:30:00"`, `"2:30"` (m:s) |
| `until` | `null` | Future local date-time, e.g. `"2026-12-31 23:59:00"` (ISO 8601 with a time-zone offset also works). Fails if it is in the past |
| `time_scale` | 1.0 | Run the timer clock this many times faster (60 = an hour in a minute). Handy for previewing long timers |
| `grains_per_second` | 10 | Grain count = duration × this, then limited by `min_grains` and `performance.max_particles` |
| `min_grains` | 60 | Fewest grains used for very short timers |
| `on_finish` | `"hold"` | `"hold"` (stay), `"flip"` (flip and restart after `restart_delay`), `"exit"` |
| `restart_delay` | 3.0 | Seconds before the automatic flip |
| `finish_sound` | `true` | Play a short beep when time is up (silently skipped if there is no audio device) |
| `flip_duration` | 1.5 | Seconds the flip animation takes |

**How the timer works.** The grain count follows from the duration and
`grains_per_second` (long timers are capped by `max_particles`, so each grain then
stands for more time).  The grain size is chosen automatically so that this many
grains fill the upper bulb to `particle.fill_fraction`.  The neck is sized for
reliable, non-clogging flow, and a feedback controller applies a "viscous plug"
in the throat so that the number of grains left in the upper bulb falls in a
straight line to zero at the target time.  The sand therefore visibly flows
naturally and still empties on time; the on-screen *Time left* is the schedule
the sand is following.  If the hourglass is paused the timer pauses too.

If the machine is too slow to run the physics in real time, the controller opens
the neck wider to keep to the schedule.

### 5.3 `particles` (particle mode)

| Setting | Default | Description |
|---|---|---|
| `count` | 1500 | Number of grains. Limited by `performance.max_particles` (a warning is printed if it is reduced) |

### 5.4 `particle` (grain properties – both modes)

| Setting | Default | Description |
|---|---|---|
| `size` | `"auto"` | Grain radius in world units, or `"auto"` to size grains so the count fills the upper bulb |
| `size_variation` | 0.12 | Random ± fraction of radius variation (0 = identical grains) |
| `fill_fraction` | 0.85 | How full the upper bulb is when `size` is `"auto"` (0.05–1) |
| `initial_speed` | 0 | Random starting speed of each grain (units/s) – "particle speed" |
| `max_speed` | 1000 | Speed limit (units/s); also keeps the simulation stable |
| `friction` | 0.45 | Grain-to-grain friction (0 = marbles, 1+ = very sticky piles). Sets the angle of repose |
| `restitution` | 0.12 | Bounciness 0–0.95 |

If you give an explicit `size` that is too large for the requested count to fit in
the upper bulb, only as many grains as fit are used and a note is printed.

### 5.5 `hourglass` (shape)

| Setting | Default | Description |
|---|---|---|
| `height` | 1000 | Glass height (world units) |
| `width` | 520 | Widest inner width of the bulbs |
| `neck_width` | `"auto"` | Inner neck width in world units, or `"auto"` (≈3.6 grain diameters, wider if a fast timer needs it) |
| `neck_length` | 14 | Length of the straight section of the neck |
| `bulb_shape` | `"classic"` | `classic` (smooth S-curve), `conical` (straight funnel, uses `bulb_angle`), `bell` (flared trumpet), `round` (spherical bulb), `parabolic` |
| `bulb_angle` | 42 | Conical only: wall angle from vertical in degrees (5–85) |
| `allow_clogging` | `false` | When `false` the neck is never narrower than ~2.8 grain diameters (real sand arches and jams in narrower openings). Set `true` to allow a narrow, jam-prone neck |

### 5.6 `physics`

| Setting | Default | Description |
|---|---|---|
| `gravity` | 1.0 | Multiplier. 1 = default (2500 units/s², slowed for viewing), 0.165 ≈ Moon, 0 = weightless |
| `tilt` | 0 | Glass tilt in degrees, clockwise. 180 = upside down (sand starts in what is now the upper bulb) |
| `viscosity` | 0 | Viscous drag of the surrounding medium (1/s). 0 = none, ~5 = oil, 25+ = syrup |
| `air_resistance` | 1.0 | Multiplier on quadratic air drag (0 = none) |
| `air_pressure` | 1.0 | Atmospheres; scales air drag. 0 = vacuum, 5+ = dense gas |
| `bulb_friction` | 0.35 | Grain-to-glass friction |
| `moisture` | 0 | 0–1. Liquid bridges between grains: clumping, slower and clustered flow, sticks to glass, higher friction |
| `static_electricity` | 0 | 0–1. Grains repel one another (loose, spread-out pile) and cling to the glass |
| `vibration.amplitude` | 0 | Shake strength as a multiple of gravity (try 0.3–2) |
| `vibration.frequency` | 25 | Shake frequency in Hz |
| `vibration.axis` | `"both"` | `horizontal`, `vertical`, `both`, `random` |

Tilt, vibration and gravity are applied as forces in the glass's own frame, so
they work during the flip animation, and a vibrating glass also jitters slightly on screen.
Bulb shape, neck width, bulb angle and bulb friction together set how the sand
funnels – they are the "bulb angle and shape" controls.

### 5.7 `performance`

| Setting | Default | Description |
|---|---|---|
| `max_particles` | 3000 | Upper limit on grains (both modes) |
| `substeps` | 3 | Physics sub-steps per frame (more = more accurate, slower) |
| `iterations` | 4 | Contact solver iterations per sub-step (more = stiffer, less overlap) |
| `sdf_resolution` | 2.5 | Collision grid cell size in world units (smaller = smoother walls, slower start-up) |
| `seed` | `null` | Integer for repeatable runs |

### 5.8 `appearance`

| Setting | Default | Description |
|---|---|---|
| `background_color` | `"#14161c"` | Window background |
| `background_color2` | `null` | If set, the background is a vertical gradient from `background_color` (top) to this colour |
| `outline_color` | `"#e6e9ef"` | Glass outline |
| `outline_width` | 6 | Outline thickness (world units) |
| `glass_color` | `"#9fc4ff"` | Hourglass background (the glass fill) colour |
| `glass_opacity` | 0.12 | Glass transparency: 0 = invisible fill, 1 = solid |
| `glass_highlights` | `true` | Light reflection streaks on the glass |
| `cap_color` | `null` | Top/bottom plates; `null` = outline colour |
| `cap_height` | 26 | Plate thickness (0 hides them) |
| `particle_color` | `"#f0c36a"` | Sand colour |
| `particle_opacity` | 1.0 | Grain transparency |
| `particle_color_variation` | 0.12 | Per-grain brightness variation |
| `particle_shading` | `true` | Small 3-D highlight on each grain |
| `shadows.enabled` | `true` | Drop shadow behind the glass, and shading of grains against the glass |
| `shadows.color` | `"#000000"` | Shadow colour |
| `shadows.opacity` | 0.40 | Shadow strength |
| `shadows.offset` | `[18, 22]` | Shadow offset in pixels (right, down) |
| `shadows.blur` | 8 | Shadow softness in pixels |
| `shadows.particle_shadows` | `true` | Each grain casts a small shadow inside the glass |

### 5.9 `window`

| Setting | Default | Description |
|---|---|---|
| `width`, `height` | 800, 900 | Window size in pixels |
| `title` | `"Hourglass"` | Window title |
| `fullscreen` | `false` | Start fullscreen |
| `resizable` | `true` | Allow resizing |
| `fps` | 60 | Frame-rate limit |
| `vsync` | `true` | Request vertical sync where supported |
| `show_hud` | `true` | On-screen time / grain counts / key hints (`H` toggles) |
| `hud_color` | `null` | Text colour; `null` picks light or dark text automatically to contrast with the background |

## 6. Sample configs (`configs/`)

| File | Shows |
|---|---|
| `timer_1min.json` | One-minute timer |
| `timer_90min_preview.json` | 1 h 30 m timer previewed at 90× speed |
| `timer_until.json` | Timer to a date/time (**edit the date – it must be in the future**) |
| `timer_loop.json` | 20 s timer that beeps, flips and repeats |
| `particles_demo.json` | 1500 grains, defaults |
| `particles_big_grains.json` | Few large bouncy red grains |
| `wet_sand.json` | Moisture / clumping |
| `static_electricity.json` | Charged grains |
| `moon_vacuum.json` | Low gravity, no air |
| `syrup.json` | High viscosity medium, amber glass |
| `shaken.json` | Vibration + tilt |
| `conical_light_theme.json` | Conical bulbs, light colour scheme, no shadows |
| `reference_all_options.json` | Every option with defaults |

## 7. Performance tips

* Physics cost grows with grain count.  On a typical laptop 1000–2000 grains
  hold 60 fps; the default cap of 3000 is roughly 30–40 fps.  Moisture and static
  electricity add cost because grains interact over a longer range.
* For very long timers the grain count is capped, so each grain represents more
  time and the sand trickles slowly – this is intentional.
* To go faster: lower `performance.substeps` to 2 or `iterations` to 3, lower
  `window.fps`, turn off `shadows.particle_shadows`, or shrink the window.
* To go bigger: raise `performance.max_particles` (and expect lower frame rates).
* Start-up takes 1–3 s while the collision field is built.

## 8. Checking your config without opening a window

```bash
python run_hourglass.py my_config.json --check
```

prints the grain count, grain size, neck width (in absolute units and in grain
diameters), the required flow rate and any notes or warnings.

Automated tests (numpy only, no window needed):

```bash
python tests/test_headless.py
```

## 9. Troubleshooting

| Problem | Fix |
|---|---|
| `pygame is not installed` | Activate the virtual environment, then `pip install -r requirements.txt` |
| `python` not found on Windows | Reinstall Python with *Add to PATH*, or use `py` instead of `python` |
| Ubuntu: `externally-managed-environment` error from pip | Use the virtual environment as shown in Setup |
| Ubuntu: no window / `No available video device` | A graphical session is required. Over SSH use `ssh -X`; on WSL use Windows 11 WSLg. For a quick smoke test without a display use `--frames 120 --screenshot test.png` |
| Wayland/X11 issues on Ubuntu | Try `SDL_VIDEODRIVER=x11 python3 run_hourglass.py …` |
| "timer.until … is not in the future" | Edit the date in the config or use `--time` |
| Sand doesn't run out on time / warning about the neck | Use a wider `hourglass.neck_width` (or `"auto"`), lower `grains_per_second`, or reduce `time_scale` |
| Sand clogs in the neck | Widen the neck; keep `allow_clogging` false; reduce `moisture` / `static_electricity` / `friction` |
| Slow / choppy | See [Performance tips](#7-performance-tips) |
| No beep | There is no audio device or the mixer failed; the timer still works. Set `finish_sound` to `false` to silence the check |
| A config setting is ignored | Check the console for an "unknown setting" warning – it is probably misspelled or in the wrong section |

## 10. Project layout

```
run_hourglass.py          launcher (python run_hourglass.py config.json)
hourglass/
  app.py                  command line, window loop, keyboard controls
  config.py               defaults, JSON loading, validation, colour/duration parsing
  world.py                builds geometry, grains, neck size and timer from a config
  geometry.py             hourglass outline, collision distance field, grain packing
  physics.py              particle physics (contacts, friction, drag, cohesion, static, vibration)
  timer.py                grain count planning and the flow governor
  render.py               pygame drawing (glass, shadows, grains, text)
configs/                  sample JSON files
tests/test_headless.py    regression tests (no window)
requirements.txt  run.bat  run.sh  build_exe.bat  build_exe.sh
```

### How the physics works (short version)

Each grain is a disc.  Every frame is split into sub-steps: forces are applied
(gravity, quadratic air drag scaled by pressure, linear medium viscosity,
moisture cohesion, static repulsion/wall attraction, vibration), positions are
predicted, neighbours are found with a spatial grid, and contacts between grains
and with the glass (a signed-distance field of the outline) are resolved
iteratively with Coulomb-style friction.  Velocities are then recovered from the
position change and bounce is added.  Tilt rotates the gravity direction in the
glass's frame.  Fluid-like flow emerges from the thousands of interacting grains.
