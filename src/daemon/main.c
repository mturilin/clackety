#include "../engine/engine.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop = 0;

static void handle_signal(int sig) {
    (void)sig;
    g_stop = 1;
}

typedef struct {
    char *data;
    size_t len;
    size_t cap;
} sbuf_t;

static void sb_reserve(sbuf_t *sb, size_t extra) {
    if (sb->len + extra + 1 <= sb->cap) return;
    size_t ncap = sb->cap ? sb->cap * 2 : 4096;
    while (ncap < sb->len + extra + 1) ncap *= 2;
    char *grown = (char *)realloc(sb->data, ncap);
    if (!grown) return;
    sb->data = grown;
    sb->cap = ncap;
}

static void sb_puts(sbuf_t *sb, const char *s) {
    size_t n = strlen(s);
    sb_reserve(sb, n);
    if (sb->len + n + 1 <= sb->cap) {
        memcpy(sb->data + sb->len, s, n);
        sb->len += n;
        sb->data[sb->len] = '\0';
    }
}

static void sb_printf(sbuf_t *sb, const char *fmt, ...) {
    char tmp[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n <= 0) return;
    size_t un = (size_t)n;
    if (un < sizeof(tmp)) {
        sb_reserve(sb, un);
        if (sb->len + un + 1 <= sb->cap) {
            memcpy(sb->data + sb->len, tmp, un);
            sb->len += un;
            sb->data[sb->len] = '\0';
        }
    } else {
        char *heap = (char *)malloc(un + 1);
        if (!heap) return;
        va_start(ap, fmt);
        vsnprintf(heap, un + 1, fmt, ap);
        va_end(ap);
        sb_puts(sb, heap);
        free(heap);
    }
}

static void sb_json_str(sbuf_t *sb, const char *s) {
    sb_puts(sb, "\"");
    if (s) {
        for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
            switch (*p) {
                case '"':  sb_puts(sb, "\\\""); break;
                case '\\': sb_puts(sb, "\\\\"); break;
                case '\b': sb_puts(sb, "\\b"); break;
                case '\f': sb_puts(sb, "\\f"); break;
                case '\n': sb_puts(sb, "\\n"); break;
                case '\r': sb_puts(sb, "\\r"); break;
                case '\t': sb_puts(sb, "\\t"); break;
                default:
                    if (*p < 0x20) {
                        sb_printf(sb, "\\u%04x", (unsigned)*p);
                    } else {
                        sb_reserve(sb, 1);
                        if (sb->len + 2 <= sb->cap) {
                            sb->data[sb->len++] = (char)*p;
                            sb->data[sb->len] = '\0';
                        }
                    }
                    break;
            }
        }
    }
    sb_puts(sb, "\"");
}

static const char *stem_style_name(clackety_stem_style_t st) {
    switch (st) {
        case CLACKETY_STEM_BUCKLING_SPRING: return "bucklingSpring";
        case CLACKETY_STEM_BOX:             return "box";
        case CLACKETY_STEM_TOPRE:           return "topre";
        default:                            return "cherryMX";
    }
}

static void append_status_json(clackety_engine_t *e, sbuf_t *sb) {
    clackety_status_t st;
    clackety_engine_get_status(e, &st);
    int vol = (int)llround(st.settings.volume * 100.0);
    int pitch = (int)llround(st.settings.pitch_shift * 100.0);
    int var = (int)llround(st.settings.variation * 100.0);
    int stereo = (int)llround(st.settings.stereo_width * 100.0);
    int upvol = (int)llround(st.settings.key_up_volume * 100.0);
    int eff_vol = (int)llround(st.effective_target_volume * 100.0);
    int eff_gain = (int)llround((double)st.effective_gain * 100.0);
    int sink_vol = st.sink_known ? (int)llround((double)st.sink_linear * 100.0) : -1;

    sb_printf(sb, "{\"enabled\":%s,\"packID\":", st.settings.is_enabled ? "true" : "false");
    sb_json_str(sb, st.settings.pack_id);
    sb_puts(sb, ",\"packName\":");
    sb_json_str(sb, st.active_pack_name);
    sb_puts(sb, ",\"shortName\":");
    sb_json_str(sb, st.active_pack_short);
    sb_printf(sb,
              ",\"volume\":%d,\"pitch\":%d,\"variation\":%d,\"stereo\":%d,\"keyUpVolume\":%d,"
              "\"playKeyUp\":%s,\"playModifiers\":%s,\"constantVolume\":%s,\"activeSink\":",
              vol, pitch, var, stereo, upvol,
              st.settings.play_key_up ? "true" : "false",
              st.settings.play_modifiers ? "true" : "false",
              st.settings.constant_volume ? "true" : "false");
    sb_json_str(sb, st.active_sink);
    sb_printf(sb,
              ",\"sinkVolume\":%d,\"sinkMuted\":%s,\"effectiveVolume\":%d,\"effectiveGain\":%d,\"sinkTargets\":{",
              sink_vol,
              st.sink_muted ? "true" : "false",
              eff_vol,
              eff_gain);
    for (size_t i = 0; i < st.settings.sink_target_count; i++) {
        if (i > 0) sb_puts(sb, ",");
        sb_json_str(sb, st.settings.sink_targets[i].name);
        sb_printf(sb, ":%d", (int)llround(st.settings.sink_targets[i].volume * 100.0));
    }
    sb_puts(sb, "},\"backend\":");
    sb_json_str(sb, st.backend_name);
    sb_printf(sb,
              ",\"keyboards\":%d,\"permissionDenied\":%s,\"sessionClacks\":%llu,\"activitySeq\":%llu,\"lastError\":",
              st.keyboard_count,
              st.permission_denied ? "true" : "false",
              (unsigned long long)st.session_clacks,
              (unsigned long long)st.activity_seq);
    sb_json_str(sb, st.last_error);
    sb_puts(sb, "}\n");
}

