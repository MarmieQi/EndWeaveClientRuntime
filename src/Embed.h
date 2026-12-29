// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstddef>

#if defined(_WIN32)
#define VERSPAN_API __declspec(dllexport)
#else
#define VERSPAN_API __attribute__((visibility("default")))
#endif

enum class PacketOp { Begin, Send, Receive, Poll, Close, Identity };
enum class PacketResult { Pass, Replace, Cancel, Error };
using WritePayload = void (*)(void*, int, const char*, std::size_t);
using VerSpanLogSink = void (*)(int level, const char* text);

extern "C" {
VERSPAN_API void verspan_set_log_sink(VerSpanLogSink sink);
VERSPAN_API void verspan_log_write(int level, const char* text);
VERSPAN_API bool verspan_start(const char* root, const char* native, const char* version, int protocol);
VERSPAN_API bool verspan_can_translate(int protocol);
VERSPAN_API int verspan_max_supported(char* versionBuf, std::size_t bufSize);
VERSPAN_API bool verspan_ui_query(char* jsonBuf, std::size_t bufSize);
VERSPAN_API bool verspan_ui_command(const char* cmd, const char* arg);
VERSPAN_API PacketResult verspan_packet(PacketOp op, int protocol, int id, const char* data,
                              std::size_t size, WritePayload write, void* output);
VERSPAN_API void verspan_tick(void);
VERSPAN_API bool verspan_stop(void);
}
