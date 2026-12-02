"""JSON configuration loading, defaults, validation and helpers.

Every setting has a default, so a config file only needs the values you want
to change.  Unknown keys produce a warning (typo protection); keys beginning
with an underscore (e.g. "_comment") are ignored, which lets you annotate the
file even though JSON has no comment syntax.
"""
from __future__ import annotations

import copy
import datetime as _dt
import json
import re
import sys

# --------------------------------------------------------------------------
# Defaults.  This dictionary is also the schema: only keys present here are
# accepted from the user file.
# --------------------------------------------------------------------------
DEFAULTS = {
    "mode": "timer",                      # "timer" or "particles"

    "timer": {
        "hours": 0.0,
        "minutes": 1.0,
        "seconds": 0.0,
        "duration": None,                 # e.g. "1h30m", "90s", "01:30:00"
        "until": None,                    # future datetime, e.g. "2026-12-01 18:30:00"
        "time_scale": 1.0,                # >1 runs the clock faster (preview long timers)
        "grains_per_second": 10.0,        # grain count = duration * this (then capped)
        "min_grains": 60,
        "on_finish": "hold",              # "hold" | "flip" | "exit"
        "restart_delay": 3.0,             # seconds before auto flip (on_finish = flip)
        "finish_sound": True,
        "flip_duration": 1.5,             # seconds the flip animation takes
    },

    "particles": {
        "count": 1500,
    },

    "particle": {
        "size": "auto",                   # grain radius in world units, or "auto"
        "size_variation": 0.12,           # +/- fraction of random radius variation
        "fill_fraction": 0.85,            # how full the upper bulb is (auto sizing)
        "initial_speed": 0.0,             # random initial speed (units/s)
        "max_speed": 1000.0,              # speed limit (units/s)
        "friction": 0.45,                 # grain-to-grain friction coefficient
        "restitution": 0.12,              # bounciness 0..1
    },

    "hourglass": {
        "height": 1000.0,                 # world units (the glass is this tall)
        "width": 520.0,                   # widest inner width of a bulb
        "neck_width": "auto",             # inner neck width in world units, or "auto"
        "neck_length": 14.0,
        "bulb_shape": "classic",          # classic | conical | bell | round | parabolic
        "bulb_angle": 42.0,               # conical only: wall angle from vertical (deg)
        "allow_clogging": False,          # if false the neck is kept >= ~2.5 grains wide
    },

    "physics": {
        "gravity": 1.0,                   # 1.0 = default (2500 units/s^2); 0 = weightless
        "tilt": 0.0,                      # degrees, clockwise on screen
        "viscosity": 0.0,                 # viscous (linear) drag of the medium, 1/s
        "air_resistance": 1.0,            # quadratic drag multiplier
        "air_pressure": 1.0,              # atmospheres; scales air resistance
        "bulb_friction": 0.35,            # grain-to-glass friction coefficient
        "moisture": 0.0,                  # 0..1  cohesion / clumping / stickiness
        "static_electricity": 0.0,        # 0..1  grain repulsion + clinging to glass
        "vibration": {
            "amplitude": 0.0,             # shake acceleration as a multiple of gravity
            "frequency": 25.0,            # Hz
            "axis": "both",               # horizontal | vertical | both | random
        },
    },

    "performance": {
        "max_particles": 3000,
        "substeps": 3,
        "iterations": 4,
        "sdf_resolution": 2.5,            # collision grid cell size, world units
        "seed": None,
    },

    "appearance": {
        "background_color": "#14161c",
        "background_color2": None,        # optional: vertical gradient bottom colour
        "outline_color": "#e6e9ef",
        "outline_width": 6.0,             # world units (the glass is 1000 tall)
        "glass_color": "#9fc4ff",         # "hourglass background colour"
        "glass_opacity": 0.12,            # 0 = invisible glass fill, 1 = solid
        "glass_highlights": True,
        "cap_color": None,                # top/bottom plates; null = outline colour
        "cap_height": 26.0,               # world units
        "particle_color": "#f0c36a",
        "particle_opacity": 1.0,          # 0..1
        "particle_color_variation": 0.12, # per-grain brightness jitter
        "particle_shading": True,         # small highlight on each grain
        "shadows": {
            "enabled": True,
            "color": "#000000",
            "opacity": 0.40,
            "offset": [18, 22],           # pixels (x right, y down)
            "blur": 8,                    # pixels
            "particle_shadows": True,
        },
    },

    "window": {
        "width": 800,
        "height": 900,
        "title": "Hourglass",
        "fullscreen": False,
        "resizable": True,
        "fps": 60,
        "vsync": True,
        "show_hud": True,
        "hud_color": None,                # null = automatic light/dark for contrast
    },
}

