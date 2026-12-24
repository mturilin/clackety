#include "clackety_core.h"

#include <string.h>

typedef struct {
    uint16_t evdev;
    int16_t mac_vk; /* -1 if no standard macOS virtual key code */
    const char *w3c;
    clackety_category_t cat;
    float col; /* 0.0 (left edge) .. 14.0 (right edge) */
} key_map_entry_t;

/* Canonical key table: Linux evdev KEY_* <-> macOS kVK_* <-> W3C KeyboardEvent.code */
static const key_map_entry_t KEY_TABLE[] = {
    /* Function row */
    { 1,    53, "Escape",         CLACKETY_CAT_SPECIAL,    0.0f },
    { 59,  122, "F1",             CLACKETY_CAT_SPECIAL,    1.5f },
    { 60,  120, "F2",             CLACKETY_CAT_SPECIAL,    2.5f },
    { 61,   99, "F3",             CLACKETY_CAT_SPECIAL,    3.5f },
    { 62,  118, "F4",             CLACKETY_CAT_SPECIAL,    4.5f },
    { 63,   96, "F5",             CLACKETY_CAT_SPECIAL,    5.8f },
    { 64,   97, "F6",             CLACKETY_CAT_SPECIAL,    6.8f },
    { 65,   98, "F7",             CLACKETY_CAT_SPECIAL,    7.8f },
    { 66,  100, "F8",             CLACKETY_CAT_SPECIAL,    8.8f },
    { 67,  101, "F9",             CLACKETY_CAT_SPECIAL,   10.1f },
    { 68,  109, "F10",            CLACKETY_CAT_SPECIAL,   11.1f },
    { 87,  103, "F11",            CLACKETY_CAT_SPECIAL,   12.1f },
    { 88,  111, "F12",            CLACKETY_CAT_SPECIAL,   13.1f },
    { 183, 105, "F13",            CLACKETY_CAT_SPECIAL,   13.8f },
    { 184, 107, "F14",            CLACKETY_CAT_SPECIAL,   13.9f },
    { 185, 113, "F15",            CLACKETY_CAT_SPECIAL,   14.0f },
    { 99,   -1, "PrintScreen",    CLACKETY_CAT_SPECIAL,   13.8f },
    { 70,   -1, "ScrollLock",     CLACKETY_CAT_SPECIAL,   14.0f },
    { 119,  -1, "Pause",          CLACKETY_CAT_SPECIAL,   14.0f },

    /* Number row */
    { 41,   50, "Backquote",      CLACKETY_CAT_ALPHA,      0.0f },
    { 2,    18, "Digit1",         CLACKETY_CAT_ALPHA,      1.0f },
    { 3,    19, "Digit2",         CLACKETY_CAT_ALPHA,      2.0f },
    { 4,    20, "Digit3",         CLACKETY_CAT_ALPHA,      3.0f },
    { 5,    21, "Digit4",         CLACKETY_CAT_ALPHA,      4.0f },
    { 6,    23, "Digit5",         CLACKETY_CAT_ALPHA,      5.0f },
    { 7,    22, "Digit6",         CLACKETY_CAT_ALPHA,      6.0f },
    { 8,    26, "Digit7",         CLACKETY_CAT_ALPHA,      7.0f },
    { 9,    28, "Digit8",         CLACKETY_CAT_ALPHA,      8.0f },
    { 10,   25, "Digit9",         CLACKETY_CAT_ALPHA,      9.0f },
    { 11,   29, "Digit0",         CLACKETY_CAT_ALPHA,     10.0f },
    { 12,   27, "Minus",          CLACKETY_CAT_ALPHA,     11.0f },
    { 13,   24, "Equal",          CLACKETY_CAT_ALPHA,     12.0f },
    { 14,   51, "Backspace",      CLACKETY_CAT_BACKSPACE, 13.5f },

    /* Top alpha row */
    { 15,   48, "Tab",            CLACKETY_CAT_WIDE,       0.3f },
    { 16,   12, "KeyQ",           CLACKETY_CAT_ALPHA,      1.5f },
    { 17,   13, "KeyW",           CLACKETY_CAT_ALPHA,      2.5f },
    { 18,   14, "KeyE",           CLACKETY_CAT_ALPHA,      3.5f },
    { 19,   15, "KeyR",           CLACKETY_CAT_ALPHA,      4.5f },
    { 20,   17, "KeyT",           CLACKETY_CAT_ALPHA,      5.5f },
    { 21,   16, "KeyY",           CLACKETY_CAT_ALPHA,      6.5f },
    { 22,   32, "KeyU",           CLACKETY_CAT_ALPHA,      7.5f },
    { 23,   34, "KeyI",           CLACKETY_CAT_ALPHA,      8.5f },
    { 24,   31, "KeyO",           CLACKETY_CAT_ALPHA,      9.5f },
    { 25,   35, "KeyP",           CLACKETY_CAT_ALPHA,     10.5f },
    { 26,   33, "BracketLeft",    CLACKETY_CAT_ALPHA,     11.5f },
    { 27,   30, "BracketRight",   CLACKETY_CAT_ALPHA,     12.5f },
    { 43,   42, "Backslash",      CLACKETY_CAT_WIDE,      13.7f },

    /* Home row */
    { 58,   57, "CapsLock",       CLACKETY_CAT_WIDE,       0.4f },
    { 30,    0, "KeyA",           CLACKETY_CAT_ALPHA,      1.8f },
    { 31,    1, "KeyS",           CLACKETY_CAT_ALPHA,      2.8f },
    { 32,    2, "KeyD",           CLACKETY_CAT_ALPHA,      3.8f },
    { 33,    3, "KeyF",           CLACKETY_CAT_ALPHA,      4.8f },
    { 34,    5, "KeyG",           CLACKETY_CAT_ALPHA,      5.8f },
    { 35,    4, "KeyH",           CLACKETY_CAT_ALPHA,      6.8f },
    { 36,   38, "KeyJ",           CLACKETY_CAT_ALPHA,      7.8f },
    { 37,   40, "KeyK",           CLACKETY_CAT_ALPHA,      8.8f },
    { 38,   37, "KeyL",           CLACKETY_CAT_ALPHA,      9.8f },
    { 39,   41, "Semicolon",      CLACKETY_CAT_ALPHA,     10.8f },
    { 40,   39, "Quote",          CLACKETY_CAT_ALPHA,     11.8f },
    { 28,   36, "Enter",          CLACKETY_CAT_ENTER,     13.4f },

    /* Bottom alpha row */
    { 42,   56, "ShiftLeft",      CLACKETY_CAT_MODIFIER,   0.6f },
    { 86,   10, "IntlBackslash",  CLACKETY_CAT_ALPHA,      1.6f },
    { 44,    6, "KeyZ",           CLACKETY_CAT_ALPHA,      2.3f },
    { 45,    7, "KeyX",           CLACKETY_CAT_ALPHA,      3.3f },
    { 46,    8, "KeyC",           CLACKETY_CAT_ALPHA,      4.3f },
    { 47,    9, "KeyV",           CLACKETY_CAT_ALPHA,      5.3f },
    { 48,   11, "KeyB",           CLACKETY_CAT_ALPHA,      6.3f },
    { 49,   45, "KeyN",           CLACKETY_CAT_ALPHA,      7.3f },
    { 50,   46, "KeyM",           CLACKETY_CAT_ALPHA,      8.3f },
    { 51,   43, "Comma",          CLACKETY_CAT_ALPHA,      9.3f },
    { 52,   47, "Period",         CLACKETY_CAT_ALPHA,     10.3f },
    { 53,   44, "Slash",          CLACKETY_CAT_ALPHA,     11.3f },
    { 54,   60, "ShiftRight",     CLACKETY_CAT_MODIFIER,  13.2f },

    /* Bottom modifier & space row */
    { 240,  63, "Fn",             CLACKETY_CAT_MODIFIER,   0.0f },
    { 29,   59, "ControlLeft",    CLACKETY_CAT_MODIFIER,   0.5f },
    { 125,  55, "MetaLeft",       CLACKETY_CAT_MODIFIER,   1.8f },
    { 56,   58, "AltLeft",        CLACKETY_CAT_MODIFIER,   3.1f },
    { 57,   49, "Space",          CLACKETY_CAT_SPACE,      7.0f },
    { 100,  61, "AltRight",       CLACKETY_CAT_MODIFIER,  10.6f },
    { 126,  54, "MetaRight",      CLACKETY_CAT_MODIFIER,  11.8f },
    { 127,  -1, "ContextMenu",    CLACKETY_CAT_MODIFIER,  12.4f },
    { 97,   62, "ControlRight",   CLACKETY_CAT_MODIFIER,  13.0f },

    /* Navigation & arrows */
    { 110, 114, "Insert",         CLACKETY_CAT_SPECIAL,   14.0f },
    { 102, 115, "Home",           CLACKETY_CAT_SPECIAL,   14.0f },
    { 104, 116, "PageUp",         CLACKETY_CAT_SPECIAL,   14.0f },
    { 111, 117, "Delete",         CLACKETY_CAT_BACKSPACE, 14.0f },
    { 107, 119, "End",            CLACKETY_CAT_SPECIAL,   14.0f },
    { 109, 121, "PageDown",       CLACKETY_CAT_SPECIAL,   14.0f },
    { 103, 126, "ArrowUp",        CLACKETY_CAT_SPECIAL,   13.5f },
    { 105, 123, "ArrowLeft",      CLACKETY_CAT_SPECIAL,   12.8f },
    { 108, 125, "ArrowDown",      CLACKETY_CAT_SPECIAL,   13.5f },
    { 106, 124, "ArrowRight",     CLACKETY_CAT_SPECIAL,   14.0f },

    /* Numpad */
    { 69,   71, "NumLock",        CLACKETY_CAT_SPECIAL,   14.0f },
    { 98,   75, "NumpadDivide",   CLACKETY_CAT_ALPHA,     14.0f },
    { 55,   67, "NumpadMultiply", CLACKETY_CAT_ALPHA,     14.0f },
    { 74,   78, "NumpadSubtract", CLACKETY_CAT_ALPHA,     14.0f },
    { 78,   69, "NumpadAdd",      CLACKETY_CAT_WIDE,      14.0f },
    { 96,   76, "NumpadEnter",    CLACKETY_CAT_ENTER,     14.0f },
    { 83,   65, "NumpadDecimal",  CLACKETY_CAT_ALPHA,     14.0f },
    { 82,   82, "Numpad0",        CLACKETY_CAT_WIDE,      14.0f },
    { 79,   83, "Numpad1",        CLACKETY_CAT_ALPHA,     14.0f },
    { 80,   84, "Numpad2",        CLACKETY_CAT_ALPHA,     14.0f },
    { 81,   85, "Numpad3",        CLACKETY_CAT_ALPHA,     14.0f },
    { 75,   86, "Numpad4",        CLACKETY_CAT_ALPHA,     14.0f },
    { 76,   87, "Numpad5",        CLACKETY_CAT_ALPHA,     14.0f },
    { 77,   88, "Numpad6",        CLACKETY_CAT_ALPHA,     14.0f },
    { 71,   89, "Numpad7",        CLACKETY_CAT_ALPHA,     14.0f },
    { 72,   91, "Numpad8",        CLACKETY_CAT_ALPHA,     14.0f },
    { 73,   92, "Numpad9",        CLACKETY_CAT_ALPHA,     14.0f },
    { 117,  81, "NumpadEqual",    CLACKETY_CAT_ALPHA,     14.0f }
};

