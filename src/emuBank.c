/*
 * SynthLib - common library for synthesizer editor applications.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/emuBank.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "emuBank.h"

#define MAX_SAMPLES         (4096)     // an E4B holds up to 1000; an SFZ names as many as it likes
#define EBL_HEADER_BASE     (2)        // notes §3: the sample header's offsets count from here in the E5S1 chunk
#define EBL_START_L         (0x48)     // then start R, end L, end R, loop start L and R, loop end L and R
#define EBL_RATE            (0x68)
#define EBL_OPTIONS         (0x6e)
#define EBL_OPTION_LOOP     (0x0001)
#define ZHDR_SAMPLE         (4)
#define ZHDR_ROOT           (10)
#define ETW_LOW             (4)
#define ETW_HIGH            (7)
#define PHDR_NAME           (12)       // UTF-16, from the Phdr tag
#define E5EV_STAGES_AT      (10)       // notes §5: then six stages of a time and a level, big-endian floats
#define E5EV_STAGE_BYTES    (9)
#define E5_VERSION_BYTES    (4)        // notes §11: every chunk of a voice starts with its version
#define E5FL_TYPE           (4)        // notes §11: 0x7F none, else on; then the cutoff, a float 0..1
#define E5FL_CUTOFF         (5)
#define E5FL_NONE           (0x7F)
#define E5OC_COARSE         (14)       // notes §11: semitones, signed
#define E5OC_FINE           (16)       // cents, a float
#define E5FL_Q              (9)        // notes §13: a float 0..1, Q / 127
#define E5CD_SOURCE         (4)        // notes §13: then the destination, then the amount in percent as a float
#define E5CD_AMOUNT         (6)
#define E5CD_SCALE          (1.27)     // notes §13: percent to E-mu's -127..127

struct tEmuBank {
    char                path[2048];
    uint8_t *           data;
    uint32_t            size;
    uint32_t            presetCount;
    uint32_t            presetBody[EMU_BANK_MAX_PRESETS];
    uint32_t            presetLength[EMU_BANK_MAX_PRESETS];
    char                presetName[EMU_BANK_MAX_PRESETS][EMU_BANK_PRESET_NAME_SIZE];
    tEmuSample *        pool[MAX_SAMPLES + 1]; // sample number -> its data, NULL until read (or unreadable)
    bool                poolTried[MAX_SAMPLES + 1];
    bool                e4b;                   // notes §8: an E-mu EOS bank, samples inside it
    bool                sfz;                   // notes §9: an SFZ instrument, one preset, its samples WAV files
    char *              text;                  // the SFZ's text, comments blanked
    struct tSfzSample * sfzSample;             // notes §9: each distinct file and loop the regions name, by number from 1
    uint32_t            sfzSampleCount;
    uint32_t            sampleBody[MAX_SAMPLES + 1];
    uint32_t            sampleLength[MAX_SAMPLES + 1];
};

static uint32_t read_u32_be(const uint8_t * p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static float read_f32_be(const uint8_t * p) {
    uint32_t u = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    float    f;

    memcpy(&f, &u, sizeof(f));
    return f;
}

static uint32_t read_u32_le(const uint8_t * p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint8_t * read_whole_file(const char * path, uint32_t * size) {
    FILE *    f = fopen(path, "rb");
    long      n;
    uint8_t * d = NULL;

    if (f == NULL) {
        return NULL;
    }

    if ((fseek(f, 0, SEEK_END) == 0) && ((n = ftell(f)) > 0) && (n < 0x7FFFFFFF) && (fseek(f, 0, SEEK_SET) == 0)) {
        d     = malloc((size_t)n);

        if ((d != NULL) && (fread(d, 1, (size_t)n, f) != (size_t)n)) {
            free(d);
            d = NULL;
        }
        *size = (uint32_t)n;
    }
    fclose(f);
    return d;
}

// The first chunk with this tag between `from` and `to`, at the top level; its body and length
static bool iff_find(const uint8_t * d, uint32_t from, uint32_t to, const char * tag, uint32_t * body, uint32_t * length) {
    for (uint32_t p = from; (p + 8u) <= to;) {
        uint32_t n = read_u32_be(d + p + 4);

        if (n > (to - p - 8u)) {
            return false;
        }

        if (memcmp(d + p, tag, 4) == 0) {
            *body   = p + 8u;
            *length = n;
            return true;
        }
        p += 8u + n + (n & 1u);
    }

    return false;
}

static void sample_free(tEmuSample * s) {
    if (s != NULL) {
        free(s->data[0]);

        if (s->data[1] != s->data[0]) {
            free(s->data[1]);
        }
        free(s);
    }
}

// notes §3: one .ebl - 16-bit little-endian frames, a stereo file's left channel whole and then its right
static tEmuSample * ebl_load(const char * path, uint32_t number) {
    uint32_t        size   = 0;
    uint8_t *       d      = read_whole_file(path, &size);
    uint32_t        body   = 0;
    uint32_t        length = 0;

    if (d == NULL) {
        return NULL;
    }

    if (  (size < 12) || (memcmp(d, "FORM", 4) != 0) || !iff_find(d, 12, size, "E5S1", &body, &length)
       || (length < (EBL_HEADER_BASE + EBL_OPTIONS + 2u))) {
        free(d);
        return NULL;
    }
    const uint8_t * h      = d + body + EBL_HEADER_BASE;
    uint32_t        limit  = length - EBL_HEADER_BASE;
    uint32_t        f[8];

    for (uint32_t i = 0; i < 8u; i++) {
        f[i] = read_u32_le(h + EBL_START_L + (4u * i));
    }

    uint32_t        startL = f[0], startR = f[1], endL = f[2], endR = f[3];
    uint32_t        rate   = read_u32_le(h + EBL_RATE);
    uint32_t        frames = ((endL >= startL) && (endL < limit)) ? (((endL - startL) / 2u) + 1u) : 0u;
    bool            stereo = (frames > 0u) && (startR > endL) && (endR < limit) && ((endR - startR) == (endL - startL));
    tEmuSample *    s      = calloc(1, sizeof(tEmuSample));

    if ((s == NULL) || (frames == 0u) || (rate < 1000u) || (rate > 192000u)) {
        free(s);
        free(d);
        return NULL;
    }
    s->channels  = stereo ? 2u : 1u;
    s->data[0]   = malloc(sizeof(float) * frames);
    s->data[1]   = stereo ? malloc(sizeof(float) * frames) : s->data[0];

    if ((s->data[0] == NULL) || (s->data[1] == NULL)) {
        sample_free(s);
        free(d);
        return NULL;
    }

    for (uint32_t c = 0; c < s->channels; c++) {
        const uint8_t * q = h + ((c == 0u) ? startL : startR);

        for (uint32_t i = 0; i < frames; i++) {
            s->data[c][i] = (float)(int16_t)((uint16_t)q[2u * i] | ((uint16_t)q[(2u * i) + 1u] << 8)) / 32768.0f;
        }
    }

    // notes §3: the stored loop end is the loop's last frame
    uint32_t loopS = (f[4] >= startL) ? ((f[4] - startL) / 2u) : 0u;
    uint32_t loopE = (f[6] >= startL) ? (((f[6] - startL) / 2u) + 1u) : 0u;

    s->frames    = frames;
    s->rate      = (double)rate;
    s->number    = number;
    s->loopEnd   = (loopE <= frames) ? loopE : frames;
    s->loopStart = loopS;
    s->looped    = ((((uint32_t)h[EBL_OPTIONS] | ((uint32_t)h[EBL_OPTIONS + 1] << 8)) & EBL_OPTION_LOOP) != 0u)
                   && ((loopS + 1u) < s->loopEnd);
    free(d);
    return s;
}

// notes §1: <bank folder>/SamplePool/<bank name>SL<nnn>.ebl
static bool sample_path(const char * bank, uint32_t number, char * out, size_t size) {
    const char * slash = strrchr(bank, '/');
    const char * back  = strrchr(bank, '\\');
    const char * leaf  = ((back != NULL) && ((slash == NULL) || (back > slash))) ? (back + 1) : ((slash != NULL) ? (slash + 1) : bank);
    const char * dot   = strrchr(leaf, '.');
    int          dir   = (int)(leaf - bank);
    int          stem  = (dot != NULL) ? (int)(dot - leaf) : (int)strlen(leaf);

    return snprintf(out, size, "%.*sSamplePool/%.*sSL%03u.ebl", dir, bank, stem, leaf, number) < (int)size;
}

typedef struct {
    tEmuBank *   bank;
    tEmuPreset * preset;
    int32_t      voiceKey[2];
    int32_t      voiceVel[2];
    uint32_t     voice;
    uint32_t     windows;         // ETW chunks seen since the voice or zone began
    uint32_t     envelopes;       // E5Ev chunks seen in the voice
    tEmuEnvelope env[3];          // notes §5: the amplifier's, the filter's and the auxiliary envelope, in that order
    tEmuFilter   filter;          // notes §11: the voice's
    double       tune;            // semitones
    tEmuCord     cord[EMU_CORDS]; // notes §13: the voice's own cords, when they are not the converter's template
    uint32_t     cords;
    bool         ownCords;
    bool         inVoice;

    bool         inZones;
    bool         started;       // a voice seen yet
    int32_t      zone;          // the zone the windows after a Zhdr narrow, or -1
} tWalk;

static const tEmuSample * pool_sample(tEmuBank * bank, uint32_t number) {
    if (!bank->poolTried[number]) {
        char file[2200];

        bank->poolTried[number] = true;

        if (sample_path(bank->path, number, file, sizeof(file))) {
            bank->pool[number] = ebl_load(file, number);
        }
    }
    return bank->pool[number];
}

static void walk_zone(tWalk * w, const uint8_t * z, uint32_t length) {
    tEmuPreset *       preset = w->preset;
    uint32_t           number = (length > ZHDR_ROOT) ? (((uint32_t)z[ZHDR_SAMPLE] << 8) | z[ZHDR_SAMPLE + 1]) : 0u;
    const tEmuSample * sample = ((number > 0u) && (number <= MAX_SAMPLES)) ? pool_sample(w->bank, number) : NULL;

    w->zone         = -1;

    if ((sample == NULL) || (preset->zoneCount >= EMU_BANK_MAX_ZONES)) {
        return;
    }
    tEmuZone *         zone   = &preset->zone[preset->zoneCount++];

    zone->sample    = sample;
    zone->rootNote  = z[ZHDR_ROOT];
    zone->keyLow    = w->voiceKey[0];
    zone->keyHigh   = w->voiceKey[1];
    zone->velLow    = w->voiceVel[0];
    zone->velHigh   = w->voiceVel[1];
    zone->voice     = w->voice;
    zone->amp       = w->env[0];
    zone->filterEnv = w->env[1];
    zone->auxEnv    = w->env[2];
    zone->filter    = w->filter;
    zone->tune      = w->tune;

    if (w->ownCords) {
        memcpy(zone->cord, w->cord, sizeof(zone->cord));
    }
    w->zone         = (int32_t)(preset->zoneCount - 1u);
    w->windows      = 0;
}

// notes §2: a voice's first two windows are its keys and velocities; a zone's narrow them
// notes §13: an .exb cutoff (0..1) as an E4 frequency (0..255) for its filter type, from the banks Emulator X was
// given converted from E4 ones: each type's frequencies and the floats they became
static const float   k4PoleCutoffFloat[] = {0.0905f, 0.0996f, 0.1038f, 0.1124f, 0.1241f, 0.1521f, 0.1557f, 0.1594f, 0.1735f, 0.1834f, 0.1952f, 0.2008f, 0.2036f, 0.2109f, 0.2189f, 0.2334f, 0.2415f, 0.2505f, 0.2550f, 0.2595f, 0.2775f, 0.2856f, 0.2888f, 0.2920f, 0.2952f, 0.3047f, 0.3111f, 0.3207f, 0.3239f, 0.3320f, 0.3360f, 0.3398f, 0.3437f, 0.3476f, 0.3514f, 0.3644f, 0.3696f, 0.3740f, 0.3826f, 0.3869f, 0.3912f, 0.3954f, 0.3998f, 0.4037f, 0.4073f, 0.4146f, 0.4183f, 0.4219f, 0.4290f, 0.4353f, 0.4384f, 0.4416f, 0.4447f, 0.4478f, 0.4509f, 0.4589f, 0.4669f, 0.4709f, 0.4816f, 0.4870f, 0.4966f, 0.5013f, 0.5059f, 0.5106f, 0.5153f, 0.5238f, 0.5314f, 0.5390f, 0.5467f, 0.5505f, 0.5543f, 0.5613f, 0.5675f, 0.5738f, 0.5769f, 0.5807f, 0.5882f, 0.5916f, 0.5949f, 0.5982f, 0.6015f, 0.6094f, 0.6136f, 0.6179f, 0.6221f, 0.6263f, 0.6306f, 0.6348f, 0.6391f, 0.6471f, 0.6506f, 0.6541f, 0.6575f, 0.6610f, 0.6645f, 0.6679f, 0.6714f, 0.6781f, 0.6810f, 0.6840f, 0.6869f, 0.6899f, 0.6928f, 0.6986f, 0.7092f, 0.7142f, 0.7193f, 0.7243f, 0.7289f, 0.7333f, 0.7523f, 0.7695f, 0.7850f, 0.7993f, 0.8125f, 0.8247f, 0.8361f, 0.8468f, 0.8568f, 0.8663f, 0.8753f, 0.8837f, 0.8918f, 0.8996f, 0.9070f, 0.9142f, 0.9276f, 0.9400f, 0.9516f, 0.9625f, 0.9727f, 0.9823f, 0.9914f};
static const uint8_t k4PoleCutoffFreq[]  = {0, 2, 3, 5, 9, 17, 18, 20, 24, 28, 33, 35, 36, 39, 41, 46, 48, 50, 52, 53, 57, 60, 61, 62, 63, 67, 69, 73, 74, 76, 78, 79, 80, 81, 82, 86, 87, 88, 91, 92, 93, 94, 95, 97, 98, 100, 101, 102, 105, 107, 108, 110, 111, 112, 113, 115, 118, 119, 123, 124, 126, 127, 129, 130, 131, 133, 136, 138, 140, 142, 143, 145, 147, 150, 151, 152, 155, 156, 157, 158, 159, 162, 163, 164, 165, 166, 168, 169, 170, 172, 173, 175, 176, 177, 178, 179, 181, 183, 184, 185, 187, 188, 189, 190, 192, 194, 195, 196, 197, 198, 200, 201, 202, 203, 204, 205, 207, 208, 209, 210, 211, 213, 214, 215, 216, 217, 218, 220, 221, 222, 223, 224, 226};

static const float   k2PoleCutoffFloat[] = {0.0905f, 0.1325f, 0.1483f, 0.2211f, 0.2488f, 0.2557f, 0.2627f, 0.2640f, 0.2696f, 0.2765f, 0.2834f, 0.2933f, 0.2984f, 0.3080f, 0.3143f, 0.3239f, 0.3325f, 0.3382f, 0.3439f, 0.3516f, 0.3611f, 0.3644f, 0.3706f, 0.3799f, 0.3923f, 0.4017f, 0.4095f, 0.4188f, 0.4280f, 0.4290f, 0.4353f, 0.4394f, 0.4548f, 0.4629f, 0.4709f, 0.4781f, 0.4852f, 0.5013f, 0.5153f, 0.5200f, 0.5238f, 0.5327f, 0.5454f, 0.5467f, 0.5543f, 0.5601f, 0.5644f, 0.5757f, 0.5769f, 0.5892f, 0.5982f, 0.6109f, 0.6136f, 0.6179f, 0.6223f, 0.6306f, 0.6338f, 0.6452f, 0.6471f, 0.6533f, 0.6575f, 0.6639f, 0.6719f, 0.6749f, 0.6816f, 0.6921f, 0.6986f, 0.7026f, 0.7092f, 0.7141f, 0.7193f, 0.7254f, 0.7333f, 0.7335f, 0.7435f, 0.7527f, 0.7635f, 0.7700f, 0.7798f, 0.7872f, 0.7946f, 0.8028f, 0.8108f, 0.8125f, 0.8171f, 0.8233f, 0.8303f, 0.8371f, 0.8437f, 0.8499f, 0.8580f, 0.8638f, 0.8702f, 0.8765f, 0.8818f, 0.8837f, 0.8874f, 0.8932f, 0.8987f, 0.9039f, 0.9070f, 0.9099f, 0.9142f, 0.9211f, 0.9265f, 0.9322f, 0.9392f, 0.9510f, 0.9564f, 0.9619f, 0.9743f, 0.9801f, 0.9867f, 0.9914f, 0.9930f, 0.9966f};
static const uint8_t k2PoleCutoffFreq[]  = {23, 32, 36, 55, 62, 64, 65, 66, 67, 69, 71, 73, 76, 77, 79, 81, 83, 85, 86, 87, 91, 92, 93, 95, 99, 101, 103, 105, 108, 109, 110, 111, 114, 117, 119, 121, 122, 126, 130, 131, 133, 134, 138, 139, 140, 141, 143, 145, 146, 149, 151, 154, 155, 156, 157, 159, 160, 163, 164, 165, 166, 168, 170, 171, 172, 175, 177, 178, 179, 181, 182, 183, 185, 186, 188, 190, 193, 195, 197, 199, 201, 203, 205, 206, 207, 208, 210, 212, 214, 215, 217, 219, 220, 222, 223, 224, 225, 226, 228, 229, 230, 231, 232, 233, 235, 236, 238, 241, 242, 244, 247, 248, 250, 251, 252, 253};

static double exb_cutoff(uint8_t type, float cutoff) {
    bool            four  = (type == 0x00) || (type == 0x02);   // the 4- and 6-pole lowpasses share a table
    const float *   at    = four ? k4PoleCutoffFloat : k2PoleCutoffFloat;
    const uint8_t * freq  = four ? k4PoleCutoffFreq : k2PoleCutoffFreq;
    int             count = four ? (int)(sizeof(k4PoleCutoffFreq)) : (int)(sizeof(k2PoleCutoffFreq));
    int             k     = 0;

    while ((k < (count - 2)) && (cutoff > at[k + 1])) {
        k++;
    }
    double          f     = freq[k] + ((cutoff - at[k]) * (freq[k + 1] - freq[k]) / (at[k + 1] - at[k]));   // straight on past the ends

    return fmax(0.0, fmin(255.0, f));
}

static bool template_cord(uint8_t source, uint8_t destination, float amount) {   // notes §13
    static const struct {
        uint8_t source, destination;
        float   amount;
    } kTemplate[] = {{22, 8, 100.0f}, {12, 56, 0.0f}, {96, 48, 0.0f}, {12, 64, 100.0f}, {17, 170, 6.0f}, {104, 48, 0.0f}, {81, 56, 0.0f}};

    for (size_t i = 0; i < (sizeof(kTemplate) / sizeof(kTemplate[0])); i++) {
        if ((kTemplate[i].source == source) && (kTemplate[i].destination == destination) && (fabsf(kTemplate[i].amount - amount) < 0.01f)) {
            return true;
        }
    }

    return false;
}

// notes §12: the chunk after one of `n` bytes at `p` - past its pad byte when it has one, as some banks write it
static bool chunk_tag(const uint8_t * d, uint32_t at, uint32_t to) {
    if ((at + 4u) > to) {
        return false;
    }

    for (uint32_t i = 0; i < 4u; i++) {
        uint8_t c = d[at + i];

        if (!(((c >= 'A') && (c <= 'Z')) || ((c >= 'a') && (c <= 'z')) || ((c >= '0') && (c <= '9')) || (c == ' '))) {
            return false;
        }
    }

    return true;
}

static uint32_t next_chunk(const uint8_t * d, uint32_t p, uint32_t n, uint32_t to) {
    uint32_t next = p + 8u + n;

    return ((n & 1u) && !(chunk_tag(d, next, to) && !chunk_tag(d, next + 1u, to))) ? (next + 1u) : next;
}

static void walk(tWalk * w, const uint8_t * d, uint32_t from, uint32_t to) {
    for (uint32_t p = from; (p + 8u) <= to;) {
        uint32_t        n    = read_u32_be(d + p + 4);
        const uint8_t * body = d + p + 8;

        if (n > (to - p - 8u)) {
            return;
        }

        if ((memcmp(d + p, "LIST", 4) == 0) && (n >= 4u)) {
            bool zones = (memcmp(body, "E5ZL", 4) == 0);

            w->inZones = w->inZones || zones;
            walk(w, d, p + 12u, p + 8u + n);
            w->inZones = w->inZones && !zones;
        } else if (memcmp(d + p, "E5V1", 4) == 0) {
            w->voice      += w->started ? 1u : 0u;
            w->started     = true;
            w->voiceKey[0] = 0;
            w->voiceKey[1] = 127;
            w->voiceVel[0] = 0;
            w->voiceVel[1] = 127;
            w->windows     = 0;
            w->zone        = -1;
            w->envelopes   = 0;
            memset(w->env, 0, sizeof(w->env));
            memset(&w->filter, 0, sizeof(w->filter));
            w->tune        = 0.0;
            w->cords       = 0;
            w->ownCords    = false;
            memset(w->cord, 0, sizeof(w->cord));
            w->inVoice     = true;
            walk(w, d, p + 8u, p + 8u + n);
            w->inVoice     = false;
        } else if (w->inVoice && (memcmp(d + p, "E5Fl", 4) == 0) && (n >= (E5FL_CUTOFF + 4u))) {
            bool    none = body[E5FL_TYPE] == E5FL_NONE;
            uint8_t type = body[E5FL_TYPE];
            double  q    = (n >= (E5FL_Q + 4u)) ? (read_f32_be(body + E5FL_Q) * 127.0) : 0.0;

            w->filter = (tEmuFilter){   // notes §11, §13: E-mu's filter id, the cutoff and Q
                .present = true,
                .type    = type,
                .freq    = none ? 255u : (uint8_t)lround(exb_cutoff(type, read_f32_be(body + E5FL_CUTOFF))),
                .q       = (uint8_t)lround(fmax(0.0, fmin(127.0, q))),
                .morph   = {64, 64, 64, 64, 64, 64},   // notes §14: not read, so flat
            };
        } else if (!w->inVoice && (memcmp(d + p, "E5IC", 4) == 0) && (n >= (E5_VERSION_BYTES + EMU_CONTROLLERS))) {
            for (int c = 0; c < EMU_CONTROLLERS; c++) {   // notes §13: 0xFF none
                w->preset->controller[c] = (body[E5_VERSION_BYTES + c] == 0xFFu) ? -1 : (int16_t)(body[E5_VERSION_BYTES + c] & 0x7Fu);
            }
        } else if (w->inVoice && (memcmp(d + p, "E5Cd", 4) == 0) && (n >= (E5CD_AMOUNT + 4u))) {
            uint8_t source      = body[E5CD_SOURCE];
            uint8_t destination = body[E5CD_SOURCE + 1];
            float   amount      = read_f32_be(body + E5CD_AMOUNT);

            if (((source != 0u) || (destination != 0u)) && (w->cords < EMU_CORDS)) {
                w->ownCords        |= !template_cord(source, destination, amount);
                w->cord[w->cords++] = (tEmuCord){
                    source, destination, (int8_t)lround(fmax(-127.0, fmin(127.0, amount * E5CD_SCALE)))
                };
            }
        } else if (w->inVoice && (memcmp(d + p, "E5Oc", 4) == 0) && (n >= (E5OC_FINE + 4u))) {
            w->tune = (double)(int8_t)body[E5OC_COARSE] + (read_f32_be(body + E5OC_FINE) / 100.0);
        } else if ((memcmp(d + p, "E5Ev", 4) == 0) && (n >= (E5EV_STAGES_AT + (EMU_ENV_STAGES * E5EV_STAGE_BYTES)))) {
            if (w->envelopes < 3u) {   // notes §5: the amplifier's first, then the filter's and the auxiliary
                tEmuEnvelope * e = &w->env[w->envelopes];

                e->present = true;

                for (uint32_t s = 0; s < EMU_ENV_STAGES; s++) {
                    e->time[s]  = read_f32_be(body + E5EV_STAGES_AT + (s * E5EV_STAGE_BYTES));
                    e->level[s] = read_f32_be(body + E5EV_STAGES_AT + (s * E5EV_STAGE_BYTES) + 4u);
                }
            }
            w->envelopes++;
        } else if (memcmp(d + p, "Zhdr", 4) == 0) {
            walk_zone(w, body, n);
        } else if ((memcmp(d + p, "ETW ", 4) == 0) && (n > ETW_HIGH)) {
            int32_t lo = body[ETW_LOW];
            int32_t hi = body[ETW_HIGH];

            if (!w->inZones && (w->windows < 2u)) {
                int32_t * range = (w->windows == 0u) ? w->voiceKey : w->voiceVel;

                range[0] = lo;
                range[1] = hi;
            } else if (w->inZones && (w->zone >= 0) && (w->windows < 2u)) {
                tEmuZone * zone = &w->preset->zone[w->zone];
                int32_t *  low  = (w->windows == 0u) ? &zone->keyLow : &zone->velLow;
                int32_t *  high = (w->windows == 0u) ? &zone->keyHigh : &zone->velHigh;

                *low  = (lo > *low) ? lo : *low;
                *high = (hi < *high) ? hi : *high;
            }
            w->windows++;
        }
        p = next_chunk(d, p, n, to);
    }
}

static bool bytes_contain(const uint8_t * d, uint32_t length, const char * tag) {
    for (uint32_t i = 0; (i + 4u) <= length; i++) {
        if (memcmp(d + i, tag, 4) == 0) {
            return true;
        }
    }

    return false;
}

// notes §2: UTF-16 in the Phdr, kept as ASCII
static void preset_name(const uint8_t * body, uint32_t length, uint32_t number, char * out, size_t size) {
    uint32_t at = 0;
    size_t   n  = 0;

    while (((at + 4u) <= length) && (memcmp(body + at, "Phdr", 4) != 0)) {
        at++;
    }

    for (uint32_t p = at + PHDR_NAME; ((at + 4u) <= length) && ((p + 1u) < length) && ((n + 1u) < size); p += 2u) {
        uint32_t c = (uint32_t)body[p] | ((uint32_t)body[p + 1] << 8);

        if (c == 0u) {
            break;
        }
        out[n++] = ((c >= 32u) && (c < 127u)) ? (char)c : '?';
    }

    while ((n > 0u) && (out[n - 1u] == ' ')) {
        n--;
    }
    out[n] = '\0';

    if (n == 0u) {
        snprintf(out, size, "Preset %u", (unsigned)(number + 1u));
    }
}

// ---- E-mu EOS banks (.E4B) - notes §8 -------------------------------------------------------------------------

#define E4_PRESET_VOICES         (0x12) // in an E4P1 body, after its 2-byte index
#define E4_PRESET_HEADER         (0x52)
#define E4_VOICE_HEADER          (0x11c)
#define E4_ZONE_BYTES            (22)
#define E4_VOICE_KEYS            (0x0c) // low at +0, high at +3; velocities at 0x10 and 0x13
#define E4_VOICE_TRANSPOSE       (0x20) // then coarse tune, then fine tune
#define E4_VOICE_AMP_ENV         (0x6c) // six stages of a rate and a level, bytes
#define E4_VOICE_FILTER          (0x38) // notes §10: type, then a spare byte, frequency, Q
#define E4_VOICE_FILTER_ENV      (0x7a) // notes §10: as the amplifier's, the levels signed
#define E4_VOICE_AUX_ENV         (0x88) // notes §10: as the filter envelope
#define E4_VOICE_LAGS            (0xa5) // notes §10: lag 0, a spare byte, lag 1
#define E4_VOICE_LFO1            (0x96) // notes §10: rate, shape, delay, variation, free-run; LFO 2 at 0x9e
#define E4_VOICE_LFO2            (0x9e)
#define E4_VOICE_CORDS           (0xbc) // notes §10: 18 of source, destination, amount and a spare byte
#define E4_VOICE_DELAY           (0x1a) // notes §14, to E4_PRESET_EFFECTS
#define E4_VOICE_OFFSET          (0x1e)
#define E4_VOICE_GLIDE           (0x23)
#define E4_VOICE_FIXED           (0x24)
#define E4_VOICE_SOLO            (0x25)
#define E4_VOICE_CHORUS          (0x27) // width, amount, a spare byte, delay
#define E4_VOICE_MORPH           (0x3e)
#define E4_PRESET_CONTROLLERS    (0x36)
#define E4_CONTROLLERS           (4)
#define E4_PRESET_EFFECTS        (0x3a)
#define E4_ZONE_SAMPLE           (0x08)
#define E4_ZONE_FINE             (0x0a) // 1/64 semitone, big-endian signed
#define E4_ZONE_ROOT             (0x0c)
#define E4_ZONE_VOLUME           (0x0d) // then pan
#define E4_VOICE_VOLUME          (0x34) // then pan
#define E4_SAMPLE_START_L        (0x14) // little-endian byte offsets from the sample's name: start L and R, end L and R,
#define E4_SAMPLE_LOOP_L         (0x24) // loop start L and R, loop end L and R
#define E4_SAMPLE_RATE           (0x34)
#define E4_SAMPLE_PITCH          (0x38) // the sample's pitch word, 1/64 semitone; untuned: trunc(768 log2(rate / 44053))
#define E4_SAMPLE_FLAGS          (0x3a)
#define E4_FLAG_LOOP             (0x0001)
#define E4_FLAG_LEFT             (0x0020)
#define E4_FLAG_RIGHT            (0x0040)
#define E4_PITCH_REFERENCE       (44053.0)
#define E4_RATE_SCALE            (254.0) // notes §8: a rate handed on as Emulator X stores it, 0.5 for 127

static uint16_t read_u16_be(const uint8_t * p) {
    return (uint16_t)(((uint32_t)p[0] << 8) | p[1]);
}

static uint16_t read_u16_le(const uint8_t * p) {
    return (uint16_t)(p[0] | ((uint32_t)p[1] << 8));
}

static float e4_channel(const uint8_t * body, uint32_t length, uint32_t at) {
    return (at + 1u < length) ? (float)(int16_t)read_u16_le(body + at) / 32768.0f : 0.0f;
}

// notes §8: one E3S1 sample - 16-bit little-endian frames, each channel a block of its own
static tEmuSample * e4_sample(const tEmuBank * bank, uint32_t number) {
    const uint8_t * b      = bank->data + bank->sampleBody[number];
    uint32_t        length = bank->sampleLength[number];

    if (length < E4_SAMPLE_FLAGS + 2u) {
        return NULL;
    }
    uint16_t        flags  = read_u16_le(b + E4_SAMPLE_FLAGS);
    bool            left   = (flags & E4_FLAG_LEFT) != 0u;
    bool            right  = (flags & E4_FLAG_RIGHT) != 0u;
    uint32_t        start  = read_u32_le(b + E4_SAMPLE_START_L + (left ? 0u : 4u));
    uint32_t        end    = read_u32_le(b + E4_SAMPLE_START_L + 8u + (left ? 0u : 4u));

    if ((end <= start) || (end > length)) {
        return NULL;
    }
    tEmuSample *    s      = calloc(1, sizeof(tEmuSample));

    if (s == NULL) {
        return NULL;
    }
    s->channels  = (left && right) ? 2u : 1u;
    s->frames    = (end - start) / 2u;
    s->data[0]   = malloc(sizeof(float) * s->frames);
    s->data[1]   = (s->channels == 2u) ? malloc(sizeof(float) * s->frames) : s->data[0];

    if ((s->data[0] == NULL) || (s->data[1] == NULL)) {
        sample_free(s);
        return NULL;
    }
    uint32_t        startR = read_u32_le(b + E4_SAMPLE_START_L + 4u);

    for (uint32_t i = 0; i < s->frames; i++) {
        s->data[0][i] = e4_channel(b, length, start + (2u * i));

        if (s->channels == 2u) {
            s->data[1][i] = e4_channel(b, length, startR + (2u * i));
        }
    }

    uint32_t        loopS  = read_u32_le(b + E4_SAMPLE_LOOP_L + (left ? 0u : 4u));
    uint32_t        loopE  = read_u32_le(b + E4_SAMPLE_LOOP_L + 8u + (left ? 0u : 4u));

    s->looped    = ((flags & E4_FLAG_LOOP) != 0u) && (loopS >= start) && (loopE > loopS) && (loopE <= end);
    s->loopStart = s->looped ? (loopS - start) / 2u : 0u;
    s->loopEnd   = s->looped ? (loopE - start) / 2u : s->frames;
    // notes §8: the recorded rate, retuned by whatever the pitch word holds beyond the one written for that rate
    double          rate   = (double)read_u32_le(b + E4_SAMPLE_RATE);
    int32_t         plain  = (rate > 0.0) ? (int32_t)(768.0 * log2(rate / E4_PITCH_REFERENCE)) : 0;
    int32_t         pitch  = (int16_t)read_u16_le(b + E4_SAMPLE_PITCH);

    s->rate      = ((rate > 1000.0) ? rate : (E4_PITCH_REFERENCE * pow(2.0, pitch / 768.0))) * ((rate > 1000.0) ? pow(2.0, (pitch - plain) / 768.0) : 1.0);
    s->number    = number;
    return s;
}

static const tEmuSample * e4_pool_sample(tEmuBank * bank, uint32_t number) {
    if ((number > MAX_SAMPLES) || (bank->sampleLength[number] == 0u)) {
        return NULL;
    }

    if (!bank->poolTried[number]) {
        bank->poolTried[number] = true;
        bank->pool[number]      = e4_sample(bank, number);
    }
    return bank->pool[number];
}

static int32_t clamp_i(int32_t v, int32_t lo, int32_t hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static tEmuWindow e4_window(const uint8_t * b) {
    return (tEmuWindow){
        b[0], b[1], b[2], b[3]
    };
}

// notes §14: how a voice starts and is doubled
static tEmuVoiceStart e4_voice_start(const uint8_t * vh) {
    return (tEmuVoiceStart){
        .fixedPitch   = vh[E4_VOICE_FIXED] != 0u,
        .solo         = vh[E4_VOICE_SOLO],
        .delayMs      = (uint16_t)read_u16_be(vh + E4_VOICE_DELAY),
        .startOffset  = vh[E4_VOICE_OFFSET + 1] & 0x7Fu,
        .glideRate    = vh[E4_VOICE_GLIDE] & 0x7Fu,
        .chorusAmount = vh[E4_VOICE_CHORUS + 1] & 0x7Fu,
        .chorusWidth  = (int8_t)vh[E4_VOICE_CHORUS],
        .chorusDelay  = (int8_t)vh[E4_VOICE_CHORUS + 3],
        .key          = {e4_window(vh + E4_VOICE_KEYS)},
        .velocity     = {e4_window(vh + E4_VOICE_KEYS + 4)},
        .fade         = e4_window(vh + E4_VOICE_KEYS + 8),
    };
}

// notes §14: the preset's two effects
static void e4_effects(const uint8_t * body, tEmuEffects * out) {
    const uint8_t * a = body + E4_PRESET_EFFECTS;
    const uint8_t * b = a + 8;

    *out = (tEmuEffects){
        .algorithmA = a[0], .decay = a[1], .damp = a[2], .bIntoA = a[3], .sendA = {a[4], a[5], a[6], a[7]},
        .algorithmB = b[0], .feedback = b[1], .rate = b[2], .delay = b[3], .sendB = {b[4], b[5], b[6], b[7]},
    };
}

// notes §8: a preset's voices, each a header and its zones; a zone plays within its own and its voice's ranges
static void e4_preset(tEmuBank * bank, const uint8_t * body, uint32_t length, tEmuPreset * out) {
    uint32_t voices = (length > E4_PRESET_VOICES + 2u) ? read_u16_be(body + E4_PRESET_VOICES) : 0u;
    uint32_t pos    = E4_PRESET_HEADER;

    if (length >= E4_PRESET_HEADER) {
        e4_effects(body, &out->effects);

        for (int c = 0; c < E4_CONTROLLERS; c++) {   // notes §14: the initial MIDI A..D
            out->controller[c] = (int8_t)body[E4_PRESET_CONTROLLERS + c];
        }
    }

    for (uint32_t v = 0; (v < voices) && (pos + E4_VOICE_HEADER <= length); v++) {
        const uint8_t * vh     = body + pos;
        uint32_t        size   = read_u16_be(vh);
        uint32_t        zones  = vh[2];
        tEmuEnvelope    amp = {.present = true}, filterEnv = {.present = true}, auxEnv = {.present = true};
        tEmuFilter      filter = {true, vh[E4_VOICE_FILTER], vh[E4_VOICE_FILTER + 2], vh[E4_VOICE_FILTER + 3], {0}};
        tEmuVoiceStart  start  = e4_voice_start(vh);
        tEmuCord        cord[EMU_CORDS];

        memcpy(filter.morph, vh + E4_VOICE_MORPH, sizeof(filter.morph));

        for (int c = 0; c < EMU_CORDS; c++) {
            cord[c] = (tEmuCord){
                vh[E4_VOICE_CORDS + (4 * c)], vh[E4_VOICE_CORDS + (4 * c) + 1], (int8_t)vh[E4_VOICE_CORDS + (4 * c) + 2]
            };
        }

        double          tune   = (double)(int8_t)vh[E4_VOICE_TRANSPOSE] + (double)(int8_t)vh[E4_VOICE_TRANSPOSE + 1]
                                 + ((double)(int8_t)vh[E4_VOICE_TRANSPOSE + 2] / 64.0);

        for (int k = 0; k < EMU_ENV_STAGES; k++) {
            amp.time[k]        = (float)(vh[E4_VOICE_AMP_ENV + (2 * k)] / E4_RATE_SCALE);
            amp.level[k]       = (float)floor((vh[E4_VOICE_AMP_ENV + (2 * k) + 1] & 0x7F) * 100.0 / 127.0 + 0.5);
            filterEnv.time[k]  = (float)(vh[E4_VOICE_FILTER_ENV + (2 * k)] / E4_RATE_SCALE);
            filterEnv.level[k] = (float)(round(fabs((double)(int8_t)vh[E4_VOICE_FILTER_ENV + (2 * k) + 1]) * 100.0 / 127.0)
                                         * (((int8_t)vh[E4_VOICE_FILTER_ENV + (2 * k) + 1] < 0) ? -1.0 : 1.0));
            auxEnv.time[k]     = (float)(vh[E4_VOICE_AUX_ENV + (2 * k)] / E4_RATE_SCALE);
            auxEnv.level[k]    = (float)(round(fabs((double)(int8_t)vh[E4_VOICE_AUX_ENV + (2 * k) + 1]) * 100.0 / 127.0)
                                         * (((int8_t)vh[E4_VOICE_AUX_ENV + (2 * k) + 1] < 0) ? -1.0 : 1.0));
        }

        for (uint32_t z = 0; (z < zones) && (out->zoneCount < EMU_BANK_MAX_ZONES); z++) {
            const uint8_t *    zb     = vh + E4_VOICE_HEADER + (E4_ZONE_BYTES * z);

            if ((pos + E4_VOICE_HEADER + (E4_ZONE_BYTES * (z + 1u))) > length) {
                break;
            }
            const tEmuSample * sample = e4_pool_sample(bank, read_u16_be(zb + E4_ZONE_SAMPLE));

            if (sample == NULL) {
                continue;
            }
            tEmuZone *         zone   = &out->zone[out->zoneCount++];

            zone->sample            = sample;
            zone->rootNote          = zb[E4_ZONE_ROOT];
            zone->keyLow            = clamp_i(zb[0], vh[E4_VOICE_KEYS], 127);
            zone->keyHigh           = clamp_i(zb[3], 0, vh[E4_VOICE_KEYS + 3]);
            zone->velLow            = clamp_i(zb[4], vh[E4_VOICE_KEYS + 4], 127);
            zone->velHigh           = clamp_i(zb[7], 0, vh[E4_VOICE_KEYS + 7]);
            zone->voice             = v;
            zone->tune              = tune + ((double)(int16_t)read_u16_be(zb + E4_ZONE_FINE) / 64.0);
            zone->volume            = (double)(int8_t)vh[E4_VOICE_VOLUME] + (double)(int8_t)zb[E4_ZONE_VOLUME]; // notes §8: dB, the voice's and the zone's
            zone->pan               = fmax(-1.0, fmin(1.0, ((double)(int8_t)vh[E4_VOICE_VOLUME + 1] + (double)(int8_t)zb[E4_ZONE_VOLUME + 1]) / 64.0));
            zone->amp               = amp;
            zone->filter            = filter;
            zone->filterEnv         = filterEnv;
            zone->auxEnv            = auxEnv;
            zone->lag[0]            = vh[E4_VOICE_LAGS];
            zone->lag[1]            = vh[E4_VOICE_LAGS + 2];
            zone->start             = start;
            zone->start.key[1]      = e4_window(zb);
            zone->start.velocity[1] = e4_window(zb + 4);

            for (int l = 0; l < 2; l++) {
                const uint8_t * lb = vh + ((l == 0) ? E4_VOICE_LFO1 : E4_VOICE_LFO2);

                zone->lfo[l] = (tEmuLfo){
                    true, lb[0], (int8_t)lb[1], lb[2], lb[3], lb[4] != 0
                };
            }

            memcpy(zone->cord, cord, sizeof(cord));
        }

        if (size < E4_VOICE_HEADER) {
            break;
        }
        pos += size;
    }
}

// notes §2: a preset counts when one of its voices holds a zone - some banks carry presets of text alone
static bool e4_has_zones(const uint8_t * body, uint32_t length) {
    uint32_t voices = read_u16_be(body + E4_PRESET_VOICES);
    uint32_t pos    = E4_PRESET_HEADER;

    for (uint32_t v = 0; (v < voices) && ((pos + E4_VOICE_HEADER) <= length); v++) {
        uint32_t size = read_u16_be(body + pos);

        if (body[pos + 2] > 0u) {
            return true;
        }

        if (size < E4_VOICE_HEADER) {
            break;
        }
        pos += size;
    }

    return false;
}

// one chunk: its type at `p`, a length counting the 2-byte index, the index, the body
static void e4_chunk(tEmuBank * bank, const uint8_t * d, uint32_t size, uint32_t p) {
    if ((p + 10u) > size) {
        return;
    }
    uint32_t n     = read_u32_be(d + p + 4);
    uint32_t index = read_u16_be(d + p + 8);
    uint32_t body  = p + 10u;

    if (n < 2u) {
        return;
    }

    if (n > (size - p - 8u)) {   // notes §8: some converters count the chunk's header in its length - the last overruns
        n = size - p - 8u;

        if (n < 2u) {
            return;
        }
    }

    if ((memcmp(d + p, "E3S1", 4) == 0) && (index <= MAX_SAMPLES)) {
        bank->sampleBody[index]   = body;
        bank->sampleLength[index] = n - 2u;
    } else if (  (memcmp(d + p, "E4P1", 4) == 0) && (bank->presetCount < EMU_BANK_MAX_PRESETS) && (n - 2u > E4_PRESET_HEADER)
              && e4_has_zones(d + body, n - 2u)) {
        uint32_t i = bank->presetCount++;
        uint32_t k = 16;

        bank->presetBody[i]   = body;
        bank->presetLength[i] = n - 2u;

        while ((k > 0u) && ((d[body + k - 1u] == ' ') || (d[body + k - 1u] == '\0'))) {
            k--;
        }
        snprintf(bank->presetName[i], sizeof(bank->presetName[i]), "%.*s", (int)k, (const char *)(d + body));
    }
}

// notes §8: the chunks from the table of contents when the bank has one (an entry whose offset does not land on its
// own type is stale and passed over), else by walking them as older banks need
static bool e4_open(tEmuBank * bank, const uint8_t * d, uint32_t size) {
    if ((size >= 20u) && (memcmp(d + 12, "TOC1", 4) == 0)) {
        uint32_t toc = read_u32_be(d + 16);

        for (uint32_t k = 0; (k < (toc / 32u)) && ((20u + (32u * (k + 1u))) <= size); k++) {
            const uint8_t * e  = d + 20u + (32u * k);
            uint32_t        at = read_u32_be(e + 8);

            if (((at + 4u) <= size) && (memcmp(d + at, e, 4) == 0)) {
                e4_chunk(bank, d, size, at);
            }
        }
    } else {
        for (uint32_t p = 12; (p + 10u) <= size;) {
            uint32_t n = read_u32_be(d + p + 4);

            if ((n < 2u) || (n > (size - p - 8u))) {
                break;
            }
            e4_chunk(bank, d, size, p);
            p += 8u + n + (n & 1u);
        }
    }
    // notes §2: and one of its zones names a sample the bank holds
    uint32_t kept = 0;

    for (uint32_t i = 0; i < bank->presetCount; i++) {
        const uint8_t * body   = d + bank->presetBody[i];
        uint32_t        length = bank->presetLength[i];
        uint32_t        voices = read_u16_be(body + E4_PRESET_VOICES);
        bool            any    = false;

        for (uint32_t v = 0, pos = E4_PRESET_HEADER; (v < voices) && !any && ((pos + E4_VOICE_HEADER) <= length); v++) {
            uint32_t size = read_u16_be(body + pos);

            for (uint32_t z = 0; (z < body[pos + 2]) && ((pos + E4_VOICE_HEADER + (E4_ZONE_BYTES * (z + 1u))) <= length); z++) {
                uint32_t number = read_u16_be(body + pos + E4_VOICE_HEADER + (E4_ZONE_BYTES * z) + E4_ZONE_SAMPLE);

                any = any || ((number <= MAX_SAMPLES) && (bank->sampleLength[number] > 0u));
            }

            if (size < E4_VOICE_HEADER) {
                break;
            }
            pos += size;
        }

        if (any) {
            bank->presetBody[kept]   = bank->presetBody[i];
            bank->presetLength[kept] = bank->presetLength[i];
            memmove(bank->presetName[kept], bank->presetName[i], sizeof(bank->presetName[i]));
            kept++;
        }
    }

    bank->presetCount = kept;
    bank->e4b         = true;
    return bank->presetCount > 0u;
}

// ---- SFZ instruments - notes §9 --------------------------------------------------------------------------------

typedef struct tSfzSample {
    char    path[1024];
    int     loopMode;           // 0 the file's own, 1 none, 2 one-shot, 3 continuous, 4 sustain
    int64_t loopStart, loopEnd; // frames, -1 when not given
} tSfzSample;

#define SFZ_MAX_OPCODES    (64)

typedef struct {
    char name[32];
    char value[1024];
} tSfzOpcode;

typedef struct {
    tSfzOpcode op[SFZ_MAX_OPCODES];
    int        count;
} tSfzScope;

static void sfz_set(tSfzScope * s, const char * name, const char * value) {
    for (int i = 0; i < s->count; i++) {
        if (strcmp(s->op[i].name, name) == 0) {
            snprintf(s->op[i].value, sizeof(s->op[i].value), "%s", value);
            return;
        }
    }

    if (s->count < SFZ_MAX_OPCODES) {
        snprintf(s->op[s->count].name, sizeof(s->op[s->count].name), "%s", name);
        snprintf(s->op[s->count].value, sizeof(s->op[s->count].value), "%s", value);
        s->count++;
    }
}

static const char * sfz_get(const tSfzScope *const * scopes, int depth, const char * name) {
    for (int d = depth - 1; d >= 0; d--) {   // the innermost scope that says
        for (int i = 0; i < scopes[d]->count; i++) {
            if (strcmp(scopes[d]->op[i].name, name) == 0) {
                return scopes[d]->op[i].value;
            }
        }
    }

    return NULL;
}

// notes §9: a key as a number or a note name - c4 is 60, sharps with #, flats with b
static int sfz_key(const char * v, int fallback) {
    static const int kSteps[7] = {9, 11, 0, 2, 4, 5, 7};   // a b c d e f g

    if (v == NULL) {
        return fallback;
    }

    while (*v == ' ') {
        v++;
    }

    if (((*v >= '0') && (*v <= '9')) || (*v == '-')) {
        return atoi(v);
    }
    char             c         = (char)((*v >= 'A' && *v <= 'Z') ? (*v + 32) : *v);

    if ((c < 'a') || (c > 'g')) {
        return fallback;
    }
    int              n         = kSteps[c - 'a'];

    v++;

    if (*v == '#') {
        n++;
        v++;
    } else if (*v == 'b') {
        n--;
        v++;
    }
    return n + (12 * (atoi(v) + 1));
}

static double sfz_num(const char * v, double fallback) {
    return (v != NULL) ? atof(v) : fallback;
}

// notes §9: the text with comments blanked, so the opcodes are all that is left
static void sfz_strip(char * t) {
    for (char * p = t; *p != '\0'; p++) {
        if ((p[0] == '/') && (p[1] == '/')) {
            while ((*p != '\0') && (*p != '\n')) {
                *p++ = ' ';
            }

            if (*p == '\0') {
                break;
            }
        } else if ((p[0] == '/') && (p[1] == '*')) {
            while ((*p != '\0') && !((p[0] == '*') && (p[1] == '/'))) {
                if (*p != '\n') {
                    *p = ' ';
                }
                p++;
            }

            if (*p != '\0') {
                p[0] = ' ';
                p[1] = ' ';
                p++;
            }
        }
    }
}

static bool sfz_name_char(char c) {
    return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '_');
}

// notes §9: an opcode's value runs to the end of its line or to the next opcode or header, so a file name may hold spaces
static const char * sfz_value_end(const char * v) {
    const char * end = v;

    while ((*end != '\0') && (*end != '\n') && (*end != '\r') && (*end != '<')) {
        if ((*end == ' ') || (*end == '\t')) {
            const char * q = end;

            while ((*q == ' ') || (*q == '\t')) {
                q++;
            }
            const char * n = q;

            while (sfz_name_char(*n)) {
                n++;
            }

            if ((n > q) && (*n == '=')) {
                break;
            }
        }
        end++;
    }

    while ((end > v) && ((end[-1] == ' ') || (end[-1] == '\t'))) {
        end--;
    }
    return end;
}

static uint32_t sfz_sample_number(tEmuBank * bank, const char * path, int loopMode, int64_t loopStart, int64_t loopEnd) {
    for (uint32_t i = 0; i < bank->sfzSampleCount; i++) {
        const tSfzSample * s = &bank->sfzSample[i];

        if ((strcmp(s->path, path) == 0) && (s->loopMode == loopMode) && (s->loopStart == loopStart) && (s->loopEnd == loopEnd)) {
            return i + 1u;
        }
    }

    if (bank->sfzSampleCount >= MAX_SAMPLES) {
        return 0u;
    }
    tSfzSample * s = &bank->sfzSample[bank->sfzSampleCount++];

    snprintf(s->path, sizeof(s->path), "%s", path);
    s->loopMode  = loopMode;
    s->loopStart = loopStart;
    s->loopEnd   = loopEnd;
    return bank->sfzSampleCount;
}

// notes §9: a WAV file - 8-, 16-, 24- and 32-bit PCM or 32-bit float, any channel count (the first two kept), its
// smpl chunk's first loop
static tEmuSample * wav_load(const tSfzSample * want, uint32_t number) {
    uint32_t  size = 0;
    uint8_t * d    = read_whole_file(want->path, &size);

    if ((d == NULL) || (size < 12u) || (memcmp(d, "RIFF", 4) != 0) || (memcmp(d + 8, "WAVE", 4) != 0)) {
        free(d);
        return NULL;
    }
    uint32_t  format = 0, channels = 0, rate = 0, bits = 0, dataAt = 0, dataLength = 0;
    int64_t   loopS = -1, loopE = -1;

    for (uint32_t p = 12; (p + 8u) <= size;) {
        uint32_t n = read_u32_le(d + p + 4);

        if (n > (size - p - 8u)) {
            n = size - p - 8u;
        }

        if ((memcmp(d + p, "fmt ", 4) == 0) && (n >= 16u)) {
            format   = read_u16_le(d + p + 8);
            channels = read_u16_le(d + p + 10);
            rate     = read_u32_le(d + p + 12);
            bits     = read_u16_le(d + p + 22);

            if ((format == 0xFFFEu) && (n >= 26u)) {   // WAVE_FORMAT_EXTENSIBLE: the sub-format's first word
                format = read_u16_le(d + p + 8 + 24);
            }
        } else if (memcmp(d + p, "data", 4) == 0) {
            dataAt     = p + 8u;
            dataLength = n;
        } else if ((memcmp(d + p, "smpl", 4) == 0) && (n >= 60u) && (read_u32_le(d + p + 8 + 28) > 0u)) {
            loopS = read_u32_le(d + p + 8 + 36 + 8);
            loopE = (int64_t)read_u32_le(d + p + 8 + 36 + 12) + 1;   // the loop's last frame, inclusive
        }
        p += 8u + n + (n & 1u);
    }

    uint32_t     bytes = bits / 8u;

    if (  (dataAt == 0u) || (channels == 0u) || (rate == 0u) || ((format != 1u) && (format != 3u)) || (bytes == 0u) || (bytes > 4u)
       || ((format == 3u) && (bytes != 4u))) {
        free(d);
        return NULL;
    }
    tEmuSample * s     = calloc(1, sizeof(tEmuSample));

    if (s == NULL) {
        free(d);
        return NULL;
    }
    s->channels = (channels >= 2u) ? 2u : 1u;
    s->frames   = dataLength / (bytes * channels);
    s->data[0]  = malloc(sizeof(float) * (s->frames ? s->frames : 1u));
    s->data[1]  = (s->channels == 2u) ? malloc(sizeof(float) * (s->frames ? s->frames : 1u)) : s->data[0];

    if ((s->data[0] == NULL) || (s->data[1] == NULL)) {
        sample_free(s);
        free(d);
        return NULL;
    }

    for (uint32_t i = 0; i < s->frames; i++) {
        for (uint32_t c = 0; c < s->channels; c++) {
            const uint8_t * q = d + dataAt + (((i * channels) + c) * bytes);
            float           v;

            if (format == 3u) {
                uint32_t u = read_u32_le(q);

                memcpy(&v, &u, sizeof(v));
            } else if (bytes == 1u) {
                v = ((float)q[0] - 128.0f) / 128.0f;
            } else if (bytes == 2u) {
                v = (float)(int16_t)read_u16_le(q) / 32768.0f;
            } else if (bytes == 3u) {
                v = (float)((int32_t)(((uint32_t)q[0] << 8) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 24)) >> 8) / 8388608.0f;
            } else {
                v = (float)((double)(int32_t)read_u32_le(q) / 2147483648.0);
            }
            s->data[c][i] = v;
        }
    }

    free(d);

    // notes §9: the region's loop over the file's - one-shot and no_loop never loop
    int64_t ls    = (want->loopStart >= 0) ? want->loopStart : loopS;
    int64_t le    = (want->loopEnd >= 0) ? (want->loopEnd + 1) : loopE;
    bool    loops = (want->loopMode >= 3) || ((want->loopMode == 0) && (loopS >= 0));

    s->looped    = loops && (ls >= 0) && (le > ls) && (le <= (int64_t)s->frames);
    s->loopStart = s->looped ? (uint32_t)ls : 0u;
    s->loopEnd   = s->looped ? (uint32_t)le : s->frames;
    s->rate      = (double)rate;
    s->number    = number;
    return s;
}

static const tEmuSample * sfz_pool_sample(tEmuBank * bank, uint32_t number) {
    if ((number == 0u) || (number > bank->sfzSampleCount) || (number > MAX_SAMPLES)) {
        return NULL;
    }

    if (!bank->poolTried[number]) {
        bank->poolTried[number] = true;
        bank->pool[number]      = wav_load(&bank->sfzSample[number - 1u], number);
    }
    return bank->pool[number];
}

static void sfz_path(const tEmuBank * bank, const char * base, const char * sample, char * out, size_t size) {
    char         joined[2048];
    const char * slash = strrchr(bank->path, '/');
    int          dir   = (slash != NULL) ? (int)(slash - bank->path + 1) : 0;

    snprintf(joined, sizeof(joined), "%s%s", (base != NULL) ? base : "", sample);

    for (char * p = joined; *p != '\0'; p++) {
        *p = (*p == '\\') ? '/' : *p;   // Windows separators, as SFZ files from there carry
    }

    if (joined[0] == '/') {
        snprintf(out, size, "%s", joined);
    } else {
        snprintf(out, size, "%.*s%s", dir, bank->path, joined);
    }
}

// notes §9: every <region> as a zone, its opcodes from it and the <group>, <master>, <global> and <control> around it
static void sfz_regions(tEmuBank * bank, tEmuPreset * out) {
    static tSfzScope  control, global, master, group, region;
    const tSfzScope * scopes[5] = {&control, &global, &master, &group, &region};
    int               level     = -1;    // the header now open: 0 control .. 4 region
    const char *      p         = bank->text;

    memset(&control, 0, sizeof(control));
    memset(&global, 0, sizeof(global));
    memset(&master, 0, sizeof(master));
    memset(&group, 0, sizeof(group));
    memset(&region, 0, sizeof(region));

    for ( ; ;) {
        while ((*p == ' ') || (*p == '\t') || (*p == '\n') || (*p == '\r')) {
            p++;
        }

        if ((*p == '<') || (*p == '\0')) {
            if ((level == 4) && (out->zoneCount < EMU_BANK_MAX_ZONES)) {   // a region ends: it becomes a zone
                const char * file = sfz_get(scopes, 5, "sample");

                if (file != NULL) {
                    char               path[2048];
                    const char *       mode   = sfz_get(scopes, 5, "loop_mode");
                    int                loop   = (mode == NULL) ? 0 : (strcmp(mode, "no_loop") == 0) ? 1 : (strcmp(mode, "one_shot") == 0) ? 2
                                          : (strcmp(mode, "loop_continuous") == 0) ? 3 : (strcmp(mode, "loop_sustain") == 0) ? 4 : 0;
                    const char *       ls     = sfz_get(scopes, 5, "loop_start");
                    const char *       le     = sfz_get(scopes, 5, "loop_end");
                    const char *       ls2    = (ls != NULL) ? ls : sfz_get(scopes, 5, "loopstart");
                    const char *       le2    = (le != NULL) ? le : sfz_get(scopes, 5, "loopend");

                    sfz_path(bank, sfz_get(scopes, 5, "default_path"), file, path, sizeof(path));
                    uint32_t           number = sfz_sample_number(bank, path, loop, (ls2 != NULL) ? atoll(ls2) : -1, (le2 != NULL) ? atoll(le2) : -1);
                    const tEmuSample * sample = sfz_pool_sample(bank, number);

                    if (sample != NULL) {
                        tEmuZone * z   = &out->zone[out->zoneCount++];
                        int        key = sfz_key(sfz_get(scopes, 5, "key"), -1);

                        memset(z, 0, sizeof(*z));
                        z->sample   = sample;
                        z->keyLow   = sfz_key(sfz_get(scopes, 5, "lokey"), (key >= 0) ? key : 0);
                        z->keyHigh  = sfz_key(sfz_get(scopes, 5, "hikey"), (key >= 0) ? key : 127);
                        z->rootNote = sfz_key(sfz_get(scopes, 5, "pitch_keycenter"), (key >= 0) ? key : 60);
                        z->velLow   = (int32_t)sfz_num(sfz_get(scopes, 5, "lovel"), 0.0);
                        z->velHigh  = (int32_t)sfz_num(sfz_get(scopes, 5, "hivel"), 127.0);
                        z->tune     = sfz_num(sfz_get(scopes, 5, "transpose"), 0.0) + (sfz_num(sfz_get(scopes, 5, "tune"), 0.0) / 100.0);
                        z->volume   = sfz_num(sfz_get(scopes, 5, "volume"), 0.0);
                        z->pan      = fmax(-1.0, fmin(1.0, sfz_num(sfz_get(scopes, 5, "pan"), 0.0) / 100.0));
                        z->oneShot  = (loop == 2);
                        z->release  = (sfz_get(scopes, 5, "trigger") != NULL) && (strcmp(sfz_get(scopes, 5, "trigger"), "release") == 0);

                        if (  (sfz_get(scopes, 5, "ampeg_attack") != NULL) || (sfz_get(scopes, 5, "ampeg_decay") != NULL)
                           || (sfz_get(scopes, 5, "ampeg_sustain") != NULL) || (sfz_get(scopes, 5, "ampeg_release") != NULL)
                           || (sfz_get(scopes, 5, "ampeg_hold") != NULL)) {    // notes §9: SFZ's own defaults for the rest
                            z->amp.present  = true;
                            z->amp.seconds  = true;
                            z->amp.time[0]  = (float)sfz_num(sfz_get(scopes, 5, "ampeg_attack"), 0.0);
                            z->amp.time[1]  = (float)sfz_num(sfz_get(scopes, 5, "ampeg_hold"), 0.0);
                            z->amp.time[2]  = (float)sfz_num(sfz_get(scopes, 5, "ampeg_decay"), 0.0);
                            z->amp.level[2] = (float)fmax(0.0, fmin(100.0, sfz_num(sfz_get(scopes, 5, "ampeg_sustain"), 100.0)));
                            z->amp.time[4]  = (float)sfz_num(sfz_get(scopes, 5, "ampeg_release"), 0.001);
                        }
                        z->voice    = out->zoneCount - 1u;
                    }
                }
            }

            if (*p == '\0') {
                break;
            }
            const char * close  = strchr(p, '>');

            if (close == NULL) {
                break;
            }
            int          length = (int)(close - p - 1);
            int          next   = (strncmp(p + 1, "control", (size_t)length) == 0) ? 0 : (strncmp(p + 1, "global", (size_t)length) == 0) ? 1
                                  : (strncmp(p + 1, "master", (size_t)length) == 0) ? 2 : (strncmp(p + 1, "group", (size_t)length) == 0) ? 3
                                  : (strncmp(p + 1, "region", (size_t)length) == 0) ? 4 : -1;

            if (next >= 0) {   // a header clears its own scope and the ones inside it
                for (int d = next; d < 5; d++) {
                    memset((tSfzScope *)scopes[d], 0, sizeof(tSfzScope));
                }

                level = next;
            } else {
                level = -1;    // a header this reader does not know (<curve>, <effect> ..): its opcodes are passed over
            }
            p = close + 1;
            continue;
        }
        const char * eq  = p;

        while (sfz_name_char(*eq)) {
            eq++;
        }

        if ((*eq != '=') || (eq == p)) {   // not an opcode (a #define, a stray word): to the end of the line
            while ((*p != '\0') && (*p != '\n')) {
                p++;
            }
            continue;
        }
        const char * v   = eq + 1;
        const char * end = sfz_value_end(v);

        if (level >= 0) {
            char name[32], value[1024];

            snprintf(name, sizeof(name), "%.*s", (int)(eq - p), p);
            snprintf(value, sizeof(value), "%.*s", (int)(end - v), v);
            sfz_set((tSfzScope *)scopes[level], name, value);
        }
        p = (*end == '\0') ? end : end;

        if (p == v) {
            p++;
        }
    }
}

static bool sfz_open(tEmuBank * bank, uint8_t * d, uint32_t size) {
    char *       text = malloc((size_t)size + 1u);
    const char * leaf = strrchr(bank->path, '/');
    const char * stem = (leaf != NULL) ? (leaf + 1) : bank->path;
    const char * dot  = strrchr(stem, '.');

    if (text == NULL) {
        return false;
    }
    memcpy(text, d, size);
    text[size]        = '\0';
    sfz_strip(text);
    bank->text        = text;
    bank->sfzSample   = calloc(MAX_SAMPLES, sizeof(tSfzSample));
    bank->sfz         = true;
    bank->presetCount = 1u;
    snprintf(bank->presetName[0], sizeof(bank->presetName[0]), "%.*s", (int)((dot != NULL) ? (dot - stem) : (int)strlen(stem)), stem);
    return (bank->sfzSample != NULL) && (strstr(text, "<region>") != NULL);
}

bool emu_bank_is_bank_file(const char * name) {
    const char * dot = strrchr(name, '.');

    return (dot != NULL) && ((strcasecmp(dot, ".exb") == 0) || (strcasecmp(dot, ".e4b") == 0) || (strcasecmp(dot, ".sfz") == 0));
}

// notes §2: the presets that hold zones; the empty ones a bank carries are passed over
// notes §6: Emulator X keeps each bank as a folder named like it, holding the bank and its SamplePool - given the
// folder, the bank inside it
static void bank_file(const char * path, char * out, size_t size) {
    struct stat  st;
    size_t       n    = strlen(path);

    while ((n > 1) && ((path[n - 1] == '/') || (path[n - 1] == '\\'))) {
        n--;
    }
    const char * leaf = path + n;

    while ((leaf > path) && (leaf[-1] != '/') && (leaf[-1] != '\\')) {
        leaf--;
    }

    if ((stat(path, &st) == 0) && S_ISDIR(st.st_mode)) {
        snprintf(out, size, "%.*s/%.*s", (int)n, path, (int)(path + n - leaf), leaf);
    } else {
        snprintf(out, size, "%s", path);
    }
}

tEmuBank * emu_bank_open(const char * given, char * error, size_t errorLength) {
    char         path[2048];

    bank_file(given, path, sizeof(path));
    tEmuBank *   bank = calloc(1, sizeof(tEmuBank));
    uint32_t     size = 0;
    uint8_t *    d    = (bank != NULL) ? read_whole_file(path, &size) : NULL;

    const char * dot  = strrchr(path, '.');

    if ((d != NULL) && (dot != NULL) && (strcasecmp(dot, ".sfz") == 0)) {   // notes §9
        snprintf(bank->path, sizeof(bank->path), "%s", path);

        if (!sfz_open(bank, d, size)) {
            snprintf(error, errorLength, "The SFZ holds no regions.");
            free(d);
            emu_bank_free(bank);
            return NULL;
        }
        free(d);
        return bank;
    }

    if ((d != NULL) && (size >= 12u) && (memcmp(d, "FORM", 4) == 0) && (memcmp(d + 8, "E4B0", 4) == 0)) {   // notes §8
        snprintf(bank->path, sizeof(bank->path), "%s", path);
        bank->data = d;
        bank->size = size;

        if (!e4_open(bank, d, size)) {
            snprintf(error, errorLength, "The bank holds no presets with samples.");
            emu_bank_free(bank);
            return NULL;
        }
        return bank;
    }

    if ((d == NULL) || (size < 12u) || (memcmp(d, "FORM", 4) != 0) || (memcmp(d + 8, "E5B0", 4) != 0)) {
        snprintf(error, errorLength, "%s", (d == NULL) ? "The file could not be read." : "Not an Emulator X or EOS bank.");
        free(d);
        free(bank);
        return NULL;
    }
    snprintf(bank->path, sizeof(bank->path), "%s", path);

    for (uint32_t p = 12; ((p + 8u) <= size) && (bank->presetCount < EMU_BANK_MAX_PRESETS);) {
        uint32_t n = read_u32_be(d + p + 4);

        if (n > (size - p - 8u)) {
            break;
        }

        if ((memcmp(d + p, "E5P1", 4) == 0) && (n >= 2u) && bytes_contain(d + p + 8u, n, "Zhdr")) {
            uint32_t i = bank->presetCount++;

            bank->presetBody[i]   = p + 8u;
            bank->presetLength[i] = n;
            preset_name(d + p + 8u, n, i, bank->presetName[i], sizeof(bank->presetName[i]));
        }
        p = next_chunk(d, p, n, size);
    }

    bank->data = d;
    bank->size = size;

    if (bank->presetCount == 0u) {
        snprintf(error, errorLength, "The bank holds no presets with samples.");
        emu_bank_free(bank);
        return NULL;
    }
    return bank;
}

void emu_bank_free(tEmuBank * bank) {
    if (bank == NULL) {
        return;
    }

    for (uint32_t i = 0; i <= MAX_SAMPLES; i++) {
        sample_free(bank->pool[i]);
    }

    free(bank->data);
    free(bank->text);
    free(bank->sfzSample);
    free(bank);
}

uint32_t emu_bank_preset_count(const tEmuBank * bank) {
    return (bank != NULL) ? bank->presetCount : 0u;
}

const char * emu_bank_preset_name(const tEmuBank * bank, uint32_t preset) {
    return ((bank != NULL) && (preset < bank->presetCount)) ? bank->presetName[preset] : "";
}

const char * emu_bank_path(const tEmuBank * bank) {
    return (bank != NULL) ? bank->path : "";
}

bool emu_bank_preset(tEmuBank * bank, uint32_t preset, tEmuPreset * out) {
    tWalk w;

    memset(out, 0, sizeof(*out));

    for (int c = 0; c < EMU_CONTROLLERS; c++) {
        out->controller[c] = -1;
    }

    if ((bank == NULL) || (preset >= bank->presetCount)) {
        return false;
    }

    if (bank->e4b) {
        e4_preset(bank, bank->data + bank->presetBody[preset], bank->presetLength[preset], out);
        return out->zoneCount > 0u;
    }

    if (bank->sfz) {
        sfz_regions(bank, out);
        return out->zoneCount > 0u;
    }
    memset(&w, 0, sizeof(w));
    w.bank   = bank;
    w.preset = out;
    w.zone   = -1;
    walk(&w, bank->data, bank->presetBody[preset] + 2u, bank->presetBody[preset] + bank->presetLength[preset]);
    return out->zoneCount > 0u;
}
