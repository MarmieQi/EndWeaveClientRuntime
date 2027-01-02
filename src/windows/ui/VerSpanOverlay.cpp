// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "i18n/Translator.h"
using verspan::i18n::tr;
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <imgui.h>
#include <nlohmann/json.hpp>

#include "VerSpanOverlay.h"

namespace verspan::win::ui {
namespace {

std::string wideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string formatBytes(std::uint64_t bytes) {
    char buf[32];
    if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

float uiScale() {
    float s = ImGui::GetStyle().FontScaleDpi;
    return s > 0.5f ? s : 1.0f;
}

float dp(float logicalPx) {
    return std::round(logicalPx * uiScale());
}

// Overlay the last item without changing its layout or hit area.
void drawUpdateDot() {
    if (!ImGui::IsItemVisible()) return;
    const ImVec2 center(ImGui::GetItemRectMax().x - dp(6.0f), ImGui::GetItemRectMin().y + dp(5.0f));
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddCircleFilled(center, dp(4.5f), ImGui::GetColorU32(ImGuiCol_WindowBg));
    draw->AddCircleFilled(center, dp(3.5f), IM_COL32(96, 184, 255, 255));
}

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

}  // namespace

void VerSpanOverlay::bind(OverlayBridge bridge) {
    mBridge              = std::move(bridge);
    mHasState            = false;
    mAutoRefreshedOnline = false;
    mLastPollTime        = -10.0;
    syncState(true);
}

void VerSpanOverlay::reset() {
    mBridge              = {};
    mPanelOpen           = false;
    mHasState            = false;
    mAutoRefreshedOnline = false;
}

void VerSpanOverlay::syncState(bool force) {
    if (!mBridge.queryState) return;
    const double now      = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
    const double interval = mTaskBusy ? 0.15 : (mPanelOpen ? 0.35 : 1.5);
    if (!force && mHasState && (now - mLastPollTime) < interval) {
        return;
    }
    mLastPollTime = now;

    std::string raw;
    mStateReadFailed = true;
    if (!mBridge.queryState(raw) || raw.empty()) return;

    try {
        auto j = nlohmann::json::parse(raw);

        mMcVersion       = j.value("mc_version", "");
        mClientProtocol  = j.value("client_protocol", 0);
        mRepo            = j.value("repo", "EndstoneMC/endweave");
        mPluginsDir      = j.value("plugins_dir", "");
        mUpdateAvailable = j.value("update_available", false);
        mLatestVersion   = j.value("latest_version", "");

        if (j.contains("installed") && j["installed"].is_object()) {
            const auto& inst   = j["installed"];
            mHasInstalled      = true;
            mInstalledVersion  = inst.value("version", "");
            mInstalledFilename = inst.value("filename", "");
            mInstalledSize     = inst.value("size", 0ULL);
            mProtocols.clear();
            if (inst.contains("protocols") && inst["protocols"].is_array()) {
                for (const auto& p : inst["protocols"]) {
                    mProtocols.push_back({p.value("protocol", 0), p.value("name", "")});
                }
            }
        } else {
            mHasInstalled = false;
            mInstalledVersion.clear();
            mInstalledFilename.clear();
            mInstalledSize = 0;
            mProtocols.clear();
        }

        if (j.contains("pending") && j["pending"].is_object()) {
            const auto& pend = j["pending"];
            mHasPending      = true;
            mPendingAction   = pend.value("action", "");
            mPendingVersion  = pend.value("version", "");
            mPendingFilename = pend.value("filename", "");
        } else {
            mHasPending = false;
            mPendingAction.clear();
            mPendingVersion.clear();
            mPendingFilename.clear();
        }

        if (j.contains("settings") && j["settings"].is_object()) {
            const auto& s           = j["settings"];
            mSettings.externalServer   = s.value("external_server", true);
            mSettings.xboxFriend       = s.value("xbox_friend", true);
            mSettings.realms           = s.value("realms", true);
            mSettings.fallbackProtocol = std::max(0, s.value("fallback_protocol", 0));
            mMirrorPresets = j.value("mirror_presets", std::vector<std::string>{});
            mSettings.mirrorEnabled = s.value("mirror_enabled", false);
            mSettings.mirrorPreset = s.value("mirror_preset", "");
            const std::string mirror = s.value("mirror_prefix", "");
            if (!mHasState || mirror != mSettings.mirrorPrefix) {
                mSettings.mirrorPrefix = mirror;
                std::snprintf(mMirrorBuf, sizeof(mMirrorBuf), "%s", mirror.c_str());
            }
            const std::string lang = s.value("language", "auto");
            if (!mHasState || lang != mSettings.language) {
                mSettings.language = lang;
                verspan::i18n::setPreference(mSettings.language);
            }
            if (mBridge.onSettingsUpdated) {
                mBridge.onSettingsUpdated(mSettings);
            }
        }

        mReleases.clear();
        if (j.contains("releases") && j["releases"].is_array()) {
            for (const auto& r : j["releases"]) {
                mReleases.push_back({
                    r.value("version", ""),
                    r.value("filename", ""),
                    r.value("size", 0ULL),
                    r.value("published_at", ""),
                    r.value("latest", false),
                });
            }
        }

        if (j.contains("task") && j["task"].is_object()) {
            const auto& t = j["task"];
            mTaskBusy     = t.value("busy", false);
            mTaskProgress = t.value("progress", 0.0f);
            mTaskKey      = t.value("message", "status.ready");
            mTaskVersion  = t.value("version", "");
            mTaskMessage  = verspan::i18n::format(mTaskKey, mTaskVersion);
            mTaskError    = t.value("error", "");
        }

        mHasState = true;
        mStateReadFailed = false;
    } catch (...) {
        // Keep the cached panel and report the failed read on the pill.
    }
}

void VerSpanOverlay::render() {
    syncState(false);
    renderFloatingPill();
    if (mPanelOpen) {
        renderManagerWindow();
    }
}

void VerSpanOverlay::renderFloatingPill() {
    const float margin = dp(16.0f);
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + margin, viewport->GetCenter().y),
                            ImGuiCond_FirstUseEver, ImVec2(0.0f, 0.5f));
    ImGui::SetNextWindowBgAlpha(0.92f);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav;

