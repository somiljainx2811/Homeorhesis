// kit.h - the app's widget toolkit: buttons, icon buttons, switches, sliders, segmented controls, text
// fields, chips, tooltips. A `Kit` is created once; the app calls Begin() at the start of every frame with the
// renderer, palette and input, and then calls widgets which draw themselves AND report interaction
// (immediate mode - no retained widget tree). All hover/press animation is keyed by an integer id.
//
// Mouse capture: a widget that starts a drag (slider, text selection) stores its id in `active_id` and keeps
// the mouse until the button is released, so dragging outside the widget still works.
// Text editing: at most one text field has keyboard focus (`focus_id`); main/app route key + char events to
// OnKey/OnChar while it is non-zero.

#ifndef HOMEORHESIS_UI_KIT_H
#define HOMEORHESIS_UI_KIT_H

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <GLFW/glfw3.h>

#include "ui/anim.h"
#include "ui/geom.h"
#include "ui/icons.h"
#include "ui/text_input.h"
#include "ui/theme.h"
#include "ui/typography.h"
#include "ui/ui_renderer.h"
#include "ui/widgets.h"

namespace homeorhesis {

constexpr int kNoIcon = -1;

enum class BtnStyle { Primary, Secondary, Ghost, Danger, Tonal, Success };

// FNV-1a hash of a tag plus an index: stable widget ids without a registry.
inline int Id(const char* tag, int n = 0) {
    unsigned h = 2166136261u;
    for (const char* p = tag; *p; ++p) h = (h ^ static_cast<unsigned char>(*p)) * 16777619u;
    h = (h ^ static_cast<unsigned>(n)) * 16777619u;
    return static_cast<int>(h & 0x7fffffff) | 0x100;
}

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool Contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
    float R() const { return x + w; }
    float B() const { return y + h; }
    Rect Inset(float d) const { return {x + d, y + d, std::max(0.0f, w - 2 * d), std::max(0.0f, h - 2 * d)}; }
};

class Kit {
public:
    UiRenderer* ui = nullptr;
    const theme::Palette* pal = nullptr;
    UiInput in;
    float dt = 0.016f;
    double time = 0.0;
    float screen_w = 0, screen_h = 0;

    int active_id = 0;  // widget that captured the mouse (drag in progress)

    // Text editing --------------------------------------------------------------------------------
    int focus_id = 0;
    widgets::TextEditSession edit;
    bool enter_pressed = false;  // set for the frame in which Enter was pressed in the focused field
    bool escape_pressed = false;
    std::function<std::string()> get_clipboard;
    std::function<void(const std::string&)> set_clipboard;

    // ----------------------------------------------------------------------------------------------
    void Begin(UiRenderer& renderer, const theme::Palette& palette, const UiInput& input, float dt_, double now,
               float sw, float sh) {
        ui = &renderer;
        pal = &palette;
        in = input;
        dt = dt_;
        time = now;
        screen_w = sw;
        screen_h = sh;
        tip_text_.clear();
        if (!in.mouse_down && active_id != 0) active_id = 0;
        if (focus_id != 0) edit.caret_blink += dt;
    }

    // Input for the layer below an overlay: no hover, no clicks.
    static UiInput Blocked(UiInput i) {
        i.mouse_x = i.mouse_y = -10000.0f;
        i.mouse_down = i.pressed = i.clicked = i.right_clicked = i.right_pressed = i.right_down = false;
        i.released = false;
        i.middle_down = false;
        i.wheel = i.wheel_x = 0.0f;
        i.click_count = 0;
        return i;
    }

