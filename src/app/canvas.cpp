// canvas.cpp - the diagram canvas: dot grid, groups, curved connections with ports, animated message pulses,
// component tiles, selection / marquee / connect-by-drag, minimap and the floating canvas controls.

#include <algorithm>
#include <cmath>
#include <map>

#include "app/app.h"

namespace homeorhesis {

namespace {
constexpr float kMinZoom = 0.25f, kMaxZoom = 2.5f;

float Dist(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

Vec2 Bezier(const Vec2* p, float t) {
    float u = 1.0f - t;
    float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
    return {a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y};
}

float DistToSegment(Vec2 p, Vec2 a, Vec2 b) {
    float dx = b.x - a.x, dy = b.y - a.y;
    float l2 = dx * dx + dy * dy;
    float t = l2 > 1e-6f ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / l2, 0.0f, 1.0f) : 0.0f;
    return Dist(p, {a.x + dx * t, a.y + dy * t});
}

const Vec2 kNormals[4] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}};  // right, bottom, left, top
}  // namespace

// ======================================================================================================
// Coordinates
// ======================================================================================================

Vec2 AppCore::ToScreen(float wx, float wy) const {
    return {L_.canvas.x + L_.canvas.w * 0.5f + pan_x_.value + wx * zoom_.value,
            L_.canvas.y + L_.canvas.h * 0.5f + pan_y_.value + wy * zoom_.value};
}

Vec2 AppCore::ToWorld(float sx, float sy) const {
    return {(sx - L_.canvas.x - L_.canvas.w * 0.5f - pan_x_.value) / zoom_.value,
            (sy - L_.canvas.y - L_.canvas.h * 0.5f - pan_y_.value) / zoom_.value};
}

Rect AppCore::NodeRect(const GraphNode& n) const {
    Vec2 c = ToScreen(n.x, n.y);
    float h = kNodeHalf * zoom_.value;
    return {c.x - h, c.y - h, h * 2.0f, h * 2.0f};
}

Vec2 AppCore::SnapWorld(Vec2 w) const {
    if (!snap_) return w;
    return {std::round(w.x / kGridWorld) * kGridWorld, std::round(w.y / kGridWorld) * kGridWorld};
}

void AppCore::ZoomAt(float sx, float sy, float factor) {
    Vec2 w = ToWorld(sx, sy);
    float nz = std::clamp(zoom_.target * factor, kMinZoom, kMaxZoom);
    zoom_.SnapTo(nz);
    pan_x_.SnapTo(sx - L_.canvas.x - L_.canvas.w * 0.5f - w.x * nz);
    pan_y_.SnapTo(sy - L_.canvas.y - L_.canvas.h * 0.5f - w.y * nz);
}

void AppCore::FitView(bool animate, bool selection_only) {
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    int count = 0;
    for (const auto& n : m_.nodes) {
        if (selection_only && !IsSelected(n.id)) continue;
        minx = std::min(minx, n.x - kNodeHalf); maxx = std::max(maxx, n.x + kNodeHalf);
        miny = std::min(miny, n.y - kNodeHalf); maxy = std::max(maxy, n.y + kNodeHalf + 22.0f);
        ++count;
    }
    if (count == 0) {
        zoom_.target = 1.0f; pan_x_.target = 0; pan_y_.target = 0;
        if (!animate) { zoom_.SnapTo(1.0f); pan_x_.SnapTo(0); pan_y_.SnapTo(0); }
        return;
    }
    float bw = std::max(maxx - minx, 100.0f), bh = std::max(maxy - miny, 100.0f);
    float z = std::min((L_.canvas.w - 160.0f) / bw, (L_.canvas.h - 150.0f) / bh);
    z = std::clamp(z, 0.35f, 1.25f);
    float px = -((minx + maxx) * 0.5f) * z, py = -((miny + maxy) * 0.5f) * z;
    zoom_.target = z; pan_x_.target = px; pan_y_.target = py;
    if (!animate) { zoom_.SnapTo(z); pan_x_.SnapTo(px); pan_y_.SnapTo(py); }
}

void AppCore::FocusNode(int id) {
    const GraphNode* n = m_.FindNode(id);
    if (!n) return;
    pan_x_.target = -n->x * zoom_.target;
    pan_y_.target = -n->y * zoom_.target;
}

// ======================================================================================================
// Hit testing
// ======================================================================================================

int AppCore::HitNode(float sx, float sy) const {
    for (auto it = m_.nodes.rbegin(); it != m_.nodes.rend(); ++it) {
        Rect r = NodeRect(*it);
        if (r.Contains(sx, sy)) return it->id;
    }
    return -1;
}

int AppCore::HitPort(float sx, float sy, int* side) const {
    float z = zoom_.value;
    float reach = std::max(9.0f, 8.0f * z);
    // Only the selected / hovered node shows ports, so only those are grabbable.
    for (const auto& n : m_.nodes) {
        if (n.id != hover_node_ && !IsSelected(n.id)) continue;
        Rect r = NodeRect(n);
        float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        Vec2 pts[4] = {{r.R(), cy}, {cx, r.B()}, {r.x, cy}, {cx, r.y}};
        for (int s = 0; s < 4; ++s) {
            if (Dist({sx, sy}, pts[s]) <= reach) {
                if (side) *side = s;
                return n.id;
            }
        }
    }
    return -1;
}

const EdgeGeo* AppCore::FindEdgeGeo(int a, int b) const {
    for (const auto& e : edge_geo_) if (e.from == a && e.to == b) return &e;
    return nullptr;
}

bool AppCore::HitEdge(float sx, float sy, int* a, int* b) const {
    float best = 7.0f;
    bool found = false;
    for (const auto& e : edge_geo_) {
        for (size_t i = 0; i + 1 < e.pts.size(); ++i) {
            float d = DistToSegment({sx, sy}, e.pts[i], e.pts[i + 1]);
            if (d < best) {
                best = d;
                *a = e.from;
                *b = e.to;
                found = true;
            }
        }
    }
    return found;
}

Rect AppCore::GroupRect(const NodeGroup& g) const {
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (int id : g.member_ids) {
        const GraphNode* n = m_.FindNode(id);
        if (!n) continue;
        Rect r = NodeRect(*n);
        minx = std::min(minx, r.x); miny = std::min(miny, r.y);
        maxx = std::max(maxx, r.R()); maxy = std::max(maxy, r.B());
    }
    float z = zoom_.value;
    float pad = 26.0f * z;
    return {minx - pad, miny - pad - 26.0f * z, (maxx - minx) + pad * 2.0f, (maxy - miny) + pad * 2.0f + 26.0f * z + 22.0f * z};
}

int AppCore::HitGroupHeader(float sx, float sy) const {
    for (auto it = m_.groups.rbegin(); it != m_.groups.rend(); ++it) {
        Rect r = GroupRect(*it);
        if (Rect{r.x, r.y, r.w, 30.0f * zoom_.value + 8.0f}.Contains(sx, sy)) return it->id;
    }
    return -1;
}

int AppCore::HitGroupBody(float sx, float sy) const {
    for (auto it = m_.groups.rbegin(); it != m_.groups.rend(); ++it)
        if (GroupRect(*it).Contains(sx, sy)) return it->id;
    return -1;
}

Vec2 AppCore::PointOnEdge(const EdgeGeo& e, float t) const {
    if (e.pts.size() < 2) return e.p[0];
    float total = e.cum.back();
    float target = std::clamp(t, 0.0f, 1.0f) * total;
    size_t i = 1;
    while (i < e.cum.size() - 1 && e.cum[i] < target) ++i;
    float seg = e.cum[i] - e.cum[i - 1];
    float f = seg > 1e-4f ? (target - e.cum[i - 1]) / seg : 0.0f;
    return {e.pts[i - 1].x + (e.pts[i].x - e.pts[i - 1].x) * f, e.pts[i - 1].y + (e.pts[i].y - e.pts[i - 1].y) * f};
}

// ======================================================================================================
// Edge geometry (ports are spread along the side of the tile that faces the other end)
// ======================================================================================================

