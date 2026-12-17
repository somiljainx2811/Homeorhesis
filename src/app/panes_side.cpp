// panes_side.cpp - the component palette (left) and the inspector (right).

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/app.h"

namespace homeorhesis {

namespace {
constexpr float kPanelPad = 16.0f;
constexpr float kSidebarW = 256.0f;
constexpr float kInspectorW = 316.0f;

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool Contains(const std::string& hay, const std::string& needle) {
    return needle.empty() || Lower(hay).find(Lower(needle)) != std::string::npos;
}
}  // namespace

void AppCore::PanelHeader(const Rect& r, const std::string& title, Icon icon) {
    const auto& p = *pal_;
    DrawIcon(*ui_, icon, r.x + kPanelPad + 7.0f, r.y + 22.0f, 15.0f, p.text_muted);
    k_.TextMid(r.x + kPanelPad + 22.0f, r.y + 22.0f, title, p.text_primary, type::kBody, Face::Bold);
    k_.HLine(r.x, r.y + 44.0f, r.w, p.border_soft);
}

// ======================================================================================================
// Sidebar: components + templates + groups
// ======================================================================================================

namespace {
struct TemplateInfo { const char* title; const char* blurb; };
const TemplateInfo kTemplates[] = {
    {"Event pipeline", "Client, gateway, queue, workers"},
    {"Web stack", "Load-balanced services with cache + DB"},
    {"Microservices", "Gateway fan-out across services"},
    {"Secure edge", "CDN + WAF under a DDoS botnet"},
    {"Autoscaled shop", "Random traffic, autoscaling, retries"},
};
}  // namespace

void AppCore::DrawSidebar(float dt) {
    const Rect& r = L_.sidebar;
    if (r.w < 6.0f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    ui.PushScissor(r.x, r.y, r.w, r.h);
    const float ox = r.R() - kSidebarW;  // the panel slides in from the left edge
    ui.DrawRect(r.x, r.y, r.w, r.h, p.sidebar);
    ui.DrawRect(r.R() - 1.0f, r.y, 1.0f, r.h, p.border_soft);

    Rect pr{ox, r.y, kSidebarW, r.h};
    PanelHeader(pr, "Components", Icon::Layers);
    if (k_.IconButton(Id("side_hide"), ox + kSidebarW - 40.0f, r.y + 7.0f, 30.0f, Icon::ChevronLeft, "Hide panel  (Ctrl+B)")) show_sidebar_ = false;

    float y = r.y + 54.0f;
    k_.Field(Id("side_search"), ox + kPanelPad, y, kSidebarW - kPanelPad * 2.0f, 34.0f, side_search_, "Filter components...", static_cast<int>(Icon::Search));
    y += 44.0f;

    // Scrollable list
    float list_y = y, list_h = r.B() - list_y;
    Rect list{ox, list_y, kSidebarW, list_h};
    UiInput saved = k_.in;
    if (!list.Contains(saved.mouse_x, saved.mouse_y) && k_.active_id == 0) k_.in = Kit::Blocked(saved);
    side_panel_.Begin(ui, side_scroll_, list.x, list.y, list.w, list.h, k_.in, k_.in.wheel);
    float cy = list_y - side_scroll_.offset.value;
    const float cw = kSidebarW - kPanelPad * 2.0f;
    const float cx = ox + kPanelPad;

    // Dragging a component out of the palette
    if (drag_.kind == DragKind::PaletteItem && raw_in_.mouse_down) {
        if (!drag_.moved && std::hypot(raw_in_.mouse_x - drag_.sx, raw_in_.mouse_y - drag_.sy) > 6.0f) drag_.moved = true;
    }

    int shown = 0;
    k_.SectionLabel(cx, cy, "Components");
    cy += 22.0f;
    static int press_kind = -1;
    static float press_x = 0, press_y = 0;
    for (int k = 0; k < sim::kNodeKindCount; ++k) {
        sim::NodeKind kind = static_cast<sim::NodeKind>(k);
        if (!Contains(sim::NodeKindLabel(kind), side_search_) && !Contains(KindBlurb(kind), side_search_)) continue;
        ++shown;
        Rect row{cx, cy, cw, 52.0f};
        bool hov = k_.Over(row) && drag_.kind != DragKind::PaletteItem;
        float t = k_.Hover(Id("pal_card", k), hov || (drag_.kind == DragKind::PaletteItem && pal_drag_kind_ == k));
        UiColor kc = KindColor(kind);
        ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 12.0f, LerpColor(p.surface, p.surface_hover, t));
        ui.DrawRoundedRectOutline(row.x, row.y, row.w, row.h, 12.0f, 1.0f, LerpColor(p.border_soft, theme::WithAlpha(kc, 0.8f), t));
        ui.DrawRoundedRect(row.x + 9.0f, row.y + 9.0f, 34.0f, 34.0f, 10.0f, theme::WithAlpha(kc, 0.17f));
        DrawKindIcon(ui, kind, row.x + 26.0f, row.y + 26.0f, 14.5f, kc);
        k_.TextMid(row.x + 54.0f, row.y + 19.0f, sim::NodeKindLabel(kind), p.text_primary, type::kBase, Face::Bold);
        k_.TextMid(row.x + 54.0f, row.y + 35.0f, KindBlurb(kind), p.text_muted, type::kXs);
        // grip dots that become a plus on hover
        float gx = row.R() - 20.0f, gy = row.y + 26.0f;
        if (t > 0.05f) DrawIcon(ui, Icon::Plus, gx, gy, 14.0f, theme::WithAlpha(p.accent_text, t));
        for (int d = 0; d < 3; ++d) ui.DrawCircle(gx - 1.0f, gy - 6.0f + d * 6.0f, 1.1f, theme::WithAlpha(p.text_faint, 1.0f - t));
        k_.Tooltip(Id("pal_card", k), hov, "Click to add  -  drag onto the canvas", row.x, row.y, row.w, row.h);

        if (hov && k_.in.pressed && drag_.kind == DragKind::None && k_.active_id == 0) {
            drag_ = Drag();
            drag_.kind = DragKind::PaletteItem;
            drag_.id = k;
            drag_.sx = raw_in_.mouse_x;
            drag_.sy = raw_in_.mouse_y;
            pal_drag_kind_ = k;
            press_kind = k;
            press_x = raw_in_.mouse_x;
            press_y = raw_in_.mouse_y;
        }
        if (hov && k_.in.clicked && press_kind == k && std::hypot(raw_in_.mouse_x - press_x, raw_in_.mouse_y - press_y) < 6.0f) {
            Vec2 c = ToWorld(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f);
            float off = static_cast<float>(m_.nodes.size() % 6) * kGridWorld;
            AddNodeAt(kind, c.x + off - 60.0f, c.y + off - 60.0f);
            press_kind = -1;
        }
        cy += 58.0f;
    }
    if (shown == 0) {
        k_.TextMid(cx, cy + 10.0f, "No matching components", p.text_faint, type::kSm);
        cy += 30.0f;
    }

    // Templates
    cy += 10.0f;
    k_.SectionLabel(cx, cy, "Templates");
    cy += 22.0f;
    for (int i = 0; i < 5; ++i) {
        if (!Contains(kTemplates[i].title, side_search_) && !Contains(kTemplates[i].blurb, side_search_) && !side_search_.empty()) continue;
        Rect row{cx, cy, cw, 46.0f};
        bool hov = k_.Over(row);
        float t = k_.Hover(Id("tpl_card", i), hov);
        ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 12.0f, LerpColor(theme::WithAlpha(p.surface, 0.0f), p.surface_hover, t));
        ui.DrawRoundedRectOutline(row.x, row.y, row.w, row.h, 12.0f, 1.0f, LerpColor(p.border_soft, p.border, t));
        DrawIcon(ui, Icon::Sparkle, row.x + 22.0f, row.y + 23.0f, 15.0f, p.accent_text);
        k_.TextMid(row.x + 42.0f, row.y + 16.0f, kTemplates[i].title, p.text_primary, type::kBase, Face::Bold);
        k_.TextFit(row.x + 42.0f, row.y + 32.0f, row.w - 52.0f, kTemplates[i].blurb, p.text_muted, type::kXs);
        if (hov && k_.in.clicked) { LoadTemplate(i); ToastMsg(std::string("Loaded template: ") + kTemplates[i].title + " (Ctrl+Z to undo)", 1); }
        cy += 52.0f;
    }