    float Anim(int id, float target, float speed = 14.0f) {
        auto it = anims_.find(id);
        if (it == anims_.end()) {
            AnimFloat fresh;
            fresh.SnapTo(target);  // first use: start at the target instead of animating in from zero
            it = anims_.emplace(id, fresh).first;
        }
        AnimFloat& a = it->second;
        a.speed = speed;
        a.target = target;
        a.Update(dt);
        return a.value;
    }
    float AnimSnap(int id, float v) {
        anims_[id].SnapTo(v);
        return v;
    }
    float Hover(int id, bool hovered, float speed = 14.0f) { return hover_.Track(id, hovered, dt, speed); }
    bool Over(const Rect& r) const { return r.Contains(in.mouse_x, in.mouse_y); }
    bool Over(float x, float y, float w, float h) const { return Rect{x, y, w, h}.Contains(in.mouse_x, in.mouse_y); }

    // ---- Text ------------------------------------------------------------------------------------
    void Text(float x, float y, const std::string& s, UiColor c, float size = type::kBase, Face face = Face::Regular) {
        ui->DrawText(x, y, s, c, size, face);
    }
    // Text vertically centred on `cy`.
    void TextMid(float x, float cy, const std::string& s, UiColor c, float size = type::kBase, Face face = Face::Regular) {
        ui->DrawText(x, cy - size * 0.5f - 0.5f, s, c, size, face);
    }
    float Measure(const std::string& s, float size = type::kBase, Face face = Face::Regular) const {
        return ui->MeasureText(s, size, face);
    }
    void TextRight(float right, float cy, const std::string& s, UiColor c, float size = type::kBase, Face face = Face::Regular) {
        float w = Measure(s, size, face);
        TextMid(right - w, cy, s, c, size, face);
    }
    void TextCenter(float cx, float cy, const std::string& s, UiColor c, float size = type::kBase, Face face = Face::Regular) {
        float w = Measure(s, size, face);
        TextMid(cx - w * 0.5f, cy, s, c, size, face);
    }
    // Shortens `s` with an ellipsis so it fits in `max_w`.
    std::string Fit(const std::string& s, float max_w, float size = type::kBase, Face face = Face::Regular) const {
        if (Measure(s, size, face) <= max_w) return s;
        std::string out = s;
        while (!out.empty()) {
            out.erase(text::PrevBoundary(out, out.size()));
            if (Measure(out + "...", size, face) <= max_w) return out + "...";
        }
        return "";
    }
    void TextFit(float x, float cy, float max_w, const std::string& s, UiColor c, float size = type::kBase,
                 Face face = Face::Regular) {
        TextMid(x, cy, Fit(s, max_w, size, face), c, size, face);
    }

    // ---- Surfaces -----------------------------------------------------------------------------------
    void Card(float x, float y, float w, float h, float radius, UiColor fill, UiColor border, bool shadow = false) {
        if (shadow) ui->DrawShadow(x, y, w, h, radius, 14.0f, 0.0f, 5.0f, pal->shadow);
        ui->DrawRoundedRect(x, y, w, h, radius, fill);
        if (border.a > 0.0f) ui->DrawRoundedRectOutline(x, y, w, h, radius, 1.0f, border);
    }
    void HLine(float x, float y, float w, UiColor c) { ui->DrawRect(x, y, w, 1.0f, c); }
    void VLine(float x, float y, float h, UiColor c) { ui->DrawRect(x, y, 1.0f, h, c); }

