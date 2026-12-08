#include "docs.hpp"

#include <cctype>
#include <string>
#include <vector>

#include "value.hpp"

namespace loomwright {
namespace {

const char* const kGuide = R"DOC(LOOMWRIGHT LANGUAGE GUIDE
======================

Loomwright is a Linux desktop automation language. A .loom file is parsed and
checked before it is run. It is deliberately its own small syntax, not a
general-purpose language and not AutoHotkey.

A minimal file
--------------

    loom "hello" {
        option input = "evdev"
        option output = "auto"
        option panic = "PAUSE"

        when key F8 goes down {
            log "F8 pressed"
        }
        when key F8 goes up {
            log "F8 released"
        }
    }

Syntax rules
------------

* A file contains one `loom "name" { ... }` block.
* Top-level declarations are `option name = value`, `remap key SOURCE to TARGET`,
  `gui "title" { ... }`, `func NAME(params) { ... }`, and `when ... { ... }`.
* Blocks use braces. Each action occupies one line; comments begin with #.
* Strings use single or double quotes. Escape sequences include \\, \n, \t.
* Durations: 25ms, 0.5s, 2m, 1h. A bare number in a duration position means seconds.
* Expressions support + - * / %, comparisons, `in`, and/or/not, parentheses,
  variables, literals, function calls, and the ternary `COND ? THEN : ELSE`.
  Booleans are true and false.

Values
------

A value is an integer, a float, a boolean, a string, a list, an ordered map, or
no value. The no value is written `none`; a function without a result returns
it.

    log 1          # 1
    log 1.5        # 1.5
    log true       # true
    log "text"     # text
    log [1, 2]     # [1, 2]
    log {"name": "Ada", "age": 36}   # {"name": "Ada", "age": 36}

`str(x)` is the plain text of a value and `bool(x)` its truthiness. A float
keeps a fractional part in its text, so `str(1.0)` is `1.0`. The false values
are 0, 0.0, false, "", the empty list `[]`, the empty map `{}`, and no value;
everything else is true.

Event triggers
--------------

    when key A goes down { ... }       # first physical key-down edge
    when key A goes up { ... }         # final physical key-up edge
    when key A stays held every 80ms { ... }  # repeating while held
    when mouse left goes down { ... }  # physical mouse-button press
    when mouse left goes up { ... }    # physical mouse-button release
    when mouse left stays held every 80ms { ... }
    when timer every 2s { ... }        # periodic event
    when app starts { ... }            # one time at runtime start
    when gui BUTTON clicked { ... }    # persistent panel button
    when gui window closes { ... }     # handle a panel close

Chord bindings
--------------

    when key CTRL+ALT+T goes down { ... }

The last key of the chord is the primary key; every key before it must be
physically held when the primary key goes down. The binding fires only while
the modifiers are down, and its `goes up` edge runs when the primary key is
released. Use the full chord to address the binding:
`call set_hotkey_enabled("CTRL+ALT+T", false)`. Modifier names are canonical
key names, so `CTRL` means the left control key; write `RIGHTCTRL` for the
right one. `event_key` inside a chord handler is the primary key.

Persistent GUI panels
---------------------

