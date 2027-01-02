// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    void* handle = dlopen("libembed.so", RTLD_NOW | RTLD_GLOBAL);
    if (!handle) { puts(dlerror()); return 1; }
    _Bool (*start)(const char*,const char*,const char*,int) = dlsym(handle,"verspan_start");
    void (*tick)(void) = dlsym(handle,"verspan_tick");
    _Bool (*stop)(void) = dlsym(handle,"verspan_stop");
    printf("host pid=%d\n", getpid());
    if (!start || !stop || !tick || !start(realpath(".", NULL),realpath("native",NULL),argv[1],atoi(argv[2]))) return 1;
    tick();
    return !stop();
}
