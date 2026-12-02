// Linux implementations of the platform functions in common.hpp. HTTPS uses the system's libcurl,
// loaded at run time, so building needs no development packages.
#include "platform_linux.hpp"
#include <cerrno>
#include <cstdlib>
#include <dlfcn.h>
#include <fcntl.h>
#include <mutex>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

std::string envString(const char *name) {
    const char *v = getenv(name);
    return v ? v : "";
}

static void makeDirs(const std::string &path) {
    for (size_t i = 1; i <= path.size(); i++)
        if (i == path.size() || path[i] == '/') mkdir(path.substr(0, i).c_str(), 0700);
}

static std::string xdgDir(const char *var, const char *fallback) {
    std::string base = envString(var);
    if (base.empty() || base[0] != '/') {
        std::string home = envString("HOME");
        if (home.empty()) {
            const passwd *p = getpwuid(getuid());
            home = p ? p->pw_dir : "/tmp";
        }
        base = home + fallback;
    }
    const std::string dir = base + "/Weather";
    makeDirs(dir);
    return dir;
}

std::string configPath() { return xdgDir("XDG_CONFIG_HOME", "/.config") + "/config.json"; }
std::string logFile(const char *name) { return xdgDir("XDG_STATE_HOME", "/.local/state") + "/" + name; }

unsigned long long fileTime(const std::string &path) {
    struct stat s;
    if (stat(path.c_str(), &s)) return 0;
    return (unsigned long long)s.st_mtim.tv_sec * 1000000000ull + (unsigned long long)s.st_mtim.tv_nsec;
}

bool readFile(const std::string &path, std::string &out) {
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    out.clear();
    char buf[8192];
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0 && out.size() < (8u << 20)) out.append(buf, (size_t)n);
    close(fd);
    return n >= 0;
}

// Written to a temporary file first so a reader never sees half a file. Mode 0600: it holds the API key.
bool writeFile(const std::string &path, const std::string &data) {
    std::string tmp = path + ".XXXXXX";
    const int fd = mkstemp(&tmp[0]);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = write(fd, data.data() + done, data.size() - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        done += (size_t)n;
    }
    const bool ok = close(fd) == 0 && done == data.size() && rename(tmp.c_str(), path.c_str()) == 0;
    if (!ok) unlink(tmp.c_str());
    return ok;
}

void appendLog(const std::string &line) {
    const std::string path = logFile("weather.log"), text = line + "\n";
    struct stat s;
    if (!stat(path.c_str(), &s) && s.st_size > (1 << 20)) rename(path.c_str(), (path + ".old").c_str());
    const int fd = open(path.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0600);
    if (fd >= 0) {
        if (write(fd, text.data(), text.size()) < 0) { /* nowhere to report it */ }
        close(fd);
    }
    if (g_debugLog && write(2, text.data(), text.size()) < 0) { /* ignore */ }
}

bool lockInstance(const char *name) {
    std::string dir = envString("XDG_RUNTIME_DIR");
    if (dir.empty()) dir = "/tmp";
    const std::string path = dir + "/" + name + "-" + std::to_string(getuid()) + ".lock";
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) return true;   // can't tell: run anyway
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) return true;   // kept open (and locked) until exit
    close(fd);
    return false;
}