    gui "Settings" {
        label "Interval:"
        input interval = "1.0"
        button apply = "Apply"
    }
    when gui apply clicked {
        log gui_value("interval")
        call gui_set_text("apply", "Applied")
    }

Panels use native Wayland in a Wayland session when built with GTK3 and
wayland-client, otherwise X11/Xwayland. Inputs and buttons have unique
script-wide IDs.
`gui_value(id)` reads an input, `gui_set_text(id, text)` updates an input or
button, and `gui_set_visible(title, boolean)` shows or hides a panel. Closing a
panel stops the script unless a `when gui window closes` handler is declared.
The GUI is non-modal; timers and input continue while it is open.

Mouse events read the BTN_* buttons on /dev/input/event* mice. Buttons are
left, right, middle, side, and extra. Loomwright observes a mouse in coexistence
mode: it never grabs the device, so the physical click still reaches
applications. A mouse event can add an action (for example hold Ctrl while the
button is down) but cannot suppress or replace the click. Mouse buttons and
keyboard keys share `stays held` and `event_key` semantics but use separate
names, so the LEFT arrow key and the left mouse button never collide.

A `stays held every DURATION` block ticks on a fixed schedule: time spent
inside the block is part of the interval, not added to it, so one 5ms tap in an
`every 10ms` block repeats every 10ms. A block that overruns its interval skips
whole ticks instead of firing a burst of catch-up ticks.

Keyboard names are Linux input names: A-Z, 0-9, F1-F24, LEFT, RIGHT, UP,
DOWN, ENTER, SPACE, TAB, ESC, BACKSPACE, DELETE, CTRL, SHIFT, ALT, SUPER,
HOME, END, PAGEUP, PAGEDOWN, INSERT, PAUSE. Chords use +, e.g. CTRL+SHIFT+S.

Native remapping
----------------

    remap key Q to SPACE             # Q is swallowed; Space is held with Q
    remap key A to CTRL+B            # source is one key; target may be a chord

A remap is script-wide. Its source is consumed and never reaches applications.
Target keys are pressed when the source goes down and released in reverse order
when it goes up. A remap source cannot be the panic key, be bound by `when key`,
or be declared twice. Use `when key` instead when the source is needed as an
ordinary hotkey.

Send syntax
-----------

    send "hello{enter}"              # type text, then press Enter
    send "^c"                        # Ctrl+C
    send "!{tab}"                    # Alt+Tab
    send "{TAB 3}"                   # three Tab taps
    send "{CTRL down}a{CTRL up}"    # Ctrl+A while explicitly holding Ctrl

Prefixes map to modifiers: ^ = Ctrl, ! = Alt, + = Shift, # = Super. A literal
brace is written `{{}`. Special keys include {ENTER}, {TAB}, {SPACE}, {BS},
{DELETE}, arrows, F1-F24 and key names from the keyboard table. `NAME down`
holds a key until a matching `NAME up`; it is not automatically released at the
end of the string. Repeating tokens use a trailing number, e.g. `{A 3}`.
`send` never invokes a shell or evaluates the text as code.

Actions
-------

    cursor warp 420, 300          # absolute desktop coordinates
    cursor move 20, -10           # relative motion
    cursor glide 900, 500 over 400ms
    cursor center                 # center of configured screen bounds

    mouse left hold as drag_a     # acquire a named hold token
    mouse left free as drag_a     # release only that token
    mouse right tap               # quick click (60ms default)
    mouse middle tap for 150ms

    key CTRL press                 # hold a key down
    key CTRL free                  # release a key
    key CTRL+S tap for 80ms        # press chord, then release in reverse order
    consume key A                  # swallow A (including key-up and autorepeat)
    type "Hello from Loomwright"      # type text via selected output backend
    send "hello{enter}"            # AHK-style text and key tokens
    scroll 0, -3                   # vertical/horizontal wheel (needs /dev/uinput)
    wait 150ms                    # or wait an expression in seconds

    log "diagnostic message"
    notify "automation step complete"  # desktop notification if notify-send exists
    clip write "text"              # set clipboard
    clip read into clipboard_text  # read clipboard into variable
    launch "gnome-calculator"      # requires option allow_launch = true

    set count = 3
    set count += 2          # same as: set count = count + 2
    set count -= 1          # also *=, /= and %=
    if count > 1 {
        log "many"
    } else if count == 1 {
        log "one"
    } else {
        log "none"
    }
    repeat count {
        log "again"
    }
    while count > 0 {
        set count = count - 1
    }
    for i = 1 to 10 {
        log str(i)
    }
    assert count == 0

Loops
-----

