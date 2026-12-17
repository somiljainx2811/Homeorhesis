// export.cpp - saves the architecture diagram as PNG / JPG / SVG.
//
// The diagram is first turned into a list of plain vector primitives (rounded rects, polylines, circles, triangles,
// text). Two back-ends consume that list: an SVG writer, and a small anti-aliased software rasteriser (signed
// distance fields + stb_truetype glyph bitmaps) whose output goes through stb_image_write. Because it never touches
// the GPU it works identically on every driver / wgpu-native version.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

#include "stb_truetype.h"
// stb_image_write is third-party code: keep its (harmless) initializer warnings out of our build log.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include "app/app.h"

namespace homeorhesis {

namespace {

struct Prim {
    enum Kind { Rect, Poly, Circle, Tri, Text } kind = Rect;
    float x = 0, y = 0, w = 0, h = 0, r = 0;  // rect / circle / text anchor
    std::vector<float> pts;                   // poly (x,y pairs) / tri (3 pairs)
    float stroke_w = 0;
    UiColor fill{0, 0, 0, 0}, stroke{0, 0, 0, 0};
    std::string text;
    float size = 12;
    int face = 0;      // 0 regular 1 bold 2 mono
    int align = 0;     // 0 left 1 centre 2 right
    bool dashed = false;
};

struct Scene {
    float w = 0, h = 0;
    UiColor bg;
    std::vector<Prim> prims;
};

UiColor A(UiColor c, float a) { c.a = a; return c; }

struct Font {
    std::vector<unsigned char> data;
    stbtt_fontinfo info;
    bool ok = false;
};

bool LoadFont(Font& f, const std::vector<std::string>& candidates) {
    for (const std::string& p : candidates) {
        std::ifstream in(p, std::ios::binary);
        if (!in) continue;
        f.data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (f.data.empty()) continue;
        int off = stbtt_GetFontOffsetForIndex(f.data.data(), 0);
        if (off >= 0 && stbtt_InitFont(&f.info, f.data.data(), off)) { f.ok = true; return true; }
    }
    return false;
}

struct Fonts {
    Font f[3];
    Fonts() {
        LoadFont(f[0], {"src/assets/fonts/Inter-Regular.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                        "/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf", "/usr/share/fonts/google-noto/NotoSans-Regular.ttf", "C:/Windows/Fonts/segoeui.ttf"});
        LoadFont(f[1], {"src/assets/fonts/Inter-SemiBold.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
                        "/usr/share/fonts/liberation-sans/LiberationSans-Bold.ttf", "C:/Windows/Fonts/segoeuib.ttf"});
        LoadFont(f[2], {"src/assets/fonts/JetBrainsMono-Regular.ttf", "/usr/share/fonts/dejavu-sans-mono-fonts/DejaVuSansMono.ttf",
                        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "C:/Windows/Fonts/consola.ttf"});
        if (!f[1].ok) f[1] = f[0];
        if (!f[2].ok) f[2] = f[0];
    }
};

float TextWidth(Fonts& fonts, const std::string& s, float size, int face) {
    Font& f = fonts.f[face];
    if (!f.ok) return static_cast<float>(s.size()) * size * 0.55f;
    float sc = stbtt_ScaleForPixelHeight(&f.info, size);
    float w = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f.info, static_cast<unsigned char>(s[i]), &adv, &lsb);
        w += adv * sc;
    }
    return w;
}

std::string Fit(Fonts& fonts, const std::string& s, float size, int face, float max_w) {
    if (TextWidth(fonts, s, size, face) <= max_w) return s;
    std::string t = s;
    while (!t.empty() && TextWidth(fonts, t + "...", size, face) > max_w) t.pop_back();
    return t + "...";
}

// ---- scene construction ---------------------------------------------------------------------------

void AddRect(Scene& s, float x, float y, float w, float h, float r, UiColor fill, UiColor stroke = {0, 0, 0, 0}, float sw = 0) {
    Prim p; p.kind = Prim::Rect; p.x = x; p.y = y; p.w = w; p.h = h; p.r = r; p.fill = fill; p.stroke = stroke; p.stroke_w = sw;
    s.prims.push_back(p);
}
void AddPoly(Scene& s, std::vector<float> pts, float w, UiColor c, bool dashed = false) {
    Prim p; p.kind = Prim::Poly; p.pts = std::move(pts); p.stroke_w = w; p.stroke = c; p.dashed = dashed;
    s.prims.push_back(p);
}
void AddCircle(Scene& s, float x, float y, float r, UiColor fill) {
    Prim p; p.kind = Prim::Circle; p.x = x; p.y = y; p.r = r; p.fill = fill;
    s.prims.push_back(p);
}
void AddTri(Scene& s, float x0, float y0, float x1, float y1, float x2, float y2, UiColor c) {
    Prim p; p.kind = Prim::Tri; p.pts = {x0, y0, x1, y1, x2, y2}; p.fill = c;
    s.prims.push_back(p);
}
void AddText(Scene& s, float x, float y, const std::string& t, float size, int face, int align, UiColor c) {
    Prim p; p.kind = Prim::Text; p.x = x; p.y = y; p.text = t; p.size = size; p.face = face; p.align = align; p.fill = c;
    s.prims.push_back(p);
}

// ---- SVG --------------------------------------------------------------------------------------------

std::string Esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else if (c == '"') o += "&quot;"; else o += c;
    }
    return o;
}
std::string Col(UiColor c) {
    char b[32];
    std::snprintf(b, sizeof(b), "#%02x%02x%02x", static_cast<int>(std::clamp(c.r, 0.0f, 1.0f) * 255 + 0.5f), static_cast<int>(std::clamp(c.g, 0.0f, 1.0f) * 255 + 0.5f),
                  static_cast<int>(std::clamp(c.b, 0.0f, 1.0f) * 255 + 0.5f));
    return b;
}
std::string Op(UiColor c) {
    char b[24];
    std::snprintf(b, sizeof(b), "%.3f", c.a);
    return b;
}

