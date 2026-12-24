#include "engine.h"
#include "../platform/platform.h"

#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MAX_CACHED_PACKS 128

struct clackety_engine {
    pthread_mutex_t mu;
    clackety_settings_t settings;
    clackety_pack_desc_t *descs;
    size_t desc_count;
    clackety_pack_t *cache[MAX_CACHED_PACKS];
    size_t cache_count;
    clackety_pack_t *active_pack;

    clackety_mixer_t *mixer;
    clackety_audio_t *audio;
    clackety_input_t *input;
    clackety_hotkey_t *hotkey;

    char bundled_dir[512];
    char custom_dir[512];
    char config_path[512];
    char last_error[256];
    char active_sink[128];
    float sink_linear;
    bool sink_muted;
    bool sink_known;
    bool is_first_launch;
    double preview_until_sec;

    _Atomic bool window_active;
    _Atomic uint64_t suppress_until_ns;
    _Atomic uint64_t session_clacks;
    _Atomic uint64_t activity_seq;
    _Atomic uint64_t fg_pressed[4]; /* 256-bit bitmap for foreground keycap feedback */
};

static uint64_t mono_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static double mono_seconds(void) {
    return (double)mono_ns() * 1e-9;
}

static bool is_key_ignored(const clackety_settings_t *s, uint16_t code) {
    if (code >= 256) return false;
    return (s->ignored_keys[code >> 6] & (1ULL << (code & 63u))) != 0;
}

static bool has_ignored_keys(const clackety_settings_t *s) {
    return (s->ignored_keys[0] | s->ignored_keys[1] |
            s->ignored_keys[2] | s->ignored_keys[3]) != 0;
}

static void mkdir_p(const char *path) {
    if (!path || !path[0]) return;
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    mkdir(tmp, 0755);
}

static void ensure_parent_dir(const char *file_path) {
    char tmp[512];
    snprintf(tmp, sizeof(tmp), "%s", file_path);
    char *slash = strrchr(tmp, '/');
    if (slash) {
        *slash = '\0';
        mkdir_p(tmp);
    }
}

static bool rm_rf_dir(const char *path) {
    DIR *d = opendir(path);
    if (!d) return unlink(path) == 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        char sub[1024];
        snprintf(sub, sizeof(sub), "%s/%s", path, ent->d_name);
        struct stat st;
        if (lstat(sub, &st) == 0 && S_ISDIR(st.st_mode)) {
            rm_rf_dir(sub);
        } else {
            unlink(sub);
        }
    }
    closedir(d);
    return rmdir(path) == 0;
}

static double resolve_target_volume_locked(const clackety_engine_t *e) {
    if (e->settings.constant_volume && e->active_sink[0]) {
        for (size_t i = 0; i < e->settings.sink_target_count; i++) {
            if (strcmp(e->settings.sink_targets[i].name, e->active_sink) == 0) {
                return e->settings.sink_targets[i].volume;
            }
        }
    }
    return e->settings.volume;
}

static float compute_effective_gain_locked(const clackety_engine_t *e) {
    double target_vol = resolve_target_volume_locked(e);
    if (!e->settings.constant_volume || !e->sink_known) {
        return clackety_volume_to_linear(target_vol);
    }
    float target_lin = clackety_cubic_to_linear(target_vol);
    return clackety_constant_volume_gain(target_lin, e->sink_linear, e->sink_muted);
}

static void update_mixer_gain_locked(clackety_engine_t *e) {
    if (e->mixer) {
        clackety_mixer_set_master_gain(e->mixer, compute_effective_gain_locked(e));
    }
}

static bool set_sink_target_locked(clackety_engine_t *e, const char *sink_name, double volume) {
    if (!sink_name || !sink_name[0]) return false;
    if (volume < 0.0) volume = 0.0;
    if (volume > 1.0) volume = 1.0;
    for (size_t i = 0; i < e->settings.sink_target_count; i++) {
        if (strcmp(e->settings.sink_targets[i].name, sink_name) == 0) {
            e->settings.sink_targets[i].volume = volume;
            return true;
        }
    }
    if (e->settings.sink_target_count >= CLACKETY_MAX_SINK_TARGETS) return false;
    clackety_sink_target_t *dst = &e->settings.sink_targets[e->settings.sink_target_count++];
    snprintf(dst->name, sizeof(dst->name), "%s", sink_name);
    dst->volume = volume;
    return true;
}

