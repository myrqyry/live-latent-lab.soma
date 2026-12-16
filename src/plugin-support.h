/*
Live Latent Lab — Soma
Derived from the OBS plugin template; original license grants retained.

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

#include <util/base.h>
#if defined(_MSC_VER)
#include <sal.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern const char *PLUGIN_NAME;
extern const char *PLUGIN_VERSION;

#if defined(_MSC_VER)
void obs_log(int log_level, _Printf_format_string_ const char *format, ...);
#elif defined(__GNUC__) || defined(__clang__)
void obs_log(int log_level, const char *format, ...) __attribute__((format(printf, 2, 3)));
#else
void obs_log(int log_level, const char *format, ...);
#endif

#ifdef __cplusplus
}
#endif
