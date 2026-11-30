#ifndef GREYWATER_SETTINGS_H
#define GREYWATER_SETTINGS_H

#include <Arduino.h>

// Settings the user can change from the web dashboard. They are stored in
// flash (Preferences) and survive power cuts. The #defines in GreyWaterSystem.h
// are the factory defaults used on first boot and after a version change.
//
// Bump SETTINGS_VERSION / STATS_VERSION whenever a field is added, removed or
// reordered: stored data with a different version is ignored and replaced by
// defaults instead of being read into the wrong fields.
#define SETTINGS_VERSION 13  // 13: adds the pump start time (3.18.2); 12: the Large screen font of 3.14 (version 11) is removed; the old default alert server moves to the new one (versions 4 to 12 are migrated)

// Language of the screen, the app and the alerts (Settings: Idioma / Language).
// Spanish is 0 so that settings migrated from older versions start in Spanish.
#define LANG_ES 0
#define LANG_EN 1

// Font of the screen messages (Settings: Screen font), 3.6: 0 Hyperlegible
// (default), 1 Plain sans, 2 Terminal bold, 3 Schoolbook bold. The numbers of
// 3.4-3.5 named other fonts, so migrated settings start at 0.
// See GreyWaterDisplay.cpp and licenses/.
#define SCREEN_FONT_COUNT 4
#define STATS_VERSION    4   // 4: adds the last wash's mode (3.18); 3: typical step times (1-3 are migrated)
#define LAST_MODE_UNKNOWN 0xFF   // WaterStats::lastMode for a wash recorded before 3.18

struct Settings {
  uint16_t version;
  uint32_t washPeriodMs;      // tank-wash valve opens every ... ms (tank-water fill)
  uint32_t washOpenMs;        // ... and stays open this long
  uint32_t drain2DurationMs;  // length of step 4 before returning to Idle
  uint32_t edgeDetectMs;      // flow must last this long to count as "flow seen"
  uint32_t stepAlertMs;       // alert when step 1-3 runs longer than this
  uint16_t tankMaxAgeHours;   // alert when tank water is older than this
  uint32_t manualWashMs;      // safety time limit for the dashboard "Wash tank" button
  float    flowOnLpm;         // flow counts above this (L/min); stopped below it for 2 s
  bool     allowRemoteStart;  // show the start buttons (Reuse and save, Reuse only) on the dashboard
  char     ntfyServer[64];    // e.g. https://ntfy.hostux.net
  char     ntfyTopic[64];     // empty = alerts off
  char     timeZone[48];      // POSIX TZ string, e.g. "<-05>5" for UTC-5
  char     webPassword[33];   // dashboard password (user name: admin)
  char     otaPassword[33];   // password for wireless firmware updates
  // ── added in SETTINGS_VERSION 5; must stay last so version 4 data migrates ──
  float    minFillLitres;     // a fill must take this much before a drain can end the step
  // ── added in SETTINGS_VERSION 6; must stay last so version 5 data migrates ──
  uint8_t  buzzerOn;          // 1 = sound the buzzer on BUZZER_PIN at cycle end and on alarms
  // ── added in SETTINGS_VERSION 7; must stay last so version 6 data migrates ──
  uint8_t  language;          // LANG_ES or LANG_EN
  // ── added in SETTINGS_VERSION 8 ──
  uint8_t  screenFont;        // 0 .. SCREEN_FONT_COUNT-1 (sits in what was padding)
  float    saveMinLpm;        // step 4 saves to the tank only while the drain flow is above this (L/min)
  // ── added in SETTINGS_VERSION 9; must stay last so version 8 data migrates ──
  char     viewerPassword[33]; // dashboard user "viewer" (Overview and Water use, with the Overview controls); empty = off
  // ── added in SETTINGS_VERSION 13 (3.18.2); must stay last so versions 9-12 migrate ──
  uint32_t pumpStartMs;       // the tank pump has this long after starting to get water to the tap sensor
};

extern Settings   cfg;

// Text in the language chosen in Settings: TR("Ready", "Listo").
// Screen texts must be plain ASCII (the screen font has no accents);
// texts for the app and alerts may use UTF-8.
inline const char* TR(const char* en, const char* es) { return cfg.language == LANG_EN ? en : es; }
// The same, for text shown on the OLED: plain ASCII, headers up to 16 characters,
// messages up to 128 px in every screen font (one fixed size each). tools/check_screen_text.py checks every TRS().
inline const char* TRS(const char* en, const char* es) { return TR(en, es); }