void AppCore::ComputeEdgeGeometry() {
    edge_geo_.clear();
    const float z = zoom_.value;
    struct PortRef { size_t edge; bool is_from; float key; };
    std::map<std::pair<int, int>, std::vector<PortRef>> ports;
    struct Sides { int a = 0, b = 0; bool ok = false; };
    std::vector<Sides> sides(m_.edges.size());

    for (size_t i = 0; i < m_.edges.size(); ++i) {
        const GraphNode* a = m_.FindNode(m_.edges[i].from_id);
        const GraphNode* b = m_.FindNode(m_.edges[i].to_id);
        if (!a || !b) continue;
        float dx = b->x - a->x, dy = b->y - a->y;
        int sa, sb;
        if (std::fabs(dx) >= std::fabs(dy)) { sa = dx >= 0 ? 0 : 2; } else { sa = dy >= 0 ? 1 : 3; }
        sb = (sa + 2) % 4;
        sides[i] = {sa, sb, true};
        ports[{a->id, sa}].push_back({i, true, (sa % 2 == 0) ? b->y : b->x});
        ports[{b->id, sb}].push_back({i, false, (sb % 2 == 0) ? a->y : a->x});
    }

    std::vector<Vec2> anchor_a(m_.edges.size()), anchor_b(m_.edges.size());
    for (auto& kv : ports) {
        auto& list = kv.second;
        std::sort(list.begin(), list.end(), [](const PortRef& l, const PortRef& r) { return l.key != r.key ? l.key < r.key : l.edge < r.edge; });
        const GraphNode* n = m_.FindNode(kv.first.first);
        int side = kv.first.second;
        Rect r = NodeRect(*n);
        float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        float count = static_cast<float>(list.size());
        float spacing = count > 1 ? std::min(15.0f * z, (r.w * 0.62f) / (count - 1.0f)) : 0.0f;
        for (size_t j = 0; j < list.size(); ++j) {
            float off = (static_cast<float>(j) - (count - 1.0f) * 0.5f) * spacing;
            Vec2 pt;
            switch (side) {
                case 0: pt = {r.R(), cy + off}; break;
                case 1: pt = {cx + off, r.B()}; break;
                case 2: pt = {r.x, cy + off}; break;
                default: pt = {cx + off, r.y}; break;
            }
            (list[j].is_from ? anchor_a : anchor_b)[list[j].edge] = pt;
        }
    }

    for (size_t i = 0; i < m_.edges.size(); ++i) {
        if (!sides[i].ok) continue;
        EdgeGeo g;
        g.from = m_.edges[i].from_id;
        g.to = m_.edges[i].to_id;
        g.na = kNormals[sides[i].a];
        g.nb = kNormals[sides[i].b];
        Vec2 a = anchor_a[i], b = anchor_b[i];
        float dist = Dist(a, b);
        float k = std::clamp(dist * 0.42f, 26.0f * z, 150.0f * z);
        g.p[0] = a;
        g.p[1] = {a.x + g.na.x * k, a.y + g.na.y * k};
        g.p[2] = {b.x + g.nb.x * k, b.y + g.nb.y * k};
        g.p[3] = b;
        constexpr int kSeg = 28;
        g.pts.reserve(kSeg + 1);
        g.cum.reserve(kSeg + 1);
        float acc = 0.0f;
        for (int s = 0; s <= kSeg; ++s) {
            Vec2 pt = Bezier(g.p, static_cast<float>(s) / kSeg);
            if (s > 0) acc += Dist(pt, g.pts.back());
            g.pts.push_back(pt);
            g.cum.push_back(acc);
        }
        sim::NodeKind ka = m_.KindOf(g.from), kb = m_.KindOf(g.to);
        g.dashed = ka == sim::NodeKind::MessageQueue || kb == sim::NodeKind::MessageQueue;
        edge_geo_.push_back(std::move(g));
    }
}

// ======================================================================================================
// Drawing
// ======================================================================================================

void AppCore::DrawGrid() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const Rect& cv = L_.canvas;
    ui.DrawRect(cv.x, cv.y, cv.w, cv.h, p.canvas);
    float z = zoom_.value;
    float step = kGridWorld * z;
    while (step < 14.0f) step *= 2.0f;  // keep the dot spacing readable when zoomed out
    Vec2 origin = ToScreen(0, 0);
    float x0 = cv.x + std::fmod(std::fmod(origin.x - cv.x, step) + step, step);
    float y0 = cv.y + std::fmod(std::fmod(origin.y - cv.y, step) + step, step);
    float r = std::clamp(1.1f * z, 0.9f, 1.6f);
    UiColor dot = p.canvas_dot;
    for (float y = y0; y < cv.B(); y += step)
        for (float x = x0; x < cv.R(); x += step) ui.DrawRect(x - r * 0.5f, y - r * 0.5f, r, r, dot);
    // A soft vignette keeps the eye on the middle of the diagram.
    ui.DrawGradientRect(cv.x, cv.y, cv.w, 36.0f, theme::WithAlpha(p.canvas, 0.0f), theme::WithAlpha(p.canvas, 0.0f));
}

void AppCore::DrawGroups() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float z = zoom_.value;
    for (const NodeGroup& g : m_.groups) {
        if (g.member_ids.size() < 1) continue;
        Rect r = GroupRect(g);
        UiColor c = theme::TagColor(g.id + 3);
        bool sel = sel_group_ == g.id;
        bool hov = hover_group_ == g.id;
        ui.DrawRoundedRect(r.x, r.y, r.w, r.h, 20.0f * z, theme::WithAlpha(c, sel ? 0.10f : 0.055f));
        ui.DrawRoundedRectOutline(r.x, r.y, r.w, r.h, 20.0f * z, sel ? 2.0f : 1.2f, theme::WithAlpha(c, sel ? 0.9f : (hov ? 0.6f : 0.38f)));
        // Header chip
        if (z > 0.4f) {
            std::string label = g.label;
            float fs = type::kSm;
            float tw = k_.Measure(label, fs, Face::Bold);
            float cnt_w = k_.Measure(std::to_string(g.member_ids.size()), type::kXs, Face::Bold) + 12.0f;
            float cw = tw + cnt_w + 26.0f;
            float cx = r.x + 12.0f * z, cy = r.y + 14.0f * z;
            float ch = 22.0f;
            if (rename_group_ == g.id) {
                int fid = Id("rename_group");
                k_.Focus(fid, label);
                NodeGroup* mg = m_.FindGroup(g.id);
                bool ch2 = k_.Field(fid, cx, cy - 4.0f, 190.0f, 28.0f, mg->label, "Group name");
                (void)ch2;
                if (k_.enter_pressed || k_.escape_pressed || k_.focus_id != fid) {
                    if (k_.escape_pressed) mg->label = rename_backup_;
                    if (k_.focus_id == fid) k_.Blur();
                    rename_group_ = -1;
                    MarkDirty();
                }
            } else {
                ui.DrawRoundedRect(cx, cy - ch * 0.5f, cw, ch, ch * 0.5f, theme::WithAlpha(c, 0.22f));
                ui.DrawCircle(cx + 11.0f, cy, 3.5f, c);
                k_.TextMid(cx + 21.0f, cy, label, p.text_primary, fs, Face::Bold);
                k_.Chip(cx + 21.0f + tw + 8.0f, cy, std::to_string(g.member_ids.size()), theme::WithAlpha(c, 0.35f), p.text_primary, type::kXs, Face::Bold, 6.0f, 16.0f);
            }
        }
    }
}

