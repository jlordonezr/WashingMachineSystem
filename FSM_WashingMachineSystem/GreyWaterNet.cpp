#include "GreyWaterNet.h"
#include "GreyWaterSystem.h"
#include "GreyWaterSettings.h"
#include "DashboardPage.h"
#include "Ntfy.h"
#include "AuthToken.h"

#include <WiFi.h>
#include <WiFiManager.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <esp_random.h>
#include "HttpConnPool.h"

// The web server, with a waiting room for connections that have not sent their
// request yet (3.16, see HttpConnPool.h). The stock WebServer waited up to 5 s
// on such a connection with every other request queued behind it, which made
// the app time out during a wash. Here a connection is handed to the stock
// code only once its request has arrived, so it never waits on a silent one.
#define WEB_PARK_SLOTS 4      // = the listen backlog of the server socket
class GwWebServer : public WebServer {
public:
  explicit GwWebServer(int port) : WebServer(port) {}
  void handleClient() override {
    if (_currentStatus != HC_NONE) { WebServer::handleClient(); return; }   // never the case: requests are answered in one call
    uint32_t now = millis();
    for (uint8_t i = 0; i < WEB_PARK_SLOTS; ++i) {   // take every connection the network stack has waiting
      NetworkClient c = _server.accept();          // non-blocking
      if (!c) break;
      parked.add(c, now);
    }
    NetworkClient c;
    if (!parked.takeReady(c, now, HTTP_MAX_DATA_WAIT)) {
      if (_nullDelay) delay(1);                    // as the stock handleClient() does when idle
      return;
    }
    _currentClient = c;
    _currentStatus = HC_WAIT_READ;
    _statusChange  = now;
    WebServer::handleClient();                     // reads the request, answers, closes the connection
  }
  uint8_t  parkedCount() const { return parked.count(); }
  uint32_t idleDropped() const { return parked.dropped(); }
private:
  HttpConnPool<NetworkClient, WEB_PARK_SLOTS> parked;
};

static WiFiManager wm;
static GwWebServer server(80);
static void blockSetupPages();        // see netStartConfigPortal()

static bool servicesStarted = false;   // mDNS, OTA, NTP and web server are running
static bool portalActive    = false;   // Wi-Fi setup page is open
static unsigned long lastRetry = 0;

// ── Phone alerts (ntfy) ────────────────────────────────────────────────────
// Sending an HTTPS request takes about a second, far too long for loop().
// notify() copies the alert into a queue and a separate FreeRTOS task on core 0
// (the Wi-Fi core) sends it, so the wash cycle never waits for the network.
// Alerts are published as JSON to the server's root URL (ntfy "publish as
// JSON", from 3.1). JSON carries UTF-8, so Spanish titles with accents arrive
// intact; HTTP headers (used up to 3.0) only carry plain ASCII. The message
// itself is built in Ntfy.h, which the PC tests check.
//
// From 3.3 an alert that gets no answer, a timeout, "too many requests", a
// server error or no Wi-Fi is kept and tried again, at growing intervals
// (5 s, 10 s, 20 s ... at most every 5 min), for up to ALERT_RETRY_WINDOW_S
// (30 min), so an outage of the alert server or the router does not lose it.
// Each waiting alert has its own schedule, so new alerts are not held up
// behind it. The test alert gives up after ALERT_TEST_WINDOW_S, so the app
// gets an answer while the person is still looking.
struct NotifyItem {
  char    url[72];       // server root, e.g. https://ntfy.sh/
  char    topic[64];
  char    title[80];
  char    body[360];
  char    tags[32];
  uint8_t priority;
  bool    test;          // the Settings "Send test alert" button
};

// "Reuse Water: tank full" -> "tank full", for the event log.
static const char* shortTitle(const char* t) {
  static const char EN[] = "Reuse Water: ", ES[] = "Reúso de Agua: ";
  if (strncmp(t, EN, sizeof(EN) - 1) == 0) return t + sizeof(EN) - 1;
  if (strncmp(t, ES, sizeof(ES) - 1) == 0) return t + sizeof(ES) - 1;
  return t;
}

static QueueHandle_t notifyQueue = nullptr;

// Delivery results travel back to loop() through a second queue, because the
// event log is only ever written from loop() (it has no lock). A result that
// is not final ("failed, will try again") is only logged.
struct NotifyResult { char title[80]; int code; uint8_t attempts; bool final; };   // code: HTTP status, or <0 = not sent
static QueueHandle_t resultQueue = nullptr;
static uint32_t alertSeq = 0;      // final results received so far (the app watches it change)
static int      alertLastCode = 0;
static bool     alertLastOk = false;

static void reportResult(const NotifyItem& item, int code, uint8_t attempts, bool final = true) {
  if (!resultQueue) return;
  NotifyResult r;
  strlcpy(r.title, item.title, sizeof(r.title));
  r.code = code;
  r.attempts = attempts;
  r.final = final;
  xQueueSend(resultQueue, &r, 0);
}

// One HTTP POST. Returns the HTTP status, or a negative code (HTTPClient's own
// errors, NTFY_BAD_URL).
static int postAlert(const NotifyItem& item) {
  static char json[1300];          // this task only
  char click[40];                  // tapping the alert opens the app
  snprintf(click, sizeof(click), "http://%s/", WiFi.localIP().toString().c_str());
  if (!ntfyBuildJson(json, sizeof(json), item.topic, item.title, item.body, item.priority, item.tags, click))
    return NTFY_BAD_URL;

  WiFiClientSecure secureClient;
  WiFiClient       plainClient;
  HTTPClient       http;
  bool ok;
  if (strncmp(item.url, "https://", 8) == 0) {
    secureClient.setInsecure();                          // no certificate check: alerts carry no secrets
    secureClient.setHandshakeTimeout(ALERT_TIMEOUT_MS / 1000);   // default is 120 s
    ok = http.begin(secureClient, item.url);
  } else {
    ok = http.begin(plainClient, item.url);
  }
  if (!ok) return NTFY_BAD_URL;
  http.setConnectTimeout(ALERT_TIMEOUT_MS);
  http.setTimeout(ALERT_TIMEOUT_MS);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST((uint8_t*)json, strlen(json));
  http.end();
  return code;
}

// Alerts waiting for their next try (this task only).
struct PendingAlert {
  NotifyItem    item;
  unsigned long firstMs, nextMs;
  int           lastCode;
  uint8_t       attempts;
  bool          used;
};
static PendingAlert pendingAlerts[ALERT_PENDING];