static bool clear_sink_target_locked(clackety_engine_t *e, const char *sink_name) {
    if (!sink_name || !sink_name[0]) return false;
    for (size_t i = 0; i < e->settings.sink_target_count; i++) {
        if (strcmp(e->settings.sink_targets[i].name, sink_name) == 0) {
            e->settings.sink_targets[i] = e->settings.sink_targets[e->settings.sink_target_count - 1];
            e->settings.sink_target_count--;
            return true;
        }
    }
    return false;
}

static void save_config_locked(const clackety_engine_t *e) {
    if (!e->config_path[0]) return;
    ensure_parent_dir(e->config_path);
    char tmp[530];
    snprintf(tmp, sizeof(tmp), "%s.tmp", e->config_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return;
    const clackety_settings_t *s = &e->settings;
    fprintf(f,
            "{\n"
            "  \"isEnabled\": %s,\n"
            "  \"packID\": \"%s\",\n"
            "  \"volume\": %.4f,\n"
            "  \"pitchShift\": %.4f,\n"
            "  \"variation\": %.4f,\n"
            "  \"stereoWidth\": %.4f,\n"
            "  \"keyUpVolume\": %.4f,\n"
            "  \"playKeyUp\": %s,\n"
            "  \"playModifiers\": %s,\n"
            "  \"muteInSecureInput\": %s,\n"
            "  \"globalShortcutEnabled\": %s,\n"
            "  \"constantVolume\": %s",
            s->is_enabled ? "true" : "false",
            s->pack_id,
            s->volume,
            s->pitch_shift,
            s->variation,
            s->stereo_width,
            s->key_up_volume,
            s->play_key_up ? "true" : "false",
            s->play_modifiers ? "true" : "false",
            s->mute_in_secure_input ? "true" : "false",
            s->global_shortcut_enabled ? "true" : "false",
            s->constant_volume ? "true" : "false");
    if (s->sink_target_count > 0) {
        fprintf(f, ",\n  \"sinkTargets\": {\n");
        for (size_t i = 0; i < s->sink_target_count; i++) {
            fprintf(f, "    \"%s\": %.4f%s\n",
                    s->sink_targets[i].name,
                    s->sink_targets[i].volume,
                    (i + 1 < s->sink_target_count) ? "," : "");
        }
        fprintf(f, "  }");
    }
    if (has_ignored_keys(s)) {
        fprintf(f, ",\n  \"ignoredKeys\": [");
        bool first = true;
        for (int code = 0; code < 256; code++) {
            if (is_key_ignored(s, (uint16_t)code)) {
                fprintf(f, "%s%d", first ? "" : ", ", code);
                first = false;
            }
        }
        fprintf(f, "]\n}\n");
    } else {
        fprintf(f, "\n}\n");
    }
    fclose(f);
    rename(tmp, e->config_path);
}

static bool parse_bool_field(const char *buf, const char *key, bool fallback) {
    const char *p = strstr(buf, key);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (strncmp(p, "true", 4) == 0) return true;
    if (strncmp(p, "false", 5) == 0) return false;
    return fallback;
}

static double parse_num_field(const char *buf, const char *key, double fallback) {
    const char *p = strstr(buf, key);
    if (!p) return fallback;
    p = strchr(p, ':');
    if (!p) return fallback;
    char *end = NULL;
    double v = strtod(p + 1, &end);
    return end > p + 1 ? v : fallback;
}

static void parse_sink_targets_field(const char *buf, clackety_settings_t *s) {
    s->sink_target_count = 0;
    const char *p = strstr(buf, "\"sinkTargets\"");
    if (!p) return;
    p = strchr(p, ':');
    if (!p) return;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '{') return;
    p++;
    while (*p && s->sink_target_count < CLACKETY_MAX_SINK_TARGETS) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
        if (*p == '}') break;
        if (*p != '"') break;
        p++;
        char name[128] = {0};
        size_t n = 0;
        while (*p && *p != '"' && n + 1 < sizeof(name)) {
            if (*p == '\\' && p[1]) p++;
            name[n++] = *p++;
        }
        if (*p != '"') break;
        p++;
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
        if (*p != ':') break;
        p++;
        char *end = NULL;
        double v = strtod(p, &end);
        if (end == p) break;
        p = end;
        if (name[0]) {
            if (v < 0.0) v = 0.0;
            if (v > 1.0) v = 1.0;
            snprintf(s->sink_targets[s->sink_target_count].name,
                     sizeof(s->sink_targets[s->sink_target_count].name), "%s", name);
            s->sink_targets[s->sink_target_count].volume = v;
            s->sink_target_count++;
        }
    }
}

