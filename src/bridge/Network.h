// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include "../Embed.h"
#include "../resolve/Client.h"

namespace ew::bridge {
bool attachNetwork(const Client& client, decltype(&ew_packet) callback,
                   decltype(&ew_can_translate) canTranslateFn,
                   decltype(&ew_max_supported) maxSupportedFn);
void bindLocalPlayer(void* player);
void setFeatureToggles(bool external, bool xboxFriend, bool realms, int fallbackProtocol);
bool detachNetwork();
}
