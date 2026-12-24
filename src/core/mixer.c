#include "clackety_core.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    bool active;
    const float *base;
    int count;
    double position;
    double step;
    float gain_l;
    float gain_r;
    int delay_frames;
} active_voice_t;

typedef struct {
    _Atomic uint64_t seq;
    clackety_voice_cmd_t cmd;
} queue_slot_t;

struct clackety_mixer {
    queue_slot_t slots[CLACKETY_QUEUE_CAPACITY];
    _Atomic uint64_t enqueue_pos;
    uint64_t dequeue_pos;

    active_voice_t voices[CLACKETY_MAX_VOICES];
    _Atomic uint64_t out_rate_bits;
    _Atomic uint32_t master_gain_bits;
    _Atomic bool reset_requested;
    _Atomic uint64_t rng_state;
};

static uint64_t double_to_bits(double v) { uint64_t u = 0; memcpy(&u, &v, sizeof(u)); return u; }
static double bits_to_double(uint64_t u) { double v = 0.0; memcpy(&v, &u, sizeof(v)); return v; }
static uint32_t float_to_bits(float v) { uint32_t u = 0; memcpy(&u, &v, sizeof(u)); return u; }
static float bits_to_float(uint32_t u) { float v = 0.0f; memcpy(&v, &u, sizeof(v)); return v; }

