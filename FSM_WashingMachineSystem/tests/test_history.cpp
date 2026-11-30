// Tests the water-history storage in GreyWaterSettings.cpp against a simulated flash store.
#include "GreyWaterSettings.h"
#include <Preferences.h>
#include <cmath>
std::map<std::string,std::vector<uint8_t>> Preferences::store;
static int pass=0, fail=0;
#define CHECK(c,m) do{ if(c) ++pass; else { ++fail; printf("    FAIL: %s\n",m);} }while(0)
static void boot(){ settingsBegin(); }
static WaterStats sample(){ WaterStats s; memset(&s,0,sizeof(s)); s.version=STATS_VERSION; s.totalTapL=880.2f; s.totalReusedL=1243.7f; s.totalSavedL=1390.1f;
  s.totalCycles=52; s.monthKey=202610; s.monthReusedL=182; s.monthTapL=112.4f; s.monthSavedL=205.3f; s.monthCycles=7; s.prevMonthKey=202609;
  s.prevMonthReusedL=151; s.lastValid=1; s.lastCompleted=1; s.lastReusedL=26.4f; s.lastDurationS=3140; s.tankSinceEpoch=1761000000; return s; }
int main(){
  auto& st=Preferences::store;
  printf("H1 history survives a restart (normal firmware update)\n");
  st.clear(); boot(); stats=sample(); statsSave(); stats={}; boot();
  CHECK(stats.totalCycles==52 && std::fabs(stats.totalReusedL-1243.7f)<0.01f, "history lost after restart");
  CHECK(historySource==historyFlash, "source not 'loaded from the controller'");
  CHECK(st.count("stats_bak")==1, "no backup copy written");

  printf("H2 main record damaged: recovered from the backup copy, damaged bytes kept aside\n");
  st["stats"].resize(10); boot();
  CHECK(stats.totalCycles==52 && historySource==historyBackup, "backup copy not used");
  CHECK(st["stats_keep"].size()==10, "damaged record not kept aside");
  CHECK(st["stats"].size()==sizeof(WaterStats), "main record not repaired");

  printf("H3 unreadable format (e.g. a newer firmware) is never overwritten\n");
  st.clear(); std::vector<uint8_t> future(200,0x5A); st["stats"]=future; st["stats_bak"]=future; boot();
  CHECK(historySource==historyUnreadable && !statsHasData(stats), "unreadable record not reported");
  stats.totalCycles=1; statsSave();
  CHECK(st["stats_keep"]==future, "raw record not preserved after the next save");

  printf("H4 version 1 record from firmware 2.0-2.2 is upgraded, not deleted\n");
  st.clear(); WaterStats v=sample(); v.version=1; st["stats"]=std::vector<uint8_t>((uint8_t*)&v,(uint8_t*)&v+offsetof(WaterStats,prevMonthKey)); boot();
  CHECK(historySource==historyMigrated && stats.totalCycles==52, "v1 history not migrated");

  printf("H4b version 2 record from firmware 2.3-2.8 keeps everything and gains typical step times\n");
  st.clear(); WaterStats v2=sample(); v2.version=2; st["stats"]=std::vector<uint8_t>((uint8_t*)&v2,(uint8_t*)&v2+offsetof(WaterStats,stepAvgS)); boot();
  CHECK(historySource==historyMigrated && stats.totalCycles==52 && stats.lastValid==1 && stats.stepSamples[0]==0, "v2 history not migrated");

  printf("H4c version 3 record from firmware 3.0-3.17 keeps everything; the last wash's mode is unknown (3.18)\n");
  st.clear(); WaterStats v3=sample(); v3.version=3; v3.stepAvgS[0]=610; v3.stepSamples[0]=4; v3.lastMode=0;   // padding bytes in 3.17
  st["stats"]=std::vector<uint8_t>((uint8_t*)&v3,(uint8_t*)&v3+sizeof(WaterStats)); boot();
  CHECK(historySource==historyMigrated && stats.version==STATS_VERSION && stats.totalCycles==52 && stats.stepAvgS[0]==610 && stats.stepSamples[0]==4,
        "v3 history not migrated with every value");
  CHECK(stats.lastMode==LAST_MODE_UNKNOWN, "v3 history: last wash mode not reported as unknown");
  { WaterStats saved; memcpy(&saved, st["stats"].data(), sizeof(saved)); CHECK(saved.version==STATS_VERSION && saved.lastMode==LAST_MODE_UNKNOWN, "migrated v3 history not saved as v4"); }
  WaterStats v4=sample(); v4.lastMode=2; st.clear(); st["stats"]=std::vector<uint8_t>((uint8_t*)&v4,(uint8_t*)&v4+sizeof(WaterStats)); boot();
  CHECK(historySource==historyFlash && stats.lastMode==2, "v4 history: last wash mode (Reuse all) not kept");
  WaterStats badMode=sample(); badMode.lastMode=7; CHECK(!statsRestore(badMode), "restore with an unknown mode 7 accepted");

  printf("H5 restore from the app after a full flash erase\n");
  st.clear(); boot(); CHECK(historySource==historyEmpty && !statsHasData(stats), "erased flash not reported as empty");
  stats.tankSinceEpoch=1761500000; WaterStats b=sample();
  CHECK(statsRestore(b), "valid backup rejected");
  CHECK(historySource==historyRestored && stats.totalCycles==52, "restore not applied");
  CHECK(stats.tankSinceEpoch==1761500000, "restore overwrote the controller's own tank age");
  boot(); CHECK(stats.totalCycles==52 && std::fabs(stats.monthReusedL-182)<0.01f, "restored history not saved to flash");

  printf("H6 invalid backups are refused\n");
  WaterStats bad=sample(); bad.totalReusedL=NAN;           CHECK(!statsRestore(bad), "NaN accepted");
  bad=sample(); bad.totalTapL=-5;                          CHECK(!statsRestore(bad), "negative litres accepted");
  bad=sample(); bad.monthKey=202613;                       CHECK(!statsRestore(bad), "month 13 accepted");
  bad=sample(); bad.lastValid=7;                           CHECK(!statsRestore(bad), "bad flag accepted");
  CHECK(stats.totalCycles==52, "a refused restore changed the history");

  printf("S1 settings from 3.0 (version 6) keep every value and start in Spanish (3.1)\n");
  st.clear(); { Settings v6; settingsDefaults(v6); v6.version=6; v6.drain2DurationMs=1800000; v6.buzzerOn=1;
    strlcpy(v6.ntfyTopic,"gw-private-topic",sizeof(v6.ntfyTopic)); strlcpy(v6.webPassword,"my-new-pass",sizeof(v6.webPassword));
    v6.language=0xAB;                                     // whatever was in the padding byte
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v6,(uint8_t*)&v6+offsetof(Settings,saveMinLpm)); }   // 3.0 stored 288 bytes
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.language==LANG_ES, "version 6 settings not migrated to Spanish");
  CHECK(cfg.pumpStartMs==3000, "version 6 settings: pump start time not the 3 s default (3.18.2)");
  CHECK(cfg.drain2DurationMs==1800000 && cfg.buzzerOn==1 && !strcmp(cfg.ntfyTopic,"gw-private-topic") && !strcmp(cfg.webPassword,"my-new-pass"),
        "version 6 values lost in the migration");
  { Settings saved; memcpy(&saved, st["cfg"].data(), sizeof(saved)); CHECK(saved.version==SETTINGS_VERSION, "migrated settings not saved"); }
  printf("S2 a chosen language survives a restart\n");
  cfg.language=LANG_EN; settingsSave(); cfg.language=LANG_ES; boot();
  CHECK(cfg.language==LANG_EN, "English not kept after a restart");

  printf("S3 settings from 3.3 (version 7) keep every value and start with the default screen font\n");
  st.clear(); { Settings v7; settingsDefaults(v7); v7.version=7; v7.language=LANG_EN; v7.drain2DurationMs=1500000;
    strlcpy(v7.ntfyServer,"https://ntfy.envs.net",sizeof(v7.ntfyServer));
    v7.screenFont=0xCD;                                   // whatever was in the padding byte
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v7,(uint8_t*)&v7+offsetof(Settings,saveMinLpm)); }   // 3.3 stored 288 bytes
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.screenFont==0, "version 7 settings not migrated to the default screen font");
  CHECK(cfg.language==LANG_EN && cfg.drain2DurationMs==1500000 && !strcmp(cfg.ntfyServer,"https://ntfy.envs.net"), "version 7 values lost in the migration");
  printf("S4 a chosen screen font survives a restart; a bad value falls back to the default\n");
  cfg.screenFont=3; settingsSave(); cfg.screenFont=0; boot();
  CHECK(cfg.screenFont==3, "screen font not kept after a restart");
  cfg.screenFont=4; settingsSanitize(cfg);
  CHECK(cfg.screenFont==0, "screen font 4 accepted (3.6 has fonts 0-3)");
  printf("S5 minimum save flow: 0.5 L/min after the upgrade, kept after a restart, limited to 0.5-10 (3.4)\n");
  CHECK(cfg.saveMinLpm==0.5f, "upgraded settings do not save above 0.5 L/min");
  cfg.saveMinLpm=1.5f; settingsSave(); cfg.saveMinLpm=0.5f; boot();
  CHECK(cfg.saveMinLpm==1.5f, "minimum save flow not kept after a restart");
  cfg.saveMinLpm=0.2f; settingsSanitize(cfg); CHECK(cfg.saveMinLpm==0.5f, "0.2 L/min accepted (minimum 0.5)");
  cfg.saveMinLpm=0.0f/0.0f; settingsSanitize(cfg); CHECK(cfg.saveMinLpm==0.5f, "NaN accepted");

  printf("S6 settings from 3.4 (version 8) keep every value; the viewer user starts off (3.5), the screen font is the new default (3.6)\n");
  st.clear(); { Settings v8; settingsDefaults(v8); v8.version=8; v8.screenFont=3; v8.saveMinLpm=2.0f;
    strlcpy(v8.webPassword,"owner-pass-1",sizeof(v8.webPassword));
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v8,(uint8_t*)&v8+offsetof(Settings,viewerPassword)); }   // 3.4 stored up to saveMinLpm
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.viewerPassword[0]=='\0', "version 8 settings not migrated with the viewer off");
  CHECK(cfg.screenFont==0, "version 8 screen font kept: its number named a font removed in 3.6");
  CHECK(cfg.saveMinLpm==2.0f && !strcmp(cfg.webPassword,"owner-pass-1"), "version 8 values lost in the migration");
  printf("S7 a viewer password survives a restart\n");
  strlcpy(cfg.viewerPassword,"family-view-1",sizeof(cfg.viewerPassword)); settingsSave(); cfg.viewerPassword[0]='\0'; boot();
  CHECK(!strcmp(cfg.viewerPassword,"family-view-1"), "viewer password not kept after a restart");
  printf("S8 older settings (version 6) start with the viewer off\n");
  st.clear(); { Settings v6; memset(&v6,0x5A,sizeof(v6)); settingsDefaults(v6); v6.version=6;
    memset(v6.viewerPassword,'x',sizeof(v6.viewerPassword));   // bytes beyond what 3.0 stored must not become a password
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v6,(uint8_t*)&v6+offsetof(Settings,saveMinLpm)); }
  boot();
  CHECK(cfg.viewerPassword[0]=='\0', "version 6 settings migrated with a viewer password");

  printf("S9 settings from 3.5 (version 9) keep every value; the screen font is the new default (3.6)\n");
  st.clear(); { Settings v9; settingsDefaults(v9); v9.version=9; v9.screenFont=2; v9.saveMinLpm=1.5f; v9.language=LANG_EN;
    strlcpy(v9.viewerPassword,"family-view-2",sizeof(v9.viewerPassword));
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v9,(uint8_t*)&v9+offsetof(Settings,pumpStartMs)); }   // versions 9 to 12 stored everything before pumpStartMs
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.screenFont==0, "version 9 settings not migrated to the default screen font");
  CHECK(cfg.saveMinLpm==1.5f && cfg.language==LANG_EN && !strcmp(cfg.viewerPassword,"family-view-2"), "version 9 values lost in the migration");
  { Settings saved; memcpy(&saved, st["cfg"].data(), sizeof(saved)); CHECK(saved.version==SETTINGS_VERSION, "version 9 migration not saved"); }
  printf("S10 settings from 3.14 (version 11) with the Large font, removed in 3.15: Hyperlegible, every other value kept\n");
  st.clear(); { Settings v11; settingsDefaults(v11); v11.version=11; v11.screenFont=4; v11.saveMinLpm=2.5f; v11.language=LANG_EN; v11.drain2DurationMs=1500000;
    strlcpy(v11.webPassword,"owner-pass-2",sizeof(v11.webPassword)); strlcpy(v11.ntfyTopic,"gw-private-topic",sizeof(v11.ntfyTopic));
    strlcpy(v11.ntfyServer,"https://ntfy.envs.net",sizeof(v11.ntfyServer));
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v11,(uint8_t*)&v11+offsetof(Settings,pumpStartMs)); }
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.screenFont==0, "version 11 settings with the Large font do not start in Hyperlegible");
  CHECK(cfg.saveMinLpm==2.5f && cfg.language==LANG_EN && cfg.drain2DurationMs==1500000 && !strcmp(cfg.webPassword,"owner-pass-2") && !strcmp(cfg.ntfyTopic,"gw-private-topic"),
        "version 11 values lost in the migration");
  CHECK(!strcmp(cfg.ntfyServer,"https://ntfy.envs.net"), "an alert server chosen in Settings was changed by the update");
  { Settings saved; memcpy(&saved, st["cfg"].data(), sizeof(saved)); CHECK(saved.version==SETTINGS_VERSION && saved.screenFont==0, "version 11 migration not saved"); }
  printf("S11 settings from 3.6-3.13 (version 10) keep the chosen screen font; the old default alert server moves to the new one (3.15)\n");
  st.clear(); { Settings v10; settingsDefaults(v10); v10.version=10; v10.screenFont=2; strlcpy(v10.ntfyServer,"https://ntfy.sh",sizeof(v10.ntfyServer));
    strlcpy(v10.ntfyTopic,"gw-private-topic",sizeof(v10.ntfyTopic));
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v10,(uint8_t*)&v10+offsetof(Settings,pumpStartMs)); }
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.screenFont==2, "version 10 screen font not kept");
  CHECK(!strcmp(cfg.ntfyServer,"https://ntfy.hostux.net") && !strcmp(cfg.ntfyTopic,"gw-private-topic"), "the old default alert server did not move to https://ntfy.hostux.net, or the topic was lost");
  { Settings fresh; settingsDefaults(fresh); CHECK(fresh.screenFont==0 && !strcmp(fresh.ntfyServer,"https://ntfy.hostux.net"), "factory defaults are not Hyperlegible and https://ntfy.hostux.net"); }
  strlcpy(cfg.ntfyServer,"https://ntfy.sh",sizeof(cfg.ntfyServer)); settingsSave(); boot();
  CHECK(!strcmp(cfg.ntfyServer,"https://ntfy.sh"), "https://ntfy.sh chosen again in Settings after the update was not kept");
  printf("S12 settings from 3.15-3.18.1 (version 12): every value kept, the pump start time starts at 3 s; 1 to 10 s (3.18.2)\n");
  st.clear(); { Settings v12; settingsDefaults(v12); v12.version=12; v12.screenFont=3; v12.saveMinLpm=1.5f; v12.language=LANG_EN; v12.edgeDetectMs=6000;
    strlcpy(v12.webPassword,"owner-pass-3",sizeof(v12.webPassword)); strlcpy(v12.viewerPassword,"family-view-3",sizeof(v12.viewerPassword));
    v12.pumpStartMs=0xDEADBEEF;   // not stored by version 12
    st["cfg"]=std::vector<uint8_t>((uint8_t*)&v12,(uint8_t*)&v12+offsetof(Settings,pumpStartMs)); }
  boot();
  CHECK(cfg.version==SETTINGS_VERSION && cfg.pumpStartMs==3000, "version 12 settings: pump start time not the 3 s default");
  CHECK(cfg.screenFont==3 && cfg.saveMinLpm==1.5f && cfg.language==LANG_EN && cfg.edgeDetectMs==6000 &&
        !strcmp(cfg.webPassword,"owner-pass-3") && !strcmp(cfg.viewerPassword,"family-view-3"), "version 12 values lost in the migration");
  CHECK(st["cfg"].size()==sizeof(Settings), "version 12 migration not saved in the new size");
  cfg.pumpStartMs=4500; settingsSave(); cfg.pumpStartMs=3000; boot();
  CHECK(cfg.pumpStartMs==4500, "pump start time not kept after a restart");
  cfg.pumpStartMs=200;   settingsSanitize(cfg); CHECK(cfg.pumpStartMs==1000,  "pump start time below 1 s accepted");
  cfg.pumpStartMs=60000; settingsSanitize(cfg); CHECK(cfg.pumpStartMs==10000, "pump start time above 10 s accepted");

  printf("C1 cycle snapshot: saved and read back whole; removed at the end (3.10)\n");
  st.clear(); boot();
  { CycleSnapshot w; memset(&w,0,sizeof(w)); w.version=99; w.state=4; w.mode=2; w.filled=1; w.epoch=1762400000; w.cycleS=1234;
    w.tapL=1.5f; w.reusedL=22.5f; w.savedL=0; cycleSnapSave(w);
    CycleSnapshot r; CHECK(cycleSnapLoad(r)==snapFull, "snapshot not read back as complete");
    CHECK(r.version==CYCLE_SNAP_VERSION && r.state==4 && r.mode==2 && r.filled==1 && r.epoch==1762400000 && r.cycleS==1234 && r.reusedL==22.5f,
          "snapshot fields changed in flash");
    cycleMarkEnd(); CHECK(cycleSnapLoad(r)==snapNone && st.count("cyc")==0, "snapshot not removed"); }

  printf("C1b snapshot from 3.10-3.17 (version 1, noSave in the mode byte) is read whole (3.18)\n");
  st.clear(); boot();
  { CycleSnapshot w; memset(&w,0,sizeof(w)); w.version=1; w.state=4; w.mode=1; w.cycleS=900; w.reusedL=12;
    st["cyc"]=std::vector<uint8_t>((uint8_t*)&w,(uint8_t*)&w+sizeof(w));
    CycleSnapshot r; CHECK(cycleSnapLoad(r)==snapFull && r.mode==1 && r.state==4 && r.reusedL==12, "version 1 snapshot not read as Reuse only");
    w.mode=2; st["cyc"]=std::vector<uint8_t>((uint8_t*)&w,(uint8_t*)&w+sizeof(w));
    CHECK(cycleSnapLoad(r)==snapStepOnly, "version 1 snapshot with an impossible mode 2 accepted as resumable");
    w.version=CYCLE_SNAP_VERSION; w.mode=3; st["cyc"]=std::vector<uint8_t>((uint8_t*)&w,(uint8_t*)&w+sizeof(w));
    CHECK(cycleSnapLoad(r)==snapStepOnly, "snapshot with an unknown mode 3 accepted as resumable"); }

  printf("C2 marker from firmware 2.9-3.9: reported with its step, cannot be resumed\n");
  st.clear(); boot();
  { struct { uint8_t state; uint32_t epoch; } old = { 4, 1762400000 }; st["cyc"]=std::vector<uint8_t>((uint8_t*)&old,(uint8_t*)&old+sizeof(old));
    CycleSnapshot r; CHECK(cycleSnapLoad(r)==snapStepOnly && r.state==4 && r.epoch==1762400000, "3.9 marker not read as step only"); }

  printf("C3 snapshot of another version or damaged: still reported as interrupted, not resumed\n");
  st.clear(); boot();
  { CycleSnapshot w; memset(&w,0x5A,sizeof(w)); w.version=CYCLE_SNAP_VERSION+1; st["cyc"]=std::vector<uint8_t>((uint8_t*)&w,(uint8_t*)&w+sizeof(w));
    CycleSnapshot r; CHECK(cycleSnapLoad(r)==snapStepOnly && r.state==0 && r.reusedL==0, "other snapshot version not read as step only");
    st["cyc"].resize(5); CHECK(cycleSnapLoad(r)==snapStepOnly, "damaged snapshot not reported"); }

  printf("K1 sign-in key: none at first, then kept in flash across restarts (3.11)\n");
  st.clear(); boot();
  { uint8_t k[32], r[32]; CHECK(!authKeyLoad(k), "a key reported before one was saved");
    for (int i = 0; i < 32; ++i) k[i] = (uint8_t)(i * 13 + 5);
    authKeySave(k); boot();
    CHECK(authKeyLoad(r) && memcmp(k, r, 32) == 0, "sign-in key not kept in flash");
    st["authkey"].resize(16); CHECK(!authKeyLoad(r), "a damaged key was used"); }

  printf("\n%d checks passed, %d failed\n", pass, fail);
  return fail?1:0;
}
