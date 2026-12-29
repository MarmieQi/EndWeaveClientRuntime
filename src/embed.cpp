// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include <Python.h>
#include "Embed.h"
#include <atomic>
#include <cstring>
#include <future>
#include <string>
#include <thread>

#if defined(__ANDROID__)
#include <android/log.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace {
std::thread worker;
std::atomic<bool> stopping;
std::atomic<VerSpanLogSink> logSink{nullptr};
bool clean;
PyObject* tickCallback;
PyObject* network;
PyObject* manager;

void logMessage(int level, const char* text) {
    if (auto sink = logSink.load(std::memory_order_acquire)) {
        sink(level, text);
        return;
    }
#if defined(__ANDROID__)
    __android_log_write(level, "VerSpan", text);
#elif defined(_WIN32)
    OutputDebugStringA("[VerSpan] ");
    OutputDebugStringA(text);
    OutputDebugStringA("\n");
#endif
}

void logError(const char* text) {
    logMessage(6, text);
}

#if defined(_WIN32)
std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}
#endif

bool init(const std::string& root, const std::string& native) {
    PyConfig cfg;
    PyConfig_InitIsolatedConfig(&cfg);
    cfg.site_import = 0;
    cfg.write_bytecode = 0;
    cfg.install_signal_handlers = 0;
    cfg.module_search_paths_set = 1;
#if defined(_WIN32)
    const auto wRuntime = utf8ToWide(root + "/runtime");
    const auto wZip = utf8ToWide(root + "/runtime/python" + std::to_string(PY_MAJOR_VERSION) +
                                 std::to_string(PY_MINOR_VERSION) + ".zip");
    const auto wSite = utf8ToWide(root + "/runtime/site-packages");
    const auto wNative = utf8ToWide(native);
    auto status = PyConfig_SetString(&cfg, &cfg.home, wRuntime.c_str());
    for (const auto& path : {wZip, wNative, wRuntime, wSite}) {
        if (PyStatus_Exception(status)) break;
        status = PyWideStringList_Append(&cfg.module_search_paths, path.c_str());
    }
#else
    auto status = PyConfig_SetBytesString(&cfg, &cfg.home, root.c_str());
    for (auto& path : {root + "/runtime.zip", native}) {
        if (PyStatus_Exception(status)) break;
        auto wide = Py_DecodeLocale(path.c_str(), nullptr);
        status = PyWideStringList_Append(&cfg.module_search_paths, wide);
        PyMem_RawFree(wide);
    }
#endif
    if (!PyStatus_Exception(status)) status = Py_InitializeFromConfig(&cfg);
    if (PyStatus_Exception(status)) logError(status.err_msg ? status.err_msg : "Python init failed");
    PyConfig_Clear(&cfg);
    return !PyStatus_Exception(status);
}

void run(std::string root, std::string native, std::string version, int protocol,
         std::promise<bool> ready) {
    if (!init(root, native)) { ready.set_value(false); return; }
    auto host = PyImport_ImportModule("client_host");
    tickCallback = host ? PyObject_GetAttrString(host, "tick") : nullptr;
    auto enabled = tickCallback ? PyObject_CallMethod(host, "enable", "ssi", root.c_str(), version.c_str(),
                                                    protocol) : nullptr;
    if (enabled) {
        network = PyObject_GetAttrString(host, "network");
        manager = PyObject_GetAttrString(host, "manager");
    }
    bool ok = network != nullptr && manager != nullptr;
    Py_XDECREF(enabled);
    if (ok) {
        auto state = PyEval_SaveThread();
        ready.set_value(true);
        stopping.wait(false);
        PyEval_RestoreThread(state);
        auto disabled = PyObject_CallMethod(host, "disable", nullptr);
        if (!disabled) { PyErr_Print(); ok = false; }
        Py_XDECREF(disabled);
    } else {
        PyErr_Print();
        ready.set_value(false);
    }
    Py_CLEAR(manager);
    Py_CLEAR(network);
    Py_CLEAR(tickCallback);
    Py_XDECREF(host);
    clean = Py_FinalizeEx() == 0 && ok;
    std::string msg = "Interpreter finalized clean=" + std::to_string(clean ? 1 : 0);
    logMessage(4, msg.c_str());
}
}

void verspan_set_log_sink(VerSpanLogSink sink) {
    logSink.store(sink, std::memory_order_release);
}

void verspan_log_write(int level, const char* text) {
    logMessage(level, text);
}

bool verspan_start(const char* root, const char* native, const char* version, int protocol) {
    if (worker.joinable()) return false;
    stopping = false;
    std::promise<bool> ready;
    auto result = ready.get_future();
    worker = std::thread(run, root, native, version, protocol, std::move(ready));
    if (result.get()) return true;
    worker.join();
    return false;
}

void verspan_tick() {
    auto gil = PyGILState_Ensure();
    auto result = PyObject_CallNoArgs(tickCallback);
    if (!result) PyErr_Print();
    Py_XDECREF(result);
    PyGILState_Release(gil);
}

