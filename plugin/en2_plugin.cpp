// En2Info: small HMI PluginApp that subscribes to the EntryNav2 CDS properties used by the
// full-screen HUD and publishes the latest values in /tmp/en2info.state (shared mmap).
// The HMI plugin interface (bmw::PluginApp, Delegate, vtable hooks) follows the car-verified
// pattern of GaugeApp / entry-aad (see bmw_framework.hpp).

#define _GNU_SOURCE
#include "bmw_framework.hpp"
#include "en2_state.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <new>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

namespace {

const char* const kPluginName = "En2Info";
const char* const kLogPath = "/tmp/en2info-plugin.log";
const char* const kStopFile = "/tmp/en2info.stop";
const char* const kPidFile = "/tmp/en2info.pid";
const char* const kSettingsDir = "/var/local/data/EntryNav2Info";
const char* const kSettingsPath = "/var/local/data/EntryNav2Info/settings.txt";
const char* const kDefaultLangPath = "/opt/en2info/lang";
const unsigned kActionTheme = 41;
const unsigned kActionLanguage = 42;
const unsigned kThemeModel = 72;
const unsigned kLanguageModel = 73;

bmw::PluginApp* g_app = NULL;
En2State* g_shm = NULL;
pthread_mutex_t g_shm_mutex = PTHREAD_MUTEX_INITIALIZER;
int g_log_fd = -1;
pid_t g_last_hud_pid = 0;
int g_hud_active = 0;
int g_hud_title_seen = 0;
unsigned char g_seen[32];
int g_theme = 0; /* 0 orange-red, 1 fighter green */
int g_lang = 0;  /* 0 zh, 1 en */
int g_ign_on = -1;

void plog(const char* fmt, ...) {
    if (g_log_fd < 0) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    if ((size_t)n > sizeof buf - 2) n = (int)(sizeof buf - 2);
    buf[n++] = '\n';
    ssize_t w = write(g_log_fd, buf, (size_t)n);
    (void)w;
}

int readDefaultLanguage() {
    int fd = open(kDefaultLangPath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[8];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return buf[0] == 'e' ? 1 : 0;
}

void settingsLoad() {
    g_theme = 0;
    g_lang = readDefaultLanguage();
    FILE* f = fopen(kSettingsPath, "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "theme=", 6) == 0) {
            if (strstr(line, "green")) g_theme = 1;
            else if (strstr(line, "orange")) g_theme = 0;
        } else if (strncmp(line, "lang=", 5) == 0) {
            if (strstr(line, "en")) g_lang = 1;
            else if (strstr(line, "zh")) g_lang = 0;
        }
    }
    fclose(f);
}

bool settingsSave() {
    mkdir("/var/local/data", 0755);
    mkdir(kSettingsDir, 0755);
    char tmp[256];
    snprintf(tmp, sizeof tmp, "%s.tmp", kSettingsPath);
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        plog("settings open failed: %s", strerror(errno));
        return false;
    }
    char buf[64];
    int n = snprintf(buf, sizeof buf, "theme=%s\nlang=%s\n",
                     g_theme ? "green" : "orange", g_lang ? "en" : "zh");
    bool ok = n > 0 && write(fd, buf, (size_t)n) == n;
    if (ok) fsync(fd);
    close(fd);
    if (!ok || rename(tmp, kSettingsPath) != 0) {
        plog("settings save failed: %s", strerror(errno));
        unlink(tmp);
        return false;
    }
    return true;
}

void updateSettingsModels(bmw::PluginApp* app) {
    if (!app) return;
    app->updateModel(kThemeModel, bmw::TextID(g_theme ? 31 : 30));
    app->updateModel(kLanguageModel, bmw::TextID(g_lang ? 33 : 32));
}

