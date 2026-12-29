// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <functional>
#include <string>
#include <vector>

namespace verspan::win::ui {

struct RuntimeFeatureSettings {
    bool        externalServer{true};
    bool        xboxFriend{true};
    bool        realms{true};
    int         fallbackProtocol{0};
    bool        mirrorEnabled{false};
    std::string mirrorPreset;
    std::string mirrorPrefix;
    std::string language{"auto"};
};

struct OverlayBridge {
    std::function<bool(std::string& outJson)>                queryState;
    std::function<bool(const char* cmd, const char* arg)>    sendCommand;
    std::function<void(const RuntimeFeatureSettings&)>       onSettingsUpdated;
};

class VerSpanOverlay {
public:
    void bind(OverlayBridge bridge);
    void reset();
    void render();

private:
    void syncState(bool force);
    bool showUpdate() const {
        return !mStateReadFailed && !mHasPending && mHasInstalled && mUpdateAvailable && !mLatestVersion.empty();
    }
    void renderFloatingPill();
    void renderManagerWindow();
    void renderLocalTab();
    void renderOnlineTab();
    void renderSettingsTab();
    void renderLanguageTab();
    void openLocalWheelPicker();
    void openPluginsDirectory();

    OverlayBridge mBridge;
    bool          mPanelOpen{false};
    bool          mCenterNextOpen{true};
    bool          mAutoRefreshedOnline{false};
    bool          mHasState{false};
    bool          mStateReadFailed{false};
    double        mLastPollTime{-10.0};
    float         mLastUiScale{0.0f};

    // Cached view-model from Python PackageManager
    std::string mMcVersion;
    int         mClientProtocol{0};
    std::string mRepo{"EndstoneMC/endweave"};
    std::string mPluginsDir;

    bool        mHasInstalled{false};
    std::string mInstalledVersion;
    std::string mInstalledFilename;
    std::uint64_t mInstalledSize{0};
    struct ProtoEntry {
        int         protocol{0};
        std::string name;
    };
    std::vector<ProtoEntry> mProtocols;

    bool        mHasPending{false};
    bool        mUpdateAvailable{false};
    std::string mLatestVersion;
    std::string mPendingAction;
    std::string mPendingVersion;
    std::string mPendingFilename;

    struct ReleaseEntry {
        std::string   version;
        std::string   filename;
        std::uint64_t size{0};
        std::string   publishedAt;
        bool          latest{false};
    };
    std::vector<ReleaseEntry> mReleases;

    RuntimeFeatureSettings mSettings;
    std::vector<std::string> mMirrorPresets;
    char                   mMirrorBuf[256]{};

    bool        mTaskBusy{false};
    float       mTaskProgress{0.0f};
    std::string mTaskKey{};
    std::string mTaskVersion{};
    std::string mTaskMessage{};
    std::string mTaskError;
};

}  // namespace verspan::win::ui