    // ---- Buttons ---------------------------------------------------------------------------------------
    bool Button(int id, float x, float y, float w, float h, const std::string& label, BtnStyle style = BtnStyle::Secondary,
                int icon = kNoIcon, bool enabled = true, const std::string& tip = "") {
        bool hov = enabled && Over(x, y, w, h);
        float t = Hover(id, hov);
        float press = Anim(id + 1, (hov && in.mouse_down) ? 1.0f : 0.0f, 30.0f);
        const theme::Palette& p = *pal;
        UiColor fill{0, 0, 0, 0}, text = p.text_primary, border{0, 0, 0, 0};
        switch (style) {
            case BtnStyle::Primary:
                fill = LerpColor(p.accent, p.accent_hover, t);
                text = p.on_accent;
                break;
            case BtnStyle::Success:
                fill = LerpColor(theme::WithAlpha(p.success, 0.9f), p.success, t);
                text = UiColor{0.04f, 0.12f, 0.08f, 1.0f};
                break;
            case BtnStyle::Secondary:
                fill = LerpColor(p.surface_alt, p.surface_hover, t);
                border = LerpColor(p.border_soft, p.border, t);
                break;
            case BtnStyle::Ghost:
                fill = LerpColor(theme::WithAlpha(p.surface_hover, 0.0f), p.surface_hover, t);
                text = LerpColor(p.text_muted, p.text_primary, t);
                break;
            case BtnStyle::Danger:
                fill = LerpColor(p.danger_soft, theme::WithAlpha(p.danger, 0.28f), t);
                text = p.danger;
                break;
            case BtnStyle::Tonal:
                fill = LerpColor(p.accent_soft, theme::WithAlpha(p.accent, 0.30f), t);
                text = p.accent_text;
                break;
        }
        if (!enabled) {
            fill.a *= 0.5f;
            border.a *= 0.5f;
            text = p.text_faint;
        }
        float yo = press * 0.6f;
        if (fill.a > 0.001f) ui->DrawRoundedRect(x, y + yo, w, h, 8.0f, fill);
        if (border.a > 0.001f) ui->DrawRoundedRectOutline(x, y + yo, w, h, 8.0f, 1.0f, border);
        float tw = label.empty() ? 0.0f : Measure(label, type::kSm, Face::Bold);
        float iw = icon != kNoIcon ? 14.0f : 0.0f;
        float gap = (icon != kNoIcon && !label.empty()) ? 6.0f : 0.0f;
        float cx = x + (w - (iw + gap + tw)) * 0.5f;
        if (icon != kNoIcon) {
            DrawIcon(*ui, static_cast<Icon>(icon), cx + 7.0f, y + h * 0.5f + yo, 14.0f, text);
            cx += iw + gap;
        }
        if (!label.empty()) TextMid(cx, y + h * 0.5f + yo, label, text, type::kSm, Face::Bold);
        if (!tip.empty()) Tooltip(id, hov, tip, x, y, w, h);
        return hov && in.clicked && active_id == 0;
    }

    bool IconButton(int id, float x, float y, float s, Icon icon, const std::string& tip = "", bool active = false,
                    bool enabled = true, BtnStyle style = BtnStyle::Ghost, float icon_size = 15.0f) {
        bool hov = enabled && Over(x, y, s, s);
        float t = Hover(id, hov);
        const theme::Palette& p = *pal;
        UiColor fill{0, 0, 0, 0}, ic = LerpColor(p.text_muted, p.text_primary, t);
        if (style == BtnStyle::Primary) {
            fill = LerpColor(p.accent, p.accent_hover, t);
            ic = p.on_accent;
        } else if (style == BtnStyle::Success) {
            fill = LerpColor(p.success, theme::Scaled(p.success, 1.1f), t);
            ic = UiColor{0.04f, 0.12f, 0.08f, 1.0f};
        } else if (style == BtnStyle::Danger) {
            fill = LerpColor(p.danger_soft, theme::WithAlpha(p.danger, 0.3f), t);
            ic = p.danger;
        } else if (active) {
            fill = LerpColor(p.accent_soft, theme::WithAlpha(p.accent, 0.3f), t);
            ic = p.accent_text;
        } else {
            fill = LerpColor(theme::WithAlpha(p.surface_hover, 0.0f), p.surface_hover, t);
        }
        if (!enabled) {
            ic = p.text_faint;
            ic.a *= 0.6f;
            fill.a *= 0.4f;
        }
        if (fill.a > 0.001f) ui->DrawRoundedRect(x, y, s, s, std::min(8.0f, s * 0.3f), fill);
        DrawIcon(*ui, icon, x + s * 0.5f, y + s * 0.5f, icon_size, ic);
        if (!tip.empty()) Tooltip(id, hov, tip, x, y, s, s);
        return hov && in.clicked && active_id == 0;
    }

