# Naming conventions – Reuse Water System

Applies to firmware 3.18.1 and later. These rules describe how the project
already names things, so new code reads like the existing code. When a rule here
and the code disagree, follow this file for **new** names and leave old names as
they are unless the change is part of a planned, tested refactor (see
[Legacy names](#legacy-names)).

Related rules: `CLAUDE.md` (project rules), `FSM_WashingMachineSystem/docs/ARCHITECTURE.md`,
`FSM_WashingMachineSystem/docs/PROTOCOL.md`.

## General rules

- English for every identifier, file name, key and comment. Spanish appears only
  as translated text (`TR()` / `TRS()` second argument, values in `web/es.json`).
- Name things after what they mean for the household or the hardware, not how
  they are coded: `tankHasWater()`, not `checkPin18()`.
- Keep the project's own words: *tap water*, *tank water*, *reuse*, *save*,
  *rinse*, *wash*, *drain*, *fill*, *step 1-4*, *Ready*. Don't use *grey water*
  in user text; *greywater* is used only in code and storage names (`greywater`
  NVS namespace, `greywater-lang`).
- No abbreviations except the established ones: `cfg`, `gw`/`Gw`, `st`, `cm`,
  `EV` (valve), `Lpm`, `Ms`, `Us`, `S`, `H` (hours, lowerCamel only), `L`,
  `PX`, `W`/`H`/`X`/`Y` (display geometry macros only), `ISR`, `ssr`, `nvs`,
  `ota`, `ntfy`, `fw`. A new abbreviation needs a line here first.
- `GreyWater` / `greywater` / `Gw` / `gw` mark project-wide code: module files
  (`GreyWaterNet.cpp`), project classes that wrap a library type
  (`GwWebServer`), and the shared lock (`gwLock()`, `gwUnlock()`, `GwLockGuard`).
- Booleans read as a yes/no question or fact: `filled`, `tapSeen`, `startArmed`,
  `pumpDryAlertSent`, `isDis()`, `hasHistory()`.

## Units in names

Every number that has a unit carries it as a suffix: `Ms` / `_MS`, `Us` / `_US`,
`S` / `_S`, `Min`, `H` / `_HOURS`, `L` / `_L` or `Litres` / `_LITRES` (British
spelling, as in the code), and `Lpm` / `_LPM`. Example names:
`drain2DurationMs`, `FLOW_GLITCH_US`, `uptimeS`, `manualWashMaxMin`, `tankMaxAgeHours`,
`cycleTapL`, `MIN_FILL_LITRES`, `flowOnLpm`. Counts and pulses: `...Pulses`, `...Count`,
`..._PER_LITRE`. Times since an event: `...Since` (millis) or `...Epoch`
(Unix seconds). Durations left: `...LeftS`.

`H` means hours only in lowerCamel names (`tankAgeH`, `tankMaxAgeH`). In
`UPPER_SNAKE` macros `_H` is a height in pixels (`ICON_H`) and a header guard
(`FLOW_METER_H`), so hours there are always `_HOURS` (`TANK_MAX_AGE_HOURS`).

Display geometry macros use `_X` / `_Y` (position), `_W` / `_H` (size) and
`_PX` (a distance or speed in pixels): `ICON_Y`, `COLLIE_W`, `SCROLL_GAP_PX`.

Macros that size an array or count things end in what they count, never a bare
noun: `_COUNT`, `_SLOTS`, `_LEN` (characters/bytes), `_SIZE` (entries),
`_FRAMES`, `_STARTS`. Examples: `AUTH_SLOTS`, `DISP_MSG_LEN`, `EVENT_LOG_SIZE`.

## Files and folders

| Kind | Convention | Examples |
|---|---|---|
| Sketch | Folder and `.ino` share the name | `FSM_WashingMachineSystem/FSM_WashingMachineSystem.ino` |
| Firmware modules | `GreyWater<Area>.h/.cpp`, PascalCase | `GreyWaterOutputs.cpp`, `GreyWaterSensors.h` |
| Header-only helpers | PascalCase, one class each | `FlowMeter.h`, `TankLevel.h`, `HttpConnPool.h` |
| Generated headers | PascalCase, never edited by hand | `DashboardPage.h`, `Font<Name><Size>.h` |
| Module without a header | `GreyWater<Area>.cpp`, declarations in `GreyWaterSystem.h` | `GreyWaterDisplay.cpp`, `GreyWaterTask.cpp` |
| Docs | UPPER_CASE `.md` in `docs/`; `README.md` in any folder | `ARCHITECTURE.md`, `INSTALL.md`, `tests/README.md` |
| Standards | lower-kebab `.md` in `standards/` | `naming-conventions.md` |
| Web sources | lower-case | `web/dashboard.html`, `web/es.json` |
| Tools | `snake_case.py`; verb first when it builds or checks (`build_`, `check_`, `make_`), otherwise what it produces or measures | `build_dashboard.py`, `check_screen_text.py`, `i18n_keys.py`, `latency_probe.py` |
| Unit tests | `tests/test_<area>.cpp`, short snake_case name of the module or feature | `test_flow.cpp`, `test_tank_volume.cpp`, `test_connpool.cpp` |
| Reproductions / comparisons | `tests/old_<what>.cpp`, not run by `run_all.sh` | `old_cycle_compare.cpp`, `old_detector_repro.cpp` |
| Simulation | `tests/sim/test_cycle.cpp` | — |
| Test stubs | Same name as the real header, in `tests/stubs/` or `tests/sim/` | `Arduino.h`, `Preferences.h` |
| Dashboard tests | `tests/app/test_<area>.js` | `test_dashboard.js` |
| Manuals source | PascalCase `.html` in `manuals/src` | `QuickCard.html`, `Runbook.html` |
| Manual images | lower-kebab in `manuals/src/img` | `state-machine.png`, `wiring-diagrams.png` |
| Manual PDFs (built) | `ReuseWater_<Title_Words>.pdf` | `ReuseWater_Quick_Card.pdf`, `ReuseWater_Runbook.pdf` |

## C++ (firmware)

| Element | Convention | Examples |
|---|---|---|
| Functions | lowerCamelCase, verb first | `checkAndFillWashingMachine()`, `resetTankWash()`, `saveCycleSnapshot()` |
| State entry / logic | `handle<State>StateEntry()`, `<state>StateLogic()` | `handleFill2StateEntry()`, `fill2StateLogic()` |
| Web request handlers | `handle<Route>()`, the API path in PascalCase plus the HTTP verb when one path has two | `/api/wash/stop` → `handleWashStop()`; `handleSettingsGet()`, `handleSettingsPost()` |
| Library callbacks | `on<Event>` lambdas, as the library names them | `ArduinoOTA.onStart(...)` |
| ISRs | `static void IRAM_ATTR <signal>PulseISR()`; only count | `tapPulseISR()`, `drainPulseISR()` |
| ISR counters | `volatile uint32_t <signal>PulseCount` | `tapPulseCount`, `drainPulseCount` |
| FreeRTOS tasks | function `<name>Task()`, task name `"<name>"`, settings `<NAME>_TASK_CORE` / `_PRIORITY` / `_STACK` | `safetyTask()` / `"safety"` / `SAFETY_TASK_STACK` |
| Queries | `is…`, `has…`, noun or `…Done` | `tankHasWater()`, `stepIsStuck()`, `fill1Done()` |
| Variables, members | lowerCamelCase | `cycleMode`, `stepStartTime`, `gates` |
| Private class members | lowerCamelCase + trailing `_` | `rateLpm_`, `starts_`, `confirmMs_` |
| File-local state | `static` at file scope, grouped and commented | `static bool startArmed = false;` |
| Types (class, struct) | PascalCase, nouns | `FlowMeter`, `CycleGates`, `PumpGuard`, `SystemStatus` |
| Plain enums | PascalCase type; values share a short lowerCamel prefix | `StateID`: `stIdle`, `stFill1`; `RelayMode`: `modeTapFill`; `CycleMode`: `cmReuseAll`; `WebRole`: `roleAdmin` |
| Enum value count | `UPPER_SNAKE` `_COUNT` as last value | `STATE_COUNT`, `CYCLE_MODE_COUNT` |
| Enums nested in a class | PascalCase type and values, no prefix (the class is the scope) | `TankLevel::Level` → `TankLevel::High`; `TankVolume::Trend` → `TankVolume::Filling` |
| Fixed-size enums | Give the type when stored or sent | `enum CycleMode : uint8_t` |
| Macros, constants, pins | `UPPER_SNAKE_CASE` with unit suffix | `START_MIN_GAP_MS`, `TANK_HIGH_MARK_L`, `PUMP_NO_FLOW_MS` |
| Output pins | `OUT_<DEVICE>[_EV]` (`_EV` = valve) | `OUT_TAP_EV`, `OUT_WASH_EV`, `OUT_MOTOR` |
| Input pins | Level switches `IN_<SIGNAL>`; flow meters and the buzzer `<NAME>_PIN`; buttons `<NAME>_BUTTON` | `IN_LOWLEVEL`, `TAP_PIN`, `BUZZER_PIN`, `START_BUTTON` |
| Translated text macros | `UPPER_SNAKE` naming the message, value is a `TRS()` | `STUCK_MESSAGE`, `STUCK_SHORT` |
| Factory defaults | `DEFAULT_<SETTING>` | `DEFAULT_NTFY_SERVER`, `DEFAULT_TIME_ZONE` |
| Data format versions | `<THING>_VERSION` | `SETTINGS_VERSION`, `STATS_VERSION`, `CYCLE_SNAP_VERSION` |
| Old layouts kept for migration | `<Type>V<n>` | `CycleMarkV1` |
| Include guards | `<FILE_NAME>_H` | `GREYWATER_OUTPUTS_H`, `FLOW_METER_H` |
| PROGMEM data | lowerCamel tables, `UPPER_SNAKE` generated blobs | `collieFrame0`, `DASHBOARD_HTML_GZ` |
| RAII helpers and safety watchers | `<Thing>Guard` | `GwLockGuard`, `PumpGuard` |
| Language ids | `LANG_<ISO 639-1>` | `LANG_EN`, `LANG_ES` |

Rules that come with the names:

- Steps keep the cycle numbering: `Fill1`, `Drain1`, `Fill2`, `Drain2` in code;
  *step 1/4* to *step 4/4* in text.
- Requests to the outputs say what is wanted (`outputsRequest(modeTankFill)`,
  `pumpAllow()`); only `GreyWaterOutputs` writes SSR pins.
- New values in an existing enum use its prefix. A new enum picks a prefix that
  isn't in this table, and the table is updated in the same change:

  | Enum | Prefix | File |
  |---|---|---|
  | `StateID` | `st` | `GreyWaterSystem.h` |
  | `CycleMode` | `cm` | `GreyWaterSystem.h` |
  | `ManualWashStart` | `wash` | `GreyWaterSystem.h` |
  | `FillSource` | `fill` | `GreyWaterSystem.cpp` |
  | `RelayMode` | `mode` | `GreyWaterOutputs.h` |
  | `HistorySource` | `history` | `GreyWaterSettings.h` |
  | `CycleSnapFound` | `snap` | `GreyWaterSettings.h` |
  | `WebRole` | `role` | `GreyWaterNet.cpp` |
  | `WaterLevel` | none (legacy) | `GreyWaterSystem.h` |

  The dashboard radio ids `modeSave` / `modeOnly` / `modeAll` are HTML ids, not
  C++ values; don't add `RelayMode` values with those names.

## Settings, stored data and versions

| Element | Convention | Examples |
|---|---|---|
| `Settings` / `WaterStats` fields | lowerCamelCase + unit | `saveMinLpm`, `minFillLitres`, `totalReusedL` |
| New fields | Appended at the end, with a `// added in SETTINGS_VERSION n` comment | — |
| NVS namespace | `greywater` | — |
| NVS keys | short lower-case, `_` for variants | `cfg`, `stats`, `stats_bak`, `stats_keep`, `cyc`, `tankL`, `authkey` |
| Firmware version | `MAJOR.MINOR.PATCH` in `FIRMWARE_VERSION` | `"3.18.1"` |
| Version notes in comments | the version in brackets | `// ... (3.17)` |

## Web API (`docs/PROTOCOL.md`)

| Element | Convention | Examples |
|---|---|---|
| Paths | `/api/<noun>[/<action>]`, lower-case | `/api/start`, `/api/wash/stop`, `/api/interrupted/resume` |
| JSON keys | lowerCamelCase + unit suffix | `drain2LeftS`, `manualWashLeftS`, `lastMinMaxMs`, `drainLpm` |
| Form fields | Same name as the setting or JSON key | `allowRemoteStart`, `saveMinLpm`, `mode` |
| Enum values on the wire | Numbers matching the C++ enum | `mode`: 0 Reuse and save, 1 Reuse only, 2 Reuse all |
| Errors | `{"error":"<sentence for the user>"}` | `{"error":"Sign in to continue."}` |

Keep old keys when a new one replaces them (`noSave` next to `mode`) and mark
the version in PROTOCOL.md.

## Dashboard (`web/dashboard.html`)

| Element | Convention | Examples |
|---|---|---|
| Element ids | lowerCamelCase, prefix by role | buttons `btn…` (`btnStart`, `btnWash`); login `lg…` (`lgUser`) |
| Ids with a role prefix | `<prefix>-<name>` | tabs `tab-overview`, views `view-water`, headings `h-intr`, settings fields `f-allowRemoteStart`, settings help `h-allowRemoteStart` |
| Radio groups | `name` = the setting or JSON key; ids `<group><Option>` | `name="cycleMode"`, `modeSave`, `modeOnly`, `modeAll` |
| CSS classes | lower-kebab-case | `.mode-note`, `.conn-banner`, `.impact-lead` |
| JS functions and variables | lowerCamelCase, verb first for actions | `setControls()`, `startCycle()`, `renderLastWash()` |
| JS constants | `UPPER_SNAKE` | `MODE_NAMES` |
| Browser storage keys | `greywater-<name>` | `greywater-lang` |
| Translations | The English text is the key in `web/es.json` | `"Refresh": "Actualizar"` |

## User-facing text

- Brand in alerts: `Reuse Water: <what happened>` / `Reúso de Agua: …`.
- OLED (`TRS()`): plain ASCII; headers in CAPITALS of up to 16 characters
  (`RINSE 3 OF 4`, `REUSE ONLY`); `|` splits the two lines; every text must
  pass `tools/check_screen_text.py`.
- Mode names are fixed: **Reuse and save** (screen `REUSE & SAVE`), **Reuse only**,
  **Reuse all**. Spanish: *Reusar y guardar*, *Solo reusar*, *Reusar todo*.
- Event log (`logEvent`): a sentence in sentence case, no final full stop,
  English only, details after a colon: `Mode changed: reuse all (panel)`,
  `Step 3/4 rinse started`.

## Tests

| Kind | Name |
|---|---|
| Simulation scenarios | `F<n>`; split runs (power cut) `F<n>a` / `F<n>b` |
| Dashboard checks | `A<n>` in a comment before each check |
| Older detector tests | `S<n>` (kept in comments) |
| Failure messages | Say what went wrong: `"rinse began at %.1f s (rinse fill starts at 780 s)"` |

New scenarios take the next free number. Add them to the list in
`tests/sim/run_sim.sh` and to `docs/TESTING.md`.

## Python tools

PEP 8: `snake_case` functions and variables, `UPPER_SNAKE` module constants,
`main()` as the entry point, a docstring stating what the tool checks or builds.

## Git

- Commits (as in the history): a plain-English summary in sentence case.
  - Releases: `Firmware <version>: <what changed for the user>`, e.g.
    `Firmware 3.18.1: Reuse all mode; one mode bar and one Start button in the app`.
  - Bench results: `Testing log: <version> uploaded over Wi-Fi`.
- Release tags: `v<MAJOR>.<MINOR>.<PATCH>`, e.g. `v3.1.0`.
- Long-lived branches: `main` (released firmware) and `dev` (day-to-day work;
  commit here unless told otherwise).
- Short-lived branches off `dev`: `<type>/<short-kebab>`, with `<type>` one of
  `feature`, `fix`, `docs`, `test`, `refactor`. Examples:
  `feature/reuse-all-mode`, `fix/pump-dead-heading`, `feature/new-screen`.
  Older branches such as `newScreen` keep their names until they are merged.

## Legacy names

These names don't follow the rules above. Keep them until a planned refactor
covers the code that uses them; don't copy their style.

| Name | Issue | Preferred for new code |
|---|---|---|
| `enum WaterLevel { low, medium, high }` | Values have no prefix | `lvlLow`, … or `TankLevel::Low` |
| `OPERATION_DELAY`, `TRANSITION_DELAY`, `EDGE_DETECTION_DELAY` | No unit suffix | `…_MS` |
| `CONTRL_SSR_DELAY` | Misspelled | `CONTROL_SSR_DELAY_MS` |
| `TANK_WASH_PERIOD`, `TANK_WASH_OPEN_TIME`, `MANUAL_WASH_TIME`, `STEP_ALERT_DELAY` | No unit suffix | `…_MS` |
| `DEBOUNCE_DELAY`, `NOTICE_DURATION`, `TANK_CHECK_PERIOD` | No unit suffix (all ms) | `DEBOUNCE_MS`, `NOTICE_MS`, `TANK_CHECK_MS` |
| `AUTH_COOKIE_MAX_AGE` | No unit suffix (seconds) | `AUTH_COOKIE_MAX_AGE_S` |
| `PUMP_DRY_ALERT` | Reads like a flag, is a count of pump starts | `PUMP_DRY_ALERT_STARTS` |
| `ALERT_PENDING` | Reads like a flag, is a queue size | `ALERT_PENDING_SLOTS` |
| `IN_LOWLEVEL`, `IN_HIGHLEVEL` | Words not split by `_` | `IN_LOW_LEVEL`, `IN_HIGH_LEVEL` |
| `filled1`, `drained1`, `filled2` (globals) | Flags exposed as globals | State kept in `CycleGates` |
| `getWaterLevelTank()` | Older name of `tankLevel()` | `tankLevel()` |

## Checklist for a new name

1. Does it use the project's words (tap, tank, reuse, save, step 1-4)?
2. Does every number with a unit carry the unit suffix?
3. Is a boolean a yes/no fact, and a function verb first?
4. Is a new enum prefix free, and added to the prefix table?
5. Does a new dashboard text have a Spanish entry in `web/es.json`, and a new
   screen text pass `tools/check_screen_text.py`?
6. Is the same name used everywhere it travels: setting field → NVS → JSON key
   → form field → dashboard id (`f-<name>`) → `docs/PROTOCOL.md`?