void AppCore::DrawEdges() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float z = zoom_.value;
    std::unordered_map<int64_t, int> active;
    for (const auto& m : engine_.InFlight()) ++active[EdgeKey(m.from_id, m.to_id)];

    for (const EdgeGeo& e : edge_geo_) {
        int64_t key = EdgeKey(e.from, e.to);
        bool sel = sel_edge_a_ == e.from && sel_edge_b_ == e.to;
        bool hov = hover_edge_a_ == e.from && hover_edge_b_ == e.to;
        bool touches = IsSelected(e.from) || IsSelected(e.to);
        bool act = active.count(key) > 0;
        float flash = 0.0f;
        auto fit = edge_flash_.find(key);
        if (fit != edge_flash_.end()) flash = std::clamp(fit->second, 0.0f, 1.0f);

        UiColor base = LerpColor(p.border, p.text_muted, 0.45f);
        UiColor col = base;
        float th = std::clamp(1.7f * z, 1.2f, 2.6f);
        if (touches) col = LerpColor(col, p.accent, 0.55f);
        if (act) col = LerpColor(col, p.info, 0.65f);
        if (hov) col = LerpColor(col, p.text_primary, 0.5f);
        if (sel) { col = p.accent; th += 0.8f; }
        if (flash > 0.0f) { col = LerpColor(col, p.danger, flash); th += flash; }

        if (sel) {  // soft halo
            for (size_t i = 0; i + 1 < e.pts.size(); ++i) ui.DrawLine(e.pts[i].x, e.pts[i].y, e.pts[i + 1].x, e.pts[i + 1].y, th + 6.0f, theme::WithAlpha(p.accent, 0.16f));
        }
        if (e.dashed) {
            float on = 8.0f * z + 3.0f, off = 6.0f * z + 2.0f;
            float phase = engine_.IsRunning() ? std::fmod(static_cast<float>(now_) * 18.0f, on + off) : 0.0f;
            float pos = -phase;
            for (size_t i = 0; i + 1 < e.pts.size(); ++i) {
                Vec2 a = e.pts[i], b = e.pts[i + 1];
                float len = Dist(a, b);
                if (len < 1e-3f) continue;
                float d = 0;
                while (d < len) {
                    float cyc = std::fmod(pos + d + (on + off) * 100.0f, on + off);
                    float run = cyc < on ? std::min(len - d, on - cyc) : std::min(len - d, on + off - cyc);
                    if (run < 0.01f) run = 0.5f;
                    if (cyc < on) {
                        float t0 = d / len, t1 = (d + run) / len;
                        ui.DrawLine(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0, a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1, th, col);
                    }
                    d += run;
                }
                pos += len;
            }
        } else {
            for (size_t i = 0; i + 1 < e.pts.size(); ++i) ui.DrawLine(e.pts[i].x, e.pts[i].y, e.pts[i + 1].x, e.pts[i + 1].y, th, col);
        }
        // Arrow head into the target
        {
            Vec2 tip = e.p[3];
            Vec2 prev = e.pts[e.pts.size() - 3];
            float dx = tip.x - prev.x, dy = tip.y - prev.y;
            float l = std::max(1e-3f, std::hypot(dx, dy));
            dx /= l; dy /= l;
            float s = std::clamp(9.0f * z, 6.0f, 13.0f);
            Vec2 base_pt{tip.x - dx * s, tip.y - dy * s};
            Vec2 a{base_pt.x - dy * s * 0.55f, base_pt.y + dx * s * 0.55f};
            Vec2 b{base_pt.x + dy * s * 0.55f, base_pt.y - dx * s * 0.55f};
            ui.DrawTriangle(tip.x, tip.y, a.x, a.y, b.x, b.y, col);
            ui.DrawLine(tip.x, tip.y, a.x, a.y, 1.0f, col);
            ui.DrawLine(tip.x, tip.y, b.x, b.y, 1.0f, col);
            ui.DrawLine(a.x, a.y, b.x, b.y, 1.0f, col);
        }
        // Label pill (latency / loss) in the middle
        bool has_cfg = false;
        auto cit = m_.sim_edges.find(key);
        if (cit != m_.sim_edges.end() && (cit->second.latency_ms > 0.0f || cit->second.packet_loss_percent > 0.0f)) has_cfg = true;
        if (z > 0.55f && ((edge_labels_ && has_cfg) || sel || hov)) {
            float total = m_.EdgeTotalLatencyMs(e.from, e.to);
            float loss = m_.EdgeLossPercent(e.from, e.to);
            char buf[48];
            if (loss > 0.0f) std::snprintf(buf, sizeof(buf), "%.0f ms  %.0f%% loss", total, loss);
            else std::snprintf(buf, sizeof(buf), "%.0f ms", total);
            Vec2 mid = PointOnEdge(e, 0.5f);
            float tw = k_.Measure(buf, type::kXs, Face::Bold) + 14.0f;
            ui.DrawRoundedRect(mid.x - tw * 0.5f, mid.y - 9.0f, tw, 18.0f, 9.0f, p.surface);
            ui.DrawRoundedRectOutline(mid.x - tw * 0.5f, mid.y - 9.0f, tw, 18.0f, 9.0f, 1.0f, loss > 0 ? theme::WithAlpha(p.warning, 0.7f) : p.border);
            k_.TextCenter(mid.x, mid.y, buf, loss > 0 ? p.warning : p.text_muted, type::kXs, Face::Bold);
        }
    }
}

void AppCore::DrawPulses() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float z = zoom_.value;
    const double now = engine_.NowMs();
    for (const auto& m : engine_.InFlight()) {
        const EdgeGeo* g = FindEdgeGeo(m.from_id, m.to_id);
        if (!g) continue;
        double span = m.arrive_ms - m.depart_ms;
        float t = span > 0.0 ? static_cast<float>((now - m.depart_ms) / span) : 1.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        float fade = 1.0f;
        UiColor col = KindColor(m_.KindOf(m.from_id));
        col = LerpColor(col, p.info, 0.35f);
        if (m.lost) {
            col = p.danger;
            // A lost packet vanishes part-way: shrink and fade after 55%.
            fade = 1.0f - std::clamp((t - 0.45f) / 0.2f, 0.0f, 1.0f);
            if (fade <= 0.0f) continue;
        }
        float r = std::clamp(4.6f * z, 3.4f, 7.0f);
        // Trail
        for (int i = 4; i >= 1; --i) {
            float tt = t - static_cast<float>(i) * 0.035f;
            if (tt < 0.0f) continue;
            Vec2 q = PointOnEdge(*g, tt);
            float a = (0.34f - i * 0.07f) * fade;
            ui.DrawCircle(q.x, q.y, r * (1.0f - i * 0.14f), theme::WithAlpha(col, a));
        }
        Vec2 q = PointOnEdge(*g, t);
        ui.DrawShadow(q.x - r, q.y - r, r * 2.0f, r * 2.0f, r, r * 2.6f, 0, 0, theme::WithAlpha(col, 0.55f * fade));
        ui.DrawCircle(q.x, q.y, r + 1.6f, theme::WithAlpha(p.canvas, fade));
        ui.DrawCircle(q.x, q.y, r, theme::WithAlpha(col, fade));
        if (m.lost && t > 0.5f) {
            float s = 4.0f * z + 2.0f;
            float a = fade;
            ui.DrawLine(q.x - s, q.y - s, q.x + s, q.y + s, 2.0f, theme::WithAlpha(p.danger, a));
            ui.DrawLine(q.x + s, q.y - s, q.x - s, q.y + s, 2.0f, theme::WithAlpha(p.danger, a));
        }
    }
}