// ---- HTTPS through libcurl (the values below are part of its stable ABI)
namespace {
enum {
    OPT_WRITEDATA = 10001, OPT_URL = 10002, OPT_TIMEOUT = 13, OPT_USERAGENT = 10018, OPT_HTTPHEADER = 10023,
    OPT_FOLLOWLOCATION = 52, OPT_MAXREDIRS = 68, OPT_CONNECTTIMEOUT = 78, OPT_NOSIGNAL = 99,
    OPT_ACCEPT_ENCODING = 10102, OPT_PROTOCOLS = 181, OPT_REDIR_PROTOCOLS = 182, OPT_WRITEFUNCTION = 20011,
    INFO_RESPONSE_CODE = 0x200002, PROTO_HTTPS = 2, GLOBAL_ALL = 3
};

struct Curl {
    int (*global_init)(long);
    void *(*init)();
    int (*setopt)(void *, int, ...);
    int (*perform)(void *);
    int (*getinfo)(void *, int, ...);
    void (*cleanup)(void *);
    const char *(*strerror_)(int);
    void *(*slist_append)(void *, const char *);
    void (*slist_free_all)(void *);
    bool ready = false;
};

template <class T> bool symbol(void *lib, const char *name, T &fn) {
    fn = reinterpret_cast<T>(dlsym(lib, name));
    return fn != nullptr;
}

const Curl &curl() {
    static Curl c;
    static std::once_flag once;
    std::call_once(once, [] {
        void *lib = nullptr;
        for (const char *name : {"libcurl.so.4", "libcurl-gnutls.so.4", "libcurl-nss.so.4"})
            if ((lib = dlopen(name, RTLD_NOW | RTLD_LOCAL))) break;
        c.ready = lib && symbol(lib, "curl_global_init", c.global_init) && symbol(lib, "curl_easy_init", c.init) &&
                  symbol(lib, "curl_easy_setopt", c.setopt) && symbol(lib, "curl_easy_perform", c.perform) &&
                  symbol(lib, "curl_easy_getinfo", c.getinfo) && symbol(lib, "curl_easy_cleanup", c.cleanup) &&
                  symbol(lib, "curl_easy_strerror", c.strerror_) &&
                  symbol(lib, "curl_slist_append", c.slist_append) &&
                  symbol(lib, "curl_slist_free_all", c.slist_free_all) && c.global_init(GLOBAL_ALL) == 0;
    });
    return c;
}

size_t collect(char *data, size_t size, size_t count, void *user) {
    std::string &body = *static_cast<std::string *>(user);
    if (body.size() + size * count > (8u << 20)) return 0;   // aborts the transfer
    body.append(data, size * count);
    return size * count;
}
}  // namespace

void initHttp() { curl(); }

HttpResponse httpsGet(const std::string &url, const std::vector<std::string> &headers, bool secret) {
    HttpResponse r;
    const Curl &c = curl();
    if (!c.ready) {
        r.error = "libcurl is not installed";
        return r;
    }
    if (url.compare(0, 8, "https://") != 0) {
        r.error = "bad URL";
        return r;
    }
    void *h = c.init();
    if (!h) {
        r.error = "libcurl failed to start";
        return r;
    }
    void *list = nullptr;
    for (const auto &line : headers) list = c.slist_append(list, line.c_str());
    c.setopt(h, OPT_URL, url.c_str());
    c.setopt(h, OPT_USERAGENT, "LCDWeather/1.0 (personal LCD applet)");
    if (list) c.setopt(h, OPT_HTTPHEADER, list);
    c.setopt(h, OPT_PROTOCOLS, (long)PROTO_HTTPS);
    c.setopt(h, OPT_REDIR_PROTOCOLS, (long)PROTO_HTTPS);
    c.setopt(h, OPT_FOLLOWLOCATION, secret ? 0L : 1L);   // never forward an API key
    c.setopt(h, OPT_MAXREDIRS, 5L);
    c.setopt(h, OPT_CONNECTTIMEOUT, 20L);
    c.setopt(h, OPT_TIMEOUT, 30L);
    c.setopt(h, OPT_NOSIGNAL, 1L);
    c.setopt(h, OPT_ACCEPT_ENCODING, "gzip");
    c.setopt(h, OPT_WRITEFUNCTION, &collect);
    c.setopt(h, OPT_WRITEDATA, &r.body);
    const int rc = c.perform(h);
    if (rc) {
        r.error = c.strerror_(rc);
    } else {
        long status = 0;
        c.getinfo(h, INFO_RESPONSE_CODE, &status);
        r.status = (int)status;
        if (r.status != 200) r.error = format("HTTP %d", r.status);
    }
    c.cleanup(h);
    if (list) c.slist_free_all(list);
    return r;
}
