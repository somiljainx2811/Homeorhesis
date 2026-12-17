// typography.h - the app's type system: three font faces and a small
// fixed scale of sizes. Sizes are *logical* pixels (CSS-style em
// size); UiRenderer bakes every (face, size) pair below into its glyph
// atlas at startup, multiplied by the display's scale factor, so text
// is rendered 1:1 from the atlas (crisp) instead of being scaled.
//
// Only use the named sizes - asking for an unbaked size still works
// (the nearest baked size is scaled), but it will look softer.

#ifndef HOMEORHESIS_UI_TYPOGRAPHY_H
#define HOMEORHESIS_UI_TYPOGRAPHY_H

#include <algorithm>
#include <string>
#include <vector>

namespace homeorhesis {

enum class Face {
    Regular,  // Inter Regular  - body text
    Bold,     // Inter SemiBold - headings, labels, emphasis
    Mono,     // JetBrains Mono - code
};

namespace type {
constexpr float k2xs = 10.0f;   // tiny badges, axis ticks
constexpr float kXs = 11.0f;    // captions, section labels, shortcut hints
constexpr float kSm = 12.5f;    // secondary text, buttons, chips
constexpr float kBase = 13.5f;  // default UI text
constexpr float kBody = 15.0f;  // emphasised body text
constexpr float kMd = 17.0f;    // panel headings
constexpr float kLg = 22.0f;    // stat values
constexpr float kXl = 28.0f;    // empty-state title
constexpr float kXxl = 40.0f;   // hero numbers

constexpr float kLineHeight = 1.5f;

// Every size baked into the glyph atlas (see UiRenderer). Only use the named sizes above: asking for an
// unbaked size still works (the nearest baked size is scaled) but looks softer. Sizes from kBasicFrom up
// are baked with a reduced character set (Latin only) to keep the atlas small.
constexpr float kBasicFrom = 18.0f;
inline std::vector<float> TextSizes() {
    std::vector<float> v = {k2xs, kXs, kSm, kBase, kBody, kMd, kLg, kXl, kXxl, 12.0f, 13.0f, 14.0f, 16.0f};
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}
inline std::vector<float> MonoSizes() { return {k2xs, kXs, 12.0f, kSm, 13.0f, kBase, 14.0f}; }
}  // namespace type

// Where to find each face. Paths are resolved relative to the
// executable's directory (see main.cpp); on Linux a missing file is
// searched for in the system font directories before giving up.
struct FontPaths {
    std::string regular = "src/assets/fonts/Inter-Regular.ttf";
    std::string bold = "src/assets/fonts/Inter-SemiBold.ttf";
    std::string mono = "src/assets/fonts/JetBrainsMono-Regular.ttf";
    // CJK fallbacks (used only for characters Inter doesn't have):
    // Japanese kana + shared Han characters, and Simplified Chinese.
    // Glyphs are rasterized on demand, so any character works.
    std::string cjk_jp = "src/assets/fonts/NotoSansJP-Regular.ttf";
    std::string cjk_sc = "src/assets/fonts/NotoSansSC-Regular.ttf";
};

}  // namespace homeorhesis

#endif  // HOMEORHESIS_UI_TYPOGRAPHY_H
