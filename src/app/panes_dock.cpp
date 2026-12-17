// panes_dock.cpp - the bottom dock: event timeline, live metrics and the process console.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app/app.h"

namespace homeorhesis {

namespace {
constexpr float kHeaderH = 38.0f;

std::string FmtTime(double ms) {
    char b[32];
    if (ms < 1000.0) std::snprintf(b, sizeof(b), "%.0f ms", ms);
    else if (ms < 60000.0) std::snprintf(b, sizeof(b), "%.2f s", ms / 1000.0);
    else std::snprintf(b, sizeof(b), "%d:%04.1f", static_cast<int>(ms / 60000.0), std::fmod(ms / 1000.0, 60.0));
    return b;
}
}  // namespace

void AppCore::DrawDock(float dt) {
    const Rect& r = L_.dock;
    if (r.h < 4.0f) return;
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    ui.PushScissor(r.x, r.y, r.w, r.h);
    ui.DrawRect(r.x, r.y, r.w, r.h, p.sidebar);
    ui.DrawRect(r.x, r.y, r.w, 1.0f, p.border_soft);

    // ---- resize handle along the top edge ----------------------------------------------------------
    {
        Rect grip{r.x, r.y - 3.0f, r.w, 8.0f};
        bool hov = k_.Over(grip) && drag_.kind == DragKind::None;
        if (hov && k_.in.pressed) {
            drag_ = Drag();
            drag_.kind = DragKind::Dock;
            drag_.sy = raw_in_.mouse_y;
            drag_.dock_h0 = std::max(dock_h_, kHeaderH + 40.0f);
        }
        if (drag_.kind == DragKind::Dock) {
            if (raw_in_.mouse_down) {
                float maxh = (L_.canvas.h + r.h) * 0.75f;
                dock_h_ = std::clamp(drag_.dock_h0 - (raw_in_.mouse_y - drag_.sy), kHeaderH + 90.0f, std::max(kHeaderH + 90.0f, maxh));
            } else {
                drag_ = Drag();
                SaveSettings();
            }
        }
        float t = k_.Hover(Id("dock_grip"), hov || drag_.kind == DragKind::Dock);
        if (t > 0.02f) ui.DrawRect(r.x, r.y, r.w, 2.0f, theme::WithAlpha(p.accent, t));
    }

    // ---- header: tabs ------------------------------------------------------------------------------
    struct TabDef { DockTab tab; const char* label; Icon icon; };
    static const TabDef tabs[] = {
        {DockTab::Timeline, "Timeline", Icon::List},
        {DockTab::Metrics, "Metrics", Icon::Chart},
        {DockTab::Threats, "Threats", Icon::Skull},
        {DockTab::Terminal, "Terminal", Icon::Terminal},
        {DockTab::Code, "Code", Icon::Code},
        {DockTab::Console, "Output", Icon::File},
    };
    float tx = r.x + 12.0f;
    const bool compact = r.w < 900.0f;
    for (const TabDef& t : tabs) {
        float w = compact ? 38.0f : k_.Measure(t.label, type::kBase, Face::Bold) + 40.0f;
        Rect tr{tx, r.y + 5.0f, w, kHeaderH - 10.0f};
        bool sel = dock_tab_ == t.tab;
        bool hov = k_.Over(tr);
        float h = k_.Hover(Id("dock_tab", static_cast<int>(t.tab)), hov);
        float s = k_.Anim(Id("dock_tab_sel", static_cast<int>(t.tab)), sel ? 1.0f : 0.0f, 20.0f);
        ui.DrawRoundedRect(tr.x, tr.y, tr.w, tr.h, 9.0f, LerpColor(theme::WithAlpha(p.surface_hover, h * 0.8f), p.accent_soft, s));
        UiColor c = LerpColor(LerpColor(p.text_muted, p.text_primary, h), p.accent_text, s);
        DrawIcon(ui, t.icon, tr.x + (compact ? 19.0f : 17.0f), tr.y + tr.h * 0.5f, 14.0f, c);
        if (!compact) k_.TextMid(tr.x + 31.0f, tr.y + tr.h * 0.5f, t.label, c, type::kBase, Face::Bold);
        else k_.Tooltip(Id("dock_tab_tip", static_cast<int>(t.tab)), hov, t.label, tr.x, tr.y, tr.w, tr.h);
        if (hov && k_.in.clicked) {
            dock_tab_ = t.tab;
            if (t.tab == DockTab::Terminal) { k_.Focus(Id("term_in"), term_in_, false); dock_h_ = std::max(dock_h_, 300.0f); }
            if (t.tab == DockTab::Code) { dock_h_ = std::max(dock_h_, 380.0f); }
            if (t.tab == DockTab::Threats) dock_h_ = std::max(dock_h_, 280.0f);
        }
        tx += w + 4.0f;
    }

    // Right side of the header: tab-specific controls + collapse button
    float rx = r.R() - 12.0f;
    if (k_.IconButton(Id("dock_hide"), rx - 28.0f, r.y + 5.0f, 28.0f, Icon::ChevronDown, "Hide panel  (Ctrl+J)")) show_dock_ = false;
    rx -= 36.0f;
    if (dock_tab_ == DockTab::Timeline) {
        static const std::vector<std::string> labels = {"All", "Traffic", "Faults"};
        rx -= 190.0f;
        k_.Segmented(Id("tl_filter"), rx, r.y + 6.0f, 190.0f, kHeaderH - 12.0f, labels, timeline_filter_, type::kXs);
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%zu events", engine_.Log().size());
        k_.TextRight(rx - 12.0f, r.y + kHeaderH * 0.5f, buf, p.text_faint, type::kSm);
    } else if (dock_tab_ == DockTab::Threats || dock_tab_ == DockTab::Terminal || dock_tab_ == DockTab::Code || dock_tab_ == DockTab::Console) {
        if (dock_tab_ == DockTab::Terminal && k_.Button(Id("term_clear"), rx - 70.0f, r.y + 5.0f, 70.0f, kHeaderH - 10.0f, "Clear", BtnStyle::Ghost)) term_lines_.clear();
    } else {
        if (k_.Button(Id("met_reset"), rx - 76.0f, r.y + 5.0f, 76.0f, kHeaderH - 10.0f, "Reset", BtnStyle::Ghost, static_cast<int>(Icon::Reset))) {
            stats_.Reset();
            ToastMsg("Metrics cleared");
        }
    }
    k_.HLine(r.x, r.y + kHeaderH, r.w, p.border_soft);

    Rect body{r.x, r.y + kHeaderH + 1.0f, r.w, r.h - kHeaderH - 1.0f};
    if (body.h > 10.0f) {
        switch (dock_tab_) {
            case DockTab::Timeline: DrawTimeline(body, dt); break;
            case DockTab::Metrics: DrawMetrics(body, dt); break;
            case DockTab::Threats: DrawThreats(body, dt); break;
            case DockTab::Terminal: DrawTerminal(body, dt); break;
            case DockTab::Code: DrawCode(body, dt); break;
            case DockTab::Console: DrawConsole(body, dt); break;
        }
    }
    if (dock_tab_ != DockTab::Code) code_focus_ = false;
    ui.PopScissor();
}

// ======================================================================================================
// Timeline
// ======================================================================================================

void AppCore::DrawTimeline(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const auto& log = engine_.Log();

    // Collect (newest first) the rows that pass the filter.
    std::vector<const sim::SimEvent*> rows;
    rows.reserve(log.size());
    for (size_t i = log.size(); i-- > 0;) {
        const sim::SimEvent& e = log[i];
        bool fault = e.type == sim::SimEvent::Type::Failed || e.type == sim::SimEvent::Type::NodeCrashed || e.reason == sim::Reason::Threat ||
                     e.reason == sim::Reason::Breach || e.reason == sim::Reason::Blocked;
        bool traffic = e.type == sim::SimEvent::Type::Sent || e.type == sim::SimEvent::Type::Delivered || e.type == sim::SimEvent::Type::Info;
        if (timeline_filter_ == 1 && !traffic) continue;
        if (timeline_filter_ == 2 && !fault) continue;
        rows.push_back(&e);
    }

    if (rows.empty()) {
        DrawIcon(ui, Icon::Activity, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 18.0f, 26.0f, p.text_faint);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 10.0f, "Nothing has happened yet", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 28.0f, "Select a component and press T to send a message.", p.text_faint, type::kSm);
        return;
    }

