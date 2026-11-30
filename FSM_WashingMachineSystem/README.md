# Reuse Water System – Firmware 3.18.2 (Wi-Fi)

## What's new in 3.18.2: the tank pump no longer gives up after one slow start

**The fault:** with water in the tank, step 1 sometimes filled the machine with tap water. When the pump started, `PumpGuard` gave it 1 s to get water to the tap sensor. A pump that needed longer (air in the hose, a check valve, a long pipe) was stopped as "dry", the tap valve opened, and the pump was blocked until the machine started a *new* draw. The machine kept drawing from the tap, so no new draw came: the rest of the fill was tap water. The simulation reproduced it: a pump that needs 1.2 s reused 0.1 L instead of 15.8 L in step 1. The same applied to step 3 in Reuse all, and to any short gap in the pump's water (an air pocket), which reads as "the machine closed its inlet".

**What changed:**

- **Pump start time** (new setting, *Tiempo de arranque de la bomba*, default 3 s, 1–10 s): how long the pump has after starting before it is judged. With no water by then plus 0.3 s it stops. The 0.3 s cut-off when the machine closes its inlet is unchanged.
- **The pump tries again while the machine keeps drawing:** 5 s after a cut-off, if tap water is still flowing through the sensor, the pump starts again, up to 3 times per draw (`PUMP_RETRY_MS`, `PUMP_RETRY_STARTS`). Event: *Pump on again: machine still drawing (try n of 3)*. It never restarts into a closed inlet: with no tap-sensor pulse in the last 0.3 s it waits.
- **The tank-wash valve stays closed while the pump starts**, so all its water goes to the machine.
- **Dry starts are counted correctly:** tap water still running in the first 0.3 s after the pump starts (while the tap valve closes) no longer counts as the pump delivering. Without this, a retry could never count as dry and the *tank pump not pumping* alert would not come.
- Settings version 13 adds `pumpStartMs` at the end (328 → 332 bytes); versions 4 to 12 are migrated and keep every value. `GET/POST /api/settings` carry `pumpStartS`.

Tests: unit P3 and P5 rewritten (they asserted the old "no retry in the same draw"), P6–P10 added; simulation F39 (pump needs 1.5 s), F40 (air pocket mid-draw), F41 (pump delivers nothing: 4 tries, one alert, the cycle ends on tap water); history S12 (version 12 → 13); dashboard A26.

## What's new in 3.18.1: one mode bar and one Start button in the app

The three start buttons of 3.18 on Overview (*Reuse and save*, *Reuse only*, *Reuse all*) are replaced by:

- A **Cycle mode** bar (*Modo del ciclo*): three segments, *Reuse and save* | *Reuse only* | *Reuse all* (*Reusar y guardar* | *Solo reusar* | *Reusar todo*). It is built from native radio buttons in a fieldset, so arrow keys move the choice and screen readers announce it as one group. Each segment is at least 44 px tall; all three fit on one row at 320 px in both languages.
- One line under the bar says what the chosen mode does, the description that used to sit under each button.
- One **Start cycle** button (*Iniciar ciclo*). The confirmation keeps its own title and text for each mode, and `POST /api/start` still sends `mode=0/1/2`. *Starting…*, the 10 s confirmation and the *no answer yet* handling are unchanged.

How it behaves:

- **Remembered choice:** Reuse and save the first time; after that the app remembers the last mode chosen on each phone (browser storage; anything unreadable falls back to Reuse and save).
- **While Ready** the mode can be changed even when Start is off (for example with *Start from the dashboard* off; the hint explains why).
- **While a start is pending** the bar is locked.
- **During a cycle** the bar is greyed out and shows the running mode from `cycle.mode`, so a mode changed with START on the controller appears in the app. When the controller is Ready again the remembered choice comes back.
- The viewer user can choose and start, as before.

The firmware, the screen, the API and the stored data are unchanged; only the page inside the firmware changed. Tests: dashboard A13 rewritten, A23 (keyboard, remembered choice), A24 (when it can be used, mode during a cycle), A25 (320 px in English and Spanish, touch targets, translations); A1, A2, A10, A11 and A22 updated.

## What's new in 3.18: a third mode, "Reuse all", to use up the tank water

| Mode (ES) | Step 1 wash | Step 3 rinse | Step 4 rinse water |
|---|---|---|---|
| **Reuse and save** (*Reusar y guardar*) | tank water, tap when the tank is low | tap water | to the tank |
| **Reuse only** (*Solo reusar*) | tank water, tap when the tank is low | tap water | to the drain |
| **Reuse all** (*Reusar todo*), new | tank water, tap when the tank is low | **tank water, tap when the tank is low** | to the drain |

- **When to use Reuse all:** to empty the tank, for example when its water is getting old (*tank water age* near the limit), before a holiday or a tank cleaning, or when the tank is full and the rinse water could not be kept anyway.
- **Step 3 in Reuse all uses exactly the step 1 logic** (`checkAndFillWashingMachine()`): the pump runs only while the machine draws water. As soon as the low float is dry, even in the middle of a fill, the rinse changes to tap water. The interlocks, PumpGuard and STOP are unchanged. The step 3 screen shows `RINSE 3 OF 4` with *Reusing water*, *Using tap water › Tank is low* or *Rinsing...*; step 4 shows *Not saving › Ends in m:ss*. The two older modes are unchanged: step 3 stays on tap water.
- **How to choose it:**
  - **App:** a third Start button, **Reuse all**, next to *Reuse and save* and *Reuse only*, with the same rules (Settings → *Start from the dashboard*; the viewer can use it too).
  - **Panel:** press START once to start (*Reuse and save*); each further press until step 3 ends moves on: *Reuse only* → *Reuse all* → *Reuse and save*. Screen `REUSE ALL` / `REUSAR TODO`. Switching to or from Reuse all during step 3 changes the water source at once.
- **The mode is kept and shown:**
  - A resume after a power cut keeps it: cycle snapshot version 2, and a snapshot from 3.10–3.17 is still read.
  - The water history records the last wash's mode (history version 4; washes from before 3.18 show none). Water use → *Last wash* shows the mode.
  - The tank water used in step 3 counts as *reused* in the cycle, month and total figures.
  - Event log: *Cycle started: reuse all, rinse water to the drain*, *Step 3/4 rinse started (reuse all)*, *Mode changed: reuse all (panel)*, *Cycle resumed: step 3/4, reuse all*. The end alert says the tank water was reused in the wash and the rinse.
- **API:**
  - `POST /api/start` takes `mode=0|1|2`; `save=1|0` still works.
  - The status has `cycle.mode`, `interrupted.mode` and `last.mode`. `cycle.noSave` stays, and is true for Reuse only and Reuse all.
  - `/api/history` and the restore carry `lastMode`.
  - Firmware code: `enum CycleMode { cmReuseSave, cmReuseOnly, cmReuseAll }` with `cycleSaves()` and `cycleReusesInRinse()` replaces the bool `cycleNoSave`.
- **Tests:**
  - Simulation, new scenarios: F30 a full Reuse all cycle (tank 30 L to the low float, 23.7 L reused against 15.8 L in Reuse only), F31 a low tank mid-rinse, F32 an empty tank, F33 a regression check of the old modes, F34 START presses, F35 a switch during step 3, F36 a power cut and resume, F37 a 3.17 snapshot, F38 STOP while pumping. F23 and F28 updated for three modes.
  - History tests H4c and C1b.
  - Dashboard: A13 extended, new A22.
- Build: 1.40 MB flash (44%), 98 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.17: one press of START starts the wash, more presses change the mode

No holding and no waiting. This replaces the press-and-hold choice of 3.8.

| START on the panel | What happens | Screen for about 3 s (ES) |
|---|---|---|
| At `READY`, one press | The cycle starts **at once** in **Reuse and save** | `REUSE & SAVE` › *Press START › to change* (`REUSO+AHORRO` › *Pulse START › para cambiar*) |
| 2nd press, while starting or in steps 1-3 | Switches to **Reuse only**: step 4 sends the rinse water to the drain | `REUSE ONLY` › *Press START › to change* (`SOLO REUSAR`) |
| 3rd press, and so on | Back to **Reuse and save**, and so on | as above |
| A press in step 4 | Nothing changes: the rinse water is already going where the mode said | the current mode › *Mode fixed › Step 4 running* (*Modo fijo › Paso 4 en curso*) |
| Held 15 s (`START_STUCK_MS`) | Reported, nothing more happens | `START BUTTON` › *Button stuck › Release START*; event log *START held 15 s: treated as stuck* |

- Every counted press gives one short beep if the buzzer is on. After the notice the step screen comes back.
- **A press counts when the button goes down.** A press less than 1 s after the last counted one (`START_MIN_GAP_MS`) is ignored, so contact bounce or a quick double tap never counts twice.
- **A button already held at power-up never starts a cycle**: START must first be seen released. A button that sticks while `READY` starts one *Reuse and save* cycle on the press, then does nothing more until it is released.
- The switch is saved in the cycle snapshot right away, so **a resume after a power cut keeps the chosen mode**. The app shows it with the next status (`cycle.noSave`): the *Reuse only* note, and step 4 named *Final drain* or *Save*.
- **The app is unchanged.** *Reuse and save* and *Reuse only* start the cycle as before, and START on the panel can still switch the mode during steps 1-3 of a cycle started from the app.
- Event log: *Cycle started* (panel), *Mode changed: reuse only (panel)*, *Mode changed: reuse and save (panel)*.
- STOP is unchanged (hold 5 s at `READY` for Wi-Fi setup).
- Suggested panel label: *START: pulse = inicia (reusar y guardar) · pulse otra vez = cambia a solo reusar*.
- Tests:
  - Simulation F15 (rewritten): one press starts during the press, step 4 saves.
  - New simulation scenarios: F22 a switch in step 1, F23 a switch back in step 3, F24 a press in step 4, F25 bounce, F26 held at power-up or stuck, F27 a switch then a power cut and resume, F28 an app start then a panel switch, F29 STOP after a switch.
  - Dashboard A21: the note and the step 4 name follow a mode switch without a reload.
- Settings, history, status fields and API unchanged.
- Build: 1.40 MB flash (44%), 98 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.16: the app stays connected during a wash

During a wash the app kept saying *The controller took too long to answer* or *Can't reach the controller* and showed *Offline*, although the phone had full signal and the controller was running normally. Measured on the installed controller (3.15):

| | Answer time |
|---|---|
| Status request, normal | median 24 ms, slowest 308 ms |
| Status request while one connection is open and silent (as Safari leaves them) | **4.1 s, every time** |
| Looking up `reusewater.local` on a Mac | **5.0 s, every time** |

Causes and fixes:

- **The web server waited on silent connections (main cause).** The ESP32 web server serves one connection at a time and waited up to 5 s for a connection that was open but had not sent its request yet. Phones open such connections all the time, so the app's status request (5 s limit) queued behind it. From 3.16 those connections wait in a small waiting room (`HttpConnPool.h`, 4 places) and the server only takes a connection once its request has arrived. A silent one is closed after 5 s without holding anything up. Service shows how many were closed (*Silent connections closed*).
- **Wi-Fi power saving is off.** The radio no longer sleeps between router beacons (the ESP32-S3 default), which delayed answers and lost mDNS questions. The board is mains powered.
- **IPv6 is on**, so the controller also answers the IPv6 question for `reusewater.local`. Apple devices waited 5 s for that answer on every lookup. The wrong-password lockout tells IPv6 devices apart (IPAddress turns every IPv6 address into 0).
- **The status reply is sent straight from its buffer**, without a 2.4 KB copy on the heap for every poll.
- **New `GET /api/ping`**: `{"ok":true,"uptimeS":…}`, no sign-in needed, to time the controller (`tools/latency_probe.py`).
- **The app:**
  - It sends one status request at a time and Refresh no longer cancels it (the extra connections queued on the controller).
  - A request gives up after 4 s. A failure is retried after 1 s, 2 s, 4 s, then every 8 s.
  - The badge shows *Reconnecting…* after one failure and *Offline* only after three in a row.
  - A banner under the app bar says how old the data is, with a *Try again* button.
  - While the data is not live the readings are greyed out, and the status card says *Not live: last updated … If you need to stop the cycle now, press STOP on the controller.*