    if (ImGui::Begin("##VerSpanFloatingPill", nullptr, flags)) {
        auto status = [](ImU32 color, const char* label) {
            const float height = ImGui::GetTextLineHeight();
            const float radius = dp(3.5f);
            const auto pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(2 * radius, height));
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + radius, pos.y + height * 0.5f), radius, color);
            ImGui::SameLine();
            ImGui::Text("EndWeave %s", label);
        };
        if (mStateReadFailed) {
            status(IM_COL32(248, 113, 113, 255), tr("pill.statusFailed"));
        } else if (mHasPending) {
            status(IM_COL32(242, 179, 64, 255), tr("pending.restart"));
        } else if (!mHasInstalled) {
            status(IM_COL32(160, 169, 183, 255), tr("local.absent"));
        } else if (showUpdate()) {
            status(IM_COL32(96, 184, 255, 255), tr("pill.updateAvailable"));
        } else {
            status(IM_COL32(71, 204, 115, 255), ("v" + mInstalledVersion).c_str());
        }
        ImGui::SameLine();
        const bool clicked = ImGui::SmallButton(mPanelOpen ? tr("action.collapse") : tr("action.manage"));
        if (clicked) {
            mPanelOpen = !mPanelOpen;
            if (mPanelOpen) {
                mCenterNextOpen = true;
                syncState(true);
            }
        }
    }
    ImGui::End();
}