    const float rowh = 30.0f;
    timeline_panel_.Begin(ui, timeline_scroll_, r.x, r.y, r.w, r.h, k_.in, k_.in.wheel);
    float y = r.y + 6.0f - timeline_scroll_.offset.value;
    const float top = y;
    for (const sim::SimEvent* e : rows) {
        if (y + rowh < r.y) { y += rowh; continue; }
        if (y > r.B()) { y += rowh; continue; }  // still account for height below
        Rect row{r.x + 8.0f, y, r.w - 16.0f, rowh - 2.0f};
        bool hov = k_.Over(row) && r.Contains(k_.in.mouse_x, k_.in.mouse_y);
        float t = k_.Hover(Id("tl_row", e->id), hov);
        ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 8.0f, theme::WithAlpha(p.surface_hover, t));

        UiColor c = p.text_muted;
        const char* tag = "";
        switch (e->type) {
            case sim::SimEvent::Type::Sent: c = p.info; tag = "SENT"; break;
            case sim::SimEvent::Type::Delivered: c = p.success; tag = "DELIVERED"; break;
            case sim::SimEvent::Type::Failed: c = p.danger; tag = "FAILED"; break;
            case sim::SimEvent::Type::NodeCrashed: c = p.danger; tag = "CRASH"; break;
            case sim::SimEvent::Type::NodeRestarted: c = p.warning; tag = "RESTART"; break;
            case sim::SimEvent::Type::Info:
                c = (e->reason == sim::Reason::Threat || e->reason == sim::Reason::Breach) ? p.danger
                  : e->reason == sim::Reason::Blocked ? p.warning : e->reason == sim::Reason::CacheHit ? p.success : p.info;
                tag = e->reason == sim::Reason::Threat ? "THREAT" : e->reason == sim::Reason::Breach ? "BREACH" : e->reason == sim::Reason::CacheHit ? "CACHE"
                    : e->reason == sim::Reason::Scaled ? "SCALE" : e->reason == sim::Reason::Intercepted ? "MITM" : "INFO";
                break;
        }
        float cy = row.y + row.h * 0.5f;
        k_.TextMid(row.x + 10.0f, cy, FmtTime(e->sim_time_ms), p.text_faint, type::kSm, Face::Mono);
        k_.Chip(row.x + 96.0f, cy, tag, theme::WithAlpha(c, 0.16f), c, type::k2xs, Face::Bold, 7.0f, 18.0f);