- **Phone locked or app in the background:** the app stops asking and asks at once when shown again, so unlocking the phone no longer gives an error.
- **Messages appear under the app bar, in the page**, never over the Stop button or its help text (until 3.15 they floated at the bottom). Connection errors go away by themselves when the controller answers again. Polling never shows a message of its own: the banner covers it.
- **Stop, Reuse and save, Reuse only and Wash tank are never sent twice.** If a command gets no answer, the button keeps waiting (*No answer yet. Checking whether the cycle stopped…*) and the next status readings decide. The app then says *Cycle stopped*, or that the controller has not confirmed it (press STOP on the controller). An answer that times out after the status already confirmed the command no longer shows an error.
- **Service tab:** *App response time* (last and slowest of the last 30) and *Silent connections closed*.
- **Two older page bugs found by the browser tests:**
  - The settings switches (*Viewer user*, *Buzzer*, …) did not change when tapped on the switch itself, only on their label.
  - *Resume cycle* stayed visible when resuming was not possible (it had expired, or *Start from the dashboard* was off). The controller still refused it.
- Tests: `tests/test_connpool.cpp` (P1–P7, new) and browser tests **A16–A20** (Reconnecting → Offline → Online, one request at a time, hidden page, message position, Stop with no answer). The browser tests ran on this computer for the first time (112 checks); A13 and A15 were corrected (Playwright waits on a disabled button; the sign-in form is in Spanish until the first status). Nothing in the cycle, valves, pump or interlocks changed.

## What's new in 3.15: the Large screen font is removed, new default alert server, the viewer can run a wash

- **The `viewer` user has every control of the Overview tab:** *Reuse and save*, *Reuse only*, *Stop cycle*, *Wash tank* (and stopping it), and *Resume cycle* / *OK, I checked the machine* after an interrupted cycle, the resume popup included. Until 3.14 the viewer could only look. The start buttons still follow Settings → *Start from the dashboard*. The viewer still has no Service or Settings tab and no history restore, and the controller still refuses those from it (`403` *The viewer user cannot do this. Sign in as admin.*): settings, the event log, history restore, test alert, restart. The rule is one function, `authRoleAllows()` in `AuthToken.h`. In Settings the switch is now called **Viewer user** (*Usuario viewer*).
- **The screen is as in 3.13 again.** The Large screen font that 3.14 added (the built-in font at twice its size, three lines of 10 characters) is removed, with its layout code (`ScreenWrap.h`, `showMessage()`), its tests and its checks. The messages have their 3.13 wording again (*Start washer / Press START*, *Using tap water*, *Ends in 18:42*, ...), on two lines in the font chosen in Settings → Screen font.
- **Hyperlegible is the default screen font**, as before 3.14. Settings has the four fonts: Hyperlegible, Plain sans, Terminal bold, Schoolbook bold.
- **Default alert server: `https://ntfy.hostux.net`** instead of `https://ntfy.sh`, which was unreachable for hours on 2026-11-03.
- **Settings version 12, every setting kept:** a controller that ran 3.14 with the Large font starts in Hyperlegible; a font chosen among the four is kept. A controller whose saved alert server is still the old default `https://ntfy.sh` moves to `https://ntfy.hostux.net`: **subscribe the phone to the topic on the new server** (ntfy app: *Use another server*), or alerts will not arrive. Any other server chosen in Settings is kept, and `https://ntfy.sh` can be chosen again.
- `tests/run_all.sh` now fails when a test file does not compile (before, it could still print *All tests passed*).
- Tests: `tests/test_auth.cpp` **R1** (what each role may do); browser tests **A10** and **A14** updated for the viewer (not run here: no Node.js). `tests/test_history.cpp` **S10** (3.14 settings with the Large font start in Hyperlegible, other values and a chosen server kept) and **S11** (3.6-3.13 settings keep their font; the old default server moves; `ntfy.sh` chosen again is kept); simulation **F5** checks both factory defaults.

## What's new in 3.14 (withdrawn in 3.15)

3.14 added a Large screen font as the default and reworded the screen messages to fit it. It was tried on the installed controller and removed in 3.15. Only its new default alert server remains.

## What's new in 3.13: the tank gauge shows the litres

Until 3.12 the tank icon on the screen showed only what the two float switches say: empty, half or full. From 3.13 the controller **estimates the litres in the 100 L tank** and the yellow header shows them all the time: a gauge filled to the estimate, the number (`63L`), and an arrow up while the tank fills or down while it empties.

- **How it is worked out** (`TankVolume.h`): the tank has no level gauge, so the controller counts the water it moves. Out: what the pump draws for the machine (tap flow sensor, YF-B1). In: rinse water saved in step 4 (drain flow sensor, YF-B10), and tank-wash water while the wash valve is open, at an assumed 6 L/min (that water is not measured). Every loop pass, timed by `millis()`.
- **Corrected by the floats** whenever they say something definite: high float wet → at least 90 L (exactly 90 L the moment it gets wet); low float dry → at most 15 L (exactly 15 L the moment it goes dry); the other two cases bound it the other way. The estimate always stays within 0-100 L.
- **On the screen:** the gauge (x 111-127) rises and falls smoothly toward the estimate, with a ripple on the surface while water moves; the litres and the arrow sit beside it. `FULL` (`LLENO`) when the high float is wet, `EMPTY` (`VACIO`) when the low float is dry (nothing the pump can use). The gauge animates at most 10 times a second (`TANK_ANIM_MS`), and the screen is still sent only when something on it changed.
- **The `W` wash-valve icon is gone** from the header (the valve is still shown in the app, Service → Valves and pump). Titles are now at most **12 characters** so they fit beside the litres; the Spanish step titles became `LAVADO 1/4`, `DESAGUE 2/4`, `ENJUAGUE 3/4`, `AHORRO 4/4`, `DESAGUE 4/4`, and a few others were shortened: `REUSE & SAVE` / `REUSO+AHORRO`, `TANK WASH` / `LAVA TANQUE`, `LIMPIEZA OK`, `PARO LAVADO`, `NOT UPDATED` / `NO ACTUALIZO`, `REUSO AGUA`. A title that is data, the Wi-Fi network name or the IP address, keeps its full width and the litres are left out on that screen.
- **Kept through a power cut:** the estimate is written to flash (`tankL`) at the end of each cycle and tank wash, and after a change of 5 L or more at most every 10 minutes. With nothing saved yet, it starts from the floats (7.5 L, 52.5 L or 90 L).
- **Tunable** in `GreyWaterSystem.h`: `TANK_CAPACITY_L` (100), `TANK_LOW_MARK_L` (15) and `TANK_HIGH_MARK_L` (90), where the floats sit: measure them on the installed tank and adjust; `TANK_WASH_LPM` (6).
- **App:** `/api/status` adds `tankL` and `tankTrend`.
- Tests: `tests/test_tank_volume.cpp` (21 checks); simulation **F21** (a whole cycle: the estimate stays within 5 L of the simulated tank and ends within 3 L; the arrow follows the water; FULL and EMPTY from the floats; the estimate survives a power cut).

## What's new in 3.12: a larger, two-colour screen

The controller's screen is now a **0.96" 128x64 OLED** (SSD1306, I2C) instead of the 128x32 one. It is twice as tall and has two fixed colours: the top 16 rows light up **yellow**, the other 48 **blue** (the glass decides the colour, not the firmware). The cycle, the safety logic, the app and the water history are unchanged from 3.11.

- **Header in yellow:** the step (`WASH 1 OF 4`), the tank icon and the wash-valve `W` sit in the yellow rows; the icons are taller (14 px). The colour change replaces the separator line.
- **Two message lines in blue, every message rewritten for them:** each screen says everything at once and nothing changes while you read it (until 3.11 a message came in parts that took turns every 3 s). The second line adds what used to need a page or was missing, for example *Release to start / Hold: reuse only*, *Release to start / Rinse not saved*, *Cycle cancelled / Everything off*, *Tank full / Valve closed*, *System ready / Version 3.13.0*. During steps 1-3 the bottom line is *25 min left* once the times are known. A message with nothing more to say sits alone in the middle (*Cycle resumed*, *Try again*).
- **Shorter where three parts did not fit:** *No water flow / Check washer* (the phone alert still says to call the installer); *Using tap water / Tank is low* (no minutes in this case; the empty tank icon shows it too); *Low flow / Ends in 9:05* and *Not saving / Ends in 18:42* (the drain is implied).
- **Same letters:** the four screen fonts and their sizes are as in 3.9; every text still fits the 128 px line in both languages.
- **Start-up animation:** the same Border Collie chasing a butterfly as before (`BootAnimation.h` and the drawing logic unchanged). On the taller screen the collie runs along the bottom of the blue rows and the butterfly flutters from its head height up into the yellow band, so it turns yellow as it rises. Then *System ready / Version 3.16.0*. START skips it.
- **Either I2C address:** the screen is found at `0x3C` or `0x3D` (modules with the address jumper moved). The controller now asks the I2C bus whether a screen answers, so a missing screen is reported reliably (the library alone does not notice).
- **Wiring is the same four wires** (3V3, GND, A4 = SDA, A5 = SCL), but **read the labels on the new module**: the pin order differs between makers. A full frame is 1,024 bytes, about 25 ms at 400 kHz, and is still sent only when something on the screen changes.
- `tools/check_screen_text.py` fails a message with more than two parts, and checks the two baselines of every font: all glyphs on rows 17-63, and the two lines at least 2 rows apart.
- Tests: simulation **F18** (header in the yellow rows, two lines, one-part messages, countdowns), **F19** (screen at `0x3D`) and **F20** (the start-up scene, the version, no message of more than two lines in a whole cycle).

The old 128x32 screen is no longer supported: on it only every second row of this layout would show.

## What's new in 3.11: sign in once on each device

Until 3.10 the browser asked for the user name and password every time it was opened again (HTTP Basic: browsers forget it when they close). From 3.11 the app has its **own sign-in form** and the controller **remembers the device**.

- **Sign-in form** (*Iniciar sesión*): user name (`admin` filled in), password, and **Remember this device** (*Recordar este dispositivo*), on by default. The browser's own password box no longer appears.
- **Remembered for 400 days, renewed at every visit**: the controller sets the cookie `gwsid` (`HttpOnly`, `SameSite=Strict`, `Max-Age` 400 days, the longest browsers allow) and renews it each time the app is opened. A device used at least once a year is never asked again. Without *Remember*, the cookie ends when the browser closes.
- **The cookie is a signed token, not the password** (`AuthToken.h`): role, remember flag and a random number, signed with HMAC-SHA256 using a random 32-byte key kept in flash (`authkey`, made at the first sign-in). The signature also covers the role's password, so:
  - **changing the dashboard password signs out every other device** (the device that changed it stays signed in); changing the viewer password signs out the viewers;
  - **Settings → Security → Sign out other devices** (*Cerrar sesión en otros dispositivos*) makes a new key: every other device must sign in again. Use it after losing a phone.
  - Nothing is stored per device: no table to fill up, no flash write at sign-in.
- **Sign out** button (door icon, top bar) for admin and viewer.
- **The page `/` is public**; it holds no data. Every `/api/` request still needs the sign-in and answers `401` *Sign in to continue.* without one. The lockout after 5 wrong passwords per device and minute also covers the form. HTTP Basic is still accepted for tools (curl), but never asked for.
- Each address is a separate site for the browser: sign in once at `reusewater.local` and once at the IP address if both are used.
- New endpoints: `POST /api/login`, `POST /api/logout` (`all=1`: sign out other devices). Event log: *Signed in: admin, device remembered*, *Other devices signed out (new sign-in key)*.
- Tests: unit `tests/test_auth.cpp` (SHA-256 and HMAC test vectors from FIPS 180-2 and RFC 4231, tokens, cookie), K1 (key in flash), dashboard A15 (form, wrong password, remember, sign out). Checked in headless Chrome with a persistent profile: still signed in after the browser is closed and opened again; signed out after Sign out; a sign-in without Remember ends with the browser.
- Build: 1.39 MB flash (44%) with Espressif core 3.3.12.


## What's new in 3.10: resume a cycle cut short, from the app

Until 3.9 a power cut, crash or watchdog restart during a cycle only reported it: the controller came back in `READY` and the cycle was lost. From 3.10 the controller keeps a small **cycle snapshot** in flash, and the app can resume the cycle.

- **What is saved** (`CycleSnapshot`, `GreyWaterSettings.h`, 24 bytes, flash key `cyc`): the step, the mode (*Reuse and save* or *Reuse only*), whether the machine had already filled in step 1 or 3, the cycle's running time and the litres counted so far (tap, reused, saved). It is written when a cycle starts, at each step and when the machine has filled: about six writes per cycle, as wear-free for the flash as the 2.9 marker it replaces. It is removed when the cycle ends or is stopped.
- **At power-up nothing runs by itself.** The controller always starts in `READY` with every output off. The screen shows `INTERRUPTED` › *Check washer* › *Resume in app* (`INTERRUMPIDO` › *Revise lavadora* › *Reanude en app*), and the phone alert says the cycle can be resumed from the app.
- **The app asks in a popup**: *Resume the interrupted cycle?*, with the time, the step, the mode and the minutes left, and three buttons:
  - **Resume cycle** continues at the **start of the saved step**, with the same mode and the water counted so far.
  - **Not now** closes the popup; the Overview notice keeps a *Resume cycle* button.
  - **Don't resume** hides the notice, like *OK, I checked the machine*.
