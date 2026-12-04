# Security

Hourglass reads a local JSON file and draws a window. It opens no network connections and does
not run as a service. The screensaver runs as the logged in user and is installed per user
(no administrator rights, no System32).

Please report a vulnerability privately through the repository's "Report a vulnerability"
button (Security tab) rather than a public issue.

Notes for people who run it:

* Treat `config.json` as code you trust: it chooses what is simulated and how large it is.
  Sizes are limited, but a very large `particles.count` or `max_particles` can use a lot of CPU
  and memory.
* The GPU path loads your system's OpenCL driver at run time (System32 only on Windows).
* `build.bat` downloads vcpkg from GitHub and installs SDL2 with it; `build.sh` installs
  packages with apt. Read the scripts before running them.