static const size_t KEY_TABLE_LEN = sizeof(KEY_TABLE) / sizeof(KEY_TABLE[0]);

int clackety_w3c_to_evdev(const char *w3c_code) {
    if (!w3c_code) return -1;
    for (size_t i = 0; i < KEY_TABLE_LEN; i++) {
        if (strcmp(KEY_TABLE[i].w3c, w3c_code) == 0) {
            return (int)KEY_TABLE[i].evdev;
        }
    }
    return -1;
}

int clackety_macos_vk_to_evdev(uint16_t vk) {
    for (size_t i = 0; i < KEY_TABLE_LEN; i++) {
        if (KEY_TABLE[i].mac_vk == (int16_t)vk) {
            return (int)KEY_TABLE[i].evdev;
        }
    }
    return -1;
}

clackety_category_t clackety_evdev_category(uint16_t code) {
    for (size_t i = 0; i < KEY_TABLE_LEN; i++) {
        if (KEY_TABLE[i].evdev == code) {
            return KEY_TABLE[i].cat;
        }
    }
    return CLACKETY_CAT_ALPHA;
}

float clackety_evdev_pan(uint16_t code) {
    for (size_t i = 0; i < KEY_TABLE_LEN; i++) {
        if (KEY_TABLE[i].evdev == code) {
            if (KEY_TABLE[i].cat == CLACKETY_CAT_SPACE) return 0.0f;
            float p = (KEY_TABLE[i].col / 7.0f) - 1.0f;
            if (p < -1.0f) p = -1.0f;
            if (p > 1.0f) p = 1.0f;
            return p;
        }
    }
    return 0.0f;
}

