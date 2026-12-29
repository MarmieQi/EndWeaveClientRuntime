// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <jni.h>

namespace verspan::android::net {

// Provide JavaVM for HTTPS probing via java.net.HttpURLConnection.
// Plain http:// uses POSIX sockets and does not require JVM.
void setJavaVm(JavaVM* vm);

} // namespace verspan::android::net