static void append_list_json(clackety_engine_t *e, sbuf_t *sb) {
    clackety_status_t st;
    clackety_engine_get_status(e, &st);
    clackety_pack_desc_t *packs = NULL;
    size_t count = clackety_engine_copy_packs(e, &packs);

    sb_puts(sb, "[");
    for (size_t i = 0; i < count; i++) {
        const clackety_pack_desc_t *p = &packs[i];
        bool active = strcmp(st.settings.pack_id, p->id) == 0;
        if (i > 0) sb_puts(sb, ",");
        sb_puts(sb, "{\"id\":");          sb_json_str(sb, p->id);
        sb_puts(sb, ",\"name\":");       sb_json_str(sb, p->name);
        sb_puts(sb, ",\"shortName\":");  sb_json_str(sb, p->short_name);
        sb_puts(sb, ",\"subtitle\":");   sb_json_str(sb, p->subtitle);
        sb_puts(sb, ",\"year\":");       sb_json_str(sb, p->year);
        sb_puts(sb, ",\"badge\":");      sb_json_str(sb, p->badge);
        sb_puts(sb, ",\"summary\":");    sb_json_str(sb, p->summary);
        sb_puts(sb, ",\"stemStyle\":");  sb_json_str(sb, stem_style_name(p->stem_style));
        sb_printf(sb, ",\"accentRGB\":[%.4f,%.4f,%.4f],\"housingRGB\":[%.4f,%.4f,%.4f],"
                      "\"isRetroIBM\":%s,\"custom\":%s,\"active\":%s}",
                  p->accent_rgb[0], p->accent_rgb[1], p->accent_rgb[2],
                  p->housing_rgb[0], p->housing_rgb[1], p->housing_rgb[2],
                  p->is_retro_ibm ? "true" : "false",
                  p->is_custom ? "true" : "false",
                  active ? "true" : "false");
    }
    sb_puts(sb, "]\n");
    free(packs);
}

static bool parse_bool_arg(const char *s) {
    return strcmp(s, "on") == 0 || strcmp(s, "true") == 0 || strcmp(s, "1") == 0;
}

static void write_all(int fd, const char *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, buf + off, len - off);
        if (w <= 0) {
            if (w < 0 && errno == EINTR) continue;
            break;
        }
        off += (size_t)w;
    }
}