    // A toggle switch. Returns true when it changed.
    bool Switch(int id, float x, float y, bool& value) {
        const float w = 34.0f, h = 20.0f;
        bool hov = Over(x - 2, y - 2, w + 4, h + 4);
        float t = Hover(id, hov);
        float on = Anim(id + 7, value ? 1.0f : 0.0f, 18.0f);
        const theme::Palette& p = *pal;
        UiColor off_c = LerpColor(p.border, p.text_faint, t * 0.5f);
        ui->DrawRoundedRect(x, y, w, h, h * 0.5f, LerpColor(off_c, p.accent, on));
        float kx = x + 2.0f + on * (w - h);
        ui->DrawShadow(kx, y + 2.0f, h - 4.0f, h - 4.0f, (h - 4.0f) * 0.5f, 3.0f, 0.0f, 1.0f, UiColor{0, 0, 0, 0.35f});
        ui->DrawCircle(kx + (h - 4.0f) * 0.5f, y + h * 0.5f, (h - 4.0f) * 0.5f, UiColor{1, 1, 1, 1});
        if (hov && in.clicked && active_id == 0) {
            value = !value;
            return true;
        }
        return false;
    }

    // A labelled row: label on the left, switch on the right.
    bool SwitchRow(int id, float x, float y, float w, const std::string& label, bool& value, const std::string& hint = "") {
        float cy = y + 16.0f;
        TextMid(x, hint.empty() ? cy : cy - 6.0f, label, pal->text_primary, type::kBase);
        if (!hint.empty()) TextMid(x, cy + 8.0f, hint, pal->text_faint, type::kXs);
        return Switch(id, x + w - 34.0f, cy - 10.0f, value);
    }

    // Horizontal slider. Returns true while the value is changing.
    bool Slider(int id, float x, float y, float w, float& value, float lo, float hi, float step = 0.0f,
                UiColor fill_color = UiColor{-1, 0, 0, 0}) {
        const float h = 20.0f;
        Rect r{x - 6.0f, y, w + 12.0f, h};
        bool hov = Over(r) || active_id == id;
        float t = Hover(id, hov);
        if (Over(r) && in.pressed && active_id == 0) active_id = id;
        bool changed = false;
        if (active_id == id) {
            float f = std::clamp((in.mouse_x - x) / w, 0.0f, 1.0f);
            float v = lo + f * (hi - lo);
            if (step > 0.0f) v = std::round(v / step) * step;
            v = std::clamp(v, lo, hi);
            if (v != value) {
                value = v;
                changed = true;
            }
        }
        float f = hi > lo ? std::clamp((value - lo) / (hi - lo), 0.0f, 1.0f) : 0.0f;
        float fv = Anim(id + 3, f, 40.0f);
        UiColor col = fill_color.r < 0 ? pal->accent : fill_color;
        float cy = y + h * 0.5f;
        ui->DrawRoundedRect(x, cy - 2.0f, w, 4.0f, 2.0f, pal->surface_hover);
        ui->DrawRoundedRect(x, cy - 2.0f, std::max(4.0f, w * fv), 4.0f, 2.0f, col);
        float kr = 6.0f + t * 1.5f;
        float kx = x + w * fv;
        ui->DrawShadow(kx - kr, cy - kr, kr * 2.0f, kr * 2.0f, kr, 4.0f, 0.0f, 1.5f, UiColor{0, 0, 0, 0.35f});
        ui->DrawCircle(kx, cy, kr, UiColor{1, 1, 1, 1});
        ui->DrawCircle(kx, cy, kr - 2.6f, col);
        return changed;
    }

