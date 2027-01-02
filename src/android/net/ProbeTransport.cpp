// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "android/net/ProbeTransport.h"
#include "bridge/ProbeTransport.h"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

namespace verspan::android::net {
namespace {
std::atomic<JavaVM*> gVm{nullptr};
}

void setJavaVm(JavaVM* vm) {
    gVm.store(vm, std::memory_order_release);
}
} // namespace verspan::android::net

namespace verspan::bridge {
namespace {

// Plain HTTP/1.1 GET via raw POSIX TCP socket (never blocked by Android Cleartext NetworkSecurityPolicy).
std::string posixHttpGet(const std::string& url, int timeoutMs, int* statusOut = nullptr) {
    constexpr std::string_view kHttp = "http://";
    if (!url.starts_with(kHttp)) return {};
    std::string_view rest = std::string_view(url).substr(kHttp.size());
    const auto slash = rest.find('/');
    const std::string_view authority = slash == std::string_view::npos ? rest : rest.substr(0, slash);
    const std::string_view path      = slash == std::string_view::npos ? "/" : rest.substr(slash);

    std::string host;
    int port = 80;
    if (!authority.empty() && authority.front() == '[') {
        const auto close = authority.find(']');
        if (close == std::string_view::npos) return {};
        host = std::string(authority.substr(1, close - 1));
        if (close + 1 < authority.size() && authority[close + 1] == ':') {
            port = std::atoi(std::string(authority.substr(close + 2)).c_str());
        }
    } else {
        const auto colon = authority.rfind(':');
        if (colon != std::string_view::npos) {
            host = std::string(authority.substr(0, colon));
            port = std::atoi(std::string(authority.substr(colon + 1)).c_str());
        } else {
            host = std::string(authority);
        }
    }
    if (host.empty() || port <= 0 || port > 65535) return {};

    addrinfo hints{};
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* list    = nullptr;
    const std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &list) != 0 || !list) return {};

    std::string response;
    const int waitMs = timeoutMs > 150 ? timeoutMs : 150;
    for (addrinfo* ai = list; ai && response.empty(); ai = ai->ai_next) {
        int sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (sock < 0) continue;
        const int flags = fcntl(sock, F_GETFL, 0);
        if (flags >= 0) fcntl(sock, F_SETFL, flags | O_NONBLOCK);

        int rc = connect(sock, ai->ai_addr, ai->ai_addrlen);
        if (rc < 0 && errno == EINPROGRESS) {
            pollfd pfd{sock, POLLOUT, 0};
            if (poll(&pfd, 1, waitMs) > 0 && (pfd.revents & POLLOUT)) {
                int err = 0;
                socklen_t len = sizeof(err);
                if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) rc = 0;
            }
        }
        if (rc == 0) {
            const std::string req =
                "GET " + std::string(path) + " HTTP/1.1\r\nHost: " + std::string(authority) +
                "\r\nConnection: close\r\n\r\n";
            if (send(sock, req.data(), req.size(), 0) == static_cast<ssize_t>(req.size())) {
                char buf[1024];
                while (response.size() < 4096) {
                    pollfd pfd{sock, POLLIN, 0};
                    if (poll(&pfd, 1, waitMs) <= 0 || !(pfd.revents & POLLIN)) break;
                    const ssize_t n = recv(sock, buf, sizeof(buf), 0);
                    if (n <= 0) break;
                    response.append(buf, static_cast<std::size_t>(n));
                }
            }
        }
        close(sock);
    }
    freeaddrinfo(list);

    const auto hdrEnd = response.find("\r\n\r\n");
    if (hdrEnd == std::string::npos) return {};
    const auto sp = response.find(' ');
    if (sp == std::string::npos || sp + 4 > hdrEnd) return {};
    const int status = std::atoi(response.substr(sp + 1, 3).c_str());
    if (statusOut) *statusOut = status;
    if (status < 200 || status >= 300) return {};
    return response.substr(hdrEnd + 4);
}

