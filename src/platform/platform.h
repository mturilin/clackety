#ifndef CLACKETY_PLATFORM_H
#define CLACKETY_PLATFORM_H

#include "../core/clackety_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct clackety_audio clackety_audio_t;
typedef struct clackety_input clackety_input_t;
typedef struct clackety_hotkey clackety_hotkey_t;

typedef void (*clackety_key_cb_t)(uint16_t evdev_code, clackety_phase_t phase,
                                  bool is_secure_input, double delay_seconds, void *userdata);
typedef void (*clackety_hotkey_cb_t)(void *userdata);
typedef void (*clackety_error_cb_t)(const char *message, void *userdata);
typedef void (*clackety_sink_cb_t)(const char *sink_name, float linear_volume, bool muted, void *userdata);

/* Audio output backend (CoreAudio on macOS, PipeWire/ALSA on Linux) */
clackety_audio_t *clackety_audio_start(clackety_mixer_t *mixer, uint32_t target_frames,
                                       clackety_error_cb_t on_error, void *userdata);
void clackety_audio_set_sink_callback(clackety_audio_t *audio, clackety_sink_cb_t cb, void *userdata);
void clackety_audio_set_active(clackety_audio_t *audio, bool active);
void clackety_audio_stop(clackety_audio_t *audio);
const char *clackety_audio_backend_name(void);

/* Global keyboard input backend (CGEventTap on macOS, evdev on Linux) */
clackety_input_t *clackety_input_create(clackety_key_cb_t cb, void *userdata);
bool clackety_input_refresh(clackety_input_t *input);
bool clackety_input_is_running(clackety_input_t *input);
int clackety_input_device_count(clackety_input_t *input);
bool clackety_input_permission_denied(clackety_input_t *input);
void clackety_input_reset_state(clackety_input_t *input);
void clackety_input_destroy(clackety_input_t *input);

/* Global mute shortcut (⌃⌥⌘K on macOS; no-op on Linux where Hyprland/KDE binds `clackety toggle`) */
clackety_hotkey_t *clackety_hotkey_create(clackety_hotkey_cb_t cb, void *userdata);
void clackety_hotkey_set_enabled(clackety_hotkey_t *hk, bool enabled);
void clackety_hotkey_destroy(clackety_hotkey_t *hk);

/* Platform helpers */
bool clackety_platform_has_input_permission(void);
bool clackety_platform_request_input_permission(void);
void clackety_platform_open_input_settings(void);
bool clackety_platform_is_secure_input(void);
bool clackety_platform_supports_launch_at_login(void);
bool clackety_platform_is_launch_at_login(void);
bool clackety_platform_set_launch_at_login(bool enabled, char *err_buf, size_t err_cap);
bool clackety_platform_relaunch(void);
/* Optional native picker allowing both folders and .zip files (implemented on macOS). */
bool clackety_platform_pick_pack_path(char *out_path, size_t out_cap);
void clackety_platform_resolve_paths(char *bundled_sounds, size_t bundled_cap,
                                     char *custom_sounds, size_t custom_cap,
                                     char *config_file, size_t config_cap);

#ifdef __cplusplus
}
#endif

#endif /* CLACKETY_PLATFORM_H */
