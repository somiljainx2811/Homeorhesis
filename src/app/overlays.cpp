// overlays.cpp - everything that floats above the workspace: command palette, modals (settings, projects,
// shortcuts, templates) and the drag ghost shown while pulling a component out of the sidebar.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>

#include <filesystem>

#include "app/app.h"

namespace homeorhesis {

namespace {

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// Subsequence match with a score (higher = better). Returns -1 when `q` does not match `s`.
int FuzzyScore(const std::string& s, const std::string& q) {
    if (q.empty()) return 0;
    std::string ls = Lower(s), lq = Lower(q);
    size_t pos = ls.find(lq);
    if (pos != std::string::npos) return 1000 - static_cast<int>(pos) * 4 - static_cast<int>(ls.size());
    int score = 0;
    size_t si = 0;
    int run = 0;
    for (char c : lq) {
        if (c == ' ') continue;
        size_t f = ls.find(c, si);
        if (f == std::string::npos) return -1;
        run = (f == si) ? run + 1 : 0;
        score += 10 + run * 6 - static_cast<int>(f - si);
        if (f == 0 || ls[f - 1] == ' ') score += 12;
        si = f + 1;
    }
    return std::max(1, score);
}

std::string RelTime(long long t) {
    long long now = static_cast<long long>(std::time(nullptr));
    long long d = now - t;
    char b[48];
    if (t <= 0) return "";
    if (d < 60) return "just now";
    if (d < 3600) { std::snprintf(b, sizeof(b), "%lld min ago", d / 60); return b; }
    if (d < 86400) { std::snprintf(b, sizeof(b), "%lld h ago", d / 3600); return b; }
    if (d < 86400 * 30) { std::snprintf(b, sizeof(b), "%lld d ago", d / 86400); return b; }
    std::time_t tt = static_cast<std::time_t>(t);
    std::tm tmv{};
#if defined(_WIN32)
    localtime_s(&tmv, &tt);
#else
    localtime_r(&tt, &tmv);
#endif
    std::strftime(b, sizeof(b), "%Y-%m-%d", &tmv);
    return b;
}

std::string FmtSize(long long n) {
    char b[32];
    if (n < 1024) std::snprintf(b, sizeof(b), "%lld B", n);
    else std::snprintf(b, sizeof(b), "%.1f KB", static_cast<double>(n) / 1024.0);
    return b;
}

Modal g_last_modal = Modal::None;

}  // namespace

// ======================================================================================================
// Entry point
// ======================================================================================================

void AppCore::DrawOverlays(float dt) {
    DrawDragGhost();
    DrawModal(dt);
    DrawPalette(dt);
    DrawContextMenu(dt);
}

void AppCore::DrawDragGhost() {
    if (drag_.kind != DragKind::PaletteItem || !drag_.moved || pal_drag_kind_ < 0) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    sim::NodeKind kind = static_cast<sim::NodeKind>(pal_drag_kind_);
    float mx = raw_in_.mouse_x, my = raw_in_.mouse_y;
    float z = zoom_.value;
    bool over = canvas_hot_;
    float s = over ? kNodeHalf * 2.0f * z : 150.0f;
    float h = over ? s : 44.0f;
    UiColor kc = KindColor(kind);
    ui.DrawShadow(mx - s * 0.5f, my - h * 0.5f, s, h, 14.0f, 20.0f, 0, 8, theme::WithAlpha(p.shadow, p.shadow.a));
    ui.DrawRoundedRect(mx - s * 0.5f, my - h * 0.5f, s, h, 14.0f * (over ? z : 1.0f), theme::WithAlpha(p.surface, 0.93f));
    ui.DrawRoundedRectOutline(mx - s * 0.5f, my - h * 0.5f, s, h, 14.0f * (over ? z : 1.0f), 1.5f, kc);
    if (over) {
        DrawKindIcon(ui, kind, mx, my, 16.0f * z, kc);
    } else {
        DrawKindIcon(ui, kind, mx - s * 0.5f + 24.0f, my, 13.0f, kc);
        k_.TextMid(mx - s * 0.5f + 44.0f, my, sim::NodeKindLabel(kind), p.text_primary, type::kBase, Face::Bold);
    }
}

// ======================================================================================================
// Command palette
// ======================================================================================================

void AppCore::OpenPalette() {
    CloseMenu();
    if (modal_ != Modal::None) CloseModal();
    palette_open_ = true;
    palette_query_.clear();
    palette_sel_ = 0;
    palette_scroll_.offset.target = palette_scroll_.offset.value = 0.0f;
    k_.Focus(Id("palette_q"), "", false);
}

void AppCore::ClosePalette() {
    palette_open_ = false;
    if (k_.focus_id == Id("palette_q")) k_.Blur();
}

std::vector<const Command*> AppCore::FilterCommands(const std::string& q) const {
    std::vector<std::pair<int, const Command*>> scored;
    for (const Command& c : commands_) {
        if (c.enabled && !c.enabled()) continue;
        int s = FuzzyScore(c.label, q);
        if (s < 0) s = FuzzyScore(c.category + " " + c.label, q) - 20;
        if (s < 0 && !q.empty()) continue;
        scored.push_back({s, &c});
    }
    if (!q.empty())
        std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<const Command*> out;
    out.reserve(scored.size());
    for (auto& s : scored) out.push_back(s.second);
    return out;
}

void AppCore::DrawPalette(float dt) {
    if (!palette_open_ && palette_t_.value < 0.01f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    float a = EaseOutCubic(std::clamp(palette_t_.value, 0.0f, 1.0f));
    UiInput saved = k_.in;
    if (!palette_open_) k_.in = Kit::Blocked(saved);
    const UiInput& in = k_.in;

    ui.DrawRect(0, 0, W_, H_, theme::WithAlpha(p.scrim, p.scrim.a * a));
    const float w = std::min(640.0f, W_ - 40.0f);
    const float x = (W_ - w) * 0.5f;
    const float rows_max = 9.0f, rowh = 40.0f;

    std::vector<const Command*> res = FilterCommands(palette_query_);
    int n = static_cast<int>(res.size());
    palette_sel_ = n ? std::clamp(palette_sel_, 0, n - 1) : 0;
    float list_h = std::min(static_cast<float>(n), rows_max) * rowh + (n > 0 ? 8.0f : 64.0f);
    float h = 58.0f + list_h;
    float y = std::max(24.0f, H_ * 0.13f) + (1.0f - a) * -10.0f;

    ui.DrawShadow(x, y, w, h, 16.0f, 40.0f, 0, 18, theme::WithAlpha(p.shadow, p.shadow.a * a));
    ui.DrawRoundedRect(x, y, w, h, 16.0f, theme::WithAlpha(p.surface, std::min(1.0f, a * 1.6f)));
    ui.DrawRoundedRectOutline(x, y, w, h, 16.0f, 1.0f, theme::WithAlpha(p.border, a));
    if (a < 0.5f && !palette_open_) { k_.in = saved; return; }

    // Search field (borderless look: drawn by the Kit field on a transparent card)
    std::string before = palette_query_;
    DrawIcon(ui, Icon::Command, x + 28.0f, y + 29.0f, 17.0f, p.accent_text);
    k_.Field(Id("palette_q"), x + 48.0f, y + 10.0f, w - 96.0f, 38.0f, palette_query_, "Type a command...");
    k_.KeyHint(x + w - 40.0f, y + 29.0f, "Esc");
    if (palette_query_ != before) {
        palette_sel_ = 0;
        palette_scroll_.offset.target = 0.0f;
    }
    if (palette_open_ && k_.focus_id != Id("palette_q")) k_.Focus(Id("palette_q"), palette_query_, false);
    k_.HLine(x, y + 58.0f, w, p.border_soft);

    const Command* to_run = nullptr;
    Rect list{x, y + 58.0f, w, list_h};
    if (n == 0) {
        k_.TextCenter(x + w * 0.5f, list.y + 32.0f, "No matching commands", p.text_muted, type::kBase);
    } else {
        // keep the selection in view
        float top = palette_sel_ * rowh, bot = top + rowh;
        float off = palette_scroll_.offset.target;
        if (top < off) palette_scroll_.offset.target = top;
        else if (bot > off + list_h - 8.0f) palette_scroll_.offset.target = bot - (list_h - 8.0f);

        palette_panel_.Begin(ui, palette_scroll_, list.x, list.y, list.w, list.h, in, palette_open_ ? in.wheel : 0.0);
        float ry = list.y + 4.0f - palette_scroll_.offset.value;
        static float last_mx = -1, last_my = -1;
        bool moved = std::fabs(in.mouse_x - last_mx) > 0.5f || std::fabs(in.mouse_y - last_my) > 0.5f;
        last_mx = in.mouse_x; last_my = in.mouse_y;
        for (int i = 0; i < n; ++i) {
            const Command& c = *res[i];
            Rect row{x + 6.0f, ry, w - 12.0f, rowh - 2.0f};
            ry += rowh;
            if (row.B() < list.y || row.y > list.B()) continue;
            bool hov = row.Contains(in.mouse_x, in.mouse_y) && list.Contains(in.mouse_x, in.mouse_y);
            if (hov && moved) palette_sel_ = i;
            bool sel = palette_sel_ == i;
            float t = k_.Anim(Id("pal_sel", i), sel ? 1.0f : 0.0f, 28.0f);
            ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 10.0f, theme::Faded(p.accent_soft, t));
            if (t > 0.01f) ui.DrawRoundedRect(row.x, row.y + 9.0f, 3.0f, row.h - 18.0f, 1.5f, theme::WithAlpha(p.accent, t));
            DrawIcon(ui, c.icon, row.x + 24.0f, row.y + row.h * 0.5f, 15.0f, LerpColor(p.text_muted, p.accent_text, t));
            k_.TextMid(row.x + 46.0f, row.y + row.h * 0.5f, c.label, p.text_primary, type::kBody);
            float rx = row.R() - 12.0f;
            if (!c.shortcut.empty()) {
                float kw = k_.Measure(c.shortcut, type::kXs) + 10.0f;
                k_.KeyHint(rx - kw, row.y + row.h * 0.5f, c.shortcut);
                rx -= kw + 12.0f;
            }
            k_.TextRight(rx, row.y + row.h * 0.5f, c.category, p.text_faint, type::kXs);
            if (hov && in.clicked && palette_open_) to_run = &c;
        }
        palette_panel_.End(ui, p, palette_scroll_, n * rowh + 8.0f, dt);
        if (palette_open_ && k_.enter_pressed) to_run = res[palette_sel_];
    }
    if (palette_open_ && k_.escape_pressed) ClosePalette();
    if (palette_open_ && in.pressed && !Rect{x, y, w, h}.Contains(in.mouse_x, in.mouse_y)) ClosePalette();
    k_.in = saved;
    if (to_run) {
        std::function<void()> fn = to_run->run;
        ClosePalette();
        if (fn) fn();
    }
}

// ======================================================================================================
// Modals
// ======================================================================================================

void AppCore::OpenModal(Modal m) {
    CloseMenu();
    if (palette_open_) ClosePalette();
    modal_ = m;
    g_last_modal = m;
    if (m == Modal::Export) {
        export_path_ = (std::filesystem::path(projects_dir_) / "exports" / (project_name_.empty() ? "diagram" : project_name_)).string();
    }
    if (m == Modal::Projects) {
        ScanProjects();
        projects_sel_ = -1;
        projects_scroll_.offset.target = projects_scroll_.offset.value = 0.0f;
        save_name_ = project_path_.empty() ? (project_name_ == "Untitled" ? "" : project_name_) : project_name_;
        k_.Focus(Id("proj_name"), save_name_, true);
    }
}

void AppCore::CloseModal() {
    modal_ = Modal::None;
    if (k_.focus_id != 0) k_.Blur();
}

void AppCore::DrawModal(float dt) {
    (void)dt;
    if (modal_ == Modal::None && modal_t_.value < 0.01f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const bool live = modal_ != Modal::None;
    Modal which = live ? modal_ : g_last_modal;
    float a = EaseOutCubic(std::clamp(modal_t_.value, 0.0f, 1.0f));

    float mw = 560, mh = 520;
    const char* title = "";
    Icon icon = Icon::Info;
    switch (which) {
        case Modal::Settings: mw = 540; mh = 690; title = "Settings"; icon = Icon::Gear; break;
        case Modal::Projects: mw = 680; mh = 540; title = "Projects"; icon = Icon::Open; break;
        case Modal::Help: mw = 780; mh = 600; title = "Keyboard shortcuts"; icon = Icon::Keyboard; break;
        case Modal::Templates: mw = 760; mh = 700; title = "New project"; icon = Icon::Sparkle; break;
        case Modal::Export: mw = 540; mh = 520; title = "Export diagram"; icon = Icon::Image; break;
        case Modal::None: return;
    }
    mw = std::min(mw, W_ - 32.0f);
    mh = std::min(mh, H_ - 32.0f);
    float x = (W_ - mw) * 0.5f, y = (H_ - mh) * 0.5f + (1.0f - a) * 14.0f;

    ui.DrawRect(0, 0, W_, H_, theme::WithAlpha(p.scrim, p.scrim.a * a));
    ui.DrawShadow(x, y, mw, mh, 18.0f, 46.0f, 0, 20, theme::WithAlpha(p.shadow, p.shadow.a * a));
    ui.DrawRoundedRect(x, y, mw, mh, 18.0f, theme::WithAlpha(p.surface, std::min(1.0f, a * 1.6f)));
    ui.DrawRoundedRectOutline(x, y, mw, mh, 18.0f, 1.0f, theme::WithAlpha(p.border, a));
    if (a < 0.5f) return;

    UiInput saved = k_.in;
    if (!live) k_.in = Kit::Blocked(saved);

    DrawIcon(ui, icon, x + 32.0f, y + 31.0f, 17.0f, p.accent_text);
    k_.TextMid(x + 50.0f, y + 31.0f, title, p.text_primary, type::kMd, Face::Bold);
    if (k_.IconButton(Id("modal_close"), x + mw - 46.0f, y + 15.0f, 32.0f, Icon::Close, "Close  (Esc)")) CloseModal();
    k_.HLine(x, y + 62.0f, mw, p.border_soft);

    Rect body{x, y + 63.0f, mw, mh - 63.0f};
    ui.PushScissor(body.x, body.y, body.w, body.h);
    switch (which) {
        case Modal::Settings: DrawSettingsModal(body); break;
        case Modal::Projects: DrawProjectsModal(body); break;
        case Modal::Help: DrawHelpModal(body); break;
        case Modal::Templates: DrawTemplatesModal(body); break;
        case Modal::Export: DrawExportModal(body); break;
        case Modal::None: break;
    }
    ui.PopScissor();

    if (live) {
        if (k_.escape_pressed) CloseModal();
        else if (k_.in.pressed && !Rect{x, y, mw, mh}.Contains(k_.in.mouse_x, k_.in.mouse_y)) CloseModal();
    }
    k_.in = saved;
}

// ---- Settings -----------------------------------------------------------------------------------------

void AppCore::DrawSettingsModal(const Rect& r) {
    const auto& p = *pal_;
    float x = r.x + 32.0f, w = r.w - 64.0f, y = r.y + 22.0f;
    bool changed = false;

    k_.SectionLabel(x, y, "Appearance");
    y += 24.0f;
    k_.TextMid(x, y + 16.0f, "Theme", p.text_primary, type::kBody);
    {
        int sel = theme_.mode() == theme::Mode::Dark ? 0 : 1;
        if (k_.Segmented(Id("set_theme"), x + w - 190.0f, y, 190.0f, 32.0f, {"Dark", "Light"}, sel)) {
            theme_.SetMode(sel == 0 ? theme::Mode::Dark : theme::Mode::Light);
            changed = true;
        }
    }
    y += 44.0f;
    changed |= k_.SwitchRow(Id("set_anim"), x, y, w, "Animations", animations_, "Smooth transitions and moving message pulses");
    y += 44.0f;
    changed |= k_.SwitchRow(Id("set_shadow"), x, y, w, "Shadows", shadows_, "Soft depth under panels and menus");
    y += 54.0f;

    k_.SectionLabel(x, y, "Canvas");
    y += 24.0f;
    changed |= k_.SwitchRow(Id("set_snap"), x, y, w, "Snap to grid", snap_, "Align components while dragging");
    y += 44.0f;
    changed |= k_.SwitchRow(Id("set_mini"), x, y, w, "Minimap", minimap_, "Overview in the corner of the canvas");
    y += 44.0f;
    changed |= k_.SwitchRow(Id("set_labels"), x, y, w, "Connection labels", edge_labels_, "Show latency on each connection");
    y += 54.0f;

    changed |= k_.SwitchRow(Id("set_wheel"), x, y, w, "Mouse wheel zooms", wheel_zooms_, "Off: two-finger scroll pans, Ctrl+scroll zooms (trackpads)");
    y += 54.0f;

    k_.SectionLabel(x, y, "Simulation");
    y += 24.0f;
    k_.TextMid(x, y + 16.0f, "Default speed", p.text_primary, type::kBody);
    {
        if (k_.Segmented(Id("set_speed"), x + w - 270.0f, y, 270.0f, 32.0f, {"0.25x", "0.5x", "1x", "2x", "4x"}, speed_idx_)) {
            changed = true;
        }
    }
    y += 44.0f;
    changed |= k_.SwitchRow(Id("set_fwd"), x, y, w, "Auto-forward messages", auto_forward_, "Delivered messages continue to the next component");
    y += 54.0f;

    k_.Text(x, y, "Projects are stored in", p.text_faint, type::kXs);
    k_.TextFit(x, y + 22.0f, w, projects_dir_, p.text_muted, type::kSm, Face::Mono);
    if (changed) SaveSettings();
}

// ---- Projects -----------------------------------------------------------------------------------------

void AppCore::DrawProjectsModal(const Rect& r) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    float x = r.x + 28.0f, w = r.w - 56.0f, y = r.y + 20.0f;

    // Save row
    k_.SectionLabel(x, y, "Save current project");
    y += 24.0f;
    float bw = 96.0f;
    bool enter = false;
    {
        bool was_focus = k_.focus_id == Id("proj_name");
        k_.Field(Id("proj_name"), x, y, w - bw - 10.0f, 36.0f, save_name_, "Project name", static_cast<int>(Icon::File));
        if (was_focus && k_.enter_pressed) enter = true;
    }
    bool can_save = !save_name_.empty();
    if ((k_.Button(Id("proj_save"), x + w - bw, y, bw, 36.0f, "Save", BtnStyle::Primary, static_cast<int>(Icon::Save), can_save) || (enter && can_save))) {
        std::string name;
        for (char c : save_name_) name += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == ' ' || c == '.' || (static_cast<unsigned char>(c) >= 128)) ? c : '_';
        while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
        if (name.empty()) name = "project";
        std::string path = projects_dir_ + "/" + name + ".json";
        std::string err;
        project_name_ = name;
        if (SaveProject(path, &err)) {
            SetProjectPath(path);
            ToastMsg("Saved " + name, 1);
            CloseModal();
            return;
        }
        ToastMsg("Could not save: " + err, 3);
    }
    y += 58.0f;