static void parse_ignored_keys_field(const char *buf, uint64_t out[4]) {
    memset(out, 0, 4 * sizeof(uint64_t));
    const char *p = strstr(buf, "\"ignoredKeys\"");
    if (!p) return;
    p = strchr(p, ':');
    if (!p) return;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != '[') return;
    p++;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') p++;
        if (*p == ']') break;
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end == p) break;
        if (v >= 0 && v < 256) {
            out[v >> 6] |= 1ULL << (v & 63);
        }
        p = end;
    }
}

static void load_config(clackety_engine_t *e) {
    clackety_settings_default(&e->settings);
    FILE *f = fopen(e->config_path, "rb");
    if (!f) {
        e->is_first_launch = true;
        return;
    }
    e->is_first_launch = false;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = '\0';

    e->settings.is_enabled = parse_bool_field(buf, "\"isEnabled\"", true);
    e->settings.play_key_up = parse_bool_field(buf, "\"playKeyUp\"", true);
    e->settings.play_modifiers = parse_bool_field(buf, "\"playModifiers\"", true);
    e->settings.mute_in_secure_input = parse_bool_field(buf, "\"muteInSecureInput\"", true);
    e->settings.global_shortcut_enabled = parse_bool_field(buf, "\"globalShortcutEnabled\"", true);
    e->settings.constant_volume = parse_bool_field(buf, "\"constantVolume\"", false);
    e->settings.volume = parse_num_field(buf, "\"volume\"", e->settings.volume);
    e->settings.pitch_shift = parse_num_field(buf, "\"pitchShift\"", e->settings.pitch_shift);
    e->settings.variation = parse_num_field(buf, "\"variation\"", e->settings.variation);
    e->settings.stereo_width = parse_num_field(buf, "\"stereoWidth\"", e->settings.stereo_width);
    e->settings.key_up_volume = parse_num_field(buf, "\"keyUpVolume\"", e->settings.key_up_volume);

    const char *p = strstr(buf, "\"packID\"");
    if (p && (p = strchr(p, ':')) != NULL && (p = strchr(p, '"')) != NULL) {
        p++;
        const char *q = strchr(p, '"');
        if (q && (size_t)(q - p) < sizeof(e->settings.pack_id)) {
            memcpy(e->settings.pack_id, p, (size_t)(q - p));
            e->settings.pack_id[q - p] = '\0';
        }
    }
    parse_sink_targets_field(buf, &e->settings);
    parse_ignored_keys_field(buf, e->settings.ignored_keys);
    clackety_settings_clamp(&e->settings);
}

static void sync_audio_active_locked(clackety_engine_t *e) {
    if (!e->audio) return;
    bool want = e->settings.is_enabled || (mono_seconds() < e->preview_until_sec);
    clackety_audio_set_active(e->audio, want);
}

static void wake_for_preview_locked(clackety_engine_t *e, double extra_sec) {
    if (!e->audio) return;
    double until = mono_seconds() + extra_sec;
    if (until > e->preview_until_sec) e->preview_until_sec = until;
    if (!e->settings.is_enabled) {
        clackety_audio_set_active(e->audio, true);
    }
}

static void discover_locked(clackety_engine_t *e) {
    free(e->descs);
    e->descs = NULL;
    e->desc_count = 0;
    const char *dirs[2] = { e->bundled_dir, e->custom_dir };
    const bool custom[2] = { false, true };
    e->desc_count = clackety_discover_packs(dirs, custom, 2, &e->descs);
}

static bool activate_pack_locked(clackety_engine_t *e, const char *pack_id) {
    const clackety_pack_desc_t *found = NULL;
    if (pack_id && pack_id[0]) {
        for (size_t i = 0; i < e->desc_count; i++) {
            if (strcmp(e->descs[i].id, pack_id) == 0) { found = &e->descs[i]; break; }
        }
    }
    if (!found && e->desc_count > 0) found = &e->descs[0];
    if (!found) {
        e->active_pack = NULL;
        snprintf(e->last_error, sizeof(e->last_error), "No soundpacks found.");
        return false;
    }

    for (size_t i = 0; i < e->cache_count; i++) {
        if (strcmp(e->cache[i]->desc.id, found->id) == 0) {
            e->active_pack = e->cache[i];
            snprintf(e->settings.pack_id, sizeof(e->settings.pack_id), "%s", found->id);
            e->last_error[0] = '\0';
            return true;
        }
    }

    clackety_pack_t *loaded = clackety_load_pack(found);
    if (!loaded) {
        snprintf(e->last_error, sizeof(e->last_error), "Could not load soundpack: %s", found->name);
        return false;
    }
    if (e->cache_count < MAX_CACHED_PACKS) {
        e->cache[e->cache_count++] = loaded;
    }
    e->active_pack = loaded;
    snprintf(e->settings.pack_id, sizeof(e->settings.pack_id), "%s", found->id);
    e->last_error[0] = '\0';
    return true;
}

