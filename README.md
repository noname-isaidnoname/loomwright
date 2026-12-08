# Loomwright

Loomwright is a Linux-first desktop automation language and native C++23 runtime. Scripts use readable `.loom` syntax, are statically checked before running, and execute on a single epoll-based event loop. The language never evaluates code or shell strings.

- **Input:** physical keyboards (and optional mouse buttons) via evdev ioctls on `/dev/input/event*`
- **Output:** `ydotool`/`ydotoold` (preferred for keys/buttons/text) plus a direct `uinput` device for absolute pointer motion, scroll, and fallback output
- **Platforms:** designed for Xorg, XWayland, and native Wayland sessions
- **Safety model:** no embedded code execution, no shell evaluation; `launch` is opt-in and uses an argv vector

## Setup

### Release downloads

GitHub Releases provides x86-64 Linux Arch `.pkg.tar.zst`, `.deb`, `.rpm`, binary
`.tar.gz`, AppImage and source archives, plus `SHA256SUMS`. Nightly builds are prereleases
and may be untested. Verify downloads with `sha256sum -c SHA256SUMS` (download
all files listed first). Install the native package with your distribution's
package manager, or extract the binary tarball and run its `bin/loomwright`.
For the AppImage, `chmod +x loomwright-*.AppImage` and run it with the usual CLI
arguments, for example `./loomwright-*.AppImage --version`. If FUSE is unavailable,
use `APPIMAGE_EXTRACT_AND_RUN=1 ./loomwright-*.AppImage --version`.

On Arch Linux, install the downloaded Arch package with:

```bash
sudo pacman -U ./loomwright-*.pkg.tar.zst
```

The Arch package registers `.loom` files with the desktop and installs a
system-wide default application association. An existing unowned
`/etc/xdg/mimeapps.list` can cause an installation conflict; do not overwrite
it without reviewing your existing desktop associations. The other release binaries are
built on Ubuntu 24.04 (glibc 2.39 baseline); older systems may need a source
build. Packages do not install input permissions or optional
desktop tools; see the setup and permissions instructions below.

Every native package (Arch, DEB, RPM and the binary tarball) also installs the
desktop integration files, so Loomwright shows up in your application menu with
its icon and `*.loom` files can be opened from a file manager:

- an application entry named *Loomwright*,
- a scalable icon that follows your theme,
- the `application/x-loomwright` MIME type for `*.loom` files,
- an AppStream metainfo file,
- `loomwright-terminal`, which runs a script inside a terminal emulator so its
  output stays visible.

The AppImage carries the icon, desktop entry and metainfo inside the image.

### Build from source

You need a C++23 compiler (Clang 19+ or GCC 13+), CMake ≥ 3.25, Ninja, pkg-config, and X11/XCB/libpng development headers. GTK3 and Wayland development headers enable native Wayland panels; without them, panels use X11/Xwayland.

Clang is the reference compiler: the release artifacts are built with Clang 16 or newer, and it produces the fastest runtime build (see [docs/benchmark.md](docs/benchmark.md)). GCC 13 or newer is supported as well, and the CI workflow builds and tests with both.

Debian/Ubuntu:

```bash
sudo apt install cmake ninja-build pkg-config clang libx11-dev libxcb1-dev libpng-dev libgtk-3-dev libwayland-dev
```

Arch:

```bash
sudo pacman -S cmake ninja pkgconf clang libx11 libxcb libpng gtk3 wayland
```

Build and install:

```bash
./scripts/install.sh                              # installs into /usr/local
PREFIX="$HOME/.local" ./scripts/install.sh        # install into a writable prefix
```

`scripts/install.sh` builds and installs Loomwright. It never uses `sudo`. It also
installs the desktop entry, icon, MIME type and `loomwright-terminal` launcher,
so the application menu and file manager pick them up. To install the binary
alone, run:

```bash
LOOMWRIGHT_CMAKE_ARGS=-DLOOMWRIGHT_DESKTOP_INTEGRATION=OFF ./scripts/install.sh
```

On Arch-based distributions, you can build and install a native package:

```bash
cd packaging/arch
makepkg -si   # builds and installs loomwright
```

## Quick start

```bash
loomwright --init my-first-script
loomwright --check my-first-script.loom
loomwright --docs
loomwright --run my-first-script.loom
```

A script path without an extension receives `.loom`.

## CLI