    // List
    k_.SectionLabel(x, y, "Projects and scenarios");
    k_.TextRight(x + w, y + 6.0f, std::to_string(project_files_.size()) + " files", p.text_faint, type::kXs);
    y += 24.0f;
    float footer = 56.0f;
    Rect list{x - 8.0f, y, w + 16.0f, r.B() - y - footer};
    if (project_files_.empty()) {
        DrawIcon(ui, Icon::File, r.x + r.w * 0.5f, list.y + 56.0f, 28.0f, p.text_faint);
        k_.TextCenter(r.x + r.w * 0.5f, list.y + 92.0f, "Nothing saved yet", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(r.x + r.w * 0.5f, list.y + 112.0f, "Name your project above and press Save.", p.text_faint, type::kSm);
    } else {
        projects_panel_.Begin(ui, projects_scroll_, list.x, list.y, list.w, list.h, k_.in, k_.in.wheel);
        float ry = list.y - projects_scroll_.offset.value;
        const float rowh = 52.0f;
        for (size_t i = 0; i < project_files_.size(); ++i) {
            const ProjectFile& f = project_files_[i];
            Rect row{x, ry, w, rowh - 4.0f};
            ry += rowh;
            if (row.B() < list.y || row.y > list.B()) continue;
            bool hov = row.Contains(k_.in.mouse_x, k_.in.mouse_y) && list.Contains(k_.in.mouse_x, k_.in.mouse_y);
            bool sel = projects_sel_ == static_cast<int>(i);
            bool cur = f.path == project_path_;
            float t = k_.Hover(Id("proj_row", static_cast<int>(i)), hov);
            ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 11.0f, sel ? p.accent_soft : LerpColor(theme::WithAlpha(p.surface_alt, 0.0f), p.surface_hover, t));
            if (sel) ui.DrawRoundedRectOutline(row.x, row.y, row.w, row.h, 11.0f, 1.0f, theme::WithAlpha(p.accent, 0.5f));
            bool scn = f.kind == "Scenario";
            UiColor ic = scn ? p.warning : p.accent_text;
            ui.DrawRoundedRect(row.x + 10.0f, row.y + 8.0f, 32.0f, 32.0f, 9.0f, theme::WithAlpha(ic, 0.16f));
            DrawIcon(ui, scn ? Icon::Record : Icon::Layers, row.x + 26.0f, row.y + 24.0f, 15.0f, ic);
            k_.TextFit(row.x + 54.0f, row.y + 17.0f, row.w - 260.0f, f.name, p.text_primary, type::kBase, Face::Bold);
            std::string meta = f.kind;
            if (f.nodes > 0) meta += "  -  " + std::to_string(f.nodes) + " components";
            meta += "  -  " + FmtSize(f.size);
            k_.TextFit(row.x + 54.0f, row.y + 34.0f, row.w - 260.0f, meta, p.text_faint, type::kXs);
            float rx = row.R() - 14.0f;
            if (cur) { float cw = k_.Chip(rx - 60.0f, row.y + row.h * 0.5f, "OPEN", theme::WithAlpha(p.success, 0.16f), p.success, type::k2xs, Face::Bold, 7.0f, 18.0f); rx -= cw + 10.0f; }
            k_.TextRight(rx, row.y + row.h * 0.5f, RelTime(f.mtime), p.text_muted, type::kSm);
            if (hov && k_.in.pressed) {
                projects_sel_ = static_cast<int>(i);
                if (k_.in.click_count >= 2) {
                    std::string err;
                    bool ok = scn ? LoadScenarioFile(f.path, &err) : LoadProjectFile(f.path, &err);
                    if (ok) { CloseModal(); return; }
                    ToastMsg("Could not open: " + err, 3);
                }
            }
        }
        projects_panel_.End(ui, p, projects_scroll_, static_cast<float>(project_files_.size()) * rowh, 0.016f);
    }

