/*
 * SynthLib - a plug-in's work on the main thread while no editor window is open.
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

#ifndef __SYNTHLIB_IDLE_H__
#define __SYNTHLIB_IDLE_H__

#ifdef __cplusplus
extern "C" {
#endif

// Calls tick(inst) about 30 times a second on the main thread, window or not, from add to remove. Either from any thread;
// after remove returns, no tick is running or will run. On a system without it yet (all but macOS) nothing is called.
void synthlib_idle_add(void * inst, void (*tick)(void * inst));
void synthlib_idle_remove(void * inst);

#ifdef __cplusplus
}
#endif

#endif // __SYNTHLIB_IDLE_H__