void AppCore::DrawNodes() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float z = zoom_.value;
    const bool connecting = drag_.kind == DragKind::Connect;
    for (const GraphNode& n : m_.nodes) {
        Rect r = NodeRect(n);
        if (r.R() < L_.canvas.x - 60 || r.x > L_.canvas.R() + 60 || r.B() < L_.canvas.y - 60 || r.y > L_.canvas.B() + 80) continue;
        auto sit = m_.sim_nodes.find(n.id);
        sim::NodeKind kind = sit != m_.sim_nodes.end() ? sit->second.kind : sim::NodeKind::Service;
        sim::NodeStatus status = sit != m_.sim_nodes.end() ? sit->second.status : sim::NodeStatus::Running;
        UiColor kc = KindColor(kind);
        bool sel = IsSelected(n.id);
        bool hov = hover_node_ == n.id && (drag_.kind == DragKind::None || connecting);
        bool is_target = connecting && connect_target_ == n.id;
        float lift = k_.Hover(Id("node", n.id), hov || sel, 16.0f);
        float heat = 0.0f;
        auto hs = stats_.per_node.find(n.id);
        if (hs != stats_.per_node.end()) heat = hs->second.heat;
        float rad = 17.0f * z;

        // Activity glow
        if (heat > 0.02f && status == sim::NodeStatus::Running)
            ui.DrawShadow(r.x, r.y, r.w, r.h, rad, 18.0f * z + 6.0f, 0, 0, theme::WithAlpha(kc, 0.55f * heat));
        ui.DrawShadow(r.x, r.y, r.w, r.h, rad, (10.0f + 8.0f * lift) * z, 0, (4.0f + 3.0f * lift) * z, p.shadow);

        UiColor fill = LerpColor(p.surface, kc, 0.09f);
        UiColor border = LerpColor(p.border, kc, 0.5f);
        if (status == sim::NodeStatus::Crashed) { fill = LerpColor(p.surface, p.danger, 0.14f); border = theme::WithAlpha(p.danger, 0.8f); }
        else if (status == sim::NodeStatus::Stopped) { fill = p.surface_alt; border = p.border; }
        ui.DrawRoundedRect(r.x, r.y, r.w, r.h, rad, fill);
        // subtle top sheen
        ui.DrawRoundedRectOutline(r.x, r.y, r.w, r.h, rad, 1.4f, LerpColor(border, p.text_primary, 0.15f * lift));
        if (sel) {
            ui.DrawShadow(r.x, r.y, r.w, r.h, rad, 7.0f, 0, 0, theme::WithAlpha(p.accent, 0.5f));
            ui.DrawRoundedRectOutline(r.x - 3.0f, r.y - 3.0f, r.w + 6.0f, r.h + 6.0f, rad + 3.0f, 2.0f, p.accent);
        }
        if (is_target) ui.DrawRoundedRectOutline(r.x - 5.0f, r.y - 5.0f, r.w + 10.0f, r.h + 10.0f, rad + 5.0f, 2.5f, p.success);

        // Icon
        UiColor ic = status == sim::NodeStatus::Running ? kc : (status == sim::NodeStatus::Crashed ? p.danger : p.text_faint);
        DrawKindIcon(ui, kind, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 1.0f * z, 20.0f * z, ic);
        if (status == sim::NodeStatus::Crashed) {
            float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
            ui.DrawLine(cx - 22.0f * z, cy + 22.0f * z, cx + 22.0f * z, cy - 22.0f * z, 2.2f, theme::WithAlpha(p.danger, 0.85f));
        }

        // Status dot
        {
            UiColor sc = status == sim::NodeStatus::Running ? p.success : (status == sim::NodeStatus::Crashed ? p.danger : p.text_faint);
            float dr = std::max(3.4f, 4.6f * z);
            float dx = r.R() - 10.0f * z, dy = r.y + 10.0f * z;
            ui.DrawCircle(dx, dy, dr + 2.0f, fill);
            if (status == sim::NodeStatus::Running && heat > 0.05f) ui.DrawShadow(dx - dr, dy - dr, dr * 2, dr * 2, dr, 5.0f, 0, 0, theme::WithAlpha(sc, 0.8f * heat));
            ui.DrawCircle(dx, dy, dr, sc);
        }
        // Code-based badge
        auto cit = m_.code_nodes.find(n.id);
        if (cit != m_.code_nodes.end() && cit->second.enabled && z > 0.55f) {
            DrawIcon(ui, Icon::Terminal, r.x + 12.0f * z, r.y + 12.0f * z, 12.0f * std::max(z, 0.8f), p.text_muted);
        }
        // Badge under the tile: traffic pattern, instance count / utilisation, attack and breach state
        if (sit != m_.sim_nodes.end() && z > 0.55f) {
            const sim::SimNodeConfig& sc2 = sit->second;
            char buf[48] = "";
            UiColor bc = p.warning;
            Icon bi = Icon::Bolt;
            if (sc2.kind == sim::NodeKind::Attacker && sc2.attack_active) {
                std::snprintf(buf, sizeof(buf), "%s", sim::AttackLabel(sc2.attack));
                bc = p.danger; bi = Icon::Skull;
            } else if (sc2.traffic_mode == sim::TrafficMode::Interval) std::snprintf(buf, sizeof(buf), "every %.3gs", sc2.traffic_interval_s);
            else if (sc2.traffic_mode == sim::TrafficMode::Random) std::snprintf(buf, sizeof(buf), "random %.3g-%.3gs", sc2.traffic_min_s, sc2.traffic_max_s);
            else if (sc2.traffic_mode == sim::TrafficMode::Burst) std::snprintf(buf, sizeof(buf), "burst x%d", sc2.burst_size);
            else if (sc2.Instances() > 1) { std::snprintf(buf, sizeof(buf), "x%d instances", sc2.Instances()); bc = p.info; bi = Icon::Layers; }
            if (sc2.compromised) { std::snprintf(buf, sizeof(buf), "BREACHED"); bc = p.danger; bi = Icon::Skull; }
            if (buf[0]) {
                float tw = k_.Measure(buf, type::k2xs, Face::Bold) + 24.0f;
                float bx = r.x + r.w * 0.5f - tw * 0.5f, by = r.B() - 8.0f * z - 1.0f;
                ui.DrawRoundedRect(bx, by, tw, 16.0f, 8.0f, p.surface);
                ui.DrawRoundedRectOutline(bx, by, tw, 16.0f, 8.0f, 1.0f, theme::WithAlpha(bc, 0.7f));
                DrawIcon(ui, bi, bx + 10.0f, by + 8.0f, 9.0f, bc);
                k_.TextMid(bx + 17.0f, by + 8.0f, buf, p.text_primary, type::k2xs, Face::Bold);
            }
            // load bar along the top edge of the tile for components with finite capacity
            float util = sc2.Utilization(engine_.NowMs());
            if (sc2.Capacity() > 0.0f && (util > 0.02f || sc2.backlog > 0.5)) {
                float u = k_.Anim(Id("util", n.id), std::min(util, 1.2f), 10.0f);
                UiColor uc = u < 0.6f ? p.success : u < 0.9f ? p.warning : p.danger;
                float bw2 = r.w - 20.0f * z;
                ui.DrawRoundedRect(r.x + 10.0f * z, r.y + 6.0f * z, bw2, 3.0f * z, 1.5f * z, theme::WithAlpha(p.surface_alt, 0.9f));
                ui.DrawRoundedRect(r.x + 10.0f * z, r.y + 6.0f * z, std::max(2.0f, bw2 * std::min(1.0f, u)), 3.0f * z, 1.5f * z, uc);
            }
            if (sc2.compromised) ui.DrawRoundedRectOutline(r.x - 2.0f, r.y - 2.0f, r.w + 4.0f, r.h + 4.0f, 18.0f * z, 2.0f, theme::WithAlpha(p.danger, 0.55f + 0.35f * std::sin(static_cast<float>(now_) * 6.0f)));
        }

        // Label
        if (z > 0.45f) {
            if (rename_node_ == n.id) {
                int fid = Id("rename_node");
                k_.Focus(fid, n.label);
                GraphNode* mn = m_.FindNode(n.id);
                float fw = 170.0f;
                float fx = r.x + r.w * 0.5f - fw * 0.5f;
                k_.Field(fid, fx, r.B() + 8.0f * z, fw, 28.0f, mn->label, "Name");
                if (k_.enter_pressed || k_.escape_pressed || k_.focus_id != fid) {
                    if (k_.escape_pressed) mn->label = rename_backup_;
                    if (k_.focus_id == fid) k_.Blur();
                    rename_node_ = -1;
                    MarkDirty();
                }
            } else {
                std::string lab = k_.Fit(n.label, 150.0f * std::max(z, 0.7f), type::kSm, Face::Bold);
                float ly = r.B() + 14.0f * z + 3.0f;
                float tw = k_.Measure(lab, type::kSm, Face::Bold);
                ui.DrawRoundedRect(r.x + r.w * 0.5f - tw * 0.5f - 6.0f, ly - 9.0f, tw + 12.0f, 18.0f, 6.0f, theme::WithAlpha(p.canvas, 0.78f));
                k_.TextCenter(r.x + r.w * 0.5f, ly, lab, p.text_primary, type::kSm, Face::Bold);
                if (z > 0.8f) k_.TextCenter(r.x + r.w * 0.5f, ly + 16.0f, sim::NodeKindLabel(kind), p.text_faint, type::kXs);
            }
        }

        // Connection ports
        float port_a = k_.Anim(Id("ports", n.id), (hov || (sel && sel_.size() == 1) || connecting) && z > 0.4f ? 1.0f : 0.0f, 20.0f);
        if (port_a > 0.02f) {
            float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
            Vec2 pts[4] = {{r.R(), cy}, {cx, r.B()}, {r.x, cy}, {cx, r.y}};
            for (int s = 0; s < 4; ++s) {
                bool ph = std::hypot(k_.in.mouse_x - pts[s].x, k_.in.mouse_y - pts[s].y) < 10.0f;
                float pr = (4.2f + (ph ? 2.0f : 0.0f)) * std::max(z, 0.8f) * port_a;
                ui.DrawCircle(pts[s].x, pts[s].y, pr + 2.0f, p.canvas);
                ui.DrawCircle(pts[s].x, pts[s].y, pr, ph ? p.accent : LerpColor(p.border, p.accent_text, 0.7f));
                if (ph) ui.DrawShadow(pts[s].x - pr, pts[s].y - pr, pr * 2, pr * 2, pr, 6.0f, 0, 0, theme::WithAlpha(p.accent, 0.6f));
            }
        }
    }
}

