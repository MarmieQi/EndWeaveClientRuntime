// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <stdio.h>
#define ANDROID_LOG_ERROR 6
#define ANDROID_LOG_INFO 4
#define __android_log_write(level, tag, text) puts(text)
#define __android_log_print(level, tag, fmt, ...) printf(fmt "\n", __VA_ARGS__)