NUMERIC_LIMITS = {
    # path: (min, max)
    ("timer", "time_scale"): (0.01, 100000.0),
    ("timer", "grains_per_second"): (0.01, 10000.0),
    ("timer", "min_grains"): (2, 100000),
    ("timer", "restart_delay"): (0.0, 3600.0),
    ("timer", "flip_duration"): (0.1, 30.0),
    ("particles", "count"): (1, 200000),
    ("particle", "size_variation"): (0.0, 0.6),
    ("particle", "fill_fraction"): (0.05, 1.0),
    ("particle", "initial_speed"): (0.0, 5000.0),
    ("particle", "max_speed"): (10.0, 5000.0),
    ("particle", "friction"): (0.0, 2.0),
    ("particle", "restitution"): (0.0, 0.95),
    ("hourglass", "height"): (200.0, 5000.0),
    ("hourglass", "width"): (60.0, 5000.0),
    ("hourglass", "neck_length"): (0.0, 500.0),
    ("hourglass", "bulb_angle"): (5.0, 85.0),
    ("physics", "gravity"): (0.0, 50.0),
    ("physics", "tilt"): (-360.0, 360.0),
    ("physics", "viscosity"): (0.0, 5000.0),
    ("physics", "air_resistance"): (0.0, 1000.0),
    ("physics", "air_pressure"): (0.0, 1000.0),
    ("physics", "bulb_friction"): (0.0, 2.0),
    ("physics", "moisture"): (0.0, 1.0),
    ("physics", "static_electricity"): (0.0, 1.0),
    ("physics", "vibration", "amplitude"): (0.0, 20.0),
    ("physics", "vibration", "frequency"): (0.1, 500.0),
    ("performance", "max_particles"): (10, 200000),
    ("performance", "substeps"): (1, 20),
    ("performance", "iterations"): (1, 20),
    ("performance", "sdf_resolution"): (0.5, 20.0),
    ("appearance", "outline_width"): (0.0, 60.0),
    ("appearance", "glass_opacity"): (0.0, 1.0),
    ("appearance", "cap_height"): (0.0, 200.0),
    ("appearance", "particle_opacity"): (0.0, 1.0),
    ("appearance", "particle_color_variation"): (0.0, 1.0),
    ("appearance", "shadows", "opacity"): (0.0, 1.0),
    ("appearance", "shadows", "blur"): (0, 100),
    ("window", "width"): (200, 8000),
    ("window", "height"): (200, 8000),
    ("window", "fps"): (5, 500),
}

CHOICES = {
    ("mode",): ("timer", "particles"),
    ("timer", "on_finish"): ("hold", "flip", "exit"),
    ("hourglass", "bulb_shape"): ("classic", "conical", "bell", "round", "parabolic"),
    ("physics", "vibration", "axis"): ("horizontal", "vertical", "both", "random"),
}

# Keys whose default is None / "auto" and therefore accept more than one type.
FLEXIBLE = {
    ("timer", "duration"), ("timer", "until"),
    ("particle", "size"), ("hourglass", "neck_width"),
    ("appearance", "background_color2"), ("appearance", "cap_color"), ("window", "hud_color"),
    ("performance", "seed"),
}

NAMED_COLORS = {
    "black": (0, 0, 0), "white": (255, 255, 255), "red": (220, 40, 40),
    "green": (50, 190, 80), "blue": (50, 100, 230), "yellow": (240, 210, 60),
    "orange": (240, 150, 40), "purple": (150, 80, 200), "pink": (240, 130, 190),
    "gray": (128, 128, 128), "grey": (128, 128, 128), "brown": (140, 90, 50),
    "gold": (230, 180, 60), "sand": (230, 195, 120), "silver": (192, 192, 192),
    "cyan": (60, 210, 220), "magenta": (220, 60, 200), "navy": (20, 30, 90),
    "teal": (30, 140, 140), "transparent": (0, 0, 0, 0),
}


