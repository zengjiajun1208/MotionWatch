#include "util.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>

std::string util_strftime(const char *fmt, const struct timespec *ts) {
    time_t t = ts ? ts->tv_sec : std::time(nullptr);
    struct tm lt;
#ifdef _WIN32
    struct tm *p = std::localtime(&t);
    if (p) lt = *p;
    else std::memset(&lt, 0, sizeof(lt));
#else
    localtime_r(&t, &lt);
#endif
    char buf[256] = {0};
    std::strftime(buf, sizeof(buf), fmt, &lt);
    return std::string(buf);
}

bool util_mkdir_p(const std::string &path) {
    if (path.empty()) return false;
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur += path[i];
        if (path[i] == '/' && cur.size() > 1) {
            ::mkdir(cur.substr(0, cur.size() - 1).c_str(), 0755);
        }
    }
    struct stat st;
    if (::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return true;
    return ::mkdir(path.c_str(), 0755) == 0;
}

void util_exec_command(const char *cmd, const char *arg) {
    if (!cmd || cmd[0] == '\0') return;
    char line[512];
    if (arg) std::snprintf(line, sizeof(line), "%s %s &", cmd, arg);
    else std::snprintf(line, sizeof(line), "%s &", cmd);
    LOGI("exec: %s", line);
    int ret = std::system(line);
    (void)ret;
}

uint8_t util_clamp(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

std::string util_event_name(const char *prefix, const char *ext,
                            int event_no, int seq) {
    char buf[256];
    std::string ts = util_strftime("%Y%m%d%H%M%S", nullptr);
    std::snprintf(buf, sizeof(buf), "%s/%s-%s-e%03d-%04d%s",
                  CFG_TARGET_DIR, prefix, ts.c_str(), event_no, seq, ext);
    return std::string(buf);
}
