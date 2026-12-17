// home.cpp - the start page: continue where you left off, open another project or start something new.

#include <algorithm>
#include <cmath>
#include <ctime>

#include "app/app.h"

namespace homeorhesis {

namespace {
std::string Ago(long long mtime) {
    long long d = static_cast<long long>(std::time(nullptr)) - mtime;
    if (d < 60) return "just now";
    if (d < 3600) return std::to_string(d / 60) + " min ago";
    if (d < 86400) return std::to_string(d / 3600) + " h ago";
    if (d < 86400 * 30) return std::to_string(d / 86400) + " d ago";
    return std::to_string(d / (86400 * 30)) + " mo ago";
}
struct Tpl { const char* title; const char* blurb; };
const Tpl kTpls[] = {
    {"Event pipeline", "Gateway, queue, workers, database"},
    {"Web stack", "Load balancer, services, cache"},
    {"Microservices", "Gateway fan-out, per-service stores"},
    {"Secure edge", "CDN + WAF vs. a DDoS botnet"},
    {"Autoscaled shop", "Random traffic, autoscaling, retries"},
};
}  // namespace

void AppCore::AddRecent(const std::string& path) { (void)path; }

void AppCore::OpenHome() {
    ScanProjects();
    home_open_ = true;
    home_scroll_.offset.target = home_scroll_.offset.value = 0.0f;
    k_.Blur();
    code_focus_ = false;
}

void AppCore::CloseHome() { home_open_ = false; }

void AppCore::DrawHome(float dt) {
    home_t_.target = home_open_ ? 1.0f : 0.0f;
    home_t_.Update(dt);
    if (!home_open_ && home_t_.value < 0.01f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float a = EaseOutCubic(std::clamp(home_t_.value, 0.0f, 1.0f));
    const bool live = home_open_ && modal_ == Modal::None && !palette_open_;
    UiInput saved = k_.in;
    if (!live) k_.in = Kit::Blocked(saved);

    ui.DrawRect(0, 0, W_, H_, theme::WithAlpha(p.bg, std::min(1.0f, a * 1.5f)));
    if (a < 0.4f) { k_.in = saved; return; }
    ui.DrawGradientRect(0, 0, W_, 320.0f, theme::Faded(p.accent, 0.10f * a), theme::Faded(p.accent, 0.0f));

    const float cw = std::min(1040.0f, W_ - 48.0f);
    const float x0 = (W_ - cw) * 0.5f;
    Rect view{0, 0, W_, H_};
    home_panel_.Begin(ui, home_scroll_, view.x, view.y, view.w, view.h, k_.in, k_.in.wheel);
    float y = 44.0f - home_scroll_.offset.value;
    const float ytop = y;

    // ---- header ------------------------------------------------------------------------------------
    {
        float s = 46.0f;
        ui.DrawRoundedRect(x0, y, s, s, 13.0f, p.accent);
        ui.DrawGradientRect(x0 + 4.0f, y + 2.0f, s - 8.0f, s * 0.4f, UiColor{1, 1, 1, 0.18f}, UiColor{1, 1, 1, 0});
        float gx = x0 + s * 0.5f, gy = y + s * 0.5f;
        UiColor w{1, 1, 1, 0.95f};
        ui.DrawLine(gx - 9.0f, gy + 6.0f, gx, gy - 8.0f, 2.2f, w);
        ui.DrawLine(gx + 9.0f, gy + 6.0f, gx, gy - 8.0f, 2.2f, w);
        ui.DrawLine(gx - 9.0f, gy + 6.0f, gx + 9.0f, gy + 6.0f, 2.2f, w);
        ui.DrawCircle(gx, gy - 8.0f, 3.6f, w);
        ui.DrawCircle(gx - 9.0f, gy + 6.0f, 3.6f, w);
        ui.DrawCircle(gx + 9.0f, gy + 6.0f, 3.6f, w);
        k_.Text(x0 + s + 14.0f, y + 2.0f, "Homeorhesis", p.text_primary, type::kXl - 4.0f, Face::Bold);
        k_.Text(x0 + s + 15.0f, y + 29.0f, "Design, stress-test and break distributed systems", p.text_muted, type::kSm);
        float rx = x0 + cw;
        rx -= 40.0f;
        if (k_.IconButton(Id("home_settings"), rx, y + 5.0f, 36.0f, Icon::Gear, "Settings")) OpenModal(Modal::Settings);
        rx -= 40.0f;
        if (k_.IconButton(Id("home_theme"), rx, y + 5.0f, 36.0f, theme_.mode() == theme::Mode::Dark ? Icon::Sun : Icon::Moon, "Toggle theme")) theme_.Toggle();
        rx -= 40.0f;
        if (k_.IconButton(Id("home_help"), rx, y + 5.0f, 36.0f, Icon::Help, "Keyboard shortcuts")) OpenModal(Modal::Help);
        if (project_path_.size() || !m_.nodes.empty()) {
            rx -= 150.0f;
            if (k_.Button(Id("home_back"), rx, y + 5.0f, 140.0f, 36.0f, "Back to canvas", BtnStyle::Secondary, static_cast<int>(Icon::ChevronLeft))) CloseHome();
        }
    }
    y += 84.0f;

    // ---- action cards ------------------------------------------------------------------------------
    {
        float gap = 14.0f;
        int n = 3;
        float w = (cw - gap * (n - 1)) / n, h = 118.0f;
        struct Act { const char* title; const char* sub; Icon icon; int kind; };
        const ProjectFile* last = nullptr;
        for (const ProjectFile& f : project_files_) if (f.kind == "Project") { last = &f; break; }
        std::string cont_sub = last ? last->name + "  -  " + Ago(last->mtime) : "No saved projects yet";
        Act acts[3] = {
            {"New blank project", "Start with an empty canvas", Icon::Plus, 0},
            {"Continue", nullptr, Icon::Play, 1},
            {"Open project...", "Browse every saved project and scenario", Icon::Open, 2},
        };
        for (int i = 0; i < 3; ++i) {
            Rect c{x0 + i * (w + gap), y, w, h};
            bool enabled = i != 1 || last != nullptr;
            bool hov = enabled && k_.Over(c) && live;
            float t = k_.Hover(Id("home_act", i), hov);
            bool primary = i == 0;
            UiColor fill = primary ? LerpColor(p.accent, p.accent_hover, t) : LerpColor(p.surface, p.surface_hover, t);
            ui.DrawShadow(c.x, c.y, c.w, c.h, 16.0f, 18.0f * (0.4f + t), 0, 8.0f, theme::WithAlpha(p.shadow, p.shadow.a * 0.7f));
            ui.DrawRoundedRect(c.x, c.y, c.w, c.h, 16.0f, fill);
            if (!primary) ui.DrawRoundedRectOutline(c.x, c.y, c.w, c.h, 16.0f, 1.0f, LerpColor(p.border_soft, p.accent, t));
            UiColor tc = primary ? p.on_accent : enabled ? p.text_primary : p.text_faint;
            UiColor sc = primary ? theme::Faded(p.on_accent, 0.8f) : p.text_muted;
            ui.DrawRoundedRect(c.x + 20.0f, c.y + 20.0f, 40.0f, 40.0f, 12.0f, primary ? UiColor{1, 1, 1, 0.2f} : p.accent_soft);
            DrawIcon(ui, acts[i].icon, c.x + 40.0f, c.y + 40.0f, 18.0f, primary ? p.on_accent : p.accent_text);
            k_.Text(c.x + 20.0f, c.y + 72.0f, acts[i].title, tc, type::kBody, Face::Bold);
            k_.TextFit(c.x + 20.0f, c.y + 100.0f, c.w - 40.0f, acts[i].sub ? std::string(acts[i].sub) : cont_sub, sc, type::kSm);
            if (hov && k_.in.clicked) {
                std::string err;
                if (i == 0) { NewProject(); CloseHome(); }
                else if (i == 1) { if (LoadProjectFile(last->path, &err)) CloseHome(); else ToastMsg("Could not open: " + err, 3); }
                else OpenModal(Modal::Projects);
            }
        }
        y += h + 34.0f;
    }

    // ---- templates ---------------------------------------------------------------------------------
    k_.SectionLabel(x0, y, "Start from a template");
    y += 26.0f;
    {
        float gap = 12.0f;
        int n = 5;
        int cols = cw > 820.0f ? 5 : 3;
        float w = (cw - gap * (cols - 1)) / cols, h = 104.0f;
        for (int i = 0; i < n; ++i) {
            int col = i % cols, row = i / cols;
            Rect c{x0 + col * (w + gap), y + row * (h + gap), w, h};
            bool hov = k_.Over(c) && live;
            float t = k_.Hover(Id("home_tpl", i), hov);
            ui.DrawRoundedRect(c.x, c.y, c.w, c.h, 14.0f, LerpColor(p.surface, p.surface_hover, t));
            ui.DrawRoundedRectOutline(c.x, c.y, c.w, c.h, 14.0f, 1.0f, LerpColor(p.border_soft, p.accent, t));
            // tiny node cluster
            for (int k = 0; k < 4; ++k) {
                float bx = c.x + 16.0f + k * 16.0f, by = c.y + 22.0f + ((k + i) % 2) * 8.0f;
                if (k > 0) ui.DrawLine(bx - 12.0f, c.y + 22.0f + (((k - 1) + i) % 2) * 8.0f, bx + 4.0f, by, 1.4f, p.text_faint);
                ui.DrawRoundedRect(bx - 2.0f, by - 5.0f, 10.0f, 10.0f, 3.0f, theme::TagColor((k + i) % 8));
            }
            k_.TextFit(c.x + 16.0f, c.y + 58.0f, c.w - 28.0f, kTpls[i].title, p.text_primary, type::kBase, Face::Bold);
            k_.TextFit(c.x + 16.0f, c.y + 80.0f, c.w - 28.0f, kTpls[i].blurb, p.text_muted, type::kXs);
            if (hov && k_.in.clicked) { LoadTemplate(i); CloseHome(); }
        }
        y += ((n + cols - 1) / cols) * (h + gap) + 22.0f;
    }

    // ---- recent ------------------------------------------------------------------------------------
    k_.SectionLabel(x0, y, "Recent work");
    k_.TextRight(x0 + cw, y + 6.0f, std::to_string(project_files_.size()) + " files in " + projects_dir_, p.text_faint, type::kXs);
    y += 26.0f;
    if (project_files_.empty()) {
        k_.Card(x0, y, cw, 110.0f, 14.0f, p.surface, p.border_soft);
        DrawIcon(ui, Icon::File, x0 + cw * 0.5f, y + 36.0f, 24.0f, p.text_faint);
        k_.TextCenter(x0 + cw * 0.5f, y + 70.0f, "Nothing saved yet - your projects will appear here.", p.text_muted, type::kBase, Face::Bold);
        y += 130.0f;
    } else {
        size_t shown = 0;
        for (size_t i = 0; i < project_files_.size() && shown < 14; ++i, ++shown) {
            const ProjectFile& f = project_files_[i];
            Rect row{x0, y, cw, 56.0f};
            bool hov = k_.Over(row) && live;
            float t = k_.Hover(Id("home_row", static_cast<int>(i)), hov);
            ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 12.0f, LerpColor(p.surface, p.surface_hover, t));
            ui.DrawRoundedRectOutline(row.x, row.y, row.w, row.h, 12.0f, 1.0f, LerpColor(p.border_soft, p.border, t));
            bool proj = f.kind == "Project";
            ui.DrawRoundedRect(row.x + 12.0f, row.y + 10.0f, 36.0f, 36.0f, 10.0f, proj ? p.accent_soft : theme::Faded(p.warning, 0.18f));
            DrawIcon(ui, proj ? Icon::Layers : Icon::Record, row.x + 30.0f, row.y + 28.0f, 16.0f, proj ? p.accent_text : p.warning);
            k_.TextMid(row.x + 62.0f, row.y + 20.0f, f.name, p.text_primary, type::kBase, Face::Bold);
            std::string sub = f.kind + (proj ? "  -  " + std::to_string(f.nodes) + " components" : "");
            k_.TextMid(row.x + 62.0f, row.y + 39.0f, sub, p.text_muted, type::kXs);
            k_.TextRight(row.R() - 18.0f, row.y + 28.0f, Ago(f.mtime), p.text_faint, type::kSm);
            if (project_path_ == f.path) k_.Chip(row.R() - 140.0f, row.y + 28.0f, "OPEN", p.accent_soft, p.accent_text, type::k2xs, Face::Bold, 7.0f, 17.0f);
            if (hov && k_.in.clicked) {
                std::string err;
                bool ok = proj ? LoadProjectFile(f.path, &err) : LoadScenarioFile(f.path, &err);
                if (ok) { if (proj) CloseHome(); else { ToastMsg("Scenario loaded", 1); CloseHome(); } }
                else ToastMsg("Could not open: " + err, 3);
            }
            y += 64.0f;
        }
        y += 8.0f;
    }

    // ---- tips --------------------------------------------------------------------------------------
    y += 16.0f;
    k_.Text(x0, y, "Tips", p.text_faint, type::kXs, Face::Bold);
    y += 22.0f;
    k_.Text(x0, y, "Ctrl+K opens the command palette   -   double-click a name to rename   -   open the Threats tab to launch a DDoS or man-in-the-middle", p.text_muted, type::kSm);
    y += 44.0f;

    home_panel_.End(ui, p, home_scroll_, (y - ytop) + 88.0f, dt);
    k_.in = saved;
}

}  // namespace homeorhesis