        auto name = [&](int id) -> std::string {
            const GraphNode* n = m_.FindNode(id);
            return n ? n->label : "(removed)";
        };
        std::string desc;
        bool node_event = e->type == sim::SimEvent::Type::NodeCrashed || e->type == sim::SimEvent::Type::NodeRestarted;
        if (node_event) desc = name(e->dest_id >= 0 ? e->dest_id : e->source_id);
        else desc = name(e->source_id) + "  >  " + name(e->dest_id);
        float tx = row.x + 190.0f;
        k_.TextMid(tx, cy, k_.Fit(desc, 320.0f, type::kBase), p.text_primary, type::kBase);
        float lx = tx + std::min(330.0f, k_.Measure(desc, type::kBase) + 14.0f);
        if (!e->label.empty() && lx < row.R() - 120.0f)
            k_.TextFit(lx, cy, row.R() - lx - 90.0f, e->label, p.text_muted, type::kSm);
        if ((e->type == sim::SimEvent::Type::Delivered || e->type == sim::SimEvent::Type::Failed) && e->latency_ms > 0.0f) {
            char b[32];
            std::snprintf(b, sizeof(b), "%.0f ms", e->latency_ms);
            k_.TextRight(row.R() - 10.0f, cy, b, p.text_faint, type::kSm, Face::Mono);
        }
        if (hov && k_.in.clicked) {
            int target = node_event ? (e->dest_id >= 0 ? e->dest_id : e->source_id) : e->dest_id;
            if (m_.FindNode(target)) { SelectNode(target, false); FocusNode(target); }
        }
        y += rowh;
    }
    timeline_panel_.End(ui, p, timeline_scroll_, (y - top) + 12.0f, dt);
}

// ======================================================================================================
// Metrics
// ======================================================================================================

