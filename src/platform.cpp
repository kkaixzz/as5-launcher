// AS5 system-service calls (see platform.h).
#include "platform.h"
#include <orbis/libkernel.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

// Some OpenOrbis releases declare sceSystemServiceLaunchApp as an empty stub
// "void f()", which cannot be called with arguments from C++. Bind our own
// prototype to the same exported symbol so the call compiles on every release.
extern "C" int32_t as5_launch_app(const char* titleId, const char* argv[], LncAppParam* param)
    __asm__("sceSystemServiceLaunchApp");

namespace platform {

// Real launch through the system launcher service (as in Next-Gen Launcher 1.00).
int launchTitle(const std::string& id, int32_t userId) {
    LncAppParam p;
    memset(&p, 0, sizeof(p));
    p.size = sizeof(LncAppParam);
    p.user_id = (uint32_t)userId;
    p.app_opt = 0;
    p.crash_report = 0;
    p.LaunchAppCheck_flag = LaunchApp_None;
    int r = as5_launch_app(id.c_str(), NULL, &p);
    printf("[AS5] launch %s -> 0x%08X\n", id.c_str(), (unsigned)r);
    return r;
}

std::string userName(int32_t userId) {
    char b[64];
    memset(b, 0, sizeof(b));
    if (userId < 0 || sceUserServiceGetUserName(userId, b, sizeof(b) - 1) != 0) return std::string();
    return std::string(b);
}

void clockParams(bool& h24, int& tzMin, int& dst) {
    int fmt = 0;
    tzMin = 0;
    dst = 0;
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_TIME_FORMAT, &fmt);
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_TIME_ZONE, &tzMin);
    sceSystemServiceParamGetInt(ORBIS_SYSTEM_SERVICE_PARAM_ID_SUMMERTIME, &dst);
    h24 = (fmt == 1);
}

static struct tm localNow(int tzMin, int dst) {
    time_t now = time(nullptr);
    now += (time_t)(tzMin + (dst ? 60 : 0)) * 60;
    struct tm tmv;
    memset(&tmv, 0, sizeof(tmv));
    const struct tm* g = gmtime(&now);  // single-threaded UI, so gmtime is safe here
    if (g) tmv = *g;
    return tmv;
}

std::string clockText(bool h24, int tzMin, int dst) {
    struct tm tmv = localNow(tzMin, dst);
    char b[32];
    if (h24) snprintf(b, sizeof(b), "%d:%02d", tmv.tm_hour, tmv.tm_min);
    else {
        int h = tmv.tm_hour % 12;
        if (h == 0) h = 12;
        snprintf(b, sizeof(b), "%d:%02d %s", h, tmv.tm_min, tmv.tm_hour < 12 ? "AM" : "PM");
    }
    return std::string(b);
}

std::string dateText(int tzMin, int dst) {
    static const char* days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* months[12] = { "January", "February", "March", "April", "May", "June", "July",
                                      "August", "September", "October", "November", "December" };
    struct tm tmv = localNow(tzMin, dst);
    char b[64];
    snprintf(b, sizeof(b), "%s, %s %d", days[tmv.tm_wday % 7], months[tmv.tm_mon % 12], tmv.tm_mday);
    return std::string(b);
}

const char* nativeNote() {
    return "AS5 runs as a native homebrew app. It reads installed titles from /user/app, "
           "/user/appmeta and the system app database, and starts games through the system "
           "launcher service. Downloads, network state, free disk space, trophies, the mic and "
           "real power off belong to the system and are not controlled by AS5.";
}

} // namespace platform
