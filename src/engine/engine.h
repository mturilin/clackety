#ifndef CLACKETY_ENGINE_H
#define CLACKETY_ENGINE_H

#include "../core/clackety_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct clackety_engine clackety_engine_t;

typedef struct {
    clackety_settings_t settings;
    char active_pack_name[128];
    char active_pack_short[64];
    char backend_name[32];
    char last_error[256];
    bool input_running;
    bool permission_denied;
    bool secure_input_active;
    bool is_first_launch;
    int keyboard_count;
    uint64_t session_clacks;
    uint64_t activity_seq;
    char active_sink[128];
    float sink_linear;
    bool sink_muted;
    bool sink_known;
    double effective_target_volume;
    float effective_gain;
} clackety_status_t;

typedef struct {
    const char *bundled_sounds_override;
    const char *custom_sounds_override;
    const char *config_path_override;
    uint32_t target_buffer_frames; /* 0 = default (64) */
    bool disable_audio;
    bool disable_input;
    bool disable_hotkey;
} clackety_engine_opts_t;

clackety_engine_t *clackety_engine_create(const clackety_engine_opts_t *opts);
void clackety_engine_destroy(clackety_engine_t *e);

void clackety_engine_get_status(clackety_engine_t *e, clackety_status_t *out);
size_t clackety_engine_copy_packs(clackety_engine_t *e, clackety_pack_desc_t **out_list);
const char *clackety_engine_custom_dir(clackety_engine_t *e);

bool clackety_engine_reload_packs(clackety_engine_t *e);
bool clackety_engine_select_pack(clackety_engine_t *e, const char *pack_id, bool preview);
bool clackety_engine_next_pack(clackety_engine_t *e, bool preview);
bool clackety_engine_remove_custom_pack(clackety_engine_t *e, const char *pack_id);

void clackety_engine_set_enabled(clackety_engine_t *e, bool enabled, bool preview);
void clackety_engine_toggle_enabled(clackety_engine_t *e, bool preview);
void clackety_engine_set_volume(clackety_engine_t *e, double volume);
void clackety_engine_set_pitch(clackety_engine_t *e, double pitch);
void clackety_engine_set_variation(clackety_engine_t *e, double variation);
void clackety_engine_set_stereo(clackety_engine_t *e, double stereo);
void clackety_engine_set_keyup_volume(clackety_engine_t *e, double keyup_vol);
void clackety_engine_set_play_keyup(clackety_engine_t *e, bool on);
void clackety_engine_set_play_modifiers(clackety_engine_t *e, bool on);
void clackety_engine_set_mute_secure(clackety_engine_t *e, bool on);
void clackety_engine_set_global_shortcut(clackety_engine_t *e, bool on);
void clackety_engine_set_constant_volume(clackety_engine_t *e, bool on);
bool clackety_engine_set_sink_target(clackety_engine_t *e, const char *sink_name, double volume);
bool clackety_engine_clear_sink_target(clackety_engine_t *e, const char *sink_name);
void clackety_engine_set_sink_state(clackety_engine_t *e, const char *sink_name,
                                    float linear_volume, bool muted);
void clackety_engine_reset_tuning(clackety_engine_t *e);

/* Plays an immediate audition stroke (even while muted; temporarily wakes audio). */
void clackety_engine_preview_key(clackety_engine_t *e, uint16_t evdev_code,
                                 clackety_phase_t phase, double delay_seconds, float velocity);
void clackety_engine_play_demo(clackety_engine_t *e);

/* Triggers a keystroke using normal playback rules (respects mute, modifiers, key-up).
 * Returns true if audio was queued. */
bool clackety_engine_trigger_key(clackety_engine_t *e, uint16_t evdev_code, clackety_phase_t phase);

/* Temporarily suppresses playback from global input for duration_ms (0..10000; 0 clears early).
 * In-memory only: does not touch config.json, is_enabled, or play preview sounds. */
void clackety_engine_suppress(clackety_engine_t *e, uint32_t duration_ms);
bool clackety_engine_is_suppressed(clackety_engine_t *e);

/* Inject a keystroke from the focused GUI window when global capture isn't active yet. */
void clackety_engine_inject_local_key(clackety_engine_t *e, uint16_t evdev_code, clackety_phase_t phase);

/* Re-check global input permission / hotplug and re-evaluate temporary preview wake timer. */
void clackety_engine_tick(clackety_engine_t *e);
void clackety_engine_set_window_active(clackety_engine_t *e, bool active);
bool clackety_engine_is_key_down_foreground(clackety_engine_t *e, uint16_t evdev_code);

#ifdef __cplusplus
}
#endif

#endif /* CLACKETY_ENGINE_H */