void VerSpanOverlay::renderManagerWindow() {
    const ImVec2 display      = ImGui::GetIO().DisplaySize;
    const float  scale        = uiScale();
    const bool   scaleChanged = std::fabs(scale - mLastUiScale) > 0.01f;
    mLastUiScale              = scale;

    const float margin  = dp(20.0f);
    const float targetW = std::min(dp(720.0f), display.x * 0.72f);
    const float targetH = std::min(dp(500.0f), display.y * 0.76f);

    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (mCenterNextOpen || scaleChanged) {
        ImGui::SetNextWindowSize(ImVec2(targetW, targetH), ImGuiCond_Always);
        mCenterNextOpen = false;
    } else {
        ImGui::SetNextWindowSize(ImVec2(targetW, targetH), ImGuiCond_FirstUseEver);
    }
    ImGui::SetNextWindowSizeConstraints(
        ImVec2(dp(460.0f), dp(340.0f)),
        ImVec2(std::max(dp(460.0f), display.x - margin * 2.0f), std::max(dp(340.0f), display.y - margin * 2.0f))
    );

    char title[128];
    std::snprintf(title, sizeof(title), "%s - MC %s (%d)###VerSpanMgr", tr("app.title"), mMcVersion.c_str(), mClientProtocol);

    if (!ImGui::Begin(title, &mPanelOpen,
                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove)) {
        ImGui::End();
        return;
    }

    // Pending restart banner
    if (mHasPending) {
        const float bannerH = ImGui::GetFrameHeight() + ImGui::GetStyle().WindowPadding.y * 1.4f;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.35f, 0.26f, 0.08f, 0.85f));
        if (ImGui::BeginChild("##PendingBanner", ImVec2(0.0f, bannerH), true, ImGuiWindowFlags_NoScrollbar)) {
            if (mPendingAction == "delete") {
                ImGui::TextUnformatted(tr("pending.delete"));
            } else {
                ImGui::Text("%s", verspan::i18n::format("pending.install", mPendingVersion).c_str());
            }
            const float undoW = buttonWidth(tr("action.undo"));
            ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionAvail().x - undoW));
            if (ImGui::SmallButton(tr("action.undo")) && mBridge.sendCommand) {
                mBridge.sendCommand("clear_pending", "");
                syncState(true);
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }

    if (ImGui::BeginTabBar("##VerSpanTabs")) {
        char tabLabel[96];
        std::snprintf(tabLabel, sizeof(tabLabel), "%s###TabLocal", tr("nav.local"));
        if (ImGui::BeginTabItem(tabLabel)) {
            renderLocalTab();
            ImGui::EndTabItem();
        }
        std::snprintf(tabLabel, sizeof(tabLabel), "%s###TabDownload", tr("nav.download"));
        const bool dlOpen = ImGui::BeginTabItem(tabLabel);
        if (showUpdate()) drawUpdateDot();
        if (dlOpen) {
            if (!mAutoRefreshedOnline && mReleases.empty() && !mTaskBusy && mBridge.sendCommand) {
                mAutoRefreshedOnline = true;
                mBridge.sendCommand("refresh", "");
            }
            renderOnlineTab();
            ImGui::EndTabItem();
        }
        std::snprintf(tabLabel, sizeof(tabLabel), "%s###TabSettings", tr("nav.settings"));
        if (ImGui::BeginTabItem(tabLabel)) {
            renderSettingsTab();
            ImGui::EndTabItem();
        }
        std::snprintf(tabLabel, sizeof(tabLabel), "%s###TabLanguage", tr("nav.language"));
        if (ImGui::BeginTabItem(tabLabel)) {
            renderLanguageTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

void VerSpanOverlay::renderLocalTab() {
    ImGui::Spacing();
    const float buttonReserve = ImGui::GetFrameHeightWithSpacing() + dp(10.0f);
    const float cardH         = std::max(dp(120.0f), ImGui::GetContentRegionAvail().y - buttonReserve);
    if (ImGui::BeginChild("##InstalledCard", ImVec2(0.0f, cardH), true)) {
        if (mHasInstalled) {
            ImGui::Text("%s: %s", tr("local.version"), mInstalledVersion.c_str());
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.28f, 0.80f, 0.45f, 1.0f), "%s", tr("local.loaded"));
            ImGui::TextDisabled("%s: %s (%s)", tr("local.file"), mInstalledFilename.c_str(), formatBytes(mInstalledSize).c_str());
            ImGui::Separator();
            ImGui::TextDisabled("%s", tr("local.support"));
            for (std::size_t i = 0; i < mProtocols.size(); ++i) {
                const auto& p = mProtocols[i];
                if (i > 0 && (i % 3) != 0) ImGui::SameLine();
                if (p.protocol == mClientProtocol) {
                    ImGui::TextColored(ImVec4(0.35f, 0.72f, 1.0f, 1.0f), "[%s (%d) %s]", p.name.c_str(), p.protocol, tr("local.device"));
                } else {
                    ImGui::Text("[%s (%d)]", p.name.c_str(), p.protocol);
                }
            }
        } else {
            ImGui::TextColored(ImVec4(0.95f, 0.70f, 0.25f, 1.0f), "%s", tr("local.empty"));
            ImGui::TextWrapped("%s", tr("local.hint"));
        }
    }
    ImGui::EndChild();

    ImGui::Spacing();
    if (ImGui::Button(tr("action.import"))) {
        openLocalWheelPicker();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("action.folder"))) {
        openPluginsDirectory();
    }
    if (mHasInstalled) {
        if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + buttonWidth(tr("action.delete")) <
            ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x)
            ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.16f, 0.16f, 0.90f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.70f, 0.20f, 0.20f, 1.00f));
        if (ImGui::Button(tr("action.delete")) && mBridge.sendCommand) {
            mBridge.sendCommand("delete", "");
            syncState(true);
        }
        ImGui::PopStyleColor(2);
    }
}