static void preview_locked(clackety_engine_t *e, uint16_t code, clackety_phase_t phase, double delay_sec, float vel) {
    if (!e->active_pack || resolve_target_volume_locked(e) <= 0.0001) return;
    if (phase == CLACKETY_PHASE_UP && (!e->settings.play_key_up || e->settings.key_up_volume <= 0.0001)) return;
    wake_for_preview_locked(e, delay_sec + 1.5);
    clackety_settings_t s = e->settings;
    s.is_enabled = true;
    (void)clackety_mixer_trigger(e->mixer, e->active_pack, code, phase, &s, delay_sec, vel);
    if (phase == CLACKETY_PHASE_DOWN) {
        atomic_fetch_add_explicit(&e->activity_seq, 1, memory_order_relaxed);
    }
}

static void set_fg_key(clackety_engine_t *e, uint16_t code, bool down) {
    if (code >= 256) return;
    uint64_t bit = 1ULL << (code & 63u);
    if (down) atomic_fetch_or_explicit(&e->fg_pressed[code >> 6], bit, memory_order_relaxed);
    else atomic_fetch_and_explicit(&e->fg_pressed[code >> 6], ~bit, memory_order_relaxed);
}

static bool trigger_key_common(clackety_engine_t *e, uint16_t evdev_code, clackety_phase_t phase,
                               bool is_secure, double delay_sec, bool from_input) {
    pthread_mutex_lock(&e->mu);
    clackety_settings_t s = e->settings;
    double eff_vol = resolve_target_volume_locked(e);
    const clackety_pack_t *pack = e->active_pack;
    pthread_mutex_unlock(&e->mu);

    bool suppressed = false;
    if (from_input) {
        uint64_t until_ns = atomic_load_explicit(&e->suppress_until_ns, memory_order_relaxed);
        if (until_ns > 0 && mono_ns() < until_ns) suppressed = true;
        if (is_key_ignored(&s, evdev_code)) suppressed = true;
    }

    bool played = false;
    if (!suppressed && s.is_enabled && pack && eff_vol > 0.0001) {
        bool blocked_secure = is_secure && s.mute_in_secure_input;
        bool skip_up = (phase == CLACKETY_PHASE_UP) && (!s.play_key_up || s.key_up_volume <= 0.0001);
        bool skip_mod = (!s.play_modifiers) && clackety_evdev_is_modifier(evdev_code);
        if (!blocked_secure && !skip_up && !skip_mod) {
            played = clackety_mixer_trigger(e->mixer, pack, evdev_code, phase, &s, delay_sec, 1.0f);
        }
    }

    if (!is_secure && atomic_load_explicit(&e->window_active, memory_order_relaxed)) {
        if (delay_sec <= 0.0) set_fg_key(e, evdev_code, phase == CLACKETY_PHASE_DOWN);
    }
    if (played && phase == CLACKETY_PHASE_DOWN && !is_secure) {
        atomic_fetch_add_explicit(&e->session_clacks, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&e->activity_seq, 1, memory_order_relaxed);
    }
    return played;
}

static void on_platform_key(uint16_t evdev_code, clackety_phase_t phase,
                            bool is_secure, double delay_sec, void *userdata) {
    (void)trigger_key_common((clackety_engine_t *)userdata, evdev_code, phase, is_secure, delay_sec, true);
}

bool clackety_engine_trigger_key(clackety_engine_t *e, uint16_t evdev_code, clackety_phase_t phase) {
    if (!e) return false;
    return trigger_key_common(e, evdev_code, phase, clackety_platform_is_secure_input(), 0.0, false);
}

void clackety_engine_suppress(clackety_engine_t *e, uint32_t duration_ms) {
    if (!e) return;
    if (duration_ms == 0) {
        atomic_store_explicit(&e->suppress_until_ns, 0, memory_order_relaxed);
        return;
    }
    if (duration_ms > 10000) duration_ms = 10000;
    uint64_t until = mono_ns() + (uint64_t)duration_ms * 1000000ULL;
    atomic_store_explicit(&e->suppress_until_ns, until, memory_order_relaxed);
}

