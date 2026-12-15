#pragma once

#include <SDL.h>
#include <cstdint>
#include <string>

namespace inotia3 {

/// Decodes original PNG icon & portrait sheets once and creates per-renderer SDL textures.
class UiAssets {
public:
    ~UiAssets() { shutdown(); }

    bool init(const std::string& resDir, SDL_Renderer* botRen);
    void shutdown();

    bool drawSkillIconByIndex(SDL_Renderer* ren, int iconIdx,
                              const SDL_Rect& dst, bool dimmed = false) const;
    bool drawItemIcon(SDL_Renderer* ren, int itemIconId,
                      const SDL_Rect& dst, bool dimmed = false) const;
    bool drawMiniPortrait(SDL_Renderer* ren, int portraitIdx, bool activeColor,
                          const SDL_Rect& dst) const;

    bool hasSkillIcons() const { return botSkill_ != nullptr; }
    bool hasItemIcons() const { return botItem1_ != nullptr; }

private:
    SDL_Renderer* botRen_ = nullptr;
    SDL_Texture* botSkill_ = nullptr;
    SDL_Texture* botItem1_ = nullptr;
    SDL_Texture* botItem2_ = nullptr;

    SDL_Texture* itemTexFor(SDL_Renderer* ren, int itemIconId) const;
    static bool copyWithTint(SDL_Renderer* ren, SDL_Texture* tex,
                             const SDL_Rect& src, const SDL_Rect& dst, bool dimmed);
};

} // namespace inotia3
