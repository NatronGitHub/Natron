/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

#ifndef NATRON_GLOBAL_CPUCHECK_H
#define NATRON_GLOBAL_CPUCHECK_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 if the processor can run Natron's code, 0 if not: on x86-64 (except macOS), it needs x86-64-v2 (SSE4.2,
   POPCNT); always 1 elsewhere. On Windows, CpuCheck.c checks it before the executable's own code runs. */
int natronCpuIsSupported(void);

#ifdef __cplusplus
}
#endif

#endif // NATRON_GLOBAL_CPUCHECK_H
