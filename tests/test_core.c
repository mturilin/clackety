#include "../src/core/clackety_core.h"
#include "../src/engine/engine.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void test_key_map_and_modifiers(void) {
    assert(clackety_w3c_to_evdev("KeyA") == 30);
    assert(clackety_w3c_to_evdev("Space") == 57);
    assert(clackety_w3c_to_evdev("Enter") == 28);
    assert(clackety_w3c_to_evdev("Backspace") == 14);
    assert(clackety_w3c_to_evdev("ShiftLeft") == 42);
    assert(clackety_w3c_to_evdev("MetaLeft") == 125);
    assert(clackety_w3c_to_evdev("NoSuchKey") == -1);

    /* macOS kVK_* -> evdev */
    assert(clackety_macos_vk_to_evdev(0) == 30);   /* A */
    assert(clackety_macos_vk_to_evdev(3) == 33);   /* F */
    assert(clackety_macos_vk_to_evdev(49) == 57);  /* Space */
    assert(clackety_macos_vk_to_evdev(36) == 28);  /* Return */
    assert(clackety_macos_vk_to_evdev(51) == 14);  /* Delete/Backspace */
    assert(clackety_macos_vk_to_evdev(56) == 42);  /* Left Shift */
    assert(clackety_macos_vk_to_evdev(55) == 125); /* Left Command */
    assert(clackety_macos_vk_to_evdev(57) == 58);  /* Caps Lock */

    assert(clackety_evdev_pan(30) < -0.4f);
    assert(clackety_evdev_pan(38) > 0.2f);
    assert(clackety_evdev_pan(57) == 0.0f);
    assert(clackety_evdev_is_modifier(42));
    assert(clackety_evdev_is_modifier(125));
    assert(!clackety_evdev_is_modifier(30));

    /* Modifier tracker (independent left & right Shift + Caps Lock toggle) */
    clackety_modifier_tracker_t mt;
    clackety_mod_tracker_reset(&mt);
    const uint64_t MASK_SHIFT = 0x00020000ULL;
    const uint64_t DEV_LSHIFT = 0x00000002ULL;
    const uint64_t DEV_RSHIFT = 0x00000004ULL;
    const uint64_t MASK_ALPHA = 0x00010000ULL;

    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_LSHIFT) == CLACKETY_MOD_DOWN);
    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_LSHIFT) == CLACKETY_MOD_NONE);
    assert(clackety_mod_tracker_handle_macos(&mt, 60, MASK_SHIFT | DEV_LSHIFT | DEV_RSHIFT) == CLACKETY_MOD_DOWN);
    assert(clackety_mod_tracker_handle_macos(&mt, 56, MASK_SHIFT | DEV_RSHIFT) == CLACKETY_MOD_UP);
    assert(clackety_mod_tracker_handle_macos(&mt, 60, 0) == CLACKETY_MOD_UP);

    assert(clackety_mod_tracker_handle_macos(&mt, 57, MASK_ALPHA) == CLACKETY_MOD_TAP);
    assert(clackety_mod_tracker_handle_macos(&mt, 57, MASK_ALPHA) == CLACKETY_MOD_NONE);
    assert(clackety_mod_tracker_handle_macos(&mt, 57, 0) == CLACKETY_MOD_TAP);

    /* Linux evdev repeat & synthetic remap burst filter */
    {
        typedef struct { double t_ms; uint16_t code; int val; } ev_t;
        const uint64_t BASE = 1000ULL * 1000000ULL;
        clackety_evdev_filter_t f;

        /* Bare KEY_RIGHT hold (1, 2, 2, 2, 0) -> 1 down, 1 up */
        clackety_evdev_filter_reset(&f);
        assert(clackety_evdev_filter_event(&f, 106, 1, BASE + 0ULL) == true);
        assert(clackety_evdev_filter_event(&f, 106, 2, BASE + 250000000ULL) == false);
        assert(clackety_evdev_filter_event(&f, 106, 2, BASE + 283000000ULL) == false);
        assert(clackety_evdev_filter_event(&f, 106, 0, BASE + 320000000ULL) == true);

        /* Duplicate downs without up (1, 1, 1, 0) -> 1 down, 1 up */
        clackety_evdev_filter_reset(&f);
        assert(clackety_evdev_filter_event(&f, 106, 1, BASE + 0ULL) == true);
        assert(clackety_evdev_filter_event(&f, 106, 1, BASE + 250000000ULL) == false);
        assert(clackety_evdev_filter_event(&f, 106, 1, BASE + 300000000ULL) == false);
        assert(clackety_evdev_filter_event(&f, 106, 0, BASE + 350000000ULL) == true);
        assert(clackety_evdev_filter_event(&f, 106, 0, BASE + 360000000ULL) == false);

        /* Trace 1a from okarun: Alt-Right -> Ctrl-Right hold (47 EV_KEY events, 8x 106 down) */
        static const ev_t trace_1a[] = {
            {0.00, 56, 1}, {50.09, 29, 1}, {50.23, 56, 0}, {50.29, 106, 1}, {50.31, 106, 0},
            {75.46, 56, 1}, {101.52, 29, 0},
            {300.34, 29, 1}, {301.24, 56, 0}, {301.33, 106, 1}, {301.41, 106, 0}, {326.58, 56, 1}, {352.44, 29, 0},
            {353.12, 29, 1}, {353.38, 56, 0}, {353.44, 106, 1}, {353.46, 106, 0}, {378.61, 56, 1}, {404.15, 29, 0},
            {404.26, 29, 1}, {404.63, 56, 0}, {405.52, 106, 1}, {405.54, 106, 0}, {430.67, 56, 1}, {456.64, 29, 0},
            {457.29, 29, 1}, {457.33, 56, 0}, {457.35, 106, 1}, {457.36, 106, 0}, {482.48, 56, 1}, {509.98, 29, 0},
            {510.14, 29, 1}, {510.16, 56, 0}, {510.17, 106, 1}, {510.18, 106, 0}, {535.30, 56, 1}, {561.21, 29, 0},
            {561.33, 29, 1}, {561.40, 56, 0}, {561.42, 106, 1}, {561.44, 106, 0}, {586.60, 56, 1}, {611.95, 29, 0},
            {612.06, 29, 1}, {612.41, 56, 0}, {612.48, 106, 1}, {612.57, 106, 0},
        };
        clackety_evdev_filter_reset(&f);
        int downs_106 = 0, ups_106 = 0, total_downs = 0;
        for (size_t i = 0; i < sizeof(trace_1a) / sizeof(trace_1a[0]); i++) {
            uint64_t t = BASE + (uint64_t)(trace_1a[i].t_ms * 1e6);
            if (clackety_evdev_filter_event(&f, trace_1a[i].code, trace_1a[i].val, t)) {
                if (trace_1a[i].val == 1) total_downs++;
                if (trace_1a[i].code == 106 && trace_1a[i].val == 1) downs_106++;
                if (trace_1a[i].code == 106 && trace_1a[i].val == 0) ups_106++;
            }
        }
        /* Initial press + repeat #1 at 250ms pass; all repeats #2..#6 (and their mod churn) are silenced. */
        assert(downs_106 == 2);
        assert(ups_106 == 0);
        assert(total_downs == 5); /* 56, 29, 106 (initial) + 29, 106 (repeat #1) */

        /* Rapid double-tap (okarun trace 3): both Alt+Right taps play cleanly */
        static const ev_t trace_3[] = {
            {0.00, 56, 1}, {50.28, 29, 1}, {50.43, 56, 0}, {50.56, 106, 1}, {50.57, 106, 0},
            {75.70, 56, 1}, {100.98, 29, 0},
            {180.65, 29, 1}, {180.70, 56, 0}, {180.71, 106, 1}, {180.72, 106, 0},
            {205.84, 56, 1}, {231.03, 29, 0}, {281.01, 56, 0},
        };
        clackety_evdev_filter_reset(&f);
        downs_106 = 0;
        bool saw_final_alt_up = false;
        for (size_t i = 0; i < sizeof(trace_3) / sizeof(trace_3[0]); i++) {
            uint64_t t = BASE + (uint64_t)(trace_3[i].t_ms * 1e6);
            if (clackety_evdev_filter_event(&f, trace_3[i].code, trace_3[i].val, t)) {
                if (trace_3[i].code == 106 && trace_3[i].val == 1) downs_106++;
                if (trace_3[i].t_ms == 281.01 && trace_3[i].code == 56 && trace_3[i].val == 0) saw_final_alt_up = true;
            }
        }
        assert(downs_106 == 2);
        assert(saw_final_alt_up == true);

        /* Unrelated Shift+A immediately after Alt+Right synthetic tap is never suppressed */
        clackety_evdev_filter_reset(&f);
        assert(clackety_evdev_filter_event(&f, 56, 1, BASE + 0ULL) == true);
        assert(clackety_evdev_filter_event(&f, 29, 1, BASE + 50000000ULL) == true);
        assert(clackety_evdev_filter_event(&f, 56, 0, BASE + 50200000ULL) == true);
        assert(clackety_evdev_filter_event(&f, 106, 1, BASE + 50300000ULL) == true);
        assert(clackety_evdev_filter_event(&f, 106, 0, BASE + 50320000ULL) == false);
        assert(clackety_evdev_filter_event(&f, 42, 1, BASE + 70000000ULL) == true); /* Shift down */
        assert(clackety_evdev_filter_event(&f, 30, 1, BASE + 75000000ULL) == true); /* A down */
        assert(clackety_evdev_filter_event(&f, 30, 0, BASE + 135000000ULL) == true); /* A up */
        assert(clackety_evdev_filter_event(&f, 42, 0, BASE + 140000000ULL) == true); /* Shift up */
    }

    printf("  [ok] key_map, modifier tracker & evdev repeat filter\n");
}