void AppCore::StatCard(const Rect& r, const std::string& title, const std::string& value, const std::string& unit,
                       const Series& series, UiColor color, bool bars) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    k_.Card(r.x, r.y, r.w, r.h, 12.0f, p.surface, p.border_soft);
    k_.Text(r.x + 14.0f, r.y + 10.0f, title, p.text_faint, type::kXs, Face::Bold);
    k_.Text(r.x + 14.0f, r.y + 26.0f, value, p.text_primary, type::kXl - 4.0f, Face::Bold);
    if (!unit.empty()) k_.Text(r.x + 18.0f + k_.Measure(value, type::kXl - 4.0f, Face::Bold), r.y + 38.0f, unit, p.text_muted, type::kSm);

    // Sparkline along the bottom of the card
    Rect g{r.x + 12.0f, r.y + 62.0f, r.w - 24.0f, r.h - 74.0f};
    if (g.h < 10.0f) return;
    size_t n = series.v.size();
    float mx = std::max(series.Max(), 1.0f);
    ui.DrawRect(g.x, g.B() - 0.5f, g.w, 1.0f, p.border_soft);
    if (n < 2) return;
    const float step = g.w / static_cast<float>(Series::kMax - 1);
    const float x0 = g.R() - step * static_cast<float>(n - 1);
    float prev_x = 0, prev_y = 0;
    for (size_t i = 0; i < n; ++i) {
        float x = x0 + step * static_cast<float>(i);
        float v = series.v[i] / mx;
        float y = g.B() - v * (g.h - 4.0f);
        if (bars) {
            float bh = std::max(1.0f, v * (g.h - 2.0f));
            ui.DrawRoundedRect(x - step * 0.35f, g.B() - bh, std::max(1.5f, step * 0.7f), bh, 1.5f, theme::WithAlpha(color, 0.35f + 0.65f * v));
        } else {
            ui.DrawRect(x - step * 0.5f, y, step, g.B() - y, theme::WithAlpha(color, 0.10f));
            if (i > 0) ui.DrawLine(prev_x, prev_y, x, y, 1.8f, color);
        }
        prev_x = x;
        prev_y = y;
    }
    if (!bars) ui.DrawCircle(prev_x, prev_y, 3.0f, color);
}