struct WaterStats {
  uint16_t version;
  float    totalTapL;         // tap water used for fills, all time
  float    totalReusedL;      // tank water reused instead of tap water, all time
  float    totalSavedL;       // rinse water saved into the tank, all time
  uint32_t totalCycles;       // completed cycles, all time
  uint32_t monthKey;          // YYYYMM of the month below (0 = clock not set yet)
  float    monthTapL;
  float    monthReusedL;
  float    monthSavedL;
  uint32_t monthCycles;
  uint32_t tankSinceEpoch;    // when the tank last went from empty to holding water
  // ── added in STATS_VERSION 2 (fields above keep their v1 layout) ──
  uint32_t prevMonthKey;      // YYYYMM of the month before monthKey that had data (0 = none)
  float    prevMonthTapL;
  float    prevMonthReusedL;
  float    prevMonthSavedL;
  uint32_t prevMonthCycles;
  uint32_t lastEndEpoch;      // when the last wash ended (0 = clock was not set)
  uint32_t lastDurationS;     // how long it took, Start to end
  float    lastTapL;
  float    lastReusedL;
  float    lastSavedL;
  uint8_t  lastCompleted;     // 1 = finished normally, 0 = stopped
  uint8_t  lastValid;         // 1 once a wash has been recorded
  // ── added in STATS_VERSION 3; must stay last so version 2 data migrates ──
  uint32_t stepAvgS[3];       // typical duration of steps 1-3 (seconds, running average)
  uint16_t stepSamples[3];    // how many completed steps the average is based on
  // ── added in STATS_VERSION 4 (3.18): fits in the end padding, the size is unchanged ──
  uint8_t  lastMode;          // CycleMode of the last wash (0 save, 1 reuse only, 2 reuse all), LAST_MODE_UNKNOWN before 3.18
};

extern WaterStats stats;

void     settingsBegin();                // load settings and stats (defaults if none)
void     settingsDefaults(Settings& s);  // factory values
void     settingsSanitize(Settings& s);  // clamp to safe ranges
bool     settingsSave();
bool     statsRollMonth();               // start a new month if the calendar month changed; true if it did
void     statsSave();                    // writes the history and its backup copy
bool     tankVolumeLoad(float& litres);  // the last saved tank estimate (3.13); false if none
void     tankVolumeSave(float litres);

// Water history protection (2.8). The history is stored twice in flash
// ("stats" and "stats_bak"); a record that cannot be read is kept aside
// ("stats_keep") instead of being overwritten. The app also keeps a copy on
// each phone and can restore it with statsRestore() after a full flash erase.
enum HistorySource { historyEmpty, historyFlash, historyBackup, historyMigrated, historyRestored, historyUnreadable };
extern HistorySource historySource;
const char* historySourceName();          // short text for the Service tab
bool     statsHasData(const WaterStats& s);
bool     statsValid(const WaterStats& s);   // plausible values (used before a restore)
bool     statsRestore(const WaterStats& in); // validates, keeps the current tank age, saves

// Cycle-in-progress snapshot (2.9 marker, 3.10 snapshot). Written to flash when
// a cycle starts, at each step and when the machine has filled in step 1 or 3;
// removed when the cycle ends. If it is still there at power-up, the cycle was
// cut short by a power cut, a crash or a watchdog restart, and the app can
// resume it (see resumeAvailable() in GreyWaterSystem.h).
// Bump CYCLE_SNAP_VERSION when a field changes: other versions are reported as
// interrupted but cannot be resumed.
#define CYCLE_SNAP_VERSION 2   // 2 (3.18): byte 2 is the cycle mode; version 1 kept noSave 0/1 there, the same values
struct CycleSnapshot {
  uint8_t  version;     // CYCLE_SNAP_VERSION
  uint8_t  state;       // StateID of the step that was running
  uint8_t  mode;        // CycleMode: 0 Reuse and save, 1 Reuse only, 2 Reuse all (3.18; version 1: noSave 0/1)
  uint8_t  filled;      // 1 = the machine had already filled in this step (step 1 or 3)
  uint32_t epoch;       // when this was written (0 = clock not set)
  uint32_t cycleS;      // seconds the cycle had run (since Start) when this was written
  float    tapL, reusedL, savedL;   // this cycle's water so far
};
// What cycleSnapLoad() found in flash.
enum CycleSnapFound { snapNone, snapStepOnly, snapFull };
void     cycleSnapSave(const CycleSnapshot& s);
void     cycleMarkEnd();                 // removes the snapshot
// snapFull: s is complete. snapStepOnly: a marker from firmware 3.9 or older, or
// another snapshot version: only s.state and s.epoch are set (0 if unknown).
CycleSnapFound cycleSnapLoad(CycleSnapshot& s);
// Key that signs the "remember this device" cookies (3.11, AuthToken.h). Kept
// in flash ("authkey"); a new key signs every device out.
bool     authKeyLoad(uint8_t key[32]);      // false if none is stored yet
void     authKeySave(const uint8_t key[32]);
bool     timeIsValid();                  // true once NTP has set the clock
uint32_t currentMonthKey();              // YYYYMM, or 0 if the clock is not set

#endif