void AppCore::DrawFx() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float z = zoom_.value;
    for (const Fx& f : fx_) {
        const GraphNode* n = m_.FindNode(f.node);
        if (!n) continue;
        Rect r = NodeRect(*n);
        float t = std::clamp(f.age / (f.kind >= 2 ? 0.9f : 0.6f), 0.0f, 1.0f);
        float e = EaseOutCubic(t);
        UiColor c = f.kind == 0 ? p.success : f.kind == 1 ? p.danger : f.kind == 2 ? p.danger : p.success;
        float grow = (6.0f + 18.0f * e) * z;
        float a = (1.0f - t) * (f.kind == 0 ? 0.55f : 0.85f);
        ui.DrawRoundedRectOutline(r.x - grow, r.y - grow, r.w + grow * 2, r.h + grow * 2, 17.0f * z + grow, 2.0f, theme::WithAlpha(c, a));
        if (f.kind == 1) {  // failed: a small "x" floats up
            float cx = r.x + r.w * 0.5f, cy = r.y - 6.0f * z - 18.0f * e * z;
            float s = 5.0f;
            ui.DrawLine(cx - s, cy - s, cx + s, cy + s, 2.2f, theme::WithAlpha(p.danger, 1.0f - t));
            ui.DrawLine(cx + s, cy - s, cx - s, cy + s, 2.2f, theme::WithAlpha(p.danger, 1.0f - t));
        }
    }
}

void AppCore::DrawMinimap(const Rect& r) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    ui.DrawShadow(r.x, r.y, r.w, r.h, 12.0f, 14.0f, 0, 5, p.shadow);
    ui.DrawRoundedRect(r.x, r.y, r.w, r.h, 12.0f, theme::WithAlpha(p.surface, 0.94f));
    ui.DrawRoundedRectOutline(r.x, r.y, r.w, r.h, 12.0f, 1.0f, p.border_soft);
    if (m_.nodes.empty()) return;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (auto& n : m_.nodes) {
        minx = std::min(minx, n.x - kNodeHalf); maxx = std::max(maxx, n.x + kNodeHalf);
        miny = std::min(miny, n.y - kNodeHalf); maxy = std::max(maxy, n.y + kNodeHalf);
    }
    // Include the viewport so the minimap always shows where you are.
    Vec2 vtl = ToWorld(L_.canvas.x, L_.canvas.y), vbr = ToWorld(L_.canvas.R(), L_.canvas.B());
    minx = std::min(minx, vtl.x); miny = std::min(miny, vtl.y);
    maxx = std::max(maxx, vbr.x); maxy = std::max(maxy, vbr.y);
    float pad = 10.0f;
    float sw = r.w - pad * 2, sh = r.h - pad * 2;
    float sc = std::min(sw / (maxx - minx), sh / (maxy - miny));
    float ox = r.x + pad + (sw - (maxx - minx) * sc) * 0.5f, oy = r.y + pad + (sh - (maxy - miny) * sc) * 0.5f;
    auto mp = [&](float wx, float wy) { return Vec2{ox + (wx - minx) * sc, oy + (wy - miny) * sc}; };
    ui.PushScissor(r.x, r.y, r.w, r.h);
    for (auto& e : m_.edges) {
        const GraphNode* a = m_.FindNode(e.from_id);
        const GraphNode* b = m_.FindNode(e.to_id);
        if (!a || !b) continue;
        Vec2 pa = mp(a->x, a->y), pb = mp(b->x, b->y);
        ui.DrawLine(pa.x, pa.y, pb.x, pb.y, 1.0f, theme::WithAlpha(p.text_faint, 0.6f));
    }
    for (auto& n : m_.nodes) {
        Vec2 c = mp(n.x, n.y);
        float h = kNodeHalf * sc;
        ui.DrawRoundedRect(c.x - h, c.y - h, h * 2, h * 2, std::max(1.5f, h * 0.4f), IsSelected(n.id) ? p.accent : theme::WithAlpha(KindColor(m_.KindOf(n.id)), 0.9f));
    }
    Vec2 a = mp(vtl.x, vtl.y), b = mp(vbr.x, vbr.y);
    ui.DrawRoundedRect(a.x, a.y, b.x - a.x, b.y - a.y, 3.0f, theme::WithAlpha(p.accent, 0.10f));
    ui.DrawRoundedRectOutline(a.x, a.y, b.x - a.x, b.y - a.y, 3.0f, 1.4f, p.accent);
    ui.PopScissor();

    // Click / drag to navigate.
    bool inside = r.Contains(k_.in.mouse_x, k_.in.mouse_y);
    if ((inside && k_.in.pressed && drag_.kind == DragKind::None) || drag_.kind == DragKind::Minimap) {
        if (k_.in.pressed) { drag_ = Drag(); drag_.kind = DragKind::Minimap; }
        if (k_.in.mouse_down && drag_.kind == DragKind::Minimap) {
            float wx = minx + (k_.in.mouse_x - ox) / sc, wy = miny + (k_.in.mouse_y - oy) / sc;
            pan_x_.SnapTo(-wx * zoom_.value);
            pan_y_.SnapTo(-wy * zoom_.value);
        }
    }
}

void AppCore::DrawEmptyState() {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const Rect& cv = L_.canvas;
    float w = 420.0f, h = 232.0f;
    float x = cv.x + (cv.w - w) * 0.5f, y = cv.y + (cv.h - h) * 0.5f - 10.0f;
    k_.Card(x, y, w, h, 18.0f, theme::WithAlpha(p.surface, 0.96f), p.border_soft, true);
    DrawIcon(ui, Icon::Layers, x + w * 0.5f, y + 46.0f, 32.0f, p.accent_text);
    k_.TextCenter(x + w * 0.5f, y + 86.0f, "Design a distributed system", p.text_primary, type::kMd, Face::Bold);
    k_.TextCenter(x + w * 0.5f, y + 112.0f, "Drag components from the left, or double-click the canvas.", p.text_muted, type::kSm);
    k_.TextCenter(x + w * 0.5f, y + 130.0f, "Drag from a component's edge dots to connect them.", p.text_muted, type::kSm);
    if (k_.Button(Id("empty_tpl"), x + w * 0.5f - 150.0f, y + 164.0f, 142.0f, 36.0f, "Use a template", BtnStyle::Primary, static_cast<int>(Icon::Sparkle)))
        OpenModal(Modal::Templates);
    if (k_.Button(Id("empty_add"), x + w * 0.5f + 8.0f, y + 164.0f, 142.0f, 36.0f, "Add component", BtnStyle::Secondary, static_cast<int>(Icon::Plus))) {
        Vec2 c = ToWorld(cv.x + cv.w * 0.5f, cv.y + cv.h * 0.5f);
        OpenQuickAdd(cv.x + cv.w * 0.5f - 60.0f, cv.y + cv.h * 0.5f + 100.0f, -1);
        (void)c;
    }
}