- **Step 1 or 3 after the machine had filled** waits only for the drain that ends the step, not for a new fill. A drain already running at the resume counts.
- **Resume is offered only when it is safe to guess**: for **30 min after power-up** (`RESUME_OFFER_MS`), while `READY` and no tank wash runs, and not when the snapshot is more than **4 h old** (`RESUME_MAX_AGE_S`, checked once the clock is set). START on the panel, or a start from the app, replaces the offer with a new cycle. The popup is shown to the admin only, and only when *Start from the dashboard* is on (Resume is a remote start, `POST /api/interrupted/resume`).
- **Water history:** the litres from before the cut are added when the resumed cycle ends. The resumed step is not used for the typical step times. The cycle duration leaves out the time without power.
- **Limits:** the water that flowed in the interrupted step after its last snapshot is not counted. Step 4 starts again with its full length. A snapshot from 3.9 or older (an upgrade during a cycle is blocked, so only after a downgrade) is reported as interrupted but cannot be resumed.
- Event log: *Resume offered in the app for 30 min*, *Cycle resumed: step 1/4, reuse only, was filled*.
- Tests: simulation F16 (Reuse only cycle cut after the fill, resumed: step 1 ends on the wash drain, mode and litres kept) and F17 (limits); unit tests S6b (step gates) and C1-C3 (snapshot storage, 3.9 marker); dashboard A14 (popup, buttons, expiry, viewer, Spanish).
- Build: 1.39 MB flash (44%) with Espressif core 3.3.12.


## What's new in 3.9: one fixed letter size for every screen message

Until 3.8 a message part too wide for a font's main size was drawn in a smaller size, so the letters changed size from page to page. From 3.9 each of the four screen fonts has **one size for every message**: the largest in which every screen text (107 message pages, English and Spanish) fits the 128 px line without scrolling, centred in the message area under the separator.

| # | Font (ES) | Fixed size | Widest message | Rows used (message area 12-31) |
|---|---|---|---|---|
| 0 | Hyperlegible (*Hiperlegible*), default | capitals 12 px | 128 of 128 px | 13-29 |
| 1 | Plain sans (*Sencilla*) | capitals 13 px | 121 of 128 px | 12-30 |
| 2 | Terminal bold (*Terminal gruesa*) | capitals 12 px (8x16 pixel font) | 128 of 128 px | 14-29 |
| 3 | Schoolbook bold (*Escolar gruesa*) | capitals 11 px | 124 of 128 px | 14-28 |