    // Groups
    if (!m_.groups.empty()) {
        cy += 10.0f;
        k_.SectionLabel(cx, cy, "Groups");
        cy += 22.0f;
        for (const NodeGroup& g : m_.groups) {
            Rect row{cx, cy, cw, 36.0f};
            bool hov = k_.Over(row);
            bool sel = sel_group_ == g.id;
            float t = k_.Hover(Id("grp_row", g.id), hov);
            UiColor c = theme::TagColor(g.id + 3);
            ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 10.0f, sel ? p.accent_soft : LerpColor(theme::WithAlpha(p.surface, 0.0f), p.surface_hover, t));
            ui.DrawRoundedRect(row.x + 10.0f, row.y + 12.0f, 12.0f, 12.0f, 4.0f, c);
            k_.TextFit(row.x + 30.0f, row.y + 18.0f, row.w - 70.0f, g.label, p.text_primary, type::kBase);
            k_.TextRight(row.R() - 10.0f, row.y + 18.0f, std::to_string(g.member_ids.size()), p.text_faint, type::kSm);
            if (hov && k_.in.clicked) {
                sel_.clear(); sel_edge_a_ = sel_edge_b_ = -1; sel_group_ = g.id;
                if (!g.member_ids.empty()) {
                    // Frame the group
                    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
                    for (int id : g.member_ids) if (const GraphNode* n = m_.FindNode(id)) { minx = std::min(minx, n->x); maxx = std::max(maxx, n->x); miny = std::min(miny, n->y); maxy = std::max(maxy, n->y); }
                    pan_x_.target = -((minx + maxx) * 0.5f) * zoom_.target;
                    pan_y_.target = -((miny + maxy) * 0.5f) * zoom_.target;
                }
            }
            cy += 40.0f;
        }
    }
    cy += 14.0f;
    k_.Card(cx, cy, cw, 66.0f, 12.0f, theme::Faded(p.accent_soft, 0.5f), theme::WithAlpha(p.accent, 0.25f));
    DrawIcon(ui, Icon::Bolt, cx + 18.0f, cy + 20.0f, 14.0f, p.accent_text);
    k_.TextMid(cx + 34.0f, cy + 20.0f, "Tip", p.accent_text, type::kSm, Face::Bold);
    k_.Text(cx + 14.0f, cy + 33.0f, "Drag from a component's edge dots", p.text_muted, type::kXs);
    k_.Text(cx + 14.0f, cy + 47.0f, "to connect it to another one.", p.text_muted, type::kXs);
    cy += 66.0f + 18.0f;

    side_panel_.End(ui, p, side_scroll_, cy - (list_y - side_scroll_.offset.value), dt);
    k_.in = saved;
    ui.PopScissor();
}

// ======================================================================================================
// Inspector
// ======================================================================================================

namespace {
// Section heading inside the inspector; returns the new y.
float Section(Kit& k, float x, float y, float w, const char* title) {
    (void)w;
    k.SectionLabel(x, y, title);
    return y + 22.0f;
}
}  // namespace