```text
loomwright --init <script-name> [--force]
loomwright --check <script-path-or-dir>
loomwright --plan <script-path>
loomwright --run <script-path> [--dry-run] [--input-device /dev/input/eventN]
           [--input-mode auto|direct|broker]
                [--output-backend auto|ydotool|uinput] [--screen-size WxH]
loomwright --get-mouse-pos
loomwright --docs [topic]
loomwright --list-api
loomwright --devices
loomwright --broker
loomwright --screen
loomwright --doctor
loomwright --version
```

- `--check` does static checking only; it does not open input devices or start the runtime. Its PATH may be a `.loom` file or a directory; a directory is scanned non-recursively for `*.loom` files in lexicographic order, and the run ends with a summary such as `Checked 4 script(s): 3 ok, 1 with errors.` It rejects unknown function names, wrong argument counts, `break` outside a loop, and `return` outside a function. Diagnostics are printed as `path:line:column: error: message` with the offending source line and a caret under the column; parse errors use the same excerpt.
- `--plan` parses and statically checks one script, then prints a deterministic runtime plan: the effective options, every event binding with its source line, consumed/remapped keys and named mouse holds, output facts (backend, uinput pointer, ydotool typing/keys, `launch` actions), GUI panels and handlers, and user functions. It never opens input devices, the broker, uinput, GTK or the scheduler, and it rejects a directory (`--check` is the directory scan). Warnings are printed but do not fail the command; parse or checker errors return 2 with the usual caret excerpt.
- `--get-mouse-pos` uses a native Wayland overlay in a Wayland session (built with GTK3/wayland-client) and X11/Xwayland otherwise. `--doctor` shows which backend and active-window sources this environment has.
- `--run` refuses scripts with checker errors. Use `--dry-run` to log output actions without injecting them (live key listening still needs evdev permissions).
- `--broker` reports the connected scripts, watched devices, claimed keys and conflicts of the shared input broker. It does not start the broker or change any claims.
- Stop a running script with the panic key (**PAUSE** by default) or `Ctrl+C`. Set `option panic = "none"` to disable the panic key (not recommended).

## Example

`examples/two_spots.loom` shows independent A/D mouse holds with coordinate warps:

```loom
loom "two-spots" {
    option output = "auto"
    option panic = "PAUSE"

    consume key A
    consume key D

    when key A goes down {
        cursor warp 640, 420
        mouse left hold as spot_a
    }
    when key A goes up {
        mouse left free as spot_a
    }

    when key D goes down {
        cursor warp 1080, 420
        mouse left hold as spot_d
    }
    when key D goes up {
        mouse left free as spot_d
    }
}
```

Named mouse holds are reference-counted: if A and D overlap, the left button stays held until both holds are released.

## Language overview

`option compositor = "auto"` (the default, also used when omitted) chooses
native Wayland panels when a Wayland session and native support are available,
otherwise X11/Xwayland. Set `"wayland"` to require a native Wayland session,
or `"x11"` to require an accessible X11/Xwayland display. These choices affect
persistent `gui` panels, not evdev input or uinput output.
The separate `--get-mouse-pos` picker uses the same runtime detection: a
Wayland session with GTK3 and wayland-client gets a native full-screen overlay;
otherwise it uses X11/Xwayland when `DISPLAY` is set. Both need a screenshot
tool (for example grim on wlroots or spectacle on KDE). Wayland has no portable
global pointer or window-query protocol, so native coordinates come from the
output the overlay covers, and `active_window_title()` /
`active_window_class()` use the compositor's `zwlr_foreign_toplevel_manager_v1`
when it is offered. `active_window_pid()` and `active_window_process()` stay
empty unless `xdotool` or `kdotool` supplies a PID; on compositors with neither
a toplevel protocol nor a query tool, the string helpers return empty values.
Compositor window placement and always-on-top behavior are controlled by the
Wayland compositor and may differ from X11.
When `WAYLAND_SOCKET` is supplied, native panels and the native picker need a
named `WAYLAND_DISPLAY` (the socket is owned by the caller).
When screen detection cannot determine the size on Wayland, set
`option screen = "WIDTHxHEIGHT"` explicitly for coordinate-based actions.

```loom
loom "sample" {
    option output = "auto"
    option panic = "PAUSE"

    remap key F10 to ENTER

    func double(x) {
        return x * 2
    }

    when key F8 goes down {
        cursor center
        mouse left tap
        log "triggered"
    }

    when key F9 stays held every 100ms {
        log "F9 is still held"
    }

    when key CTRL+ALT+T goes down {
        set value = double(21)
        log "chord: " + str(value)
    }

    when mouse left goes down {
        key CTRL press
    }
    when mouse left goes up {
        key CTRL free
    }
}
```