    for i = 1 to 10 { ... }         # 1, 2, ... 10 (both ends included)
    for i = 10 downto 1 { ... }     # 10, 9, ... 1
    for i = 1 to 20 step 2 { ... }  # 1, 3, 5, ...
    for item in items { ... }       # every element of a list
    for index, item in items { ... }  # 0-based index and element
    for key in a_map { ... }        # every key of a map, in insertion order
    for key, value in a_map { ... } # key and value pairs
    break                          # leave the loop
    continue                       # skip to the next iteration

The loop variable is an ordinary variable and keeps its value after the loop.
The two-variable form binds a list index or a map key first and the element or
value second. Iteration walks a snapshot, so adding to a list or changing a map
inside the body does not disturb the current pass. `break` and `continue` work
in `for`, `repeat`, and `while` loops. Every loop is capped at 10,000
iterations.

Lists
-----

    set items = ["alpha", "beta"]
    set empty = []
    set first = items[0]           # negative indexes count from the end
    set last = items[-1]
    set pair = items[0:2]          # slice: ["alpha", "beta"]
    set head = items[:1]           # ["alpha"]
    set tail = items[1:]           # ["beta"]
    set copy = items[:]            # a new list with every element
    set more = items + ["gamma"]   # a new list
    set count = len(items)

A list holds strings, numbers, booleans or other lists. Lists are mutable:
`call append(items, "gamma")` adds an element in place, and `call sort(items)`
sorts it. Two lists are equal when they hold the same elements in the same
order.

A slice `LIST[START:END]` returns a **new** list with the elements from the
inclusive `START` up to the exclusive `END`. Either bound may be omitted:
`LIST[:END]` starts at 0, `LIST[START:]` runs to the end, and `LIST[:]` copies
the whole list. Bounds are full expressions, so `items[i+1:n-1]` works.
Negative bounds count from the end as they do for indexing, and a bound outside
the list is clamped rather than raising "index out of range"; if `START` is not
before `END` the result is an empty list. Both bounds are evaluated once, after
the base is known to be a list, and may call functions or wait. The result owns
its own storage, so a later `call append` or `set ... +=` on it never changes
the source list.

Maps
----

    set person = {"full name": "Ada", age: 36}
    set empty = {}
    set name = person["full name"]   # "Ada"
    set missing = person["missing"]  # none; a missing key is not an error
    set age = person["age"]          # 36
    set one = {"1": "one"}[1]        # scalar keys use their string form

    set m = {a: 1, b: 2}
    set merged = m + {b: 20, c: 30}  # {"a": 1, "b": 20, "c": 30}
    set count = len(m)               # 2
    set found = has(m, "a")          # true
    set names = keys(m)              # ["a", "b"]
    set nums = values(m)             # [1, 2]
    call map_set(m, "c", 3)          # changes m in place; returns the map
    set removed = map_remove(m, "b") # 2; changes m in place
    set in_map = "a" in m            # membership uses the key's string form
    for key, value in m {
        log key + " = " + str(value)
    }

A map literal is `{}` or `{KEY: VALUE, ...}`. A key is a quoted string or a
bare identifier taken exactly as written; values are full expressions that may
call functions or wait. Maps are ordered: literal order, `keys`, `values`,
`for key in MAP`, and the text form follow insertion order. A duplicate key in
a literal keeps the first insertion position and the last value wins.

`MAP[KEY]` looks up the key's string form (`m[1]` reads key `"1"`) and returns
`none` when the key is absent; it never raises for a missing key. `MAP + MAP`
returns a new map: left keys keep their positions, right values replace
matching keys, and new right keys are appended. Neither operand changes. Other
operators on maps are errors, and slicing still requires a list. `map_set` and
`map_remove` mutate the shared map storage, so every copy of the variable sees
the change; `map_remove` returns the removed value or `none`.

Functions
---------

    func double(x) {
        return x * 2
    }
    func greet(name, greeting) {
        log greeting + ", " + name
        return name
    }