void AppCore::DrawInspector(float dt) {
    const Rect& r = L_.inspector;
    if (r.w < 6.0f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    ui.PushScissor(r.x, r.y, r.w, r.h);
    const float ox = r.x;  // slides in from the right: keep the left edge pinned to the panel's left edge
    const float px = r.x + (r.w - kInspectorW);  // when animating, content is shifted right
    (void)ox;
    ui.DrawRect(r.x, r.y, r.w, r.h, p.sidebar);
    ui.DrawRect(r.x, r.y, 1.0f, r.h, p.border_soft);

    Rect pr{px, r.y, kInspectorW, r.h};
    std::string title = "Inspector";
    Icon icon = Icon::Info;
    if (sel_.size() == 1) title = "Component";
    else if (sel_.size() > 1) title = "Selection";
    else if (sel_edge_a_ >= 0) { title = "Connection"; icon = Icon::Link; }
    else if (sel_group_ >= 0) { title = "Group"; icon = Icon::Layers; }
    else { title = "Overview"; icon = Icon::Activity; }
    PanelHeader(pr, title, icon);
    if (k_.IconButton(Id("insp_hide"), px + kInspectorW - 40.0f, r.y + 7.0f, 30.0f, Icon::ChevronRight, "Hide panel  (Ctrl+I)")) show_inspector_ = false;

    Rect list{px, r.y + 45.0f, kInspectorW, r.h - 45.0f};
    UiInput saved = k_.in;
    if (!list.Contains(saved.mouse_x, saved.mouse_y) && k_.active_id == 0) k_.in = Kit::Blocked(saved);
    insp_panel_.Begin(ui, insp_scroll_, list.x, list.y, list.w, list.h, k_.in, k_.in.wheel);
    float y = list.y + 16.0f - insp_scroll_.offset.value;
    const float top = y;
    const float x = px + kPanelPad;
    const float w = kInspectorW - kPanelPad * 2.0f;

    if (sel_.size() == 1 && m_.FindNode(sel_[0])) InspectNode(x, y, w, sel_[0]);
    else if (sel_.size() > 1) InspectMulti(x, y, w);
    else if (sel_edge_a_ >= 0 && m_.HasEdge(sel_edge_a_, sel_edge_b_)) InspectEdge(x, y, w);
    else if (sel_group_ >= 0 && m_.FindGroup(sel_group_)) InspectGroup(x, y, w);
    else InspectOverview(x, y, w);

    y += 24.0f;
    insp_panel_.End(ui, p, insp_scroll_, y - top + 16.0f, dt);
    k_.in = saved;
    ui.PopScissor();
}

// ---- helpers ----------------------------------------------------------------------------------------------

namespace {
void StatTile(Kit& k, const theme::Palette& p, float x, float y, float w, float h, const std::string& label,
              const std::string& value, UiColor accent) {
    k.Card(x, y, w, h, 10.0f, p.surface, p.border_soft);
    k.Text(x + 12.0f, y + 9.0f, label, p.text_faint, type::kXs);
    k.Text(x + 12.0f, y + 25.0f, value, accent, type::kLg - 4.0f, Face::Bold);
}
}  // namespace

void AppCore::InspectNode(float x, float& y, float w, int id) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    GraphNode* n = m_.FindNode(id);
    if (!n) return;
    sim::SimNodeConfig& cfg = m_.sim_nodes[id];
    UiColor kc = KindColor(cfg.kind);

    // Header card
    k_.Card(x, y, w, 84.0f, 14.0f, p.surface, p.border_soft);
    ui.DrawRoundedRect(x + 12.0f, y + 12.0f, 44.0f, 44.0f, 12.0f, theme::WithAlpha(kc, 0.18f));
    DrawKindIcon(ui, cfg.kind, x + 34.0f, y + 34.0f, 18.0f, kc);
    {
        int fid = Id("insp_name");
        bool was = k_.focus_id == fid;
        std::string before = n->label;
        if (!was && k_.Over(x + 66.0f, y + 10.0f, w - 78.0f, 30.0f) && k_.in.pressed) { undo_.push_back(m_); if (undo_.size() > 100) undo_.erase(undo_.begin()); redo_.clear(); }
        if (k_.Field(fid, x + 66.0f, y + 10.0f, w - 78.0f, 30.0f, n->label, "Name")) MarkDirty();
        if (k_.enter_pressed && k_.focus_id == fid) k_.Blur();
    }
    float cxp = x + 66.0f;
    cxp += k_.Chip(cxp, y + 56.0f, sim::NodeKindLabel(cfg.kind), theme::WithAlpha(kc, 0.18f), kc, type::kXs, Face::Bold, 8.0f, 20.0f) + 6.0f;
    {
        UiColor sc = cfg.status == sim::NodeStatus::Running ? p.success : cfg.status == sim::NodeStatus::Crashed ? p.danger : p.text_muted;
        std::string st = sim::NodeStatusLabel(cfg.status);
        ui.DrawCircle(cxp + 4.0f, y + 56.0f, 3.2f, sc);
        k_.TextMid(cxp + 12.0f, y + 56.0f, st, sc, type::kXs, Face::Bold);
    }
    y += 98.0f;

    // Actions
    {
        bool up = cfg.status == sim::NodeStatus::Running;
        float bw = (w - 8.0f) * 0.5f;
        if (k_.Button(Id("insp_send"), x, y, bw, 34.0f, "Send message", BtnStyle::Tonal, static_cast<int>(Icon::Send), true, "Send a test message to everything downstream  (T)")) SendTestMessage(id);
        if (k_.Button(Id("insp_crash"), x + bw + 8.0f, y, bw, 34.0f, up ? "Crash" : "Restart", up ? BtnStyle::Danger : BtnStyle::Success, static_cast<int>(Icon::Power), true, up ? "Simulate a failure  (X)" : "Bring it back up  (X)")) ToggleCrash(id);
        y += 42.0f;
        if (k_.Button(Id("insp_dup"), x, y, bw, 30.0f, "Duplicate", BtnStyle::Secondary, static_cast<int>(Icon::Copy))) DuplicateSelection();
        if (k_.Button(Id("insp_del"), x + bw + 8.0f, y, bw, 30.0f, "Delete", BtnStyle::Secondary, static_cast<int>(Icon::Trash))) DeleteSelection();
        y += 42.0f;
    }

    // ---- helpers local to the inspector ------------------------------------------------------------
    auto Row = [&](const char* id_tag, const char* label, const std::string& value, float& v, float lo, float hi, float step, UiColor col,
                   const char* hint = nullptr) {
        k_.TextMid(x, y + 8.0f, label, p.text_primary, type::kBase);
        k_.TextRight(x + w, y + 8.0f, value, p.text_muted, type::kBase, Face::Bold);
        int sid = Id(id_tag, id);
        bool ch = k_.Slider(sid, x, y + 20.0f, w, v, lo, hi, step, col);
        if (k_.active_id == sid && k_.in.pressed) { undo_.push_back(m_); redo_.clear(); }
        if (ch) MarkDirty();
        y += 46.0f;
        if (hint) { k_.Text(x, y - 6.0f, hint, p.text_faint, type::kXs); y += 12.0f; }
        return ch;
    };
    auto Num = [](const char* fmt, double v) { char b[48]; std::snprintf(b, sizeof(b), fmt, v); return std::string(b); };
    auto ISeg = [&](const char* tag, float width, const std::vector<std::string>& labels, int& sel) {
        bool ch = k_.Segmented(Id(tag, id), x, y, width, 30.0f, labels, sel, type::kXs);
        if (ch) { MarkDirty(); }
        y += 40.0f;
        return ch;
    };
    auto Toggle = [&](const char* tag, const char* label, const char* sub, bool& v) {
        bool before = v;
        if (k_.SwitchRow(Id(tag, id), x, y, w, label, v, sub)) { if (v != before) { MarkDirty(); } }
        y += 40.0f;
    };
    const bool attacker = cfg.kind == sim::NodeKind::Attacker;
    const bool client = cfg.kind == sim::NodeKind::Client;
    bool has_out = false;
    for (const GraphEdge& e : m_.edges) has_out |= e.from_id == id;

    // ---- Attacker ------------------------------------------------------------------------------------
    if (attacker) {
        y = Section(k_, x, y, w, "Attack");
        int at = static_cast<int>(cfg.attack);
        if (ISeg("insp_attack", w, {"DDoS", "Slowloris", "SQLi", "Brute"}, at)) {
            cfg.attack = static_cast<sim::AttackType>(at);
            cfg.attack_rate = at == 0 ? 60.0f : at == 1 ? 4.0f : at == 2 ? 3.0f : 25.0f;
        }
        static const char* blurbs[] = {"Floods the target with junk requests until it can't serve real users.",
                                       "Holds connections open and starves the target of capacity with very little traffic.",
                                       "Sends malicious queries; databases and services behind no WAF may be breached.",
                                       "Guesses credentials at high speed; gateways without rate limiting fall."};
        k_.Text(x, y - 6.0f, blurbs[at], p.text_faint, type::kXs);
        y += 14.0f;
        Row("insp_arate", "Intensity", Num("%.0f msg/s", cfg.attack_rate), cfg.attack_rate, 1.0f, 300.0f, 1.0f, p.danger);
        bool on = cfg.attack_active;
        if (k_.Button(Id("insp_launch", id), x, y, w, 36.0f, on ? "Stop attack" : "Launch attack", on ? BtnStyle::Secondary : BtnStyle::Danger, static_cast<int>(on ? Icon::Power : Icon::Skull)))
            LaunchAttackFrom(id);
        y += 46.0f;
        k_.Text(x, y - 4.0f, "Connect it to what you want to attack,", p.text_faint, type::kXs);
        k_.Text(x, y + 10.0f, "then put a Firewall or CDN in between to defend.", p.text_faint, type::kXs);
        y += 34.0f;
    }

    // ---- Behaviour -----------------------------------------------------------------------------------
    if (!attacker) {
        y = Section(k_, x, y, w, "Behavior");
        Row("insp_lat", "Processing latency", Num("%.0f ms", cfg.latency_ms), cfg.latency_ms, 0.0f, 500.0f, 5.0f, kc);
        y += 4.0f;
    }

    // ---- Requests (traffic generator) ----------------------------------------------------------------
    if (has_out && !attacker) {
        y = Section(k_, x, y, w, "Requests");
        int mode = static_cast<int>(cfg.traffic_mode);
        if (ISeg("insp_tmode", w, {"Manual", "Interval", "Random", "Burst"}, mode)) {
            cfg.traffic_mode = static_cast<sim::TrafficMode>(mode);
            cfg.traffic_next_ms = -1.0;
        }
        switch (cfg.traffic_mode) {
            case sim::TrafficMode::Off:
                k_.Text(x, y - 6.0f, "Sends only when you press Send (T).", p.text_faint, type::kXs);
                y += 12.0f;
                break;
            case sim::TrafficMode::Interval:
                Row("insp_tint", "Every", Num("%.2f s", cfg.traffic_interval_s), cfg.traffic_interval_s, 0.1f, 10.0f, 0.1f, p.warning);
                break;
            case sim::TrafficMode::Random:
                Row("insp_tmin", "Shortest gap", Num("%.2f s", cfg.traffic_min_s), cfg.traffic_min_s, 0.1f, 10.0f, 0.1f, p.warning);
                Row("insp_tmax", "Longest gap", Num("%.2f s", cfg.traffic_max_s), cfg.traffic_max_s, 0.1f, 10.0f, 0.1f, p.warning);
                break;
            case sim::TrafficMode::Burst: {
                float bs = static_cast<float>(cfg.burst_size);
                if (Row("insp_tburst", "Requests per burst", Num("%.0f", bs), bs, 2.0f, 100.0f, 1.0f, p.warning)) cfg.burst_size = static_cast<int>(bs);
                Row("insp_tint", "Burst every", Num("%.1f s", cfg.traffic_interval_s), cfg.traffic_interval_s, 0.5f, 20.0f, 0.5f, p.warning);
                break;
            }
        }
        if (cfg.traffic_mode != sim::TrafficMode::Off) {
            float lim = static_cast<float>(cfg.traffic_limit);
            if (Row("insp_tlimit", "Stop after", cfg.traffic_limit ? Num("%.0f requests", lim) : std::string("never"), lim, 0.0f, 500.0f, 5.0f, p.warning)) {
                cfg.traffic_limit = static_cast<int>(lim);
            }
            if (cfg.traffic_limit > 0) {
                k_.Text(x, y - 6.0f, std::to_string(cfg.traffic_sent) + " / " + std::to_string(cfg.traffic_limit) + " sent", p.text_faint, type::kXs);
                y += 12.0f;
            }
        }
        y += 4.0f;
    }

    // ---- Capacity & scaling --------------------------------------------------------------------------
    if (!client && !attacker) {
        y = Section(k_, x, y, w, "Capacity and scaling");
        float cap = cfg.capacity_rps;
        Row("insp_cap", "Capacity per instance", cap > 0 ? Num("%.0f req/s", cap) : std::string("unlimited"), cfg.capacity_rps, 0.0f, 300.0f, 5.0f, p.info);
        if (cfg.capacity_rps > 0.0f) {
            float inst = static_cast<float>(cfg.instances);
            if (Row("insp_inst", cfg.autoscale ? "Minimum instances" : "Instances", Num("%.0f", inst), inst, 1.0f, 10.0f, 1.0f, p.info)) cfg.instances = static_cast<int>(inst);
            Toggle("insp_auto", "Autoscale", "Add instances when busy, remove when idle", cfg.autoscale);
            if (cfg.autoscale) {
                float mx = static_cast<float>(cfg.max_instances);
                if (Row("insp_maxinst", "Maximum instances", Num("%.0f", mx), mx, 1.0f, 12.0f, 1.0f, p.info)) cfg.max_instances = std::max(static_cast<int>(mx), cfg.instances);
            }
            float ql = static_cast<float>(cfg.queue_limit);
            if (Row("insp_queue", "Queue length", Num("%.0f", ql), ql, 5.0f, 300.0f, 5.0f, p.info)) cfg.queue_limit = static_cast<int>(ql);
            float util = cfg.Utilization(engine_.NowMs());
            k_.Card(x, y, w, 40.0f, 10.0f, p.surface_alt, p.border_soft);
            UiColor uc = util < 0.6f ? p.success : util < 0.9f ? p.warning : p.danger;
            k_.TextMid(x + 12.0f, y + 14.0f, Num("Load %.0f%%", util * 100.0), uc, type::kSm, Face::Bold);
            k_.TextRight(x + w - 12.0f, y + 14.0f, std::to_string(cfg.Instances()) + " instance" + (cfg.Instances() == 1 ? "" : "s") + "  -  queue " + Num("%.0f", cfg.backlog), p.text_muted, type::kSm);
            ui.DrawRoundedRect(x + 12.0f, y + 28.0f, w - 24.0f, 4.0f, 2.0f, p.surface);
            ui.DrawRoundedRect(x + 12.0f, y + 28.0f, std::max(2.0f, (w - 24.0f) * std::min(1.0f, util)), 4.0f, 2.0f, uc);
            y += 52.0f;
        } else {
            y += 4.0f;
        }
    }

    // ---- Routing -------------------------------------------------------------------------------------
    int out_n = 0;
    for (const GraphEdge& e : m_.edges) out_n += e.from_id == id;
    if (out_n > 1 && !attacker) {
        y = Section(k_, x, y, w, "Routing to downstream");
        int a = static_cast<int>(cfg.lb);
        if (ISeg("insp_lb", w, {"All", "Round", "Random", "Least", "Sticky"}, a)) cfg.lb = static_cast<sim::LbAlgo>(a);
        k_.Text(x, y - 6.0f, sim::LbAlgoLabel(cfg.lb), p.text_muted, type::kXs, Face::Bold);
        static const char* lbd[] = {"every message goes to every connection", "take turns", "pick one at random", "send to the least busy", "same origin always to the same one"};
        k_.Text(x + k_.Measure(sim::LbAlgoLabel(cfg.lb), type::kXs, Face::Bold) + 6.0f, y - 6.0f, std::string("- ") + lbd[a], p.text_faint, type::kXs);
        y += 16.0f;
    }

    // ---- Security / caching --------------------------------------------------------------------------
    if (cfg.kind == sim::NodeKind::Firewall || cfg.kind == sim::NodeKind::CDN) {
        y = Section(k_, x, y, w, cfg.kind == sim::NodeKind::Firewall ? "Firewall rules" : "Edge protection");
        Row("insp_block", "Attack traffic stopped", Num("%.0f%%", cfg.block_pct), cfg.block_pct, 0.0f, 100.0f, 1.0f, p.warning);
    }
    if (cfg.kind == sim::NodeKind::Cache || cfg.kind == sim::NodeKind::CDN) {
        y = Section(k_, x, y, w, "Caching");
        Row("insp_hit", "Cache hit ratio", Num("%.0f%%", cfg.cache_hit_pct), cfg.cache_hit_pct, 0.0f, 100.0f, 1.0f, p.success, "A hit answers the request here; a miss goes downstream.");
    }

    // ---- Resilience ----------------------------------------------------------------------------------
    if (!attacker) {
        y = Section(k_, x, y, w, "Resilience");
        float rt = static_cast<float>(cfg.retries);
        if (has_out) {
            if (Row("insp_retry", "Retries on failure", cfg.retries ? Num("%.0f (backoff)", rt) : std::string("off"), rt, 0.0f, 5.0f, 1.0f, p.accent)) cfg.retries = static_cast<int>(rt);
            Row("insp_timeout", "Timeout", cfg.timeout_ms > 0 ? Num("%.0f ms", cfg.timeout_ms) : std::string("none"), cfg.timeout_ms, 0.0f, 2000.0f, 50.0f, p.accent);
            Toggle("insp_cb", "Circuit breaker", "Stop calling a failing backend for 5 s", cfg.circuit_breaker);
        }
        Row("insp_rl", "Rate limit", cfg.rate_limit_rps > 0 ? Num("%.0f req/s", cfg.rate_limit_rps) : std::string("none"), cfg.rate_limit_rps, 0.0f, 300.0f, 5.0f, p.accent);
        y += 4.0f;
    }

    // Live stats
    y = Section(k_, x, y, w, "Live stats");
    {
        NodeStats ns;
        auto it = stats_.per_node.find(id);
        if (it != stats_.per_node.end()) ns = it->second;
        float tw = (w - 16.0f) / 3.0f;
        StatTile(k_, p, x, y, tw, 52.0f, "Sent", std::to_string(ns.sent), p.info);
        StatTile(k_, p, x + tw + 8.0f, y, tw, 52.0f, "Received", std::to_string(ns.received), p.success);
        StatTile(k_, p, x + (tw + 8.0f) * 2.0f, y, tw, 52.0f, "Failed", std::to_string(ns.failed), ns.failed ? p.danger : p.text_muted);
        y += 66.0f;
    }

    // Connections
    y = Section(k_, x, y, w, "Connections");
    {
        int rows = 0;
        for (const GraphEdge& e : m_.edges) {
            if (e.from_id != id && e.to_id != id) continue;
            bool out = e.from_id == id;
            int other = out ? e.to_id : e.from_id;
            const GraphNode* on = m_.FindNode(other);
            if (!on) continue;
            Rect row{x, y, w, 32.0f};
            bool hov = k_.Over(row);
            float t = k_.Hover(Id("conn_row", e.from_id * 1000 + e.to_id), hov);
            ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 9.0f, LerpColor(theme::WithAlpha(p.surface, 0.0f), p.surface_hover, t));
            DrawIcon(ui, out ? Icon::ChevronRight : Icon::ChevronLeft, row.x + 14.0f, row.y + 16.0f, 13.0f, out ? p.accent_text : p.text_muted);
            k_.TextFit(row.x + 30.0f, row.y + 16.0f, row.w - 100.0f, on->label, p.text_primary, type::kBase);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.0f ms", m_.EdgeTotalLatencyMs(e.from_id, e.to_id));
            k_.TextRight(row.R() - 10.0f, row.y + 16.0f, buf, p.text_faint, type::kSm);
            if (hov && k_.in.clicked) { sel_.clear(); sel_edge_a_ = e.from_id; sel_edge_b_ = e.to_id; }
            y += 34.0f;
            ++rows;
        }
        if (rows == 0) {
            k_.TextMid(x, y + 10.0f, "Not connected yet - drag from an edge dot.", p.text_faint, type::kSm);
            y += 30.0f;
        }
    }
    y += 12.0f;

    // Code-based mode
    y = Section(k_, x, y, w, "Real process");
    {
        CodeNodeConfig& cc = m_.code_nodes[id];
        k_.TextMid(x, y + 14.0f, "Back this node with a program", p.text_primary, type::kBase);
        bool en = cc.enabled;
        if (k_.Switch(Id("insp_code_en"), x + w - 34.0f, y + 4.0f, en)) {
            PushUndo();
            cc.enabled = en;
            if (!en) { supervisor_.Stop(id); cfg.status = sim::NodeStatus::Running; }
            else cfg.status = sim::NodeStatus::Stopped;
        }
        y += 34.0f;
        if (cc.enabled) {
            k_.Text(x, y, "Command", p.text_faint, type::kXs);
            if (k_.Field(Id("insp_cmd", id), x, y + 14.0f, w, 32.0f, cc.command, "python3 examples/hello_worker.py")) MarkDirty();
            y += 54.0f;
            k_.Text(x, y, "Working directory", p.text_faint, type::kXs);
            if (k_.Field(Id("insp_dir", id), x, y + 14.0f, w, 32.0f, cc.dir, ".")) MarkDirty();
            y += 54.0f;
            process::ProcessState ps = supervisor_.GetState(id);
            UiColor pc = ps == process::ProcessState::Running ? p.success : (ps == process::ProcessState::NotStarted ? p.text_muted : p.danger);
            ui.DrawCircle(x + 4.0f, y + 14.0f, 3.5f, pc);
            k_.TextMid(x + 14.0f, y + 14.0f, process::ProcessStateLabel(ps), pc, type::kSm, Face::Bold);
            if (cc.port) {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "port %d", cc.port);
                k_.TextRight(x + w, y + 14.0f, buf, p.text_faint, type::kSm);
            }
            y += 30.0f;
            float bw = (w - 8.0f) * 0.5f;
            bool running = ps == process::ProcessState::Running;
            if (k_.Button(Id("insp_start", id), x, y, bw, 32.0f, running ? "Restart" : "Start", BtnStyle::Success, static_cast<int>(Icon::Play))) {
                StartCodeNode(id);
                dock_tab_ = DockTab::Console;
                show_dock_ = true;
            }
            if (k_.Button(Id("insp_stop", id), x + bw + 8.0f, y, bw, 32.0f, "Stop", BtnStyle::Secondary, static_cast<int>(Icon::Power), running)) StopCodeNode(id);
            y += 40.0f;
        } else {
            k_.Text(x, y, "Run a real local process as this component and", p.text_faint, type::kXs);
            k_.Text(x, y + 14.0f, "let the simulation follow its up / down state.", p.text_faint, type::kXs);
            y += 36.0f;
        }
    }
}

