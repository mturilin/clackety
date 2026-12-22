#include "clackety_core.h"

#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static uint16_t read_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void write_u16_le(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static char *read_entire_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long len = ftell(f);
    if (len <= 0 || len > 128 * 1024 * 1024) { fclose(f); return NULL; }
    rewind(f);
    char *buf = (char *)malloc((size_t)len + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)len, f);
    fclose(f);
    if (got != (size_t)len) { free(buf); return NULL; }
    buf[len] = '\0';
    if (out_size) *out_size = (size_t)len;
    return buf;
}

int clackety_read_wav_mono(const char *path, float **out_samples, size_t *out_count, double *out_rate) {
    size_t size = 0;
    uint8_t *data = (uint8_t *)read_entire_file(path, &size);
    if (!data || size < 44) { free(data); return -1; }
    if (memcmp(data, "RIFF", 4) != 0 || memcmp(data + 8, "WAVE", 4) != 0) { free(data); return -1; }

    uint16_t audio_fmt = 0, channels = 0, bits = 0;
    uint32_t sample_rate = 0;
    size_t data_off = 0, data_len = 0;

    size_t pos = 12;
    while (pos + 8 <= size) {
        const uint8_t *cid = data + pos;
        uint32_t csize = read_u32_le(data + pos + 4);
        size_t payload = pos + 8;
        size_t end = payload + csize;
        if (end > size) end = size;

        if (memcmp(cid, "fmt ", 4) == 0 && end - payload >= 16) {
            audio_fmt = read_u16_le(data + payload);
            channels = read_u16_le(data + payload + 2);
            sample_rate = read_u32_le(data + payload + 4);
            bits = read_u16_le(data + payload + 14);
            if (audio_fmt == 0xFFFE && end - payload >= 26) {
                audio_fmt = read_u16_le(data + payload + 24);
            }
        } else if (memcmp(cid, "data", 4) == 0) {
            data_off = payload;
            data_len = end - payload;
            break;
        }
        pos = payload + csize + (csize & 1u);
    }

    if (data_len == 0 || channels == 0 || sample_rate < 8000 || (bits != 16 && bits != 24 && bits != 32)) {
        free(data);
        return -1;
    }

    size_t bps = bits / 8;
    size_t stride = (size_t)channels * bps;
    size_t frames = data_len / stride;
    float *out = (float *)calloc(frames > 0 ? frames : 1, sizeof(float));
    if (!out) { free(data); return -1; }

    const uint8_t *base = data + data_off;
    float inv_ch = 1.0f / (float)channels;

    if (audio_fmt == 1 && bits == 16) {
        const float scale = 1.0f / 32768.0f;
        for (size_t i = 0; i < frames; i++) {
            float sum = 0.0f;
            const uint8_t *fp = base + i * stride;
            for (uint16_t c = 0; c < channels; c++) {
                sum += (float)(int16_t)read_u16_le(fp + c * 2);
            }
            out[i] = sum * scale * inv_ch;
        }
    } else if (audio_fmt == 1 && bits == 24) {
        const float scale = 1.0f / 8388608.0f;
        for (size_t i = 0; i < frames; i++) {
            float sum = 0.0f;
            const uint8_t *fp = base + i * stride;
            for (uint16_t c = 0; c < channels; c++) {
                const uint8_t *p = fp + c * 3;
                uint32_t u = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16);
                sum += (float)(((int32_t)(u << 8)) >> 8);
            }
            out[i] = sum * scale * inv_ch;
        }
    } else if (audio_fmt == 1 && bits == 32) {
        const float scale = 1.0f / 2147483648.0f;
        for (size_t i = 0; i < frames; i++) {
            float sum = 0.0f;
            const uint8_t *fp = base + i * stride;
            for (uint16_t c = 0; c < channels; c++) {
                sum += (float)(int32_t)read_u32_le(fp + c * 4);
            }
            out[i] = sum * scale * inv_ch;
        }
    } else if (audio_fmt == 3 && bits == 32) {
        for (size_t i = 0; i < frames; i++) {
            float sum = 0.0f;
            const uint8_t *fp = base + i * stride;
            for (uint16_t c = 0; c < channels; c++) {
                uint32_t u = read_u32_le(fp + c * 4);
                float fv = 0.0f;
                memcpy(&fv, &u, sizeof(float));
                sum += fv;
            }
            out[i] = sum * inv_ch;
        }
    } else {
        free(out);
        free(data);
        return -1;
    }

    free(data);
    *out_samples = out;
    *out_count = frames;
    *out_rate = (double)sample_rate;
    return 0;
}