void AppCore::DrawCanvasOverlays() {
    const auto& p = *pal_;
    const Rect& cv = L_.canvas;

    // Tool pill (top-left)
    {
        float w = 4 * 34.0f + 14.0f + 8.0f, h = 40.0f;
        Rect r{cv.x + 14.0f, cv.y + 14.0f, w, h};
        canvas_controls_tools_ = r;
        k_.Card(r.x, r.y, r.w, r.h, 12.0f, theme::WithAlpha(p.surface, 0.95f), p.border_soft, true);
        float x = r.x + 5.0f, y = r.y + 4.0f;
        if (k_.IconButton(Id("tool_sel"), x, y, 32.0f, Icon::Cursor, "Select  (V)", tool_ == Tool::Select)) tool_ = Tool::Select;
        x += 34.0f;
        if (k_.IconButton(Id("tool_pan"), x, y, 32.0f, Icon::Hand, "Pan  (H)", tool_ == Tool::Pan)) tool_ = Tool::Pan;
        x += 36.0f;
        k_.VLine(x - 1.0f, r.y + 9.0f, r.h - 18.0f, p.border_soft);
        x += 3.0f;
        if (k_.IconButton(Id("tool_undo"), x, y, 32.0f, Icon::Undo, "Undo  (Ctrl+Z)", false, !undo_.empty())) Undo();
        x += 34.0f;
        if (k_.IconButton(Id("tool_redo"), x, y, 32.0f, Icon::Redo, "Redo  (Ctrl+Shift+Z)", false, !redo_.empty())) Redo();
    }
    // Zoom controls (bottom-left)
    {
        float w = 140.0f, h = 38.0f;
        Rect r{cv.x + 14.0f, cv.B() - h - 14.0f, w, h};
        canvas_controls_zoom_ = r;
        k_.Card(r.x, r.y, r.w, r.h, 12.0f, theme::WithAlpha(p.surface, 0.95f), p.border_soft, true);
        if (k_.IconButton(Id("z_out"), r.x + 4.0f, r.y + 3.0f, 32.0f, Icon::Minus, "Zoom out")) ZoomAt(cv.x + cv.w * 0.5f, cv.y + cv.h * 0.5f, 0.8f);
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(zoom_.value * 100.0f)));
        bool hov = k_.Over(r.x + 36.0f, r.y, 68.0f, r.h);
        k_.TextCenter(r.x + 70.0f, r.y + h * 0.5f, buf, hov ? p.text_primary : p.text_muted, type::kSm, Face::Bold);
        if (hov && k_.in.clicked) FitView(true);
        k_.Tooltip(Id("z_pct"), hov, "Fit to view  (F)", r.x + 36.0f, r.y, 68.0f, r.h);
        if (k_.IconButton(Id("z_in"), r.x + w - 36.0f, r.y + 3.0f, 32.0f, Icon::Plus, "Zoom in")) ZoomAt(cv.x + cv.w * 0.5f, cv.y + cv.h * 0.5f, 1.25f);
    }
    // Minimap (bottom-right)
    if (minimap_ && !m_.nodes.empty() && cv.w > 520.0f && cv.h > 330.0f) {
        Rect r{cv.R() - 190.0f - 14.0f, cv.B() - 124.0f - 14.0f, 190.0f, 124.0f};
        canvas_minimap_ = r;
        DrawMinimap(r);
    } else {
        canvas_minimap_ = {};
    }

    // Context hints
    if (drag_.kind == DragKind::Connect) {
        float w = 270.0f;
        k_.Card(cv.x + cv.w * 0.5f - w * 0.5f, cv.y + 14.0f, w, 30.0f, 15.0f, theme::WithAlpha(p.surface, 0.96f), p.border, true);
        k_.TextCenter(cv.x + cv.w * 0.5f, cv.y + 29.0f, "Drop on a component to connect  -  Esc cancels", p.text_muted, type::kSm);
    } else if (tool_ == Tool::Pan) {
        k_.Chip(cv.x + cv.w * 0.5f - 60.0f, cv.y + 30.0f, "Pan tool  -  V to select", theme::WithAlpha(p.surface, 0.95f), p.text_muted, type::kSm, Face::Regular, 12.0f, 26.0f);
    }
    if (m_.nodes.empty()) DrawEmptyState();
}

// ======================================================================================================
// Frame entry
// ======================================================================================================

void AppCore::DrawCanvas(float dt) {
    UiRenderer& ui = *ui_;
    const Rect& cv = L_.canvas;
    ui.PushScissor(cv.x, cv.y, cv.w, cv.h);
    DrawGrid();
    ComputeEdgeGeometry();
    // Interaction runs first so hover / selection are current for drawing.
    CanvasInput(dt);
    DrawGroups();
    DrawEdges();

    // Connection being dragged
    if (drag_.kind == DragKind::Connect) {
        const GraphNode* src = m_.FindNode(drag_.id);
        if (src) {
            Rect r = NodeRect(*src);
            float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
            Vec2 a[4] = {{r.R(), cy}, {cx, r.B()}, {r.x, cy}, {cx, r.y}};
            Vec2 start = a[drag_.id >= 0 ? static_cast<int>(drag_.pan_x0) : 0];
            int side = static_cast<int>(drag_.pan_x0);
            Vec2 end{k_.in.mouse_x, k_.in.mouse_y};
            if (connect_target_ >= 0) {
                if (const GraphNode* t = m_.FindNode(connect_target_)) {
                    Rect tr = NodeRect(*t);
                    end = {tr.x + tr.w * 0.5f, tr.y + tr.h * 0.5f};
                    // Aim at the tile edge facing the source
                    float dx = end.x - start.x, dy = end.y - start.y;
                    if (std::fabs(dx) > std::fabs(dy)) end = {dx > 0 ? tr.x : tr.R(), end.y};
                    else end = {end.x, dy > 0 ? tr.y : tr.B()};
                }
            }
            Vec2 na = kNormals[side];
            float k = std::clamp(Dist(start, end) * 0.4f, 24.0f, 120.0f);
            Vec2 pp[4] = {start, {start.x + na.x * k, start.y + na.y * k}, {end.x - na.x * k * 0.0f, end.y}, end};
            // Control point 2 leans toward the source so the tail enters smoothly.
            pp[2] = {end.x - (end.x - start.x) * 0.25f, end.y - (end.y - start.y) * 0.25f};
            Vec2 prev = start;
            UiColor col = connect_target_ >= 0 ? pal_->success : pal_->accent;
            for (int i = 1; i <= 24; ++i) {
                Vec2 q = Bezier(pp, i / 24.0f);
                if (i % 2 == 1) ui.DrawLine(prev.x, prev.y, q.x, q.y, 2.4f, col);
                prev = q;
            }
            ui.DrawCircle(end.x, end.y, 5.0f, col);
        }
    }

    DrawPulses();
    DrawNodes();
    DrawFx();
    if (drag_.kind == DragKind::Marquee && drag_.moved) {
        float x0 = std::min(drag_.sx, k_.in.mouse_x), y0 = std::min(drag_.sy, k_.in.mouse_y);
        float x1 = std::max(drag_.sx, k_.in.mouse_x), y1 = std::max(drag_.sy, k_.in.mouse_y);
        ui.DrawRoundedRect(x0, y0, x1 - x0, y1 - y0, 4.0f, theme::WithAlpha(pal_->accent, 0.10f));
        ui.DrawRoundedRectOutline(x0, y0, x1 - x0, y1 - y0, 4.0f, 1.2f, theme::WithAlpha(pal_->accent, 0.85f));
    }
    DrawCanvasOverlays();
    ui.PopScissor();
    // Hairline between the canvas and the dock / panels is drawn by those panes.
}

// ======================================================================================================
// Interaction
// ======================================================================================================