void AppCore::InspectMulti(float x, float& y, float w) {
    const auto& p = *pal_;
    k_.Card(x, y, w, 62.0f, 14.0f, p.surface, p.border_soft);
    DrawIcon(*ui_, Icon::Cursor, x + 28.0f, y + 31.0f, 20.0f, p.accent_text);
    k_.TextMid(x + 52.0f, y + 23.0f, std::to_string(sel_.size()) + " components selected", p.text_primary, type::kBody, Face::Bold);
    k_.TextMid(x + 52.0f, y + 41.0f, "Drag to move them together", p.text_faint, type::kXs);
    y += 76.0f;
    float bw = (w - 8.0f) * 0.5f;
    if (k_.Button(Id("ms_group"), x, y, bw, 34.0f, "Group", BtnStyle::Tonal, static_cast<int>(Icon::Layers))) GroupSelection();
    if (k_.Button(Id("ms_send"), x + bw + 8.0f, y, bw, 34.0f, "Send message", BtnStyle::Secondary, static_cast<int>(Icon::Send))) SendFromSelection();
    y += 42.0f;
    if (k_.Button(Id("ms_dup"), x, y, bw, 30.0f, "Duplicate", BtnStyle::Secondary, static_cast<int>(Icon::Copy))) DuplicateSelection();
    if (k_.Button(Id("ms_del"), x + bw + 8.0f, y, bw, 30.0f, "Delete", BtnStyle::Danger, static_cast<int>(Icon::Trash))) DeleteSelection();
    y += 46.0f;
    y = Section(k_, x, y, w, "Arrange");
    static const char* names[] = {"Align left", "Align center", "Align right", "Align top", "Align middle", "Align bottom", "Distribute H", "Distribute V"};
    for (int i = 0; i < 8; ++i) {
        float bx = x + (i % 2) * (bw + 8.0f);
        float by = y + (i / 2) * 36.0f;
        if (k_.Button(Id("ms_align", i), bx, by, bw, 30.0f, names[i], BtnStyle::Secondary)) AlignSelection(i);
    }
    y += 4 * 36.0f + 10.0f;
    y = Section(k_, x, y, w, "Selected");
    for (int id : sel_) {
        const GraphNode* n = m_.FindNode(id);
        if (!n) continue;
        UiColor kc = KindColor(m_.KindOf(id));
        Rect row{x, y, w, 28.0f};
        bool hov = k_.Over(row);
        float t = k_.Hover(Id("ms_row", id), hov);
        ui_->DrawRoundedRect(row.x, row.y, row.w, row.h, 8.0f, LerpColor(theme::WithAlpha(p.surface, 0.0f), p.surface_hover, t));
        ui_->DrawRoundedRect(row.x + 8.0f, row.y + 9.0f, 10.0f, 10.0f, 3.0f, kc);
        k_.TextFit(row.x + 26.0f, row.y + 14.0f, row.w - 36.0f, n->label, p.text_primary, type::kBase);
        if (hov && k_.in.clicked) SelectNode(id, false);
        y += 30.0f;
    }
}