int clackety_write_wav_mono(const char *path, const float *samples, size_t count, int sample_rate) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t data_size = (uint32_t)(count * 2);
    uint8_t hdr[44];
    memcpy(hdr + 0, "RIFF", 4);
    write_u32_le(hdr + 4, 36 + data_size);
    memcpy(hdr + 8, "WAVE", 4);
    memcpy(hdr + 12, "fmt ", 4);
    write_u32_le(hdr + 16, 16);
    write_u16_le(hdr + 20, 1);
    write_u16_le(hdr + 22, 1);
    write_u32_le(hdr + 24, (uint32_t)sample_rate);
    write_u32_le(hdr + 28, (uint32_t)sample_rate * 2);
    write_u16_le(hdr + 32, 2);
    write_u16_le(hdr + 34, 16);
    memcpy(hdr + 36, "data", 4);
    write_u32_le(hdr + 40, data_size);
    if (fwrite(hdr, 1, 44, f) != 44) { fclose(f); return -1; }

    for (size_t i = 0; i < count; i++) {
        float x = samples[i];
        if (x < -1.0f) x = -1.0f;
        if (x > 1.0f) x = 1.0f;
        int16_t v = (int16_t)lroundf(x * 32767.0f);
        uint8_t b[2];
        write_u16_le(b, (uint16_t)v);
        if (fwrite(b, 1, 2, f) != 2) { fclose(f); return -1; }
    }
    fclose(f);
    return 0;
}

/* --- Minimal, UTF-8-capable JSON parser for Clackety pack.json --- */

