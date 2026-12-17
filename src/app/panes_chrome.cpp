// panes_chrome.cpp - toolbar, status bar, toasts and the context menu.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/app.h"

namespace homeorhesis {

namespace {
std::string FormatSimTime(double ms) {
    int total_tenths = static_cast<int>(ms / 100.0);
    int mins = total_tenths / 600;
    int secs = (total_tenths / 10) % 60;
    int tenth = total_tenths % 10;
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%02d:%02d.%d", mins, secs, tenth);
    return buf;
}
}  // namespace

// ======================================================================================================
// Toolbar
// ======================================================================================================

void AppCore::DrawToolbar() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const Rect& r = L_.toolbar;
    ui.DrawRect(r.x, r.y, r.w, r.h, p.sidebar);
    ui.DrawRect(r.x, r.B() - 1.0f, r.w, 1.0f, p.border_soft);

    const float cy = r.h * 0.5f;
    const bool narrow = W_ < 1260.0f;
    const bool tiny = W_ < 1080.0f;

    // ---- left: brand + project ---------------------------------------------------------------------------
    float x = 14.0f;
    {
        float s = 30.0f;
        ui.DrawRoundedRect(x, cy - s * 0.5f, s, s, 9.0f, p.accent);
        ui.DrawGradientRect(x + 3.0f, cy - s * 0.5f + 1.0f, s - 6.0f, s * 0.4f, UiColor{1, 1, 1, 0.16f}, UiColor{1, 1, 1, 0.0f});
        // tiny network glyph
        float gx = x + s * 0.5f, gy = cy;
        UiColor w{1, 1, 1, 0.95f};
        ui.DrawLine(gx - 6.0f, gy + 4.0f, gx, gy - 5.0f, 1.6f, w);
        ui.DrawLine(gx + 6.0f, gy + 4.0f, gx, gy - 5.0f, 1.6f, w);
        ui.DrawLine(gx - 6.0f, gy + 4.0f, gx + 6.0f, gy + 4.0f, 1.6f, w);
        ui.DrawCircle(gx, gy - 5.0f, 2.6f, w);
        ui.DrawCircle(gx - 6.0f, gy + 4.0f, 2.6f, w);
        ui.DrawCircle(gx + 6.0f, gy + 4.0f, 2.6f, w);
        {
            Rect hb{x, cy - s * 0.5f, s, s};
            bool hh = k_.Over(hb);
            k_.Tooltip(Id("brand_tip"), hh, "Home  -  recent projects & new", hb.x, hb.y, hb.w, hb.h);
            if (hh && k_.in.clicked) OpenHome();
        }
        x += s + 10.0f;
        if (!tiny) {
            k_.TextMid(x, cy - 0.0f, "Homeorhesis", p.text_primary, type::kBody, Face::Bold);
            x += k_.Measure("Homeorhesis", type::kBody, Face::Bold) + 16.0f;
        }
    }
    {
        // Project name button
        std::string name = project_name_;
        float nw = std::min(190.0f, k_.Measure(name, type::kBase, Face::Bold) + 46.0f + (dirty_ ? 14.0f : 0.0f));
        Rect b{x, cy - 17.0f, nw, 34.0f};
        bool hov = k_.Over(b);
        float t = k_.Hover(Id("proj_btn"), hov);
        ui.DrawRoundedRect(b.x, b.y, b.w, b.h, 9.0f, LerpColor(theme::WithAlpha(p.surface_hover, 0.0f), p.surface_hover, t));
        DrawIcon(ui, Icon::File, b.x + 16.0f, cy, 14.0f, p.text_muted);
        k_.TextFit(b.x + 30.0f, cy, nw - 44.0f - (dirty_ ? 12.0f : 0.0f), name, p.text_primary, type::kBase, Face::Bold);
        if (dirty_) ui.DrawCircle(b.R() - 12.0f, cy, 3.5f, p.warning);
        k_.Tooltip(Id("proj_btn"), hov, "Projects  (Ctrl+O)", b.x, b.y, b.w, b.h);
        if (hov && k_.in.clicked) OpenModal(Modal::Projects);
        x += nw + 4.0f;
        if (k_.IconButton(Id("tb_save"), x, cy - 16.0f, 32.0f, Icon::Save, dirty_ ? "Save  (Ctrl+S) - unsaved changes" : "Save  (Ctrl+S)", false, true, BtnStyle::Ghost)) QuickSave();
        x += 34.0f;
        if (k_.IconButton(Id("tb_open"), x, cy - 16.0f, 32.0f, Icon::Open, "Open project  (Ctrl+O)")) OpenModal(Modal::Projects);
        x += 34.0f;
        if (k_.IconButton(Id("tb_export"), x, cy - 16.0f, 32.0f, Icon::Image, "Export diagram as image  (Ctrl+E)")) OpenModal(Modal::Export);
        x += 36.0f;
    }
    const float left_end = x;

