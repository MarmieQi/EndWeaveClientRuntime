// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include <Python.h>

#if defined(__ANDROID__)
#include <android/log.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
typedef void (*VerSpanLogWriteFn)(int, const char*);
static VerSpanLogWriteFn resolve_embed_logger(void) {
    static VerSpanLogWriteFn cached = NULL;
    if (!cached) {
        HMODULE mod = GetModuleHandleA("verspan_embed.dll");
        if (mod) {
            cached = (VerSpanLogWriteFn)GetProcAddress(mod, "verspan_log_write");
        }
    }
    return cached;
}
#endif

static PyObject* write_log(PyObject* self, PyObject* args) {
    int level;
    const char* text;
    if (!PyArg_ParseTuple(args, "is", &level, &text)) return NULL;
#if defined(__ANDROID__)
    __android_log_write(level, "VerSpan", text);
#elif defined(_WIN32)
    VerSpanLogWriteFn logger = resolve_embed_logger();
    if (logger) {
        logger(level, text);
    } else {
        OutputDebugStringA("[VerSpan] ");
        OutputDebugStringA(text);
        OutputDebugStringA("\n");
    }
#endif
    Py_RETURN_NONE;
}

static PyMethodDef functions[] = {{"write_log", write_log, METH_VARARGS, NULL}, {NULL}};
static struct PyModuleDef module = {PyModuleDef_HEAD_INIT, "_python", NULL, -1, functions};
PyMODINIT_FUNC PyInit__python(void) { return PyModule_Create(&module); }
