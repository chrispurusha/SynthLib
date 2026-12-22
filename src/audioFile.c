/*
 * SynthLib - audio files: a WAV or AIFF read to floats, and a sound taken to another rate.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
 * License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If not, see
 * <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/audioFile.c.md - "// notes §k" refers there.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audioFile.h"

#define AUDIO_FILE_MAX    (256u * 1024u * 1024u)
#define HALF_TAPS         (32)        // notes §2: each side, at full bandwidth
#define PHASES            (512)       // the kernel table's points per tap
#define TABLE             ((HALF_TAPS * PHASES) + 2)
#define KAISER_BETA       (8.6)       // about 87 dB down past the band

typedef enum {
    eIntLE = 0,
    eIntBE,
    eUInt8,
    eFloatLE,
    eFloatBE
} tEncoding;

typedef struct {
    uint32_t        channels;
    uint32_t        bits;
    double          rate;
    tEncoding       encoding;
    const uint8_t * data;
    size_t          bytes;
} tFormat;

static uint32_t le16(const uint8_t * p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t le32(const uint8_t * p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t be16(const uint8_t * p) {
    return ((uint32_t)p[0] << 8) | (uint32_t)p[1];
}

static uint32_t be32(const uint8_t * p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

// notes §1: AIFF's sample rate is an 80-bit IEEE extended
static double extended80(const uint8_t * p) {
    int      exponent = (int)(((p[0] & 0x7F) << 8) | p[1]);
    uint64_t mantissa = 0;

    for (int i = 0; i < 8; i++) {
        mantissa = (mantissa << 8) | p[2 + i];
    }

    if ((exponent == 0) && (mantissa == 0)) {
        return 0.0;
    }
    double   value    = ldexp((double)mantissa, exponent - 16383 - 63);

    return (p[0] & 0x80) ? -value : value;
}

static bool parse_wav(const uint8_t * f, size_t n, tFormat * fmt, char * error, size_t errorLength) {
    bool   haveFmt = false;
    size_t at      = 12;

    while (at + 8 <= n) {
        const uint8_t * id   = f + at;
        size_t          size = le32(f + at + 4);
        const uint8_t * body = f + at + 8;

        if (size > n - at - 8) {
            size = n - at - 8;   // notes §1: a truncated last chunk is read as far as it goes
        }

        if ((memcmp(id, "fmt ", 4) == 0) && (size >= 16)) {
            uint32_t tag = le16(body);

            fmt->channels = le16(body + 2);
            fmt->rate     = (double)le32(body + 4);
            fmt->bits     = le16(body + 14);

            if ((tag == 0xFFFE) && (size >= 26)) {
                tag = le16(body + 24);   // the sub-format GUID's first two bytes
            }

            if (tag == 1) {
                fmt->encoding = (fmt->bits == 8) ? eUInt8 : eIntLE;
            } else if (tag == 3) {
                fmt->encoding = eFloatLE;
            } else {
                snprintf(error, errorLength, "WAV format %u is not supported (PCM and float only)", tag);
                return false;
            }
            haveFmt       = true;
        } else if (memcmp(id, "data", 4) == 0) {
            fmt->data  = body;
            fmt->bytes = size;
        }
        at += 8 + size + (size & 1);
    }

    if (!haveFmt || (fmt->data == NULL)) {
        snprintf(error, errorLength, "WAV file has no %s chunk", haveFmt ? "data" : "fmt");
        return false;
    }
    return true;
}

static bool parse_aiff(const uint8_t * f, size_t n, bool aifc, tFormat * fmt, char * error, size_t errorLength) {
    bool   haveComm = false;
    size_t at       = 12;

    while (at + 8 <= n) {
        const uint8_t * id   = f + at;
        size_t          size = be32(f + at + 4);
        const uint8_t * body = f + at + 8;

        if (size > n - at - 8) {
            size = n - at - 8;
        }

        if ((memcmp(id, "COMM", 4) == 0) && (size >= 18)) {
            fmt->channels = be16(body);
            fmt->bits     = be16(body + 6);
            fmt->rate     = extended80(body + 8);
            fmt->encoding = eIntBE;

            if (aifc && (size >= 22)) {
                const uint8_t * type = body + 18;

                if ((memcmp(type, "sowt", 4) == 0)) {
                    fmt->encoding = eIntLE;
                } else if ((memcmp(type, "fl32", 4) == 0) || (memcmp(type, "FL32", 4) == 0)) {
                    fmt->encoding = eFloatBE;
                    fmt->bits     = 32;
                } else if ((memcmp(type, "fl64", 4) == 0) || (memcmp(type, "FL64", 4) == 0)) {
                    fmt->encoding = eFloatBE;
                    fmt->bits     = 64;
                } else if (memcmp(type, "NONE", 4) != 0) {
                    snprintf(error, errorLength, "AIFC compression '%.4s' is not supported", type);
                    return false;
                }
            }
            haveComm      = true;
        } else if ((memcmp(id, "SSND", 4) == 0) && (size >= 8)) {
            uint32_t offset = be32(body);

            if (offset <= size - 8) {
                fmt->data  = body + 8 + offset;
                fmt->bytes = size - 8 - offset;
            }
        }
        at += 8 + size + (size & 1);
    }

    if (!haveComm || (fmt->data == NULL)) {
        snprintf(error, errorLength, "AIFF file has no %s chunk", haveComm ? "SSND" : "COMM");
        return false;
    }
    return true;
}

// One sample of one channel, as a float in -1..1
static float read_value(const uint8_t * p, const tFormat * fmt) {
    switch (fmt->encoding) {
        case eUInt8:
            return ((float)p[0] - 128.0f) / 128.0f;

        case eIntLE:
        case eIntBE:
        {
            uint32_t bytes = fmt->bits / 8;
            int32_t  v     = 0;

            for (uint32_t i = 0; i < bytes; i++) {
                uint32_t b = (fmt->encoding == eIntLE) ? p[bytes - 1 - i] : p[i];

                v = (int32_t)(((uint32_t)v << 8) | b);
            }

            v = (int32_t)((uint32_t)v << (32 - (bytes * 8)));   // sign in the top bit
            return (float)((double)v / 2147483648.0);
        }

        case eFloatLE:
        case eFloatBE:
        {
            uint8_t  b[8];
            uint32_t bytes = fmt->bits / 8;

            for (uint32_t i = 0; i < bytes; i++) {
                b[i] = (fmt->encoding == eFloatLE) ? p[i] : p[bytes - 1 - i];   // to the Mac's little-endian
            }

            if (bytes == 8) {
                double d;

                memcpy(&d, b, 8);
                return (float)d;
            }
            float    f;

            memcpy(&f, b, 4);
            return f;
        }
    }
    return 0.0f;
}

static uint8_t * read_file(const char * path, size_t * length, char * error, size_t errorLength) {
    FILE *    file = fopen(path, "rb");
    uint8_t * data = NULL;
    long      size;

    if (file == NULL) {
        snprintf(error, errorLength, "Cannot open %s", path);
        return NULL;
    }

    if ((fseek(file, 0, SEEK_END) == 0) && ((size = ftell(file)) > 0) && ((unsigned long)size <= AUDIO_FILE_MAX) && (fseek(file, 0, SEEK_SET) == 0)) {
        data = (uint8_t *)malloc((size_t)size);

        if ((data != NULL) && (fread(data, 1, (size_t)size, file) == (size_t)size)) {
            *length = (size_t)size;
        } else {
            free(data);
            data = NULL;
            snprintf(error, errorLength, "Cannot read %s", path);
        }
    } else {
        snprintf(error, errorLength, "%s is empty or larger than 256 MB", path);
    }
    fclose(file);
    return data;
}

bool audio_file_load(const char * path, double maxSeconds, tAudioFile * out, char * error, size_t errorLength) {   // notes §1
    size_t    n          = 0;
    uint8_t * f          = read_file(path, &n, error, errorLength);
    tFormat   fmt        = {0};
    bool      ok         = false;

    memset(out, 0, sizeof(*out));

    if (f == NULL) {
        return false;
    }

    if ((n >= 12) && (memcmp(f, "RIFF", 4) == 0) && (memcmp(f + 8, "WAVE", 4) == 0)) {
        ok = parse_wav(f, n, &fmt, error, errorLength);
    } else if ((n >= 12) && (memcmp(f, "FORM", 4) == 0) && ((memcmp(f + 8, "AIFF", 4) == 0) || (memcmp(f + 8, "AIFC", 4) == 0))) {
        ok = parse_aiff(f, n, memcmp(f + 8, "AIFC", 4) == 0, &fmt, error, errorLength);
    } else {
        snprintf(error, errorLength, "Not a WAV or AIFF file");
    }
    bool      isFloat    = (fmt.encoding == eFloatLE) || (fmt.encoding == eFloatBE);
    bool      validBits  = isFloat ? ((fmt.bits == 32) || (fmt.bits == 64))
                                   : ((fmt.bits == 8) || (fmt.bits == 16) || (fmt.bits == 24) || (fmt.bits == 32));

    if (ok && (!validBits || (fmt.channels == 0) || !(fmt.rate >= 1000.0) || (fmt.rate > 768000.0))) {
        snprintf(error, errorLength, "Unsupported: %u channels, %u bits, %.0f Hz", fmt.channels, fmt.bits, fmt.rate);
        ok = false;
    }
    size_t    frameBytes = ok ? ((size_t)fmt.channels * (fmt.bits / 8)) : 1;
    double    most       = ok ? fmin((double)(fmt.bytes / frameBytes), maxSeconds * fmt.rate) : 0.0;
    uint32_t  frames     = (uint32_t)most;

    if (ok && (frames == 0)) {
        snprintf(error, errorLength, "The file holds no audio");
        ok = false;
    }

    if (ok) {
        out->data = malloc((size_t)frames * sizeof(float));

        if (out->data == NULL) {
            snprintf(error, errorLength, "Out of memory");
            ok = false;
        }
    }

    if (ok) {
        uint32_t channels = (fmt.channels >= 2) ? 2 : 1;   // notes §1: the first two, summed at half each

        for (uint32_t i = 0; i < frames; i++) {
            float sum = 0.0f;

            for (uint32_t ch = 0; ch < channels; ch++) {
                sum += read_value(fmt.data + ((size_t)i * frameBytes) + (ch * (fmt.bits / 8)), &fmt);
            }

            sum         /= (float)channels;
            out->data[i] = isfinite(sum) ? sum : 0.0f;
        }

        out->frames = frames;
        out->rate   = fmt.rate;
    }
    free(f);
    return ok;
}

void audio_file_free(tAudioFile * file) {
    free(file->data);
    file->data   = NULL;
    file->frames = 0;
}

bool audio_file_is_one(const char * name) {   // by its extension
    static const char *const kEndings[] = {".wav", ".wave", ".aif", ".aiff", ".aifc"};
    size_t                   length     = strlen(name);

    for (size_t i = 0; i < sizeof(kEndings) / sizeof(kEndings[0]); i++) {
        size_t n    = strlen(kEndings[i]);
        bool   same = (length > n);

        for (size_t k = 0; same && (k < n); k++) {
            char c = name[length - n + k];

            same = (((c >= 'A') && (c <= 'Z')) ? (char)(c + 32) : c) == kEndings[i][k];
        }

        if (same) {
            return true;
        }
    }

    return false;
}

// ---- To another rate - notes §2 ---------------------------------------------------------------------------------

static double bessel_i0(double x) {
    double sum = 1.0, term = 1.0;

    for (int k = 1; k < 50; k++) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum  += term;
    }

    return sum;
}

float * audio_resample(const float * in, uint32_t frames, double fromRate, double toRate, uint32_t * outFrames) {
    double   step   = fromRate / toRate;
    double   cutoff = (step > 1.0) ? 1.0 / step : 1.0;   // below the lower of the two rates' Nyquists
    double   width  = HALF_TAPS / cutoff;
    uint32_t count  = (uint32_t)ceil((double)frames / step);
    float *  out    = malloc(((size_t)count + 1) * sizeof(float));
    float *  kernel = malloc(TABLE * sizeof(float));

    *outFrames = 0;

    if ((out == NULL) || (kernel == NULL)) {
        free(out);
        free(kernel);
        return NULL;
    }

    if (fromRate == toRate) {   // sample for sample
        memcpy(out, in, (size_t)frames * sizeof(float));
        free(kernel);
        *outFrames = frames;
        return out;
    }

    for (int i = 0; i < TABLE; i++) {   // the windowed sinc's right half
        double u = (double)i / PHASES, r = u / HALF_TAPS;
        double w = (r < 1.0) ? bessel_i0(KAISER_BETA * sqrt(1.0 - (r * r))) / bessel_i0(KAISER_BETA) : 0.0;

        kernel[i] = (float)(((i == 0) ? 1.0 : sin(M_PI * u) / (M_PI * u)) * w);
    }

    for (uint32_t i = 0; i < count; i++) {
        double  at  = (double)i * step;
        int64_t from = (int64_t)ceil(at - width), to = (int64_t)floor(at + width);
        double  sum = 0.0;

        from   = (from < 0) ? 0 : from;
        to     = (to >= (int64_t)frames) ? (int64_t)frames - 1 : to;

        for (int64_t k = from; k <= to; k++) {
            double t = fabs((double)k - at) * cutoff * PHASES;
            int    j = (int)t;

            if (j < TABLE - 1) {
                sum += in[k] * (kernel[j] + ((t - j) * (kernel[j + 1] - kernel[j])));
            }
        }

        out[i] = (float)(sum * cutoff);
    }

    free(kernel);
    *outFrames = count;
    return out;
}