std::string ToSvg(const Scene& s, bool transparent) {
    std::ostringstream o;
    o << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << s.w << "\" height=\"" << s.h << "\" viewBox=\"0 0 " << s.w << " " << s.h << "\">\n";
    if (!transparent) o << "<rect width=\"100%\" height=\"100%\" fill=\"" << Col(s.bg) << "\"/>\n";
    for (const Prim& p : s.prims) {
        switch (p.kind) {
            case Prim::Rect:
                o << "<rect x=\"" << p.x << "\" y=\"" << p.y << "\" width=\"" << p.w << "\" height=\"" << p.h << "\" rx=\"" << p.r << "\" fill=\"" << (p.fill.a > 0 ? Col(p.fill) : "none")
                  << "\" fill-opacity=\"" << Op(p.fill) << "\"";
                if (p.stroke_w > 0) o << " stroke=\"" << Col(p.stroke) << "\" stroke-opacity=\"" << Op(p.stroke) << "\" stroke-width=\"" << p.stroke_w << "\"";
                o << "/>\n";
                break;
            case Prim::Poly:
                o << "<polyline fill=\"none\" stroke=\"" << Col(p.stroke) << "\" stroke-opacity=\"" << Op(p.stroke) << "\" stroke-width=\"" << p.stroke_w
                  << "\" stroke-linecap=\"round\" stroke-linejoin=\"round\"" << (p.dashed ? " stroke-dasharray=\"7 6\"" : "") << " points=\"";
                for (size_t i = 0; i + 1 < p.pts.size(); i += 2) o << p.pts[i] << "," << p.pts[i + 1] << " ";
                o << "\"/>\n";
                break;
            case Prim::Circle:
                o << "<circle cx=\"" << p.x << "\" cy=\"" << p.y << "\" r=\"" << p.r << "\" fill=\"" << Col(p.fill) << "\" fill-opacity=\"" << Op(p.fill) << "\"/>\n";
                break;
            case Prim::Tri:
                o << "<polygon points=\"" << p.pts[0] << "," << p.pts[1] << " " << p.pts[2] << "," << p.pts[3] << " " << p.pts[4] << "," << p.pts[5] << "\" fill=\"" << Col(p.fill)
                  << "\" fill-opacity=\"" << Op(p.fill) << "\"/>\n";
                break;
            case Prim::Text:
                o << "<text x=\"" << p.x << "\" y=\"" << p.y << "\" font-size=\"" << p.size << "\" font-family=\""
                  << (p.face == 2 ? "JetBrains Mono, DejaVu Sans Mono, monospace" : "Inter, Segoe UI, DejaVu Sans, sans-serif") << "\" font-weight=\"" << (p.face == 1 ? 600 : 400)
                  << "\" text-anchor=\"" << (p.align == 1 ? "middle" : p.align == 2 ? "end" : "start") << "\" fill=\"" << Col(p.fill) << "\" fill-opacity=\"" << Op(p.fill) << "\">" << Esc(p.text) << "</text>\n";
                break;
        }
    }
    o << "</svg>\n";
    return o.str();
}