bool verspan_can_translate(int protocol) {
    if (!network) return false;
    auto gil = PyGILState_Ensure();
    PyObject* result = PyObject_CallMethod(network, "can_translate", "i", protocol);
    bool ok = false;
    if (!result) {
        PyErr_Print();
    } else {
        ok = PyObject_IsTrue(result) == 1;
        Py_DECREF(result);
    }
    PyGILState_Release(gil);
    return ok;
}

int verspan_max_supported(char* versionBuf, std::size_t bufSize) {
    if (versionBuf && bufSize > 0) versionBuf[0] = '\0';
    if (!network) return 0;
    auto gil = PyGILState_Ensure();
    PyObject* result = PyObject_CallMethod(network, "max_supported", nullptr);
    int protocol = 0;
    if (!result) {
        PyErr_Print();
    } else if (result != Py_None && PyTuple_Check(result) && PyTuple_GET_SIZE(result) == 2) {
        protocol = static_cast<int>(PyLong_AsLong(PyTuple_GET_ITEM(result, 0)));
        PyObject* verObj = PyTuple_GET_ITEM(result, 1);
        if (versionBuf && bufSize > 0 && PyUnicode_Check(verObj)) {
            Py_ssize_t len = 0;
            const char* ver = PyUnicode_AsUTF8AndSize(verObj, &len);
            if (ver && len > 0) {
                std::size_t copyLen = static_cast<std::size_t>(len);
                if (copyLen >= bufSize) copyLen = bufSize - 1;
                std::memcpy(versionBuf, ver, copyLen);
                versionBuf[copyLen] = '\0';
            }
        }
    }
    Py_XDECREF(result);
    PyGILState_Release(gil);
    return protocol;
}

bool verspan_ui_query(char* jsonBuf, std::size_t bufSize) {
    if (!jsonBuf || bufSize == 0) return false;
    jsonBuf[0] = '\0';
    if (!manager) return false;
    auto gil = PyGILState_Ensure();
    PyObject* result = PyObject_CallMethod(manager, "get_state_json", nullptr);
    bool ok = false;
    if (!result) {
        PyErr_Print();
    } else if (PyUnicode_Check(result)) {
        Py_ssize_t len = 0;
        const char* utf8 = PyUnicode_AsUTF8AndSize(result, &len);
        if (utf8 && len >= 0 && static_cast<std::size_t>(len) < bufSize) {
            std::memcpy(jsonBuf, utf8, static_cast<std::size_t>(len));
            jsonBuf[len] = '\0';
            ok = true;
        }
    }
    Py_XDECREF(result);
    PyGILState_Release(gil);
    return ok;
}

bool verspan_ui_command(const char* cmd, const char* arg) {
    if (!manager || !cmd) return false;
    auto gil = PyGILState_Ensure();
    PyObject* result = PyObject_CallMethod(manager, "handle_command", "ss", cmd, arg ? arg : "");
    bool ok = false;
    if (!result) {
        PyErr_Print();
    } else {
        ok = PyObject_IsTrue(result) == 1;
        Py_DECREF(result);
    }
    PyGILState_Release(gil);
    return ok;
}

PacketResult verspan_packet(PacketOp op, int protocol, int id, const char* data, std::size_t size, WritePayload write, void* output) {
    auto gil = PyGILState_Ensure();
    PyObject* result = nullptr;
    switch (op) {
    case PacketOp::Identity:
        result = PyObject_CallMethod(network, "bind_identity", "s#", data, Py_ssize_t(size));
        break;
    case PacketOp::Begin:
        result = PyObject_CallMethod(network, "begin", "iiy#", protocol, id, data, Py_ssize_t(size));
        break;
    case PacketOp::Send:
    case PacketOp::Receive:
        result = PyObject_CallMethod(network, "dispatch", "iiy#", op == PacketOp::Send, id, data, Py_ssize_t(size));
        break;
    case PacketOp::Poll: result = PyObject_CallMethod(network, "poll", nullptr); break;
    case PacketOp::Close: result = PyObject_CallMethod(network, "close", nullptr); break;
    }
    auto action = PacketResult::Pass;
    if (result == Py_False) action = PacketResult::Cancel;
    else if (result && result != Py_None) {
        auto bytes = result;
        if (op == PacketOp::Poll) {
            id = static_cast<int>(PyLong_AsLong(PyTuple_GET_ITEM(result, 0)));
            bytes = PyTuple_GET_ITEM(result, 1);
        }
        write(output, id, PyBytes_AS_STRING(bytes), PyBytes_GET_SIZE(bytes));
        action = PacketResult::Replace;
    }
    if (!result) {
        PyErr_Print();
        action = PacketResult::Error;
    }
    Py_XDECREF(result);
    PyGILState_Release(gil);
    return action;
}

bool verspan_stop() {
    if (!worker.joinable()) return true;
    stopping = true;
    stopping.notify_one();
    worker.join();
    return clean;
}