static void notifyTask(void*) {
  NotifyItem item;
  for (;;) {
    // Sleep until a new alert arrives or the next try is due.
    unsigned long now = millis();
    TickType_t wait = portMAX_DELAY;
    for (PendingAlert& p : pendingAlerts) {
      if (!p.used) continue;
      unsigned long due = (long)(p.nextMs - now) > 0 ? p.nextMs - now : 0;
      if (pdMS_TO_TICKS(due) < wait) wait = pdMS_TO_TICKS(due);
    }
    if (xQueueReceive(notifyQueue, &item, wait) == pdTRUE) {
      PendingAlert* slot = nullptr;
      for (PendingAlert& p : pendingAlerts) if (!p.used) { slot = &p; break; }
      if (!slot) {                                 // all slots waiting: give up on the oldest
        slot = &pendingAlerts[0];
        for (PendingAlert& p : pendingAlerts) if ((long)(p.firstMs - slot->firstMs) < 0) slot = &p;
        reportResult(slot->item, slot->lastCode, slot->attempts);
      }
      slot->item = item;
      slot->firstMs = slot->nextMs = millis();
      slot->lastCode = NTFY_NO_WIFI;
      slot->attempts = 0;
      slot->used = true;
    }

    // Try every alert that is due.
    for (PendingAlert& p : pendingAlerts) {
      if (!p.used || (long)(millis() - p.nextMs) < 0) continue;
      int code = NTFY_NO_WIFI;
      if (WiFi.status() == WL_CONNECTED) {
        code = postAlert(p.item);
        p.attempts++;
        DEBUG_PRINT("Alert sent, HTTP status: ");
        DEBUG_PRINT(code);
      }
      p.lastCode = code;
      unsigned long windowMs = (p.item.test ? ALERT_TEST_WINDOW_S : ALERT_RETRY_WINDOW_S) * 1000UL;
      if (ntfyKeepTrying(code, millis() - p.firstMs, windowMs)) {
        if (p.attempts == 1 && !p.item.test) reportResult(p.item, code, p.attempts, false);   // logged once: "will try again"
        p.nextMs = millis() + ntfyRetryDelayMs(p.attempts, ALERT_RETRY_MS, ALERT_RETRY_MAX_MS);
      } else {
        reportResult(p.item, code, p.attempts);                     // 200 = delivered
        p.used = false;
      }
    }
  }
}

static void queueAlert(const char* title, const char* body, uint8_t priority, const char* tags, bool test) {
  logEvent("Alert: %s", shortTitle(title));
  if (notifyQueue == nullptr || cfg.ntfyTopic[0] == '\0') return;

  NotifyItem item;
  memset(&item, 0, sizeof(item));
  strlcpy(item.url, cfg.ntfyServer[0] ? cfg.ntfyServer : DEFAULT_NTFY_SERVER, sizeof(item.url));
  ntfyNormalizeServer(item.url, cfg.ntfyTopic);   // also fixes settings saved before 3.3
  strlcat(item.url, "/", sizeof(item.url));       // JSON is posted to the server root
  strlcpy(item.topic, cfg.ntfyTopic, sizeof(item.topic));
  strlcpy(item.title, title, sizeof(item.title));
  strlcpy(item.body,  body,  sizeof(item.body));
  strlcpy(item.tags,  tags ? tags : "", sizeof(item.tags));
  item.priority = (priority < 1) ? 1 : (priority > 5 ? 5 : priority);
  item.test = test;

  if (xQueueSend(notifyQueue, &item, 0) != pdTRUE) {   // never block; drop the alert if the queue is full
    logEvent("Alert not sent: queue full");
  }
}

void notify(const char* title, const char* body, uint8_t priority, const char* tags) {
  queueAlert(title, body, priority, tags, false);
}

// Called from netLoop(): logs what happened to each alert.
static void drainAlertResults() {
  NotifyResult r;
  while (resultQueue && xQueueReceive(resultQueue, &r, 0) == pdTRUE) {
    const char* t = shortTitle(r.title);
    bool ok = (r.code >= 200 && r.code < 300);
    if (!r.final) {
      if (r.code == NTFY_NO_WIFI) logEvent("Alert waiting for Wi-Fi (up to %u min): %s", (unsigned)(ALERT_RETRY_WINDOW_S / 60), t);
      else logEvent("Alert failed (code %d), trying again for up to %u min: %s", r.code, (unsigned)(ALERT_RETRY_WINDOW_S / 60), t);
      continue;
    }
    alertSeq++; alertLastCode = r.code; alertLastOk = ok;
    if (ok && r.attempts > 1)          logEvent("Alert delivered (try %u): %s", (unsigned)r.attempts, t);
    else if (ok)                       logEvent("Alert delivered: %s", t);
    else if (r.code == NTFY_NO_WIFI)   logEvent("Alert not sent (no Wi-Fi): %s", t);
    else if (r.code == NTFY_BAD_URL)   logEvent("Alert not sent (bad server address): %s", t);
    else                               logEvent("Alert failed (code %d, %u tries): %s", r.code, (unsigned)r.attempts, t);
  }
}

// ── JSON helpers ───────────────────────────────────────────────────────────
// jsonEscape() is in Ntfy.h: it keeps settings text such as a time zone with
// quotes from breaking the response.
static const char* levelName(WaterLevel l) {
  return l == high ? "high" : (l == medium ? "medium" : "low");
}

static void sendJson(int code, const char* json) {
  server.sendHeader("Cache-Control", "no-store");
  // send_P with a length writes straight from the buffer; send(const char*)
  // copied the 2.4 KB status into a new String on every poll (3.16).
  server.send_P(code, "application/json", json, strlen(json));
}

static void sendError(int code, const char* message) {
  char esc[160], buf[200];
  jsonEscape(esc, sizeof(esc), message);
  snprintf(buf, sizeof(buf), "{\"error\":\"%s\"}", esc);
  sendJson(code, buf);
}

// ── Access control ─────────────────────────────────────────────────────────
// Signing in (3.11): the app shows its own sign-in form (user name, password,
// "Remember this device"). POST /api/login checks them and sets the cookie
// gwsid, a token signed with a key kept in flash (AuthToken.h). With Remember
// it lasts 400 days and is renewed every time the app is opened, so a device
// is asked only once; without it, until the browser closes. Changing a
// password signs out the devices that used it (not the one that changed it);
// "Sign out other devices" makes a new key. HTTP Basic is still accepted for
// tools, but the controller no longer asks the browser for it, so the
// browser's own password box never appears. The page itself (GET /) is
// public: it holds no data, every /api/ request needs the sign-in.
// Two users:
//  - "admin" (password webPassword): everything.
//  - "viewer" (password viewerPassword, off while empty): the Overview and
//    Water use tabs only. It can read the status and the water history and,
//    from 3.15, use the Overview controls: start, stop, tank wash, resume or
//    dismiss an interrupted cycle (authRoleAllows() in AuthToken.h). The
//    controller refuses everything else from it (settings, event log, history
//    restore, test alert, restart), so the limit does not depend on the page.
// Actions also need the X-GW header, which a form on another website cannot
// send, so a malicious page cannot press Stop or change settings using the
// password the browser remembers.
// After 5 wrong passwords within a minute from one device (IP address), that
// device is refused for a minute. Other devices are not affected, so nobody on
// the network can lock the owner out (2.9 locked everyone out).
enum WebRole { roleNone, roleViewer, roleAdmin };
static WebRole currentRole = roleNone;   // who sent the request being handled
static bool currentRemember = true;       // ... signed in with "Remember this device" (or by HTTP Basic)

#define AUTH_COOKIE_MAX_AGE 34560000UL    // 400 days, the longest browsers keep a cookie
static uint8_t authKey[AUTH_KEY_LEN];
static bool    authKeyReady = false;

// The key is made at the first sign-in, when Wi-Fi is on: the chip's random
// number generator is then truly random.
static void ensureAuthKey() {
  if (authKeyReady) return;
  if (!authKeyLoad(authKey)) { esp_fill_random(authKey, sizeof(authKey)); authKeySave(authKey); }
  authKeyReady = true;
}