// ---- rasteriser -------------------------------------------------------------------------------------

struct Canvas {
    int w = 0, h = 0;
    std::vector<float> px;  // premultiplied RGBA
    void Blend(int x, int y, UiColor c, float cov) {
        if (x < 0 || y < 0 || x >= w || y >= h || cov <= 0.0f) return;
        float a = c.a * std::min(1.0f, cov);
        float* d = &px[(static_cast<size_t>(y) * w + x) * 4];
        float k = 1.0f - a;
        d[0] = c.r * a + d[0] * k;
        d[1] = c.g * a + d[1] * k;
        d[2] = c.b * a + d[2] * k;
        d[3] = a + d[3] * k;
    }
};

float SdRoundBox(float px, float py, float hw, float hh, float r) {
    float qx = std::fabs(px) - hw + r, qy = std::fabs(py) - hh + r;
    return std::sqrt(std::max(qx, 0.0f) * std::max(qx, 0.0f) + std::max(qy, 0.0f) * std::max(qy, 0.0f)) + std::min(std::max(qx, qy), 0.0f) - r;
}

void RasterRect(Canvas& cv, const Prim& p, float S) {
    float x = p.x * S, y = p.y * S, w = p.w * S, h = p.h * S, r = std::min(p.r * S, std::min(w, h) * 0.5f);
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float sw = p.stroke_w * S;
    int x0 = static_cast<int>(std::floor(x - sw - 1)), x1 = static_cast<int>(std::ceil(x + w + sw + 1));
    int y0 = static_cast<int>(std::floor(y - sw - 1)), y1 = static_cast<int>(std::ceil(y + h + sw + 1));
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i) {
            float d = SdRoundBox(i + 0.5f - cx, j + 0.5f - cy, w * 0.5f, h * 0.5f, r);
            if (p.fill.a > 0) cv.Blend(i, j, p.fill, 0.5f - d);
            if (sw > 0) {
                // stroke is centred on the edge
                float ring = 0.5f * sw - std::fabs(d);
                cv.Blend(i, j, p.stroke, ring + 0.5f);
            }
        }
}