    // Segmented control. Returns true when the selection changed.
    bool Segmented(int id, float x, float y, float w, float h, const std::vector<std::string>& labels, int& sel,
                   float text_size = type::kSm) {
        const theme::Palette& p = *pal;
        ui->DrawRoundedRect(x, y, w, h, 8.0f, p.surface_alt);
        ui->DrawRoundedRectOutline(x, y, w, h, 8.0f, 1.0f, p.border_soft);
        float n = static_cast<float>(labels.size());
        float sw = (w - 4.0f) / n;
        float ind = Anim(id + 5, static_cast<float>(sel), 22.0f);
        ui->DrawRoundedRect(x + 2.0f + ind * sw, y + 2.0f, sw, h - 4.0f, 6.0f, p.surface_hover);
        ui->DrawRoundedRectOutline(x + 2.0f + ind * sw, y + 2.0f, sw, h - 4.0f, 6.0f, 1.0f, p.border);
        bool changed = false;
        for (size_t i = 0; i < labels.size(); ++i) {
            float bx = x + 2.0f + sw * static_cast<float>(i);
            bool hov = Over(bx, y, sw, h);
            bool is = static_cast<int>(i) == sel;
            UiColor c = is ? p.text_primary : LerpColor(p.text_muted, p.text_primary, Hover(id + 10 + static_cast<int>(i), hov));
            TextCenter(bx + sw * 0.5f, y + h * 0.5f, labels[i], c, text_size, is ? Face::Bold : Face::Regular);
            if (hov && in.clicked && !is && active_id == 0) {
                sel = static_cast<int>(i);
                changed = true;
            }
        }
        return changed;
    }

    // A rounded label. Returns its width.
    float Chip(float x, float cy, const std::string& label, UiColor fill, UiColor text, float size = type::kXs,
               Face face = Face::Bold, float pad = 8.0f, float h = 18.0f) {
        float w = Measure(label, size, face) + pad * 2.0f;
        ui->DrawRoundedRect(x, cy - h * 0.5f, w, h, h * 0.5f, fill);
        TextMid(x + pad, cy, label, text, size, face);
        return w;
    }
    // Small keyboard hint, e.g. "Ctrl+K".
    float KeyHint(float x, float cy, const std::string& label) {
        float w = Measure(label, type::kXs, Face::Regular) + 10.0f;
        ui->DrawRoundedRect(x, cy - 9.0f, w, 18.0f, 5.0f, pal->surface_alt);
        ui->DrawRoundedRectOutline(x, cy - 9.0f, w, 18.0f, 5.0f, 1.0f, pal->border_soft);
        TextMid(x + 5.0f, cy, label, pal->text_muted, type::kXs);
        return w;
    }

    void SectionLabel(float x, float y, const std::string& label) {
        std::string up = label;
        for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        Text(x, y, up, pal->text_faint, type::kXs, Face::Bold);
    }