static void handle_ipc_client(clackety_engine_t *e, int cfd) {
    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(cfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    char req[512];
    ssize_t n = read(cfd, req, sizeof(req) - 1);
    if (n <= 0) return;
    req[n] = '\0';
    while (n > 0 && (req[n - 1] == '\n' || req[n - 1] == '\r' || req[n - 1] == ' ')) req[--n] = '\0';

    sbuf_t resp = {0};

    if (strcmp(req, "status") == 0) {
        append_status_json(e, &resp);
    } else if (strcmp(req, "list") == 0) {
        append_list_json(e, &resp);
    } else if (strcmp(req, "toggle") == 0) {
        clackety_engine_toggle_enabled(e, true);
        append_status_json(e, &resp);
    } else if (strcmp(req, "mute") == 0) {
        clackety_engine_set_enabled(e, false, false);
        append_status_json(e, &resp);
    } else if (strcmp(req, "unmute") == 0) {
        clackety_engine_set_enabled(e, true, true);
        append_status_json(e, &resp);
    } else if (strncmp(req, "pack ", 5) == 0) {
        if (clackety_engine_select_pack(e, req + 5, true)) {
            append_status_json(e, &resp);
        } else {
            sb_puts(&resp, "{\"error\":\"pack not found\"}\n");
        }
    } else if (strcmp(req, "next") == 0) {
        clackety_engine_next_pack(e, true);
        append_status_json(e, &resp);
    } else if (strncmp(req, "remove ", 7) == 0) {
        if (clackety_engine_remove_custom_pack(e, req + 7)) {
            append_status_json(e, &resp);
        } else {
            sb_puts(&resp, "{\"error\":\"could not remove pack\"}\n");
        }
    } else if (strncmp(req, "volume ", 7) == 0) {
        const char *arg = req + 7;
        clackety_status_t st;
        clackety_engine_get_status(e, &st);
        double base = st.settings.constant_volume ? st.effective_target_volume : st.settings.volume;
        double v = (arg[0] == '+' || arg[0] == '-')
            ? base + strtod(arg, NULL) / 100.0
            : strtod(arg, NULL) / 100.0;
        clackety_engine_set_volume(e, v);
        append_status_json(e, &resp);
    } else if (strncmp(req, "constant-volume ", 16) == 0) {
        clackety_engine_set_constant_volume(e, parse_bool_arg(req + 16));
        append_status_json(e, &resp);
    } else if (strncmp(req, "sink-volume ", 12) == 0) {
        char sink_name[128] = {0};
        char val_str[32] = {0};
        if (sscanf(req + 12, "%127s %31s", sink_name, val_str) == 2) {
            if (strcmp(val_str, "clear") == 0 || strcmp(val_str, "reset") == 0) {
                (void)clackety_engine_clear_sink_target(e, sink_name);
                append_status_json(e, &resp);
            } else {
                char *end = NULL;
                double pct = strtod(val_str, &end);
                if (end > val_str && *end == '\0' && clackety_engine_set_sink_target(e, sink_name, pct / 100.0)) {
                    append_status_json(e, &resp);
                } else {
                    sb_puts(&resp, "{\"error\":\"usage: sink-volume <sink|default> <0-100|clear>\"}\n");
                }
            }
        } else {
            sb_puts(&resp, "{\"error\":\"usage: sink-volume <sink|default> <0-100|clear>\"}\n");
        }
    } else if (strncmp(req, "pitch ", 6) == 0) {
        clackety_engine_set_pitch(e, strtod(req + 6, NULL) / 100.0);
        append_status_json(e, &resp);
    } else if (strncmp(req, "variation ", 10) == 0) {
        clackety_engine_set_variation(e, strtod(req + 10, NULL) / 100.0);
        append_status_json(e, &resp);
    } else if (strncmp(req, "stereo ", 7) == 0) {
        clackety_engine_set_stereo(e, strtod(req + 7, NULL) / 100.0);
        append_status_json(e, &resp);
    } else if (strncmp(req, "keyup-volume ", 13) == 0) {
        clackety_engine_set_keyup_volume(e, strtod(req + 13, NULL) / 100.0);
        append_status_json(e, &resp);
    } else if (strncmp(req, "keyup ", 6) == 0) {
        clackety_engine_set_play_keyup(e, parse_bool_arg(req + 6));
        append_status_json(e, &resp);
    } else if (strncmp(req, "modifiers ", 10) == 0) {
        clackety_engine_set_play_modifiers(e, parse_bool_arg(req + 10));
        append_status_json(e, &resp);
    } else if (strcmp(req, "reload") == 0) {
        clackety_engine_reload_packs(e);
        append_status_json(e, &resp);
    } else if (strcmp(req, "reset") == 0) {
        clackety_engine_reset_tuning(e);
        append_status_json(e, &resp);
    } else if (strncmp(req, "suppress ", 9) == 0) {
        const char *arg = req + 9;
        char *end = NULL;
        errno = 0;
        unsigned long ms = isdigit((unsigned char)arg[0]) ? strtoul(arg, &end, 10) : 0;
        if (isdigit((unsigned char)arg[0]) && errno == 0 && end > arg && *end == '\0' && ms <= 10000) {
            clackety_engine_suppress(e, (uint32_t)ms);
            sb_printf(&resp, "{\"ok\":true,\"ms\":%lu}\n", ms);
        } else {
            sb_puts(&resp, "{\"error\":\"usage: suppress <0-10000>\"}\n");
        }
    } else if (strncmp(req, "trigger ", 8) == 0) {
        unsigned int code = 0;
        char phase_str[16] = {0};
        if (sscanf(req + 8, "%u %15s", &code, phase_str) == 2 &&
            code <= UINT16_MAX &&
            (strcmp(phase_str, "down") == 0 || strcmp(phase_str, "up") == 0)) {
            clackety_phase_t ph = (strcmp(phase_str, "up") == 0) ? CLACKETY_PHASE_UP : CLACKETY_PHASE_DOWN;
            bool played = clackety_engine_trigger_key(e, (uint16_t)code, ph);
            sb_printf(&resp, "{\"ok\":true,\"played\":%s}\n", played ? "true" : "false");
        } else {
            sb_puts(&resp, "{\"error\":\"usage: trigger <evdev-code> <down|up>\"}\n");
        }
    } else if (strncmp(req, "key ", 4) == 0) {
        unsigned int code = 0;
        char phase_str[16] = {0};
        if (sscanf(req + 4, "%u %15s", &code, phase_str) == 2) {
            clackety_phase_t ph = (strcmp(phase_str, "up") == 0) ? CLACKETY_PHASE_UP : CLACKETY_PHASE_DOWN;
            clackety_engine_preview_key(e, (uint16_t)code, ph, 0.0, 1.0f);
        }
        sb_puts(&resp, "{\"ok\":true}\n");
    } else if (strcmp(req, "test") == 0) {
        clackety_engine_play_demo(e);
        append_status_json(e, &resp);
    } else if (strcmp(req, "quit") == 0) {
        g_stop = 1;
        sb_puts(&resp, "{\"ok\":true}\n");
    } else {
        sb_puts(&resp, "{\"error\":\"unknown command\"}\n");
    }

    if (resp.data && resp.len > 0) write_all(cfd, resp.data, resp.len);
    free(resp.data);
}

static void resolve_socket_path(char *out, size_t cap) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) snprintf(out, cap, "%s/clackety.sock", rt);
    else snprintf(out, cap, "/tmp/clackety-%u.sock", (unsigned)getuid());
}

