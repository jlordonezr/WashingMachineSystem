# Testing requirements – Reuse Water System

Applies to firmware 3.18.1 and later. This file says **what must be tested
and when**. How each suite works, the list of scenarios and checks, the
hardware checks and the results log are in
`FSM_WashingMachineSystem/docs/TESTING.md`. Related standards:
`naming-conventions.md` (test names) and `error-handling.md` (failure paths).

## The rule

A change is done only when `sh FSM_WashingMachineSystem/tests/run_all.sh`
ends with `All tests passed.` (exit code 0) **and** every behaviour the change
adds or alters is covered by a test that would fail without the change.

- Run it after every change to firmware, dashboard, translations or tools. The
  project's Stop hook runs it too; a red hook is a red build.
- A **skipped** suite is not a passed suite. `run_all.sh` prints `skipped:`
  when Node.js/Playwright or Python is missing. If the change touches what that
  suite covers, install what it needs and run it, or say plainly that it was not
  run. On this Mac the dashboard tests need the portable Node.js copy
  (`NODE_PATH` set to its `node_modules`).
- Never weaken, comment out or delete a check to get a green run. If an
  expected value really changed, change it and explain why in the commit.

## Which test a change needs

| What changed | Required test | Where |
|---|---|---|
| A header-only module (`FlowMeter.h`, `TankLevel.h`, `TankVolume.h`, `Ntfy.h`, `AuthToken.h`, `HttpConnPool.h`) | Unit test of the new or changed behaviour | `tests/test_<area>.cpp` |
| Cycle logic, step gates, cycle modes, START/STOP, resume, anything that changes which outputs are on | Simulation scenario | `tests/sim/test_cycle.cpp` (`F<n>`) |
| Interlocks, `PumpGuard`, float switch handling | Unit test **and** a simulation scenario that shows the outputs | both |
| Settings or stats layout, NVS keys, migrations | Storage test: old layout → new, unreadable record, backup, restore | `tests/test_history.cpp` |
| Web API (new path, field, error, status key) | Dashboard check against the mock controller, with the mock updated to answer like the firmware | `tests/app/test_dashboard.js` (`A<n>`) |
| Dashboard page, layout, controls | Dashboard check; axe-core must stay at 0 violations | `tests/app/test_dashboard.js` |
| Screen text | `tools/check_screen_text.py` passes (runs in `run_all.sh`) | — |
| App text | Spanish entry in `web/es.json`; `tools/i18n_keys.py` passes | — |
| Alerts (title, body, retries) | Unit test | `tests/test_ntfy.cpp` |
| Sign-in, roles, tokens | Unit test | `tests/test_auth.cpp` |
| Bug fix | First a test that fails on the old code and shows the bug, then the fix | wherever the bug lives |
| Something only the board can show (real SSRs, real sensors, Wi-Fi, timing, the screen) | A hardware check `H<n>` with *how* and *pass* | `docs/TESTING.md` |
| Docs, manuals, comments only | Nothing new; `run_all.sh` still passes | — |

## What every test must cover

- **The safety rules, every time they could be touched:** the pump and the tap
  valve are never on together; the fill valve closes when the high float is
  wet; the pump stops without flow; every output is off at boot and before a
  restart or update.
- **Both sides of every limit.** Check just under and just over each time or
  amount: e.g. `test_level.cpp` L2 checks *not full* at 0.15 s and *full* at
  0.25 s for a 0.2 s limit.
- **The failure path, not only the happy path:** bad input refused, sensor
  stuck or noisy, no Wi-Fi, server error, record unreadable, power cut in the
  middle of a step, `loop()` stalled. See `error-handling.md`.
- **`millis()` wrap-around** for any new timing code (start the clock just
  before `0xFFFFFFFF`).
- **Both languages** for anything a person reads (screen, app, alerts).
- **Older data and older firmware:** a settings record or a status JSON from
  the previous version still works (e.g. A13: an older status with only
  `noSave`).

## How to write a test

### Unit tests (`tests/test_<area>.cpp`)

- Plain C++17 with no Arduino: `g++ -std=c++17 -O1 -Wall`. No warnings.
- Test the real header (`#include "../TankLevel.h"`), never a copy of its code.
  Arduino-only headers come from `tests/stubs/`.
- One function per behaviour, named with the suite letter and number (`L1()`,
  `T10()`, `P7()`), with a one-line comment above it saying what it proves.
- Use the suite's `CHECK(condition, "message with %d values", ...)`; the
  message says what went wrong with the values seen, e.g.
  `"full cleared after 1.9 s dry"`.
- `main()` calls every test, prints `<n> checks passed, <m> failed` as its
  **last line** (`run_all.sh` shows it) and returns `1` if any check failed.
- A new suite is added to `run_all.sh` with an `== <What it covers> ==`
  heading, and to the suite table in `docs/TESTING.md`.

### Simulation scenarios (`tests/sim/test_cycle.cpp`)

- The scenario runs the **real firmware** (every module except Wi-Fi and the
  FreeRTOS task) against a simulated machine, tank, sensors, buttons and flash;
  `safetyTick()` is called every 20 ms of simulated time.
- Next free number (`F39`, …). A run split by a power cut is `F<n>a` (before)
  and `F<n>b` (after), sharing the flash file.
- Start with `printf("F<n> <what it shows>\n")`, then drive it with the
  helpers (`boot()`, `pressStart()`, `runFor()`), then `CHECK` the outcome:
  state changes, outputs, litres, events, screen texts.
- Add it to the list in `tests/sim/run_sim.sh` and to the scenario table in
  `docs/TESTING.md`. A scenario not in `run_sim.sh` never runs.

### Dashboard checks (`tests/app/test_dashboard.js`)

- The real page (`web/dashboard.html` with `web/es.json`) in headless
  Chromium against the mock controller. When the firmware's JSON changes,
  change `baseStatus()` and the mock handlers to match, so the mock never
  drifts from `docs/PROTOCOL.md`.
- Each check has an `// A<n>` comment and the next free number, and a row in
  the dashboard table in `docs/TESTING.md`.
- Cover the narrow phone (320 px, no horizontal scroll, touch targets at
  least 44 px), keyboard use and Spanish for new controls.

### For every kind of test

- **Same result every run:** simulated time, no `sleep`, no real network, no
  randomness without a fixed seed, no dependency on the order of tests.
- **Fast:** the whole of `run_all.sh` should stay at a few minutes on a laptop.
- No secrets in tests: use made-up topics, passwords and keys.

## Before flashing or releasing

1. `run_all.sh` passes, with no suite skipped that the release touches.
2. The firmware compiles for `esp32:esp32:nano_nora` (set `ARDUINO_CLI` so
   `run_all.sh` builds it); note flash and RAM use.
3. The version is bumped everywhere (`FIRMWARE_VERSION`, README "What's new",
   doc headers), and the suite counts in `docs/TESTING.md` are updated.
4. Run `/arduino-review` for a code review.
5. After uploading (`espota.py` over Wi-Fi), run the hardware checks `H<n>`
   for the changed behaviour, and a full real wash for any change to the cycle
   or the outputs.
6. Add a row to the results log in `docs/TESTING.md` (date, version, who,
   result, including what was skipped or not done yet) and commit it as
   `Testing log: <version> …`.

## What the PC tests can't prove

Real SSR switching, sensor wiring, FreeRTOS timing under Wi-Fi load, flash
wear and days of uptime. These rely on the hardware checks and the 7-day
stability run in `docs/TESTING.md`. Any change in these areas needs a hardware
check before release.