static void test_wav_roundtrip(void) {
    char tmpl[] = "/tmp/clackety-wav-XXXXXX.wav";
    int fd = mkstemps(tmpl, 4);
    assert(fd >= 0);
    close(fd);

    float src[128];
    for (int i = 0; i < 128; i++) {
        src[i] = sinf((float)i * 0.25f) * 0.75f;
    }
    assert(clackety_write_wav_mono(tmpl, src, 128, 48000) == 0);

    float *dst = NULL;
    size_t count = 0;
    double sr = 0.0;
    assert(clackety_read_wav_mono(tmpl, &dst, &count, &sr) == 0);
    assert(count == 128);
    assert(sr == 48000.0);
    for (int i = 0; i < 128; i++) {
        assert(fabsf(dst[i] - src[i]) < 1.0f / 16384.0f);
    }
    free(dst);
    unlink(tmpl);
    printf("  [ok] WAV mono 16-bit round-trip\n");
}

static void test_packs_and_mixer(const char *sounds_dir) {
    const char *dirs[1] = { sounds_dir };
    const bool custom[1] = { false };
    clackety_pack_desc_t *descs = NULL;
    size_t count = clackety_discover_packs(dirs, custom, 1, &descs);
    assert(count == 12);
    assert(strcmp(descs[0].id, "ibm-model-m") == 0);
    assert(descs[0].stem_style == CLACKETY_STEM_BUCKLING_SPRING);
    assert(descs[0].is_retro_ibm == true);
    assert(strcmp(descs[0].year, "1986") == 0);
    assert(strlen(descs[0].summary) > 10);

    for (size_t i = 0; i < count; i++) {
        clackety_pack_t *p = clackety_load_pack(&descs[i]);
        assert(p != NULL);
        assert(p->sample_rate == 48000.0);
        assert(p->mapped_keys >= 95);
        assert(p->up_keys >= 90);
        assert(descs[i].accent_rgb[0] + descs[i].accent_rgb[1] + descs[i].accent_rgb[2] > 0.1f);

        clackety_slice_t s_a, s_sp, s_up;
        assert(clackety_pack_slice(p, 30, CLACKETY_PHASE_DOWN, &s_a));
        assert(clackety_pack_slice(p, 57, CLACKETY_PHASE_DOWN, &s_sp));
        assert(clackety_pack_slice(p, 30, CLACKETY_PHASE_UP, &s_up));
        assert(s_a.offset != s_sp.offset);
        clackety_free_pack(p);
    }

    clackety_pack_t *m_pack = clackety_load_pack(&descs[0]);
    assert(m_pack != NULL);
    clackety_mixer_t *mixer = clackety_mixer_create(48000.0, 1.0f);
    assert(mixer != NULL);

    float buf[512 * 2];
    float left[512], right[512];

    assert(clackety_mixer_render_interleaved(mixer, buf, 512) == true);
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == true);

    clackety_settings_t s;
    clackety_settings_default(&s);
    s.volume = 1.0;
    s.variation = 0.0;
    s.stereo_width = 0.0;
    s.pitch_shift = 0.0;

    clackety_slice_t f_slice;
    assert(clackety_pack_slice(m_pack, 33, CLACKETY_PHASE_DOWN, &f_slice));
    assert(clackety_mixer_trigger(mixer, m_pack, 33, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_interleaved(mixer, buf, 256) == false);
    for (int i = 0; i < 256 && i < f_slice.count; i++) {
        float expected = m_pack->samples[f_slice.offset + i];
        if (fabsf(expected) < 0.85f) {
            assert(fabsf(buf[i * 2] - expected) < 1e-5f);
            assert(fabsf(buf[i * 2 + 1] - expected) < 1e-5f);
        }
    }

    clackety_mixer_stop_all(mixer);
    assert(clackety_mixer_render_planar(mixer, left, right, 64) == true);
    assert(clackety_mixer_trigger(mixer, m_pack, 33, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_planar(mixer, left, right, 256) == false);
    for (int i = 0; i < 256 && i < f_slice.count; i++) {
        float expected = m_pack->samples[f_slice.offset + i];
        if (fabsf(expected) < 0.85f) {
            assert(fabsf(left[i] - expected) < 1e-5f);
            assert(fabsf(right[i] - expected) < 1e-5f);
        }
    }

    clackety_mixer_stop_all(mixer);
    assert(clackety_mixer_render_planar(mixer, left, right, 64) == true);
    s.stereo_width = 0.6;
    assert(clackety_mixer_trigger(mixer, m_pack, 30, CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f));
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == false);
    float pkL = 0.0f, pkR = 0.0f;
    for (int i = 0; i < 512; i++) {
        if (fabsf(left[i]) > pkL) pkL = fabsf(left[i]);
        if (fabsf(right[i]) > pkR) pkR = fabsf(right[i]);
    }
    assert(pkL > 0.05f && pkL > pkR);

    for (int i = 0; i < 80; i++) {
        clackety_mixer_trigger(mixer, m_pack, (uint16_t)(16 + (i % 20)), CLACKETY_PHASE_DOWN, &s, 0.0, 1.0f);
    }
    assert(clackety_mixer_render_planar(mixer, left, right, 512) == false);
    for (int i = 0; i < 512; i++) {
        assert(isfinite(left[i]) && fabsf(left[i]) < 0.99f);
        assert(isfinite(right[i]) && fabsf(right[i]) < 0.99f);
    }

    clackety_mixer_destroy(mixer);
    clackety_free_pack(m_pack);
    free(descs);
    printf("  [ok] packs (12 bundled + metadata) & mixer (planar/interleaved, panning, 80-voice limiter)\n");
}