bool clackety_evdev_is_modifier(uint16_t code) {
    switch (code) {
        case 29:  /* KEY_LEFTCTRL */
        case 42:  /* KEY_LEFTSHIFT */
        case 54:  /* KEY_RIGHTSHIFT */
        case 56:  /* KEY_LEFTALT */
        case 58:  /* KEY_CAPSLOCK */
        case 97:  /* KEY_RIGHTCTRL */
        case 100: /* KEY_RIGHTALT */
        case 125: /* KEY_LEFTMETA */
        case 126: /* KEY_RIGHTMETA */
        case 127: /* KEY_COMPOSE */
        case 240: /* Fn */
            return true;
        default:
            return false;
    }
}

void clackety_mod_tracker_reset(clackety_modifier_tracker_t *t) {
    if (!t) return;
    t->pressed_mask = 0;
    t->caps_lock_on = -1;
}

static bool resolve_mod(uint64_t flags, uint64_t bit, uint64_t pair, uint64_t generic_mask) {
    if ((flags & pair) != 0) return (flags & bit) != 0;
    return (flags & generic_mask) != 0;
}

clackety_mod_transition_t clackety_mod_tracker_handle_macos(
    clackety_modifier_tracker_t *t, uint16_t macos_vk, uint64_t raw_flags) {
    if (!t) return CLACKETY_MOD_NONE;

    const uint64_t DEV_LCTL   = 0x00000001ULL;
    const uint64_t DEV_LSHIFT = 0x00000002ULL;
    const uint64_t DEV_RSHIFT = 0x00000004ULL;
    const uint64_t DEV_LCMD   = 0x00000008ULL;
    const uint64_t DEV_RCMD   = 0x00000010ULL;
    const uint64_t DEV_LALT   = 0x00000020ULL;
    const uint64_t DEV_RALT   = 0x00000040ULL;
    const uint64_t DEV_RCTL   = 0x00002000ULL;

    const uint64_t MASK_ALPHA = 0x00010000ULL;
    const uint64_t MASK_SHIFT = 0x00020000ULL;
    const uint64_t MASK_CTL   = 0x00040000ULL;
    const uint64_t MASK_ALT   = 0x00080000ULL;
    const uint64_t MASK_CMD   = 0x00100000ULL;
    const uint64_t MASK_FN    = 0x00800000ULL;

    if (macos_vk == 57) { /* Caps Lock */
        int8_t is_on = (raw_flags & MASK_ALPHA) ? 1 : 0;
        if (t->caps_lock_on == is_on) return CLACKETY_MOD_NONE;
        t->caps_lock_on = is_on;
        return CLACKETY_MOD_TAP;
    }

    int slot = -1;
    bool is_down = false;
    switch (macos_vk) {
        case 56: slot = 0; is_down = resolve_mod(raw_flags, DEV_LSHIFT, DEV_LSHIFT | DEV_RSHIFT, MASK_SHIFT); break;
        case 60: slot = 1; is_down = resolve_mod(raw_flags, DEV_RSHIFT, DEV_LSHIFT | DEV_RSHIFT, MASK_SHIFT); break;
        case 59: slot = 2; is_down = resolve_mod(raw_flags, DEV_LCTL,   DEV_LCTL | DEV_RCTL,     MASK_CTL);   break;
        case 62: slot = 3; is_down = resolve_mod(raw_flags, DEV_RCTL,   DEV_LCTL | DEV_RCTL,     MASK_CTL);   break;
        case 58: slot = 4; is_down = resolve_mod(raw_flags, DEV_LALT,   DEV_LALT | DEV_RALT,     MASK_ALT);   break;
        case 61: slot = 5; is_down = resolve_mod(raw_flags, DEV_RALT,   DEV_LALT | DEV_RALT,     MASK_ALT);   break;
        case 55: slot = 6; is_down = resolve_mod(raw_flags, DEV_LCMD,   DEV_LCMD | DEV_RCMD,     MASK_CMD);   break;
        case 54: slot = 7; is_down = resolve_mod(raw_flags, DEV_RCMD,   DEV_LCMD | DEV_RCMD,     MASK_CMD);   break;
        case 63: slot = 8; is_down = (raw_flags & MASK_FN) != 0; break;
        default: return CLACKETY_MOD_NONE;
    }

    uint32_t bit = 1u << (uint32_t)slot;
    bool was_down = (t->pressed_mask & bit) != 0;
    if (is_down && !was_down) {
        t->pressed_mask |= bit;
        return CLACKETY_MOD_DOWN;
    }
    if (!is_down && was_down) {
        t->pressed_mask &= ~bit;
        return CLACKETY_MOD_UP;
    }
    return CLACKETY_MOD_NONE;
}

