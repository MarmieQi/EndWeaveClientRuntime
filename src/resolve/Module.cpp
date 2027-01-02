// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#include "Client.h"
#include "specs/Client.h"
#include <link.h>
#include <stdexcept>
#include <vector>

namespace verspan {
Client loadedClient() {
    std::vector<Segment> segments;
    dl_iterate_phdr([](dl_phdr_info* module, size_t, void* ctx) {
        std::string_view path(module->dlpi_name);
        if (path.substr(path.rfind('/') + 1) != spec::module) return 0;
        auto& out = *static_cast<std::vector<Segment>*>(ctx);
        for (size_t i = 0; i < module->dlpi_phnum; ++i) {
            const auto& ph = module->dlpi_phdr[i];
            if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_R) || ph.p_filesz == 0) continue;
            auto start = module->dlpi_addr + ph.p_vaddr;
            out.push_back({start, {reinterpret_cast<const char*>(start), ph.p_filesz},
                           (ph.p_flags & PF_X) != 0, (ph.p_flags & PF_W) != 0});
        }
        return 1;
    }, &segments);
    if (segments.empty()) throw std::runtime_error("libminecraftpe.so not loaded");
    return resolve(segments);
}
}
