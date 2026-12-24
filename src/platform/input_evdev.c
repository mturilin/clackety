#ifdef __linux__

#include "platform.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_KBD_FDS 32
#define TEST_BIT(bit, arr) (((arr)[(bit) / 8] >> ((bit) % 8)) & 1)

typedef struct {
    int fd;
    bool use_ev_time;
    char path[300];
    clackety_evdev_filter_t filter;
} kbd_dev_t;

static uint64_t evdev_mono_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static uint64_t evdev_now_ns(const struct input_event *ev, bool use_ev_time) {
    if (use_ev_time) {
        return (uint64_t)ev->time.tv_sec * 1000000000ULL + (uint64_t)ev->time.tv_usec * 1000ULL;
    }
    return evdev_mono_ns();
}

struct clackety_input {
    clackety_key_cb_t cb;
    void *userdata;
    pthread_t thread;
    int wake_pipe[2];
    int inotify_fd;
    kbd_dev_t devs[MAX_KBD_FDS];
    int dev_count;
    bool started;
    _Atomic bool running;
    _Atomic int atomic_dev_count;
    _Atomic bool perm_denied;
};

static bool is_keyboard_device(int fd) {
    unsigned char ev_bits[(EV_MAX + 7) / 8] = {0};
    unsigned char key_bits[(KEY_MAX + 7) / 8] = {0};
    if (ioctl(fd, EVIOCGBIT(0, sizeof(ev_bits)), ev_bits) < 0) return false;
    if (!TEST_BIT(EV_KEY, ev_bits)) return false;
    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0) return false;
    return TEST_BIT(KEY_A, key_bits) && TEST_BIT(KEY_Z, key_bits) &&
           TEST_BIT(KEY_SPACE, key_bits) && TEST_BIT(KEY_ENTER, key_bits);
}

static void scan_keyboards(clackety_input_t *in) {
    DIR *dir = opendir("/dev/input");
    if (!dir) return;
    bool saw_eacces = false;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && in->dev_count < MAX_KBD_FDS) {
        if (strncmp(ent->d_name, "event", 5) != 0) continue;
        char path[300];
        snprintf(path, sizeof(path), "/dev/input/%s", ent->d_name);
        bool dup = false;
        for (int i = 0; i < in->dev_count; i++) {
            if (strcmp(in->devs[i].path, path) == 0) { dup = true; break; }
        }
        if (dup) continue;
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) { if (errno == EACCES || errno == EPERM) saw_eacces = true; continue; }
        if (!is_keyboard_device(fd)) { close(fd); continue; }
        int clk = CLOCK_MONOTONIC;
        in->devs[in->dev_count].fd = fd;
        in->devs[in->dev_count].use_ev_time = (ioctl(fd, EVIOCSCLOCKID, &clk) == 0);
        clackety_evdev_filter_reset(&in->devs[in->dev_count].filter);
        snprintf(in->devs[in->dev_count].path, sizeof(in->devs[in->dev_count].path), "%s", path);
        in->dev_count++;
    }
    closedir(dir);
    atomic_store(&in->atomic_dev_count, in->dev_count);
    atomic_store(&in->perm_denied, in->dev_count == 0 && saw_eacces);
}

static void remove_dev(clackety_input_t *in, int idx) {
    close(in->devs[idx].fd);
    in->devs[idx] = in->devs[in->dev_count - 1];
    in->dev_count--;
    atomic_store(&in->atomic_dev_count, in->dev_count);
}