class ConfigError(Exception):
    """Raised for configuration problems the user must fix."""


def warn(msg):
    print(f"[hourglass] warning: {msg}", file=sys.stderr)


# --------------------------------------------------------------------------
# Loading / merging
# --------------------------------------------------------------------------
def _strip_json_comments(text):
    """Allow // line comments and /* block */ comments outside of strings.

    Plain JSON has no comments, but they are very convenient in a config file,
    so they are tolerated here.
    """
    out, i, n, in_str = [], 0, len(text), False
    while i < n:
        c = text[i]
        if in_str:
            out.append(c)
            if c == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 1
            elif c == '"':
                in_str = False
        elif c == '"':
            in_str = True
            out.append(c)
        elif c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                i += 1
            i += 1
        else:
            out.append(c)
        i += 1
    return "".join(out)


def _merge(defaults, user, path=()):
    result = {}
    for key, dval in defaults.items():
        result[key] = copy.deepcopy(dval)
    for key, uval in user.items():
        if isinstance(key, str) and key.startswith("_"):
            continue
        p = path + (key,)
        if key not in defaults:
            warn(f"unknown setting '{'.'.join(p)}' ignored")
            continue
        dval = defaults[key]
        if isinstance(dval, dict):
            if not isinstance(uval, dict):
                raise ConfigError(f"'{'.'.join(p)}' must be an object")
            result[key] = _merge(dval, uval, p)
        else:
            result[key] = _coerce(p, dval, uval)
    return result


def _coerce(path, default, value):
    name = ".".join(path)
    if path in FLEXIBLE:
        return value
    if path in CHOICES:
        v = str(value).lower()
        if v not in CHOICES[path]:
            raise ConfigError(f"'{name}' must be one of {CHOICES[path]}, got {value!r}")
        value = v
    elif isinstance(default, bool):
        if not isinstance(value, bool):
            raise ConfigError(f"'{name}' must be true or false")
    elif isinstance(default, (int, float)):
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            raise ConfigError(f"'{name}' must be a number, got {value!r}")
        if path in NUMERIC_LIMITS:
            lo, hi = NUMERIC_LIMITS[path]
            if value < lo or value > hi:
                clamped = min(max(value, lo), hi)
                warn(f"'{name}' = {value} is outside {lo}..{hi}; using {clamped}")
                value = clamped
        if isinstance(default, int) and not isinstance(default, bool):
            value = int(round(value))
    elif isinstance(default, str):
        if not isinstance(value, str):
            raise ConfigError(f"'{name}' must be text")
    elif isinstance(default, list):
        if not isinstance(value, list):
            raise ConfigError(f"'{name}' must be a list")
    return value


def load_config(path=None, overrides=None):
    """Read a JSON config (or just defaults) and return the merged dict."""
    user = {}
    if path:
        try:
            with open(path, "r", encoding="utf-8-sig") as fh:
                text = fh.read()
        except OSError as exc:
            raise ConfigError(f"cannot read config file '{path}': {exc}") from exc
        try:
            user = json.loads(_strip_json_comments(text))
        except json.JSONDecodeError as exc:
            raise ConfigError(f"'{path}' is not valid JSON: {exc}") from exc
        if not isinstance(user, dict):
            raise ConfigError("the top level of the config must be a JSON object")
    cfg = _merge(DEFAULTS, user)
    if overrides:
        cfg = apply_overrides(cfg, overrides)
    return cfg


def apply_overrides(cfg, overrides):
    """Apply a nested dict of overrides (from the command line)."""
    cfg = _merge(cfg, overrides)
    return cfg