Run `loomwright --docs` for the full guide. Useful topics: `events`, `pointer`, `mouse`, `keyboard`, `input`, `desktop`, `flow`, `expressions`, `lists`, `maps`, `strings`, `functions`, `ahk`.

| Area | Highlights |
|---|---|
| Events | key/mouse down/up/held, chords, timer, app start |
| Pointer | absolute warp, relative move, glide, center |
| Mouse | hold/free/tap with independent tokens |
| Keyboard | press/free/tap chords, `type`, AHK-style `send`, native `remap`, `consume key` |
| Desktop | scroll, clipboard, notifications, opt-in launch, active-window queries, GUI dialogs/panels |
| Flow | variables, compound `set` (`+=`, `-=`, `*=`, `/=`, `%=`), `COND ? THEN : ELSE`, `in` membership, if/else if, for/repeat/while (including indexed `for`), break/continue, wait, assert, log |
| Data | lists with literals, indexing and slicing, `split`/`join`/`sort`/`append`/`reverse`/`count`, ordered maps with literals, indexing, `has`/`keys`/`values`/`map_set`/`map_remove` and `+` merging, string helpers, `sum`/`avg` |
| Functions | user-defined `func` with parameters and `return` |

### Expressions

```loom
set label = score >= 60 ? "pass" : "retry"
set picked = enabled ? first(items) : last(items)  # only one arm runs
set known = "beta" in items       # list membership
set has_key = "name" in person    # map key membership
set present = "ell" in "hello"    # substring membership
set absent = not ("z" in items)   # use not (...) rather than a not-in operator
```

`COND ? THEN : ELSE` uses the same truthiness as `if`, evaluates only the
selected arm, and groups right to left. The false values are `0`, `0.0`,
`false`, `""`, `[]`, `{}`, and `none`; everything else is true. `VALUE in
CONTAINER` is true for a list element, a map key, or a substring of a string;
it shares the comparison precedence. See `loomwright --docs expressions` for
the full operator list.

### Lists

```loom
set items = ["alpha", "beta"]
set first = items[0]          # negative indexes count from the end
set pair = items[0:2]         # slice: ["alpha", "beta"]
set starter = items[:1]       # ["alpha"]
set tail = items[1:]          # ["beta"]
set copy = items[:]           # a new list with every element
set more = items + ["gamma"]  # a new list
call append(items, "delta")   # changes the list in place
set joined = join(items, ", ")
set reversed = reverse(items)  # a new list; the original is unchanged
set head = first(items)
set matches = count(items, "alpha")
```

A slice `LIST[START:END]` returns a new list from the inclusive `START` to the
exclusive `END`. Either bound may be omitted (`LIST[:END]`, `LIST[START:]`,
`LIST[:]`) and bounds are full expressions. Negative bounds count from the end,
out-of-range bounds are clamped instead of raising an error, and an inverted
range yields an empty list. The result is always a fresh list, so appending to
it cannot change the source.

`reverse` also accepts a string, and `first`, `last`, `count` and `contains`
read lists without changing them. Math helpers include `pow(base, exp)`,
`sign(x)`, `gcd(a, b)`, `lcm(a, b)`, `sum(list)` and `avg(list)`;
`title(text)` title-cases ASCII letters. Run `loomwright --docs functions` for
the exact semantics and edge cases.

### Maps

```loom
set person = {"full name": "Ada", age: 36}
set empty = {}
set name = person["full name"]   # "Ada"
set missing = person["missing"]  # none; a missing key is not an error
set age = person["age"]          # 36

set m = {a: 1, b: 2}
set merged = m + {b: 20, c: 30}  # {"a": 1, "b": 20, "c": 30}
call map_set(m, "c", 3)          # changes m in place
set removed = map_remove(m, "b") # 2; changes m in place
set count = len(m)
set has_a = has(m, "a")
set names = keys(m)              # insertion order
set nums = values(m)
set in_map = "a" in m            # membership uses the same key coercion
for key, value in m {
    log key + " = " + str(value)
}
```

A key is a quoted string or a bare identifier taken exactly as written. Values
are full expressions and may call functions or wait. Maps are ordered:
literals, `keys`, `values`, iteration and the text form all follow insertion
order. A duplicate key in a literal keeps its first position and the last value
wins. `MAP + MAP` returns a fresh map (left order, right values win, new right
keys appended) and does not mutate either operand; `set m += {...}` uses the
same merge. Slicing still requires a list.

### Loops and functions

