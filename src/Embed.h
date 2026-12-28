// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <cstddef>

#if defined(_WIN32)
#define EW_API __declspec(dllexport)
#else
#define EW_API __attribute__((visibility("default")))
#endif

enum class PacketOp { Begin, Send, Receive, Poll, Close, Identity };
enum class PacketResult { Pass, Replace, Cancel, Error };
using WritePayload = void (*)(void*, int, const char*, std::size_t);
using EwLogSink = void (*)(int level, const char* text);

extern "C" {
EW_API void ew_set_log_sink(EwLogSink sink);
EW_API void ew_log_write(int level, const char* text);
EW_API bool ew_start(const char* root, const char* native, const char* version, int protocol);
EW_API bool ew_can_translate(int protocol);
EW_API int ew_max_supported(char* versionBuf, std::size_t bufSize);
EW_API bool ew_ui_query(char* jsonBuf, std::size_t bufSize);
EW_API bool ew_ui_command(const char* cmd, const char* arg);
EW_API PacketResult ew_packet(PacketOp op, int protocol, int id, const char* data,
                              std::size_t size, WritePayload write, void* output);
EW_API void ew_tick(void);
EW_API bool ew_stop(void);
}
