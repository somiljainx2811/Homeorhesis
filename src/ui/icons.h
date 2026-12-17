// icons.h - a small set of procedural line icons (no icon font, no image assets). Every icon is drawn on a
// 16x16 grid scaled to `size`, from anti-aliased capsule lines, arcs and circles, so they stay crisp at any
// scale and take their colour from the caller (themes, hover, disabled states all just work).

#ifndef HOMEORHESIS_UI_ICONS_H
#define HOMEORHESIS_UI_ICONS_H

#include <algorithm>
#include <cmath>

#include "sim/engine.h"
#include "ui/anim.h"
#include "ui/ui_renderer.h"

namespace homeorhesis {

enum class Icon {
    Play, Pause, Step, Reset, Save, Open, Gear, Search, Sun, Moon, Plus, Minus, Close, Check, Trash, Undo, Redo,
    Fit, Bolt, Link, Copy, ChevronDown, ChevronRight, ChevronLeft, ChevronUp, SidebarLeft, SidebarRight,
    PanelBottom, Send, Power, Layers, Record, Terminal, Chart, List, Help, Cursor, Hand, File, Activity, Clock,
    Command, Sparkle, Alert, Info, Upload, Grid, Map, Ungroup, Keyboard, Shield, Globe, Skull, Code, Image, Home, Edit,
};

namespace icons {

struct Pen {
    UiRenderer& ui;
    float cx, cy, k, w;
    UiColor c;
    float X(float x) const { return cx + (x - 8.0f) * k; }
    float Y(float y) const { return cy + (y - 8.0f) * k; }
    void L(float x1, float y1, float x2, float y2) const { ui.DrawLine(X(x1), Y(y1), X(x2), Y(y2), w, c); }
    void P(std::initializer_list<float> pts, bool close = false) const {
        const float* p = pts.begin();
        size_t n = pts.size() / 2;
        for (size_t i = 0; i + 1 < n; ++i) L(p[i * 2], p[i * 2 + 1], p[i * 2 + 2], p[i * 2 + 3]);
        if (close && n > 2) L(p[(n - 1) * 2], p[(n - 1) * 2 + 1], p[0], p[1]);
    }
    void Circle(float x, float y, float r) const { ui.DrawArc(X(x), Y(y), r * k, w, 0.0f, 2.0f * kPi, c); }
    void Dot(float x, float y, float r) const { ui.DrawCircle(X(x), Y(y), r * k, c); }
    void Arc(float x, float y, float r, float a0, float a1) const { ui.DrawArc(X(x), Y(y), r * k, w, a0, a1, c); }
    void Box(float x, float y, float bw, float bh, float r) const {
        ui.DrawRoundedRectOutline(X(x), Y(y), bw * k, bh * k, r * k, w, c);
    }
    void FillBox(float x, float y, float bw, float bh, float r) const { ui.DrawRoundedRect(X(x), Y(y), bw * k, bh * k, r * k, c); }
    void Tri(float x1, float y1, float x2, float y2, float x3, float y3) const {
        ui.DrawTriangle(X(x1), Y(y1), X(x2), Y(y2), X(x3), Y(y3), c);
    }
};

}  // namespace icons

inline void DrawIcon(UiRenderer& ui, Icon icon, float cx, float cy, float size, UiColor c) {
    const float k = size / 16.0f;
    icons::Pen p{ui, cx, cy, k, std::max(1.25f, 1.55f * k), c};
    switch (icon) {
        case Icon::Play:
            p.Tri(5.2f, 3.0f, 13.0f, 8.0f, 5.2f, 13.0f);
            p.P({5.2f, 3.0f, 13.0f, 8.0f, 5.2f, 13.0f}, true);
            break;
        case Icon::Pause:
            p.FillBox(4.0f, 3.0f, 3.0f, 10.0f, 1.2f);
            p.FillBox(9.0f, 3.0f, 3.0f, 10.0f, 1.2f);
            break;
        case Icon::Step:
            p.Tri(3.0f, 3.2f, 10.2f, 8.0f, 3.0f, 12.8f);
            p.P({3.0f, 3.2f, 10.2f, 8.0f, 3.0f, 12.8f}, true);
            p.L(12.8f, 3.2f, 12.8f, 12.8f);
            break;
        case Icon::Reset:
            p.Arc(8.0f, 8.4f, 5.0f, -1.9f, 3.4f);
            p.P({3.2f, 1.8f, 3.4f, 5.4f, 7.0f, 5.2f});
            break;
        case Icon::Save:
            p.L(8.0f, 2.5f, 8.0f, 10.0f);
            p.P({5.0f, 7.2f, 8.0f, 10.2f, 11.0f, 7.2f});
            p.P({3.0f, 11.0f, 3.0f, 13.5f, 13.0f, 13.5f, 13.0f, 11.0f});
            break;
        case Icon::Open:
            p.P({2.0f, 13.0f, 2.0f, 3.8f, 6.2f, 3.8f, 7.6f, 5.4f, 14.0f, 5.4f, 14.0f, 13.0f, 2.0f, 13.0f});
            break;
        case Icon::Gear:
            p.Circle(8.0f, 8.0f, 4.6f);
            p.Circle(8.0f, 8.0f, 1.7f);
            for (int i = 0; i < 8; ++i) {
                float a = kPi * 0.25f * static_cast<float>(i);
                p.L(8.0f + std::cos(a) * 4.8f, 8.0f + std::sin(a) * 4.8f, 8.0f + std::cos(a) * 6.5f, 8.0f + std::sin(a) * 6.5f);
            }
            break;
        case Icon::Search:
            p.Circle(7.0f, 7.0f, 4.4f);
            p.L(10.3f, 10.3f, 14.0f, 14.0f);
            break;
        case Icon::Sun:
            p.Circle(8.0f, 8.0f, 3.0f);
            for (int i = 0; i < 8; ++i) {
                float a = kPi * 0.25f * static_cast<float>(i);
                p.L(8.0f + std::cos(a) * 5.2f, 8.0f + std::sin(a) * 5.2f, 8.0f + std::cos(a) * 6.8f, 8.0f + std::sin(a) * 6.8f);
            }
            break;
        case Icon::Moon:
            p.Arc(8.0f, 8.0f, 5.6f, 0.75f, 5.55f);
            p.Arc(10.4f, 5.6f, 4.6f, 1.2f, 2.35f + 0.6f);
            break;
        case Icon::Plus:
            p.L(8.0f, 3.0f, 8.0f, 13.0f);
            p.L(3.0f, 8.0f, 13.0f, 8.0f);
            break;
        case Icon::Minus:
            p.L(3.0f, 8.0f, 13.0f, 8.0f);
            break;
        case Icon::Close:
            p.L(4.0f, 4.0f, 12.0f, 12.0f);
            p.L(12.0f, 4.0f, 4.0f, 12.0f);
            break;
        case Icon::Check:
            p.P({3.0f, 8.4f, 6.6f, 12.0f, 13.0f, 4.6f});
            break;
        case Icon::Trash:
            p.L(2.8f, 4.4f, 13.2f, 4.4f);
            p.P({6.2f, 4.4f, 6.2f, 2.6f, 9.8f, 2.6f, 9.8f, 4.4f});
            p.P({4.2f, 4.4f, 4.9f, 13.4f, 11.1f, 13.4f, 11.8f, 4.4f});
            p.L(6.7f, 6.6f, 6.9f, 11.4f);
            p.L(9.3f, 6.6f, 9.1f, 11.4f);
            break;
        case Icon::Undo:
            p.P({3.0f, 4.6f, 3.0f, 8.0f, 6.4f, 8.0f});
            p.Arc(8.6f, 9.2f, 4.6f, -3.1f, -0.1f);
            p.L(13.2f, 9.2f, 13.2f, 9.6f);
            break;
        case Icon::Redo:
            p.P({13.0f, 4.6f, 13.0f, 8.0f, 9.6f, 8.0f});
            p.Arc(7.4f, 9.2f, 4.6f, -3.04f, 0.0f);
            p.L(2.8f, 9.2f, 2.8f, 9.6f);
            break;
        case Icon::Fit:
            p.P({2.5f, 6.0f, 2.5f, 2.5f, 6.0f, 2.5f});
            p.P({10.0f, 2.5f, 13.5f, 2.5f, 13.5f, 6.0f});
            p.P({13.5f, 10.0f, 13.5f, 13.5f, 10.0f, 13.5f});
            p.P({6.0f, 13.5f, 2.5f, 13.5f, 2.5f, 10.0f});
            p.FillBox(6.0f, 6.0f, 4.0f, 4.0f, 1.0f);
            break;
        case Icon::Bolt:
            p.P({9.2f, 1.8f, 4.0f, 9.0f, 7.8f, 9.0f, 6.8f, 14.2f, 12.0f, 6.6f, 8.2f, 6.6f, 9.2f, 1.8f});
            break;
        case Icon::Link:
            p.Circle(4.6f, 11.4f, 2.4f);
            p.Circle(11.4f, 4.6f, 2.4f);
            p.L(6.3f, 9.7f, 9.7f, 6.3f);
            break;
        case Icon::Copy:
            p.Box(5.4f, 5.4f, 8.2f, 8.2f, 1.8f);
            p.P({3.8f, 10.4f, 3.0f, 10.4f, 2.4f, 9.8f, 2.4f, 3.0f, 3.0f, 2.4f, 9.8f, 2.4f, 10.4f, 3.0f, 10.4f, 3.8f});
            break;
        case Icon::ChevronDown: p.P({3.8f, 6.0f, 8.0f, 10.2f, 12.2f, 6.0f}); break;
        case Icon::ChevronUp: p.P({3.8f, 10.2f, 8.0f, 6.0f, 12.2f, 10.2f}); break;
        case Icon::ChevronRight: p.P({6.0f, 3.8f, 10.2f, 8.0f, 6.0f, 12.2f}); break;
        case Icon::ChevronLeft: p.P({10.0f, 3.8f, 5.8f, 8.0f, 10.0f, 12.2f}); break;
        case Icon::SidebarLeft:
            p.Box(2.0f, 3.0f, 12.0f, 10.0f, 2.2f);
            p.L(6.4f, 3.4f, 6.4f, 12.6f);
            break;
        case Icon::SidebarRight:
            p.Box(2.0f, 3.0f, 12.0f, 10.0f, 2.2f);
            p.L(9.6f, 3.4f, 9.6f, 12.6f);
            break;
        case Icon::PanelBottom:
            p.Box(2.0f, 3.0f, 12.0f, 10.0f, 2.2f);
            p.L(2.4f, 9.6f, 13.6f, 9.6f);
            break;
        case Icon::Send:
            p.P({2.2f, 7.6f, 13.8f, 2.4f, 9.6f, 13.8f, 7.8f, 8.8f, 2.2f, 7.6f});
            p.L(13.8f, 2.4f, 7.8f, 8.8f);
            break;
        case Icon::Power:
            p.Arc(8.0f, 8.6f, 5.0f, -2.2f, 5.35f);
            p.L(8.0f, 2.2f, 8.0f, 8.0f);
            break;
        case Icon::Layers:
            p.P({8.0f, 2.4f, 14.0f, 5.6f, 8.0f, 8.8f, 2.0f, 5.6f, 8.0f, 2.4f});
            p.P({2.4f, 8.4f, 8.0f, 11.4f, 13.6f, 8.4f});
            p.P({2.4f, 11.0f, 8.0f, 14.0f, 13.6f, 11.0f});
            break;
        case Icon::Record:
            p.Circle(8.0f, 8.0f, 5.4f);
            p.Dot(8.0f, 8.0f, 2.6f);
            break;
        case Icon::Terminal:
            p.Box(1.8f, 3.0f, 12.4f, 10.0f, 2.2f);
            p.P({4.6f, 6.4f, 7.0f, 8.4f, 4.6f, 10.4f});
            p.L(8.4f, 10.6f, 11.4f, 10.6f);
            break;
        case Icon::Chart:
            p.L(3.0f, 2.6f, 3.0f, 13.0f);
            p.L(3.0f, 13.0f, 13.6f, 13.0f);
            p.P({5.4f, 10.0f, 8.0f, 6.6f, 10.2f, 8.6f, 13.0f, 4.0f});
            break;
        case Icon::List:
            for (int i = 0; i < 3; ++i) {
                float y = 4.0f + 4.0f * static_cast<float>(i);
                p.Dot(3.4f, y, 0.9f);
                p.L(6.2f, y, 13.4f, y);
            }
            break;
        case Icon::Help:
            p.Circle(8.0f, 8.0f, 6.0f);
            p.Arc(8.0f, 6.4f, 1.9f, -3.3f, 0.9f);
            p.P({9.6f, 7.7f, 8.0f, 8.8f, 8.0f, 9.8f});
            p.Dot(8.0f, 11.9f, 0.7f);
            break;
        case Icon::Cursor:
            p.Tri(3.8f, 2.4f, 3.8f, 12.6f, 12.2f, 8.2f);
            p.P({3.8f, 2.4f, 3.8f, 12.6f, 6.4f, 9.9f, 8.4f, 14.0f, 10.0f, 13.2f, 8.0f, 9.0f, 11.8f, 8.6f, 3.8f, 2.4f});
            break;
        case Icon::Hand:
            p.P({5.0f, 8.4f, 5.0f, 3.6f});
            p.P({7.2f, 7.4f, 7.2f, 2.4f});
            p.P({9.4f, 7.4f, 9.4f, 3.0f});
            p.P({11.6f, 8.0f, 11.6f, 4.8f});
            p.P({5.0f, 8.4f, 3.4f, 7.2f, 2.8f, 8.4f, 5.6f, 12.6f, 8.0f, 14.0f, 10.6f, 13.2f, 11.6f, 8.0f});
            break;
        case Icon::File:
            p.P({3.6f, 2.2f, 9.4f, 2.2f, 12.6f, 5.4f, 12.6f, 13.8f, 3.6f, 13.8f, 3.6f, 2.2f});
            p.P({9.2f, 2.4f, 9.2f, 5.6f, 12.4f, 5.6f});
            break;
        case Icon::Activity:
            p.P({1.6f, 8.0f, 4.6f, 8.0f, 6.2f, 3.2f, 9.0f, 12.8f, 10.8f, 8.0f, 14.4f, 8.0f});
            break;
        case Icon::Clock:
            p.Circle(8.0f, 8.0f, 6.0f);
            p.P({8.0f, 4.4f, 8.0f, 8.0f, 10.6f, 9.6f});
            break;
        case Icon::Command:
            p.Box(5.0f, 5.0f, 6.0f, 6.0f, 0.5f);
            p.Circle(3.8f, 3.8f, 1.8f);
            p.Circle(12.2f, 3.8f, 1.8f);
            p.Circle(3.8f, 12.2f, 1.8f);
            p.Circle(12.2f, 12.2f, 1.8f);
            break;
        case Icon::Sparkle:
            p.P({8.0f, 1.8f, 9.4f, 6.6f, 14.2f, 8.0f, 9.4f, 9.4f, 8.0f, 14.2f, 6.6f, 9.4f, 1.8f, 8.0f, 6.6f, 6.6f, 8.0f, 1.8f});
            break;
        case Icon::Alert:
            p.P({8.0f, 2.2f, 14.2f, 13.0f, 1.8f, 13.0f, 8.0f, 2.2f});
            p.L(8.0f, 6.4f, 8.0f, 9.4f);
            p.Dot(8.0f, 11.3f, 0.7f);
            break;
        case Icon::Info:
            p.Circle(8.0f, 8.0f, 6.0f);
            p.L(8.0f, 7.2f, 8.0f, 11.2f);
            p.Dot(8.0f, 4.9f, 0.8f);
            break;
        case Icon::Upload:
            p.L(8.0f, 10.5f, 8.0f, 2.8f);
            p.P({5.0f, 5.6f, 8.0f, 2.6f, 11.0f, 5.6f});
            p.P({3.0f, 11.0f, 3.0f, 13.5f, 13.0f, 13.5f, 13.0f, 11.0f});
            break;
        case Icon::Grid:
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j) p.Box(2.6f + 6.0f * static_cast<float>(i), 2.6f + 6.0f * static_cast<float>(j), 4.8f, 4.8f, 1.2f);
            break;
        case Icon::Map:
            p.P({2.0f, 4.0f, 6.0f, 2.6f, 10.0f, 4.0f, 14.0f, 2.6f, 14.0f, 12.0f, 10.0f, 13.4f, 6.0f, 12.0f, 2.0f, 13.4f, 2.0f, 4.0f});
            p.L(6.0f, 2.6f, 6.0f, 12.0f);
            p.L(10.0f, 4.0f, 10.0f, 13.4f);
            break;
        case Icon::Ungroup:
            p.Box(2.0f, 2.0f, 12.0f, 12.0f, 2.4f);
            p.L(5.0f, 8.0f, 11.0f, 8.0f);
            break;
        case Icon::Keyboard:
            p.Box(1.6f, 3.6f, 12.8f, 8.8f, 2.0f);
            for (int i = 0; i < 4; ++i) p.Dot(4.2f + 2.6f * static_cast<float>(i), 6.6f, 0.55f);
            p.L(5.0f, 9.6f, 11.0f, 9.6f);
            break;
        case Icon::Shield:
            p.P({8.0f, 1.8f, 13.0f, 3.6f, 12.6f, 8.6f, 8.0f, 14.2f, 3.4f, 8.6f, 3.0f, 3.6f}, true);
            p.P({5.6f, 8.0f, 7.4f, 9.8f, 10.6f, 6.2f});
            break;
        case Icon::Globe:
            p.Circle(8.0f, 8.0f, 6.0f);
            p.L(2.0f, 8.0f, 14.0f, 8.0f);
            p.Box(5.6f, 2.0f, 4.8f, 12.0f, 2.4f);
            break;
        case Icon::Skull:
            p.Circle(8.0f, 7.0f, 5.0f);
            p.Box(5.8f, 11.0f, 4.4f, 3.4f, 1.0f);
            p.Dot(6.0f, 7.0f, 1.2f);
            p.Dot(10.0f, 7.0f, 1.2f);
            break;
        case Icon::Code:
            p.P({5.4f, 4.4f, 1.8f, 8.0f, 5.4f, 11.6f});
            p.P({10.6f, 4.4f, 14.2f, 8.0f, 10.6f, 11.6f});
            p.L(9.2f, 3.2f, 6.8f, 12.8f);
            break;
        case Icon::Image:
            p.Box(1.8f, 2.8f, 12.4f, 10.4f, 2.0f);
            p.Circle(5.6f, 6.4f, 1.3f);
            p.P({2.6f, 12.0f, 6.4f, 8.6f, 9.0f, 10.8f, 11.2f, 8.8f, 13.6f, 11.4f});
            break;
        case Icon::Home:
            p.P({2.0f, 7.6f, 8.0f, 2.4f, 14.0f, 7.6f});
            p.P({3.8f, 6.8f, 3.8f, 13.4f, 12.2f, 13.4f, 12.2f, 6.8f});
            p.P({6.6f, 13.4f, 6.6f, 9.4f, 9.4f, 9.4f, 9.4f, 13.4f});
            break;
        case Icon::Edit:
            p.P({2.6f, 13.4f, 3.2f, 10.2f, 10.8f, 2.6f, 13.4f, 5.2f, 5.8f, 12.8f}, true);
            p.L(9.2f, 4.2f, 11.8f, 6.8f);
            break;
    }
}