bool clackety_engine_is_suppressed(clackety_engine_t *e) {
    if (!e) return false;
    uint64_t until = atomic_load_explicit(&e->suppress_until_ns, memory_order_relaxed);
    return until > 0 && mono_ns() < until;
}

static void on_platform_hotkey(void *userdata) {
    clackety_engine_t *e = (clackety_engine_t *)userdata;
    clackety_engine_toggle_enabled(e, true);
}

static void on_audio_error(const char *msg, void *userdata) {
    clackety_engine_t *e = (clackety_engine_t *)userdata;
    pthread_mutex_lock(&e->mu);
    if (msg && msg[0]) snprintf(e->last_error, sizeof(e->last_error), "%s", msg);
    else e->last_error[0] = '\0';
    pthread_mutex_unlock(&e->mu);
}

static void on_platform_sink(const char *sink_name, float linear_volume, bool muted, void *userdata) {
    clackety_engine_t *e = (clackety_engine_t *)userdata;
    clackety_engine_set_sink_state(e, sink_name, linear_volume, muted);
}

clackety_engine_t *clackety_engine_create(const clackety_engine_opts_t *opts) {
    clackety_engine_t *e = (clackety_engine_t *)calloc(1, sizeof(*e));
    if (!e) return NULL;
    pthread_mutex_init(&e->mu, NULL);

    if (!(opts && opts->bundled_sounds_override && opts->custom_sounds_override && opts->config_path_override)) {
        clackety_platform_resolve_paths(
            e->bundled_dir, sizeof(e->bundled_dir),
            e->custom_dir, sizeof(e->custom_dir),
            e->config_path, sizeof(e->config_path)
        );
    }
    if (opts && opts->bundled_sounds_override) snprintf(e->bundled_dir, sizeof(e->bundled_dir), "%s", opts->bundled_sounds_override);
    if (opts && opts->custom_sounds_override) snprintf(e->custom_dir, sizeof(e->custom_dir), "%s", opts->custom_sounds_override);
    if (opts && opts->config_path_override) snprintf(e->config_path, sizeof(e->config_path), "%s", opts->config_path_override);

    mkdir_p(e->custom_dir);
    load_config(e);
    discover_locked(e);
    activate_pack_locked(e, e->settings.pack_id);
    if (e->is_first_launch) save_config_locked(e);

    e->mixer = clackety_mixer_create(48000.0, clackety_settings_linear_gain(&e->settings));

    uint32_t frames = (opts && opts->target_buffer_frames > 0) ? opts->target_buffer_frames : 64;
    if (!opts || !opts->disable_audio) {
        e->audio = clackety_audio_start(e->mixer, frames, on_audio_error, e);
        if (e->audio) {
            clackety_audio_set_sink_callback(e->audio, on_platform_sink, e);
            clackety_audio_set_active(e->audio, e->settings.is_enabled);
        }
    }
    if (!opts || !opts->disable_input) {
        e->input = clackety_input_create(on_platform_key, e);
        if (e->input) (void)clackety_input_refresh(e->input);
    }
    if (!opts || !opts->disable_hotkey) {
        e->hotkey = clackety_hotkey_create(on_platform_hotkey, e);
        if (e->hotkey) clackety_hotkey_set_enabled(e->hotkey, e->settings.global_shortcut_enabled);
    }
    return e;
}

void clackety_engine_destroy(clackety_engine_t *e) {
    if (!e) return;
    if (e->hotkey) clackety_hotkey_destroy(e->hotkey);
    if (e->input) clackety_input_destroy(e->input);
    if (e->audio) clackety_audio_stop(e->audio);
    if (e->mixer) clackety_mixer_destroy(e->mixer);
    for (size_t i = 0; i < e->cache_count; i++) clackety_free_pack(e->cache[i]);
    free(e->descs);
    pthread_mutex_destroy(&e->mu);
    free(e);
}

