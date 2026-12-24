#ifndef CLACKETY_CORE_H
#define CLACKETY_CORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef CLACKETY_VERSION
#define CLACKETY_VERSION "2.1.1"
#endif

#define CLACKETY_MAX_KEYCODES     256
#define CLACKETY_MAX_VOICES       64
#define CLACKETY_QUEUE_CAPACITY   256
#define CLACKETY_MAX_SINK_TARGETS 16
#define CLACKETY_DEFAULT_PACK     "ibm-model-m"

typedef enum {
    CLACKETY_CAT_ALPHA     = 0,
    CLACKETY_CAT_SPACE     = 1,
    CLACKETY_CAT_ENTER     = 2,
    CLACKETY_CAT_BACKSPACE = 3,
    CLACKETY_CAT_MODIFIER  = 4,
    CLACKETY_CAT_WIDE      = 5,
    CLACKETY_CAT_SPECIAL   = 6,
    CLACKETY_CAT_COUNT     = 7
} clackety_category_t;

typedef enum {
    CLACKETY_PHASE_DOWN = 0,
    CLACKETY_PHASE_UP   = 1
} clackety_phase_t;

typedef enum {
    CLACKETY_STEM_CHERRY_MX       = 0,
    CLACKETY_STEM_BUCKLING_SPRING = 1,
    CLACKETY_STEM_BOX             = 2,
    CLACKETY_STEM_TOPRE           = 3
} clackety_stem_style_t;

typedef enum {
    CLACKETY_MOD_NONE = 0,
    CLACKETY_MOD_DOWN = 1,
    CLACKETY_MOD_UP   = 2,
    CLACKETY_MOD_TAP  = 3
} clackety_mod_transition_t;

typedef struct {
    int offset;
    int count;
} clackety_slice_t;

typedef struct {
    char id[128];
    char name[128];
    char short_name[64];
    char subtitle[128];
    char year[16];
    char badge[32];
    char summary[320];
    char author[128];
    char license_name[64];
    char dir_path[512];
    char audio_file[128];
    clackety_stem_style_t stem_style;
    float accent_rgb[3];
    float housing_rgb[3];
    bool is_retro_ibm;
    int order;
    bool is_custom;
} clackety_pack_desc_t;

typedef struct {
    clackety_pack_desc_t desc;
    float *samples;
    size_t total_samples;
    double sample_rate;
    clackety_slice_t down_by_key[CLACKETY_MAX_KEYCODES];
    clackety_slice_t up_by_key[CLACKETY_MAX_KEYCODES];
    clackety_slice_t *down_pools[CLACKETY_CAT_COUNT];
    size_t down_pool_counts[CLACKETY_CAT_COUNT];
    clackety_slice_t *up_pools[CLACKETY_CAT_COUNT];
    size_t up_pool_counts[CLACKETY_CAT_COUNT];
    clackety_slice_t *all_down;
    size_t all_down_count;
    clackety_slice_t *all_up;
    size_t all_up_count;
    int mapped_keys;
    int up_keys;
} clackety_pack_t;

typedef struct {
    char name[128];
    double volume; /* 0.0 ... 1.0 */
} clackety_sink_target_t;

typedef struct {
    bool is_enabled;
    char pack_id[128];
    double volume;        /* 0.0 ... 1.0 */
    double pitch_shift;   /* -0.25 ... +0.25 */
    double variation;     /* 0.0 ... 1.0 */
    double stereo_width;  /* 0.0 ... 1.0 */
    double key_up_volume; /* 0.0 ... 1.5 */
    bool play_key_up;
    bool play_modifiers;
    bool mute_in_secure_input;
    bool global_shortcut_enabled;
    bool constant_volume;
    clackety_sink_target_t sink_targets[CLACKETY_MAX_SINK_TARGETS];
    size_t sink_target_count;
    uint64_t ignored_keys[4]; /* 256-bit bitmap of evdev codes ignored from global input */
} clackety_settings_t;

typedef struct {
    const float *samples;
    int sample_count;
    double source_sample_rate;
    double pitch_ratio;
    float gain_l;
    float gain_r;
    int delay_frames;
} clackety_voice_cmd_t;

/* Tracks macOS flagsChanged transitions using device-dependent modifier bits. */
typedef struct {
    uint32_t pressed_mask; /* bitmask for modifier indices 0..8 */
    int8_t caps_lock_on;   /* -1 = unknown, 0 = off, 1 = on */
} clackety_modifier_tracker_t;