    // ---- Text field ------------------------------------------------------------------------------------
    // Single-line text field. `value` is the stored string: while the field has focus the edit buffer is copied
    // back into it every frame. Returns true when the user changed the text this frame. Returns the focus state
    // through `focus_id == id`.
    bool Field(int id, float x, float y, float w, float h, std::string& value, const std::string& placeholder = "",
               int icon = kNoIcon, bool select_all_on_focus = false) {
        const theme::Palette& p = *pal;
        bool focused = focus_id == id;
        bool hov = Over(x, y, w, h);
        float f = Anim(id + 2, focused ? 1.0f : 0.0f, 20.0f);
        float t = Hover(id, hov);
        if (f > 0.01f) ui->DrawShadow(x, y, w, h, 8.0f, 4.0f, 0, 0, theme::WithAlpha(p.accent, 0.25f * f));
        ui->DrawRoundedRect(x, y, w, h, 8.0f, p.surface_alt);
        ui->DrawRoundedRectOutline(x, y, w, h, 8.0f, 1.0f, LerpColor(LerpColor(p.border_soft, p.border, t), p.accent, f));

        float tx = x + 10.0f;
        if (icon != kNoIcon) {
            DrawIcon(*ui, static_cast<Icon>(icon), x + 17.0f, y + h * 0.5f, 14.0f, p.text_faint);
            tx = x + 30.0f;
        }
        float inner_w = x + w - 8.0f - tx;
        const float size = type::kBase;
        bool changed = false;

        if (hov && in.pressed && active_id == 0) {
            if (!focused) {
                focus_id = id;
                focused = true;
                edit.active = true;
                edit.single_line = true;
                edit.SetText(value);
                edit.scroll_y = 0.0f;
                if (select_all_on_focus) edit.SelectAll();
                edit.ResetBlink();
            } else {
                // Place the caret under the mouse; double click selects all.
                float rel = in.mouse_x - tx + edit.scroll_y;
                size_t pos = CaretFromX(edit.buffer, size, rel);
                if (in.click_count >= 2) {
                    edit.SelectAll();
                } else {
                    edit.MoveTo(pos, in.shift);
                    drag_field_ = id;
                }
            }
            active_id = id;
        } else if (!hov && in.pressed && focused) {
            Blur();
            focused = false;
        }
        if (focused && active_id == id && drag_field_ == id && in.mouse_down && !in.pressed) {
            float rel = in.mouse_x - tx + edit.scroll_y;
            edit.MoveTo(CaretFromX(edit.buffer, size, rel), true);
        }
        if (!in.mouse_down) drag_field_ = 0;

        if (focused) {
            if (edit.buffer != value) {
                value = edit.buffer;
                changed = true;
            }
        }
        const std::string& shown = focused ? edit.buffer : value;
        float cy = y + h * 0.5f;
        ui->PushScissor(tx, y + 1.0f, inner_w, h - 2.0f);
        if (focused) {
            float caret_x = Measure(shown.substr(0, edit.caret), size);
            float total = Measure(shown, size);
            // Keep the caret visible.
            if (caret_x - edit.scroll_y > inner_w - 4.0f) edit.scroll_y = caret_x - inner_w + 4.0f;
            if (caret_x - edit.scroll_y < 0.0f) edit.scroll_y = caret_x;
            if (total <= inner_w) edit.scroll_y = 0.0f;
            if (edit.HasSelection()) {
                float a = Measure(shown.substr(0, edit.SelectionBegin()), size);
                float b = Measure(shown.substr(0, edit.SelectionEnd()), size);
                ui->DrawRoundedRect(tx + a - edit.scroll_y, cy - 9.0f, b - a, 18.0f, 3.0f, p.accent_soft);
            }
            TextMid(tx - edit.scroll_y, cy, shown, p.text_primary, size);
            bool on = std::fmod(edit.caret_blink, 1.1f) < 0.65f;
            if (on) ui->DrawRect(tx + caret_x - edit.scroll_y, cy - 8.0f, 1.5f, 16.0f, p.accent_text);
        } else if (shown.empty() && !placeholder.empty()) {
            TextMid(tx, cy, placeholder, p.text_faint, size);
        } else {
            TextMid(tx, cy, shown, p.text_primary, size);
        }
        ui->PopScissor();
        return changed;
    }

    // Gives keyboard focus to field `id` programmatically (e.g. inline rename), starting from `text`.
    void Focus(int id, const std::string& text, bool select_all = true) {
        if (focus_id == id) return;
        focus_id = id;
        edit.active = true;
        edit.single_line = true;
        edit.SetText(text);
        edit.scroll_y = 0.0f;
        if (select_all) edit.SelectAll();
        edit.ResetBlink();
    }

    void Blur() {
        focus_id = 0;
        edit.active = false;
        edit.anchor = widgets::TextEditSession::kNpos;
    }