// HTTPS GET via Android's java.net.HttpURLConnection (system CA trust store + system proxy).
std::string jniHttpsGet(const std::string& url, int timeoutMs) {
    JavaVM* vm = verspan::android::net::gVm.load(std::memory_order_acquire);
    if (!vm) return {};

    JNIEnv* env = nullptr;
    bool attached = false;
    const jint res = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return {};
        attached = true;
    } else if (res != JNI_OK || !env) {
        return {};
    }

    std::string body;
    if (env->PushLocalFrame(32) == JNI_OK) {
        jclass urlCls    = env->FindClass("java/net/URL");
        jclass connCls   = env->FindClass("java/net/HttpURLConnection");
        jclass streamCls = env->FindClass("java/io/InputStream");
        if (urlCls && connCls && streamCls) {
            jmethodID urlCtor     = env->GetMethodID(urlCls, "<init>", "(Ljava/lang/String;)V");
            jmethodID openConn    = env->GetMethodID(urlCls, "openConnection", "()Ljava/net/URLConnection;");
            jmethodID setConnect  = env->GetMethodID(connCls, "setConnectTimeout", "(I)V");
            jmethodID setRead     = env->GetMethodID(connCls, "setReadTimeout", "(I)V");
            jmethodID setMethod   = env->GetMethodID(connCls, "setRequestMethod", "(Ljava/lang/String;)V");
            jmethodID getCode     = env->GetMethodID(connCls, "getResponseCode", "()I");
            jmethodID getStream   = env->GetMethodID(connCls, "getInputStream", "()Ljava/io/InputStream;");
            jmethodID disconnect  = env->GetMethodID(connCls, "disconnect", "()V");
            jmethodID readBytes   = env->GetMethodID(streamCls, "read", "([B)I");
            jmethodID closeStream = env->GetMethodID(streamCls, "close", "()V");

            jstring jUrl   = env->NewStringUTF(url.c_str());
            jobject urlObj = jUrl ? env->NewObject(urlCls, urlCtor, jUrl) : nullptr;
            jobject conn   = (urlObj && !env->ExceptionCheck()) ? env->CallObjectMethod(urlObj, openConn) : nullptr;
            if (conn && !env->ExceptionCheck() && env->IsInstanceOf(conn, connCls)) {
                const jint t = timeoutMs > 150 ? timeoutMs : 150;
                env->CallVoidMethod(conn, setConnect, t);
                env->CallVoidMethod(conn, setRead, t);
                jstring jGet = env->NewStringUTF("GET");
                if (jGet) env->CallVoidMethod(conn, setMethod, jGet);
                const jint code = env->ExceptionCheck() ? 0 : env->CallIntMethod(conn, getCode);
                if (!env->ExceptionCheck() && code >= 200 && code < 300) {
                    jobject stream = env->CallObjectMethod(conn, getStream);
                    if (stream && !env->ExceptionCheck()) {
                        jbyteArray buf = env->NewByteArray(1024);
                        if (buf) {
                            while (body.size() < 4096) {
                                const jint n = env->CallIntMethod(stream, readBytes, buf);
                                if (env->ExceptionCheck() || n <= 0) break;
                                const std::size_t off = body.size();
                                body.resize(off + static_cast<std::size_t>(n));
                                env->GetByteArrayRegion(buf, 0, n, reinterpret_cast<jbyte*>(body.data() + off));
                            }
                        }
                        env->CallVoidMethod(stream, closeStream);
                    }
                }
                if (env->ExceptionCheck()) env->ExceptionClear();
                env->CallVoidMethod(conn, disconnect);
            }
        }
        if (env->ExceptionCheck()) env->ExceptionClear();
        env->PopLocalFrame(nullptr);
    }
    if (attached) vm->DetachCurrentThread();
    return body;
}

bool rejectsJoinQuery(const std::string& url, int timeoutMs) {
    int status = 0;
    posixHttpGet(url + "?version=1", timeoutMs, &status);
    return status == 404;
}

std::string androidHttpGet(const std::string& url, int timeoutMs) {
    if (url.starts_with("http://")) return posixHttpGet(url, timeoutMs);
    if (url.starts_with("https://")) return jniHttpsGet(url, timeoutMs);
    return {};
}

} // namespace

ProbeTransport defaultProbeTransport() {
    return ProbeTransport{&androidHttpGet, &rejectsJoinQuery};
}

} // namespace verspan::bridge