    // Footer
    float fy = r.B() - footer + 10.0f;
    k_.HLine(r.x, r.B() - footer, r.w, p.border_soft);
    k_.TextFit(x, fy + 18.0f, w - 230.0f, projects_dir_, p.text_faint, type::kXs, Face::Mono);
    bool have = projects_sel_ >= 0 && projects_sel_ < static_cast<int>(project_files_.size());
    if (k_.Button(Id("proj_open"), x + w - 100.0f, fy, 100.0f, 34.0f, "Open", BtnStyle::Tonal, static_cast<int>(Icon::Open), have)) {
        const ProjectFile& f = project_files_[projects_sel_];
        std::string err;
        bool ok = f.kind == "Scenario" ? LoadScenarioFile(f.path, &err) : LoadProjectFile(f.path, &err);
        if (ok) CloseModal(); else ToastMsg("Could not open: " + err, 3);
    }
    if (k_.Button(Id("proj_refresh"), x + w - 100.0f - 10.0f - 100.0f, fy, 100.0f, 34.0f, "Refresh", BtnStyle::Secondary, static_cast<int>(Icon::Reset))) ScanProjects();
}

// ---- Help ---------------------------------------------------------------------------------------------

void AppCore::DrawHelpModal(const Rect& r) {
    const auto& p = *pal_;
    struct Row { const char* keys; const char* what; };
    struct Group { const char* title; std::vector<Row> rows; };
    static const std::vector<Group> groups = {
        {"General", {{"Ctrl+K", "Command palette"}, {"Ctrl+S", "Save"}, {"Ctrl+O", "Open project"}, {"Ctrl+N", "New / templates"},
                     {"Ctrl+Z", "Undo"}, {"Ctrl+Shift+Z", "Redo"}, {"Ctrl+D", "Toggle theme"}, {"Ctrl+E", "Export image"}, {"Ctrl+,", "Settings"}, {"F1", "This window"}}},
        {"Simulation", {{"Space", "Run / pause"}, {".", "Step 100 ms"}, {"R", "Reset"}, {"T", "Send test message"}, {"X", "Crash / restart"},
                        {"1 - 5", "Speed 0.25x - 4x"}}},
        {"Canvas", {{"V / H", "Select / pan tool"}, {"F", "Fit to view"}, {"Shift+F", "Zoom to selection"}, {"Ctrl+A", "Select all"},
                    {"Del", "Delete selection"}, {"Ctrl+Shift+D", "Duplicate"}, {"Ctrl+G", "Group"}, {"Ctrl+Shift+G", "Ungroup"},
                    {"F2", "Rename"}, {"Arrows", "Nudge (Shift = bigger)"}}},
        {"Panels", {{"Ctrl+B", "Components sidebar"}, {"Ctrl+I", "Inspector"}, {"Ctrl+J", "Bottom panel"}, {"Ctrl+`", "Terminal"}, {"Ctrl+= / -", "Zoom"}, {"Ctrl+0", "Reset zoom"}}},
    };
    float x = r.x + 32.0f, y0 = r.y + 20.0f;
    float colw = (r.w - 64.0f - 36.0f) * 0.5f;
    float yy[2] = {y0, y0};
    for (size_t g = 0; g < groups.size(); ++g) {
        int c = g < 2 ? 0 : 1;
        float cx = x + c * (colw + 36.0f);
        float& y = yy[c];
        k_.SectionLabel(cx, y, groups[g].title);
        y += 24.0f;
        for (const Row& row : groups[g].rows) {
            k_.TextMid(cx, y + 11.0f, row.what, p.text_primary, type::kBase);
            // right-aligned key caps (split on " + ")
            std::string keys = row.keys;
            std::vector<std::string> parts;
            size_t s = 0;
            while (true) {
                size_t f = keys.find('+', s);
                if (f == std::string::npos || f == 0 || keys.size() == 1) { parts.push_back(keys.substr(s)); break; }
                parts.push_back(keys.substr(s, f - s));
                s = f + 1;
            }
            float total = 0;
            for (auto& k : parts) total += k_.Measure(k, type::kXs) + 10.0f + 4.0f;
            float kx = cx + colw - total + 4.0f;
            for (auto& k : parts) {
                float kw = k_.KeyHint(kx, y + 11.0f, k);
                kx += kw + 4.0f;
            }
            y += 26.0f;
        }
        y += 14.0f;
    }
    float y = std::max(yy[0], yy[1]) - 2.0f;
    k_.HLine(r.x + 32.0f, y, r.w - 64.0f, p.border_soft);
    y += 14.0f;
    k_.Text(x, y, "Mouse:  scroll pans  -  Ctrl+scroll zooms  -  drag empty space to select  -  drag an edge dot to connect  -  right-click for menus", p.text_faint, type::kXs);
}