static void *evdev_thread_main(void *arg) {
    clackety_input_t *in = (clackety_input_t *)arg;
    const uint64_t rescan_interval_ns = 60ULL * 1000000000ULL;
    scan_keyboards(in);
    uint64_t last_scan_ns = evdev_mono_ns();
    while (atomic_load(&in->running)) {
        struct pollfd pfds[MAX_KBD_FDS + 2];
        int nfds = 0;
        pfds[nfds++] = (struct pollfd){ .fd = in->wake_pipe[0], .events = POLLIN };
        int inot_slot = -1;
        if (in->inotify_fd >= 0) {
            inot_slot = nfds;
            pfds[nfds++] = (struct pollfd){ .fd = in->inotify_fd, .events = POLLIN };
        }
        int base = nfds;
        for (int i = 0; i < in->dev_count; i++) pfds[nfds++] = (struct pollfd){ .fd = in->devs[i].fd, .events = POLLIN };

        int rc = poll(pfds, (nfds_t)nfds, 2000);
        if (rc < 0) { if (errno == EINTR) continue; break; }
        if (rc == 0) {
            uint64_t now = evdev_mono_ns();
            if (in->dev_count == 0 || (now - last_scan_ns) >= rescan_interval_ns) {
                scan_keyboards(in);
                last_scan_ns = now;
            }
            continue;
        }
        if (pfds[0].revents & POLLIN) break;
        if (inot_slot >= 0 && (pfds[inot_slot].revents & POLLIN)) {
            char ibuf[1024];
            while (read(in->inotify_fd, ibuf, sizeof(ibuf)) > 0) {}
            usleep(120000);
            scan_keyboards(in);
            last_scan_ns = evdev_mono_ns();
        }
        for (int i = in->dev_count - 1; i >= 0; i--) {
            short rev = pfds[base + i].revents;
            if (rev & (POLLERR | POLLHUP | POLLNVAL)) { remove_dev(in, i); continue; }
            if (!(rev & POLLIN)) continue;
            struct input_event evs[32];
            for (;;) {
                ssize_t n = read(in->devs[i].fd, evs, sizeof(evs));
                if (n < 0) { if (errno == EAGAIN || errno == EWOULDBLOCK) break; remove_dev(in, i); break; }
                if (n == 0) break;
                size_t cnt = (size_t)n / sizeof(struct input_event);
                for (size_t k = 0; k < cnt; k++) {
                    if (evs[k].type != EV_KEY) continue;
                    uint64_t ts_ns = evdev_now_ns(&evs[k], in->devs[i].use_ev_time);
                    if (!clackety_evdev_filter_event(&in->devs[i].filter, evs[k].code, evs[k].value, ts_ns)) {
                        continue;
                    }
                    if (evs[k].value == 1) in->cb(evs[k].code, CLACKETY_PHASE_DOWN, false, 0.0, in->userdata);
                    else if (evs[k].value == 0) in->cb(evs[k].code, CLACKETY_PHASE_UP, false, 0.0, in->userdata);
                }
            }
        }
        if ((evdev_mono_ns() - last_scan_ns) >= rescan_interval_ns) {
            scan_keyboards(in);
            last_scan_ns = evdev_mono_ns();
        }
    }
    for (int i = 0; i < in->dev_count; i++) close(in->devs[i].fd);
    in->dev_count = 0;
    return NULL;
}

clackety_input_t *clackety_input_create(clackety_key_cb_t cb, void *userdata) {
    clackety_input_t *in = (clackety_input_t *)calloc(1, sizeof(*in));
    if (!in) return NULL;
    in->cb = cb;
    in->userdata = userdata;
    in->inotify_fd = -1;
    in->wake_pipe[0] = in->wake_pipe[1] = -1;
    return in;
}

bool clackety_input_refresh(clackety_input_t *in) {
    if (!in) return false;
    if (in->started) return atomic_load(&in->atomic_dev_count) > 0;
    if (pipe(in->wake_pipe) != 0) return false;
    in->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (in->inotify_fd >= 0) inotify_add_watch(in->inotify_fd, "/dev/input", IN_CREATE | IN_DELETE | IN_ATTRIB);
    atomic_store(&in->running, true);
    if (pthread_create(&in->thread, NULL, evdev_thread_main, in) != 0) return false;
    in->started = true;
    usleep(60000);
    return atomic_load(&in->atomic_dev_count) > 0;
}