    when app starts {
        set value = double(21)    # 42
        set name = greet("world", "hello")
    }

A function is declared at the top level of the `loom` block. It returns through
`return`, which may carry a value; `return` without a value returns nothing.
A function has its own scope: the parameters and every variable it assigns
stay inside the call and disappear when it returns. It can read the script's
variables, but it cannot change them, so return a value instead of setting a
script variable. A function may call itself, but the call depth is capped at
32. A function name may not shadow a built-in function.

Expressions and built-in functions
----------------------------------

Variables: screen_width, screen_height, event_key, event_edge, plus names
created with `set` or `clip read into`.

A `set` can also update an existing variable with `+=`, `-=`, `*=`, `/=` or
`%=`. `set NAME += EXPR` reads the current value, applies the same operator as
the `+` expression and writes the result back, so string and list `+=`
concatenate, map `+=` merges like `MAP + MAP`, and `%=` uses the same remainder
rule. The variable must already exist; a compound assignment to an undefined
name is a runtime error.

The ternary expression `COND ? THEN : ELSE` uses the same truthiness as `if`:
0, 0.0, false, "", the empty list `[]`, the empty map `{}`, and no value are
false; everything else is true. It is **lazy**: only the selected arm is
evaluated, so an unselected arm can contain a failing or waiting function
without any effect.
`? :` binds more loosely than every other operator and groups right to left, so
`a ? b : c ? d : e` means `a ? b : (c ? d : e)`. Use parentheses to group the
condition or the middle expression when needed.

`VALUE in CONTAINER` is a membership test with comparison precedence. It checks
list elements with the same equality as `==`, map keys with the same string-form
coercion as `MAP[KEY]`, and substrings when the container is a string. The right
operand must be a list, map, or string; write `not (VALUE in CONTAINER)` instead
of a not-in operator.

Functions: min(a,b,...), max(a,b,...), abs(x), round(x), floor(x), ceil(x),
sqrt(x), pow(base, exponent), sign(x), gcd(a, b), lcm(a, b), sum(list),
avg(list), clamp(value, low, high), int(x), float(x), str(x), bool(x), len(x),
random(), randint(low, high), elapsed(), key_down("A"), mouse_held("left"),
screen_width(), screen_height(), active_window_title(), active_window_class(),
active_window_process(), active_window_pid(), gui_alert("text"), gui_input("label"),
gui_confirm("question"), suspend_hotkeys(true), hotkeys_suspended(),
set_hotkey_enabled("F8", false), hotkey_enabled("F8"), is_number(value),
gui_value(id), gui_set_text(id, text), gui_set_visible(title, boolean),
has(map, key), keys(map), values(map), map_set(map, key, value),
map_remove(map, key). The screen_width/screen_height variables are also
available without parentheses.
Use `call gui_alert("done")` and `call set_hotkey_enabled("F8", false)` when the
function only performs an action and produces no useful value.

`pow` always returns a float and keeps the IEEE result of an undefined real
power, so `pow(-1, 0.5)` is NaN rather than an error. `sign` returns -1, 0 or 1
and rejects NaN. `abs` reports an error for the most negative 64-bit integer
instead of wrapping. `gcd` and `lcm` return non-negative integers: gcd(0, 0) is 0,
gcd(0, n) is abs(n), and lcm(0, n) is 0. A result too large for a signed
64-bit integer raises a runtime error instead of wrapping. `sum` returns an
integer for an all-integer list and a float as soon as any element is a float;
`sum([])` is 0. `avg` always returns a float and requires a non-empty list.
Both accept only numeric elements and report other types instead of coercing
them.

String functions: upper(text), lower(text), trim(text), title(text),
reverse(text), starts_with(text, prefix), ends_with(text, suffix),
contains(text, needle), replace(text, from, to), substr(text, start),
substr(text, start, length), index_of(text, needle). Positions and lengths
count characters, not bytes. `title` uppercases the first ASCII letter of each
word and lowercases the rest. A word is a run of ASCII letters: digits, spaces
and punctuation (including apostrophes) are boundaries copied unchanged, so
`title("hello WORLD! it's 2fast")` is `Hello World! It'S 2Fast`. `reverse`
reverses the characters of a string without splitting a multi-byte character.

List functions: len(list), join(list, separator), split(text, separator),
append(list, value), sort(list), contains(list, value), reverse(list),
first(list), last(list), count(list, value). `append` and `sort` change the
list in place and return it. `reverse` returns a new list and never changes the
input, even when the variable is copied; `first` and `last` return an element
without removing it, and `count` uses the same equality as `==` (numeric types
compare by value, lists by elements). `first`, `last` and `avg` require a
non-empty list.

Map functions: len(map), has(map, key), keys(map), values(map),
map_set(map, key, value), map_remove(map, key). `map_set` changes the map in
place and returns it; `map_remove` changes it in place and returns the removed
value or `none`. `keys` and `values` return fresh lists in insertion order, and
`has` uses the key's string form like `MAP[KEY]`.

The checker rejects a call to a function that does not exist, so a typo is
reported by `loomwright --check` instead of failing at runtime.

Options
-------