static double next_bipolar(_Atomic uint64_t *state) {
    uint64_t s = atomic_fetch_add_explicit(state, 0x9E3779B97F4A7C15ULL, memory_order_relaxed) + 0x9E3779B97F4A7C15ULL;
    uint64_t z = s;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z = z ^ (z >> 31);
    return (double)(z >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

static double clamp_d(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

void clackety_settings_default(clackety_settings_t *s) {
    memset(s, 0, sizeof(*s));
    s->is_enabled = true;
    snprintf(s->pack_id, sizeof(s->pack_id), "%s", CLACKETY_DEFAULT_PACK);
    s->volume = 0.78;
    s->pitch_shift = 0.0;
    s->variation = 0.25;
    s->stereo_width = 0.30;
    s->key_up_volume = 1.0;
    s->play_key_up = true;
    s->play_modifiers = true;
    s->mute_in_secure_input = true;
    s->global_shortcut_enabled = true;
}

void clackety_settings_clamp(clackety_settings_t *s) {
    s->volume = clamp_d(s->volume, 0.0, 1.0);
    s->pitch_shift = clamp_d(s->pitch_shift, -0.25, 0.25);
    s->variation = clamp_d(s->variation, 0.0, 1.0);
    s->stereo_width = clamp_d(s->stereo_width, 0.0, 1.0);
    s->key_up_volume = clamp_d(s->key_up_volume, 0.0, 1.5);
    if (s->sink_target_count > CLACKETY_MAX_SINK_TARGETS) {
        s->sink_target_count = CLACKETY_MAX_SINK_TARGETS;
    }
    for (size_t i = 0; i < s->sink_target_count; i++) {
        s->sink_targets[i].volume = clamp_d(s->sink_targets[i].volume, 0.0, 1.0);
    }
}

float clackety_volume_to_linear(double volume_0_1) {
    double v = clamp_d(volume_0_1, 0.0, 1.0);
    if (v <= 0.0001) return 0.0f;
    return (float)pow(v, 1.55);
}

float clackety_cubic_to_linear(double slider_0_1) {
    double v = clamp_d(slider_0_1, 0.0, 1.0);
    if (v <= 0.0001) return 0.0f;
    return (float)(v * v * v);
}

float clackety_settings_linear_gain(const clackety_settings_t *s) {
    return clackety_volume_to_linear(s->volume);
}

float clackety_constant_volume_gain(float target_linear, float sink_linear, bool sink_muted) {
    if (sink_muted || sink_linear <= 0.0001f || target_linear <= 0.0001f) return 0.0f;
    if (sink_linear <= target_linear) return 1.0f;
    float g = target_linear / sink_linear;
    return g > 1.0f ? 1.0f : g;
}

clackety_mixer_t *clackety_mixer_create(double output_sample_rate, float master_gain) {
    clackety_mixer_t *m = (clackety_mixer_t *)calloc(1, sizeof(*m));
    if (!m) return NULL;
    for (uint64_t i = 0; i < CLACKETY_QUEUE_CAPACITY; i++) {
        atomic_init(&m->slots[i].seq, i);
    }
    atomic_init(&m->enqueue_pos, 0);
    m->dequeue_pos = 0;
    atomic_init(&m->out_rate_bits, double_to_bits(clamp_d(output_sample_rate, 8000.0, 384000.0)));
    atomic_init(&m->master_gain_bits, float_to_bits((float)clamp_d(master_gain, 0.0, 2.0)));
    atomic_init(&m->reset_requested, false);
    atomic_init(&m->rng_state, 0x51A7C1AC202600FFULL);
    return m;
}

void clackety_mixer_destroy(clackety_mixer_t *m) { free(m); }

void clackety_mixer_set_sample_rate(clackety_mixer_t *m, double rate) {
    if (!m) return;
    atomic_store_explicit(&m->out_rate_bits, double_to_bits(clamp_d(rate, 8000.0, 384000.0)), memory_order_relaxed);
}

void clackety_mixer_set_master_gain(clackety_mixer_t *m, float gain) {
    if (!m) return;
    atomic_store_explicit(&m->master_gain_bits, float_to_bits((float)clamp_d(gain, 0.0, 2.0)), memory_order_relaxed);
}

void clackety_mixer_stop_all(clackety_mixer_t *m) {
    if (!m) return;
    atomic_store_explicit(&m->reset_requested, true, memory_order_release);
}

bool clackety_mixer_enqueue(clackety_mixer_t *m, const clackety_voice_cmd_t *cmd) {
    if (!m || !cmd || !cmd->samples || cmd->sample_count <= 0) return false;
    const uint64_t mask = CLACKETY_QUEUE_CAPACITY - 1;
    uint64_t pos = atomic_load_explicit(&m->enqueue_pos, memory_order_relaxed);
    for (;;) {
        queue_slot_t *slot = &m->slots[pos & mask];
        uint64_t seq = atomic_load_explicit(&slot->seq, memory_order_acquire);
        int64_t diff = (int64_t)(seq - pos);
        if (diff == 0) {
            if (atomic_compare_exchange_weak_explicit(&m->enqueue_pos, &pos, pos + 1,
                                                      memory_order_relaxed, memory_order_relaxed)) {
                slot->cmd = *cmd;
                atomic_store_explicit(&slot->seq, pos + 1, memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false;
        } else {
            pos = atomic_load_explicit(&m->enqueue_pos, memory_order_relaxed);
        }
    }
}

static bool dequeue_cmd(clackety_mixer_t *m, clackety_voice_cmd_t *out) {
    const uint64_t mask = CLACKETY_QUEUE_CAPACITY - 1;
    uint64_t pos = m->dequeue_pos;
    queue_slot_t *slot = &m->slots[pos & mask];
    uint64_t seq = atomic_load_explicit(&slot->seq, memory_order_acquire);
    if ((int64_t)(seq - (pos + 1)) != 0) return false;
    *out = slot->cmd;
    m->dequeue_pos = pos + 1;
    atomic_store_explicit(&slot->seq, pos + mask + 1, memory_order_release);
    return true;
}

bool clackety_mixer_trigger(clackety_mixer_t *m, const clackety_pack_t *pack, uint16_t evdev_code,
                            clackety_phase_t phase, const clackety_settings_t *settings,
                            double delay_seconds, float velocity_scale) {
    if (!m || !pack || !settings) return false;
    clackety_slice_t slice;
    if (!clackety_pack_slice(pack, evdev_code, phase, &slice) || slice.count <= 0) return false;

    clackety_settings_t s = *settings;
    clackety_settings_clamp(&s);

    double pj = next_bipolar(&m->rng_state);
    double gj = next_bipolar(&m->rng_state);

    double pitch = (1.0 + s.pitch_shift) * (1.0 + pj * 0.03 * s.variation);
    float phase_gain = (phase == CLACKETY_PHASE_UP) ? (float)s.key_up_volume : 1.0f;
    float gain = velocity_scale * phase_gain * (float)(1.0 + gj * 0.14 * s.variation);
    if (gain <= 0.0001f) return false;

    float pan = clackety_evdev_pan(evdev_code) * (float)s.stereo_width;
    if (pan < -1.0f) pan = -1.0f;
    if (pan > 1.0f) pan = 1.0f;
    float angle = (pan + 1.0f) * 0.7853981633974483f;
    const float sqrt2 = 1.4142135623730951f;

    double out_rate = bits_to_double(atomic_load_explicit(&m->out_rate_bits, memory_order_relaxed));
    clackety_voice_cmd_t cmd;
    cmd.samples = pack->samples + slice.offset;
    cmd.sample_count = slice.count;
    cmd.source_sample_rate = pack->sample_rate;
    cmd.pitch_ratio = pitch;
    cmd.gain_l = gain * cosf(angle) * sqrt2;
    cmd.gain_r = gain * sinf(angle) * sqrt2;
    cmd.delay_frames = delay_seconds > 0.0 ? (int)llround(delay_seconds * out_rate) : 0;
    return clackety_mixer_enqueue(m, &cmd);
}

static int acquire_slot(const clackety_mixer_t *m) {
    int best = 0;
    double best_prog = -1.0;
    for (int i = 0; i < CLACKETY_MAX_VOICES; i++) {
        if (!m->voices[i].active) return i;
        double prog = m->voices[i].count > 0 ? m->voices[i].position / (double)m->voices[i].count : 1.0;
        if (prog > best_prog) { best_prog = prog; best = i; }
    }
    return best;
}

static inline float soft_limit(float x) {
    const float threshold = 0.86f;
    const float headroom = 0.12f;
    float ax = fabsf(x);
    if (ax <= threshold) return x;
    float shaped = threshold + headroom * tanhf((ax - threshold) / headroom);
    return x >= 0.0f ? shaped : -shaped;
}

static inline float sample_voice(const float *base, int last, double pos) {
    int i1 = (int)pos;
    float frac = (float)(pos - (double)i1);
    float s0 = base[i1 > 0 ? i1 - 1 : 0];
    float s1 = base[i1];
    float s2 = (i1 + 1 <= last) ? base[i1 + 1] : 0.0f;
    float s3 = (i1 + 2 <= last) ? base[i1 + 2] : 0.0f;
    float c0 = s1;
    float c1 = 0.5f * (s2 - s0);
    float c2 = s0 - 2.5f * s1 + 2.0f * s2 - 0.5f * s3;
    float c3 = 0.5f * (s3 - s0) + 1.5f * (s1 - s2);
    return ((c3 * frac + c2) * frac + c1) * frac + c0;
}

static void drain_queue(clackety_mixer_t *m, double out_rate) {
    if (atomic_exchange_explicit(&m->reset_requested, false, memory_order_acquire)) {
        for (int i = 0; i < CLACKETY_MAX_VOICES; i++) m->voices[i].active = false;
        clackety_voice_cmd_t drop;
        while (dequeue_cmd(m, &drop)) {}
    }

    clackety_voice_cmd_t cmd;
    while (dequeue_cmd(m, &cmd)) {
        if (!cmd.samples || cmd.sample_count <= 0) continue;
        int slot = acquire_slot(m);
        double step = clamp_d(cmd.pitch_ratio * (cmd.source_sample_rate / out_rate), 0.25, 4.0);
        m->voices[slot] = (active_voice_t){
            .active = true,
            .base = cmd.samples,
            .count = cmd.sample_count,
            .position = 0.0,
            .step = step,
            .gain_l = cmd.gain_l,
            .gain_r = cmd.gain_r,
            .delay_frames = cmd.delay_frames > 0 ? cmd.delay_frames : 0
        };
    }
}

bool clackety_mixer_render_planar(clackety_mixer_t *m, float *left, float *right, size_t frame_count) {
    if (!m || !left || !right || frame_count == 0) return true;
    double out_rate = clamp_d(bits_to_double(atomic_load_explicit(&m->out_rate_bits, memory_order_relaxed)), 8000.0, 384000.0);
    float master_gain = bits_to_float(atomic_load_explicit(&m->master_gain_bits, memory_order_relaxed));

    drain_queue(m, out_rate);
    memset(left, 0, frame_count * sizeof(float));
    memset(right, 0, frame_count * sizeof(float));

    bool any_active = false;
    for (int vi = 0; vi < CLACKETY_MAX_VOICES; vi++) {
        active_voice_t v = m->voices[vi];
        if (!v.active || !v.base) continue;
        any_active = true;

        size_t frame = 0;
        if (v.delay_frames > 0) {
            if ((size_t)v.delay_frames >= frame_count) {
                v.delay_frames -= (int)frame_count;
                m->voices[vi] = v;
                continue;
            }
            frame = (size_t)v.delay_frames;
            v.delay_frames = 0;
        }

        if (fabs(v.step - 1.0) < 1e-6 && v.position == floor(v.position)) {
            int idx = (int)v.position;
            size_t avail = (size_t)(v.count - idx);
            size_t n = avail < (frame_count - frame) ? avail : (frame_count - frame);
            for (size_t k = 0; k < n; k++) {
                float s = v.base[idx++];
                left[frame] += s * v.gain_l;
                right[frame] += s * v.gain_r;
                frame++;
            }
            if (idx >= v.count) v.active = false;
            else v.position = (double)idx;
        } else {
            int last = v.count - 1;
            double limit = (double)v.count;
            double pos = v.position;
            while (frame < frame_count && pos < limit) {
                float s = sample_voice(v.base, last, pos);
                left[frame] += s * v.gain_l;
                right[frame] += s * v.gain_r;
                pos += v.step;
                frame++;
            }
            if (pos >= limit) v.active = false;
            else v.position = pos;
        }
        m->voices[vi] = v;
    }

    if (!any_active || master_gain <= 0.0f) {
        if (any_active) {
            memset(left, 0, frame_count * sizeof(float));
            memset(right, 0, frame_count * sizeof(float));
        }
        return true;
    }
    for (size_t i = 0; i < frame_count; i++) {
        left[i] = soft_limit(left[i] * master_gain);
        right[i] = soft_limit(right[i] * master_gain);
    }
    return false;
}

bool clackety_mixer_render_interleaved(clackety_mixer_t *m, float *out, size_t frame_count) {
    if (!m || !out || frame_count == 0) return true;
    double out_rate = clamp_d(bits_to_double(atomic_load_explicit(&m->out_rate_bits, memory_order_relaxed)), 8000.0, 384000.0);
    float master_gain = bits_to_float(atomic_load_explicit(&m->master_gain_bits, memory_order_relaxed));

    drain_queue(m, out_rate);
    memset(out, 0, frame_count * 2 * sizeof(float));

    bool any_active = false;
    for (int vi = 0; vi < CLACKETY_MAX_VOICES; vi++) {
        active_voice_t v = m->voices[vi];
        if (!v.active || !v.base) continue;
        any_active = true;

        size_t frame = 0;
        if (v.delay_frames > 0) {
            if ((size_t)v.delay_frames >= frame_count) {
                v.delay_frames -= (int)frame_count;
                m->voices[vi] = v;
                continue;
            }
            frame = (size_t)v.delay_frames;
            v.delay_frames = 0;
        }

        if (fabs(v.step - 1.0) < 1e-6 && v.position == floor(v.position)) {
            int idx = (int)v.position;
            size_t avail = (size_t)(v.count - idx);
            size_t n = avail < (frame_count - frame) ? avail : (frame_count - frame);
            for (size_t k = 0; k < n; k++) {
                float s = v.base[idx++];
                out[frame * 2]     += s * v.gain_l;
                out[frame * 2 + 1] += s * v.gain_r;
                frame++;
            }
            if (idx >= v.count) v.active = false;
            else v.position = (double)idx;
        } else {
            int last = v.count - 1;
            double limit = (double)v.count;
            double pos = v.position;
            while (frame < frame_count && pos < limit) {
                float s = sample_voice(v.base, last, pos);
                out[frame * 2]     += s * v.gain_l;
                out[frame * 2 + 1] += s * v.gain_r;
                pos += v.step;
                frame++;
            }
            if (pos >= limit) v.active = false;
            else v.position = pos;
        }
        m->voices[vi] = v;
    }

    if (!any_active || master_gain <= 0.0f) {
        if (any_active) memset(out, 0, frame_count * 2 * sizeof(float));
        return true;
    }
    for (size_t i = 0; i < frame_count * 2; i++) {
        out[i] = soft_limit(out[i] * master_gain);
    }
    return false;
}