void AppCore::DrawMetrics(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    metrics_panel_.Begin(ui, metrics_scroll_, r.x, r.y, r.w, r.h, k_.in, k_.in.wheel);
    float y = r.y + 12.0f - metrics_scroll_.offset.value;
    const float top = y;

    // Stat cards: lay out in a responsive grid.
    const float pad = 14.0f, gap = 10.0f;
    float avail = r.w - pad * 2.0f;
    int cols = std::clamp(static_cast<int>(avail / 200.0f), 1, 4);
    float cw = (avail - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
    const float ch = std::clamp(r.h - 24.0f, 120.0f, 150.0f);

    char b1[48], b2[48], b3[48], b4[48];
    std::snprintf(b1, sizeof(b1), "%.1f", stats_.throughput.Last());
    std::snprintf(b2, sizeof(b2), "%.0f", stats_.latency.Last());
    std::snprintf(b3, sizeof(b3), "%.0f", stats_.SuccessRate());
    std::snprintf(b4, sizeof(b4), "%d", static_cast<int>(stats_.in_flight.Last()));
    struct Card { const char* title; std::string value, unit; const Series* s; UiColor c; bool bars; };
    Card cards[] = {
        {"THROUGHPUT", b1, "msg/s", &stats_.throughput, p.success, false},
        {"LATENCY", b2, "ms", &stats_.latency, p.info, false},
        {"FAILURES", std::to_string(stats_.failed), "total", &stats_.failures, p.danger, true},
        {"IN FLIGHT", b4, "msgs", &stats_.in_flight, p.warning, true},
    };
    int i = 0;
    for (const Card& c : cards) {
        int col = i % cols, row = i / cols;
        Rect cr{r.x + pad + (cw + gap) * static_cast<float>(col), y + (ch + gap) * static_cast<float>(row), cw, ch};
        StatCard(cr, c.title, c.value, c.unit, *c.s, c.c, c.bars);
        ++i;
    }
    int rows = (4 + cols - 1) / cols;
    y += (ch + gap) * static_cast<float>(rows) + 6.0f;

    // Summary line
    {
        std::string s = "Success rate " + std::string(b3) + "%   -   " + std::to_string(stats_.delivered) + " delivered   -   " +
                        std::to_string(stats_.failed) + " failed   -   " + std::to_string(stats_.sent) + " sent";
        k_.Text(r.x + pad + 2.0f, y, s, p.text_muted, type::kSm);
        y += 28.0f;
    }

    // Per-component load
    k_.SectionLabel(r.x + pad + 2.0f, y, "Component activity");
    y += 24.0f;
    int maxv = 1;
    for (const GraphNode& n : m_.nodes) {
        auto it = stats_.per_node.find(n.id);
        if (it != stats_.per_node.end()) maxv = std::max(maxv, std::max(it->second.sent, it->second.received));
    }
    if (m_.nodes.empty()) {
        k_.Text(r.x + pad + 2.0f, y, "Add some components to see their activity here.", p.text_faint, type::kSm);
        y += 24.0f;
    }
    for (const GraphNode& n : m_.nodes) {
        NodeStats ns;
        auto it = stats_.per_node.find(n.id);
        if (it != stats_.per_node.end()) ns = it->second;
        Rect row{r.x + pad, y, r.w - pad * 2.0f, 30.0f};
        bool hov = k_.Over(row) && r.Contains(k_.in.mouse_x, k_.in.mouse_y);
        float t = k_.Hover(Id("met_row", n.id), hov);
        ui.DrawRoundedRect(row.x, row.y, row.w, row.h, 8.0f, theme::WithAlpha(p.surface_hover, t));
        UiColor kc = KindColor(m_.KindOf(n.id));
        ui.DrawRoundedRect(row.x + 10.0f, row.y + 10.0f, 10.0f, 10.0f, 3.0f, kc);
        k_.TextFit(row.x + 28.0f, row.y + 15.0f, 150.0f, n.label, p.text_primary, type::kBase);
        float bx = row.x + 190.0f, bw = std::max(40.0f, row.w - 190.0f - 190.0f);
        float fs = static_cast<float>(ns.sent) / static_cast<float>(maxv), fr = static_cast<float>(ns.received) / static_cast<float>(maxv);
        float av = k_.Anim(Id("met_s", n.id), fs, 12.0f), bv = k_.Anim(Id("met_r", n.id), fr, 12.0f);
        ui.DrawRoundedRect(bx, row.y + 8.0f, bw, 5.0f, 2.5f, p.surface_alt);
        ui.DrawRoundedRect(bx, row.y + 8.0f, std::max(av * bw, av > 0 ? 5.0f : 0.0f), 5.0f, 2.5f, p.info);
        ui.DrawRoundedRect(bx, row.y + 17.0f, bw, 5.0f, 2.5f, p.surface_alt);
        ui.DrawRoundedRect(bx, row.y + 17.0f, std::max(bv * bw, bv > 0 ? 5.0f : 0.0f), 5.0f, 2.5f, p.success);
        char b[64];
        std::snprintf(b, sizeof(b), "%d sent   %d recv   %d fail", ns.sent, ns.received, ns.failed);
        k_.TextRight(row.R() - 10.0f, row.y + 15.0f, b, ns.failed ? p.danger : p.text_faint, type::kSm);
        if (hov && k_.in.clicked) { SelectNode(n.id, false); FocusNode(n.id); }
        y += 32.0f;
    }
    metrics_panel_.End(ui, p, metrics_scroll_, (y - top) + 24.0f, dt);
}

// ======================================================================================================
// Console (supervisor output of the selected real-process component)
// ======================================================================================================

void AppCore::DrawConsole(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    int id = -1;
    if (sel_.size() == 1) id = sel_[0];
    if (id < 0 || !m_.FindNode(id)) {
        DrawIcon(ui, Icon::Terminal, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 18.0f, 26.0f, p.text_faint);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 10.0f, "Select a component", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 28.0f, "Components backed by a real process stream their output here.", p.text_faint, type::kSm);
        return;
    }
    const CodeNodeConfig* cc = nullptr;
    auto it = m_.code_nodes.find(id);
    if (it != m_.code_nodes.end() && it->second.enabled) cc = &it->second;
    if (!cc || !supervisor_.IsTracked(id)) {
        DrawIcon(ui, Icon::Terminal, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 18.0f, 26.0f, p.text_faint);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 10.0f, cc ? "Process not started" : "This component is simulated only", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 28.0f,
                      cc ? "Press Start in the inspector to run it." : "Enable 'Real process' in the inspector to back it with a program.", p.text_faint, type::kSm);
        return;
    }

    const auto& lines = supervisor_.GetLog(id);
    console_panel_.Begin(ui, console_scroll_, r.x, r.y, r.w, r.h, k_.in, k_.in.wheel);
    bool stick = console_scroll_.NearBottom();
    float y = r.y + 8.0f - console_scroll_.offset.value;
    const float top = y;
    const float lh = 18.0f;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (y + lh >= r.y && y <= r.B()) {
            UiColor c = lines[i].is_stderr ? p.danger : p.text_primary;
            k_.Text(r.x + 14.0f, y + 1.0f, std::to_string(i + 1), p.text_faint, type::kXs, Face::Mono);
            k_.Text(r.x + 58.0f, y + 1.0f, lines[i].text, c, type::kSm, Face::Mono);
        }
        y += lh;
    }
    console_panel_.End(ui, p, console_scroll_, (y - top) + 20.0f, dt);
    if (stick && console_scroll_.MaxOffset() > 0) console_scroll_.ScrollToBottom();
}

}  // namespace homeorhesis
