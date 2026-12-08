/*
 * SynthLib - shared code for the synth editors and their plug-ins.
 *
 * Copyright (C) 2026 Chris Turner <chris_purusha@icloud.com>
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program. If
 * not, see <https://www.gnu.org/licenses/>.
 */
// Notes: Docs/code-notes/synthlibFpu.h.md - "// notes §k" refers there.

#ifndef __SYNTHLIB_FPU_H__
#define __SYNTHLIB_FPU_H__

#include <stdint.h>
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
#include <xmmintrin.h>
#endif

// notes §1: flush denormals to zero for one render call, and give the host its own mode back after
static inline uintptr_t synthlib_fpu_flush_denormals(void) {
    uintptr_t old = 0;
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
    old = (uintptr_t)_mm_getcsr();
    _mm_setcsr((unsigned int)old | 0x8040u);   // FTZ | DAZ
#elif defined(__aarch64__)
    __asm__ volatile ("mrs %0, fpcr" : "=r" (old));
    __asm__ volatile ("msr fpcr, %0" : : "r" (old | (1u << 24)));
#elif defined(__arm__) && defined(__ARM_FP)
    __asm__ volatile ("vmrs %0, fpscr" : "=r" (old));
    __asm__ volatile ("vmsr fpscr, %0" : : "r" (old | (1u << 24)));
#endif
    return old;
}

static inline void synthlib_fpu_restore(uintptr_t old) {
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
    _mm_setcsr((unsigned int)old);
#elif defined(__aarch64__)
    __asm__ volatile ("msr fpcr, %0" : : "r" (old));
#elif defined(__arm__) && defined(__ARM_FP)
    __asm__ volatile ("vmsr fpscr, %0" : : "r" (old));
#else
    (void)old;
#endif
}

#endif // __SYNTHLIB_FPU_H__