```loom
for i = 1 to 10 {
    if i == 5 {
        continue
    }
    log str(i)
}

for item in items {
    log item
}

for index, item in items {
    log str(index) + ": " + item
}

for key in person {
    log key
}

for key, value in person {
    log key + " = " + str(value)
}

func double(x) {
    return x * 2
}
set value = double(21)   # 42
set value += 8           # 50; also -=, *=, /= and %=
```

`set NAME += EXPR` (and the other compound forms) reads the current value,
applies the same operator as the matching expression, and writes the result
back. The variable must already exist; string and list `+=` concatenate, and
map `+=` merges like `MAP + MAP`.

`break` and `continue` work in `for`, `repeat`, and `while` loops. A `func`
declaration lives at the top level of the `loom` block. A function has its own
scope: its parameters and the variables it assigns stay inside the call. It
can read the script's variables but cannot change them, so return a value
instead.

### Chord bindings

```loom
when key CTRL+ALT+T goes down {
    log "Ctrl+Alt+T"
}
```

The last key of the chord is the primary key and the ones before it must be
physically held when it goes down. Use the whole chord to address the
binding, for example `call set_hotkey_enabled("CTRL+ALT+T", false)`.


## Runtime setup (evdev + output)

Loomwright reads global physical input through evdev. Output uses `ydotoold` for keys/buttons/text and Loomwright's own `uinput` device for absolute pointer motion.

1. **Install/start ydotoold** (required for `ydotool` output):
   ```bash
   sudo apt install ydotool   # or your distro's package
   ydotoold                   # run in your logged-in session; keep it running
   ```
   The socket can be overridden with `YDOTOOL_SOCKET`.

2. **Grant input access**:
   ```bash
   loomwright --devices
   ```
   If event nodes are not readable, configure input-device permissions (for example an `input` group or a narrow udev rule). Log out/in after group changes. Do not run Loomwright as root to bypass permissions.

3. **Check coordinates**:
   ```bash
   loomwright --screen
   loomwright --get-mouse-pos   # left-click prints x,y; right-click/Esc cancels
   ```
   Set `option screen = "WIDTHxHEIGHT"` or pass `--screen-size WIDTHxHEIGHT` if auto-detection is wrong.

Both output backends need `/dev/uinput` access. Pointer motion, scrolling, and key consumption all rely on it. If `/dev/uinput` is missing, `sudo modprobe uinput` may help when your kernel supports it.

## Backend notes

- `output = "auto"` prefers `ydotool` when the client and daemon socket exist; otherwise it uses `uinput` when writable.
- `ydotool` handles buttons/keys/text. Loomwright still uses its own absolute `uinput` pointer for `cursor warp`/`move`/`scroll` (ydotool 1.0.x absolute motion is unreliable).
- `uinput` creates an absolute pointer plus keys/buttons/relative axes. `ydotool` is preferred for non-US layouts and Unicode text.
- `consume key NAME` and `remap key` use `/dev/uinput` to replay the keys they don't consume.

## Running multiple scripts

Run scripts in separate terminals or processes as usual. By default, Loomwright starts a local input broker on demand. Scripts sharing the broker can listen to the same keyboard and consume or remap different keys without blocking one another. All subscribed scripts see the physical key edges, including consumed keys; the desktop receives each unconsumed event once. A panic key configured by any live, non-dry-run client passes through to the desktop. `--dry-run` still sees physical input but does not change what the broker consumes.

The broker is shared by invocations of the same user with the same `$XDG_RUNTIME_DIR` (or by that user when it is unset). It exits automatically when no scripts need it and any captured keys have been released. Release held keys before starting the first consuming script. Use `--input-mode direct` only for standalone runs; a direct-mode script or another remapper cannot share an exclusive grab on the same keyboard. `--doctor` reports whether the broker is running, and `loomwright --broker` lists its connected scripts, watched devices, consumed keys and shared holds. A conflict is reported when two scripts consume the same key on the same device (both suppress and act on the same physical edge) or hold the same synthetic key or button (coordinated to one injection, but still worth knowing about). Each conflict names the scripts and the device.

Scripts sharing the broker also share synthetic key and button injection: when two scripts hold the same key or button it is injected once and released only after the last one frees it. A script that stops or disconnects drops only its own claims, and `mouse_held()` sees buttons held by any script. Shared keys and buttons are injected through one broker-owned backend selected with `auto`; pointer motion and `send TEXT` still use each script's own `output` backend. `--input-mode direct` and `--dry-run` do not claim shared output.

## Contributing

See the [contributing guide](docs/contributing.md).

## License

MIT. See `LICENSE`.