void clackety_evdev_filter_reset(clackety_evdev_filter_t *f) {
    if (!f) return;
    memset(f, 0, sizeof(*f));
}

bool clackety_evdev_filter_event(clackety_evdev_filter_t *f, uint16_t code, int value, uint64_t now_ns) {
    if (!f) return (value == 0 || value == 1);
    if (value != 0 && value != 1) return false;
    if (code >= 256) return true;

    static const uint64_t SYNTH_TAP_NS      = 5ULL * 1000000ULL;
    static const uint64_t BOUNCE_UP_DOWN_NS = 5ULL * 1000000ULL;
    static const uint64_t SYNTH_BURST_NS    = 95ULL * 1000000ULL;
    static const uint64_t MOD_LOOKBACK_NS   = 10ULL * 1000000ULL;
    static const uint16_t MOD_CODES[] = { 29, 42, 54, 56, 58, 97, 100, 125, 126, 127, 240 };

    if (f->synth_mod_until_ns > 0 && now_ns >= f->synth_mod_until_ns) {
        memset(f->synth_mods, 0, sizeof(f->synth_mods));
        f->synth_mod_until_ns = 0;
    }

    uint64_t bit = 1ULL << (code & 63u);
    bool is_mod = clackety_evdev_is_modifier(code);
    bool was_down = (f->pressed[code >> 6] & bit) != 0;
    bool in_synth_mod = is_mod && f->synth_mod_until_ns > 0 &&
                        (f->synth_mods[code >> 6] & bit) != 0;

    if (is_mod) f->mod_event_ns[code] = now_ns;

    if (value == 1) {
        f->pressed[code >> 6] |= bit;
        if (was_down) return false;

        uint64_t prev_up = f->up_ns[code];
        uint64_t prev_synth = f->synth_down_ns[code];
        f->down_ns[code] = now_ns;

        if (prev_up > 0 && now_ns >= prev_up && now_ns - prev_up < BOUNCE_UP_DOWN_NS) {
            if (in_synth_mod) f->synth_mod_until_ns = now_ns + SYNTH_BURST_NS;
            return false;
        }
        if (!is_mod && prev_synth > 0 && now_ns >= prev_synth && now_ns - prev_synth < SYNTH_BURST_NS) {
            f->synth_down_ns[code] = now_ns;
            f->synth_mod_until_ns = now_ns + SYNTH_BURST_NS;
            return false;
        }
        if (in_synth_mod) return false;
        return true;
    }

    /* value == 0 */
    f->pressed[code >> 6] &= ~bit;
    if (!was_down) return false;

    uint64_t prev_down = f->down_ns[code];
    f->up_ns[code] = now_ns;

    if (!is_mod && prev_down > 0 && now_ns >= prev_down && now_ns - prev_down < SYNTH_TAP_NS) {
        f->synth_down_ns[code] = prev_down;
        f->synth_mod_until_ns = now_ns + SYNTH_BURST_NS;
        for (size_t i = 0; i < sizeof(MOD_CODES) / sizeof(MOD_CODES[0]); i++) {
            uint16_t mc = MOD_CODES[i];
            uint64_t mt = f->mod_event_ns[mc];
            if (mt > 0 && now_ns >= mt && now_ns - mt <= MOD_LOOKBACK_NS) {
                f->synth_mods[mc >> 6] |= 1ULL << (mc & 63u);
            }
        }
        return false;
    }
    if (in_synth_mod) return false;
    return true;
}
