# Error handling – Reuse Water System

Applies to firmware 3.18.1 and later. These rules describe how the firmware
and the dashboard already deal with faults, so new code fails the same way.
They sit next to `CLAUDE.md` (project rules), `naming-conventions.md` and
`testing-requirements.md`; the interlocks themselves are documented in
`FSM_WashingMachineSystem/docs/ARCHITECTURE.md`, the API errors and timeouts in
`FSM_WashingMachineSystem/docs/PROTOCOL.md`.

## Principles

1. **Water first, then everything else.** A fault must never leave a valve
   open or the pump running when it shouldn't. The safe state is `modeOff`
   (everything off) or, while a cycle runs, the interlock fallback in
   `GreyWaterOutputs` (pump off → tap; fill closed → drain open).
2. **Fail towards safety.** When a reading is unclear, act on the safer
   meaning: the float debouncer accepts *high wet* / *low dry* after 0.2 s and
   the other reading only after 2 s. Never pick the reading that keeps a pump
   or a fill valve on.
3. **Degrade, don't stop.** A missing screen, no Wi-Fi, a failed alert or an
   unreadable history record must not stop a wash. The cycle, the safety task
   and the STOP button never depend on the network or the screen.
4. **Every fault reaches a person.** Report it on the channel that fits (see
   [Where a fault is reported](#where-a-fault-is-reported)). A fault that is
   only printed to `Serial` is a fault nobody sees.
5. **No crashes on purpose.** No exceptions, no `abort()`, no runtime
   `assert()`. Use `static_assert` for things the compiler can check (struct
   layouts in `GreyWaterSettings.cpp`). The 5 s loop watchdog is a last
   resort, not a way to handle errors.

## Where a fault is reported

| Kind of fault | What the firmware does | Screen | App | Event log | Phone alert |
|---|---|---|---|---|---|
| Danger to the house or the hardware (float switch fault, pump ran dry `PUMP_DRY_ALERT` times, tank full) | Interlock first, in the safety task | Yes | Yes | Yes | Yes, once (`…AlertSent` flag), buzzer if on |
| A step that doesn't finish (`stepIsStuck()`, `STEP_ALERT_DELAY`, START held `START_STUCK_MS`) | Keep the outputs as they are; ask a person to look | `STUCK_SHORT` / `STUCK_MESSAGE` | Yes | Yes | Yes, once per step |
| Missing or failing part that doesn't stop a wash (no OLED, no Wi-Fi, ntfy down) | Carry on without it (`displayOk = false`; alerts queued and retried) | If there is one | Service tab | Yes | — |
| Bad request from the app (wrong value, wrong role, wrong state) | Refuse the whole request, change nothing | — | The error text | Only if security-related | — |
| Storage problem (flash write failed, record unreadable) | Keep the good copy; fall back to the backup, then to defaults | — | Error or Service tab (`historySource`) | Yes | — |
| Restart (power cut, crash, watchdog, brownout) | Boot with every output off; offer to resume the interrupted cycle | `INTERRUPTED` | Resume popup, *Last restart* | Yes (reset reason) | — |

Rules for each channel:

- **Phone alerts** (`notify()`): only for things a person must act on. Each
  alert has a `static bool <thing>AlertSent` flag, set when sent and cleared
  when a new cycle or step starts, so the same fault is not sent every pass.
  Never send from the safety task or while holding `gwLock`: `notify()` only
  queues; `notifyTask` sends.
- **Event log** (`logEvent()`): English, sentence case, no full stop, details
  after a colon (`Alert not sent (no Wi-Fi): Tank full`). Log the outcome, not
  each retry. A message that repeats while a fault lasts is logged when it
  starts and when it ends.
- **Screen** (`displaySetStatus()` with `TRS()`): short, plain ASCII, says
  what to check (`No water flow|Check washer`). Must pass
  `tools/check_screen_text.py`.
- **`DEBUG_PRINT`**: for development only; never the only report of a fault.

## Firmware rules

### Return values

- A function that can fail says so in its return type:
  - `bool` when the caller only needs yes/no: `settingsSave()`, `statsRestore()`,
    `requestResume()`, `displayBegin()`.
  - An enum when the caller acts differently per outcome:
    `ManualWashStart` (`washStarted`, `washBusy`, `washTankFull`),
    `CycleSnapFound`, `HistorySource`.
  - An `int` code when it carries an HTTP status: negative values are local
    failures with a named macro (`NTFY_NO_WIFI`, `NTFY_BAD_URL`), never a bare
    `-1`.
- The caller checks the result. A flash write, a queue send
  (`xQueueSend`) or an I2C start-up whose result is ignored is a bug.
- Don't use a magic value inside normal data to mean "failed" unless it has a
  named macro and a comment (`LAST_MODE_UNKNOWN 0xFF`).

### Inputs from outside (web, flash, sensors)

- **Check at the boundary, once.** Web handlers validate every field before
  anything is stored; the rest of the firmware trusts `cfg`.
- **Refuse, don't clamp.** An out-of-range value gets a `400` with the allowed
  range; the firmware never quietly changes what the person typed.
- **Write range checks so `NaN` fails:** `if (!(v >= 0.5f && v <= 10.0f))`,
  not `if (v < 0.5f || v > 10.0f)`.
- **All or nothing.** A settings `POST` with one bad field changes nothing.
- **Flash records** are read only if both the stored length and `version`
  match a known layout. Otherwise: backup copy (`stats_bak`) → migration from
  an older layout → defaults. Keep the raw bytes (`stats_keep`) before a
  migration overwrites them, and record what happened (`historySource`).
  Never replace readable data with defaults without logging it.
- **Sensors** are debounced (`TankLevel.h`, flow glitch filter
  `FLOW_GLITCH_US`). Two switches that contradict each other for
  `LEVEL_FAULT_MS` are a fault; don't guess which one is right.

### Time

- Every wait has a limit: steps (`STEP_ALERT_DELAY`), the pump without flow
  (`PUMP_NO_FLOW_MS`), the START button (`START_STUCK_MS`), network calls
  (10 s each part, see PROTOCOL.md), resume offers (`RESUME_OFFER_MS`).
- Compare times with `now - since >= LIMIT` (unsigned subtraction), never
  `now >= since + LIMIT`, so `millis()` wrapping after 49.7 days is harmless.
- No `delay()` in `loop()` or the safety task to "give hardware time"; use a
  timestamp and check it on the next pass.

### Safety and outputs

- Only `GreyWaterOutputs` writes SSR pins. Error paths request a mode
  (`outputsAllOff()`, `outputsRequest(modeStandby)`); they never write pins.
- Call `outputsAllOff()` before anything that stops the program: restart
  (`handleRestart()`), OTA update (`ArduinoOTA.onStart`, the WiFiManager
  pre-OTA callback). Anything that blocks `loop()` also turns off the loop
  watchdog first (`disableLoopWDT()`), as the OTA start does.
- The interlocks run on every request **and** every 20 ms, so a fault that
  appears between requests is still caught.
- ISRs never report errors; they only count pulses. Glitches are filtered in
  the ISR by time; everything else is decided outside it.

### Memory and blocking

- Build error texts with `snprintf` into a fixed stack buffer; no `String` and
  no heap in error paths (they run when memory may already be short).
- Cut text at a UTF-8 character boundary (`Ntfy.h`), never in the middle of
  an accented letter.
- Never hold `gwLock` while reporting a fault over the network.
- Bounded queues: when full, drop the oldest or the newest **and log it**
  (alert queue: 6, retry slots: `ALERT_PENDING`).

### Retries

- Retry only what can fix itself: no Wi-Fi, a timeout, `408`, `429`, `5xx`
  (`ntfyRetryable()`). A `4xx` such as a bad topic won't fix itself; report it
  once.
- Back off (5 s, 10 s, 20 s … at most every 5 min) and give up after a fixed
  window (30 min, `ALERT_RETRY_WINDOW_S`). Log the final result with the
  number of tries.

## Web API errors

All errors go through `sendError(code, message)`, which sends
`{"error":"<message>"}` with `Cache-Control: no-store`.

| Code | When | Example message |
|---|---|---|
| `400` | A field is missing, out of range or badly formed | `Passwords need 8 to 32 characters.` |
| `401` | Not signed in, or wrong user name / password | `Sign in to continue.` |
| `403` | Signed in but not allowed: viewer role, feature off in Settings, request without the `X-GW: 1` header | `Starting from the dashboard is turned off in Settings.` |
| `409` | Right request, wrong moment (state conflict) | `No cycle is running.` |
| `429` | Too many wrong passwords from this device | `Too many wrong passwords from this device. Wait one minute and try again.` |
| `500` | The controller failed (flash write) | `Could not save the settings to flash.` |

Message rules:

- One English sentence for the person using the app, ending with a full stop,
  that says what to do next when there is something to do. At most 150
  characters (the escape buffer in `sendError()` is 160).
- The app translates it with `t(j.error)`, so **every new message needs a
  Spanish entry in `web/es.json`**, otherwise the Spanish app shows English.
- Never put secrets, passwords, tokens, pin numbers or internal names in a
  message.
- Document every new code/message pair in `docs/PROTOCOL.md`.

## Dashboard (`web/dashboard.html`)

- **Accepted is not done.** A `200` only means the request was received; the
  app waits for the status to show the change, and reports an error after
  10 s without it (PROTOCOL.md, "Accepted is not done").
- **Never resend an action** that timed out: it may have reached the
  controller. Wait for the status instead (*No answer yet. Checking…*).
- **Connection problems are a state, not a pop-up:** *Reconnecting…* after one
  failed status request, *Offline* after three; keep the last data, greyed,
  with its age and the advice to use STOP on the controller.
- Show errors in the page next to the control that caused them, never over
  Stop, and clear them when the cause is gone.
- An unknown or missing value from an older or newer firmware falls back to
  the safe default (an unknown stored mode → *Reuse and save*), never breaks
  the page.

## Tests for error paths

Every new failure path needs a test (see `testing-requirements.md`):

- A unit test for the decision (`test_level.cpp` for switch faults,
  `test_ntfy.cpp` for which codes are retried, `test_history.cpp` for
  unreadable records).
- A simulation scenario when it affects the cycle or the outputs (failed
  float, `loop()` stalled while pumping, power cut and resume).
- A dashboard check when the app shows it (a hanging or dropped connection,
  a refused request, the error in Spanish).
- A hardware check in `docs/TESTING.md` when only the real board can show it.

## Checklist for a change that can fail

1. What state are the valves and the pump in when this fails? Is that safe?
2. Does the wash carry on without this part?
3. Who sees the fault: screen, app, event log, alert? Only once?
4. Is the result of every flash write, queue send and start-up call checked?
5. Is every wait limited, and wrap-safe?
6. Is every new API error in `web/es.json` and `docs/PROTOCOL.md`?
7. Is there a test that makes it fail on purpose?