# --------------------------------------------------------------------------
# Value helpers
# --------------------------------------------------------------------------
def parse_color(value, name="colour"):
    """Return an (r, g, b, a) tuple of ints from '#rrggbb[aa]', a list, or a name."""
    if value is None:
        return None
    if isinstance(value, str):
        s = value.strip().lower()
        if s in NAMED_COLORS:
            c = NAMED_COLORS[s]
            return tuple(c) + (255,) if len(c) == 3 else tuple(c)
        m = re.fullmatch(r"#?([0-9a-f]{6}|[0-9a-f]{8}|[0-9a-f]{3})", s)
        if not m:
            raise ConfigError(f"{name}: cannot understand colour {value!r}")
        h = m.group(1)
        if len(h) == 3:
            h = "".join(ch * 2 for ch in h)
        vals = [int(h[i:i + 2], 16) for i in range(0, len(h), 2)]
        if len(vals) == 3:
            vals.append(255)
        return tuple(vals)
    if isinstance(value, (list, tuple)) and len(value) in (3, 4):
        try:
            vals = [int(v) for v in value]
        except (TypeError, ValueError):
            raise ConfigError(f"{name}: colour list must contain numbers")
        vals = [min(max(v, 0), 255) for v in vals]
        if len(vals) == 3:
            vals.append(255)
        return tuple(vals)
    raise ConfigError(f"{name}: cannot understand colour {value!r}")


_DUR_RE = re.compile(r"(\d+(?:\.\d+)?)\s*([a-z]*)")


def parse_duration(text):
    """'1h30m15s', '90s', '5m', '01:30:00', '2:30' (m:s) -> seconds."""
    s = str(text).strip().lower()
    if not s:
        raise ConfigError("empty duration")
    if ":" in s:
        parts = s.split(":")
        try:
            nums = [float(p) for p in parts]
        except ValueError:
            raise ConfigError(f"bad duration {text!r}")
        if len(nums) == 2:
            return nums[0] * 60 + nums[1]
        if len(nums) == 3:
            return nums[0] * 3600 + nums[1] * 60 + nums[2]
        raise ConfigError(f"bad duration {text!r}")
    total, pos = 0.0, 0
    units = {"h": 3600, "hr": 3600, "hrs": 3600, "hour": 3600, "hours": 3600,
             "m": 60, "min": 60, "mins": 60, "minute": 60, "minutes": 60,
             "s": 1, "sec": 1, "secs": 1, "second": 1, "seconds": 1, "": 1,
             "d": 86400, "day": 86400, "days": 86400}
    for m in _DUR_RE.finditer(s):
        if s[pos:m.start()].strip():
            raise ConfigError(f"bad duration {text!r}")
        unit = m.group(2)
        if unit not in units:
            raise ConfigError(f"unknown time unit {unit!r} in duration {text!r}")
        total += float(m.group(1)) * units[unit]
        pos = m.end()
    if s[pos:].strip():
        raise ConfigError(f"bad duration {text!r}")
    return total


def parse_until(text, now=None):
    """Parse a datetime string.  Naive values are local time."""
    s = str(text).strip().replace("Z", "+00:00")
    try:
        when = _dt.datetime.fromisoformat(s)
    except ValueError:
        when = None
        for fmt in ("%Y-%m-%d %H:%M:%S", "%Y-%m-%d %H:%M", "%Y/%m/%d %H:%M:%S",
                    "%Y/%m/%d %H:%M", "%d/%m/%Y %H:%M", "%m/%d/%Y %H:%M"):
            try:
                when = _dt.datetime.strptime(s, fmt)
                break
            except ValueError:
                continue
        if when is None:
            raise ConfigError(
                f"cannot understand datetime {text!r}; use e.g. '2026-12-31 23:59:00'")
    if when.tzinfo is None:
        when = when.astimezone()          # interpret as local time
    return when


def timer_seconds(cfg, now=None):
    """Return (total_seconds, until_datetime_or_None) for timer mode."""
    t = cfg["timer"]
    now = now or _dt.datetime.now().astimezone()
    if t["until"]:
        when = parse_until(t["until"])
        secs = (when - now).total_seconds()
        if secs <= 0:
            raise ConfigError(
                f"timer.until ({t['until']}) is not in the future "
                f"(now is {now.strftime('%Y-%m-%d %H:%M:%S')})")
        return secs, when
    if t["duration"]:
        secs = parse_duration(t["duration"])
    else:
        secs = float(t["hours"]) * 3600 + float(t["minutes"]) * 60 + float(t["seconds"])
    if secs <= 0:
        raise ConfigError("timer duration must be greater than zero")
    return secs, None