    // ---- right: search, panel toggles, theme, settings ----------------------------------------------------
    float rx = W_ - 14.0f;
    auto right_icon = [&](const char* tag, Icon icon, const char* tip, bool active, std::function<void()> fn) {
        rx -= 34.0f;
        if (k_.IconButton(Id(tag), rx, cy - 17.0f, 34.0f, icon, tip, active)) fn();
        rx -= 2.0f;
    };
    right_icon("tb_help", Icon::Help, "Keyboard shortcuts  (F1)", false, [this]() { OpenModal(Modal::Help); });
    right_icon("tb_settings", Icon::Gear, "Settings  (Ctrl+,)", false, [this]() { OpenModal(Modal::Settings); });
    right_icon("tb_theme", theme_.mode() == theme::Mode::Dark ? Icon::Sun : Icon::Moon,
               theme_.mode() == theme::Mode::Dark ? "Switch to light theme  (Ctrl+D)" : "Switch to dark theme  (Ctrl+D)", false, [this]() { theme_.Toggle(); });
    rx -= 6.0f;
    k_.VLine(rx, cy - 11.0f, 22.0f, p.border_soft);
    rx -= 8.0f;
    right_icon("tb_inspector", Icon::SidebarRight, "Toggle inspector  (Ctrl+I)", show_inspector_, [this]() { show_inspector_ = !show_inspector_; });
    right_icon("tb_dock", Icon::PanelBottom, "Toggle timeline & metrics  (Ctrl+J)", show_dock_, [this]() { show_dock_ = !show_dock_; });
    right_icon("tb_sidebar", Icon::SidebarLeft, "Toggle components  (Ctrl+B)", show_sidebar_, [this]() { show_sidebar_ = !show_sidebar_; });
    rx -= 8.0f;
    {
        float sw = narrow ? 36.0f : 206.0f;
        rx -= sw;
        Rect b{rx, cy - 17.0f, sw, 34.0f};
        bool hov = k_.Over(b);
        float t = k_.Hover(Id("tb_search"), hov);
        ui.DrawRoundedRect(b.x, b.y, b.w, b.h, 9.0f, LerpColor(p.surface_alt, p.surface_hover, t));
        ui.DrawRoundedRectOutline(b.x, b.y, b.w, b.h, 9.0f, 1.0f, LerpColor(p.border_soft, p.border, t));
        DrawIcon(ui, Icon::Search, b.x + 18.0f, cy, 14.0f, p.text_muted);
        if (!narrow) {
            k_.TextMid(b.x + 34.0f, cy, "Search commands", p.text_faint, type::kSm);
            k_.KeyHint(b.R() - 50.0f, cy, "Ctrl K");
        }
        if (narrow) k_.Tooltip(Id("tb_search"), hov, "Command palette  (Ctrl+K)", b.x, b.y, b.w, b.h);
        if (hov && k_.in.clicked) OpenPalette();
    }
    const float right_start = rx - 12.0f;