// ---- Templates ----------------------------------------------------------------------------------------

void AppCore::DrawTemplatesModal(const Rect& r) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    struct Tpl { const char* title; const char* blurb; int nodes; std::vector<std::pair<float, float>> pts; std::vector<std::pair<int, int>> links; };
    static const std::vector<Tpl> tpls = {
        {"Event pipeline", "A client feeds an API gateway, a queue and a pool of workers that write to a database.", 6,
         {{0.08f, 0.5f}, {0.28f, 0.5f}, {0.48f, 0.5f}, {0.7f, 0.25f}, {0.7f, 0.75f}, {0.92f, 0.5f}}, {{0, 1}, {1, 2}, {2, 3}, {2, 4}, {3, 5}, {4, 5}}},
        {"Web stack", "Load-balanced services with a cache in front of the database.", 7,
         {{0.08f, 0.5f}, {0.27f, 0.5f}, {0.5f, 0.22f}, {0.5f, 0.78f}, {0.72f, 0.22f}, {0.72f, 0.78f}, {0.93f, 0.5f}}, {{0, 1}, {1, 2}, {1, 3}, {2, 4}, {3, 5}, {4, 6}, {5, 6}}},
        {"Microservices", "A gateway fanning out to independent services, each with its own store.", 8,
         {{0.1f, 0.5f}, {0.32f, 0.5f}, {0.58f, 0.15f}, {0.58f, 0.5f}, {0.58f, 0.85f}, {0.88f, 0.15f}, {0.88f, 0.5f}, {0.88f, 0.85f}},
         {{0, 1}, {1, 2}, {1, 3}, {1, 4}, {2, 5}, {3, 6}, {4, 7}}},
        {"Secure edge", "A DDoS botnet hits a CDN and WAF in front of a load-balanced origin.", 8,
         {{0.06f, 0.2f}, {0.06f, 0.8f}, {0.26f, 0.5f}, {0.44f, 0.5f}, {0.62f, 0.5f}, {0.82f, 0.2f}, {0.82f, 0.8f}, {0.96f, 0.5f}},
         {{0, 2}, {1, 2}, {2, 3}, {3, 4}, {4, 5}, {4, 6}, {5, 7}, {6, 7}}},
        {"Autoscaled shop", "Random shopper traffic, an autoscaling checkout service, retries and a mail queue.", 8,
         {{0.06f, 0.5f}, {0.22f, 0.5f}, {0.4f, 0.5f}, {0.58f, 0.3f}, {0.8f, 0.12f}, {0.8f, 0.5f}, {0.8f, 0.88f}, {0.96f, 0.88f}},
         {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {3, 5}, {3, 6}, {6, 7}}},
        {"Empty canvas", "Start from scratch and drag components in from the sidebar.", 0, {}, {}},
    };
    float pad = 28.0f, gap = 14.0f;
    float cw = (r.w - pad * 2.0f - gap) * 0.5f, ch = (r.h - pad * 2.0f - gap * 2.0f) / 3.0f;
    for (size_t i = 0; i < tpls.size(); ++i) {
        const Tpl& t = tpls[i];
        Rect c{r.x + pad + (cw + gap) * static_cast<float>(i % 2), r.y + pad - 8.0f + (ch + gap) * static_cast<float>(i / 2), cw, ch};
        bool hov = k_.Over(c);
        float h = k_.Hover(Id("tpl_modal", static_cast<int>(i)), hov);
        ui.DrawRoundedRect(c.x, c.y, c.w, c.h, 14.0f, LerpColor(p.surface_alt, p.surface_hover, h));
        ui.DrawRoundedRectOutline(c.x, c.y, c.w, c.h, 14.0f, 1.0f, LerpColor(p.border_soft, p.accent, h));
        // preview
        Rect pv{c.x + 14.0f, c.y + 14.0f, c.w - 28.0f, c.h - 88.0f};
        ui.DrawRoundedRect(pv.x, pv.y, pv.w, pv.h, 10.0f, p.canvas);
        if (t.pts.empty()) {
            DrawIcon(ui, Icon::Plus, pv.x + pv.w * 0.5f, pv.y + pv.h * 0.5f, 26.0f, LerpColor(p.text_faint, p.accent_text, h));
        } else {
            auto P = [&](int k) { return Vec2{pv.x + 24.0f + t.pts[k].first * (pv.w - 48.0f), pv.y + 18.0f + t.pts[k].second * (pv.h - 36.0f)}; };
            for (auto& l : t.links) {
                Vec2 a = P(l.first), b = P(l.second);
                ui.DrawLine(a.x, a.y, b.x, b.y, 1.6f, theme::WithAlpha(p.text_faint, 0.6f + 0.4f * h));
            }
            for (size_t k = 0; k < t.pts.size(); ++k) {
                Vec2 a = P(static_cast<int>(k));
                UiColor col = theme::TagColor(static_cast<int>(k) % 8);
                ui.DrawRoundedRect(a.x - 8.0f, a.y - 8.0f, 16.0f, 16.0f, 5.0f, theme::WithAlpha(col, 0.9f));
            }
        }
        k_.Text(c.x + 16.0f, c.B() - 62.0f, t.title, p.text_primary, type::kBody, Face::Bold);
        if (t.nodes) {
            std::string n = std::to_string(t.nodes) + " components";
            k_.TextRight(c.R() - 16.0f, c.B() - 52.0f, n, p.text_faint, type::kXs);
        }
        k_.TextFit(c.x + 16.0f, c.B() - 36.0f, c.w - 32.0f, t.blurb, p.text_muted, type::kSm);
        if (hov && k_.in.clicked) {
            if (i + 1 == tpls.size()) { NewProject(); }
            else { LoadTemplate(static_cast<int>(i)); ToastMsg(std::string("Loaded: ") + t.title + " (Ctrl+Z to undo)", 1); }
            CloseModal();
            return;
        }
    }
}