bool clackety_input_is_running(clackety_input_t *in) { return in && in->started && atomic_load(&in->atomic_dev_count) > 0; }
int clackety_input_device_count(clackety_input_t *in) { return in ? atomic_load(&in->atomic_dev_count) : 0; }
bool clackety_input_permission_denied(clackety_input_t *in) { return in ? atomic_load(&in->perm_denied) : false; }
void clackety_input_reset_state(clackety_input_t *in) { (void)in; }
void clackety_input_destroy(clackety_input_t *in) {
    if (!in) return;
    if (in->started) {
        atomic_store(&in->running, false);
        char b = 1;
        if (write(in->wake_pipe[1], &b, 1) < 0) { /* best-effort wakeup */ }
        pthread_join(in->thread, NULL);
    }
    if (in->inotify_fd >= 0) close(in->inotify_fd);
    if (in->wake_pipe[0] >= 0) close(in->wake_pipe[0]);
    if (in->wake_pipe[1] >= 0) close(in->wake_pipe[1]);
    free(in);
}

/* On Linux Wayland/KDE/Hyprland, bind `clackety toggle` in KDE Shortcuts or Hyprland bindings.conf. */
clackety_hotkey_t *clackety_hotkey_create(clackety_hotkey_cb_t cb, void *userdata) { (void)cb; (void)userdata; return NULL; }
void clackety_hotkey_set_enabled(clackety_hotkey_t *hk, bool enabled) { (void)hk; (void)enabled; }
void clackety_hotkey_destroy(clackety_hotkey_t *hk) { (void)hk; }

bool clackety_platform_has_input_permission(void) { return true; }
bool clackety_platform_request_input_permission(void) { return false; }
void clackety_platform_open_input_settings(void) {}
bool clackety_platform_is_secure_input(void) { return false; }
bool clackety_platform_supports_launch_at_login(void) { return false; }
bool clackety_platform_is_launch_at_login(void) { return false; }
bool clackety_platform_set_launch_at_login(bool enabled, char *err_buf, size_t err_cap) { (void)enabled; if (err_buf && err_cap) err_buf[0] = '\0'; return false; }
bool clackety_platform_relaunch(void) { return false; }
bool clackety_platform_pick_pack_path(char *out_path, size_t out_cap) { (void)out_path; (void)out_cap; return false; }

void clackety_platform_resolve_paths(char *bundled_sounds, size_t bundled_cap,
                                     char *custom_sounds, size_t custom_cap,
                                     char *config_file, size_t config_cap) {
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";

    const char *env_sounds = getenv("CLACKETY_SOUNDS_DIR");
    struct stat st;
    if (env_sounds && env_sounds[0]) {
        snprintf(bundled_sounds, bundled_cap, "%s", env_sounds);
    } else if (stat("/usr/share/clackety/sounds", &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(bundled_sounds, bundled_cap, "/usr/share/clackety/sounds");
    } else if (stat("/usr/local/share/clackety/sounds", &st) == 0 && S_ISDIR(st.st_mode)) {
        snprintf(bundled_sounds, bundled_cap, "/usr/local/share/clackety/sounds");
    } else {
        snprintf(bundled_sounds, bundled_cap, "Resources/Sounds");
    }

    const char *xdg_data = getenv("XDG_DATA_HOME");
    if (xdg_data && xdg_data[0]) snprintf(custom_sounds, custom_cap, "%s/clackety/soundpacks", xdg_data);
    else snprintf(custom_sounds, custom_cap, "%s/.local/share/clackety/soundpacks", home);

    const char *xdg_cfg = getenv("XDG_CONFIG_HOME");
    if (xdg_cfg && xdg_cfg[0]) snprintf(config_file, config_cap, "%s/clackety/config.json", xdg_cfg);
    else snprintf(config_file, config_cap, "%s/.config/clackety/config.json", home);
}

#endif /* __linux__ */