void AppCore::InspectEdge(float x, float& y, float w) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    int a = sel_edge_a_, b = sel_edge_b_;
    const GraphNode* na = m_.FindNode(a);
    const GraphNode* nb = m_.FindNode(b);
    if (!na || !nb) return;
    SimEdgeConfig& cfg = m_.sim_edges[EdgeKey(a, b)];
    k_.Card(x, y, w, 94.0f, 14.0f, p.surface, p.border_soft);
    auto endpoint = [&](const GraphNode* n, float ex, float ey, float ew, const char* role, int nid) {
        UiColor kc = KindColor(m_.KindOf(n->id));
        ui.DrawRoundedRect(ex, ey, 30.0f, 30.0f, 9.0f, theme::WithAlpha(kc, 0.18f));
        DrawKindIcon(ui, m_.KindOf(n->id), ex + 15.0f, ey + 15.0f, 12.0f, kc);
        k_.Text(ex + 38.0f, ey - 1.0f, role, p.text_faint, type::kXs);
        k_.TextFit(ex + 38.0f, ey + 20.0f, ew - 40.0f, n->label, p.text_primary, type::kBase, Face::Bold);
        (void)nid;
    };
    endpoint(na, x + 14.0f, y + 14.0f, w - 28.0f, "FROM", a);
    DrawIcon(ui, Icon::ChevronDown, x + 29.0f, y + 55.0f, 12.0f, p.text_faint);
    endpoint(nb, x + 14.0f, y + 56.0f, w - 28.0f, "TO", b);
    y += 108.0f;

    float bw = (w - 8.0f) * 0.5f;
    if (k_.Button(Id("ei_probe"), x, y, bw, 34.0f, "Send probe", BtnStyle::Tonal, static_cast<int>(Icon::Send))) {
        SendHop(a, b, "probe", sim::MsgMeta(), true);
        SetRunning(true);
    }
    if (k_.Button(Id("ei_del"), x + bw + 8.0f, y, bw, 34.0f, "Delete", BtnStyle::Danger, static_cast<int>(Icon::Trash))) { DeleteSelection(); return; }
    y += 50.0f;

    y = Section(k_, x, y, w, "Network");
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.0f ms", cfg.latency_ms);
        k_.TextMid(x, y + 8.0f, "Link latency", p.text_primary, type::kBase);
        k_.TextRight(x + w, y + 8.0f, buf, p.text_muted, type::kBase, Face::Bold);
        if (k_.Slider(Id("ei_lat"), x, y + 20.0f, w, cfg.latency_ms, 0.0f, 1000.0f, 10.0f, p.info)) MarkDirty();
        if (k_.active_id == Id("ei_lat") && k_.in.pressed) { undo_.push_back(m_); redo_.clear(); }
        y += 52.0f;
        std::snprintf(buf, sizeof(buf), "%.0f%%", cfg.packet_loss_percent);
        k_.TextMid(x, y + 8.0f, "Packet loss", p.text_primary, type::kBase);
        k_.TextRight(x + w, y + 8.0f, buf, cfg.packet_loss_percent > 0 ? p.warning : p.text_muted, type::kBase, Face::Bold);
        if (k_.Slider(Id("ei_loss"), x, y + 20.0f, w, cfg.packet_loss_percent, 0.0f, 100.0f, 1.0f, p.warning)) MarkDirty();
        if (k_.active_id == Id("ei_loss") && k_.in.pressed) { undo_.push_back(m_); redo_.clear(); }
        y += 56.0f;
    }
    k_.Card(x, y, w, 62.0f, 12.0f, p.surface_alt, p.border_soft);
    k_.Text(x + 14.0f, y + 10.0f, "End-to-end latency", p.text_faint, type::kXs);
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.0f ms", m_.EdgeTotalLatencyMs(a, b));
    k_.Text(x + 14.0f, y + 26.0f, buf, p.text_primary, type::kMd, Face::Bold);
    k_.TextRight(x + w - 14.0f, y + 40.0f, "node + link + node", p.text_faint, type::kXs);
    y += 74.0f;
}