// ---- Export -------------------------------------------------------------------------------------------

void AppCore::DrawExportModal(const Rect& r) {
    const auto& p = *pal_;
    float x = r.x + 32.0f, w = r.w - 64.0f, y = r.y + 22.0f;
    k_.SectionLabel(x, y, "Format");
    y += 24.0f;
    static const std::vector<std::string> fmts = {"PNG", "JPG", "SVG (vector)"};
    k_.Segmented(Id("exp_fmt"), x, y, w, 34.0f, fmts, export_fmt_);
    y += 52.0f;
    if (export_fmt_ != 2) {
        k_.SectionLabel(x, y, "Resolution");
        y += 24.0f;
        static const std::vector<std::string> scales = {"1x", "2x", "3x", "4x"};
        int si = std::clamp(export_scale_ - 1, 0, 3);
        if (k_.Segmented(Id("exp_scale"), x, y, w, 34.0f, scales, si)) export_scale_ = si + 1;
        y += 52.0f;
    }
    if (export_fmt_ != 1) {
        k_.SwitchRow(Id("exp_transp"), x, y, w, "Transparent background", export_transparent_, "Leave the canvas colour out so it sits on any page");
        y += 56.0f;
    }
    k_.SectionLabel(x, y, "Save to  (extension is added for you)");
    y += 24.0f;
    k_.Field(Id("exp_path"), x, y, w, 36.0f, export_path_, "/path/to/diagram", static_cast<int>(Icon::File));
    y += 54.0f;
    k_.TextFit(x, y, w, "Components, groups, connections, TLS and latency labels are included.", p.text_faint, type::kXs);
    y += 34.0f;

    const bool ok = !export_path_.empty();
    auto do_export = [&](bool open_after) {
        (void)open_after;
        std::string path = export_path_;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
        std::string err;
        if (ExportDiagram(path, export_fmt_, export_scale_, export_transparent_, &err)) {
            ToastMsg(std::string("Exported ") + std::filesystem::path(path).filename().string() + (export_fmt_ == 2 ? ".svg" : export_fmt_ == 1 ? ".jpg" : ".png"), 1);
            CloseModal();
        } else {
            ToastMsg(err, 3);
        }
    };
    float bw = (w - 10.0f) * 0.5f;
    if (k_.Button(Id("exp_cancel"), x, y, bw, 38.0f, "Cancel", BtnStyle::Secondary)) CloseModal();
    if (k_.Button(Id("exp_go"), x + bw + 10.0f, y, bw, 38.0f, "Export", BtnStyle::Primary, static_cast<int>(Icon::Image), ok)) do_export(false);
}

}  // namespace homeorhesis