void RasterSeg(Canvas& cv, float ax, float ay, float bx, float by, float width, UiColor c) {
    float hw = width * 0.5f;
    int x0 = static_cast<int>(std::floor(std::min(ax, bx) - hw - 1)), x1 = static_cast<int>(std::ceil(std::max(ax, bx) + hw + 1));
    int y0 = static_cast<int>(std::floor(std::min(ay, by) - hw - 1)), y1 = static_cast<int>(std::ceil(std::max(ay, by) + hw + 1));
    float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i) {
            float px = i + 0.5f - ax, py = j + 0.5f - ay;
            float t = len2 > 0 ? std::clamp((px * dx + py * dy) / len2, 0.0f, 1.0f) : 0.0f;
            float ex = px - dx * t, ey = py - dy * t;
            float d = std::sqrt(ex * ex + ey * ey) - hw;
            cv.Blend(i, j, c, 0.5f - d);
        }
}

void RasterTri(Canvas& cv, const float* t, UiColor c) {
    float minx = std::min({t[0], t[2], t[4]}), maxx = std::max({t[0], t[2], t[4]});
    float miny = std::min({t[1], t[3], t[5]}), maxy = std::max({t[1], t[3], t[5]});
    float area = (t[2] - t[0]) * (t[5] - t[1]) - (t[4] - t[0]) * (t[3] - t[1]);
    float sgn = area >= 0 ? 1.0f : -1.0f;
    for (int j = static_cast<int>(std::floor(miny)) - 1; j <= static_cast<int>(std::ceil(maxy)) + 1; ++j)
        for (int i = static_cast<int>(std::floor(minx)) - 1; i <= static_cast<int>(std::ceil(maxx)) + 1; ++i) {
            float px = i + 0.5f, py = j + 0.5f, m = 1e9f;
            for (int e = 0; e < 3; ++e) {
                float ax = t[e * 2], ay = t[e * 2 + 1], bx = t[((e + 1) % 3) * 2], by = t[((e + 1) % 3) * 2 + 1];
                float ex = bx - ax, ey = by - ay, l = std::sqrt(ex * ex + ey * ey);
                if (l < 1e-6f) continue;
                m = std::min(m, sgn * (ex * (py - ay) - ey * (px - ax)) / l);
            }
            cv.Blend(i, j, c, m + 0.5f);
        }
}

void RasterText(Canvas& cv, Fonts& fonts, const Prim& p, float S) {
    Font& f = fonts.f[p.face];
    if (!f.ok) return;
    float size = p.size * S;
    float sc = stbtt_ScaleForPixelHeight(&f.info, size);
    float width = TextWidth(fonts, p.text, p.size, p.face) * S;
    float x = p.x * S - (p.align == 1 ? width * 0.5f : p.align == 2 ? width : 0.0f);
    float y = p.y * S;  // baseline
    for (char ch : p.text) {
        int cp = static_cast<unsigned char>(ch);
        int adv, lsb;
        stbtt_GetCodepointHMetrics(&f.info, cp, &adv, &lsb);
        int gw, gh, xo, yo;
        unsigned char* bmp = stbtt_GetCodepointBitmap(&f.info, sc, sc, cp, &gw, &gh, &xo, &yo);
        if (bmp) {
            int bx = static_cast<int>(std::lround(x)) + xo, by = static_cast<int>(std::lround(y)) + yo;
            for (int j = 0; j < gh; ++j)
                for (int i = 0; i < gw; ++i) cv.Blend(bx + i, by + j, p.fill, bmp[j * gw + i] / 255.0f);
            stbtt_FreeBitmap(bmp, nullptr);
        }
        x += adv * sc;
    }
}