void clackety_engine_get_status(clackety_engine_t *e, clackety_status_t *out) {
    if (!e || !out) return;
    memset(out, 0, sizeof(*out));
    pthread_mutex_lock(&e->mu);
    out->settings = e->settings;
    if (e->active_pack) {
        snprintf(out->active_pack_name, sizeof(out->active_pack_name), "%s", e->active_pack->desc.name);
        snprintf(out->active_pack_short, sizeof(out->active_pack_short), "%s", e->active_pack->desc.short_name);
    } else {
        snprintf(out->active_pack_name, sizeof(out->active_pack_name), "None");
        snprintf(out->active_pack_short, sizeof(out->active_pack_short), "None");
    }
    snprintf(out->last_error, sizeof(out->last_error), "%s", e->last_error);
    out->is_first_launch = e->is_first_launch;
    snprintf(out->active_sink, sizeof(out->active_sink), "%s", e->active_sink);
    out->sink_linear = e->sink_linear;
    out->sink_muted = e->sink_muted;
    out->sink_known = e->sink_known;
    out->effective_target_volume = resolve_target_volume_locked(e);
    out->effective_gain = compute_effective_gain_locked(e);
    pthread_mutex_unlock(&e->mu);

    snprintf(out->backend_name, sizeof(out->backend_name), "%s", clackety_audio_backend_name());
    out->input_running = e->input ? clackety_input_is_running(e->input) : false;
    out->permission_denied = e->input ? clackety_input_permission_denied(e->input) : !clackety_platform_has_input_permission();
    out->keyboard_count = e->input ? clackety_input_device_count(e->input) : 0;
    out->secure_input_active = clackety_platform_is_secure_input();
    out->session_clacks = atomic_load_explicit(&e->session_clacks, memory_order_relaxed);
    out->activity_seq = atomic_load_explicit(&e->activity_seq, memory_order_relaxed);
}

size_t clackety_engine_copy_packs(clackety_engine_t *e, clackety_pack_desc_t **out_list) {
    if (!e || !out_list) return 0;
    pthread_mutex_lock(&e->mu);
    size_t n = e->desc_count;
    clackety_pack_desc_t *copy = NULL;
    if (n > 0) {
        copy = (clackety_pack_desc_t *)malloc(n * sizeof(clackety_pack_desc_t));
        if (copy) memcpy(copy, e->descs, n * sizeof(clackety_pack_desc_t));
        else n = 0;
    }
    pthread_mutex_unlock(&e->mu);
    *out_list = copy;
    return n;
}

const char *clackety_engine_custom_dir(clackety_engine_t *e) {
    return e ? e->custom_dir : "";
}

bool clackety_engine_reload_packs(clackety_engine_t *e) {
    if (!e) return false;
    pthread_mutex_lock(&e->mu);
    discover_locked(e);
    bool ok = activate_pack_locked(e, e->settings.pack_id);
    pthread_mutex_unlock(&e->mu);
    return ok;
}

bool clackety_engine_select_pack(clackety_engine_t *e, const char *pack_id, bool preview) {
    if (!e || !pack_id) return false;
    pthread_mutex_lock(&e->mu);
    bool ok = activate_pack_locked(e, pack_id);
    if (ok) {
        save_config_locked(e);
        if (preview) {
            preview_locked(e, 33, CLACKETY_PHASE_DOWN, 0.0, 1.0f);
            preview_locked(e, 33, CLACKETY_PHASE_UP, 0.072, 1.0f);
        }
    }
    pthread_mutex_unlock(&e->mu);
    return ok;
}

bool clackety_engine_next_pack(clackety_engine_t *e, bool preview) {
    if (!e) return false;
    pthread_mutex_lock(&e->mu);
    if (e->desc_count == 0) { pthread_mutex_unlock(&e->mu); return false; }
    size_t cur = 0;
    for (size_t i = 0; i < e->desc_count; i++) {
        if (e->active_pack && strcmp(e->descs[i].id, e->active_pack->desc.id) == 0) { cur = i; break; }
    }
    size_t next = (cur + 1) % e->desc_count;
    bool ok = activate_pack_locked(e, e->descs[next].id);
    if (ok) {
        save_config_locked(e);
        if (preview) {
            preview_locked(e, 33, CLACKETY_PHASE_DOWN, 0.0, 1.0f);
            preview_locked(e, 33, CLACKETY_PHASE_UP, 0.072, 1.0f);
        }
    }
    pthread_mutex_unlock(&e->mu);
    return ok;
}