void VerSpanOverlay::renderOnlineTab() {
    ImGui::Spacing();
    ImGui::TextDisabled("%s: %s", tr("download.source"), mRepo.c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(mTaskBusy);
    if (ImGui::SmallButton(tr("action.refresh")) && mBridge.sendCommand) {
        mBridge.sendCommand("refresh", "");
        syncState(true);
    }
    ImGui::EndDisabled();

    const bool isOnlineErr =
        !mTaskBusy && !mTaskError.empty() &&
        (mTaskKey == "error.refresh" || mTaskKey == "error.download" || mTaskKey == "error.version");
    float bottomReserve = 0.0f;
    if (mTaskBusy) {
        bottomReserve = ImGui::GetTextLineHeightWithSpacing() + dp(14.0f);
    } else if (isOnlineErr) {
        bottomReserve = ImGui::GetTextLineHeightWithSpacing() + dp(6.0f);
    }

    const float listH = std::max(dp(100.0f), ImGui::GetContentRegionAvail().y - bottomReserve);
    if (ImGui::BeginChild("##ReleaseList", ImVec2(0.0f, listH), true)) {
        if (mReleases.empty()) {
            if (!mTaskBusy) ImGui::TextDisabled("%s", tr("download.empty"));
        } else {
            for (const auto& r : mReleases) {
                ImGui::PushID(r.version.c_str());
                const bool  isCurrent = mHasInstalled && (mInstalledVersion == r.version);
                const char* btnLabel  = isCurrent ? tr("download.installed") : tr("nav.download");
                const float btnW      = buttonWidth(btnLabel);

                ImGui::Text("v%s", r.version.c_str());
                if (r.latest) {
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(0.35f, 0.72f, 1.0f, 1.0f), "%s", tr("download.latest"));
                }
                if (isCurrent) {
                    ImGui::SameLine();
                    ImGui::TextColored(ImVec4(0.28f, 0.80f, 0.45f, 1.0f), "%s", tr("download.installed"));
                }
                ImGui::SameLine();
                ImGui::TextDisabled("%s · %s", formatBytes(r.size).c_str(), r.publishedAt.c_str());

                const float rightX = ImGui::GetWindowContentRegionMax().x - btnW;
                if (rightX > ImGui::GetCursorPosX()) {
                    ImGui::SameLine(rightX);
                }
                ImGui::BeginDisabled(mTaskBusy || isCurrent);
                if (ImGui::SmallButton(btnLabel) && mBridge.sendCommand) {
                    mBridge.sendCommand("download", r.version.c_str());
                    syncState(true);
                }
                ImGui::EndDisabled();
                ImGui::Separator();
                ImGui::PopID();
            }
        }
    }
    ImGui::EndChild();

    // Download-tab-only bottom progress / error area (never shifts list above)
    if (mTaskBusy) {
        ImGui::Spacing();
        const std::string statusMsg = verspan::i18n::format(mTaskKey, mTaskVersion);
        ImGui::TextUnformatted(statusMsg.c_str());
        if (mTaskProgress > 0.001f) {
            char pctBuf[16];
            std::snprintf(pctBuf, sizeof(pctBuf), "%d%%", static_cast<int>(std::round(std::clamp(mTaskProgress, 0.0f, 1.0f) * 100.0f)));
            const float pctW = ImGui::CalcTextSize(pctBuf).x;
            ImGui::SameLine(std::max(0.0f, ImGui::GetContentRegionMax().x - pctW));
            ImGui::TextDisabled("%s", pctBuf);
            ImGui::ProgressBar(mTaskProgress, ImVec2(-1.0f, dp(5.0f)), "");
        } else {
            // Indeterminate sweeping bar (refresh / verify)
            const ImVec2 pos   = ImGui::GetCursorScreenPos();
            const float  avail = std::max(dp(40.0f), ImGui::GetContentRegionAvail().x);
            const float  barH  = dp(5.0f);
            ImGui::Dummy(ImVec2(avail, barH));
            auto*       dl    = ImGui::GetWindowDrawList();
            const float round = barH * 0.5f;
            dl->AddRectFilled(pos, ImVec2(pos.x + avail, pos.y + barH), IM_COL32(45, 52, 66, 255), round);
            const float segW  = avail * 0.34f;
            const float cycle = static_cast<float>(std::fmod(ImGui::GetTime(), 1.1) / 1.1);
            const float x0    = std::max(pos.x, pos.x + (avail + segW) * cycle - segW);
            const float x1    = std::min(pos.x + avail, pos.x + (avail + segW) * cycle);
            if (x1 > x0) {
                dl->AddRectFilled(ImVec2(x0, pos.y), ImVec2(x1, pos.y + barH), IM_COL32(64, 148, 235, 255), round);
            }
        }
    } else if (isOnlineErr) {
        ImGui::Spacing();
        const std::string statusMsg = verspan::i18n::format(mTaskKey, mTaskVersion);
        ImGui::TextColored(ImVec4(0.95f, 0.38f, 0.38f, 1.0f), "%s: %s", statusMsg.c_str(), mTaskError.c_str());
    }
}