void AppCore::InspectGroup(float x, float& y, float w) {
    const auto& p = *pal_;
    NodeGroup* g = m_.FindGroup(sel_group_);
    if (!g) return;
    UiColor c = theme::TagColor(g->id + 3);
    k_.Card(x, y, w, 62.0f, 14.0f, p.surface, p.border_soft);
    ui_->DrawRoundedRect(x + 12.0f, y + 12.0f, 38.0f, 38.0f, 11.0f, theme::WithAlpha(c, 0.2f));
    DrawIcon(*ui_, Icon::Layers, x + 31.0f, y + 31.0f, 18.0f, c);
    {
        int fid = Id("insp_gname");
        if (k_.Over(x + 60.0f, y + 16.0f, w - 72.0f, 30.0f) && k_.in.pressed && k_.focus_id != fid) { undo_.push_back(m_); redo_.clear(); }
        if (k_.Field(fid, x + 60.0f, y + 16.0f, w - 72.0f, 30.0f, g->label, "Group name")) MarkDirty();
        if (k_.enter_pressed && k_.focus_id == fid) k_.Blur();
    }
    y += 76.0f;
    float bw = (w - 8.0f) * 0.5f;
    if (k_.Button(Id("ig_ungroup"), x, y, bw, 32.0f, "Ungroup", BtnStyle::Secondary, static_cast<int>(Icon::Ungroup))) { UngroupSelection(); return; }
    if (k_.Button(Id("ig_sel"), x + bw + 8.0f, y, bw, 32.0f, "Select all", BtnStyle::Tonal, static_cast<int>(Icon::Cursor))) {
        sel_ = g->member_ids;
        sel_group_ = -1;
        return;
    }
    y += 50.0f;
    y = Section(k_, x, y, w, "Members");
    for (int id : g->member_ids) {
        const GraphNode* n = m_.FindNode(id);
        if (!n) continue;
        Rect row{x, y, w, 30.0f};
        bool hov = k_.Over(row);
        float t = k_.Hover(Id("ig_row", id), hov);
        ui_->DrawRoundedRect(row.x, row.y, row.w, row.h, 8.0f, LerpColor(theme::WithAlpha(p.surface, 0.0f), p.surface_hover, t));
        ui_->DrawRoundedRect(row.x + 8.0f, row.y + 10.0f, 10.0f, 10.0f, 3.0f, KindColor(m_.KindOf(id)));
        k_.TextFit(row.x + 26.0f, row.y + 15.0f, row.w - 36.0f, n->label, p.text_primary, type::kBase);
        if (hov && k_.in.clicked) SelectNode(id, false);
        y += 32.0f;
    }
    y += 6.0f;
    k_.Text(x, y, "Tip: drag the group's header to move it.", p.text_faint, type::kXs);
    y += 18.0f;
}