void Rasterize(const Scene& s, Fonts& fonts, float S, Canvas& cv) {
    for (const Prim& p : s.prims) {
        switch (p.kind) {
            case Prim::Rect: RasterRect(cv, p, S); break;
            case Prim::Poly: {
                float acc = 0;
                bool on = true;
                for (size_t i = 0; i + 3 < p.pts.size(); i += 2) {
                    float ax = p.pts[i] * S, ay = p.pts[i + 1] * S, bx = p.pts[i + 2] * S, by = p.pts[i + 3] * S;
                    float l = std::sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
                    if (!p.dashed) { RasterSeg(cv, ax, ay, bx, by, p.stroke_w * S, p.stroke); continue; }
                    if (on) RasterSeg(cv, ax, ay, bx, by, p.stroke_w * S, p.stroke);
                    acc += l;
                    if (acc > (on ? 7.0f : 6.0f) * S) { acc = 0; on = !on; }
                }
                break;
            }
            case Prim::Circle: {
                float cx = p.x * S, cy = p.y * S, r = p.r * S;
                for (int j = static_cast<int>(cy - r) - 1; j <= static_cast<int>(cy + r) + 1; ++j)
                    for (int i = static_cast<int>(cx - r) - 1; i <= static_cast<int>(cx + r) + 1; ++i)
                        cv.Blend(i, j, p.fill, 0.5f - (std::sqrt((i + 0.5f - cx) * (i + 0.5f - cx) + (j + 0.5f - cy) * (j + 0.5f - cy)) - r));
                break;
            }
            case Prim::Tri: {
                float t[6];
                for (int i = 0; i < 6; ++i) t[i] = p.pts[i] * S;
                RasterTri(cv, t, p.fill);
                break;
            }
            case Prim::Text: RasterText(cv, fonts, p, S); break;
        }
    }
}

}  // namespace