static int send_ipc_cmd(const char *msg) {
    char sock_path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    resolve_socket_path(sock_path, sizeof(sock_path));
    if (strlen(sock_path) >= sizeof(((struct sockaddr_un *)0)->sun_path)) return 1;

    signal(SIGPIPE, SIG_IGN);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return 1;

    struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        fprintf(stderr, "clacketyd: could not connect to %s: %s\n", sock_path, strerror(errno));
        close(fd);
        return 1;
    }

    write_all(fd, msg, strlen(msg));

    char reply[128];
    ssize_t n = read(fd, reply, sizeof(reply) - 1);
    close(fd);
    if (n <= 0) return 1;
    reply[n] = '\0';
    return strstr(reply, "\"ok\":true") ? 0 : 1;
}

static int send_trigger_ipc(const char *code_str, const char *phase_str) {
    if (!code_str || !isdigit((unsigned char)code_str[0]) || !phase_str ||
        (strcmp(phase_str, "down") != 0 && strcmp(phase_str, "up") != 0)) {
        fprintf(stderr, "usage: clacketyd --trigger <evdev-code> <down|up>\n");
        return 2;
    }

    char *end = NULL;
    errno = 0;
    unsigned long code = strtoul(code_str, &end, 10);
    if (errno != 0 || end == code_str || *end != '\0' || code > UINT16_MAX) {
        fprintf(stderr, "usage: clacketyd --trigger <evdev-code> <down|up>\n");
        return 2;
    }

    char msg[64];
    snprintf(msg, sizeof(msg), "trigger %lu %s\n", code, phase_str);
    return send_ipc_cmd(msg);
}

static int send_suppress_ipc(const char *ms_str) {
    if (!ms_str || !isdigit((unsigned char)ms_str[0])) {
        fprintf(stderr, "usage: clacketyd --suppress <0-10000>\n");
        return 2;
    }

    char *end = NULL;
    errno = 0;
    unsigned long ms = strtoul(ms_str, &end, 10);
    if (errno != 0 || end == ms_str || *end != '\0' || ms > 10000) {
        fprintf(stderr, "usage: clacketyd --suppress <0-10000>\n");
        return 2;
    }

    char msg[64];
    snprintf(msg, sizeof(msg), "suppress %lu\n", ms);
    return send_ipc_cmd(msg);
}