static void test_engine_lifecycle(const char *sounds_dir) {
    char tmpdir[] = "/tmp/clackety-eng-XXXXXX";
    assert(mkdtemp(tmpdir) != NULL);
    char custom_dir[512], cfg_path[512];
    snprintf(custom_dir, sizeof(custom_dir), "%s/packs", tmpdir);
    snprintf(cfg_path, sizeof(cfg_path), "%s/config.json", tmpdir);

    clackety_engine_opts_t opts = {0};
    opts.bundled_sounds_override = sounds_dir;
    opts.custom_sounds_override = custom_dir;
    opts.config_path_override = cfg_path;
    opts.disable_audio = true;
    opts.disable_input = true;
    opts.disable_hotkey = true;

    clackety_engine_t *e = clackety_engine_create(&opts);
    assert(e != NULL);

    clackety_status_t st;
    clackety_engine_get_status(e, &st);
    assert(st.is_first_launch == true);
    assert(strcmp(st.settings.pack_id, "ibm-model-m") == 0);
    assert(st.settings.is_enabled == true);

    assert(clackety_engine_select_pack(e, "cherry-mx-blue", false));
    clackety_engine_set_volume(e, 0.55);
    clackety_engine_set_pitch(e, 0.12);
    clackety_engine_set_enabled(e, false, false);
    clackety_engine_set_window_active(e, true);
    clackety_engine_inject_local_key(e, 33, CLACKETY_PHASE_DOWN);
    assert(clackety_engine_is_key_down_foreground(e, 33) == true);
    clackety_engine_inject_local_key(e, 33, CLACKETY_PHASE_UP);
    assert(clackety_engine_is_key_down_foreground(e, 33) == false);
    clackety_engine_destroy(e);

    e = clackety_engine_create(&opts);
    assert(e != NULL);
    clackety_engine_get_status(e, &st);
    assert(st.is_first_launch == false);
    assert(strcmp(st.settings.pack_id, "cherry-mx-blue") == 0);
    assert(fabs(st.settings.volume - 0.55) < 0.001);
    assert(fabs(st.settings.pitch_shift - 0.12) < 0.001);
    assert(st.settings.is_enabled == false);

    clackety_engine_reset_tuning(e);
    clackety_engine_get_status(e, &st);
    assert(fabs(st.settings.pitch_shift) < 0.001);
    assert(fabs(st.settings.variation - 0.25) < 0.001);

    /* trigger_key respects mute, play_modifiers, play_key_up, and counters */
    uint64_t clacks_before = st.session_clacks;
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == false); /* still muted */
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before);

    clackety_engine_set_enabled(e, true, false);
    clackety_engine_set_play_modifiers(e, false);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == false);
    assert(clackety_engine_trigger_key(e, 30, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    clackety_engine_set_play_modifiers(e, true);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    clackety_engine_set_play_keyup(e, false);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_UP) == false);
    clackety_engine_set_play_keyup(e, true);
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_UP) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    assert(clackety_engine_remove_custom_pack(e, "ibm-model-m") == false);

    /* Constant / absolute volume math (cubic slider scale matching PipeWire/KDE) */
    {
        float t_lin = clackety_cubic_to_linear(0.40);
        assert(fabsf(t_lin - 0.064f) < 1e-5f);
        assert(clackety_constant_volume_gain(t_lin, 0.343f, true) == 0.0f);   /* muted */
        assert(clackety_constant_volume_gain(t_lin, 0.0f, false) == 0.0f);    /* S = 0 */
        assert(clackety_constant_volume_gain(0.0f, 0.50f, false) == 0.0f);    /* T = 0 */
        assert(clackety_constant_volume_gain(t_lin, 0.027f, false) == 1.0f);  /* 30% < 40% */
        assert(clackety_constant_volume_gain(t_lin, 0.064f, false) == 1.0f);  /* 40% == 40% */
        float g70 = clackety_constant_volume_gain(t_lin, 0.343f, false);      /* 70% > 40% */
        assert(fabsf(g70 * 0.343f - t_lin) < 1e-5f);
        float g100 = clackety_constant_volume_gain(t_lin, 1.0f, false);       /* 100% > 40% */
        assert(fabsf(g100 * 1.0f - t_lin) < 1e-5f);
    }

    /* Constant volume & per-sink targets on engine */
    {
        const char *spk = "audio_effect.j413-convolver";
        const char *hp  = "alsa_output.platform-sound.HiFi__Headphones__sink";

        clackety_engine_set_volume(e, 0.40);
        clackety_engine_set_constant_volume(e, true);
        clackety_engine_get_status(e, &st);
        assert(st.settings.constant_volume == true);
        assert(st.sink_known == false);
        /* Unknown sink falls back to normal pow(v, 1.55) curve */
        assert(fabsf(st.effective_gain - clackety_volume_to_linear(0.40)) < 1e-5f);

        /* Speaker at 70% (S = 0.70^3 = 0.343); adjusting Clackety updates speaker target only */
        clackety_engine_set_sink_state(e, spk, 0.343f, false);
        clackety_engine_set_volume(e, 0.50);
        clackety_engine_get_status(e, &st);
        assert(fabs(st.settings.volume - 0.40) < 1e-4); /* global fallback preserved */
        assert(fabs(st.effective_target_volume - 0.50) < 1e-4);
        assert(fabsf(st.effective_gain * 0.343f - clackety_cubic_to_linear(0.50)) < 1e-5f);

        /* Speaker lowered to 40% (S = 0.064 == T_lin for 40%) -> gain 1.0 flat */
        clackety_engine_set_sink_state(e, spk, 0.064f, false);
        assert(clackety_engine_set_sink_target(e, spk, 0.40) == true);
        clackety_engine_get_status(e, &st);
        assert(fabsf(st.effective_gain - 1.0f) < 1e-5f);

        /* Muted sink -> gain 0.0 */
        clackety_engine_set_sink_state(e, spk, 0.343f, true);
        clackety_engine_get_status(e, &st);
        assert(st.effective_gain == 0.0f);

        /* Switch to headphones (S = 0.30^3 = 0.027 < 0.40^3 = 0.064) -> capped at 1.0, falls back to 0.40 */
        clackety_engine_set_sink_state(e, hp, 0.027f, false);
        clackety_engine_get_status(e, &st);
        assert(fabs(st.effective_target_volume - 0.40) < 1e-4);
        assert(st.effective_gain == 1.0f);

        /* Explicit per-sink target for headphones doesn't affect speakers */
        assert(clackety_engine_set_sink_target(e, hp, 0.15) == true);
        clackety_engine_get_status(e, &st);
        assert(fabs(st.effective_target_volume - 0.15) < 1e-4);
        assert(fabsf(st.effective_gain * 0.027f - clackety_cubic_to_linear(0.15)) < 1e-5f);

        /* Clearing speaker override restores fallback (0.40) */
        assert(clackety_engine_clear_sink_target(e, spk) == true);
        clackety_engine_set_sink_state(e, spk, 0.80f, false);
        clackety_engine_get_status(e, &st);
        assert(fabs(st.effective_target_volume - 0.40) < 1e-4);
        assert(fabsf(st.effective_gain * 0.80f - clackety_cubic_to_linear(0.40)) < 1e-5f);

        /* Reload verifies constantVolume & sinkTargets persist */
        clackety_engine_destroy(e);
        e = clackety_engine_create(&opts);
        assert(e != NULL);
        clackety_engine_get_status(e, &st);
        assert(st.settings.constant_volume == true);
        assert(st.settings.sink_target_count == 1);
        assert(strcmp(st.settings.sink_targets[0].name, hp) == 0);
        assert(fabs(st.settings.sink_targets[0].volume - 0.15) < 1e-4);

        /* Restore defaults for subsequent tests */
        clackety_engine_clear_sink_target(e, hp);
        clackety_engine_set_constant_volume(e, false);
        clackety_engine_set_volume(e, 0.70);
    }

    /* suppress() blocks global input without flipping is_enabled or writing config */
    clackety_engine_get_status(e, &st);
    assert(st.settings.is_enabled == true);
    clacks_before = st.session_clacks;

    clackety_engine_suppress(e, 200);
    assert(clackety_engine_is_suppressed(e) == true);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.settings.is_enabled == true);
    assert(st.session_clacks == clacks_before);

    clackety_engine_suppress(e, 0);
    assert(clackety_engine_is_suppressed(e) == false);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    clackety_engine_suppress(e, 60);
    assert(clackety_engine_is_suppressed(e) == true);
    usleep(90000);
    assert(clackety_engine_is_suppressed(e) == false);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    clackety_engine_destroy(e);

    /* Config without ignoredKeys should not emit the key */
    {
        FILE *cf = fopen(cfg_path, "rb");
        assert(cf != NULL);
        char cbuf[2048];
        size_t n = fread(cbuf, 1, sizeof(cbuf) - 1, cf);
        fclose(cf);
        cbuf[n] = '\0';
        assert(strstr(cbuf, "ignoredKeys") == NULL);
    }

    /* ignoredKeys parses 0..255, suppresses global input only, and round-trips on save */
    {
        FILE *cf = fopen(cfg_path, "wb");
        assert(cf != NULL);
        fputs("{\n"
              "  \"isEnabled\": true,\n"
              "  \"packID\": \"ibm-model-m\",\n"
              "  \"playModifiers\": true,\n"
              "  \"ignoredKeys\": [97, 100, -1, 300]\n"
              "}\n", cf);
        fclose(cf);
    }
    e = clackety_engine_create(&opts);
    assert(e != NULL);
    clackety_engine_get_status(e, &st);
    assert((st.settings.ignored_keys[97 >> 6] & (1ULL << (97 & 63))) != 0);
    assert((st.settings.ignored_keys[100 >> 6] & (1ULL << (100 & 63))) != 0);
    clacks_before = st.session_clacks;

    /* Global input ignores 97 but plays 30 */
    clackety_engine_inject_local_key(e, 97, CLACKETY_PHASE_DOWN);
    clackety_engine_inject_local_key(e, 30, CLACKETY_PHASE_DOWN);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 1);

    /* Explicit IPC trigger still plays ignored key 97 */
    assert(clackety_engine_trigger_key(e, 97, CLACKETY_PHASE_DOWN) == true);
    clackety_engine_get_status(e, &st);
    assert(st.session_clacks == clacks_before + 2);

    /* Save preserves ignoredKeys */
    clackety_engine_set_volume(e, 0.70);
    clackety_engine_destroy(e);
    {
        FILE *cf = fopen(cfg_path, "rb");
        assert(cf != NULL);
        char cbuf[2048];
        size_t n = fread(cbuf, 1, sizeof(cbuf) - 1, cf);
        fclose(cf);
        cbuf[n] = '\0';
        assert(strstr(cbuf, "\"ignoredKeys\": [97, 100]") != NULL);
    }

    unlink(cfg_path);
    rmdir(custom_dir);
    rmdir(tmpdir);
    printf("  [ok] engine lifecycle, suppress, ignoredKeys & foreground key tracking\n");
}

int main(int argc, char **argv) {
    const char *sounds = argc > 1 ? argv[1] : "Resources/Sounds";
    printf("Running Clackety core tests (%s)...\n", sounds);
    test_key_map_and_modifiers();
    test_wav_roundtrip();
    test_packs_and_mixer(sounds);
    test_engine_lifecycle(sounds);
    printf("All Clackety core tests passed.\n");
    return 0;
}