static void sendSessionCookie(const char* token, bool remember) {
  char c[AUTH_TOKEN_LEN + 80];
  snprintf(c, sizeof(c), "%s=%s; Path=/; HttpOnly; SameSite=Strict%s", AUTH_COOKIE, token,
           remember ? "; Max-Age=34560000" : "");
  server.sendHeader("Set-Cookie", c);
}

static void issueSession(char role, bool remember) {
  ensureAuthKey();
  uint8_t nonce[AUTH_NONCE_LEN];
  esp_fill_random(nonce, sizeof(nonce));
  char tok[AUTH_TOKEN_LEN + 1];
  authMakeToken(authKey, role, remember, nonce, role == 'a' ? cfg.webPassword : cfg.viewerPassword, tok);
  sendSessionCookie(tok, remember);
}

// The role of a valid gwsid cookie in this request ('a', 'v' or 0).
static char cookieRole(char* token, bool* remember) {
  if (!authKeyReady) return 0;
  String header = server.header("Cookie");
  if (!authCookieValue(header.c_str(), token)) return 0;
  return authCheckToken(authKey, token, cfg.webPassword, cfg.viewerPassword, remember);
}

// The device sending this request, as a number. IPv4 as is; an IPv6 address
// (phones may connect over IPv6 from 3.16) is folded into 32 bits, because
// IPAddress turns every IPv6 address into 0, which would make all those
// devices share one wrong-password count.
static uint32_t clientKey() {
  IPAddress ip = server.client().remoteIP();
  if (ip.type() == IPv4) return (uint32_t)ip;
  uint32_t h = 2166136261u;                       // FNV-1a
  for (int i = 0; i < 16; ++i) h = (h ^ ip[i]) * 16777619u;
  return h | 1u;                                  // never 0 (an empty slot)
}

struct AuthSlot { uint32_t ip; uint8_t fails; bool locked; unsigned long windowStart, lockStart, lastSeen; };
static AuthSlot authSlots[AUTH_SLOTS];

static AuthSlot& authSlotFor(uint32_t ip) {
  AuthSlot* oldest = &authSlots[0];
  for (AuthSlot& a : authSlots) {
    if (a.ip == ip) return a;
    if (a.lastSeen < oldest->lastSeen) oldest = &a;
  }
  memset(oldest, 0, sizeof(*oldest));   // reuse the least recently seen slot
  oldest->ip = ip;
  return *oldest;
}

// Counts a wrong password from this device; true if it is now locked.
static bool countWrongPassword(AuthSlot& a) {
  if (millis() - a.windowStart > 60000UL) { a.windowStart = millis(); a.fails = 0; }
  if (++a.fails < 5) return false;
  a.locked = true; a.lockStart = millis(); a.fails = 0;
  logEvent("Device %s locked for 1 minute: 5 wrong passwords", server.client().remoteIP().toString().c_str());
  return true;
}

// Any signed-in user (admin or viewer). Use for pages the viewer may see.
static bool authorized() {
  currentRole = roleNone;
  currentRemember = true;
  char tok[AUTH_TOKEN_LEN + 1];
  char r = cookieRole(tok, &currentRemember);
  if (r) { currentRole = r == 'a' ? roleAdmin : roleViewer; return true; }
  currentRemember = true;
  uint32_t ip = clientKey();
  AuthSlot& a = authSlotFor(ip);
  a.lastSeen = millis();
  if (a.locked && millis() - a.lockStart < 60000UL) {
    sendError(429, "Too many wrong passwords from this device. Wait one minute and try again.");
    return false;
  }
  a.locked = false;
  if (server.authenticate(WEB_USER, cfg.webPassword)) { a.fails = 0; currentRole = roleAdmin; return true; }
  if (cfg.viewerPassword[0] && server.authenticate(WEB_VIEWER_USER, cfg.viewerPassword)) {
    a.fails = 0; currentRole = roleViewer; return true;
  }
  if (server.hasHeader("Authorization") && countWrongPassword(a)) {   // a password was given, and it was wrong
    sendError(429, "Too many wrong passwords from this device. Wait one minute and try again.");
    return false;
  }
  sendError(401, "Sign in to continue.");   // no WWW-Authenticate: the app shows its own sign-in form
  return false;
}


// Signed in, and the role may do this. overviewAction: one of the Overview
// controls, which the viewer may use too (3.15); otherwise admin only.
static bool roleAllowed(bool overviewAction) {
  if (!authorized()) return false;
  if (!authRoleAllows(currentRole == roleAdmin ? 'a' : 'v', overviewAction)) {
    sendError(403, "The viewer user cannot do this. Sign in as admin.");
    return false;
  }
  return true;
}

// Admin only: settings, the event log, history restore.
static bool adminOnly() { return roleAllowed(false); }

// An action (POST). They also need the X-GW header, see above.
static bool actionAllowed(bool overviewAction = false) {
  if (!roleAllowed(overviewAction)) return false;
  if (server.header("X-GW") != "1") { sendError(403, "Request blocked: use the dashboard page."); return false; }
  return true;
}

// ── Web handlers ───────────────────────────────────────────────────────────
static void handleRoot() {
  // Public (3.11): the page holds no data, and shows the sign-in form until
  // /api/status answers. A remembered device gets its cookie renewed here,
  // so it is never asked again while the app is opened at least once in 400 days.
  char tok[AUTH_TOKEN_LEN + 1];
  bool remember = false;
  if (cookieRole(tok, &remember) && remember) sendSessionCookie(tok, true);
  // Sent compressed (about 21 KB instead of 77 KB): every browser unpacks it.
  // Less data means less time inside handleClient(), which runs in loop().
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html; charset=utf-8", (const char*)DASHBOARD_HTML_GZ, DASHBOARD_HTML_GZ_LEN);
}