int main(int argc, char **argv) {
    const char *pack_arg = NULL;
    double vol_arg = -1.0;
    uint32_t target_frames = 64;
    bool list_only = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--trigger") == 0) {
            if (i + 2 >= argc) {
                fprintf(stderr, "usage: clacketyd --trigger <evdev-code> <down|up>\n");
                return 2;
            }
            return send_trigger_ipc(argv[i + 1], argv[i + 2]);
        } else if (strcmp(argv[i], "--suppress") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "usage: clacketyd --suppress <0-10000>\n");
                return 2;
            }
            return send_suppress_ipc(argv[i + 1]);
        } else if (strcmp(argv[i], "--pack") == 0 && i + 1 < argc) {
            pack_arg = argv[++i];
        } else if (strcmp(argv[i], "--volume") == 0 && i + 1 < argc) {
            vol_arg = strtod(argv[++i], NULL) / 100.0;
        } else if (strcmp(argv[i], "--buffer") == 0 && i + 1 < argc) {
            target_frames = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--list") == 0) {
            list_only = true;
        } else if (strcmp(argv[i], "--version") == 0 || strcmp(argv[i], "-v") == 0) {
            printf("clacketyd %s\n", CLACKETY_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            printf("usage: clacketyd [--pack <id>] [--volume <0-100>] [--buffer <frames>] [--list] [--trigger <evdev-code> <down|up>] [--suppress <0-10000>]\n");
            return 0;
        }
    }

    clackety_engine_opts_t opts = {0};
    opts.target_buffer_frames = target_frames;
    if (list_only) {
        opts.disable_audio = true;
        opts.disable_input = true;
        opts.disable_hotkey = true;
    }

    clackety_engine_t *e = clackety_engine_create(&opts);
    if (!e) {
        fprintf(stderr, "clacketyd: failed to initialize engine\n");
        return 1;
    }

    if (list_only) {
        clackety_pack_desc_t *packs = NULL;
        size_t n = clackety_engine_copy_packs(e, &packs);
        for (size_t i = 0; i < n; i++) {
            printf("%-34s  %s%s\n", packs[i].id, packs[i].name, packs[i].is_custom ? " [imported]" : "");
        }
        free(packs);
        clackety_engine_destroy(e);
        return 0;
    }

    if (pack_arg) (void)clackety_engine_select_pack(e, pack_arg, false);
    if (vol_arg >= 0.0) clackety_engine_set_volume(e, vol_arg);

    char sock_path[sizeof(((struct sockaddr_un *)0)->sun_path)];
    resolve_socket_path(sock_path, sizeof(sock_path));
    unlink(sock_path);
    int sfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd >= 0) {
        struct sockaddr_un addr;
        memset(&addr, 0, sizeof(addr));
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, sock_path, strlen(sock_path) + 1);
        if (bind(sfd, (struct sockaddr *)&addr, sizeof(addr)) == 0 && listen(sfd, 16) == 0) {
            chmod(sock_path, 0600);
        } else {
            close(sfd);
            sfd = -1;
        }
    }

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);
    signal(SIGPIPE, SIG_IGN);

    clackety_status_t st;
    clackety_engine_get_status(e, &st);
    if (st.permission_denied) {
        fprintf(stderr,
                "clacketyd: permission denied reading /dev/input/event*.\n"
                "Run: sudo usermod -aG input $USER   (then log out and back in)\n");
    } else {
        fprintf(stderr, "clacketyd: running (%s, %u frames, pack=%s, keyboards=%d, sock=%s)\n",
                st.backend_name, target_frames, st.settings.pack_id, st.keyboard_count, sock_path);
    }

    while (!g_stop) {
        if (sfd < 0) {
            usleep(250000);
            clackety_engine_tick(e);
            continue;
        }
        struct timeval tv = { .tv_sec = 0, .tv_usec = 250000 };
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(sfd, &rfds);
        int rc = select(sfd + 1, &rfds, NULL, NULL, &tv);
        if (rc > 0 && FD_ISSET(sfd, &rfds)) {
            int cfd = accept(sfd, NULL, NULL);
            if (cfd >= 0) {
                handle_ipc_client(e, cfd);
                close(cfd);
            }
        }
        clackety_engine_tick(e);
    }

    if (sfd >= 0) {
        close(sfd);
        unlink(sock_path);
    }
    clackety_engine_destroy(e);
    return 0;
}
