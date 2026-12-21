// Copyright 2026-present Lawnjelly
// SPDX-License-Identifier: MIT

#pragma once

#include "navphysics_string.h"
#include "navphysics_typedefs.h"

#ifdef NP_DEV_ENABLED

#if 0
#define NP_LOG_ACTIVE
#endif

#if 0
#define NP_LLOG_ACTIVE
#endif

#if 0
#define NP_LLLOG_ACTIVE
#endif

#if 1
#define NP_DLOG_ACTIVE
#endif

#endif

#ifdef NP_DLOG_ACTIVE
#define DLOG(a, ...)                        \
	if (dlog_is_active()) {                 \
		dlog(a __VA_OPT__(, ) __VA_ARGS__); \
	} else                                  \
		((void)0)

#define DLOG_OP(a, OP, c)   \
	if (dlog_is_active()) { \
		a OP c;             \
	} else                  \
		((void)0)

#define DLOG_START(a)  \
	if (true) {        \
		dlog_start(a); \
	} else             \
		((void)0)

#else
#define DLOG(a, ...)
#define DLOG_OP(a, OP, c)
#define DLOG_START(a)
#endif

#ifdef NP_LOG_ACTIVE
#define NP_LOG(a) log(a)
#else
#define NP_LOG(a)
#endif

#ifdef NP_LLOG_ACTIVE
#define NP_LLOG(a) log(a)
#else
#define NP_LLOG(a)
#endif

#ifdef NP_LLOG_ACTIVE
#define NP_LLOG2(a, b) log(a, b)
#else
#define NP_LLOG2(a, b)
#endif

#ifdef NP_LLLOG_ACTIVE
#define NP_LLLOG(a) log(a)
#else
#define NP_LLLOG(a)
#endif

namespace NavPhysics {
typedef void (*np_log_callback)(const char *userdata);

void set_log_callback(np_log_callback p_callback);

void loga(const String &p_sz, u32 p_priority = 0);
void log(const String &p_sz, u32 p_depth = 0, u32 p_priority = 0);

void dlog(const String &p_sz, u32 p_depth = 0);
void dlog_start(u32 p_num_ticks);
void dlog_tick();
bool dlog_is_active();

void print_line(const String &p_sz);
String itos(i32 p_val);

struct IPoint2;
struct IPoint3;
struct FPoint2;
struct FPoint3;

String str(const IPoint2 &p_pt);
String str(const IPoint3 &p_pt);
String str(const FPoint2 &p_pt);
String str(const FPoint3 &p_pt);

} // namespace NavPhysics