    // ---- centre: transport -------------------------------------------------------------------------------
    {
        const bool running = engine_.IsRunning();
        float speed_w = tiny ? 0.0f : 5 * 38.0f + 4.0f;
        float time_w = narrow ? 0.0f : 84.0f;
        float group_w = 8.0f + 92.0f + 6.0f + 34.0f + 2.0f + 34.0f + 10.0f + (speed_w > 0 ? speed_w + 10.0f : 0.0f) + (time_w > 0 ? time_w + 6.0f : 0.0f);
        float gx = std::max(left_end + 6.0f, (W_ - group_w) * 0.5f);
        if (gx + group_w > right_start) gx = std::max(left_end + 2.0f, right_start - group_w);
        float gh = 40.0f;
        k_.Card(gx, cy - gh * 0.5f, group_w, gh, 12.0f, p.surface_alt, p.border_soft);
        float x2 = gx + 8.0f;
        if (running) {
            if (k_.Button(Id("tb_run"), x2, cy - 15.0f, 92.0f, 30.0f, "Pause", BtnStyle::Secondary, static_cast<int>(Icon::Pause), true, "Pause  (Space)")) SetRunning(false);
        } else {
            if (k_.Button(Id("tb_run"), x2, cy - 15.0f, 92.0f, 30.0f, "Run", BtnStyle::Success, static_cast<int>(Icon::Play), true, "Run the simulation  (Space)")) SetRunning(true);
        }
        x2 += 92.0f + 6.0f;
        if (k_.IconButton(Id("tb_step"), x2, cy - 15.0f, 30.0f, Icon::Step, "Step 100 ms  (.)")) engine_.Step(100.0f, m_.sim_nodes);
        x2 += 32.0f;
        if (k_.IconButton(Id("tb_reset"), x2, cy - 15.0f, 30.0f, Icon::Reset, "Reset simulation  (R)")) { ResetSimulation(); ToastMsg("Simulation reset"); }
        x2 += 38.0f;
        if (speed_w > 0) {
            std::vector<std::string> labels = {"0.25x", "0.5x", "1x", "2x", "4x"};
            k_.Segmented(Id("tb_speed"), x2, cy - 15.0f, speed_w, 30.0f, labels, speed_idx_, type::kXs);
            x2 += speed_w + 6.0f;
        }
        if (time_w > 0) {
            std::string t = FormatSimTime(engine_.NowMs());
            DrawIcon(ui, Icon::Clock, x2 + 10.0f, cy, 13.0f, running ? p.success : p.text_faint);
            k_.TextMid(x2 + 24.0f, cy, t, p.text_primary, type::kBase, Face::Bold);
        }
    }
}

// ======================================================================================================
// Status bar
// ======================================================================================================

void AppCore::DrawStatusBar() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const Rect& r = L_.status;
    ui.DrawRect(r.x, r.y, r.w, r.h, p.sidebar);
    ui.DrawRect(r.x, r.y, r.w, 1.0f, p.border_soft);
    float cy = r.y + r.h * 0.5f;
    const bool running = engine_.IsRunning();
    float x = 14.0f;
    float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(now_) * 4.0f);
    UiColor sc = running ? p.success : p.warning;
    if (running) ui.DrawShadow(x - 5.0f, cy - 5.0f, 10.0f, 10.0f, 5.0f, 5.0f, 0, 0, theme::WithAlpha(sc, 0.5f * pulse));
    ui.DrawCircle(x, cy, 3.5f, sc);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%s  -  %gx", running ? "Running" : "Paused", kSpeeds[speed_idx_]);
    k_.TextMid(x + 12.0f, cy, buf, p.text_muted, type::kXs, Face::Bold);
    x += 12.0f + k_.Measure(buf, type::kXs, Face::Bold) + 18.0f;
    std::snprintf(buf, sizeof(buf), "%zu in flight", engine_.InFlight().size());
    k_.TextMid(x, cy, buf, p.text_faint, type::kXs);
    x += k_.Measure(buf, type::kXs) + 18.0f;
    if (scenario_playing_) {
        k_.Chip(x, cy, "REPLAYING", theme::WithAlpha(p.info, 0.2f), p.info, type::k2xs, Face::Bold, 7.0f, 15.0f);
    }

    // Right side: selection + counts
    std::string right;
    if (sel_.size() == 1) { const GraphNode* n = m_.FindNode(sel_[0]); right = n ? n->label : ""; }
    else if (sel_.size() > 1) right = std::to_string(sel_.size()) + " selected";
    else if (sel_edge_a_ >= 0) right = "1 connection selected";
    else if (sel_group_ >= 0) right = "group selected";
    std::snprintf(buf, sizeof(buf), "%zu components   %zu connections   %zu groups", m_.nodes.size(), m_.edges.size(), m_.groups.size());
    std::string counts = buf;
    float rx = W_ - 14.0f;
    k_.TextRight(rx, cy, counts, p.text_faint, type::kXs);
    rx -= k_.Measure(counts, type::kXs) + 18.0f;
    if (!right.empty()) {
        k_.TextRight(rx, cy, right, p.accent_text, type::kXs, Face::Bold);
    }
}