bool AppCore::ExportDiagram(const std::string& path_in, int fmt, int scale, bool transparent, std::string* err) {
    if (m_.nodes.empty()) { if (err) *err = "The diagram is empty - add some components first."; return false; }
    static theme::Palette fallback;
    if (!pal_) fallback = theme_.Current();
    const auto& pal = pal_ ? *pal_ : fallback;
    Fonts fonts;
    Scene sc;
    sc.bg = pal.canvas;
    sc.bg.a = 1.0f;

    // world bounds
    const float half = kNodeHalf;
    float minx = 1e9f, miny = 1e9f, maxx = -1e9f, maxy = -1e9f;
    for (const GraphNode& n : m_.nodes) {
        minx = std::min(minx, n.x - half - 20.0f); maxx = std::max(maxx, n.x + half + 20.0f);
        miny = std::min(miny, n.y - half - 24.0f); maxy = std::max(maxy, n.y + half + 40.0f);
    }
    for (const NodeGroup& g : m_.groups) {
        for (int id : g.member_ids) {
            const GraphNode* n = m_.FindNode(id);
            if (!n) continue;
            minx = std::min(minx, n->x - half - 30.0f); maxx = std::max(maxx, n->x + half + 30.0f);
            miny = std::min(miny, n->y - half - 46.0f); maxy = std::max(maxy, n->y + half + 54.0f);
        }
    }
    const float margin = 50.0f, title_h = 58.0f;
    const float ox = margin - minx, oy = margin + title_h - miny;
    sc.w = std::ceil(maxx - minx + margin * 2);
    sc.h = std::ceil(maxy - miny + margin * 2 + title_h);
    sc.w = std::max(sc.w, 520.0f);
    auto X = [&](float wx) { return wx + ox; };
    auto Y = [&](float wy) { return wy + oy; };

    // title
    AddText(sc, margin, margin + 18.0f, project_name_, 24, 1, 0, pal.text_primary);
    {
        char b[160];
        std::snprintf(b, sizeof(b), "%zu components  -  %zu connections  -  generated with Homeorhesis", m_.nodes.size(), m_.edges.size());
        AddText(sc, margin, margin + 40.0f, b, 12.5f, 0, 0, pal.text_muted);
    }
    // groups
    for (const NodeGroup& g : m_.groups) {
        float gx0 = 1e9f, gy0 = 1e9f, gx1 = -1e9f, gy1 = -1e9f;
        for (int id : g.member_ids) {
            const GraphNode* n = m_.FindNode(id);
            if (!n) continue;
            gx0 = std::min(gx0, n->x - half - 26.0f); gx1 = std::max(gx1, n->x + half + 26.0f);
            gy0 = std::min(gy0, n->y - half - 40.0f); gy1 = std::max(gy1, n->y + half + 46.0f);
        }
        if (gx1 < gx0) continue;
        AddRect(sc, X(gx0), Y(gy0), gx1 - gx0, gy1 - gy0, 18.0f, A(pal.accent, 0.06f), A(pal.accent, 0.5f), 1.5f);
        AddText(sc, X(gx0) + 16.0f, Y(gy0) + 22.0f, g.label, 13, 1, 0, pal.accent_text);
    }
    // edges
    for (const GraphEdge& e : m_.edges) {
        const GraphNode* a = m_.FindNode(e.from_id);
        const GraphNode* b = m_.FindNode(e.to_id);
        if (!a || !b) continue;
        bool right = b->x >= a->x;
        float ax = a->x + (right ? half : -half), ay = a->y, bx = b->x + (right ? -half : half), by = b->y;
        float k = std::max(50.0f, std::fabs(bx - ax) * 0.45f) * (right ? 1.0f : -1.0f);
        float c1x = ax + k, c2x = bx - k;
        std::vector<float> pts;
        for (int i = 0; i <= 28; ++i) {
            float t = i / 28.0f, u = 1 - t;
            pts.push_back(X(u * u * u * ax + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * bx));
            pts.push_back(Y(u * u * u * ay + 3 * u * u * t * ay + 3 * u * t * t * by + t * t * t * by));
        }
        auto it = m_.sim_edges.find(EdgeKey(e.from_id, e.to_id));
        bool tls = it != m_.sim_edges.end() && it->second.encrypted;
        bool cut = it != m_.sim_edges.end() && it->second.cut;
        UiColor c = cut ? pal.danger : tls ? pal.success : pal.text_faint;
        AddPoly(sc, pts, 2.0f, c, cut);
        size_t n = pts.size();
        float tx = pts[n - 2], ty = pts[n - 1], px = pts[n - 4], py = pts[n - 3];
        float dx = tx - px, dy = ty - py, l = std::max(0.001f, std::sqrt(dx * dx + dy * dy));
        dx /= l; dy /= l;
        AddTri(sc, tx, ty, tx - dx * 10 - dy * 5, ty - dy * 10 + dx * 5, tx - dx * 10 + dy * 5, ty - dy * 10 - dx * 5, c);
        float lat = it != m_.sim_edges.end() ? it->second.latency_ms : 0.0f;
        std::string tag = (tls ? "TLS " : "") + (lat > 0 ? std::to_string(static_cast<int>(lat)) + " ms" : std::string());
        if (!tag.empty()) {
            float mx = pts[28], my = pts[29];
            float tw = TextWidth(fonts, tag, 10.5f, 1) + 12.0f;
            AddRect(sc, mx - tw * 0.5f, my - 10.0f, tw, 18.0f, 9.0f, pal.surface, pal.border, 1.0f);
            AddText(sc, mx, my + 3.0f, tag, 10.5f, 1, 1, tls ? pal.success : pal.text_muted);
        }
    }
    // nodes
    for (const GraphNode& n : m_.nodes) {
        const auto& c = m_.sim_nodes.at(n.id);
        float x = X(n.x - half), y = Y(n.y - half), s = half * 2;
        UiColor col = n.color;
        col.a = 1;
        AddRect(sc, x + 1.0f, y + 4.0f, s, s, 16.0f, A(pal.shadow, 0.25f));
        AddRect(sc, x, y, s, s, 16.0f, pal.surface, A(col, 0.9f), 2.0f);
        AddCircle(sc, x + half, y + half - 4.0f, 19.0f, A(col, 0.22f));
        std::string init(1, static_cast<char>(std::toupper(static_cast<unsigned char>(sim::NodeKindLabel(c.kind)[0]))));
        if (c.kind == sim::NodeKind::LoadBalancer) init = "LB";
        else if (c.kind == sim::NodeKind::ApiGateway) init = "API";
        else if (c.kind == sim::NodeKind::Database) init = "DB";
        else if (c.kind == sim::NodeKind::CDN) init = "CDN";
        else if (c.kind == sim::NodeKind::MessageQueue) init = "MQ";
        AddText(sc, x + half, y + half + 1.0f, init, init.size() > 2 ? 12.0f : 16.0f, 1, 1, col);
        if (c.Instances() > 1) {
            std::string xi = "x" + std::to_string(c.Instances());
            AddRect(sc, x + s - 26.0f, y + 6.0f, 22.0f, 14.0f, 7.0f, col);
            AddText(sc, x + s - 15.0f, y + 16.5f, xi, 9.5f, 1, 1, pal.on_accent);
        }
        AddText(sc, X(n.x), y + s + 17.0f, Fit(fonts, n.label, 13, 1, 150.0f), 13, 1, 1, pal.text_primary);
        std::string sub = sim::NodeKindLabel(c.kind);
        if (c.kind == sim::NodeKind::Attacker) sub = std::string(sim::AttackLabel(c.attack)) + " attacker";
        AddText(sc, X(n.x), y + s + 32.0f, sub, 10.5f, 0, 1, pal.text_muted);
    }

    // ---- write ------------------------------------------------------------------------------------
    std::string path = path_in;
    const char* ext = fmt == 2 ? ".svg" : fmt == 1 ? ".jpg" : ".png";
    if (path.size() < 4 || path.compare(path.size() - 4, 4, ext) != 0) {
        if (!(fmt == 1 && path.size() > 5 && path.compare(path.size() - 5, 5, ".jpeg") == 0)) path += ext;
    }
    if (fmt == 2) {
        std::ofstream o(path, std::ios::binary);
        if (!o) { if (err) *err = "Could not write " + path; return false; }
        o << ToSvg(sc, transparent);
        return true;
    }
    float S = static_cast<float>(std::clamp(scale, 1, 4));
    while (sc.w * S > 8000.0f || sc.h * S > 8000.0f) S -= 0.5f;
    Canvas cv;
    cv.w = static_cast<int>(sc.w * S);
    cv.h = static_cast<int>(sc.h * S);
    cv.px.assign(static_cast<size_t>(cv.w) * cv.h * 4, 0.0f);
    bool opaque = fmt == 1 || !transparent;
    if (opaque) {
        for (size_t i = 0; i < cv.px.size(); i += 4) { cv.px[i] = sc.bg.r; cv.px[i + 1] = sc.bg.g; cv.px[i + 2] = sc.bg.b; cv.px[i + 3] = 1.0f; }
    }
    Rasterize(sc, fonts, S, cv);
    std::vector<unsigned char> out(static_cast<size_t>(cv.w) * cv.h * 4);
    for (size_t i = 0; i < out.size(); i += 4) {
        float a = cv.px[i + 3];
        for (int k = 0; k < 3; ++k) {
            float v = a > 0.0001f ? cv.px[i + k] / a : 0.0f;
            out[i + k] = static_cast<unsigned char>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
        out[i + 3] = static_cast<unsigned char>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    int ok;
    if (fmt == 1) {
        std::vector<unsigned char> rgb(static_cast<size_t>(cv.w) * cv.h * 3);
        for (size_t i = 0, j = 0; i < out.size(); i += 4, j += 3) { rgb[j] = out[i]; rgb[j + 1] = out[i + 1]; rgb[j + 2] = out[i + 2]; }
        ok = stbi_write_jpg(path.c_str(), cv.w, cv.h, 3, rgb.data(), 92);
    } else {
        ok = stbi_write_png(path.c_str(), cv.w, cv.h, 4, out.data(), cv.w * 4);
    }
    if (!ok) { if (err) *err = "Could not write " + path; return false; }
    return true;
}

}  // namespace homeorhesis
