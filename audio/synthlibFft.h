/*
 * SynthLib - a real Fourier transform in plain C.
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
// Notes: Docs/code-notes/synthlibFft.c.md

#ifndef __SYNTHLIB_FFT_H__
#define __SYNTHLIB_FFT_H__

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tSynthLibFft tSynthLibFft;

// Every length from 2^least to 2^most, least at least 3. NULL out of memory. One is for one thread at a time
tSynthLibFft * synthlib_fft_create(int least, int most);
void synthlib_fft_destroy(tSynthLibFft * f);

// 2^order samples to bins 0 .. half - 1; the one at half, which is real as bin 0 is, goes in im[0]. in is left alone
void synthlib_fft_forward(tSynthLibFft * f, int order, const float * in, float * re, float * im);

// ... and back, 2^order times as large; re and im are left alone
void synthlib_fft_inverse(tSynthLibFft * f, int order, const float * re, const float * im, float * out);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_FFT_H__