static void handleStatus() {
  if (!authorized()) return;
  SystemStatus s;
  getSystemStatus(s);
  int intrStep; uint32_t intrEpoch;
  bool intrActive = interruptedInfo(intrStep, intrEpoch);

  char timeStr[20] = "";
  if (timeIsValid()) {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M", &t);
  }
  char title[48], message[80];
  jsonEscape(title,   sizeof(title),   s.title);
  jsonEscape(message, sizeof(message), s.message);

  char buf[2900];
  snprintf(buf, sizeof(buf),
    "{\"fw\":\"%s\",\"state\":%d,\"stateName\":\"%s\",\"title\":\"%s\",\"message\":\"%s\","
    "\"tank\":\"%s\",\"tankL\":%.1f,\"tankTrend\":%d,\"wash\":%s,\"tapLpm\":%.2f,\"drainLpm\":%.2f,"
    "\"stepElapsedS\":%lu,\"drain2LeftS\":%lu,\"stuck\":%s,\"tankAgeH\":%.2f,\"tankMaxAgeH\":%u,"
    "\"allowRemoteStart\":%s,\"alerts\":%s,"
    "\"manualWash\":%s,\"manualWashLeftS\":%lu,\"manualWashMaxMin\":%lu,\"manualWashResult\":\"%s\","
    "\"cycle\":{\"tap\":%.2f,\"reused\":%.2f,\"saved\":%.2f,\"noSave\":%s,\"mode\":%u},"
    "\"month\":{\"key\":%lu,\"tap\":%.2f,\"reused\":%.2f,\"saved\":%.2f,\"cycles\":%lu},"
    "\"total\":{\"tap\":%.2f,\"reused\":%.2f,\"saved\":%.2f,\"cycles\":%lu},"
    "\"prevMonth\":{\"key\":%lu,\"tap\":%.2f,\"reused\":%.2f,\"saved\":%.2f,\"cycles\":%lu},"
    "\"last\":{\"valid\":%s,\"agoS\":%ld,\"durationS\":%lu,\"tap\":%.2f,\"reused\":%.2f,\"saved\":%.2f,\"completed\":%s,\"mode\":%d},"
    "\"history\":{\"source\":\"%s\",\"hasData\":%s},"
    "\"fill\":{\"litres\":%.1f,\"complete\":%s,\"minLitres\":%.1f},"
    "\"sensors\":{\"tapPulses\":%lu,\"drainPulses\":%lu,\"tapFlowing\":%s,\"drainFlowing\":%s,\"flowOnLpm\":%.1f},"
    "\"wifi\":{\"rssi\":%d,\"ip\":\"%s\"},\"time\":\"%s\",\"uptimeS\":%lu,"
    "\"outputs\":%u,\"typicalS\":[%lu,%lu,%lu],\"interrupted\":{\"active\":%s,\"step\":%d,\"epoch\":%lu,\"noSave\":%s,\"mode\":%u,\"resume\":%s,\"resumeLeftS\":%lu},"
    "\"boot\":\"%s\",\"updatesAllowed\":%s,\"defaultPasswords\":%s,"
    "\"lang\":\"%s\",\"tankFault\":%s,\"screen\":%s,\"loop\":{\"maxMs\":%lu,\"lastMinMaxMs\":%lu},"
    "\"heap\":{\"free\":%lu,\"min\":%lu},\"alert\":{\"seq\":%lu,\"ok\":%s,\"code\":%d},\"role\":\"%s\","
    "\"web\":{\"idleDropped\":%lu,\"waiting\":%u}}",
    FIRMWARE_VERSION, s.state, s.stateName, title, message,
    levelName(s.tankLevel), s.tankL, (int)s.tankTrend, s.washValveOpen ? "true" : "false", s.tapLpm, s.drainLpm,
    (unsigned long)s.stepElapsedS, (unsigned long)s.drain2LeftS, s.stuck ? "true" : "false",
    s.tankAgeH, (unsigned)cfg.tankMaxAgeHours,
    cfg.allowRemoteStart ? "true" : "false", cfg.ntfyTopic[0] ? "true" : "false",
    s.manualWash ? "true" : "false", (unsigned long)s.manualWashLeftS,
    (unsigned long)(cfg.manualWashMs / 60000UL), s.manualWashResult,
    s.cycleTapL, s.cycleReusedL, s.cycleSavedL, s.noSave ? "true" : "false", (unsigned)s.mode,
    (unsigned long)stats.monthKey, stats.monthTapL, stats.monthReusedL, stats.monthSavedL,
    (unsigned long)stats.monthCycles,
    stats.totalTapL, stats.totalReusedL, stats.totalSavedL, (unsigned long)stats.totalCycles,
    (unsigned long)stats.prevMonthKey, stats.prevMonthTapL, stats.prevMonthReusedL, stats.prevMonthSavedL,
    (unsigned long)stats.prevMonthCycles,
    stats.lastValid ? "true" : "false", (long)s.lastAgoS, (unsigned long)stats.lastDurationS,
    stats.lastTapL, stats.lastReusedL, stats.lastSavedL, stats.lastCompleted ? "true" : "false",
    stats.lastMode == LAST_MODE_UNKNOWN ? -1 : (int)stats.lastMode,
    historySourceName(), statsHasData(stats) ? "true" : "false",
    s.stepFillL, s.fillComplete ? "true" : "false", cfg.minFillLitres,
    (unsigned long)s.tapPulses, (unsigned long)s.drainPulses, s.tapFlowing ? "true" : "false",
    s.drainFlowing ? "true" : "false", cfg.flowOnLpm,
    (int)WiFi.RSSI(), WiFi.localIP().toString().c_str(), timeStr, (unsigned long)(millis() / 1000UL),
    (unsigned)s.outputs,
    (unsigned long)(stats.stepSamples[0] ? stats.stepAvgS[0] : 0), (unsigned long)(stats.stepSamples[1] ? stats.stepAvgS[1] : 0),
    (unsigned long)(stats.stepSamples[2] ? stats.stepAvgS[2] : 0),
    intrActive ? "true" : "false", intrStep >= stFill1 ? intrStep - 1 : 0, (unsigned long)intrEpoch,
    interruptedNoSave() ? "true" : "false", (unsigned)interruptedMode(), resumeAvailable() ? "true" : "false", (unsigned long)resumeLeftS(),
    resetReasonTextLocal(), systemBusy() ? "false" : "true",
    (currentRole == roleAdmin &&    // only the admin can change them, so only the admin is asked
     (strcmp(cfg.webPassword, DEFAULT_WEB_PASSWORD) == 0 || strcmp(cfg.otaPassword, DEFAULT_OTA_PASSWORD) == 0)) ? "true" : "false",
    cfg.language == LANG_EN ? "en" : "es", s.tankFault ? "true" : "false", displayAvailable() ? "true" : "false",
    (unsigned long)loopMaxMs(), (unsigned long)loopMaxLastMinuteMs(),
    (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
    (unsigned long)alertSeq, alertLastOk ? "true" : "false", alertLastCode,
    currentRole == roleAdmin ? "admin" : "viewer",
    (unsigned long)server.idleDropped(), (unsigned)server.parkedCount());
  sendJson(200, buf);
}

static void buildSettingsJson(char* buf, size_t size) {
  char server_[140], topic[140], tz[100];
  jsonEscape(server_, sizeof(server_), cfg.ntfyServer);
  jsonEscape(topic,   sizeof(topic),   cfg.ntfyTopic);
  jsonEscape(tz,      sizeof(tz),      cfg.timeZone);
  snprintf(buf, size,
    "{\"language\":\"%s\",\"screenFont\":%u,\"screenFontCount\":%u,\"buzzerOn\":%s,\"minFillLitres\":%.1f,\"saveMinLpm\":%.1f,\"flowOnLpm\":%.1f,\"washPeriodS\":%.2f,\"washOpenS\":%.2f,\"drain2Min\":%lu,\"edgeS\":%.1f,\"pumpStartS\":%.1f,"
    "\"stepAlertMin\":%lu,\"tankMaxAgeH\":%u,\"manualWashMaxMin\":%lu,\"allowRemoteStart\":%s,"
    "\"ntfyServer\":\"%s\",\"ntfyTopic\":\"%s\",\"timeZone\":\"%s\",\"viewerOn\":%s}",
    cfg.language == LANG_EN ? "en" : "es", (unsigned)cfg.screenFont, (unsigned)SCREEN_FONT_COUNT, cfg.buzzerOn ? "true" : "false", cfg.minFillLitres, cfg.saveMinLpm, cfg.flowOnLpm, cfg.washPeriodMs / 1000.0f, cfg.washOpenMs / 1000.0f,
    (unsigned long)(cfg.drain2DurationMs / 60000UL), cfg.edgeDetectMs / 1000.0f, cfg.pumpStartMs / 1000.0f,
    (unsigned long)(cfg.stepAlertMs / 60000UL), (unsigned)cfg.tankMaxAgeHours,
    (unsigned long)(cfg.manualWashMs / 60000UL), cfg.allowRemoteStart ? "true" : "false", server_, topic, tz,
    cfg.viewerPassword[0] ? "true" : "false");
}

static void sendSettings() {
  char buf[900];
  buildSettingsJson(buf, sizeof(buf));
  sendJson(200, buf);
}

static void handleSettingsGet() {
  if (!adminOnly()) return;
  sendSettings();
}

// Reads a number in user units and returns it in ms. Values out of any sane
// range are clamped BEFORE the conversion (a float too large for uint32_t is
// undefined behaviour); settingsSanitize() then applies the real limits.
static uint32_t argMs(const char* name, float scale, uint32_t current) {
  if (!server.hasArg(name) || server.arg(name).length() == 0) return current;
  double v = server.arg(name).toDouble() * scale;
  if (!(v > 0)) return current;                       // also rejects NaN
  if (v > 4.0e9) v = 4.0e9;
  return (uint32_t)(v + 0.5);
}

static void handleSettingsPost() {
  if (!actionAllowed()) return;

  Settings next = cfg;
  next.washPeriodMs     = argMs("washPeriodS",  1000.0f,  cfg.washPeriodMs);
  next.washOpenMs       = argMs("washOpenS",    1000.0f,  cfg.washOpenMs);
  next.drain2DurationMs = argMs("drain2Min",    60000.0f, cfg.drain2DurationMs);
  next.edgeDetectMs     = argMs("edgeS",        1000.0f,  cfg.edgeDetectMs);
  next.stepAlertMs      = argMs("stepAlertMin", 60000.0f, cfg.stepAlertMs);
  next.manualWashMs     = argMs("manualWashMaxMin", 60000.0f, cfg.manualWashMs);
  if (server.hasArg("tankMaxAgeH") && server.arg("tankMaxAgeH").toInt() > 0) {
    long h = server.arg("tankMaxAgeH").toInt();
    next.tankMaxAgeHours = (uint16_t)(h > 65535 ? 65535 : h);
  }
  if (server.hasArg("minFillLitres") && server.arg("minFillLitres").toFloat() > 0)
    next.minFillLitres = server.arg("minFillLitres").toFloat();
  if (server.hasArg("saveMinLpm") && server.arg("saveMinLpm").length() > 0) {
    float v = server.arg("saveMinLpm").toFloat();
    if (!(v >= 0.5f && v <= 10.0f)) { sendError(400, "Minimum flow to save: use 0.5 to 10 L/min."); return; }
    next.saveMinLpm = v;
  }
  if (server.hasArg("pumpStartS") && server.arg("pumpStartS").length() > 0) {   // 3.18.2
    float v = server.arg("pumpStartS").toFloat();
    if (!(v >= 1.0f && v <= 10.0f)) { sendError(400, "Pump start time: use 1 to 10 s."); return; }
    next.pumpStartMs = (uint32_t)(v * 1000.0f + 0.5f);
  }
  if (server.hasArg("flowOnLpm") && server.arg("flowOnLpm").toFloat() > 0)
    next.flowOnLpm = server.arg("flowOnLpm").toFloat();
  if (server.hasArg("language")) next.language = (server.arg("language") == "en") ? LANG_EN : LANG_ES;
  if (server.hasArg("buzzerOn")) next.buzzerOn = (server.arg("buzzerOn") == "1") ? 1 : 0;
  if (server.hasArg("screenFont")) {
    long f = server.arg("screenFont").toInt();
    if (f < 0 || f >= SCREEN_FONT_COUNT || server.arg("screenFont").length() == 0) { sendError(400, "Choose one of the screen fonts."); return; }
    next.screenFont = (uint8_t)f;
  }
  if (server.hasArg("allowRemoteStart")) next.allowRemoteStart = (server.arg("allowRemoteStart") == "1");

  if (next.washOpenMs >= next.washPeriodMs) {
    sendError(400, "Keep the valve open for less time than the wash interval.");
    return;
  }

  if (server.hasArg("ntfyServer")) strlcpy(next.ntfyServer, server.arg("ntfyServer").c_str(), sizeof(next.ntfyServer));
  if (server.hasArg("ntfyTopic"))  strlcpy(next.ntfyTopic,  server.arg("ntfyTopic").c_str(),  sizeof(next.ntfyTopic));
  if (server.hasArg("timeZone"))   strlcpy(next.timeZone,   server.arg("timeZone").c_str(),   sizeof(next.timeZone));
  if (server.hasArg("ntfyTopic") && server.arg("ntfyTopic").length() >= sizeof(next.ntfyTopic)) {
    sendError(400, "The alert topic may use only letters, numbers, - and _ (up to 63).");
    return;
  }
  ntfyNormalizeServer(next.ntfyTopic, "");          // trims spaces around the topic
  ntfyNormalizeServer(next.ntfyServer, next.ntfyTopic);   // "https://ntfy.sh/my-topic/" -> "https://ntfy.sh"
  if (next.ntfyServer[0] == '\0') strlcpy(next.ntfyServer, DEFAULT_NTFY_SERVER, sizeof(next.ntfyServer));
  if (strncmp(next.ntfyServer, "http://", 7) != 0 && strncmp(next.ntfyServer, "https://", 8) != 0) {
    sendError(400, "The alert server must start with https:// or http://.");
    return;
  }
  if (next.ntfyTopic[0] && !ntfyTopicValid(next.ntfyTopic)) {
    sendError(400, "The alert topic may use only letters, numbers, - and _ (up to 63).");
    return;
  }

  const char* pwFields[3] = { "webPassword", "otaPassword", "viewerPassword" };
  char*       pwTargets[3] = { next.webPassword, next.otaPassword, next.viewerPassword };
  for (int i = 0; i < 3; ++i) {
    String pw = server.hasArg(pwFields[i]) ? server.arg(pwFields[i]) : String();
    if (pw.length() == 0) continue;               // empty = keep the current password
    if (pw.length() < 8 || pw.length() > 32) { sendError(400, "Passwords need 8 to 32 characters."); return; }
    if (pw == DEFAULT_WEB_PASSWORD) { sendError(400, "Choose a password other than the default one."); return; }
    strlcpy(pwTargets[i], pw.c_str(), 33);
  }

  // Viewer user: viewerOn=0 turns it off (forgets its password); on needs a password.
  if (server.hasArg("viewerOn") && server.arg("viewerOn") != "1") next.viewerPassword[0] = '\0';
  else if (server.arg("viewerOn") == "1" && next.viewerPassword[0] == '\0') {
    sendError(400, "Enter a password for the viewer user.");
    return;
  }
  if (next.viewerPassword[0] && strcmp(next.viewerPassword, next.webPassword) == 0) {
    sendError(400, "The viewer password must differ from the dashboard password.");
    return;
  }

  bool tzChanged  = strcmp(next.timeZone, cfg.timeZone) != 0;
  bool otaChanged = strcmp(next.otaPassword, cfg.otaPassword) != 0;
  bool webChanged = strcmp(next.webPassword, cfg.webPassword) != 0;
  bool viewerChanged = strcmp(next.viewerPassword, cfg.viewerPassword) != 0;
  cfg = next;
  if (!settingsSave()) { sendError(500, "Could not save the settings to flash."); return; }
  if (tzChanged && servicesStarted) configTzTime(cfg.timeZone, "pool.ntp.org", "time.google.com");
  if (otaChanged && servicesStarted) {            // 2.9 kept the old update password until a restart
    ArduinoOTA.setPassword(cfg.otaPassword);
    logEvent("Update password changed");
  }
  if (webChanged) {
    logEvent("App password changed");
    issueSession('a', currentRemember);   // this device stays signed in; the others sign in again
  }
  if (viewerChanged) logEvent(next.viewerPassword[0] ? "Viewer user password set" : "Viewer user turned off");
  sendSettings();
}

// ── Water history: export and restore ──────────────────────────────────────
static void handleHistoryGet() {
  if (!authorized()) return;
  char buf[1900];
  int n = snprintf(buf, sizeof(buf),
    "{\"format\":\"greywater-history\",\"version\":%u,\"fw\":\"%s\","
    "\"totalTap\":%.2f,\"totalReused\":%.2f,\"totalSaved\":%.2f,\"totalCycles\":%lu,"
    "\"monthKey\":%lu,\"monthTap\":%.2f,\"monthReused\":%.2f,\"monthSaved\":%.2f,\"monthCycles\":%lu,"
    "\"prevMonthKey\":%lu,\"prevMonthTap\":%.2f,\"prevMonthReused\":%.2f,\"prevMonthSaved\":%.2f,\"prevMonthCycles\":%lu,"
    "\"lastEndEpoch\":%lu,\"lastDurationS\":%lu,\"lastTap\":%.2f,\"lastReused\":%.2f,\"lastSaved\":%.2f,"
    "\"lastCompleted\":%u,\"lastValid\":%u,\"lastMode\":%d,\"stepAvgS\":[%lu,%lu,%lu],\"stepSamples\":[%u,%u,%u],\"settings\":",
    (unsigned)STATS_VERSION, FIRMWARE_VERSION,
    stats.totalTapL, stats.totalReusedL, stats.totalSavedL, (unsigned long)stats.totalCycles,
    (unsigned long)stats.monthKey, stats.monthTapL, stats.monthReusedL, stats.monthSavedL, (unsigned long)stats.monthCycles,
    (unsigned long)stats.prevMonthKey, stats.prevMonthTapL, stats.prevMonthReusedL, stats.prevMonthSavedL,
    (unsigned long)stats.prevMonthCycles,
    (unsigned long)stats.lastEndEpoch, (unsigned long)stats.lastDurationS, stats.lastTapL, stats.lastReusedL,
    stats.lastSavedL, (unsigned)stats.lastCompleted, (unsigned)stats.lastValid,
    stats.lastMode == LAST_MODE_UNKNOWN ? -1 : (int)stats.lastMode,
    (unsigned long)stats.stepAvgS[0], (unsigned long)stats.stepAvgS[1], (unsigned long)stats.stepAvgS[2],
    (unsigned)stats.stepSamples[0], (unsigned)stats.stepSamples[1], (unsigned)stats.stepSamples[2]);
  if (currentRole == roleAdmin && n > 0 && n < (int)sizeof(buf) - 900) {
    buildSettingsJson(buf + n, sizeof(buf) - n - 2);   // settings travel with the history (no passwords)
    strlcat(buf, "}", sizeof(buf));
  } else if (n > 0 && n < (int)sizeof(buf) - 8) {
    strlcat(buf, "null}", sizeof(buf));                // the viewer gets no settings (alert topic)
  }
  sendJson(200, buf);
}

static float    argF(const char* n) { return server.hasArg(n) ? server.arg(n).toFloat() : 0.0f; }
static uint32_t argU(const char* n) { return server.hasArg(n) ? (uint32_t)strtoul(server.arg(n).c_str(), nullptr, 10) : 0; }

// Restores a history the app saved (from the phone's copy or a downloaded file).
// Refused if the controller already has history, unless force=1 (the app asks
// the user to confirm first).
static void handleHistoryRestore() {
  if (!actionAllowed()) return;
  if (statsHasData(stats) && server.arg("force") != "1") {
    sendError(409, "The controller already has water history. Confirm to replace it.");
    return;
  }
  WaterStats in;
  memset(&in, 0, sizeof(in));
  in.version = STATS_VERSION;
  in.totalTapL = argF("totalTap");  in.totalReusedL = argF("totalReused");  in.totalSavedL = argF("totalSaved");
  in.totalCycles = argU("totalCycles");
  in.monthKey = argU("monthKey");   in.monthTapL = argF("monthTap");  in.monthReusedL = argF("monthReused");
  in.monthSavedL = argF("monthSaved");  in.monthCycles = argU("monthCycles");
  in.prevMonthKey = argU("prevMonthKey");  in.prevMonthTapL = argF("prevMonthTap");
  in.prevMonthReusedL = argF("prevMonthReused");  in.prevMonthSavedL = argF("prevMonthSaved");
  in.prevMonthCycles = argU("prevMonthCycles");
  in.lastEndEpoch = argU("lastEndEpoch");  in.lastDurationS = argU("lastDurationS");
  in.lastTapL = argF("lastTap");  in.lastReusedL = argF("lastReused");  in.lastSavedL = argF("lastSaved");
  in.lastCompleted = argU("lastCompleted") ? 1 : 0;  in.lastValid = argU("lastValid") ? 1 : 0;
  {  // 3.18: -1 or missing (a backup from an older firmware) = unknown; any other value must be 0-2
    long m = server.hasArg("lastMode") ? strtol(server.arg("lastMode").c_str(), nullptr, 10) : -1;
    in.lastMode = m < 0 ? LAST_MODE_UNKNOWN : (m <= 2 ? (uint8_t)m : 7);   // 7 is refused by statsValid()
  }
  in.stepAvgS[0] = argU("stepAvg0");  in.stepAvgS[1] = argU("stepAvg1");  in.stepAvgS[2] = argU("stepAvg2");
  in.stepSamples[0] = argU("stepN0"); in.stepSamples[1] = argU("stepN1"); in.stepSamples[2] = argU("stepN2");
  if (!statsHasData(in))  { sendError(400, "The backup has no water history in it."); return; }
  if (!statsRestore(in))  { sendError(400, "The backup is not valid water history."); return; }
  statsRollMonth();       // if the backup is from an earlier month, start the current one
  statsSave();
  logEvent("Water history restored from the app");
  sendJson(200, "{\"ok\":true}");
}

static void handleEvents() {
  if (!adminOnly()) return;
  String out; out.reserve(5200); out = "[";
  for (int i = 0; i < eventCount(); ++i) {
    uint32_t ep, up; const char* text;
    if (!eventAt(i, ep, up, text)) break;
    char esc[120], line[180];
    jsonEscape(esc, sizeof(esc), text);
    snprintf(line, sizeof(line), "%s{\"epoch\":%lu,\"uptimeS\":%lu,\"text\":\"%s\"}", i ? "," : "",
             (unsigned long)ep, (unsigned long)up, esc);
    out += line;
  }
  out += "]";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

static void handleDismissInterrupted() {
  if (!actionAllowed(true)) return;
  dismissInterrupted();
  sendJson(200, "{\"ok\":true}");
}

// Resume the cycle cut short by a power cut (3.10): it continues at the start
// of the saved step. Like Start, it needs "Start from the dashboard" on.
static void handleResume() {
  if (!actionAllowed(true)) return;
  if (!cfg.allowRemoteStart) { sendError(403, "Starting from the dashboard is turned off in Settings."); return; }
  if (!requestResume()) { sendError(409, "The cycle can no longer be resumed."); return; }
  sendJson(200, "{\"ok\":true}");
}

// Sign in (3.11): user, password, remember (1 = keep this device signed in).
// The X-GW header stops other websites from signing a browser in.
static void handleLogin() {
  if (server.header("X-GW") != "1") { sendError(403, "Request blocked: use the dashboard page."); return; }
  AuthSlot& a = authSlotFor(clientKey());
  a.lastSeen = millis();
  if (a.locked && millis() - a.lockStart < 60000UL) {
    sendError(429, "Too many wrong passwords from this device. Wait one minute and try again.");
    return;
  }
  a.locked = false;
  String user = server.arg("user");
  user.trim();
  user.toLowerCase();
  String pw = server.arg("password");
  char role = 0;
  if (user == WEB_USER && pw == cfg.webPassword) role = 'a';
  else if (cfg.viewerPassword[0] && user == WEB_VIEWER_USER && pw == cfg.viewerPassword) role = 'v';
  if (!role) {
    if (countWrongPassword(a)) sendError(429, "Too many wrong passwords from this device. Wait one minute and try again.");
    else sendError(401, "Wrong user name or password.");
    return;
  }
  a.fails = 0;
  bool remember = server.arg("remember") != "0";
  issueSession(role, remember);
  logEvent("Signed in: %s%s", role == 'a' ? "admin" : "viewer", remember ? ", device remembered" : "");
  sendJson(200, role == 'a' ? "{\"ok\":true,\"role\":\"admin\"}" : "{\"ok\":true,\"role\":\"viewer\"}");
}

// Sign out this device; all=1 (admin): sign out every other device too, with a
// new key, and keep this one signed in.
static void handleLogout() {
  if (server.header("X-GW") != "1") { sendError(403, "Request blocked: use the dashboard page."); return; }
  if (server.arg("all") == "1") {
    if (!adminOnly()) return;
    esp_fill_random(authKey, sizeof(authKey));
    authKeySave(authKey);
    authKeyReady = true;
    issueSession('a', currentRemember);
    logEvent("Other devices signed out (new sign-in key)");
    sendJson(200, "{\"ok\":true}");
    return;
  }
  server.sendHeader("Set-Cookie", AUTH_COOKIE "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
  sendJson(200, "{\"ok\":true}");
}

static void handleStop() {
  if (!actionAllowed(true)) return;
  if (activeState == stIdle) { sendError(409, "No cycle is running."); return; }
  requestRemoteStop();
  sendJson(200, "{\"ok\":true}");
}

static void handleStart() {
  if (!actionAllowed(true)) return;
  if (!cfg.allowRemoteStart) { sendError(403, "Starting from the dashboard is turned off in Settings."); return; }
  // mode=0 "Reuse and save", 1 "Reuse only", 2 "Reuse all" (3.18). The older
  // save=1 / save=0 (3.7) still works; mode wins when both are sent. Neither: Reuse and save.
  CycleMode mode = cmReuseSave;
  if (server.hasArg("save")) {
    String v = server.arg("save");
    if (v != "0" && v != "1") { sendError(400, "save must be 0 or 1."); return; }
    mode = (v == "1") ? cmReuseSave : cmReuseOnly;
  }
  if (server.hasArg("mode")) {
    String v = server.arg("mode");
    if (v != "0" && v != "1" && v != "2") { sendError(400, "mode must be 0, 1 or 2."); return; }
    mode = (CycleMode)(v[0] - '0');
  }
  if (!requestRemoteStart(mode)) { sendError(409, "A cycle is already running."); return; }
  sendJson(200, "{\"ok\":true}");
}

static void handleWashStart() {
  if (!actionAllowed(true)) return;
  switch (startManualWash()) {
    case washBusy:     sendError(409, "Stop the cycle before washing the tank."); return;
    case washTankFull: sendError(409, "The tank is already full."); return;
    default: break;
  }
  sendJson(200, "{\"ok\":true}");
}

static void handleWashStop() {
  if (!actionAllowed(true)) return;
  stopManualWash();
  sendJson(200, "{\"ok\":true}");
}

static void handleTestAlert() {
  if (!actionAllowed()) return;
  if (cfg.ntfyTopic[0] == '\0') { sendError(400, "Add an alert topic in Settings first."); return; }
  queueAlert(TR("Reuse Water: test alert", "Reúso de Agua: alerta de prueba"),
             TR("Alerts from your Reuse Water System are working.",
                "Las alertas de su Sistema de Reúso de Agua funcionan."), 3, "bell", true);
  sendJson(200, "{\"ok\":true}");
}

static void handleRestart() {
  if (!actionAllowed()) return;
  if (activeState != stIdle) { sendError(409, "Stop the cycle before restarting."); return; }
  sendJson(200, "{\"ok\":true}");
  delay(300);          // let the response reach the browser
  outputsAllOff();
  ESP.restart();
}

// Health check (3.16): public and tiny, answered without reading anything, so
// a phone or a script can time the controller without signing in.
static void handlePing() {
  char buf[48];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"uptimeS\":%lu}", (unsigned long)(millis() / 1000UL));
  sendJson(200, buf);
}

static void handleNotFound() {
  if (!authorized()) return;   // any user: a wrong address says "Not found."
  sendError(404, "Not found.");
}

// ── Services that need an IP address ───────────────────────────────────────
static void startServices() {
  MDNS.begin(NET_HOSTNAME);
  MDNS.addService("http", "tcp", 80);

  ArduinoOTA.setHostname(NET_HOSTNAME);
  ArduinoOTA.setPassword(cfg.otaPassword);
  ArduinoOTA.onStart([]() {
    disableLoopWDT();  // the upload blocks loop() for tens of seconds
    logEvent("Wireless firmware update started");
    outputsAllOff();   // never leave a valve open while the firmware is replaced
    statsSave();       // write the latest water history before the update
    displayShowNotice(TRS("UPDATING", "ACTUALIZANDO"), TRS("Do not unplug|Please wait", "No desconecte|Espere por favor"), 600000UL);
    displayUpdate(true);
  });
  ArduinoOTA.onEnd([]() {
    displayShowNotice(TRS("UPDATED", "ACTUALIZADO"), TRS("Restarting|Please wait", "Reiniciando|Espere por favor"), 5000);
    displayUpdate(true);
  });
  ArduinoOTA.onError([](ota_error_t) {
    enableLoopWDT();
    logEvent("Wireless firmware update failed");
    displayShowNotice(TRS("NOT UPDATED", "NO ACTUALIZO"), TRS("Try again", "Reintente"), NOTICE_DURATION);
    displayUpdate(true);
  });
  ArduinoOTA.begin();

  configTzTime(cfg.timeZone, "pool.ntp.org", "time.google.com");

  server.begin();
  servicesStarted = true;

  char ip[20];
  strlcpy(ip, WiFi.localIP().toString().c_str(), sizeof(ip));
  displayShowNotice(ip, TRS("Wi-Fi connected|App: this IP", "Wi-Fi conectado|App: esta IP"), 6000);   // the header is the address of the app
  logEvent("Wi-Fi connected: %s", ip);
  DEBUG_PRINT("Dashboard: http://reusewater.local");
}

// ── Public API ─────────────────────────────────────────────────────────────
void netBegin() {
  notifyQueue = xQueueCreate(6, sizeof(NotifyItem));
  resultQueue = xQueueCreate(6, sizeof(NotifyResult));
  xTaskCreatePinnedToCore(notifyTask, "notify", 12288, nullptr, 1, nullptr, 0);

  static const char* headerKeys[] = { "X-GW", "Cookie" };
  server.collectHeaders(headerKeys, 2);
  authKeyReady = authKeyLoad(authKey);   // none yet: made at the first sign-in
  server.on("/",                HTTP_GET,  handleRoot);
  server.on("/api/status",      HTTP_GET,  handleStatus);
  server.on("/api/ping",        HTTP_GET,  handlePing);
  server.on("/api/settings",    HTTP_GET,  handleSettingsGet);
  server.on("/api/settings",    HTTP_POST, handleSettingsPost);
  server.on("/api/stop",        HTTP_POST, handleStop);
  server.on("/api/history",     HTTP_GET,  handleHistoryGet);
  server.on("/api/events",      HTTP_GET,  handleEvents);
  server.on("/api/interrupted/dismiss", HTTP_POST, handleDismissInterrupted);
  server.on("/api/interrupted/resume",  HTTP_POST, handleResume);
  server.on("/api/login",       HTTP_POST, handleLogin);
  server.on("/api/logout",      HTTP_POST, handleLogout);
  server.on("/api/history/restore", HTTP_POST, handleHistoryRestore);
  server.on("/api/start",       HTTP_POST, handleStart);
  server.on("/api/wash",        HTTP_POST, handleWashStart);
  server.on("/api/wash/stop",   HTTP_POST, handleWashStop);
  server.on("/api/test-alert",  HTTP_POST, handleTestAlert);
  server.on("/api/restart",     HTTP_POST, handleRestart);
  server.onNotFound(handleNotFound);

  WiFi.setHostname(NET_HOSTNAME);   // must come before WiFi.mode() on the ESP32 core
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  // Radio always on (3.16). The ESP32-S3 default is modem power-save: the radio
  // sleeps between router beacons, which delayed replies by up to a few hundred
  // ms and lost mDNS questions ("Can't reach the controller" on a phone with
  // full signal). The board is mains powered, so the extra fraction of a watt does not matter.
  WiFi.setSleep(false);
  // IPv6 link-local address (3.16), so the mDNS responder answers the IPv6
  // question for reusewater.local too. Without it Apple devices waited 5 s for
  // that answer on every lookup (measured). The web server listens on both.
  WiFi.enableIPv6();

  wm.setDebugOutput(DEBUG_MODE);
  wm.setConfigPortalBlocking(false);
  wm.setConfigPortalTimeout(CONFIG_PORTAL_TIMEOUT_S);
  wm.setHostname(NET_HOSTNAME);
  wm.setTitle("Reuse Water System");
  static const char* menu[] = { "wifi", "info", "exit" };   // no "update" or "erase" on the setup page
  wm.setMenu(menu, 3);
  wm.setShowInfoUpdate(false);
  wm.setShowInfoErase(false);
  wm.setPreOtaUpdateCallback([]() { outputsAllOff(); });     // belt and braces: valves off if an update ever starts
  wm.setWebServerCallback(blockSetupPages);                   // no firmware upload or erase on the setup page

  if (wm.getWiFiIsSaved()) {
    WiFi.begin();              // connect in the background with the saved network
  } else {
    netStartConfigPortal();    // first boot: open the setup page
  }
}

// The setup page must not accept firmware or erase anything: it has no
// password of its own, only the setup network's. WiFiManager registers these
// pages whatever its menu says. It calls this function after creating its web
// server and BEFORE adding its own pages, and the web server uses the first
// handler that matches, so these answers win. A plain handler has no upload
// function, so an uploaded file is never passed to the updater.
// (Works with every ESP32 core; WebServer::removeRoute() exists only in 3.x.)
static void blockSetupPages() {
  if (!wm.server) return;
  auto refuse = []() { wm.server->send(404, "text/plain", "Not available on the setup page."); };
  wm.server->on("/update", HTTP_ANY, refuse);
  wm.server->on("/u",      HTTP_ANY, refuse);
  wm.server->on("/erase",  HTTP_ANY, refuse);
}

// Password of the setup network, unique to this board: "gw-" + the last six
// hex digits of its MAC address, shown on the screen while the setup page is
// open. 2.9 used the published password "greywater" for every board. Without a
// working screen the published password is used, so setup is still possible.
static const char* setupPassword() {
  static char pw[12] = "";
  if (!displayAvailable()) return WIFI_AP_PASSWORD;
  if (!pw[0]) {
    uint64_t mac = ESP.getEfuseMac();
    snprintf(pw, sizeof(pw), "gw-%02x%02x%02x", (unsigned)((mac >> 24) & 0xFF),
             (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
  }
  return pw;
}

void netStartConfigPortal() {
  if (portalActive) return;
  if (servicesStarted) server.stop();   // the setup page needs port 80
  const char* pw = setupPassword();
  wm.startConfigPortal(WIFI_AP_NAME, pw);   // blockSetupPages() runs inside, before WiFiManager's own pages
  portalActive = true;
  char msg[48];
  snprintf(msg, sizeof(msg), TRS("Wi-Fi setup|Key %s", "Configurar Wi-Fi|%s"), pw);
  displayShowNotice(WIFI_AP_NAME, msg, (unsigned long)CONFIG_PORTAL_TIMEOUT_S * 1000UL);
  logEvent("Wi-Fi setup page opened");
  Serial.printf("Wi-Fi setup: join \"%s\", password %s\n", WIFI_AP_NAME, pw);
}

bool netPortalActive() { return portalActive; }
bool netIsConnected()  { return WiFi.status() == WL_CONNECTED; }

void netLoop() {
  drainAlertResults();   // log alert delivery results (also while offline)
  if (portalActive) {
    if (wm.process()) wm.stopConfigPortal();   // new network saved and connected
    if (!wm.getConfigPortalActive()) {
      portalActive = false;
      displayClearNotice();
      if (servicesStarted) server.begin();
    }
    return;
  }

  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastRetry >= WIFI_RETRY_MS) {
      lastRetry = millis();
      if (wm.getWiFiIsSaved()) WiFi.reconnect();
    }
    return;
  }

  if (!servicesStarted) startServices();
  // Wireless updates are accepted only while nothing is running: an update in
  // the middle of a wash would switch every valve off and lose the cycle.
  if (!systemBusy()) ArduinoOTA.handle();
  server.handleClient();
}