- Why not the larger sizes of 3.6: in them 28 (Hyperlegible), 5 (Plain sans) and 39 (Terminal, Schoolbook) of the 83 different message pages are wider than the screen; only Plain sans could go up one pixel, and only by shortening five texts (*Tanque no lleno*, *Configurar Wi-Fi*, *Wi-Fi connected*, *Wi-Fi conectado*, *Agua de la llave*).
- Removed the unused larger sizes: `FontHyperlegible13.h`, `FontPlainSans14.h`, `FontTerminal20.h`, `FontSchoolbook14.h`.
- `tools/check_screen_text.py` now fails if any page is wider than 128 px in any font, or if any glyph of a font, at the baseline in `GreyWaterDisplay.cpp`, leaves rows 12-31.
- The header line keeps its small built-in font. Settings, app and history unchanged.
- Build: 1.38 MB flash (43%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.8: "Reuse only" from the panel, by holding START

*Replaced in 3.17: START now starts on the press, and further presses switch the mode.*

The panel has only START and STOP, so START now has two uses at `READY`. The cycle starts when START is **released**, and while it is held the screen shows which cycle the release starts:

| START at `READY` | Screen while held | On release |
|---|---|---|
| Pressed, released before 2 s | `REUSE AND SAVE` › *Release to start* (`REUSAR Y GUARDAR` › *Suelte e inicia*) | **Reuse and save**, the normal cycle |
| Held 2 s (`START_HOLD_MS`) | Changes to `REUSE ONLY` › *Release to start* (`SOLO REUSAR` › *Suelte e inicia*); one short beep if the buzzer is on | **Reuse only**: rinse water to the drain (as the app button of 3.7) |
| Held 15 s (`START_STUCK_MS`) | `START BUTTON` › *Stuck › Check button* (`BOTON START` › *Atascado › Revise el boton*) | Nothing starts; event log *START held 15 s: treated as stuck* |

- A short press starts about 0.1 s later than before (on release instead of on press). A press during the start-up animation still ends it at once; the release then starts the cycle.
- In a running cycle START still does nothing; STOP is unchanged (hold 5 s at `READY` for Wi-Fi setup).
- Suggested panel label: *START: pulse = Reusar y guardar · mantenga 2 s = Solo reusar*.
- Tests: simulation F15 (press during the animation, short press, 2 s hold, 20 s stuck hold); the other scenarios now start on release.
- Build: 1.39 MB flash (44%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.7: "Reuse only" cycle, clearer start buttons

The Overview tab has three buttons, named for what happens to the water:

| Button (ES) | What it does |
|---|---|
| **Reuse and save** (*Reusar y guardar*) | The normal cycle, as before: step 1 uses tank water when there is enough, step 4 sends the rinse water to the tank |
| **Reuse only** (*Solo reusar*), new | Step 1 the same; in step 4 all rinse water goes to the drain and the fill valve stays closed |
| **Stop cycle** (*Detener ciclo*) | Unchanged |

- Each start button has a one-line description under it and its own confirmation. Both follow Settings → *Start from the dashboard*; the view-only user sees neither.
- The **START button on the controller always starts *Reuse and save***, even right after an app request that did not take effect. (From 3.8, holding START for 2 s starts *Reuse only*.)
- During a *Reuse only* cycle: start screen `STARTING` › *Getting ready... › Reuse only* (*Preparando... › Solo reusar*); step 4 header `DRAIN 4 OF 4` (*DESAGUE 4 DE 4*) with *Not saving › To the drain › Ends in 18:42* (*Sin guardar › Al desague › Fin en …*). Step 4 lasts the usual time, so the controller follows the machine's spin. No *tank full* alert. Overview shows *Reuse only: this wash sends the rinse water to the drain* and names step 4 *Final drain*.
- Water history: tank water reused counts as usual, 0 L saved for that wash. Event log: *Cycle started: reuse only, rinse water to the drain*, *Step 4/4 final drain started (reuse only, not saving)*. The end alert says the rinse water went to the drain.
- API: `POST /api/start` takes `save=0` (*Reuse only*) or `save=1`; without it, a normal cycle (older pages keep working). `/api/status` → `cycle.noSave`. Settings and history formats unchanged (versions 10 and 3).
- Tests: simulation F14 (Reuse only cycle, then START on the controller saves again); dashboard A13 (both buttons, `save=0/1`, note and *Final drain*).
- Build: 1.39 MB flash (44%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.6: four new screen fonts, the old ones removed

The household compared letter styles on a real-size preview of the 128x32 screen and picked four. They replace all earlier screen fonts (the six of 3.4, Helvetica Bold included). The cycle, the safety logic and the water history are unchanged from 3.5.

| # | App label (ES) | Main size | Smaller size | Made from | Message parts in the main size |
|---|---|---|---|---|---|
| 0 | Hyperlegible (*Hiperlegible*), default | 13 px | 12 px | Atkinson Hyperlegible Bold (Braille Institute, for low vision) | 61 of 91 |
| 1 | Plain sans (*Sencilla*) | 14 px | 13 px | PT Sans Bold | 84 of 91 |
| 2 | Terminal bold (*Terminal gruesa*) | 16 px, pixel font | 12 px | Terminus Font Bold 10x20 / 8x16 | 45 of 91 |
| 3 | Schoolbook bold (*Escolar gruesa*) | 14 px, serif pixel font | 11 px | Adobe New Century Schoolbook Bold | 49 of 91 |

- **A part too wide for the main size is shown in the smaller size of the same font**, not in Helvetica 12 px as before, so the letters keep their style from page to page. Every screen text fits the smaller size of every font (`tools/check_screen_text.py`, which now measures as the firmware's `getTextBounds` does). In Hyperlegible 12 px the word space is 1 px narrower so *Wi-Fi connected* fits.
- **Removed:** `FontHelvBold14.h`, `FontHelvBold12.h`, `FontNarrowBold13.h`, `FontNarrowLight13.h`, `FontSemiNarrow13.h`, `FontRound13.h`, `FontSerifBold13.h` and their licence files. New: `FontHyperlegible13/12.h`, `FontPlainSans14/13.h`, `FontTerminal20/16.h`, `FontSchoolbook14/10.h`, made by `tools/make_screen_fonts.py`; licences in `licenses/`.
- **Settings version 10** (same 328 bytes): the font numbers of 3.4–3.5 named the removed fonts, so settings from 3.4 and 3.5 are kept but the screen starts in **Hyperlegible**; choose again in Settings → Screen → Screen font if wanted. `screenFont` is now 0–3. The settings JSON has `screenFontCount` (4); restoring a history file made before 3.6 restores the settings except the screen font.
- Tests: history S4, S6 and S9 (fonts 0–3, versions 8 and 9 start in the default font); simulation F5 redraws the Ready screen in all four fonts.
- Build: 1.39 MB flash (44%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.5: a view-only user

For people who should follow the washes and the water figures but must not change the controller.

- **Second sign-in, user `viewer`**, with its own password. Settings → Security → *View-only user* (*Usuario de solo consulta*) turns it on and sets the password (8–32 characters, not the dashboard password). Off by default and after the upgrade; turning it off forgets the password.
- The viewer sees only **Overview** and **Water use**. No Start, Stop, *Wash tank*, *OK, I checked the machine*, *Restore to controller* or *Restore from file*; the Service and Settings tabs are not shown; a note says changes need the admin sign-in. *Download history file* still works (it reads only).
- **Enforced by the controller, not just the page:** with the viewer password, `GET /api/settings`, `GET /api/events` and every `POST` return `403` *The viewer user can only look. Sign in as admin to make changes.* `GET /api/history` comes without the settings (they hold the alert topic). `GET /api/status` has `"role":"admin"` or `"viewer"`, and `defaultPasswords` is only reported to the admin.
- The wrong-password lockout counts both users together (5 wrong in a minute from one device).
- **Settings version 9** adds `viewerPassword` at the end (292 → 328 bytes); 3.4 settings are kept, with the viewer off. The settings JSON has `viewerOn`; `POST /api/settings` takes `viewerOn` (0/1) and `viewerPassword`.
- Tests: history S6–S8 (migration, restart, older versions start with the viewer off); dashboard A10–A12 (viewer view, losing the Settings tab, turning the viewer on) and axe on the viewer's tabs.
- Build: 1.39 MB flash (44%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.4.1: shorter screen messages, full brightness

Only screen texts and the screen brightness change; the cycle, the settings (version 8) and the app are the same as in 3.4.0.

- **Shorter screen messages**: each one says what is happening now and does not repeat the top line or the icons, in one or two parts. Ready: *Inicie lavadora › y pulse START* (the tank level part is gone, the icon shows it); step 1: *Esperando agua*, *Reusando agua*, *Agua de la llave*, *Lavando...*; step 2: *Desaguando › agua jabonosa*; step 3: *Agua de la llave*, *Enjuagando...*; step 4: *Agua al tanque › Fin en 18:42*, *Tanque lleno › Fin en 18:42*; `TERMINADO`: *Reusados 26 L › Guardados 30 L* (or *Ciclo completo*); `DETENIDO`: *Ciclo cancelado*; no flow: *Sin flujo › Revise lavadora › Pida ayuda* (the "if it runs, press STOP" advice stays in the Quick Card); `INTERRUMPIDO`: *Revise lavadora › Inicie de nuevo*; tank wash: *Hasta llenarse › Quedan 9:42*, *Tanque lleno*, *Tanque no lleno*; updates: *No desconecte*, *Reintente*. 127 texts and pages, all fit.
- **Full screen brightness** (contrast 255 instead of the library's 207), set once at start-up.

## What's new in 3.4: minimum flow to save, and the household chooses the screen font

The safety interlocks and the water history are unchanged from 3.3.1. Step 4 now saves only while water really flows.

- **Minimum flow to save** (Settings → Cycle, *Flujo mínimo para guardar*, default 0.5 L/min, 0.5–10). In step 4 rinse water goes to the tank only while the drain flow is above it. At or below it the fill valve closes and the drain opens on the same pass, about 2 s after the flow drops (the drain meter's 2 s average), so the last trickle goes to the drain; if the machine pumps out again (a spin), saving resumes after 2 s above the limit (`SAVE_RESUME_MS`), so the valves do not chatter. The screen shows *Flujo bajo › Al desague*, the event log *Saving paused* / *Saving resumed*. The *tank full* alert now comes only from the tank being full (it used to fire whenever step 4 was not saving). Simulation F13 covers it.
- **Settings → Screen → Screen font** (*Pantalla → Letra de la pantalla*): six letter styles for the messages on the controller screen. The screen changes as soon as the settings are saved, so each household can try them and keep the one they read best.

| # | App label (ES) | Style | Made from | Message parts in its own letters |
|---|---|---|---|---|
| 0 | Original (*Original*) | Helvetica Bold 14 px, default | Adobe Helvetica Bold pixel font | 60 of 91 (the rest in 12 px) |
| 1 | Narrow bold (*Angosta gruesa*) | 13 px, thick strokes | Fira Sans Condensed Bold | 91 of 91 |
| 2 | Narrow light (*Angosta delgada*) | 13 px, thin strokes | PT Sans Narrow Bold | 91 of 91 |
| 3 | Semi-narrow (*Semiangosta*) | 13 px, square | Barlow Semi Condensed Bold | 91 of 91 |
| 4 | Round (*Redondeada*) | 13 px, open | Lato Bold | 88 of 91 |
| 5 | Classic serif (*Clásica con serifa*) | 13 px, serif | Adobe Times Bold pixel font | 83 of 91 |

- A part too wide for the chosen font is shown in Helvetica Bold 12 px, which every message fits; the top line keeps its built-in font. `tools/check_screen_text.py` reports the counts above.
- The fonts are made by `tools/make_screen_fonts.py` (FreeType, 1 bit, capitals 13 px). The free fonts are under the SIL Open Font License; as converted copies they do not carry their Reserved Font Names, so files and labels describe the style (`FontNarrowBold13.h`, …). Licences in `licenses/`.
- **Settings version 8** adds `screenFont` (in what was padding) and `saveMinLpm` (the size grows from 288 to 292 bytes); 3.0–3.3 settings are kept, with the original font and 0.5 L/min. `GET/POST /api/settings` and the history backup carry both.
- Tests: history S3–S5 (migration, restart, bad values); simulation F5 redraws the Ready screen in every font; F13 the minimum save flow.
- Build: 1.38 MB flash (44%), 97 KB RAM (30%) with Espressif core 3.3.12.

## What's new in 3.3.1: alerts survive an alert-server outage

Found on the installed system: the public ntfy.sh server was unreachable for hours (from the home network and from outside). The test alert correctly said *could not connect*, but 3.3.0 gave a real alert only 3 tries in about 15 s, so it would have been lost.

- An alert that cannot be sent (no Wi-Fi, no answer, timeout, 408, 429, 5xx) is kept and tried again after 5 s, 10 s, 20 s … then every 5 min, for up to **30 min** (`ALERT_RETRY_WINDOW_S`). Up to 6 alerts wait at once (`ALERT_PENDING`), each on its own schedule, so a new alert (or the test alert) is never stuck behind one that is waiting. The event log says *Alert failed (code n), trying again for up to 30 min*, then *Alert delivered (try n)* or *Alert failed*.
- The test alert gives up after 30 s (`ALERT_TEST_WINDOW_S`), so the app still answers within its 120 s wait.
- App: the subscribe link under *Alert topic* no longer repeats a topic pasted into *Alert server* (`https://ntfy.sh/topic/topic`); it cleans the address the same way the controller does.
- `Ntfy.h` gains `ntfyRetryDelayMs()` and `ntfyKeepTrying()`; `tests/test_ntfy.cpp` has 31 checks.

## What's new in 3.3: screen messages the whole household understands

The wash cycle, the safety logic, the settings and the history formats are unchanged from 3.2 (no reset, no migration). The app shows the same sentences as before.

The screen line holds only about 15 characters in the bold font, so until 3.2 a message was two or three words (*Not saving*, *Tank low: tap*, *Check machine*) and the header used codes (`2/4 SOAPY DRAIN`). From 3.3 a message has up to five short **pages that change every 3 s**: what is happening, what it means, and what to do or how long it takes.

| When | Header (EN / ES) | Pages, English | Pages, Spanish |
|---|---|---|---|
| Ready | `READY` / `LISTO` | Start washer, › Press START › Tank: low/half/full | Inicie lavadora › y pulse START › Tanque: bajo/medio/lleno |
| Start pressed | `STARTING` / `INICIANDO` | Getting ready... | Preparando... |
| Step 1, not filling yet | `WASH 1 OF 4` / `LAVADO 1 DE 4` | Waiting for › washer to fill | Esperando que › llene la lavadora |
| Step 1, from the tank / tap / tank low | `WASH 1 OF 4` | Reusing water › from the tank / Filling washer › with tap water / Tank is low › Using tap water | Reusando agua › del tanque / Llenando con › agua de la llave / Tanque bajo › Agua de la llave |
| Step 1, washing | `WASH 1 OF 4` | Washing... | Lavando ropa |
| Step 2 | `DRAIN 2 OF 4` / `DESAGUE 2 DE 4` | Soapy water › is not saved | Agua jabonosa › no se guarda |
| Step 3, fill / rinsing | `RINSE 3 OF 4` / `ENJUAGUE 3 DE 4` | Rinsing with › tap water / Rinsing... | Enjuague con › agua de la llave / Enjuagando |
| Steps 1–3, time | (same) | + 25 min left | + Faltan 25 min |
| Step 4, saving / tank full | `SAVE 4 OF 4` / `AHORRO 4 DE 4` | Saving rinse › water in tank › Ends in 18:42 / Tank is full › Rest to drain › Ends in 18:42 | Ahorrando agua › en el tanque › Fin en 18:42 / Tanque lleno › Ya no se guarda › Fin en 18:42 |
| No flow for too long | (step) | No water flow › Is washer on? › If so: STOP › Call installer | Sin flujo › Revise lavadora › Si funciona, › pulse STOP y › pida ayuda |
| Cycle finished | `DONE` / `TERMINADO` | Wash finished › Reused 26 L › Saved 30 L | Lavado listo › Reusados 26 L › Guardados 30 L |
| Cycle stopped | `STOPPED` / `DETENIDO` | Cycle stopped › No water saved | Ciclo detenido › Sin ahorro |
| Power cut during a cycle | `INTERRUPTED` / `INTERRUMPIDO` | Check washer › Resume in app (3.10; *Start again* when it cannot be resumed) | Revise lavadora › Reanude en app (*Inicie de nuevo* si no se puede reanudar) |
| Cycle resumed from the app | `RESUMED` / `REANUDADO` | Cycle resumed | Ciclo reanudado |
| Tank wash | `TANK CLEANING` / `LIMPIEZA TANQUE` | Cleaning tank › Stops when full › or in 9:42 | Limpiando › Para al llenarse › o en 9:42 |
| Tank wash ended | `TANK CLEANED` / `WASH STOPPED` | Tank is clean › and full / Stopped early › Tank not full / Check the tank › Call installer | Tanque limpio › y lleno / Detenido antes › Tanque no lleno / Revise tanque › Pida ayuda |
| Wi-Fi, updates | IP / `ReuseWater-Setup` / `UPDATING` / `UPDATE FAILED` | Wi-Fi connected › App: this IP / Wi-Fi setup › Key … / Updating › Do not unplug / Not updated › Try again | Wi-Fi conectado › App: esta IP / Configurar Wi-Fi › gw-… / Actualizando › No desconecte / Sin cambios › Reintente |

- **Pages** (`GreyWaterDisplay.cpp`): a message is `"page|page|page"`. Each page is measured once and shown in 14 px when it fits, else 12 px. A countdown in a later page (`Ends in 18:42`) does not restart the pages. A notice stays on long enough to show every page once (3 s each, `DISPLAY_PAGE_MS`).
- **Minutes left:** once steps 1–3 have each been timed once (from the second wash), they add *25 min left*: the typical rest of the current step (at least 1 min), the typical later steps and the fixed step 4.
- **Steps in words** in the header (`WASH 1 OF 4` instead of `1/4 WASH`); step 4's clock moved from the header into the last page (*Ends in 18:42*). The *check sensors* alert now says *Step 2 of 4* instead of quoting the screen header.
- **Checks:** `tools/check_screen_text.py` measures every page (147 texts and pages, both languages, 76 in 14 px). Simulation F1 checks the *min left* page on a second cycle; F12 checks the paged Spanish end screen (*Reusados*, *Guardados*). `tests/sim/run_sim.sh` also finds the AgileStateMachine library in `~/Documents/Arduino` (macOS).
- Build: 1.37 MB flash (43%), 96 KB RAM (29%) with Espressif core 3.3.12.

### Phone alerts fixed and more reliable (also in 3.3)

- **Fixed: wrong reason for a failed alert.** The controller marked "no Wi-Fi" as code −2 and "bad server address" as −3, but HTTPClient uses the same numbers for "could not send". A lost connection was shown in the app as *no Wi-Fi* or *bad server address*. The codes are now −100 (no Wi-Fi) and −101 (bad server address).
- **Fixed: alerts lost on a network hiccup.** An alert was tried once. Now an alert with no answer, a timeout, HTTP 429 (too many requests) or a server error (5xx) is tried up to 3 times (after 5 s, then 10 s). An alert raised while Wi-Fi is down waits up to 5 minutes for it (was 60 s). TLS handshake, connect and answer each time out after 10 s (the handshake waited up to 120 s, holding every other alert).
- **Fixed: topics the server refuses.** ntfy accepts only letters, numbers, `-` and `_` in a topic; a space or an accent made every alert fail with HTTP 400. Settings now refuses such a topic, in the app and on the controller.
- **Fixed: subscribe link pasted as the server.** With `https://ntfy.sh/my-topic` in *Alert server*, alerts went to the wrong place as raw JSON. The controller now removes the topic, spaces and trailing slashes from the server address (also for settings saved before 3.3). An empty server means `https://ntfy.sh`.
- **Tapping an alert opens the app** (ntfy `click`, using the controller's IP address).
- **Clearer failures in the app:** *too many alerts, try again later* (429), *the server refused the topic* (400/404), *the server needs a login* (401/403). The event log says how many tries an alert took. The app waits 120 s for the test-alert result (was 75 s).
- **Code:** the alert message, topic check, address clean-up and retry rule moved to `Ntfy.h` (no network code), checked on the PC by `tests/test_ntfy.cpp` (24 checks in 3.3.0). `jsonEscape()` now never cuts a UTF-8 character or an escape in half.

## What's new in 3.2: new name, start-up animation, clearer screen, buzzer on D1

The wash cycle, the safety logic, the settings and the water history are unchanged from 3.1. Settings and history formats are the same (versions 7 and 3): no reset, no migration.

- **New name: Reuse Water System** (*Sistema de Reúso de Agua*): app title, screen, alert titles (*Reuse Water: …* / *Reúso de Agua: …*), sign-in prompt and setup page. The app moves to `http://reusewater.local`, the Wi-Fi setup network is `ReuseWater-Setup` and the wireless-update port is *reusewater*. Internal names stay (`greywater` storage namespace, history file format, default password, source file names), so settings, history and backups are kept.
- **Start-up animation:** after power-on a Border Collie chases a butterfly across the whole screen (about 4 s), then *System ready* shows for 2 s as before. Notices that arrive meanwhile (Wi-Fi address, setup key, *Interrupted*) are shown after it; START or a tank wash ends it at once (`BootAnimation.h`, about 1.6 KB).
- **Clearer screen font:** messages use the Helvetica Bold pixel font, 14 px when the message fits and 12 px otherwise (`FontHelvBold14.h`, `FontHelvBold12.h`). Every screen text fits in 12 px; `tools/check_screen_text.py` measures with the new font. The header keeps the built-in font.
- **Larger tank icon** in the screen header (17 × 10 px, with half-way marks).
- **Buzzer moved from D12 to D1 (TX0).** Do not use `Serial0`. The chip's start-up messages go out on TX0 before the firmware runs, so the buzzer may chirp briefly at power-on; `setup()` now drives the pin LOW first thing.
- **Runbook and Quick Card** rebuilt from editable sources in `manuals/src/` (see `manuals/README.md`) and updated for 3.2.
- Build: 1.37 MB flash (43%), 95 KB RAM (29%) with Espressif core 3.3.12.

## What's new in 3.1: Spanish

The controller screen, the app and the phone alerts are now in **Spanish (Colombia, usted)** or English, chosen in the app under **Configuración → Idioma / Settings → Language**. Spanish is the default, also after updating from 3.0. The wash cycle, the safety logic and the wiring are unchanged from 3.0.

- **Screen:** plain-ASCII Spanish, because the screen fonts have no accents or ñ: `LISTO` / *Pulse START*, `1/4 LAVADO`, `2/4 DESAGUE`, `3/4 ENJUAGUE`, `4/4 AHORRO`, *Reusando agua*, *Agua de la llave*, *Guardando*, `TERMINADO`. Every screen text in both languages is measured against the real font (`tools/check_screen_text.py`): headers fit 16 characters and messages 128 px, so nothing scrolls. Firmware code marks screen texts with `TRS("English", "Español")` and other texts with `TR(...)`.
- **App:** every text (411) has a Spanish translation in `web/es.json` (its `_comment` key explains the check; keys starting with `_` are notes and are left out of the page). `tools/build_dashboard.py` puts it into the page; `tools/i18n_keys.py` lists any text without one. Dates and numbers use the Colombian format. Error messages from the controller are translated by the app.
- **Alerts:** titles and messages in the chosen language. They are now sent as JSON to the ntfy server's root URL (ntfy "publish as JSON"), so accents arrive intact; plain HTTP headers cannot carry them.
- **Stays in English:** the event log on the Service tab (for service and support), and the Wi-Fi setup page (it comes from the WiFiManager library).
- **Setup key on the screen:** in Spanish the screen shows only the key (`gw-a1b2c3`), because *Clave gw-…* does not fit.
- **Settings version 7** (3.1) adds the language; version 6 settings from 3.0 are kept and start in Spanish. Water history is unchanged.
- **Tests:** simulation F12 runs a full cycle in Spanish; history test S1–S2 checks the settings upgrade; dashboard tests A8 (no English left on any tab in Spanish) and A9 (switching language), and axe-core in both languages; screen-text and translation checks in `tests/run_all.sh`.
- Build: 1.31 MB flash (41%) with core 3.0.7, 1.13 MB with core 2.0.17.


## What's new in 3.0

3.0 hardens 2.9 after a full technical assessment. The wash cycle, the pins and the wiring are unchanged. 3.0 passed every PC test and simulation and has run correctly on the installed system. 2.9.3 (same fixes, without the safety task) is kept as a fallback.

### Safety: valves and pump no longer depend on the web server (finding F1)

In 2.9 every valve and pump decision ran in `loop()`, together with the web server. A phone on weak Wi-Fi could hold `loop()` for seconds (the ESP32 web server waits up to 5 s per unacknowledged chunk). During that time the 300 ms pump cut-off and the tank-full checks did not run. In the simulation, a 3 s stall made 2.9.3 run the pump against a closed inlet for 3.2 s and overfill the tank; 3.0 stops the pump in 0.3 s and holds the tank at the high mark.

- **Safety task** (`GreyWaterTask.cpp`): runs every 20 ms at a higher priority than `loop()`. It reads the float switches, runs the pump cut-off and enforces the interlocks, whatever `loop()` is doing.
- **One owner for the outputs** (`GreyWaterOutputs.cpp`): only this module writes the five SSR pins, behind one lock. The cycle *requests* a mode; the interlocks may override it:
  - fill valve (rinse water to the tank) never open while the high float is wet,
  - tank-wash valve never open while the high float is wet (also during the tank-water fill in step 1),
  - pump never on while the low float is dry.
- The interlocks fall back to the same safe states 2.9 used: tap fill instead of the pump, "not saving" (drain open) instead of saving.

### Safety: float switches (findings F2, F3)

- **Overflow fixed:** 2.9 read "high float wet, low float dry" as an *empty* tank, so step 4 kept filling a tank that was full. Now the tank is full whenever the high float is wet. The pump is used only when the low float is wet.
- **Disagreement is reported:** after 3 s of "high wet, low dry", the controller logs it, sounds the alarm beeps and sends a high-priority alert. The app shows *Check float switches*.
- **Debounced, towards safety:** each switch accepts the safe reading in 0.2 s (high float wet, low float dry) and the other reading only after 2 s steady (`TankLevel.h`). A float bobbing at the high mark no longer switches the fill valve every 250 ms; step 4 stops saving for good once the tank is full.

### Reliability

- **No screen, no stop (F8):** 2.9 halted in `setup()` if the OLED did not answer. Now the controller runs without it, logs it and sends an alert.
- **Loop timing and memory** on the Service tab: the slowest `loop()` pass since start-up and in the last minute, and free memory. Passes over 1 s are logged.
- **Smaller page:** the dashboard is sent gzip-compressed, 22 KB instead of 80 KB, so serving it holds the web server for about a quarter of the time. Edit `web/dashboard.html`, then run `python3 tools/build_dashboard.py`.

### Security

- **Setup page (F4):** the Wi-Fi setup page no longer offers firmware upload or erase. WiFiManager registers those pages without a password; 3.0 answers them with "not available" first. The setup network's password is now unique to each board (`gw-` + six characters), shown on the screen while the page is open and printed over USB. Without a working screen it falls back to `greywater`.
- **Update password (F5):** a new update password works at once; 2.9 kept the old one until a restart.
- **Lockout per device (F7):** 5 wrong passwords lock out only the device that sent them, for a minute. In 2.9 anyone on the network could lock everyone out, including the remote Stop.
- **Input checks (F10):** settings numbers are clamped before conversion. **Stop while Ready (F11)** now answers `409 No cycle is running` instead of OK.

### The app reports only what the controller confirmed (F6)

- *Cycle started*, *Cycle stopped* and *Tank wash started* appear only when the controller's status shows the change. If it does not within 10 s, the app says so and re-enables the buttons.
- *Send a test alert* now reports whether the alert server accepted it (*Test alert delivered* or *Test alert failed (no Wi-Fi)*). The Service tab shows the last alert's result; every delivery or failure is in the event log.

### Engineering

- `GreyWaterSystem.cpp` (978 lines) is split by concern: cycle (`GreyWaterSystem.cpp`), outputs and interlocks (`GreyWaterOutputs.cpp`), safety task (`GreyWaterTask.cpp`), flow sensors (`GreyWaterSensors.cpp`), screen (`GreyWaterDisplay.cpp`), event log, buzzer and timing (`GreyWaterDiagnostics.cpp`). Function names used by other files are unchanged.
- **Tests:** 19 float-switch checks (`tests/test_level.cpp`); simulation scenarios F7–F11 (failed float, bobbing float, no screen, `loop()` stalled during pumping and during saving); 21 dashboard checks in a headless browser, including axe-core accessibility on every tab (`tests/app`). `tests/run_all.sh` now fails if any suite fails, and the test stubs build on Linux.
- New status fields: `tankFault`, `screen`, `loop`, `heap`, `alert`. See `docs/PROTOCOL.md`.
- Build: 1.30 MB flash (41%), 72.6 KB RAM (22%), Espressif core 3.0.7. Settings and history formats are unchanged (versions 6 and 3): no reset, no migration.

### Documentation

`docs/ARCHITECTURE.md`, `docs/PROTOCOL.md`, `docs/INSTALL.md`, `docs/TESTING.md` (with the hardware test plan) and the known limitations below.

### Known limitations and pending

- 3.1's Spanish texts have been checked in the simulation, the browser tests and the screen-width check; check them once on the real screen.
- The dashboard still uses HTTP Basic over plain HTTP; keep it on the home network. Passwords are stored unencrypted in flash. (3.11: a sign-in form and a remembered-device cookie replace the Basic prompt; still plain HTTP.)
- `/restart` on the Wi-Fi setup page remains (WiFiManager); the interrupted-cycle check covers a restart mid-cycle.
- Firmware alone cannot remove the last 0.3 s of pump dead-heading; a pressure switch or bypass is still recommended (unchanged since 2.5).
- The Spanish wording was written for Colombian usage (usted) but has not been reviewed by the household yet; changes go in `web/es.json` and the `TR`/`TRS` pairs.


## What's new in 2.9

### Safety and reliability
- **No wireless updates during a cycle.** The controller only accepts an update while it is Ready and no tank wash is running. An update mid-wash would switch every valve off and lose the cycle. The Service tab shows whether updates are allowed now.
- **Interrupted cycles are reported.** A marker is written to flash when a cycle starts and at each step, and removed when the cycle ends. If it is still there at power-up, after a power cut, crash or watchdog restart, the controller:
  - shows `INTERRUPTED` / *Check machine* on its screen,
  - sends a high-priority alert,
  - logs the event,
  - shows a notice on the app's Overview until someone presses OK or starts a new cycle.

  The cycle is not resumed automatically, because the machine's state is unknown after a power cut. From 3.10 the app can resume it (see *What's new in 3.10*).
- **Watchdog.** If `loop()` freezes for 5 s, the controller restarts with every output off, and the interrupted-cycle check takes over. The watchdog is paused during wireless updates.
- **Real valve and pump states.** The status reports what each SSR is actually set to (`outputs` bits: 1 tap, 2 drain, 4 fill, 8 pump, 16 tank wash), and the Service tab shows them.
- **Event log.** The last 50 events are kept in RAM and shown on the Service tab (`GET /api/events`): start-up and restart reason, steps, "machine filled", pump on/off with the reason, alerts, tank wash, Wi-Fi, updates and restores.
- **Settings travel with the history file.** The downloaded history file now includes the settings (without passwords), and Restore from file restores both.

### Security
- **Password prompt.** While either password is still the default, the app opens a dialog asking for two new passwords. Escape does not close it, and it offers Stop while a cycle is running. The default password can no longer be chosen again.
- **Lockout.** After 5 wrong passwords within a minute, the app refuses all requests for a minute, and the lockout is logged.

### For households
- **Time zone** is chosen from a list; *Other* still accepts a POSIX code.
- **Alert setup.** *Create a private topic* fills in a random, hard-to-guess topic and shows the link to subscribe.
- **Quieter routine alerts.** "Cycle complete", "Tank full" and "Tank wash complete" are low priority, and "Cycle stopped" is minimum priority, so most phones show them silently. Warnings stay high priority.
- **Typical step times.** The controller learns how long steps 1–3 usually take on this machine, and the app shows it, for example *Step running for 12:34. Usually about 25 min*.
- **Optional buzzer** on **D12**: an active buzzer module, switched on in Settings. Two short beeps when a cycle ends; three long beeps on alarms (no flow, pump not pumping, tank wash problems, interrupted cycle).
- **Quick card.** A printable one-page card for the household, with an installer commissioning checklist on page two (separate document).

### Engineering
- **Full-cycle simulation** of the real firmware on a PC (`tests/sim`, 48 checks), plus `tests/run_all.sh` to run every test suite with one command.
- Settings version 6 and statistics version 3 both migrate from the previous versions without losing anything.

### Not in 2.9
- **Spanish screen and app text:** it touches every message and needs a native speaker's review of the wording, so it is a separate step.
- **Splitting `GreyWaterSystem.cpp` into smaller files:** best done after 2.9 has run on the real hardware, so any change in behaviour is easy to trace.

## What's new in 2.8.1: Refresh button

Only the app page changed (`DashboardPage.h`).

- **Refresh button** in the top bar, next to the connection badge. It cancels any update still waiting and asks the controller again at once. It shows *Refreshing…* while working, and screen readers hear "Screen updated" when it finishes.
- **No more frozen screen:** every request to the controller now gives up after 5 s (status) or 8 s (actions). Before, one stalled request on weak Wi-Fi could stop all updates until it finished.
- **Slow updates are visible:** if no update arrives for 6 s, the badge changes to *Updating slowly* (amber), so people know when to press Refresh. After two failed updates it shows *Offline*, as before. (From 3.16: *Reconnecting…* after one failure, *Offline* after three.)
- **Fix:** the connection badge and Refresh sit at the right of the top bar again; an earlier change had moved them next to the title.

## What's new in 2.8: the water history is never lost

**Problem:** after updating the firmware, the Water use tab could come back empty.

**Why:** a normal update (USB/DFU or wireless) writes only the program and leaves the history storage (NVS) alone. The history is lost in two cases:
- **The flash is erased:** Burn Bootloader, recovery mode, uploading with another board or partition scheme selected, or "Erase All Flash".
- **The firmware cannot read the stored record:** it then started empty, and the next save overwrote the old record with zeros.

Firmware 2.8 protects the history in three layers.

**1. On the controller**
- The history is written twice ("stats" and a backup copy "stats_bak"); if one is damaged, the other is used.
- A record the firmware cannot read is kept aside ("stats_keep") instead of being overwritten.
- The history is saved again just before every wireless update.
- The Service tab shows where the history came from: *Loaded from the controller*, *Recovered from the backup copy*, *Upgraded from an older firmware*, *Restored from the app*, or *No history stored*.

**2. On every phone that opens the app**
- The app keeps a copy of the history in the phone's browser and updates it whenever the history changes.
- It never replaces a fuller copy with an emptier one.
- If the controller comes back without history, the Water use tab keeps showing the phone's copy, with a banner and a **Restore to controller** button.

**3. As a file**
- **Download history file** and **Restore from file** on the Water use tab.
- The file survives a full flash erase or a replaced board.
- Restoring over existing history asks for confirmation first.

**Notes**
- The phone copy belongs to one browser and one address. Opening the app as `reusewater.local` and by IP address keeps two separate copies, so use the same address each time.
- Settings and the Wi-Fi network are not part of the history file. After a full flash erase they must be set again.
- **New API:** `GET /api/history` (the full history as JSON) and `POST /api/history/restore` (refused if the controller already has history, unless `force=1`). The status adds `history.source` and `history.hasData`.
- **Tests:** `tests/test_history.cpp` adds 19 storage checks. All 52 flow checks still pass.

## What's new in 2.7

Written for the people using the washing machine. Only display texts and the dashboard page changed; the cycle, valve, sensor and pump logic is the same as in 2.6.

### Controller screen (SSD1306)

The screen uses plain words and two key phrases: **Reusing water** (filling from the tank) and **Saving water** (filling the tank). Every message was measured in the screen's font and fits 128 px without scrolling. The header stays within 16 characters.

| When | Header | Message |
|---|---|---|
| Waiting | `READY` | Press START |
| Start pressed | `STARTING` | Starting... |
| Step 1, machine not taking water yet | `1/4 WASH` | Waiting to fill |
| Step 1, filling from the tank / tap / tank too low | `1/4 WASH` | Reusing water / Using tap water / Tank low: tap |
| Step 1, machine filled and washing | `1/4 WASH` | Washing... |
| Step 2 | `2/4 SOAPY DRAIN` | Not saving |
| Step 3, rinse fill / rinsing | `3/4 RINSE` | Using tap water / Rinsing... |
| Step 4 | `4/4 SAVE 18:42` | Saving water / Tank full: drain |
| Any step, no flow for too long | (unchanged) | No water flow |
| Cycle finished | `DONE` | Reused 26 L (or Cycle complete) |
| Cycle stopped | `STOPPED` | Cycle stopped |
| Manual tank wash | `TANK WASH 9:42` | Cleaning tank |
| Tank wash finished / stopped / problem | `TANK CLEANED` / `WASH STOPPED` | Tank full / Stopped early / Check tank |
| Wi-Fi setup | `ReuseWater-Setup` | Join this Wi-Fi |
| Wi-Fi connected | IP address | Connected |

### Dashboard tabs

| Tab | For | Shows |
|---|---|---|
| Overview | Household | Current status, Start and Stop, storage tank, Wash tank |
| Water use | Household | Last wash, this month (share of reused water), monthly figures, totals by period |
| Service | Installers and technicians | Flow sensors (rate, state, pulses), valves and pump, tank level switches, current step with fill progress and guard, controller details |
| Settings | Everyone | Unchanged |

- **Same wording as the screen:** step names are Wash, Soapy drain, Rinse and Save.
- **Valve and pump states (Service tab):** the tank-wash valve state is reported by the controller. The other states are expected values, worked out from the current step and fill source, because the status API does not report each relay.
- **Layout and accessibility:** the tab bar wraps on small screens. No tab scrolls sideways, even at 320 px with text enlarged 200%. All tabs pass axe-core with 0 violations, and 17 of 17 targeted accessibility checks pass.

## What's new in 2.6

### Fix: the cycle moved from Fill to Drain while the machine was still filling

**Cause:** a regression in 2.4. Fill 1/4 ended once it had seen the machine take water *and* a drain start, in any order. Version 2.3 had discarded any drain seen before the fill; 2.4 dropped that ordering. As a result, either of these made the step end the moment the fill was detected:
- a drain-pump run at the start of the machine's program, which many machines do to empty leftover water;
- a few seconds of interference on the drain wire, for example when the tank pump starts.

Tests S9 and S10 reproduce it: with 2.5, Fill 1/4 ended 4 s and 9 s into the fill.

**Fix: a "machine is filled" guard** (`CycleGates` in `FlowMeter.h`). In Fill 1/4 and Rinse 3/4, a drain only ends the step if it **starts after** the machine has:
1. taken water in this step (flow already running at START counts),
2. taken at least the **Minimum fill** (new setting, default 3 L, range 0.5–50 L), and
3. stopped taking water (its inlet has closed).

Top-ups during the wash are fine. If the inlet never closes, the step waits and the step watchdog alerts.

**Dashboard:** during Fill and Rinse, the timing line shows the litres taken and whether the guard is set, for example *Filling: 2.1 L taken of at least 3 L*, then *Filled (11.6 L taken); waiting for the drain*. The status API adds a `fill` object.

**Settings migration:** settings from 2.4 and 2.5 migrate with the new default added, so there is no reset this time. `SETTINGS_VERSION` is 5.

The tests now total 52 checks, including S9–S13 for this fix. All earlier drain and pump tests still pass.

## What's new in 2.5

### Tank pump protection

In 2.4 the tank pump was switched by the slow flow meter (2 s average, 2 s stop delay). When the washing machine closed its inlet valve, the pump kept pushing against it for about 3.7 s on every draw, which wears a pump out.

`PumpGuard` (in `FlowMeter.h`) now switches the pump off on its own:

- **Fast cut-off:** on every `loop()` pass while the pump runs, if no tap-sensor pulse arrives for `PUMP_NO_FLOW_MS` (300 ms), the pump stops and the tap takes over at once. At fill rates of 5–10 L/min, pulses arrive every 10–20 ms.
- **Start-up grace:** the pump has `PUMP_START_GRACE_MS` (1 s) after starting for water to flow, so the dip while the tap valve closes and the pump spins up does not trip it.
- **No restart into a closed inlet:** after a cut-off, the pump stays off until the machine starts a new draw (a new confirmed flow on the tap sensor). If the machine pauses for less than about 2 s between draws, the next draw is supplied from the tap.
- **Dry-start alert:** a start with no water at all (air lock, blocked intake, dry pump) also stops within about 1.3 s. After `PUMP_DRY_ALERT` (3) dry starts in one cycle, a high-priority phone alert is sent.

Measured in the PC tests (`tests/`, P1–P5), the pump runs against a closed inlet for 0.29 s, down from 3.75 s in 2.4. Over five bursts of filling, the total drops from 19 s to 1.45 s. The time to switch *to* tank water is unchanged (about 4 s into each draw).

Firmware alone cannot remove the last 0.3 s. For full protection, use a pump with a built-in pressure switch, or fit a pressure switch or a small bypass back to the tank.

## What's new in 2.4

### Fix: drain sensor did not advance the cycle

**Symptom:** the cycle stayed in a step, usually Fill2 (3/4 RINSE), and only moved on after the drain flow sensor was unplugged and plugged back in.

**Causes found:**
1. **The flow-start detector latched.**
   - `detectRisingEdge()` kept a static "detected" flag that was cleared only when it was itself called with an exact zero reading, and no step re-armed it.
   - If at least one pulse arrived in every 250 ms window between the two drains, it stayed latched and Fill2 never saw the rinse drain start. That takes a steady pulse train of about 4 pulses/s or more: a trickle of about 0.7 L/min, or electrical pickup on the signal wire.
   - Unplugging the sensor forced a zero reading, which re-armed it; the step then ended 4 s after plugging back in.
   - `tests/old_detector_repro.cpp` and `tests/old_cycle_compare.cpp` reproduce this with the unchanged 2.3 code.
2. **There was no flow threshold.** One pulse in a 250 ms window counted as flow, and one empty window reset the 4 s timer. Noise looked like flow, while slow pulsed flow was never detected.
3. **The signal level could be marginal (wiring).**
   - The FlowSensor library's `begin(fn, pullup)` parameter is inverted, so the internal pull-up was on.
   - Together with the 10 kΩ/20 kΩ divider recommended in runbook 1.1–2.3, a sensor with an internal pull-up gave a high level of about 2.5–2.65 V, against the ESP32-S3's 2.48 V minimum.
   - Any contact resistance in a connector could stop the pulses, which may be why reseating the plug helped.

**Changes:**
- **`FlowMeter.h`** replaces the old detector and the FlowSensor library. Its rate is a 2 s average.
- **Threshold with time-based debounce:** water counts as flowing above the *Flow threshold* (default 1 L/min, adjustable in Settings) for the flow detection time, and as stopped below it for 2 s. Gaps up to 1 s are tolerated. Steady noise below the threshold can no longer block a step.
- **Continuous updates:** the meters update on every `loop()` pass. Each step re-arms detection when it begins (`CycleGates`), so nothing stays latched.
- **Glitch filter:** the interrupts ignore pulses closer than 1 ms apart, such as relay switching spikes.
- **Library removed:** the FlowSensor library is no longer needed. Its flow-rate calculation divided by whole seconds and returned infinity or NaN.
- **Sensor check:** the dashboard's Controller panel shows each sensor's pulse count and whether it reads flow.
- **Tests:** `tests/` holds the PC test checks (46 from 2.5), including the reported fault, plus the old code run through the same scenarios (see `tests/README.md`).
- **Limit:** interference at mains frequency (50 or 60 Hz) on the signal wire looks exactly like about 10 L/min of flow, so no firmware can filter it out. If the dashboard's sensor check counts pulses while no water flows, fix the wiring.

**Wiring change, recommended:** replace the flow sensors' 10 kΩ/20 kΩ divider.
- Fit a small Schottky diode (for example BAT54 or 1N5819) from the sensor signal to the pin, cathode toward the sensor.
- Add a 10 kΩ pull-up from the pin to 3V3.
- This works whether the sensor output is open-collector, has its own pull-up, or is push-pull. The pin sees about 0.3 V low and 3.3 V high.

### Accessibility fixes (from the audit)

- **Contrast:** text contrast is at least 4.5:1, and control outlines and progress segments at least 3:1, in both themes.
- **Step tracker:** completed steps show a check mark and the hidden text "completed". The current step has `aria-current`.
- **High contrast mode:** the selected tab, unavailable buttons and progress are all distinguishable.
- **Announcements:** the screen reader hears step changes, the end of a cycle and warnings once, from dedicated announcement regions. The connection badge no longer repeats every 2 s.
- **Settings errors:** they appear under the field, the field is marked invalid, and the error message stays until dismissed.
- **Unavailable buttons:** Start, Stop and Wash tank stay focusable with their reason read out. Focus is no longer lost when a button becomes unavailable.
- **Headings:** an `h1` and a status heading. The tabs work with the arrow keys, Home and End.
- **Field names:** each field's name is its label only; the hint and the unit ("in seconds") are read as its description.
- **Text size:** sizes are in `rem`, so the browser's text-size setting applies. The tank drawing is hidden from screen readers, because the facts list carries the level.
- **Controller screen:** short static messages that fit without scrolling, such as *Tap water*, *Draining* and *Check sensors*. The dashboard keeps the full sentences.

Axe-core reports 0 violations in every state, and 17 of 17 targeted checks pass.

`SETTINGS_VERSION` is now 4 (adds the flow threshold), so settings reset to the defaults once. Statistics are kept.

## What's new in 2.3

The dashboard now shows what the system achieves, not just what it is doing.

- **"This month" panel:**
  - It leads with the share of the washing machine's fill water that came from the tank, for example *62%*, with a tank/tap split bar.
  - A comparison with the previous month, for example *Better than September*.
  - The litres translated into washes, using this controller's own average fill: *About 4 washes worth of fill water came from the tank*.
  - The all-time total.
  - The litre table is still there, under **Details**.
- **Last wash summary:**
  - The Ready screen shows when the last wash ended, how long it took, and the litres reused and saved.
  - Stopped washes are labelled as stopped.
  - The summary is stored in flash, so it survives a power cut.
- **Readiness instead of an empty screen:** the Ready state says what the next wash will get, using the tank level and water age:
  - *The tank has water ready for the next wash, stored for 5 h.*
  - *The tank is empty, so the next wash will use tap water.*
  - A warning when the water is past its age limit.
  - The empty progress bar is hidden until a cycle starts.
- **Empty states:** a new install or a new month shows one clear sentence instead of rows of zeros.
- **Disabled buttons:** they now turn neutral grey instead of a faded red or green.
- **Statistics upgrade:** `STATS_VERSION` 2 adds the previous month and the last wash. Statistics stored by earlier versions are migrated, so the all-time totals are kept.
- **Fix:** washes recorded before the clock was set (no Wi-Fi yet) used to be dropped from "this month" when the clock arrived. They are now kept.
- `/api/status` adds `prevMonth` and `last` objects.

## What's new in 2.2

- **Manual tank wash** from the dashboard: the **Wash tank** button in the Storage tank panel opens the tank-wash valve (D0) while the system is Ready.
- **Closes when the tank is full:** the valve closes the moment the high-level switch (D8) reports water. This is checked on every `loop()` pass, not every 250 ms.
  - If the high-level switch is wet but the low-level switch (D9) is dry, the switches disagree. The valve still closes, and the OLED and an alert ask you to check the floats. Closing early is safe; overflowing is not.
  - The button is unavailable when the tank is already full, or while a cycle runs.
- **Other ways the wash ends:**
  - **Stop washing** on the dashboard, or the STOP button on the controller.
  - Starting a cycle.
  - A safety time limit (default 10 min, setting *Manual wash time limit*, 1–30 min), in case a level switch has failed. Reaching the limit sends a high-priority alert.
- **Screen and phone feedback:** the OLED shows `TANK WASH m:ss` with the time left before the limit. When the wash ends it shows why (*Tank full: valve closed*, *Tank wash stopped*, or *Time limit: check level switch*). The dashboard shows a matching message, and the full and time-limit endings also send a phone alert.
- `SETTINGS_VERSION` is now 3, so settings saved by 2.1 reset to the defaults once.

## What's new in 2.1

- **Redesigned dashboard:** app bar with connection badge, Overview and Settings tabs, status panel with step tracker, tank panel, four key figures (tap flow, drain flow, water reused and saved this month), savings table and controller details. Light and dark mode.
- **Start and Stop buttons** are always on the dashboard. Start is enabled only when the system is Ready and asks for confirmation; Stop is enabled only while a cycle runs and acts at once. Buttons show *Starting…* / *Stopping…* until the controller confirms.
- **Start from the dashboard is on by default.** It can still be turned off in Settings. `SETTINGS_VERSION` is now 2, so settings saved by 2.0 are reset to the defaults once.
- **Tank-wash valve moved from D1 to D0** (`OUT_WASH_EV D0`). D0 is the RX0 pin, which the board does not drive at power-up, so the valve no longer clicks at boot.

Firmware 2.0 adds Wi-Fi features on the Arduino Nano ESP32. The wash cycle works exactly as before without Wi-Fi; every network feature runs in the background and never delays valve switching.

## What's new in 2.0

| Feature | What it does |
|---|---|
| Dashboard | Web page at `http://reusewater.local`: current step, countdown, tank level, tank-wash valve, live flow rates, water statistics, Start and Stop buttons |
| Phone alerts | Push messages through [ntfy](https://ntfy.sh): cycle complete, cycle stopped, tank full, step stuck (no flow), tank water too old |
| Step watchdog | Steps 1–3 that run longer than the alert time send one alert and show *No flow seen: check sensors* on the OLED. The step keeps waiting, so a slow machine is never cut short |
| Water statistics | Litres of tank water reused, rinse water saved to the tank and tap water used: this cycle, this month, all time. Stored in flash |
| Tank water age | Time since the tank went from empty to holding water. Alert when it passes the limit (default 48 h) |
| Wireless updates | Upload new firmware over Wi-Fi (ArduinoOTA). All valves switch off during the update |
| Wi-Fi setup page | WiFiManager: choose the home network from a phone, no password in the code |
| Settings page | Wash timing, final drain length, flow detection time, alert limits, alert topic, time zone and passwords, saved in flash |
| Clock | NTP time for monthly totals and water age |

### Bug fixed: flow rate

`FlowSensor::read()` divides by whole seconds (`(millis() - _timebefore) / 1000`). At the sketch's 250 ms reads that is 0, so the library's flow rate was infinity during flow and NaN without flow. Flow detection only worked because `inf > 0` is true. The firmware now computes the rate from the library's volume counter, which is correct, so the dashboard shows real L/min values and the volumes are accurate.

## Files

| File | Contents |
|---|---|
| `FSM_WashingMachineSystem.ino` | `setup()`, `loop()`, state machine wiring |
| `GreyWaterSystem.h/.cpp` | Wash cycle: buttons, steps, manual tank wash, statistics, tank age, status snapshot |
| `GreyWaterOutputs.h/.cpp` | The five SSR outputs, float switches, safety interlocks, pump cut-off (3.0) |
| `GreyWaterTask.cpp` | Safety task (every 20 ms) and the lock it shares with `loop()` (3.0, FreeRTOS) |
| `GreyWaterSensors.h/.cpp` | Flow-sensor interrupts and meters (3.0) |
| `GreyWaterDisplay.cpp` | OLED drawing (3.0) |
| `GreyWaterDiagnostics.h/.cpp` | Event log, loop timing, buzzer, restart reason (3.0) |
| `GreyWaterSettings.h/.cpp` | Settings and statistics stored in flash (Preferences) |
| `GreyWaterNet.h/.cpp` | Wi-Fi, setup page, dashboard API, wireless updates, NTP, alerts |
| `FlowMeter.h`, `TankLevel.h` | Hardware-free logic: flow detection, step gates, pump guard, float debouncing (unit tested) |
| `web/dashboard.html` | The dashboard page (source) |
| `DashboardPage.h` | The page, gzip-compressed, generated by `tools/build_dashboard.py` |
| `docs/` | Architecture, protocol, installation, testing |
| `tests/` | PC tests and simulation (`sh tests/run_all.sh`) |

## Libraries

Install with the Arduino IDE Library Manager:

- **WiFiManager** by tzapu (new in 2.0)
- Adafruit GFX Library, Adafruit SSD1306, AgileStateMachine (FlowSensor is no longer needed from 2.4)

`WiFi`, `WebServer`, `ESPmDNS`, `ArduinoOTA`, `HTTPClient`, `WiFiClientSecure` and `Preferences` come with the ESP32 board package.

Board: **Arduino Nano ESP32**, pin numbering **By Arduino pin (default)**. Verified build of 3.0 with the Espressif ESP32 core 3.0.7: 1.30 MB flash (41% of the 3 MB app slot, so wireless updates have room) and 22% RAM. Also builds with core 2.0.17.

## First-time setup

1. Upload the firmware over USB once.
2. On first boot the OLED shows `ReuseWater-Setup` and `Key gw-xxxxxx`. On a phone, join the Wi-Fi network **ReuseWater-Setup** with that key (it is unique to the board and also printed on the USB serial monitor at 9600 baud). If the board has no working screen, the key is `greywater`.
3. A setup page opens (if not, browse to `192.168.4.1`). Choose the home network and enter its password.
4. The controller connects and the OLED shows its IP address for 6 seconds.
5. Open `http://reusewater.local` (or the IP address). Sign in as `admin` / `greywater`.
6. Open **Settings**: set new dashboard and update passwords, and an alert topic.
7. Install the **ntfy** app on the phone, subscribe to the same topic, and press **Send a test alert**.

The setup page closes after 3 minutes; the system then runs without Wi-Fi. To open it again (new router, new password), hold **STOP for 5 seconds** while the screen shows `READY`.

## Wireless firmware updates

In the Arduino IDE, choose **Tools > Port > reusewater at <IP>** (network port), then Upload. Enter the update password when asked. Updates are accepted only while the controller is Ready and no tank wash runs (since 2.9). The controller switches all valves and the pump off, shows `UPDATING`, and restarts when finished.

## Dashboard API

Every `/api/` request needs a sign-in: the `gwsid` cookie from `POST /api/login` (3.11), or HTTP Basic for tools. The page `/` itself is public (3.11). User `admin` (the dashboard password) can use everything. User `viewer` (3.5, only when a viewer password is set in Settings) can use only `/`, `/api/status` and `/api/history` (without settings); everything else answers `403`. Actions (`POST`) also need the header `X-GW: 1`, which blocks other websites from pressing buttons with the remembered password.

| Method | Path | Purpose |
|---|---|---|
| GET | `/` | Dashboard page (public from 3.11; renews a remembered sign-in) |
| POST | `/api/login` | Sign in: `user`, `password`, `remember` (`1` keep this device signed in for 400 days, `0` until the browser closes); sets the `gwsid` cookie (3.11) |
| POST | `/api/logout` | Sign out this device; `all=1` (admin): sign out every other device with a new key, this one stays signed in (3.11) |
| GET | `/api/status` | Live status and statistics (JSON) |
| GET | `/api/settings` | Current settings (JSON, passwords not included) |
| POST | `/api/settings` | Save settings (form fields, same names as the GET response, plus `webPassword`, `otaPassword`, `viewerPassword`) |
| POST | `/api/stop` | Stop the cycle (409 when no cycle runs, from 3.0) |
| POST | `/api/start` | Start a cycle (when enabled in Settings, on by default, and the system is Idle); `save=0` for *Reuse only* (3.7) |
| POST | `/api/wash` | Start a manual tank wash (only while Idle and the tank is not full) |
| POST | `/api/wash/stop` | Stop the manual tank wash |
| POST | `/api/test-alert` | Send a test alert |
| POST | `/api/restart` | Restart the controller (only in Idle) |
| GET | `/api/history` | Water history as JSON, with settings (no passwords) |
| POST | `/api/history/restore` | Restore history (409 if history exists, unless `force=1`) |
| GET | `/api/events` | The last 50 events |
| POST | `/api/interrupted/dismiss` | Hide the interrupted-cycle notice |
| POST | `/api/interrupted/resume` | Resume the cycle cut short (3.10; within 30 min of power-up, needs *Start from the dashboard*) |

Full message formats, status fields and error codes: `docs/PROTOCOL.md`.

## Settings (web page)

| Setting | Default | Range |
|---|---|---|
| Wash every | 10 s | 1–600 s |
| Keep the valve open | 2 s | 0.25 s up to the interval minus 0.25 s |
| Manual wash time limit | 10 min | 1–30 min |
| Final drain length | 20 min | 1–120 min |
| Flow detection time | 4 s | 1–30 s |
| Start from the dashboard | On | On / off |
| Warn when a step takes longer than | 90 min | 10–600 min |
| Warn when tank water is older than | 48 h | 1–240 h |
| Alert server | `https://ntfy.hostux.net` (3.14; `https://ntfy.sh` until 3.13) | Any ntfy server |
| Alert topic | Empty (alerts off) | — |
| Time zone | `<-05>5` (UTC−5) | POSIX TZ string |
| Dashboard / update passwords | `greywater` | 8–32 characters |
| Viewer user (`viewer`; Overview controls from 3.15, no settings) | Off | On with a password of 8–32 characters, not the dashboard password |

The `#define`s in `GreyWaterSystem.h` are the factory defaults for first boot. Changing them later has no effect until the stored settings are reset (bump `SETTINGS_VERSION` in `GreyWaterSettings.h`).

## Behavior notes

- **Offline first:** Wi-Fi connects in the background. Without Wi-Fi the cycle, OLED and buttons work as before; alerts raised while offline are sent if Wi-Fi returns within 60 seconds, otherwise dropped.
- **Remote Stop** acts exactly like the STOP button. **Remote Start** asks for confirmation every time, because nobody may be at the machine; turn it off in Settings if that is a risk.
- **Water accounting:** flow through the tap sensor counts as *tank water reused* while the pump fills from the tank, and as *tap water* during tap fills. Flow through the drain sensor counts as *saved to the tank* while step 4 saves water. This assumes the tap sensor sits on the machine inlet after the tank and tap lines join, which is how the fill logic already treats it.
- **Tank water age** starts when the level rises above the low switch and resets when it falls below it again, so it reports the age of the oldest water. It needs three equal level readings 10 s apart, so sloshing does not reset it.
- **Statistics** are written to flash at the end of each cycle and when the tank age starts or resets, a few writes per day.
- **Alerts use HTTPS without certificate checking.** They contain no secrets; anyone who knows the topic name can read them, so use a long, random topic.
- **Security:** keep the dashboard on the home network. Do not forward router ports to it. Change both default passwords on first use. Give people who only need to look the `viewer` sign-in, not the admin password.
- **Float switches (3.0):** the tank is full whenever the high float is wet; the pump is used only when the low float is wet. These rules are enforced every 20 ms by the safety task, in every state.
- **Pin D0** (tank-wash valve) is also the RX0 serial pin. `Serial` uses USB, so do not use `Serial0`. A 10 kΩ resistor from D0 to GND keeps the SSR firmly off while the board starts.

---

## Earlier changes (1.x)

This update improves the OLED display and its messages, and adds periodic washing of the grey-water tank while the washing machine fills with **tank water**, using a dedicated solenoid valve (`OUT_WASH_EV`). While the tank-water fill is active, the wash valve opens every 10 seconds.

## Summary

| File | Change |
|---|---|
| `GreyWaterSystem.h` | `OUT_WASH_EV` set to `D1`; tank-wash constants; display constants; `FreeSans9pt7b` font; new display function prototypes (replace `testscrolltext()`) |
| `GreyWaterSystem.cpp` | Periodic tank-wash logic in `fillWashingMachineWithTankWater()`; new OLED display module; clearer messages for every state; Drain2 countdown |
| `FSM_WashingMachineSystem.ino` | `OUT_WASH_EV` added to `allSSROff()`; `displayUpdate()` called every `loop()`; boot message uses the new display |

## How the tank wash works

`setRelayState()` takes five outputs in this order:

```cpp
setRelayState(tap, drain, fill, motor, wash);
```

When `fillWashingMachineWithTankWater()` runs, the wash output comes from `tankWashOutput()`:

```cpp
void fillWashingMachineWithTankWater() {
  DEBUG_PRINT("Filling with tank water + washing tank.");
  setRelayState(ssrOFF, ssrON, ssrOFF, ssrON, tankWashOutput());
}
```

1. The first call in a state starts the wash timer, and the valve opens immediately.
2. The valve stays open for `TANK_WASH_OPEN_TIME` ms, then closes.
3. Every `TANK_WASH_PERIOD` ms (10 s) the valve opens again, for as long as the tank-water fill continues.
4. `resetTankWash()` restarts the timer on every state entry (and in Idle).

Timeline with the default settings:

```
time (s):  0    2         10   12        20   22
valve:     OPEN-closed----OPEN-closed----OPEN-closed ...
```

### When the tank is washed

The tank-water fill only happens in **Fill1 (1st Fill)**, when the tank is not low and tap demand has been detected. That is the only time the wash valve opens.

When Fill1 switches back to tap water, the wash valve closes. If the fill switches back to tank water in the same state, the 10-second cycle continues from where it started rather than restarting.

The wash valve is **closed** during idle, run, tap-water filling, draining soapy water, saving water to the tank, and when the tank is full.

## Configuration

In `GreyWaterSystem.h`:

```cpp
#define OUT_WASH_EV D1             // Wash tank solenoid valve pin
#define TANK_WASH_PERIOD 10000     // ms between valve openings (opens every 10 s)
#define TANK_WASH_OPEN_TIME 2000   // ms the valve stays open on each opening
```

- `TANK_WASH_OPEN_TIME` must be smaller than `TANK_WASH_PERIOD`. If it is equal or larger, the valve stays open for the whole tank-water fill.
- The state logic runs every `OPERATION_DELAY` (250 ms), so the open time is effectively rounded to 250 ms steps. Use multiples of 250 ms for predictable timing.

## Detailed changes

### `GreyWaterSystem.h`

- `OUT_WASH_EV` moved to `D1`. On the Arduino Nano ESP32, D1 is also the TX0 pin of UART0. `Serial` in this sketch uses the USB port, so D1 is free, but do not use `Serial0` in the same sketch. During power-up the board may briefly pulse TX0, so the tank-wash valve can click for a moment at boot.
- Added `TANK_WASH_PERIOD` and `TANK_WASH_OPEN_TIME`.
- Added the prototype `void resetTankWash();`.

### `GreyWaterSystem.cpp`

- **New tank-wash block:** `tankWashStarted`, `tankWashStartTime`, `resetTankWash()` and `tankWashOutput()`.
- **`fillWashingMachineWithTankWater()`:** the wash output is `tankWashOutput()`, which opens the valve every `TANK_WASH_PERIOD` ms.
- **`fillWashingMachineWithTapWater()`:** the wash output is `ssrOFF`.
- **`checkAndFillWaterTank()`:** the "Tank Full - Standing By" branch calls `noSavingWater()`. It sets the same outputs as a tap fill, with the wash valve closed.
- **`handleIdleStateEntry()` and `handleFillDrainEntry()`:** call `resetTankWash()`.

### `FSM_WashingMachineSystem.ino`

- `allSSROff()` includes `OUT_WASH_EV`, so the wash valve is forced off at boot like the other outputs.
- `pinMode(OUT_WASH_EV, OUTPUT);` in `setup()`.

## Relay table

| Function | Tap | Drain | Fill | Motor | Wash |
|---|---|---|---|---|---|
| `fillWashingMachineWithTankWater()` | OFF | ON | OFF | ON | Opens every 10 s for `TANK_WASH_OPEN_TIME` |
| `fillWashingMachineWithTapWater()` | ON | ON | OFF | OFF | OFF |
| `drainSoapyWater()` | ON | ON | OFF | OFF | OFF |
| `noSavingWater()` | ON | ON | OFF | OFF | OFF |
| Save water to tank (`checkAndFillWaterTank()`, low/medium) | ON | OFF | ON | OFF | OFF |
| `allSSROff()` (boot) | OFF | OFF | OFF | OFF | OFF |

## OLED display

### Layout

The 128x64 two-colour screen (3.12) is split into a yellow header (rows 0-15) and a blue message area (rows 16-63):

```
+--------------------------------+
|WASH 1 OF 4       63L ^ [~~~]   |   yellow: step + tank litres, arrow, gauge (3.13)
|                                |
|         Reusing water          |   blue, top line: what is happening
|          52 min left           |   blue, bottom line: what it means or how long
+--------------------------------+
```

Until 3.11 the screen was 128x32, with the header above a separator line and one message line.

- **Header (small built-in font, yellow):** the step, for example `WASH 1 OF 4`, or the event, for example `DONE`. At most 12 characters (3.13).
- **Tank gauge (3.13):** filled to the estimated litres, with the number (`63L`) and an arrow (up: filling, down: emptying) beside it; `FULL` / `EMPTY` from the floats. See *What's new in 3.13*. The `W` wash-valve icon of 3.0-3.12 is gone.
- **Message (blue, the font chosen in Settings → Screen font):** Hyperlegible (default), Plain sans, Terminal bold or Schoolbook bold, one size for every message (3.9). From 3.12 every message is one or two lines (`"top|bottom"`), each fitting 128 px in all four fonts and both languages (`tools/check_screen_text.py`). One line sits alone in the middle. Lines are centred and still; a longer one would pause for 1.5 s, then scroll.

### Messages

| State | Header | Message (top / bottom line) |
|---|---|---|
| Boot (about 4 s) | — | Start-up animation, full screen: a Border Collie chases a butterfly (`BootAnimation.h`); the collie along the bottom, the butterfly up into the yellow band. START or a tank wash ends it; notices that arrive meanwhile are shown after "System ready" |
| Boot (2 s) | `REUSE WATER` (`REUSO AGUA`) | System ready / Version 3.16.0 |
| Idle | `READY` | Start washer / Press START |
| START pressed / held 2 s | `REUSE & SAVE` / `REUSE ONLY` | Release to start / Hold: reuse only — Release to start / Rinse not saved |
| START held 15 s | `START BUTTON` | Button stuck / Release START |
| Starting | `STARTING` | Getting ready... / Reuse and save (or Reuse only) |
| Step 1 | `WASH 1 OF 4` | Waiting to fill, Reusing water, Using tap water, Washing... / 52 min left; tank too low: Using tap water / Tank is low |
| Step 2 | `DRAIN 2 OF 4` | Soapy water / to the drain |
| Step 3 | `RINSE 3 OF 4` | Using tap water, Rinsing... / 31 min left |
| Steps 1-3, no flow for too long | (step) | No water flow / Check washer |
| Step 4 | `SAVE 4 OF 4` | Saving water, Low flow, Tank full / Ends in 18:42 |
| Step 4, Reuse only | `DRAIN 4 OF 4` | Not saving / Ends in 18:42 |
| After a full cycle | `DONE` | Reused 26 L / Saved 30 L (or Cycle complete) |
| After Stop | `STOPPED` | Cycle cancelled / Everything off |
| Power back during a cycle | `INTERRUPTED` | Check washer / Resume in app (or Start again) |
| Tank wash | `TANK WASH` / `TANK CLEANED` / `WASH STOPPED` | Rinsing the tank / 9:42 left — Tank full / Valve closed — Tank not full / Stopped early — Check the tank / Call installer |
| Wi-Fi, updates | `ReuseWater-Setup` / IP / `UPDATING` / `UPDATED` / `NOT UPDATED` | Wi-Fi setup / Key gw-… — Wi-Fi connected / App: this IP — Do not unplug / Please wait — Restarting / Please wait — Try again |

The trailing spaces that were used as padding in the old messages have been removed; spacing is now handled by the layout.

### How it works

State logic only sets the text; one function does all the drawing.

```cpp
displaySetStatus("2/4 DRAIN", "Draining soapy water");          // normal status
displayShowNotice("STOPPED", "Cycle stopped", NOTICE_DURATION);  // temporary message
displayClearNotice();                                            // remove it early
displayUpdate();                                                 // called every loop()
```

- `displayUpdate()` runs on every `loop()` pass and draws at most one frame every `DISPLAY_FRAME_MS`. Before, the scroll could only move when a state's 250 ms timer fired, which is why it jumped 30 px at a time.
- A frame is only sent over I2C when something visible changed (text, tank level, wash valve) or while a long message is scrolling. Static screens cost no bus time.
- A notice overrides the status for its duration, so "Cycle stopped" and "Cycle complete" are no longer overwritten by "Press START" a quarter of a second later. Pressing Start clears the notice immediately.
- Text wrapping is turned off, so long messages no longer spill onto a second line while scrolling.
- Messages are stored in fixed `char` buffers instead of `String`, which avoids heap fragmentation on a system that runs for long periods.
- The display no longer reads the buttons. `loop()` already calls `updateInputs()`, so the extra call inside the old `testscrolltext()` has been removed.

### Display settings

In `GreyWaterSystem.h`:

| Constant | Default | Meaning |
|---|---|---|
| `DISPLAY_FRAME_MS` | 40 | ms between frames while scrolling (25 fps) |
| `SCROLL_SPEED_PX` | 2 | px moved per frame (50 px/s) |
| `SCROLL_PAUSE_MS` | 1500 | ms a long message rests before scrolling |
| `SCROLL_GAP_PX` | 40 | px of blank space before the message repeats |
| `NOTICE_DURATION` | 4000 | ms "Cycle stopped" / "Cycle complete" stays on screen |

For faster scrolling, raise `SCROLL_SPEED_PX` to 3. Lowering `DISPLAY_FRAME_MS` below about 20 ms makes the I2C transfers take a large share of `loop()` time.

### Display fixes

- **"Cycle Complete!" at power-up:** at boot, `onEnter()` runs the Idle entry with Stop not pressed, which used to show "Cycle Complete!". The notice now only appears after a cycle has actually been started.
- **`testscrolltext()` replaced:** the function and the `SCROLL_STEP_DELAY` / `SCROLL_STEP_PX` constants were removed. If other code calls `testscrolltext()`, replace it with `displaySetStatus()`.
- **`delay(300)` in `setup()` removed:** the boot message is now a 2-second notice and does not block.

## Testing checklist

1. Power on: confirm the wash valve is closed.
2. Start a cycle with the tank low: Fill1 uses tap water and the wash valve must stay closed.
3. Start a cycle with water in the tank: once Fill1 switches to tank water, the wash valve should open immediately, close after 2 s, and reopen every 10 s.
4. Fill1 switching from tank water to tap water: the wash valve closes within 250 ms.
5. Fill2 (rinse) and Drain2: the wash valve must stay closed.
6. Press Stop during any state: the system returns to Idle and the wash valve closes within 250 ms.
7. Power on: the screen shows the Border Collie chasing a butterfly (about 4 s), then `REUSE WATER / System ready / Version 3.16.0` for 2 s, then `READY / Start washer / Press START`, with no "Cycle complete" message.
8. During each step, the header shows the right step (`1/4` to `4/4`) and long messages scroll smoothly without jumping.
9. During the tank-water fill, the tank litres fall and the arrow points down; in step 4, while saving, they rise and the arrow points up.
10. In Drain2, the countdown decreases every second.
11. Press Stop: `STOPPED / Cycle stopped` stays for 4 s, then `READY / Press START`.