void VerSpanOverlay::renderSettingsTab() {
    ImGui::Spacing();
    bool changed = false;
    changed |= ImGui::Checkbox(tr("windows.external"), &mSettings.externalServer);
    {
        ImGui::BeginDisabled(!mSettings.externalServer);
        ImGui::Indent(dp(20.0f));
        std::string preview = tr("settings.fallbackOff");
        if (mSettings.fallbackProtocol > 0 && mSettings.fallbackProtocol != mClientProtocol) {
            for (const auto& p : mProtocols) {
                if (p.protocol == mSettings.fallbackProtocol) {
                    preview = p.name + " (" + std::to_string(p.protocol) + ")";
                    break;
                }
            }
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("settings.fallback"));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(std::min(dp(260.0f), ImGui::GetContentRegionAvail().x));
        if (ImGui::BeginCombo("##FallbackProtocolCombo", preview.c_str())) {
            const bool offSelected = (mSettings.fallbackProtocol == 0);
            if (ImGui::Selectable(tr("settings.fallbackOff"), offSelected)) {
                if (!offSelected) {
                    mSettings.fallbackProtocol = 0;
                    changed                    = true;
                }
            }
            if (offSelected) ImGui::SetItemDefaultFocus();
            for (const auto& p : mProtocols) {
                if (p.protocol <= 0 || p.protocol == mClientProtocol) continue;
                const std::string label    = p.name + " (" + std::to_string(p.protocol) + ")";
                const bool        selected = (mSettings.fallbackProtocol == p.protocol);
                if (ImGui::Selectable(label.c_str(), selected)) {
                    if (!selected) {
                        mSettings.fallbackProtocol = p.protocol;
                        changed                    = true;
                    }
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::TextDisabled("%s", tr("settings.fallbackHint"));
        ImGui::Unindent(dp(20.0f));
        ImGui::EndDisabled();
    }
    changed |= ImGui::Checkbox(tr("windows.friends"), &mSettings.xboxFriend);
    changed |= ImGui::Checkbox(tr("windows.realms"), &mSettings.realms);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    changed |= ImGui::Checkbox(tr("settings.mirror"), &mSettings.mirrorEnabled);
    if (mSettings.mirrorEnabled) {
        auto& preset = mSettings.mirrorPreset;
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##MirrorPreset", preset.empty() ? tr("settings.custom") : preset.c_str())) {
            for (const auto& host : mMirrorPresets) {
                if (ImGui::Selectable(host.c_str(), preset == host)) {
                    preset = host;
                    changed = true;
                }
            }
            if (ImGui::Selectable(tr("settings.custom"), preset.empty())) {
                preset.clear();
                changed = true;
            }
            ImGui::EndCombo();
        }
        if (preset.empty()) {
            const float saveBtnW = buttonWidth(tr("action.save")) + ImGui::GetStyle().ItemSpacing.x;
            ImGui::SetNextItemWidth(-saveBtnW);
            ImGui::InputTextWithHint("##MirrorPrefix", "https://gh-proxy.org/", mMirrorBuf, sizeof(mMirrorBuf));
            ImGui::SameLine();
            if (ImGui::Button(tr("action.save"))) {
                mSettings.mirrorPrefix = mMirrorBuf;
                changed                = true;
            }
        }
    }

    if (changed && mBridge.sendCommand) {
        nlohmann::json j = {
            {"external_server", mSettings.externalServer},
            {"xbox_friend", mSettings.xboxFriend},
            {"realms", mSettings.realms},
            {"fallback_protocol", mSettings.fallbackProtocol},
            {"mirror_enabled", mSettings.mirrorEnabled},
            {"mirror_preset", mSettings.mirrorPreset},
            {"mirror_prefix", mSettings.mirrorPrefix},
        };
        mBridge.sendCommand("set_settings", j.dump().c_str());
        if (mBridge.onSettingsUpdated) {
            mBridge.onSettingsUpdated(mSettings);
        }
        syncState(true);
    }
}

void VerSpanOverlay::renderLanguageTab() {
    ImGui::Spacing();
    struct LangOption {
        const char* code;
        const char* label;
    };
    const LangOption options[] = {
        {"auto",  tr("language.auto")},
        {"en_US", tr("language.en_US")},
        {"zh_CN", tr("language.zh_CN")},
        {"zh_TW", tr("language.zh_TW")},
        {"ja_JP", tr("language.ja_JP")},
        {"ru_RU", tr("language.ru_RU")},
        {"pt_BR", tr("language.pt_BR")},
    };
    const char* preview = options[0].label;
    for (const auto& opt : options) {
        if (mSettings.language == opt.code) {
            preview = opt.label;
            break;
        }
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("nav.language"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::min(dp(340.0f), ImGui::GetContentRegionAvail().x));
    if (ImGui::BeginCombo("##LanguageCombo", preview)) {
        for (const auto& opt : options) {
            const bool selected = (mSettings.language == opt.code);
            if (ImGui::Selectable(opt.label, selected)) {
                if (!selected) {
                    mSettings.language = opt.code;
                    verspan::i18n::setPreference(mSettings.language);
                    if (mBridge.sendCommand) {
                        nlohmann::json j = {{"language", mSettings.language}};
                        mBridge.sendCommand("set_settings", j.dump().c_str());
                    }
                    syncState(true);
                }
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
}

void VerSpanOverlay::openLocalWheelPicker() {
    auto sendCmd = mBridge.sendCommand;
    if (!sendCmd) return;
    std::thread([sendCmd = std::move(sendCmd)]() {
        wchar_t fileBuf[MAX_PATH]{};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        const wchar_t pattern[] = L"EndWeave Wheel (*.whl)\0endstone_endweave-*.whl;*.whl\0";
        std::wstring filters(pattern, std::size(pattern) - 1);
        filters += utf8ToWide(tr("picker.all"));
        filters.append(L"\0*.*\0", 5);
        ofn.lpstrFilter = filters.c_str();
        ofn.lpstrFile   = fileBuf;
        ofn.nMaxFile    = MAX_PATH;
        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&ofn)) {
            std::string utf8Path = wideToUtf8(fileBuf);
            sendCmd("import", utf8Path.c_str());
        }
    }).detach();
}

void VerSpanOverlay::openPluginsDirectory() {
    if (mPluginsDir.empty()) return;
    std::wstring wdir = utf8ToWide(mPluginsDir);
    ShellExecuteW(nullptr, L"open", wdir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace verspan::win::ui
