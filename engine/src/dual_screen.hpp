#pragma once

#include <SDL.h>
#include <cstdint>
#include <string>
#include <vector>

#ifdef __linux__
#include <drm/drm_mode.h>
#endif

namespace inotia3 {

struct TopCursorOverlay {
    bool active = false;
    float cx = 0.0f;
    float cy = 0.0f;
    float bw = 40.0f;
    float bh = 40.0f;
};

struct TopHudOverlay {
    bool active = false;
    int level = 0;
    uint32_t exp = 0;
    uint32_t nextExp = 0;
    int expPercent = 0;
    std::string name;
};

/// Manages RG DS Plus dual 1024x768 displays (native Linux DRM/KMS DSI-1 + DSI-2 on BananaOS)
/// with desktop single-window SDL2 fallback.
class DualScreen {
public:
    ~DualScreen();

    static constexpr int kScreenW = 1024;
    static constexpr int kScreenH = 768;
    // Internal 3:2 native Inotia 3 canvas (480x320 matching libgame.so GLES1 framebuffer)
    static constexpr int kGameW = 480;
    static constexpr int kGameH = 320;

    bool init(const char* title);
    void shutdown();

    void beginFrame(bool clearTop = true, bool clearBot = true);
    /// Presents dirty panels; when directTopRgba != nullptr on DRM dual mode, blits directly
    /// from the 480x320 framebuffer into the back dumb buffer (skipping topSurf_ intermediate copy).
    void present(bool topDirty = true, bool botDirty = true,
                 const uint8_t* directTopRgba = nullptr,
                 const TopCursorOverlay* cursorOverlay = nullptr,
                 const TopHudOverlay* hudOverlay = nullptr);

    /// Re-awakens any dual-panel backlight/DPMS turned off by BananaOS lid-close suspend.
    void ensureBacklightsAwake(bool force = false);

    SDL_Renderer* topRenderer() const { return topRenderer_; }
    SDL_Renderer* bottomRenderer() const { return bottomRenderer_; }
    bool isDualWindow() const { return dualWindow_; }
    bool isDrmDual() const { return drmDual_; }
    bool vsyncEnabled() const { return vsyncEnabled_; }
    uint32_t bottomWindowId() const { return bottomWindowId_; }
    uint32_t topWindowId() const { return topWindowId_; }
    int topWidth() const { return topW_; }
    int topHeight() const { return topH_; }
    int botWidth() const { return botW_; }
    int botHeight() const { return botH_; }

    /// Convert window/touch coordinates to logical 1024x768 bottom-screen coordinates.
    bool mapToBottomScreen(uint32_t windowId, float normX, float normY, int& outX, int& outY) const;
    bool mapMouseToBottomScreen(uint32_t windowId, int winX, int winY, int& outX, int& outY) const;

    void setSwapped(bool swapped);
    bool isSwapped() const { return swapped_; }
    bool mapBottomTouchToGame(int tx, int ty, int& outGx, int& outGy) const;

private:
#ifdef __linux__
    struct DrmDumbBuffer {
        uint32_t handle = 0;
        uint32_t fbId = 0;
        uint32_t pitch = 0;
        uint64_t size = 0;
        uint8_t* map = nullptr;
    };

    struct DrmPanel {
        std::string name;
        uint32_t connectorId = 0;
        uint32_t crtcId = 0;
        drm_mode_modeinfo mode{};
        drm_mode_crtc savedCrtc{};
        bool hasSavedCrtc = false;
        int w = 1024;
        int h = 768;
        DrmDumbBuffer bufs[2]{};
        uint64_t bufHudHash[2]{0u, 0u};
        int back = 0;
        bool flipPending = false;
        bool firstFlipLogged = false;
    };

    struct SavedBacklight {
        std::string dir;
        int origPower = 0;
        int origBrightness = 0;
        bool hasPower = false;
        bool hasBrightness = false;
    };

    int drmFd_ = -1;
    DrmPanel topPanel_{};
    DrmPanel botPanel_{};
    SDL_Surface* botSurf_ = nullptr;
    std::vector<SavedBacklight> savedBacklights_;
    std::vector<int> topSrcX_;
    std::vector<int> topSrcY_;

    bool initDrmDualScreen();
    void enableAllBacklights();
    void restoreBacklights();
    void drainDrmFlipEvents(int timeoutMs);
    void waitPendingFlips(bool waitTop, bool waitBot);
    void flushPanelToDrm(DrmPanel& panel, SDL_Surface* surf, const uint8_t* directRgba, uint64_t tag,
                         const TopCursorOverlay* cursorOverlay = nullptr,
                         const TopHudOverlay* hudOverlay = nullptr);
    void destroyDrmPanel(DrmPanel& panel);
#endif

    void destroyWindowsAndRenderers();

    SDL_Window* topWin_ = nullptr;
    SDL_Window* bottomWin_ = nullptr;
    SDL_Renderer* topRenderer_ = nullptr;
    SDL_Renderer* bottomRenderer_ = nullptr;
    uint32_t topWindowId_ = 0;
    uint32_t bottomWindowId_ = 0;
    int topW_ = kScreenW;
    int topH_ = kScreenH;
    int botW_ = kScreenW;
    int botH_ = kScreenH;
    int topVpX_ = 0;
    int topVpY_ = 0;
    int topVpW_ = kScreenW;
    int topVpH_ = kScreenH;
    float topScaleX_ = 2.0f;
    float topScaleY_ = 2.0f;
    bool drmDual_ = false;
    bool dualWindow_ = false;
    bool vsyncEnabled_ = false;
    bool swapped_ = false;
};

} // namespace inotia3