void AppCore::CanvasInput(float dt) {
    (void)dt;
    const UiInput& in = k_.in;
    const Rect& cv = L_.canvas;
    const float mx = in.mouse_x, my = in.mouse_y;
    const bool inside = cv.Contains(mx, my);
    const bool over_ctrl = canvas_controls_tools_.Contains(mx, my) || canvas_controls_zoom_.Contains(mx, my) ||
                           (canvas_minimap_.w > 0 && canvas_minimap_.Contains(mx, my));
    canvas_hot_ = inside && !over_ctrl;

    // ---- hover ---------------------------------------------------------------------------------------
    hover_node_ = hover_group_ = -1;
    hover_edge_a_ = hover_edge_b_ = -1;
    hover_port_node_ = -1;
    if (canvas_hot_ && (drag_.kind == DragKind::None || drag_.kind == DragKind::Connect)) {
        hover_node_ = HitNode(mx, my);
        if (hover_node_ < 0) {
            int side;
            int pn = HitPort(mx, my, &side);
            if (pn >= 0) hover_node_ = pn;  // keep ports of a hovered tile alive while the cursor is on the dot
        }
        if (hover_node_ < 0) {
            int a, b;
            if (HitEdge(mx, my, &a, &b)) { hover_edge_a_ = a; hover_edge_b_ = b; }
        }
        if (hover_node_ < 0 && hover_edge_a_ < 0) hover_group_ = HitGroupHeader(mx, my);
    }
    if (drag_.kind == DragKind::Connect) {
        connect_target_ = -1;
        int h = HitNode(mx, my);
        if (h >= 0 && h != drag_.id) connect_target_ = h;
    }

    // ---- scroll: two-finger scrolling pans (like any page); Ctrl+scroll / pinch zooms ----------------------
    // "Mouse wheel zooms" in Settings swaps this for plain mice, where Shift+wheel pans instead.
    if (canvas_hot_ && (in.wheel != 0.0f || in.wheel_x != 0.0f)) {
        const bool zoom = wheel_zooms_ ? !in.ctrl : in.ctrl;
        if (zoom) {
            float d = in.wheel != 0.0f ? in.wheel : 0.0f;
            ZoomAt(mx, my, std::pow(in.ctrl ? 1.22f : 1.14f, d));
        } else if (wheel_zooms_ && in.shift) {
            pan_x_.SnapTo(pan_x_.value + (in.wheel_x != 0.0f ? in.wheel_x : in.wheel) * 48.0f);
        } else {
            pan_x_.SnapTo(pan_x_.value + in.wheel_x * 48.0f);
            pan_y_.SnapTo(pan_y_.value + in.wheel * 48.0f);
        }
    }

    // ---- start of a drag --------------------------------------------------------------------------------
    if (canvas_hot_ && drag_.kind == DragKind::None) {
        if (in.middle_down) {
            drag_ = Drag();
            drag_.kind = DragKind::Pan;
            drag_.sx = mx; drag_.sy = my; drag_.pan_x0 = pan_x_.value; drag_.pan_y0 = pan_y_.value;
        } else if (in.pressed) {
            if (rename_node_ >= 0 || rename_group_ >= 0) {
                // Clicking elsewhere ends an inline rename (the field's own blur handles commit).
            }
            drag_ = Drag();
            drag_.sx = mx; drag_.sy = my;
            Vec2 w = ToWorld(mx, my);
            drag_.wx = w.x; drag_.wy = w.y;
            if (tool_ == Tool::Pan) {
                drag_.kind = DragKind::Pan;
                drag_.pan_x0 = pan_x_.value; drag_.pan_y0 = pan_y_.value;
            } else {
                int side = 0;
                int port_node = HitPort(mx, my, &side);
                int node = port_node < 0 ? HitNode(mx, my) : -1;
                if (port_node >= 0) {
                    drag_.kind = DragKind::Connect;
                    drag_.id = port_node;
                    drag_.pan_x0 = static_cast<float>(side);  // (re)used to remember the starting side
                } else if (node >= 0) {
                    if (in.click_count >= 2) {
                        SelectNode(node, false);
                        rename_node_ = node;
                        rename_backup_ = m_.FindNode(node)->label;
                        PushUndo();
                        drag_ = Drag();
                    } else {
                        if (in.shift) SelectNode(node, true);
                        else if (!IsSelected(node)) SelectNode(node, false);
                        else { sel_edge_a_ = sel_edge_b_ = -1; sel_group_ = -1; }
                        drag_.kind = DragKind::Node;
                        drag_.id = node;
                        for (int id : sel_) if (const GraphNode* n = m_.FindNode(id)) drag_.starts.push_back({id, {n->x, n->y}});
                    }
                } else {
                    int a, b, gh = HitGroupHeader(mx, my);
                    if (HitEdge(mx, my, &a, &b)) {
                        sel_.clear(); sel_group_ = -1;
                        sel_edge_a_ = a; sel_edge_b_ = b;
                        drag_ = Drag();
                        if (in.click_count >= 2) {}
                    } else if (gh >= 0) {
                        if (in.click_count >= 2) {
                            sel_group_ = gh; sel_.clear();
                            rename_group_ = gh;
                            rename_backup_ = m_.FindGroup(gh)->label;
                            PushUndo();
                            drag_ = Drag();
                        } else {
                            sel_group_ = gh; sel_.clear(); sel_edge_a_ = sel_edge_b_ = -1;
                            drag_.kind = DragKind::Group;
                            drag_.id = gh;
                            if (NodeGroup* g = m_.FindGroup(gh))
                                for (int id : g->member_ids) if (const GraphNode* n = m_.FindNode(id)) drag_.starts.push_back({id, {n->x, n->y}});
                        }
                    } else if (in.click_count >= 2) {
                        OpenQuickAdd(mx, my, -1);
                        drag_ = Drag();
                    } else {
                        drag_.kind = DragKind::Marquee;
                        drag_.additive = in.shift;
                        drag_.base_sel = sel_;
                    }
                }
            }
        } else if (in.right_pressed) {
            // handled on release below
        }
    }

    // ---- right click -> context menu ---------------------------------------------------------------------
    if (canvas_hot_ && in.right_clicked && drag_.kind == DragKind::None) {
        int node = HitNode(mx, my);
        int a, b;
        if (node >= 0) {
            if (!IsSelected(node)) SelectNode(node, false);
            OpenNodeMenu(node, mx, my);
        } else if (HitEdge(mx, my, &a, &b)) {
            sel_.clear(); sel_group_ = -1;
            sel_edge_a_ = a; sel_edge_b_ = b;
            OpenEdgeMenu(a, b, mx, my);
        } else {
            OpenCanvasMenu(mx, my);
        }
    }

    // ---- drag updates -------------------------------------------------------------------------------------
    const float moved_px = std::hypot(mx - drag_.sx, my - drag_.sy);
    switch (drag_.kind) {
        case DragKind::Pan:
            if (in.mouse_down || in.middle_down) {
                pan_x_.SnapTo(drag_.pan_x0 + (mx - drag_.sx));
                pan_y_.SnapTo(drag_.pan_y0 + (my - drag_.sy));
            }
            break;
        case DragKind::Node:
        case DragKind::Group:
            if (in.mouse_down) {
                if (!drag_.moved && moved_px > 3.0f) {
                    drag_.moved = true;
                    if (!drag_.pushed_undo) { PushUndo(); drag_.pushed_undo = true; }
                }
                if (drag_.moved) {
                    Vec2 w = ToWorld(mx, my);
                    float dx = w.x - drag_.wx, dy = w.y - drag_.wy;
                    if (snap_ && !drag_.starts.empty()) {
                        // Snap the anchor node, move the rest by the same snapped delta.
                        Vec2 first = drag_.starts.front().second;
                        for (auto& s : drag_.starts) if (s.first == drag_.id) first = s.second;
                        Vec2 snapped = SnapWorld({first.x + dx, first.y + dy});
                        dx = snapped.x - first.x; dy = snapped.y - first.y;
                    }
                    for (auto& s : drag_.starts)
                        if (GraphNode* n = m_.FindNode(s.first)) { n->x = s.second.x + dx; n->y = s.second.y + dy; }
                    // Edge-scroll: keep the dragged node in view
                    if (mx < cv.x + 24) pan_x_.SnapTo(pan_x_.value + 8.0f);
                    if (mx > cv.R() - 24) pan_x_.SnapTo(pan_x_.value - 8.0f);
                }
            }
            break;
        case DragKind::Marquee:
            if (in.mouse_down) {
                if (moved_px > 4.0f) drag_.moved = true;
                if (drag_.moved) {
                    float x0 = std::min(drag_.sx, mx), x1 = std::max(drag_.sx, mx);
                    float y0 = std::min(drag_.sy, my), y1 = std::max(drag_.sy, my);
                    std::vector<int> hit = drag_.additive ? drag_.base_sel : std::vector<int>();
                    for (const auto& n : m_.nodes) {
                        Rect r = NodeRect(n);
                        bool overlap = r.x < x1 && r.R() > x0 && r.y < y1 && r.B() > y0;
                        if (overlap && std::find(hit.begin(), hit.end(), n.id) == hit.end()) hit.push_back(n.id);
                    }
                    sel_ = hit;
                    sel_edge_a_ = sel_edge_b_ = -1;
                    sel_group_ = -1;
                }
            }
            break;
        default: break;
    }

    // ---- release --------------------------------------------------------------------------------------------
    if (drag_.kind != DragKind::None && drag_.kind != DragKind::PaletteItem && drag_.kind != DragKind::Dock &&
        !in.mouse_down && !in.middle_down) {
        switch (drag_.kind) {
            case DragKind::Node:
                if (!drag_.moved && !in.shift) {
                    // A click on one tile of a multi-selection selects just that one.
                    if (sel_.size() > 1) SelectNode(drag_.id, false);
                }
                break;
            case DragKind::Marquee:
                if (!drag_.moved && !drag_.additive) ClearSelection();
                break;
            case DragKind::Connect: {
                if (connect_target_ >= 0) {
                    PushUndo();
                    if (m_.AddEdge(drag_.id, connect_target_)) {
                        sel_.clear();
                        sel_edge_a_ = drag_.id; sel_edge_b_ = connect_target_;
                        const GraphNode* a = m_.FindNode(drag_.id);
                        const GraphNode* b = m_.FindNode(connect_target_);
                        ToastMsg("Connected " + a->label + " to " + b->label, 1);
                    } else {
                        undo_.pop_back();
                        ToastMsg("Those components are already connected", 2);
                    }
                } else if (moved_px > 24.0f && cv.Contains(mx, my)) {
                    OpenQuickAdd(mx, my, drag_.id);
                }
                break;
            }
            default: break;
        }
        connect_target_ = -1;
        drag_ = Drag();
    }

    // ---- dragging a palette item over the canvas ------------------------------------------------------------
    if (drag_.kind == DragKind::PaletteItem && in.released) {
        if (canvas_hot_ && drag_.moved) {
            Vec2 w = ToWorld(mx, my);
            AddNodeAt(static_cast<sim::NodeKind>(pal_drag_kind_), w.x, w.y);
        }
        drag_ = Drag();
        pal_drag_kind_ = -1;
    }
}