bool clackety_engine_remove_custom_pack(clackety_engine_t *e, const char *pack_id) {
    if (!e || !pack_id) return false;
    pthread_mutex_lock(&e->mu);
    char target_dir[512] = {0};
    for (size_t i = 0; i < e->desc_count; i++) {
        if (e->descs[i].is_custom && strcmp(e->descs[i].id, pack_id) == 0) {
            snprintf(target_dir, sizeof(target_dir), "%s", e->descs[i].dir_path);
            break;
        }
    }
    size_t root_len = strlen(e->custom_dir);
    bool removed = false;
    if (target_dir[0] && root_len > 0 &&
        strncmp(target_dir, e->custom_dir, root_len) == 0 &&
        target_dir[root_len] == '/' &&
        strstr(target_dir, "..") == NULL) {
        /* Note: keep any cached PCM buffer allocated in e->cache until exit so in-flight
         * audio voices never dereference freed memory. */
        removed = rm_rf_dir(target_dir);
        if (removed) {
            discover_locked(e);
            if (strcmp(e->settings.pack_id, pack_id) == 0) {
                activate_pack_locked(e, CLACKETY_DEFAULT_PACK);
                save_config_locked(e);
            }
        }
    }
    pthread_mutex_unlock(&e->mu);
    return removed;
}

void clackety_engine_set_enabled(clackety_engine_t *e, bool enabled, bool preview) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.is_enabled = enabled;
    if (!enabled) {
        e->preview_until_sec = 0.0;
        clackety_mixer_stop_all(e->mixer);
    }
    sync_audio_active_locked(e);
    if (enabled && preview) {
        preview_locked(e, 37, CLACKETY_PHASE_DOWN, 0.0, 0.9f);
        preview_locked(e, 37, CLACKETY_PHASE_UP, 0.062, 0.9f);
    }
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_toggle_enabled(clackety_engine_t *e, bool preview) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    bool next = !e->settings.is_enabled;
    pthread_mutex_unlock(&e->mu);
    clackety_engine_set_enabled(e, next, preview);
}

void clackety_engine_set_volume(clackety_engine_t *e, double v) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    if (e->settings.constant_volume && e->active_sink[0]) {
        (void)set_sink_target_locked(e, e->active_sink, v);
    } else {
        e->settings.volume = v;
        clackety_settings_clamp(&e->settings);
    }
    update_mixer_gain_locked(e);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_pitch(clackety_engine_t *e, double v) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.pitch_shift = v;
    clackety_settings_clamp(&e->settings);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_variation(clackety_engine_t *e, double v) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.variation = v;
    clackety_settings_clamp(&e->settings);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_stereo(clackety_engine_t *e, double v) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.stereo_width = v;
    clackety_settings_clamp(&e->settings);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_keyup_volume(clackety_engine_t *e, double v) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.key_up_volume = v;
    clackety_settings_clamp(&e->settings);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_play_keyup(clackety_engine_t *e, bool on) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.play_key_up = on;
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_play_modifiers(clackety_engine_t *e, bool on) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.play_modifiers = on;
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_mute_secure(clackety_engine_t *e, bool on) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.mute_in_secure_input = on;
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_global_shortcut(clackety_engine_t *e, bool on) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.global_shortcut_enabled = on;
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
    if (e->hotkey) clackety_hotkey_set_enabled(e->hotkey, on);
}

void clackety_engine_set_constant_volume(clackety_engine_t *e, bool on) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->settings.constant_volume = on;
    update_mixer_gain_locked(e);
    save_config_locked(e);
    pthread_mutex_unlock(&e->mu);
}

bool clackety_engine_set_sink_target(clackety_engine_t *e, const char *sink_name, double volume) {
    if (!e || !sink_name || !sink_name[0]) return false;
    pthread_mutex_lock(&e->mu);
    const char *target = (strcmp(sink_name, "default") == 0) ? e->active_sink : sink_name;
    bool ok = set_sink_target_locked(e, target, volume);
    if (ok) {
        update_mixer_gain_locked(e);
        save_config_locked(e);
    }
    pthread_mutex_unlock(&e->mu);
    return ok;
}

bool clackety_engine_clear_sink_target(clackety_engine_t *e, const char *sink_name) {
    if (!e || !sink_name || !sink_name[0]) return false;
    pthread_mutex_lock(&e->mu);
    const char *target = (strcmp(sink_name, "default") == 0) ? e->active_sink : sink_name;
    bool ok = clear_sink_target_locked(e, target);
    if (ok) {
        update_mixer_gain_locked(e);
        save_config_locked(e);
    }
    pthread_mutex_unlock(&e->mu);
    return ok;
}