// ======================================================================================================
// Toasts
// ======================================================================================================

void AppCore::DrawToasts(float dt) {
    (void)dt;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    float y = H_ - L_.status.h - 16.0f;
    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
        const Toast& t = toasts_[static_cast<size_t>(i)];
        float in_t = EaseOutCubic(std::min(t.age / 0.28f, 1.0f));
        float out_t = std::clamp((t.life - t.age) / 0.3f, 0.0f, 1.0f);
        float a = in_t * out_t;
        float tw = k_.Measure(t.text, type::kBase);
        float w = std::min(tw + 64.0f, W_ - 40.0f), h = 40.0f;
        float x = (W_ - w) * 0.5f;
        float yy = y - h + (1.0f - in_t) * 16.0f;
        UiColor c = t.kind == 1 ? p.success : t.kind == 2 ? p.warning : t.kind == 3 ? p.danger : p.info;
        ui.DrawShadow(x, yy, w, h, 12.0f, 16.0f, 0, 6, theme::WithAlpha(p.shadow, p.shadow.a * a));
        ui.DrawRoundedRect(x, yy, w, h, 12.0f, theme::WithAlpha(p.surface_hover, a));
        ui.DrawRoundedRectOutline(x, yy, w, h, 12.0f, 1.0f, theme::WithAlpha(LerpColor(p.border, c, 0.5f), a));
        ui.DrawCircle(x + 22.0f, yy + h * 0.5f, 9.0f, theme::WithAlpha(c, 0.22f * a));
        DrawIcon(ui, t.kind == 1 ? Icon::Check : t.kind >= 2 ? Icon::Alert : Icon::Info, x + 22.0f, yy + h * 0.5f, 12.0f, theme::WithAlpha(c, a));
        ui.PushScissor(x + 38.0f, yy, w - 44.0f, h);
        ui.DrawText(x + 40.0f, yy + h * 0.5f - type::kBase * 0.5f - 0.5f, t.text, theme::WithAlpha(p.text_primary, a), type::kBase);
        ui.PopScissor();
        y -= h + 8.0f;
    }
}

// ======================================================================================================
// Context menu
// ======================================================================================================

void AppCore::OpenMenu(float sx, float sy, std::vector<MenuItem> items) {
    menu_.open = true;
    menu_.items = std::move(items);
    menu_.x = sx + 4.0f;
    menu_.y = sy + 4.0f;
    menu_.opened_at = static_cast<float>(now_);
    menu_.t.SnapTo(0.0f);
}