void log_open() {
    if (g_log_fd >= 0) return;
    g_log_fd = open(kLogPath, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
}

void narrow(const unsigned short* in, char* out, size_t n) {
    if (!out || n == 0) return;
    size_t i = 0;
    while (in && in[i] && i + 1 < n) {
        out[i] = in[i] < 0x80 ? (char)in[i] : '?';
        ++i;
    }
    out[i] = 0;
}

bool inRange(double v, double lo, double hi) { return v >= lo && v <= hi; }

bool numField(const char* text, const char* key, double* out) {
    if (!text || !key || !out) return false;
    char pat[48];
    size_t kl = strlen(key);
    if (kl + 3 > sizeof pat) return false;
    pat[0] = '"';
    memcpy(pat + 1, key, kl);
    pat[kl + 1] = '"';
    pat[kl + 2] = 0;
    const char* p = strstr(text, pat);
    if (!p) return false;
    p += kl + 2;
    while (*p == ' ' || *p == ':') ++p;
    if (!(*p == '-' || *p == '.' || (*p >= '0' && *p <= '9'))) return false;
    char* end = NULL;
    double v = strtod(p, &end);
    if (end == p || !(v > -1e9 && v < 1e9)) return false;
    *out = v;
    return true;
}

bool strField(const char* text, const char* key, char* out, size_t n) {
    if (!text || !key || !out || n == 0) return false;
    char pat[64];
    size_t kl = strlen(key);
    if (kl + 4 > sizeof pat) return false;
    pat[0] = '"';
    memcpy(pat + 1, key, kl);
    pat[kl + 1] = '"';
    pat[kl + 2] = ':';
    pat[kl + 3] = '"';
    pat[kl + 4] = 0;
    const char* p = strstr(text, pat);
    if (!p) return false;
    p += kl + 4;
    size_t k = 0;
    while (*p && *p != '"' && k + 1 < n) out[k++] = *p++;
    out[k] = 0;
    return true;
}

bool state_open() {
    if (g_shm) return true;
    int fd = open(EN2_STATE_PATH, O_RDWR | O_CREAT | O_CLOEXEC, 0666);
    if (fd < 0) {
        plog("open %s failed: %s", EN2_STATE_PATH, strerror(errno));
        return false;
    }
    if (ftruncate(fd, (off_t)sizeof(En2State)) != 0) {
        plog("ftruncate state failed: %s", strerror(errno));
        close(fd);
        return false;
    }
    void* p = mmap(NULL, sizeof(En2State), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) {
        plog("mmap state failed: %s", strerror(errno));
        return false;
    }
    En2State* s = (En2State*)p;
    memset(s, 0, sizeof(En2State));
    s->magic = EN2_STATE_MAGIC;
    s->version = EN2_STATE_VERSION;
    s->size = (uint32_t)sizeof(En2State);
    s->seq = 0;
    s->valid_mask = 0;
    g_shm = s;
    plog("state mapped: %s size %u", EN2_STATE_PATH, (unsigned)sizeof(En2State));
    return true;
}

void shm_begin() {
    __sync_synchronize();
    if (g_shm) g_shm->seq = g_shm->seq + 1;
    __sync_synchronize();
}

void shm_end() {
    if (g_shm) g_shm->plugin_time = (uint32_t)time(NULL);
    __sync_synchronize();
    if (g_shm) g_shm->seq = g_shm->seq + 1;
    __sync_synchronize();
}

#define SET_I(field, value, bit) \
    do { if (s) { s->field = (int32_t)(value); s->valid_mask |= (uint32_t)(bit); } } while (0)
#define CLR(bit) \
    do { if (s) { s->valid_mask &= ~(uint32_t)(bit); } } while (0)

int roundInt(float x) { return x >= 0 ? (int)(x + 0.5f) : (int)(x - 0.5f); }

void maximaClear(En2State* s) {
    s->max_valid = 0;
    s->max_coolant = 0;
    s->max_oil = 0;
    s->max_power_ps = 0;
    s->max_torque = 0;
    s->max_rpm = 0;
    s->max_speed = 0;
    s->max_g = 0;
    s->max_g_lat = 0;
    s->max_g_lon = 0;
}

/* Kept here (not in the HUD) so the records grow while the HUD is closed. */
void maximaUpdate(En2State* s) {
    uint32_t v = s->valid_mask;
    uint32_t hv = s->max_valid;
    if (v & EN2_V_COOLANT) {
        if (!(hv & EN2_MAX_WATER) || s->coolant > s->max_coolant) {
            s->max_coolant = s->coolant;
            s->max_valid |= EN2_MAX_WATER;
        }
    }
    if (v & EN2_V_OIL) {
        if (!(s->max_valid & EN2_MAX_OIL) || s->oil > s->max_oil) {
            s->max_oil = s->oil;
            s->max_valid |= EN2_MAX_OIL;
        }
    }
    if (v & EN2_V_TORQUE) {
        if (!(s->max_valid & EN2_MAX_TORQUE) || s->torque > s->max_torque) {
            s->max_torque = s->torque;
            s->max_valid |= EN2_MAX_TORQUE;
        }
    }
    if ((v & EN2_V_TORQUE) && (v & EN2_V_RPM)) {
        int ps = roundInt((float)s->torque * (float)s->rpm / 7023.5f);
        if (!(s->max_valid & EN2_MAX_POWER) || ps > s->max_power_ps) {
            s->max_power_ps = ps;
            s->max_valid |= EN2_MAX_POWER;
        }
    }
    if (v & EN2_V_RPM) {
        if (!(s->max_valid & EN2_MAX_RPM) || s->rpm > s->max_rpm) {
            s->max_rpm = s->rpm;
            s->max_valid |= EN2_MAX_RPM;
        }
    }
    if (v & EN2_V_SPEED) {
        if (!(s->max_valid & EN2_MAX_SPEED) || s->speed_actual > s->max_speed) {
            s->max_speed = s->speed_actual;
            s->max_valid |= EN2_MAX_SPEED;
        }
    } else if (v & EN2_V_SPEED_DISP) {
        if (!(s->max_valid & EN2_MAX_SPEED) || s->speed_displayed > s->max_speed) {
            s->max_speed = s->speed_displayed;
            s->max_valid |= EN2_MAX_SPEED;
        }
    }
    if ((v & EN2_V_ACCEL_LAT) && (v & EN2_V_ACCEL_LON)) {
        float lat = s->accel_lat / 9.81f;
        float lon = s->accel_lon / 9.81f;
        float al = fabsf(lat), an = fabsf(lon);
        float tot = sqrtf(lat * lat + lon * lon);
        if (!(s->max_valid & EN2_MAX_G)) {
            s->max_g = tot;
            s->max_g_lat = al;
            s->max_g_lon = an;
            s->max_valid |= EN2_MAX_G;
        } else {
            if (tot > s->max_g) s->max_g = tot;
            if (al > s->max_g_lat) s->max_g_lat = al;
            if (an > s->max_g_lon) s->max_g_lon = an;
        }
    }
}

enum Prop {
    P_RPM = 0,
    P_TORQUE,
    P_TEMP,
    P_PEDAL,
    P_GEAR,
    P_SPEED,
    P_SPEED_DISP,
    P_ACCEL,
    P_BRAKE,
    P_STEER,
    P_DSC,
    P_STARTSTOP,
    P_KEY,
    P_TIME,
    P_ENGINE_STATUS,
    P_SHIFT,
    P_GRAPHIC,
    P_COUNT
};

const char* const kPropNames[P_COUNT] = {
    "engine.RPMSpeed",
    "engine.torque",
    "engine.temperature",
    "driving.acceleratorPedal",
    "driving.gear",
    "driving.speedActual",
    "driving.speedDisplayed",
    "driving.acceleration",
    "driving.brakeContact",
    "driving.steeringWheel",
    "driving.DSCActive",
    "controls.startStopStatus",
    "driving.keyPosition",
    "vehicle.time",
    "engine.status",
    "driving.shiftIndicator",
    "hmi.graphicalContext"
};

void handleCds(int prop, const bmw::BasicString<unsigned short>& value) {
    char text[512];
    narrow(value.raw(), text, sizeof text);
    if ((unsigned)prop < sizeof(g_seen) && !g_seen[prop]) {
        g_seen[prop] = 1;
        plog("CDS %s = %s", kPropNames[prop], text);
    }
    double a = 0, b = 0, c = 0, d = 0;
    bool ok = false;

    pthread_mutex_lock(&g_shm_mutex);
    shm_begin();
    En2State* s = g_shm;
    if (!s) {
        pthread_mutex_unlock(&g_shm_mutex);
        return;
    }

    switch (prop) {
    case P_RPM:
        ok = numField(text, "RPMSpeed", &a) && inRange(a, 0, 12000);
        if (ok) SET_I(rpm, (int)a, EN2_V_RPM); else CLR(EN2_V_RPM);
        break;
    case P_TORQUE:
        ok = numField(text, "torque", &a) && inRange(a, -1000, 2000);
        if (ok) SET_I(torque, (int)a, EN2_V_TORQUE); else CLR(EN2_V_TORQUE);
        break;
    case P_TEMP: {
        double coolant = 0, oil = 0;
        bool okc = numField(text, "engine", &coolant) && inRange(coolant, -40, 200);
        bool oko = numField(text, "oil", &oil) && inRange(oil, -40, 250);
        if (okc) SET_I(coolant, (int)coolant, EN2_V_COOLANT); else CLR(EN2_V_COOLANT);
        if (oko && okc && oil == 0 && coolant > 30) oko = false;
        if (oko) SET_I(oil, (int)oil, EN2_V_OIL); else CLR(EN2_V_OIL);
        break;
    }
    case P_PEDAL: {
        double p = 0, e = 0;
        if (numField(text, "position", &p) && inRange(p, 0, 1000)) SET_I(pedal, (int)p, EN2_V_PEDAL);
        else CLR(EN2_V_PEDAL);
        if (numField(text, "ecoPosition", &e) && inRange(e, 0, 1000)) SET_I(pedal_eco, (int)e, EN2_V_PEDAL_ECO);
        else CLR(EN2_V_PEDAL_ECO);
        break;
    }
    case P_GEAR:
        ok = numField(text, "gear", &a) && inRange(a, 0, 30);
        if (ok) SET_I(gear, (int)a, EN2_V_GEAR); else CLR(EN2_V_GEAR);
        break;
    case P_SPEED:
        ok = numField(text, "speedActual", &a) && inRange(a, 0, 500);
        if (ok) SET_I(speed_actual, (int)a, EN2_V_SPEED); else CLR(EN2_V_SPEED);
        break;
    case P_SPEED_DISP:
        ok = numField(text, "speedDisplayed", &a) && inRange(a, 0, 500);
        if (ok) SET_I(speed_displayed, (int)a, EN2_V_SPEED_DISP); else CLR(EN2_V_SPEED_DISP);
        break;
    case P_ACCEL: {
        double lat = 0, lon = 0;
        bool okl = numField(text, "lateral", &lat) && inRange(lat, -30, 30);
        bool okn = numField(text, "longitudinal", &lon) && inRange(lon, -30, 30);
        if (okl) { s->accel_lat = (float)lat; s->valid_mask |= EN2_V_ACCEL_LAT; } else CLR(EN2_V_ACCEL_LAT);
        if (okn) { s->accel_lon = (float)lon; s->valid_mask |= EN2_V_ACCEL_LON; } else CLR(EN2_V_ACCEL_LON);
        break;
    }
    case P_BRAKE:
        ok = numField(text, "brakeContact", &a) && inRange(a, 0, 1000);
        if (ok) SET_I(brake, (int)a, EN2_V_BRAKE); else CLR(EN2_V_BRAKE);
        break;
    case P_STEER: {
        double err = 0, angle = 0, speed = 0;
        bool bad = numField(text, "error", &err) && err != 0;
        bool oka = !bad && numField(text, "angle", &angle) && inRange(angle, -1000, 1000);
        bool oks = !bad && numField(text, "speed", &speed) && inRange(speed, -1000, 1000);
        if (oka) { s->steer_angle = (float)angle; s->valid_mask |= EN2_V_STEER; } else CLR(EN2_V_STEER);
        if (oks) { s->steer_speed = (float)speed; s->valid_mask |= EN2_V_STEER_SPEED; } else CLR(EN2_V_STEER_SPEED);
        break;
    }
    case P_DSC:
        ok = numField(text, "DSCActive", &a) && inRange(a, 0, 10);
        if (ok) SET_I(dsc_active, (int)a, EN2_V_DSC); else CLR(EN2_V_DSC);
        break;
    case P_STARTSTOP:
        ok = numField(text, "startStopStatus", &a) && inRange(a, 0, 65535);
        if (ok) SET_I(start_stop_status, (int)a, EN2_V_STARTSTOP); else CLR(EN2_V_STARTSTOP);
        break;
    case P_KEY: {
        double t = 0, v = 0, t30 = 0;
        bool okt = numField(text, "terminalStatus", &t) && inRange(t, -100, 100);
        bool okv = numField(text, "vehicleConditionStatus", &v) && inRange(v, -100, 100);
        bool ok30 = numField(text, "terminalStatus30b", &t30) && inRange(t30, -100, 100);
        if (okt) {
            s->terminal_status = (int32_t)t;
            s->valid_mask |= EN2_V_KEY;
            /* Observed on the car: terminalStatus 6 when off, 10/13 with ignition on. */
            int on = ((int)t >= 10);
            if (g_ign_on >= 0 && on && !g_ign_on) {
                maximaClear(s);
                plog("new ignition cycle: terminalStatus=%d, maxima reset", (int)t);
            }
            g_ign_on = on;
        } else {
            CLR(EN2_V_KEY);
        }
        if (okv) s->vehicle_condition = (int32_t)v;
        if (ok30) s->terminal_status_30b = (int32_t)t30;
        break;
    }
    case P_TIME: {
        double hour = 0, minute = 0, second = 0, date = 0, month = 0, weekday = 0, year = 0;
        bool okall = numField(text, "hour", &hour) && numField(text, "minute", &minute) &&
                     numField(text, "second", &second) && numField(text, "date", &date) &&
                     numField(text, "month", &month) && numField(text, "weekday", &weekday) &&
                     numField(text, "year", &year) && inRange(hour, 0, 23) && inRange(minute, 0, 59) &&
                     inRange(second, 0, 60) && inRange(date, 1, 31) && inRange(month, 1, 12) &&
                     inRange(year, 2000, 2100);
        if (okall) {
            s->time_hour = (int32_t)hour;
            s->time_minute = (int32_t)minute;
            s->time_second = (int32_t)second;
            s->time_date = (int32_t)date;
            s->time_month = (int32_t)month;
            s->time_weekday = (int32_t)weekday;
            s->time_year = (int32_t)year;
            s->valid_mask |= EN2_V_TIME;
        } else {
            CLR(EN2_V_TIME);
        }
        break;
    }
    case P_ENGINE_STATUS:
        ok = numField(text, "status", &a) && inRange(a, 0, 10);
        if (ok) SET_I(engine_status, (int)a, EN2_V_ENGINE_STATUS); else CLR(EN2_V_ENGINE_STATUS);
        break;
    case P_SHIFT:
        ok = numField(text, "shiftIndicator", &a) && inRange(a, 0, 255);
        if (ok) SET_I(shift_indicator, (int)a, EN2_V_SHIFT); else CLR(EN2_V_SHIFT);
        break;
    case P_GRAPHIC: {
        char title[96], app[16];
        title[0] = 0;
        app[0] = 0;
        strField(text, "menuTitle", title, sizeof title);
        strField(text, "appType", app, sizeof app);
        if (g_hud_active) {
            int mine = (title[0] && strcmp(title, "EN2 INFO") == 0);
            if (mine) {
                g_hud_title_seen = 1;
            } else if (g_hud_title_seen || (app[0] && strcmp(app, "4") != 0)) {
                int f = open(kStopFile, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
                if (f >= 0) close(f);
                plog("HUD stop by graphicalContext: title='%s' app='%s'", title, app);
                g_hud_active = 0;
                g_hud_title_seen = 0;
            }
        }
        break;
    }
    default:
        break;
    }

    maximaUpdate(s);
    shm_end();
    pthread_mutex_unlock(&g_shm_mutex);
}

typedef bool (*CdsStub)(void*, const bmw::BasicString<unsigned short>&);
template <int P>
bool onCds(void* /*app*/, const bmw::BasicString<unsigned short>& v) {
    handleCds(P, v);
    return true;
}
const CdsStub kStubs[P_COUNT] = {
    &onCds<0>, &onCds<1>, &onCds<2>, &onCds<3>, &onCds<4>, &onCds<5>, &onCds<6>, &onCds<7>,
    &onCds<8>, &onCds<9>, &onCds<10>, &onCds<11>, &onCds<12>, &onCds<13>, &onCds<14>, &onCds<15>,
    &onCds<16>
};

// ---- bmw::Runnable stand-in (same technique as GaugeApp / NBT-AAD) -------------------------------
struct StandInRunnable {
    void** vptr;
};
void runnableNoop(void*) {}

void initRunnable(StandInRunnable& r, void** vtbl, void (*run)(void*)) {
    void** base = reinterpret_cast<void**>(dlsym(RTLD_DEFAULT, "_ZTVN3bmw8RunnableE"));
    if (base) memcpy(vtbl, base, 5 * sizeof(void*));
    else { vtbl[0] = NULL; vtbl[1] = NULL; }
    vtbl[2] = reinterpret_cast<void*>(&runnableNoop);
    vtbl[3] = reinterpret_cast<void*>(&runnableNoop);
    vtbl[4] = reinterpret_cast<void*>(run);
    r.vptr = vtbl + 2;
}

StandInRunnable g_subRunnable;
void* g_subVtbl[5];

void subscribeRun(void* /*self*/) {
    bmw::PluginApp* app = g_app;
    if (!app) return;
    updateSettingsModels(app);
    for (int p = 0; p < P_COUNT; ++p) {
        bmw::BasicString<char> name(kPropNames[p]);
        bmw::CdsDelegate d;
        d.object = app;
        d.stub = kStubs[p];
        app->cdsAddPropertyChangedEventHandler(name, 0, d);
    }
    plog("registered %d CDS properties", (int)P_COUNT);
}

// ---- actions -------------------------------------------------------------------------------------
typedef bool (*ActionStub)(void*, const bmw::Parcel&);
void addAction(bmw::PluginApp* self, unsigned action, ActionStub stub) {
    bmw::ActionDelegate d;
    d.object = self;
    d.stub = stub;
    self->addHandler(action, d);
}

bool pidAlive(pid_t p) {
    if (p <= 0) return false;
    if (kill(p, 0) == 0) return true;
    return errno == EPERM;
}

pid_t readPidFile() {
    int fd = open(kPidFile, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    char buf[32];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return 0;
    buf[n] = 0;
    return (pid_t)atoi(buf);
}

bool onEntry(void* self, const bmw::Parcel&) {
    bmw::PluginApp* app = static_cast<bmw::PluginApp*>(self);
    if (app) app->triggerEvent(51);
    return true;
}

bool onStartHud(void*, const bmw::Parcel&) {
    unlink(kStopFile);
    pid_t pid = readPidFile();
    if (pid > 0 && pidAlive(pid)) {
        plog("HUD already running pid %d", (int)pid);
        return true;
    }
    if (access("/opt/en2info/en2-hud", X_OK) != 0) {
        plog("HUD binary not installed: %s", strerror(errno));
        return true;
    }
    posix_spawn_file_actions_t fa;
    if (posix_spawn_file_actions_init(&fa) != 0) return true;
    posix_spawn_file_actions_addopen(&fa, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    char* argv[] = {const_cast<char*>("/opt/en2info/en2-hud"), NULL};
    pid_t child = 0;
    int rc = posix_spawn(&child, "/opt/en2info/en2-hud", &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) {
        plog("spawn HUD failed: %d", rc);
        return true;
    }
    g_last_hud_pid = child;
    int st = 0;
    waitpid(child, &st, WNOHANG);
    g_hud_active = 1;
    g_hud_title_seen = 1; /* started from our EN2 INFO state */
    plog("HUD spawned pid %d", (int)child);
    return true;
}

bool onStopHud(void*, const bmw::Parcel&) {
    int fd = open(kStopFile, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd >= 0) close(fd);
    pid_t pid = readPidFile();
    if (pid > 0 && pidAlive(pid)) kill(pid, SIGTERM);
    if (g_last_hud_pid > 0 && g_last_hud_pid != pid) kill(g_last_hud_pid, SIGTERM);
    g_hud_active = 0;
    g_hud_title_seen = 0;
    plog("HUD stop requested (pid %d)", (int)pid);
    return true;
}

bool onThemeAction(void*, const bmw::Parcel&) {
    g_theme = !g_theme;
    settingsSave();
    updateSettingsModels(g_app);
    plog("theme changed to %s", g_theme ? "green" : "orange");
    return true;
}

bool onLanguageAction(void*, const bmw::Parcel&) {
    g_lang = !g_lang;
    settingsSave();
    updateSettingsModels(g_app);
    plog("HUD language changed to %s", g_lang ? "en" : "zh");
    return true;
}

// ---- the plugin app -----------------------------------------------------------------------------
void* g_vtbl[2 + 34];

bool appOnInit(bmw::PluginApp* self) {
    log_open();
    plog("onInit start");
    settingsLoad();
    if (access(kSettingsPath, F_OK) != 0) settingsSave();
    plog("settings: theme=%s lang=%s", g_theme ? "green" : "orange", g_lang ? "en" : "zh");
    addAction(self, 2, &onEntry);
    addAction(self, 21, &onStartHud);
    addAction(self, 22, &onStopHud);
    addAction(self, kActionTheme, &onThemeAction);
    addAction(self, kActionLanguage, &onLanguageAction);
    bool ok = self->onInit();
    updateSettingsModels(self);
    state_open();
    initRunnable(g_subRunnable, g_subVtbl, &subscribeRun);
    if (g_app) g_app->post(reinterpret_cast<bmw::Runnable*>(&g_subRunnable), 1500);
    plog("onInit base=%d", (int)ok);
    return ok;
}

void appOnError(bmw::PluginApp* /*self*/, unsigned code, const bmw::BasicString<char>& text) {
    const char* s = text.raw();
    plog("onError %u: %s", code, s ? s : "(null)");
}

void appOnFinalize(bmw::PluginApp* self) {
    plog("onFinalize");
    if (g_hud_active) {
        int f = open(kStopFile, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
        if (f >= 0) close(f);
        g_hud_active = 0;
        g_hud_title_seen = 0;
    }
    g_app = NULL;
    self->onFinalize();
}

bmw::PluginApp* createApp(bmw::IDispatcher& dispatcher, const char* name, const bmw::Bundle& params,
                          const bmw::Bundle& config) {
    log_open();
    if (g_app) {
        plog("create: already created");
        return NULL;
    }
    void* mem = ::operator new(bmw::kPluginAppStorage);
    memset(mem, 0, bmw::kPluginAppStorage);
    bmw::PluginApp* app = new (mem) bmw::PluginApp(
        dispatcher, bmw::BasicString<char>(name ? name : kPluginName), 1, 0,
        bmw::RHMI_INTERFACE_VERSION_1, params, config);
    void** base = *reinterpret_cast<void***>(app);
    memcpy(g_vtbl, base - 2, sizeof(g_vtbl));
    g_vtbl[2 + ga::kSlotOnInit] = reinterpret_cast<void*>(&appOnInit);
    g_vtbl[2 + ga::kSlotOnError] = reinterpret_cast<void*>(&appOnError);
    g_vtbl[2 + ga::kSlotOnFinalize] = reinterpret_cast<void*>(&appOnFinalize);
    *reinterpret_cast<void***>(app) = g_vtbl + 2;
    g_app = app;
    plog("create: app %p", (void*)app);
    return app;
}

void destroyApp(void* app) {
    plog("destroy(%p)", app);
    if (!app) return;
    if (app == g_app) g_app = NULL;
    void** vt = *reinterpret_cast<void***>(app);
    reinterpret_cast<void (*)(void*)>(vt[1])(app);
}

} // namespace

extern "C" {
struct En2PluginAppInfo {
    uint16_t versionMajor;
    uint16_t versionMinor;
    const char* name;
    const char* vendor;
    uint32_t rhmiInterfaceVersion;
    bmw::PluginApp* (*create)(bmw::IDispatcher&, const char*, const bmw::Bundle&, const bmw::Bundle&);
    void (*destroy)(void*);
};
__attribute__((visibility("default"))) En2PluginAppInfo pluginAppInfo = {
    1, 0, "EN2 INFO", "En2Info", 1, &createApp, &destroyApp
};
}