static const char *skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static void append_utf8(char *out, size_t *n, size_t cap, unsigned int cp) {
    if (!out || cap == 0) return;
    if (cp < 0x80) {
        if (*n + 1 < cap) out[(*n)++] = (char)cp;
    } else if (cp < 0x800) {
        if (*n + 2 < cap) {
            out[(*n)++] = (char)(0xC0 | (cp >> 6));
            out[(*n)++] = (char)(0x80 | (cp & 0x3F));
        }
    } else if (cp < 0x10000) {
        if (*n + 3 < cap) {
            out[(*n)++] = (char)(0xE0 | (cp >> 12));
            out[(*n)++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            out[(*n)++] = (char)(0x80 | (cp & 0x3F));
        }
    }
}

static const char *parse_json_string(const char *p, char *out, size_t out_cap) {
    p = skip_ws(p);
    if (*p != '"') return NULL;
    p++;
    size_t n = 0;
    while (*p && *p != '"') {
        unsigned char ch = (unsigned char)*p++;
        if (ch == '\\' && *p) {
            char esc = *p++;
            switch (esc) {
                case '"':  ch = '"'; break;
                case '\\': ch = '\\'; break;
                case '/':  ch = '/'; break;
                case 'n':  ch = '\n'; break;
                case 'r':  ch = '\r'; break;
                case 't':  ch = '\t'; break;
                case 'u': {
                    unsigned int cp = 0;
                    for (int i = 0; i < 4 && isxdigit((unsigned char)p[i]); i++) {
                        char h = p[i];
                        cp <<= 4;
                        if (h >= '0' && h <= '9') cp |= (unsigned int)(h - '0');
                        else if (h >= 'a' && h <= 'f') cp |= (unsigned int)(h - 'a' + 10);
                        else cp |= (unsigned int)(h - 'A' + 10);
                    }
                    for (int i = 0; i < 4 && *p; i++) p++;
                    append_utf8(out, &n, out_cap, cp);
                    continue;
                }
                default: ch = (unsigned char)esc; break;
            }
        }
        if (out && n + 1 < out_cap) out[n++] = (char)ch;
    }
    if (*p != '"') return NULL;
    if (out && out_cap > 0) out[n] = '\0';
    return p + 1;
}

static const char *skip_json_value(const char *p);

static const char *skip_json_object(const char *p) {
    p = skip_ws(p);
    if (*p != '{') return NULL;
    p = skip_ws(p + 1);
    if (*p == '}') return p + 1;
    while (*p) {
        p = parse_json_string(p, NULL, 0);
        if (!p) return NULL;
        p = skip_ws(p);
        if (*p != ':') return NULL;
        p = skip_json_value(p + 1);
        if (!p) return NULL;
        p = skip_ws(p);
        if (*p == ',') { p++; continue; }
        if (*p == '}') return p + 1;
        return NULL;
    }
    return NULL;
}

static const char *skip_json_array(const char *p) {
    p = skip_ws(p);
    if (*p != '[') return NULL;
    p = skip_ws(p + 1);
    if (*p == ']') return p + 1;
    while (*p) {
        p = skip_json_value(p);
        if (!p) return NULL;
        p = skip_ws(p);
        if (*p == ',') { p++; continue; }
        if (*p == ']') return p + 1;
        return NULL;
    }
    return NULL;
}

static const char *skip_json_value(const char *p) {
    p = skip_ws(p);
    if (*p == '"') return parse_json_string(p, NULL, 0);
    if (*p == '{') return skip_json_object(p);
    if (*p == '[') return skip_json_array(p);
    if (*p == '-' || isdigit((unsigned char)*p)) {
        char *end = NULL;
        (void)strtod(p, &end);
        return end > p ? end : NULL;
    }
    if (strncmp(p, "true", 4) == 0) return p + 4;
    if (strncmp(p, "false", 5) == 0) return p + 5;
    if (strncmp(p, "null", 4) == 0) return p + 4;
    return NULL;
}

static const char *parse_int_pair(const char *p, int *a, int *b) {
    p = skip_ws(p);
    if (*p != '[') return NULL;
    char *end = NULL;
    long v0 = strtol(skip_ws(p + 1), &end, 10);
    if (end == skip_ws(p + 1)) return NULL;
    p = skip_ws(end);
    if (*p != ',') return NULL;
    long v1 = strtol(skip_ws(p + 1), &end, 10);
    if (end == skip_ws(p + 1)) return NULL;
    p = skip_ws(end);
    if (*p != ']') return NULL;
    *a = (int)v0;
    *b = (int)v1;
    return p + 1;
}

static const char *parse_rgb3(const char *p, float rgb[3]) {
    p = skip_ws(p);
    if (*p != '[') return NULL;
    p++;
    for (int i = 0; i < 3; i++) {
        p = skip_ws(p);
        char *end = NULL;
        rgb[i] = (float)strtod(p, &end);
        if (end == p) return NULL;
        p = skip_ws(end);
        if (i < 2) {
            if (*p != ',') return NULL;
            p++;
        }
    }
    if (*p != ']') return NULL;
    return p + 1;
}

static bool contains_ci(const char *hay, const char *needle) {
    size_t nlen = strlen(needle);
    if (nlen == 0) return true;
    for (; *hay; hay++) {
        if (strncasecmp(hay, needle, nlen) == 0) return true;
    }
    return false;
}

static void infer_style_defaults(clackety_pack_desc_t *d) {
    const char *n = d->name;
    d->stem_style = CLACKETY_STEM_CHERRY_MX;
    d->accent_rgb[0] = 0.24f; d->accent_rgb[1] = 0.56f; d->accent_rgb[2] = 0.86f;
    d->housing_rgb[0] = 0.22f; d->housing_rgb[1] = 0.23f; d->housing_rgb[2] = 0.26f;
    d->is_retro_ibm = false;

    if (contains_ci(n, "ibm") || contains_ci(n, "model m") || contains_ci(n, "model f") || contains_ci(n, "buckl")) {
        d->stem_style = CLACKETY_STEM_BUCKLING_SPRING;
        d->accent_rgb[0] = 0.72f; d->accent_rgb[1] = 0.48f; d->accent_rgb[2] = 0.20f;
        d->housing_rgb[0] = 0.84f; d->housing_rgb[1] = 0.81f; d->housing_rgb[2] = 0.74f;
        d->is_retro_ibm = true;
    } else if (contains_ci(n, "topre") || contains_ci(n, "hhkb")) {
        d->stem_style = CLACKETY_STEM_TOPRE;
        d->accent_rgb[0] = 0.56f; d->accent_rgb[1] = 0.36f; d->accent_rgb[2] = 0.82f;
    } else if (contains_ci(n, "box") || contains_ci(n, "jade") || contains_ci(n, "navy")) {
        d->stem_style = CLACKETY_STEM_BOX;
        d->accent_rgb[0] = 0.12f; d->accent_rgb[1] = 0.69f; d->accent_rgb[2] = 0.54f;
        d->housing_rgb[0] = 0.86f; d->housing_rgb[1] = 0.90f; d->housing_rgb[2] = 0.89f;
    } else if (contains_ci(n, "blue")) {
        d->accent_rgb[0] = 0.09f; d->accent_rgb[1] = 0.58f; d->accent_rgb[2] = 0.90f;
    } else if (contains_ci(n, "green")) {
        d->accent_rgb[0] = 0.11f; d->accent_rgb[1] = 0.62f; d->accent_rgb[2] = 0.40f;
    } else if (contains_ci(n, "brown")) {
        d->accent_rgb[0] = 0.58f; d->accent_rgb[1] = 0.36f; d->accent_rgb[2] = 0.22f;
    } else if (contains_ci(n, "red")) {
        d->accent_rgb[0] = 0.86f; d->accent_rgb[1] = 0.24f; d->accent_rgb[2] = 0.24f;
    } else if (contains_ci(n, "black") || contains_ci(n, "ink")) {
        d->accent_rgb[0] = 0.46f; d->accent_rgb[1] = 0.49f; d->accent_rgb[2] = 0.54f;
    }
}

int clackety_read_pack_desc(const char *dir_path, bool is_custom, clackety_pack_desc_t *out_desc) {
    char json_path[600];
    snprintf(json_path, sizeof(json_path), "%s/pack.json", dir_path);
    char *text = read_entire_file(json_path, NULL);
    if (!text) return -1;

    memset(out_desc, 0, sizeof(*out_desc));
    snprintf(out_desc->dir_path, sizeof(out_desc->dir_path), "%s", dir_path);
    snprintf(out_desc->audio_file, sizeof(out_desc->audio_file), "audio.wav");
    out_desc->order = is_custom ? 200 : 100;
    out_desc->is_custom = is_custom;

    bool has_stem = false, has_accent = false, has_housing = false, has_retro = false;
    clackety_stem_style_t parsed_stem = CLACKETY_STEM_CHERRY_MX;
    float parsed_accent[3] = {0}, parsed_housing[3] = {0};
    bool parsed_retro = false;

    const char *p = skip_ws(text);
    if (*p != '{') { free(text); return -1; }
    p++;
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') break;
        char key[64] = {0};
        p = parse_json_string(p, key, sizeof(key));
        if (!p) break;
        p = skip_ws(p);
        if (*p != ':') break;
        p = skip_ws(p + 1);

        if (strcmp(key, "id") == 0) {
            p = parse_json_string(p, out_desc->id, sizeof(out_desc->id));
        } else if (strcmp(key, "name") == 0) {
            p = parse_json_string(p, out_desc->name, sizeof(out_desc->name));
        } else if (strcmp(key, "shortName") == 0) {
            p = parse_json_string(p, out_desc->short_name, sizeof(out_desc->short_name));
        } else if (strcmp(key, "subtitle") == 0) {
            p = parse_json_string(p, out_desc->subtitle, sizeof(out_desc->subtitle));
        } else if (strcmp(key, "year") == 0) {
            p = parse_json_string(p, out_desc->year, sizeof(out_desc->year));
        } else if (strcmp(key, "badge") == 0) {
            p = parse_json_string(p, out_desc->badge, sizeof(out_desc->badge));
        } else if (strcmp(key, "summary") == 0) {
            p = parse_json_string(p, out_desc->summary, sizeof(out_desc->summary));
        } else if (strcmp(key, "author") == 0) {
            p = parse_json_string(p, out_desc->author, sizeof(out_desc->author));
        } else if (strcmp(key, "license") == 0) {
            p = parse_json_string(p, out_desc->license_name, sizeof(out_desc->license_name));
        } else if (strcmp(key, "audioFile") == 0) {
            p = parse_json_string(p, out_desc->audio_file, sizeof(out_desc->audio_file));
        } else if (strcmp(key, "stemStyle") == 0) {
            char st[32] = {0};
            p = parse_json_string(p, st, sizeof(st));
            if (p) {
                has_stem = true;
                if (strcmp(st, "bucklingSpring") == 0) parsed_stem = CLACKETY_STEM_BUCKLING_SPRING;
                else if (strcmp(st, "box") == 0) parsed_stem = CLACKETY_STEM_BOX;
                else if (strcmp(st, "topre") == 0) parsed_stem = CLACKETY_STEM_TOPRE;
                else parsed_stem = CLACKETY_STEM_CHERRY_MX;
            }
        } else if (strcmp(key, "accentRGB") == 0) {
            p = parse_rgb3(p, parsed_accent);
            if (p) has_accent = true;
        } else if (strcmp(key, "housingRGB") == 0) {
            p = parse_rgb3(p, parsed_housing);
            if (p) has_housing = true;
        } else if (strcmp(key, "isRetroIBM") == 0) {
            if (strncmp(p, "true", 4) == 0) { parsed_retro = true; has_retro = true; p += 4; }
            else if (strncmp(p, "false", 5) == 0) { parsed_retro = false; has_retro = true; p += 5; }
            else p = skip_json_value(p);
        } else if (strcmp(key, "order") == 0) {
            char *end = NULL;
            out_desc->order = (int)strtol(p, &end, 10);
            p = end > p ? end : NULL;
        } else {
            p = skip_json_value(p);
        }
        if (!p) break;
        p = skip_ws(p);
        if (*p == ',') p++;
    }

    free(text);
    if (out_desc->id[0] == '\0' || out_desc->name[0] == '\0') return -1;

    infer_style_defaults(out_desc);
    if (has_stem) out_desc->stem_style = parsed_stem;
    if (has_accent) memcpy(out_desc->accent_rgb, parsed_accent, sizeof(parsed_accent));
    if (has_housing) memcpy(out_desc->housing_rgb, parsed_housing, sizeof(parsed_housing));
    if (has_retro) out_desc->is_retro_ibm = parsed_retro;

    if (out_desc->short_name[0] == '\0') snprintf(out_desc->short_name, sizeof(out_desc->short_name), "%s", out_desc->name);
    if (out_desc->badge[0] == '\0') snprintf(out_desc->badge, sizeof(out_desc->badge), "%s", is_custom ? "Imported" : "Recorded");
    if (out_desc->year[0] == '\0') snprintf(out_desc->year, sizeof(out_desc->year), "%s", out_desc->is_retro_ibm ? "IBM" : "REC");
    if (out_desc->summary[0] == '\0') snprintf(out_desc->summary, sizeof(out_desc->summary), "Real recorded keyboard soundpack.");
    if (out_desc->subtitle[0] == '\0') snprintf(out_desc->subtitle, sizeof(out_desc->subtitle), "%s", is_custom ? "Imported Pack" : "Recorded");
    return 0;
}