void clackety_engine_set_sink_state(clackety_engine_t *e, const char *sink_name,
                                    float linear_volume, bool muted) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    if (sink_name && sink_name[0]) {
        if (strcmp(e->active_sink, sink_name) != 0) {
            snprintf(e->active_sink, sizeof(e->active_sink), "%s", sink_name);
            if (linear_volume < 0.0f) e->sink_known = false;
        }
    }
    if (linear_volume >= 0.0f) {
        e->sink_linear = linear_volume;
        e->sink_known = true;
    }
    e->sink_muted = muted;
    update_mixer_gain_locked(e);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_reset_tuning(clackety_engine_t *e) {
    if (!e) return;
    clackety_settings_t def;
    clackety_settings_default(&def);
    pthread_mutex_lock(&e->mu);
    e->settings.pitch_shift = def.pitch_shift;
    e->settings.variation = def.variation;
    e->settings.stereo_width = def.stereo_width;
    e->settings.key_up_volume = def.key_up_volume;
    e->settings.play_key_up = def.play_key_up;
    e->settings.play_modifiers = def.play_modifiers;
    save_config_locked(e);
    preview_locked(e, 33, CLACKETY_PHASE_DOWN, 0.0, 1.0f);
    preview_locked(e, 33, CLACKETY_PHASE_UP, 0.070, 1.0f);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_preview_key(clackety_engine_t *e, uint16_t evdev_code,
                                 clackety_phase_t phase, double delay_seconds, float velocity) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    preview_locked(e, evdev_code, phase, delay_seconds, velocity);
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_play_demo(clackety_engine_t *e) {
    if (!e) return;
    static const struct { uint16_t code; double hold; double gap; float vel; } seq[] = {
        {20, 0.062, 0.102, 0.98f}, /* t */
        {35, 0.058, 0.090, 0.96f}, /* h */
        {18, 0.060, 0.108, 1.00f}, /* e */
        {57, 0.076, 0.148, 1.02f}, /* space */
        {16, 0.062, 0.102, 0.97f}, /* q */
        {22, 0.056, 0.088, 0.95f}, /* u */
        {23, 0.058, 0.092, 0.99f}, /* i */
        {46, 0.060, 0.096, 1.00f}, /* c */
        {37, 0.064, 0.126, 1.02f}, /* k */
        {57, 0.074, 0.152, 1.03f}, /* space */
        {30, 0.058, 0.086, 0.97f}, /* a */
        {31, 0.056, 0.084, 0.99f}, /* s */
        {32, 0.058, 0.086, 1.00f}, /* d */
        {33, 0.064, 0.155, 1.02f}, /* f */
        {14, 0.066, 0.148, 0.98f}, /* backspace */
        {33, 0.064, 0.165, 1.00f}, /* f */
        {28, 0.088, 0.240, 1.04f}, /* enter */
    };
    pthread_mutex_lock(&e->mu);
    double t = 0.0;
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        preview_locked(e, seq[i].code, CLACKETY_PHASE_DOWN, t, seq[i].vel);
        preview_locked(e, seq[i].code, CLACKETY_PHASE_UP, t + seq[i].hold, seq[i].vel);
        t += seq[i].gap;
    }
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_inject_local_key(clackety_engine_t *e, uint16_t evdev_code, clackety_phase_t phase) {
    if (!e) return;
    set_fg_key(e, evdev_code, phase == CLACKETY_PHASE_DOWN);
    if (e->input && clackety_input_is_running(e->input)) {
        return; /* Global capture already triggered audio. */
    }
    on_platform_key(evdev_code, phase, clackety_platform_is_secure_input(), 0.0, e);
}

void clackety_engine_tick(clackety_engine_t *e) {
    if (!e) return;
    if (e->input && !clackety_input_is_running(e->input)) {
        (void)clackety_input_refresh(e->input);
    }
    pthread_mutex_lock(&e->mu);
    if (!e->settings.is_enabled && e->preview_until_sec > 0.0 && mono_seconds() >= e->preview_until_sec) {
        e->preview_until_sec = 0.0;
        sync_audio_active_locked(e);
    }
    pthread_mutex_unlock(&e->mu);
}

void clackety_engine_set_window_active(clackety_engine_t *e, bool active) {
    if (!e) return;
    atomic_store_explicit(&e->window_active, active, memory_order_relaxed);
    if (!active) {
        for (int i = 0; i < 4; i++) atomic_store_explicit(&e->fg_pressed[i], 0, memory_order_relaxed);
    }
}

bool clackety_engine_is_key_down_foreground(clackety_engine_t *e, uint16_t evdev_code) {
    if (!e || evdev_code >= 256) return false;
    uint64_t word = atomic_load_explicit(&e->fg_pressed[evdev_code >> 6], memory_order_relaxed);
    return (word & (1ULL << (evdev_code & 63u))) != 0;
}