/* Filters duplicate EV_KEY downs and synthetic remap repeat bursts (e.g. xremap keymap)
 * on a Linux evdev device without adding latency to real keystrokes. */
typedef struct {
    uint64_t pressed[4];         /* 256-bit currently-down bitmap */
    uint64_t down_ns[256];       /* timestamp of last value=1 event per key */
    uint64_t up_ns[256];         /* timestamp of last value=0 event per key */
    uint64_t synth_down_ns[256]; /* last down timestamp of a synthetic (<5ms) tap burst */
    uint64_t mod_event_ns[256];  /* timestamp of last modifier transition */
    uint64_t synth_mods[4];      /* modifiers participating in the active synthetic chord */
    uint64_t synth_mod_until_ns; /* deadline for suppressing synthetic modifier churn */
} clackety_evdev_filter_t;

typedef struct clackety_mixer clackety_mixer_t;

/* key_map.c — Canonical keycodes use standard Linux evdev KEY_* values. */
int clackety_w3c_to_evdev(const char *w3c_code);
int clackety_macos_vk_to_evdev(uint16_t vk);
clackety_category_t clackety_evdev_category(uint16_t code);
float clackety_evdev_pan(uint16_t code);
bool clackety_evdev_is_modifier(uint16_t code);

void clackety_mod_tracker_reset(clackety_modifier_tracker_t *t);
clackety_mod_transition_t clackety_mod_tracker_handle_macos(
    clackety_modifier_tracker_t *t, uint16_t macos_vk, uint64_t raw_flags);

void clackety_evdev_filter_reset(clackety_evdev_filter_t *f);
bool clackety_evdev_filter_event(clackety_evdev_filter_t *f, uint16_t code, int value, uint64_t now_ns);

/* pack.c */
int clackety_read_wav_mono(const char *path, float **out_samples, size_t *out_count, double *out_rate);
int clackety_write_wav_mono(const char *path, const float *samples, size_t count, int sample_rate);
int clackety_read_pack_desc(const char *dir_path, bool is_custom, clackety_pack_desc_t *out_desc);
size_t clackety_discover_packs(const char *const *search_dirs, const bool *is_custom_flags, size_t dir_count,
                               clackety_pack_desc_t **out_descs);
clackety_pack_t *clackety_load_pack(const clackety_pack_desc_t *desc);
void clackety_free_pack(clackety_pack_t *pack);
bool clackety_pack_slice(const clackety_pack_t *pack, uint16_t evdev_code, clackety_phase_t phase,
                         clackety_slice_t *out_slice);

/* mixer.c */
void clackety_settings_default(clackety_settings_t *s);
void clackety_settings_clamp(clackety_settings_t *s);
float clackety_volume_to_linear(double volume_0_1);
float clackety_cubic_to_linear(double slider_0_1);
float clackety_settings_linear_gain(const clackety_settings_t *s);
float clackety_constant_volume_gain(float target_linear, float sink_linear, bool sink_muted);

clackety_mixer_t *clackety_mixer_create(double output_sample_rate, float master_gain);
void clackety_mixer_destroy(clackety_mixer_t *m);
void clackety_mixer_set_sample_rate(clackety_mixer_t *m, double rate);
void clackety_mixer_set_master_gain(clackety_mixer_t *m, float gain);
void clackety_mixer_stop_all(clackety_mixer_t *m);
bool clackety_mixer_enqueue(clackety_mixer_t *m, const clackety_voice_cmd_t *cmd);
bool clackety_mixer_trigger(clackety_mixer_t *m, const clackety_pack_t *pack, uint16_t evdev_code,
                            clackety_phase_t phase, const clackety_settings_t *settings,
                            double delay_seconds, float velocity_scale);

/* Renders non-interleaved stereo float32 frames (macOS CoreAudio). Returns true if silent. */
bool clackety_mixer_render_planar(clackety_mixer_t *m, float *left, float *right, size_t frame_count);
/* Renders interleaved stereo float32 frames (Linux PipeWire/ALSA). Returns true if silent. */
bool clackety_mixer_render_interleaved(clackety_mixer_t *m, float *out_interleaved, size_t frame_count);

#ifdef __cplusplus
}
#endif

#endif /* CLACKETY_CORE_H */