static int compare_descs(const void *a, const void *b) {
    const clackety_pack_desc_t *da = (const clackety_pack_desc_t *)a;
    const clackety_pack_desc_t *db = (const clackety_pack_desc_t *)b;
    if (da->order != db->order) return da->order - db->order;
    return strcasecmp(da->name, db->name);
}

size_t clackety_discover_packs(const char *const *search_dirs, const bool *is_custom_flags, size_t dir_count,
                               clackety_pack_desc_t **out_descs) {
    size_t cap = 16, count = 0;
    clackety_pack_desc_t *list = (clackety_pack_desc_t *)calloc(cap, sizeof(clackety_pack_desc_t));
    if (!list) return 0;

    for (size_t d = 0; d < dir_count; d++) {
        if (!search_dirs[d] || !search_dirs[d][0]) continue;
        DIR *dir = opendir(search_dirs[d]);
        if (!dir) continue;

        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            char sub[512];
            snprintf(sub, sizeof(sub), "%s/%s", search_dirs[d], ent->d_name);
            struct stat st;
            if (stat(sub, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

            clackety_pack_desc_t desc;
            if (clackety_read_pack_desc(sub, is_custom_flags ? is_custom_flags[d] : false, &desc) != 0) {
                continue;
            }
            bool dup = false;
            for (size_t i = 0; i < count; i++) {
                if (strcmp(list[i].id, desc.id) == 0) { dup = true; break; }
            }
            if (dup) continue;

            if (count == cap) {
                cap *= 2;
                clackety_pack_desc_t *grown = (clackety_pack_desc_t *)realloc(list, cap * sizeof(clackety_pack_desc_t));
                if (!grown) break;
                list = grown;
            }
            list[count++] = desc;
        }
        closedir(dir);
    }

    if (count > 1) qsort(list, count, sizeof(clackety_pack_desc_t), compare_descs);
    *out_descs = list;
    return count;
}

static void append_slice(clackety_slice_t **arr, size_t *count, clackety_slice_t s) {
    clackety_slice_t *grown = (clackety_slice_t *)realloc(*arr, (*count + 1) * sizeof(clackety_slice_t));
    if (!grown) return;
    grown[*count] = s;
    *arr = grown;
    *count += 1;
}

clackety_pack_t *clackety_load_pack(const clackety_pack_desc_t *desc) {
    if (!desc) return NULL;
    char json_path[600], wav_path[650];
    snprintf(json_path, sizeof(json_path), "%s/pack.json", desc->dir_path);
    snprintf(wav_path, sizeof(wav_path), "%s/%s", desc->dir_path, desc->audio_file);

    float *samples = NULL;
    size_t total_samples = 0;
    double sample_rate = 48000.0;
    if (clackety_read_wav_mono(wav_path, &samples, &total_samples, &sample_rate) != 0) return NULL;

    char *text = read_entire_file(json_path, NULL);
    if (!text) { free(samples); return NULL; }

    clackety_pack_t *pack = (clackety_pack_t *)calloc(1, sizeof(clackety_pack_t));
    if (!pack) { free(samples); free(text); return NULL; }
    pack->desc = *desc;
    pack->samples = samples;
    pack->total_samples = total_samples;
    pack->sample_rate = sample_rate;

    const char *p = skip_ws(text);
    if (*p == '{') {
        p++;
        while (*p) {
            p = skip_ws(p);
            if (*p == '}') break;
            char key[64] = {0};
            p = parse_json_string(p, key, sizeof(key));
            if (!p) break;
            p = skip_ws(p);
            if (*p != ':') break;
            p = skip_ws(p + 1);

            if (strcmp(key, "keys") == 0 && *p == '{') {
                p++;
                while (*p) {
                    p = skip_ws(p);
                    if (*p == '}') { p++; break; }
                    char w3c[64] = {0};
                    p = parse_json_string(p, w3c, sizeof(w3c));
                    if (!p) break;
                    p = skip_ws(p);
                    if (*p != ':') break;
                    p = skip_ws(p + 1);
                    if (*p != '{') { p = skip_json_value(p); }
                    else {
                        p++;
                        clackety_slice_t down = {0, 0}, up = {0, 0};
                        while (*p) {
                            p = skip_ws(p);
                            if (*p == '}') { p++; break; }
                            char field[32] = {0};
                            p = parse_json_string(p, field, sizeof(field));
                            if (!p) break;
                            p = skip_ws(p);
                            if (*p != ':') break;
                            p = skip_ws(p + 1);
                            if (strcmp(field, "down") == 0) {
                                p = parse_int_pair(p, &down.offset, &down.count);
                            } else if (strcmp(field, "up") == 0) {
                                if (strncmp(p, "null", 4) == 0) p += 4;
                                else p = parse_int_pair(p, &up.offset, &up.count);
                            } else {
                                p = skip_json_value(p);
                            }
                            if (!p) break;
                            p = skip_ws(p);
                            if (*p == ',') p++;
                        }

                        int ev = clackety_w3c_to_evdev(w3c);
                        if (ev >= 0 && ev < CLACKETY_MAX_KEYCODES &&
                            down.count > 0 && down.offset >= 0 &&
                            (size_t)(down.offset + down.count) <= total_samples) {
                            clackety_category_t cat = clackety_evdev_category((uint16_t)ev);
                            pack->down_by_key[ev] = down;
                            append_slice(&pack->down_pools[cat], &pack->down_pool_counts[cat], down);
                            append_slice(&pack->all_down, &pack->all_down_count, down);
                            pack->mapped_keys++;

                            if (up.count > 0 && up.offset >= 0 &&
                                (size_t)(up.offset + up.count) <= total_samples) {
                                pack->up_by_key[ev] = up;
                                append_slice(&pack->up_pools[cat], &pack->up_pool_counts[cat], up);
                                append_slice(&pack->all_up, &pack->all_up_count, up);
                                pack->up_keys++;
                            }
                        }
                    }
                    if (!p) break;
                    p = skip_ws(p);
                    if (*p == ',') p++;
                }
            } else {
                p = skip_json_value(p);
            }
            if (!p) break;
            p = skip_ws(p);
            if (*p == ',') p++;
        }
    }

    free(text);
    if (pack->mapped_keys == 0) { clackety_free_pack(pack); return NULL; }
    return pack;
}

void clackety_free_pack(clackety_pack_t *pack) {
    if (!pack) return;
    free(pack->samples);
    for (int i = 0; i < CLACKETY_CAT_COUNT; i++) {
        free(pack->down_pools[i]);
        free(pack->up_pools[i]);
    }
    free(pack->all_down);
    free(pack->all_up);
    free(pack);
}

bool clackety_pack_slice(const clackety_pack_t *pack, uint16_t evdev_code, clackety_phase_t phase,
                         clackety_slice_t *out_slice) {
    if (!pack || !out_slice) return false;
    clackety_category_t cat = clackety_evdev_category(evdev_code);

    if (phase == CLACKETY_PHASE_DOWN) {
        if (evdev_code < CLACKETY_MAX_KEYCODES && pack->down_by_key[evdev_code].count > 0) {
            *out_slice = pack->down_by_key[evdev_code];
            return true;
        }
        if (pack->down_pool_counts[cat] > 0) {
            *out_slice = pack->down_pools[cat][evdev_code % pack->down_pool_counts[cat]];
            return true;
        }
        if (pack->down_pool_counts[CLACKETY_CAT_ALPHA] > 0) {
            *out_slice = pack->down_pools[CLACKETY_CAT_ALPHA][evdev_code % pack->down_pool_counts[CLACKETY_CAT_ALPHA]];
            return true;
        }
        if (pack->all_down_count > 0) {
            *out_slice = pack->all_down[evdev_code % pack->all_down_count];
            return true;
        }
        return false;
    } else {
        if (pack->all_up_count == 0) return false;
        if (evdev_code < CLACKETY_MAX_KEYCODES && pack->up_by_key[evdev_code].count > 0) {
            *out_slice = pack->up_by_key[evdev_code];
            return true;
        }
        if (pack->up_pool_counts[cat] > 0) {
            *out_slice = pack->up_pools[cat][evdev_code % pack->up_pool_counts[cat]];
            return true;
        }
        if (pack->up_pool_counts[CLACKETY_CAT_ALPHA] > 0) {
            *out_slice = pack->up_pools[CLACKETY_CAT_ALPHA][evdev_code % pack->up_pool_counts[CLACKETY_CAT_ALPHA]];
            return true;
        }
        *out_slice = pack->all_up[evdev_code % pack->all_up_count];
        return true;
    }
}