void AppCore::InspectOverview(float x, float& y, float w) {
    const auto& p = *pal_;
    // Project card
    k_.Card(x, y, w, 62.0f, 14.0f, p.surface, p.border_soft);
    DrawIcon(*ui_, Icon::File, x + 26.0f, y + 31.0f, 20.0f, p.accent_text);
    k_.TextFit(x + 50.0f, y + 24.0f, w - 64.0f, project_name_ + (dirty_ ? " *" : ""), p.text_primary, type::kBody, Face::Bold);
    k_.TextMid(x + 50.0f, y + 42.0f, dirty_ ? "Unsaved changes" : "All changes saved", dirty_ ? p.warning : p.text_faint, type::kXs);
    y += 76.0f;

    y = Section(k_, x, y, w, "Simulation");
    float tw = (w - 8.0f) * 0.5f;
    char buf[48];
    StatTile(k_, p, x, y, tw, 52.0f, "Components", std::to_string(m_.nodes.size()), p.text_primary);
    StatTile(k_, p, x + tw + 8.0f, y, tw, 52.0f, "Connections", std::to_string(m_.edges.size()), p.text_primary);
    y += 60.0f;
    StatTile(k_, p, x, y, tw, 52.0f, "Delivered", std::to_string(stats_.delivered), p.success);
    StatTile(k_, p, x + tw + 8.0f, y, tw, 52.0f, "Failed", std::to_string(stats_.failed), stats_.failed ? p.danger : p.text_muted);
    y += 60.0f;
    std::snprintf(buf, sizeof(buf), "%.0f%%", stats_.SuccessRate());
    StatTile(k_, p, x, y, tw, 52.0f, "Success rate", buf, p.text_primary);
    std::snprintf(buf, sizeof(buf), "%.0f ms", stats_.AvgLatency());
    StatTile(k_, p, x + tw + 8.0f, y, tw, 52.0f, "Avg latency", buf, p.info);
    y += 72.0f;

    y = Section(k_, x, y, w, "Behavior");
    if (k_.SwitchRow(Id("ov_forward"), x, y, w, "Auto-forward", auto_forward_, "Delivered messages continue downstream")) {}
    y += 40.0f;
    y += 8.0f;

    y = Section(k_, x, y, w, "Scenario");
    {
        size_t rec = engine_.RecordedActions().size();
        k_.Card(x, y, w, 40.0f, 10.0f, p.surface_alt, p.border_soft);
        DrawIcon(*ui_, Icon::Record, x + 20.0f, y + 20.0f, 14.0f, rec ? p.danger : p.text_faint);
        std::snprintf(buf, sizeof(buf), "%zu recorded action%s", rec, rec == 1 ? "" : "s");
        k_.TextMid(x + 36.0f, y + 20.0f, buf, p.text_muted, type::kSm);
        y += 48.0f;
        float bw = (w - 8.0f) * 0.5f;
        if (k_.Button(Id("ov_scn_save"), x, y, bw, 32.0f, "Save", BtnStyle::Secondary, static_cast<int>(Icon::Save), rec > 0)) RunCommand("scn.save");
        if (k_.Button(Id("ov_scn_play"), x + bw + 8.0f, y, bw, 32.0f, "Replay", BtnStyle::Tonal, static_cast<int>(Icon::Play), rec > 0 || !scenario_queue_.empty())) {
            if (rec > 0) {
                scenario_queue_.clear();
                scenario_seed_ = engine_.Seed();
                for (const sim::SimEvent& e : engine_.RecordedActions()) {
                    ScenarioAction a;
                    a.time_ms = e.sim_time_ms;
                    a.from_id = e.source_id;
                    a.to_id = e.dest_id;
                    a.label = e.label;
                    a.type = e.type == sim::SimEvent::Type::NodeCrashed ? ScenarioAction::Type::Crash
                           : e.type == sim::SimEvent::Type::NodeRestarted ? ScenarioAction::Type::Restart
                                                                           : ScenarioAction::Type::Send;
                    scenario_queue_.push_back(a);
                }
            }
            StartScenarioReplay();
        }
        y += 40.0f;
        k_.Text(x, y, "Every message you send and every crash is", p.text_faint, type::kXs);
        k_.Text(x, y + 14.0f, "recorded so a run can be replayed exactly.", p.text_faint, type::kXs);
        y += 32.0f;
    }
}

}  // namespace homeorhesis