// The glyph for each component kind (also used on canvas nodes and in the palette). `r` is the icon's
// half-extent in px.
inline void DrawKindIcon(UiRenderer& ui, sim::NodeKind kind, float cx, float cy, float r, UiColor color) {
    float t = std::clamp(r * 0.11f, 1.3f, 3.0f);
    switch (kind) {
        case sim::NodeKind::Client: {
            float hw = r * 0.62f, hh = r * 0.42f, oy = -r * 0.14f;
            ui.DrawRoundedRectOutline(cx - hw, cy - hh + oy, hw * 2.0f, hh * 2.0f, r * 0.12f, t, color);
            ui.DrawLine(cx, cy + hh + oy, cx, cy + hh + oy + r * 0.26f, t, color);
            ui.DrawLine(cx - hw * 0.5f, cy + hh + oy + r * 0.26f, cx + hw * 0.5f, cy + hh + oy + r * 0.26f, t, color);
            break;
        }
        case sim::NodeKind::ApiGateway: {
            float hw = r * 0.34f, hh = r * 0.34f;
            ui.DrawRoundedRectOutline(cx - hw, cy - hh, hw * 2.0f, hh * 2.0f, r * 0.1f, t, color);
            for (float dir : {-1.0f, 1.0f}) {
                float x0 = cx + dir * (hw + r * 0.06f), x1 = cx + dir * (hw + r * 0.4f);
                ui.DrawLine(x0, cy, x1, cy, t, color);
                ui.DrawLine(x1 - dir * r * 0.15f, cy - r * 0.15f, x1, cy, t, color);
                ui.DrawLine(x1 - dir * r * 0.15f, cy + r * 0.15f, x1, cy, t, color);
            }
            break;
        }
        case sim::NodeKind::LoadBalancer: {
            float top_y = cy - r * 0.46f, mid_y = cy - r * 0.04f, bot_y = cy + r * 0.46f;
            ui.DrawLine(cx, top_y, cx, mid_y, t, color);
            for (float dx : {-r * 0.5f, 0.0f, r * 0.5f}) {
                ui.DrawLine(cx, mid_y, cx + dx, bot_y, t, color);
                ui.DrawCircle(cx + dx, bot_y, t * 1.1f, color);
            }
            ui.DrawCircle(cx, top_y, t * 1.1f, color);
            break;
        }
        case sim::NodeKind::Service: {
            float rr = r * 0.34f;
            ui.DrawArc(cx, cy, rr, t, 0.0f, 2.0f * kPi, color);
            ui.DrawCircle(cx, cy, rr * 0.38f, color);
            for (int i = 0; i < 8; ++i) {
                float a = kPi * 0.25f * static_cast<float>(i);
                ui.DrawLine(cx + std::cos(a) * rr * 1.1f, cy + std::sin(a) * rr * 1.1f, cx + std::cos(a) * rr * 1.65f,
                            cy + std::sin(a) * rr * 1.65f, t * 1.5f, color);
            }
            break;
        }
        case sim::NodeKind::Worker: {
            float hw = r * 0.34f;
            ui.DrawRoundedRectOutline(cx - hw, cy - hw, hw * 2.0f, hw * 2.0f, r * 0.08f, t, color);
            ui.DrawRoundedRect(cx - hw * 0.42f, cy - hw * 0.42f, hw * 0.84f, hw * 0.84f, r * 0.04f, color);
            for (float off : {-hw * 0.5f, hw * 0.5f}) {
                ui.DrawLine(cx + off, cy - hw, cx + off, cy - hw - r * 0.2f, t, color);
                ui.DrawLine(cx + off, cy + hw, cx + off, cy + hw + r * 0.2f, t, color);
                ui.DrawLine(cx - hw, cy + off, cx - hw - r * 0.2f, cy + off, t, color);
                ui.DrawLine(cx + hw, cy + off, cx + hw + r * 0.2f, cy + off, t, color);
            }
            break;
        }
        case sim::NodeKind::Database: {
            float hw = r * 0.46f, hh = r * 0.62f;
            float ey = r * 0.2f;
            ui.DrawLine(cx - hw, cy - hh + ey, cx - hw, cy + hh - ey, t, color);
            ui.DrawLine(cx + hw, cy - hh + ey, cx + hw, cy + hh - ey, t, color);
            ui.DrawRoundedRectOutline(cx - hw, cy - hh, hw * 2.0f, ey * 2.0f, ey, t, color);
            ui.DrawArc(cx, cy - hh * 0.2f - ey * 0.1f, hw, t, 0.15f, kPi - 0.15f, color);
            ui.DrawArc(cx, cy + hh * 0.45f - ey * 0.2f, hw, t, 0.15f, kPi - 0.15f, color);
            ui.DrawArc(cx, cy + hh - ey * 2.0f + ey, hw, t, 0.15f, kPi - 0.15f, color);
            break;
        }
        case sim::NodeKind::Cache: {
            float s = r * 0.55f;
            ui.DrawLine(cx + s * 0.25f, cy - s, cx - s * 0.45f, cy + s * 0.1f, t, color);
            ui.DrawLine(cx - s * 0.45f, cy + s * 0.1f, cx + s * 0.35f, cy + s * 0.1f, t, color);
            ui.DrawLine(cx + s * 0.35f, cy + s * 0.1f, cx - s * 0.25f, cy + s, t, color);
            break;
        }
        case sim::NodeKind::MessageQueue: {
            float b = r * 0.17f;
            for (float dx : {-r * 0.5f, 0.0f, r * 0.5f}) {
                ui.DrawRoundedRectOutline(cx + dx - b, cy - b, b * 2.0f, b * 2.0f, b * 0.35f, t, color);
            }
            ui.DrawLine(cx - r * 0.5f + b, cy, cx - b, cy, t * 0.8f, color);
            ui.DrawLine(cx + b, cy, cx + r * 0.5f - b, cy, t * 0.8f, color);
            ui.DrawLine(cx - r * 0.78f, cy, cx - r * 0.5f - b, cy, t * 0.8f, color);
            ui.DrawLine(cx + r * 0.5f + b, cy, cx + r * 0.78f, cy, t * 0.8f, color);
            break;
        }
        case sim::NodeKind::Firewall: {  // shield with a brick pattern
            float w = r * 0.62f, h = r * 0.74f;
            ui.DrawLine(cx, cy - h, cx + w, cy - h * 0.6f, t, color);
            ui.DrawLine(cx, cy - h, cx - w, cy - h * 0.6f, t, color);
            ui.DrawLine(cx + w, cy - h * 0.6f, cx + w * 0.9f, cy + h * 0.2f, t, color);
            ui.DrawLine(cx - w, cy - h * 0.6f, cx - w * 0.9f, cy + h * 0.2f, t, color);
            ui.DrawLine(cx + w * 0.9f, cy + h * 0.2f, cx, cy + h, t, color);
            ui.DrawLine(cx - w * 0.9f, cy + h * 0.2f, cx, cy + h, t, color);
            ui.DrawLine(cx - w * 0.75f, cy - h * 0.15f, cx + w * 0.75f, cy - h * 0.15f, t * 0.8f, color);
            ui.DrawLine(cx - w * 0.5f, cy + h * 0.35f, cx + w * 0.5f, cy + h * 0.35f, t * 0.8f, color);
            ui.DrawLine(cx, cy - h * 0.62f, cx, cy - h * 0.15f, t * 0.8f, color);
            ui.DrawLine(cx - w * 0.3f, cy - h * 0.15f, cx - w * 0.3f, cy + h * 0.35f, t * 0.8f, color);
            ui.DrawLine(cx + w * 0.3f, cy - h * 0.15f, cx + w * 0.3f, cy + h * 0.35f, t * 0.8f, color);
            break;
        }
        case sim::NodeKind::CDN: {  // globe
            float rr = r * 0.66f;
            ui.DrawArc(cx, cy, rr, t, 0.0f, 2.0f * kPi, color);
            ui.DrawLine(cx - rr, cy, cx + rr, cy, t * 0.8f, color);
            ui.DrawRoundedRectOutline(cx - rr * 0.42f, cy - rr, rr * 0.84f, rr * 2.0f, rr * 0.42f, t * 0.8f, color);
            break;
        }
        case sim::NodeKind::Attacker: {  // skull
            float rr = r * 0.52f;
            ui.DrawArc(cx, cy - r * 0.1f, rr, t, 0.0f, 2.0f * kPi, color);
            ui.DrawRoundedRectOutline(cx - rr * 0.55f, cy + rr * 0.55f, rr * 1.1f, rr * 0.8f, rr * 0.2f, t * 0.9f, color);
            ui.DrawCircle(cx - rr * 0.38f, cy - r * 0.1f, rr * 0.2f, color);
            ui.DrawCircle(cx + rr * 0.38f, cy - r * 0.1f, rr * 0.2f, color);
            break;
        }
    }
}

}  // namespace homeorhesis

#endif  // HOMEORHESIS_UI_ICONS_H