    // Key routing (call for press + repeat). Returns true if the key was consumed by the focused field.
    bool OnKey(int key, int mods) {
        if (focus_id == 0) return false;
        bool shift = (mods & GLFW_MOD_SHIFT) != 0, ctrl = (mods & GLFW_MOD_CONTROL) != 0;
        switch (key) {
            case GLFW_KEY_LEFT: edit.MoveLeft(shift, ctrl); return true;
            case GLFW_KEY_RIGHT: edit.MoveRight(shift, ctrl); return true;
            case GLFW_KEY_HOME: edit.MoveHome(shift, true); return true;
            case GLFW_KEY_END: edit.MoveEnd(shift, true); return true;
            case GLFW_KEY_BACKSPACE: edit.Backspace(ctrl); return true;
            case GLFW_KEY_DELETE: edit.Delete(ctrl); return true;
            case GLFW_KEY_ENTER:
            case GLFW_KEY_KP_ENTER: enter_pressed = true; return true;
            case GLFW_KEY_ESCAPE: escape_pressed = true; Blur(); return true;
            case GLFW_KEY_TAB: return true;
            default: break;
        }
        if (ctrl) {
            if (key == GLFW_KEY_A) { edit.SelectAll(); return true; }
            if (key == GLFW_KEY_C) {
                if (edit.HasSelection() && set_clipboard) set_clipboard(edit.SelectedText());
                return true;
            }
            if (key == GLFW_KEY_X) {
                if (edit.HasSelection() && set_clipboard) set_clipboard(edit.SelectedText());
                edit.DeleteSelection();
                return true;
            }
            if (key == GLFW_KEY_V) {
                if (get_clipboard) edit.InsertText(get_clipboard());
                return true;
            }
            return true;  // swallow other Ctrl shortcuts while typing
        }
        return false;
    }
    void OnChar(unsigned int cp) {
        if (focus_id != 0) edit.FeedChar(cp);
    }
    // Consumes the one-frame Enter/Escape flags (call at the end of a frame).
    void EndFrame() {
        enter_pressed = escape_pressed = false;
        DrawTooltip();
    }

    // ---- Tooltips ---------------------------------------------------------------------------------------
    void Tooltip(int id, bool hovered, const std::string& text, float x, float y, float w, float h) {
        if (!hovered) {
            if (tip_id_ == id) tip_id_ = 0;
            return;
        }
        if (tip_id_ != id) {
            tip_id_ = id;
            tip_since_ = time;
        }
        if (time - tip_since_ > 0.45 && !in.mouse_down) {
            tip_text_ = text;
            tip_rect_ = Rect{x, y, w, h};
        }
    }

private:
    static size_t CaretFromX_impl(const UiRenderer& ui, const std::string& s, float size, float rel_x) {
        size_t pos = 0;
        float prev = 0.0f;
        while (pos < s.size()) {
            size_t nxt = text::NextBoundary(s, pos);
            float w = ui.MeasureText(s.substr(0, nxt), size);
            if (rel_x < (prev + w) * 0.5f) return pos;
            prev = w;
            pos = nxt;
        }
        return s.size();
    }
    size_t CaretFromX(const std::string& s, float size, float rel_x) const { return CaretFromX_impl(*ui, s, size, rel_x); }

    void DrawTooltip() {
        if (tip_text_.empty()) return;
        const theme::Palette& p = *pal;
        float w = Measure(tip_text_, type::kSm) + 20.0f, h = 26.0f;
        float x = tip_rect_.x + tip_rect_.w * 0.5f - w * 0.5f;
        float y = tip_rect_.B() + 8.0f;
        if (y + h > screen_h - 4.0f) y = tip_rect_.y - h - 8.0f;
        x = std::clamp(x, 6.0f, screen_w - w - 6.0f);
        float a = std::clamp(static_cast<float>(time - tip_since_ - 0.45) * 8.0f, 0.0f, 1.0f);
        ui->DrawShadow(x, y, w, h, 7.0f, 10.0f, 0.0f, 4.0f, theme::WithAlpha(p.shadow, p.shadow.a * a));
        ui->DrawRoundedRect(x, y, w, h, 7.0f, theme::WithAlpha(p.surface_hover, a));
        ui->DrawRoundedRectOutline(x, y, w, h, 7.0f, 1.0f, theme::WithAlpha(p.border, a));
        ui->DrawText(x + 10.0f, y + 6.0f, tip_text_, theme::WithAlpha(p.text_primary, a), type::kSm);
    }

    widgets::HoverAnimator hover_;
    std::unordered_map<int, AnimFloat> anims_;
    int drag_field_ = 0;
    int tip_id_ = 0;
    double tip_since_ = 0.0;
    std::string tip_text_;
    Rect tip_rect_;
};

}  // namespace homeorhesis

#endif  // HOMEORHESIS_UI_KIT_H