void AppCore::DrawContextMenu(float dt) {
    (void)dt;
    if (!menu_.open && menu_.t.value < 0.01f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const UiInput& in = raw_in_;
    float a = menu_.t.value;
    // Measure
    float w = 210.0f, h = 8.0f;
    for (const auto& it : menu_.items) {
        if (it.separator) { h += 9.0f; continue; }
        if (it.header) { h += 28.0f; w = std::max(w, k_.Measure(it.label, type::kXs, Face::Bold) + 32.0f); continue; }
        float lw = k_.Measure(it.label, type::kBase) + 54.0f + (it.hint.empty() ? 0.0f : k_.Measure(it.hint, type::kXs) + 24.0f);
        w = std::max(w, lw);
        h += 30.0f;
    }
    w = std::min(w, 340.0f);
    float x = std::min(menu_.x, W_ - w - 8.0f), y = std::min(menu_.y, H_ - h - 8.0f);
    x = std::max(8.0f, x); y = std::max(8.0f, y);
    float slide = (1.0f - EaseOutCubic(a)) * -6.0f;
    y += slide;

    ui.DrawShadow(x, y, w, h, 12.0f, 18.0f, 0, 8, theme::WithAlpha(p.shadow, p.shadow.a * a));
    ui.DrawRoundedRect(x, y, w, h, 12.0f, theme::WithAlpha(p.surface, std::min(1.0f, a * 1.5f)));
    ui.DrawRoundedRectOutline(x, y, w, h, 12.0f, 1.0f, theme::WithAlpha(p.border, a));
    if (a < 0.4f && !menu_.open) return;

    const bool armed = static_cast<float>(now_) - menu_.opened_at > 0.2f;
    float iy = y + 4.0f;
    int idx = 0;
    std::function<void()> to_run;
    for (auto& it : menu_.items) {
        ++idx;
        if (it.separator) {
            ui.DrawRect(x + 10.0f, iy + 4.0f, w - 20.0f, 1.0f, theme::WithAlpha(p.border_soft, a));
            iy += 9.0f;
            continue;
        }
        if (it.header) {
            std::string up = it.label;
            ui.DrawText(x + 16.0f, iy + 9.0f, k_.Fit(up, w - 32.0f, type::kXs, Face::Bold), theme::WithAlpha(p.text_faint, a), type::kXs, Face::Bold);
            iy += 28.0f;
            continue;
        }
        Rect row{x + 4.0f, iy, w - 8.0f, 28.0f};
        bool hov = it.enabled && row.Contains(in.mouse_x, in.mouse_y);
        float t = k_.Hover(Id("menu_item", idx), hov, 22.0f);
        if (t > 0.01f) ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 8.0f, theme::Faded(it.danger ? p.danger_soft : p.surface_hover, t * a));
        UiColor tc = !it.enabled ? p.text_faint : (it.danger ? p.danger : p.text_primary);
        float tx = x + 16.0f;
        if (it.has_icon) {
            DrawIcon(ui, it.icon, x + 24.0f, iy + 14.0f, 14.0f, theme::WithAlpha(it.danger ? p.danger : LerpColor(p.text_muted, p.text_primary, t), a));
            tx = x + 40.0f;
        } else if (it.swatch.a > 0.0f) {
            ui.DrawRoundedRect(x + 17.0f, iy + 8.0f, 12.0f, 12.0f, 4.0f, theme::WithAlpha(it.swatch, a));
            tx = x + 40.0f;
        }
        ui.DrawText(tx, iy + 14.0f - type::kBase * 0.5f - 0.5f, it.label, theme::WithAlpha(tc, a), type::kBase);
        if (!it.hint.empty()) {
            float hw = k_.Measure(it.hint, type::kXs);
            ui.DrawText(x + w - 14.0f - hw, iy + 14.0f - type::kXs * 0.5f - 0.5f, it.hint, theme::WithAlpha(p.text_faint, a), type::kXs);
        }
        if (hov && in.clicked && armed && menu_.open) to_run = it.run;
        iy += 30.0f;
    }
    if (menu_.open && armed) {
        bool inside = Rect{x, y, w, h}.Contains(in.mouse_x, in.mouse_y);
        if (to_run) {
            menu_.open = false;
            to_run();
        } else if (!inside && (in.pressed || in.right_pressed)) {
            menu_.open = false;
        }
    }
}

}  // namespace homeorhesis