// ======================================================================================================
// Context menus
// ======================================================================================================

void AppCore::OpenCanvasMenu(float sx, float sy) {
    std::vector<MenuItem> items;
    MenuItem h; h.header = true; h.label = "Add component here";
    items.push_back(h);
    Vec2 w = ToWorld(sx, sy);
    for (int k = 0; k < sim::kNodeKindCount; ++k) {
        sim::NodeKind kind = static_cast<sim::NodeKind>(k);
        MenuItem it;
        it.label = sim::NodeKindLabel(kind);
        it.hint = KindBlurb(kind);
        it.swatch = KindColor(kind);
        it.run = [this, kind, w]() { AddNodeAt(kind, w.x, w.y); };
        items.push_back(it);
    }
    MenuItem sep; sep.separator = true; items.push_back(sep);
    MenuItem a; a.label = "Select all"; a.hint = "Ctrl+A"; a.has_icon = true; a.icon = Icon::Cursor; a.run = [this]() { SelectAll(); }; items.push_back(a);
    MenuItem f; f.label = "Fit to view"; f.hint = "F"; f.has_icon = true; f.icon = Icon::Fit; f.run = [this]() { FitView(true); }; items.push_back(f);
    OpenMenu(sx, sy, items);
}

void AppCore::OpenQuickAdd(float sx, float sy, int connect_from) {
    std::vector<MenuItem> items;
    MenuItem h; h.header = true; h.label = connect_from >= 0 ? "Add and connect" : "Add component";
    items.push_back(h);
    Vec2 w = ToWorld(sx, sy);
    for (int k = 0; k < sim::kNodeKindCount; ++k) {
        sim::NodeKind kind = static_cast<sim::NodeKind>(k);
        MenuItem it;
        it.label = sim::NodeKindLabel(kind);
        it.hint = KindBlurb(kind);
        it.swatch = KindColor(kind);
        it.run = [this, kind, w, connect_from]() {
            int id = AddNodeAt(kind, w.x, w.y);
            if (connect_from >= 0 && m_.FindNode(connect_from)) m_.AddEdge(connect_from, id);
        };
        items.push_back(it);
    }
    OpenMenu(sx, sy, items);
}

void AppCore::OpenNodeMenu(int id, float sx, float sy) {
    std::vector<MenuItem> items;
    const GraphNode* n = m_.FindNode(id);
    if (!n) return;
    bool multi = sel_.size() > 1;
    MenuItem h; h.header = true; h.label = multi ? std::to_string(sel_.size()) + " components" : n->label; items.push_back(h);
    auto add = [&](const char* label, const char* hint, Icon icon, std::function<void()> fn, bool danger = false, bool enabled = true) {
        MenuItem it; it.label = label; it.hint = hint; it.icon = icon; it.has_icon = true; it.run = std::move(fn); it.danger = danger; it.enabled = enabled;
        items.push_back(it);
    };
    add("Send test message", "T", Icon::Send, [this]() { SendFromSelection(); });
    auto sit = m_.sim_nodes.find(id);
    bool crashed = sit != m_.sim_nodes.end() && sit->second.status != sim::NodeStatus::Running;
    add(crashed ? "Restart" : "Crash", "X", Icon::Power, [this]() { CrashSelection(); }, !crashed);
    MenuItem sep; sep.separator = true; items.push_back(sep);
    if (!multi) add("Rename", "F2", Icon::File, [this, id]() { rename_node_ = id; rename_backup_ = m_.FindNode(id) ? m_.FindNode(id)->label : ""; PushUndo(); });
    add("Duplicate", "Ctrl+Shift+D", Icon::Copy, [this]() { DuplicateSelection(); });
    if (multi) add("Group selection", "Ctrl+G", Icon::Layers, [this]() { GroupSelection(); });
    if (m_.GroupContaining(id)) add("Remove from group", "Ctrl+Shift+G", Icon::Ungroup, [this]() { UngroupSelection(); });
    items.push_back(sep);
    add("Delete", "Del", Icon::Trash, [this]() { DeleteSelection(); }, true);
    OpenMenu(sx, sy, items);
}

void AppCore::OpenEdgeMenu(int a, int b, float sx, float sy) {
    std::vector<MenuItem> items;
    const GraphNode* na = m_.FindNode(a);
    const GraphNode* nb = m_.FindNode(b);
    MenuItem h; h.header = true; h.label = (na ? na->label : "?") + std::string("  >  ") + (nb ? nb->label : "?"); items.push_back(h);
    auto add = [&](const char* label, const char* hint, Icon icon, std::function<void()> fn, bool danger = false) {
        MenuItem it; it.label = label; it.hint = hint; it.icon = icon; it.has_icon = true; it.run = std::move(fn); it.danger = danger;
        items.push_back(it);
    };
    add("Send test message along it", "", Icon::Send, [this, a, b]() {
        SendHop(a, b, "probe", sim::MsgMeta(), true);
        SetRunning(true);
    });
    add("Reverse direction", "", Icon::Redo, [this, a, b]() {
        if (m_.HasEdge(b, a)) { ToastMsg("A connection in the other direction already exists", 2); return; }
        PushUndo();
        for (auto& e : m_.edges) if (e.from_id == a && e.to_id == b) { e.from_id = b; e.to_id = a; }
        auto it = m_.sim_edges.find(EdgeKey(a, b));
        if (it != m_.sim_edges.end()) { SimEdgeConfig c = it->second; m_.sim_edges.erase(it); m_.sim_edges[EdgeKey(b, a)] = c; }
        sel_edge_a_ = b; sel_edge_b_ = a;
    });
    MenuItem sep; sep.separator = true; items.push_back(sep);
    add("Delete connection", "Del", Icon::Trash, [this]() { DeleteSelection(); }, true);
    OpenMenu(sx, sy, items);
}

}  // namespace homeorhesis