    option input = "evdev"       # currently evdev; `auto` is an alias
    option output = "auto"        # auto, ydotool, or uinput
    option compositor = "auto"    # auto (default), x11, or native wayland panels
    option screen = "auto"        # or an explicit string, e.g. "2560x1440"
    option panic = "PAUSE"        # stop key; set "none" to disable
    option allow_launch = false   # launch command is denied unless true

Safety and runtime behavior
---------------------------

* The panic key defaults to PAUSE. Ctrl+C also stops the runtime.
* `consume key NAME` is a script-wide declaration, not a per-event action: it
  applies from startup no matter where it appears, so the first key-down can be
  swallowed. By default a shared input broker grabs the physical keyboard and
  replays unconsumed events once through a virtual uinput device. This needs
  `/dev/uinput` write access and the same device permissions as reading.
  Multiple scripts can consume different keys on one keyboard. All subscribed
  scripts still see physical key edges, and a live, non-dry-run script's panic
  key stays visible to the desktop.
* The runtime releases all held virtual buttons/keys on stop and on errors.
* Named mouse hold tokens are reference-counted. Use a different token for
  each independent physical key if several bindings can hold the same button.
* `repeat` and `while` loops are capped at 10,000 iterations per block.
* `launch` is disabled unless explicitly enabled; it never invokes a shell.
* `remap key SOURCE to TARGET` is script-wide and source consumption uses the
  same keyboard-grab rules as `consume key SOURCE`; the panic key cannot be
  remapped.
* `active_window_title()` and `active_window_class()` read the activated
  toplevel from the compositor's `zwlr_foreign_toplevel_manager_v1` protocol in
  a Wayland session, and fall back to `xdotool` or `kdotool` (which also work
  for XWayland windows). `active_window_pid()` needs a PID from those tools;
  Wayland has no toplevel PID, and `active_window_process()` reads
  `/proc/<pid>/comm`. They are read-only. If neither the protocol nor a query
  tool is available, string functions return an empty string and
  `active_window_pid()` returns 0.
* `gui_alert`, `gui_input`, and `gui_confirm` use `zenity`, `kdialog`, or
  `yad` and are modal dialogs, not a modeless AHK `Gui` object model. Closing
  an input dialog returns an empty string; answering a confirm dialog with
  `false` means No/Cancel.
* `suspend_hotkeys(true)` suspends regular `when key` and `when mouse`
  bindings. The bindings that suspended the script remain exempt so they can
  re-enable it; key-up bindings already ran before suspension remain valid for
  releasing held keys. Timers, app-start blocks, panic and `remap` declarations
  are not suspended. Use `call set_hotkey_enabled("F8", false)` for one binding.
* `--check` parses and statically checks a script without opening input devices.
  Its PATH may be a `.loom` file or a directory; a directory is scanned
  non-recursively for `*.loom` files in lexicographic order. Diagnostics print
  as `path:line:column` with the offending source line and a caret; parse
  errors use the same excerpt.
* `--plan` parses and statically checks one script, then prints a deterministic
  runtime plan without opening input devices, the broker, uinput or GTK, and
  without starting the scheduler. It lists the effective options, event
  bindings with source lines, consumed keys/remaps/mouse holds, output facts,
  GUI panels/handlers and user functions. It rejects a directory; use `--check`
  for directory scans. Warnings are printed but do not fail the command.
* Panels use native Wayland in a Wayland session when built with GTK3 and
  wayland-client; otherwise auto uses X11/Xwayland. Explicit "wayland" and
  "x11" require their respective displays. The standalone picker detects the
  session the same way: native Wayland overlay on Wayland, X11/Xwayland when
  DISPLAY is set, and a clear error when neither is available.
* `--dry-run` logs actions and sees physical keys without changing what the
  input broker suppresses.
* `--input-mode direct` bypasses the broker for standalone runs. Do not mix it
  with consuming scripts on the same keyboard. `auto` and `broker` use shared
  input and shared output: the broker injects each synthetic key or button once
  no matter how many scripts hold it, and releases it after the last one frees
  it. `mouse_held()` also sees buttons held by other scripts. Pointer motion,
  text and dry-run output stay with each script's own backend.
* `--get-mouse-pos` captures the desktop with spectacle, grim,
  gnome-screenshot, scrot, or ImageMagick import, then shows that still image
  full-screen with a live coordinate tooltip. The overlay is a native Wayland
  fullscreen window in a Wayland session (GTK3 + wayland-client) and a managed
  X11 window when DISPLAY is set. Left-click prints `x, y` and exits;
  right-click cancels (Esc works when the overlay has focus). It needs a
  screenshot tool and a display, not evdev or /dev/uinput permissions. Wayland
  has no global pointer query, so coordinates come from pointer events on the
  overlay, which cover the output it is fullscreen on.
* `--doctor` reports input devices, ydotool, uinput, the picker backend, the
  active-window sources and screen prerequisites.
* `--broker` lists the scripts connected to the shared input broker, the
  devices it watches, the keys they consume or hold, and any conflicts. A
  conflict names the scripts and device: two scripts consuming the same key on
  one physical device, or two scripts holding the same synthetic key/button.
  It only reads broker state and does not start the broker or change claims.

Linux backends
--------------

Input reads physical devices from /dev/input/event* with evdev ioctls. Keyboards
are watched for bindings, the panic key, and key_down(); mice are opened for a
mouse binding. This works under Xorg, Xwayland, and Wayland because it is below the
compositor; the user needs permission to read the intended input devices.
Prefer a udev rule or an `input` group membership over running the program as
root. Mouse buttons are observed without an EVIOCGRAB, unlike `consume key`,
which grabs keyboards to withhold a key.
Release all keys and buttons before a new grab is needed (for example, the first
consuming or remapping script), and avoid typing during that handoff.
Loomwright refuses a grab when it detects a held
input before grabbing or queued input during the handoff. A press just before
the grab can still have its release intercepted; if a key appears stuck after
a failed grab, physically tap and release it. The error identifies observed
releases; Loomwright does not inject replacements. For observed devices, held keys initialize
`key_down()` without firing a binding, including on their first release.
After an evdev queue overflow, Loomwright discards events through the next sync
report and reconciles pressed keys against the kernel snapshot. Lost individual
transitions and relative motion cannot be recovered. A failed snapshot stops
the runtime rather than continuing with unreliable key state.

For output, `ydotool` + `ydotoold` is the recommended Wayland/Xwayland
backend for keyboard output. ydotool 1.0.x's `mousemove --absolute` is not a
real absolute warp (it jumps to the top-left first), so Loomwright uses its own
absolute `uinput` pointer for `cursor warp`, `cursor move` and `scroll`.
Start `ydotoold` in your user session and make sure `/dev/uinput` is writable.
The `uinput` backend writes input_event structures straight to /dev/uinput for
everything; ABS_X/ABS_Y pointer mapping is compositor-dependent. Multi-monitor
layouts and fractional scaling can change coordinate interpretation.
Scripts sharing the broker inject keys and buttons through one broker-owned
backend selected with `auto`; their own `output` option still drives pointer
motion and text. If a shared script disconnects while holding a key or button,
the broker drops only that script's claim, so the desktop never sees a
duplicate press or a release while another script still holds it.

API extension points
--------------------

The runtime is split into a lexer, parser, static checker, input listener,
and an OutputBackend interface. Add an output driver by implementing warp,
move, button, key, type_text, scroll, and close, then register it in
backends::choose_backend(). New language statements are represented as Node
kinds in src/parser.cpp and handled in Runtime::execute(). Expression built-ins
are registered in Runtime::eval(). This keeps integrations isolated from parsing.

Performance notes
-----------------

The C++23 runtime drives every device, timer and dispatch from one epoll-based
event loop, so a key press never waits for an interpreter or a thread hand-off.
uinput events are batched into one write per report instead of one syscall per
event, and pointer, button and key output goes straight to /dev/uinput instead
of spawning a helper process. The `uinput` output backend is therefore the
lowest-latency choice for tight `stays held every` loops; `ydotool` remains the
right choice for non-US layouts and Unicode text.)DOC";

const std::vector<std::pair<std::string, std::vector<std::string>>>& reference() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> table = {
        {"events",
         {"when key NAME goes down", "when key NAME goes up", "when key NAME stays held every DURATION",
          "when key CHORD goes down", "when key CHORD goes up",
          "when mouse BUTTON goes down", "when mouse BUTTON goes up",
          "when mouse BUTTON stays held every DURATION", "when timer every DURATION", "when app starts",
          "when gui BUTTON clicked", "when gui window closes"}},
        {"pointer",
         {"cursor warp X, Y", "cursor move DX, DY", "cursor glide X, Y over DURATION",
          "cursor center"}},
        {"mouse",
         {"mouse BUTTON hold as TOKEN", "mouse BUTTON free as TOKEN",
          "mouse BUTTON tap [for DURATION]"}},
        {"keyboard",
         {"key KEY_OR_CHORD press", "key KEY_OR_CHORD free", "key KEY_OR_CHORD tap [for DURATION]",
          "type STRING", "send STRING"}},
        {"remap", {"remap key SOURCE to TARGET"}},
        {"gui", {"gui TITLE { label TEXT; input ID = TEXT; button ID = TEXT }",
                 "gui_value(ID)", "gui_set_text(ID, TEXT)", "gui_set_visible(TITLE, BOOL)"}},
        {"ahk",
         {"remap key SOURCE to TARGET", "send STRING", "active_window_title()",
          "active_window_class()", "active_window_process()", "active_window_pid()",
          "gui_alert(MESSAGE [, TITLE])", "gui_input(PROMPT [, DEFAULT [, TITLE]])",
          "gui_confirm(QUESTION [, TITLE])", "suspend_hotkeys(BOOL)", "hotkeys_suspended()",
          "set_hotkey_enabled(NAME, BOOL)", "hotkey_enabled(NAME)"}},
        {"input", {"consume key NAME (shared by default; release held inputs before a new grab)"}},
        {"cli", {"loomwright --broker (list connected scripts, devices, claims and conflicts)",
                 "loomwright --plan PATH (static runtime plan; no devices or runtime)"}},
        {"options", {"option compositor = \"auto\" | \"x11\" | \"wayland\" (panel backend)"}},
        {"desktop",
         {"scroll X, Y", "clip write EXPR", "clip read into VARIABLE", "notify EXPR",
          "launch EXPR (allow_launch=true required)"}},
        {"flow",
         {"set NAME = EXPR", "set NAME += EXPR", "set NAME -= EXPR", "set NAME *= EXPR",
          "set NAME /= EXPR", "set NAME %= EXPR",
          "if EXPR { ... } else if EXPR { ... } else { ... }", "repeat EXPR { ... }",
          "while EXPR { ... }", "for NAME = START to END { ... }", "for NAME = START downto END { ... }",
          "for NAME = START to END step STEP { ... }", "for NAME in LIST_OR_MAP { ... }",
          "for INDEX, VALUE in LIST { ... }", "for KEY, VALUE in MAP { ... }",
          "break", "continue", "wait DURATION", "assert EXPR", "log EXPR",
          "func NAME(PARAMS) { ... }", "return EXPR"}},
        {"expressions",
         {"COND ? THEN : ELSE (lazy, right-associative)", "a + b", "a - b", "a * b", "a / b", "a % b",
          "a == b", "a != b", "a < b", "a <= b", "a > b", "a >= b",
          "VALUE in LIST_OR_MAP_OR_TEXT", "a and b", "a or b", "not a", "( EXPR )",
          "MAP[KEY]", "MAP + MAP"}},
        {"lists",
         {"[VALUE, ...]", "LIST[INDEX]", "LIST[START:END]", "LIST[START:]", "LIST[:END]", "LIST[:]",
          "len(LIST)", "join(LIST, SEPARATOR)", "split(TEXT, SEPARATOR)", "append(LIST, VALUE)",
          "sort(LIST)", "contains(LIST, VALUE)", "reverse(LIST_OR_TEXT)", "first(LIST)", "last(LIST)",
          "count(LIST, VALUE)"}},
        {"maps",
         {"{KEY: VALUE, ...}", "{}", "MAP[KEY]", "VALUE in MAP", "MAP + MAP", "len(MAP)",
          "has(MAP, KEY)", "keys(MAP)", "values(MAP)", "map_set(MAP, KEY, VALUE)",
          "map_remove(MAP, KEY)", "for KEY in MAP { ... }", "for KEY, VALUE in MAP { ... }"}},
        {"strings",
         {"upper(TEXT)", "lower(TEXT)", "trim(TEXT)", "title(TEXT)", "reverse(TEXT)",
          "starts_with(TEXT, PREFIX)", "ends_with(TEXT, SUFFIX)", "contains(TEXT, NEEDLE)",
          "replace(TEXT, FROM, TO)", "substr(TEXT, START)", "substr(TEXT, START, LENGTH)",
          "index_of(TEXT, NEEDLE)"}},
        {"functions",
         {"min", "max", "abs", "round", "floor", "ceil", "sqrt", "pow", "sign", "gcd", "lcm", "sum",
          "avg", "clamp", "int", "float", "str",
          "bool", "len", "random", "randint", "elapsed", "key_down", "mouse_held", "screen_width",
          "screen_height", "active_window_title", "active_window_class", "active_window_process",
          "active_window_pid", "gui_alert", "gui_input", "gui_confirm", "suspend_hotkeys",
          "hotkeys_suspended", "set_hotkey_enabled", "hotkey_enabled", "is_number",
          "gui_value", "gui_set_text", "gui_set_visible", "has", "keys", "values", "map_set",
          "map_remove"}},
    };
    return table;
}

std::string lower_ascii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

}  // namespace

const std::string& language_guide() {
    static const std::string guide = kGuide;
    return guide;
}

const std::vector<std::pair<std::string, std::vector<std::string>>>& api_reference() { return reference(); }

std::string render_docs(const std::string& topic) {
    const std::string key = lower_ascii(topic);
    if (key.empty() || key == "all" || key == "guide") return language_guide();
    for (const auto& group : reference()) {
        if (group.first != key) continue;
        std::string title = "LOOMWRIGHT API: " + group.first;
        for (char& c : title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::vector<std::string> lines;
        lines.push_back(title);
        lines.push_back(std::string(title.size(), '='));
        for (const auto& item : group.second) lines.push_back("  " + item);
        std::string out;
        for (size_t index = 0; index < lines.size(); ++index) {
            if (index > 0) out += "\n";
            out += lines[index];
        }
        return out;
    }
    std::string topics;
    for (const auto& group : reference()) {
        if (!topics.empty()) topics += ", ";
        topics += group.first;
    }
    return "Unknown docs topic " + quote_string(topic) + ". Topics: " + topics;
}

}  // namespace loomwright
