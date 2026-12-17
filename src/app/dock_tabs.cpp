// dock_tabs.cpp - the Threats, Terminal and Code tabs of the bottom dock.
//
//   Threats  : one-click attack / failure scenarios (DDoS, Slowloris, SQLi, brute force, MITM, partition,
//              congestion, chaos monkey, zone outage) plus the list of what is active right now.
//   Terminal : a small command shell that drives the simulation (type `help`) and can run system commands.
//   Code     : a real multi-line editor for the scripts behind "Real process" components.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <GLFW/glfw3.h>

#include "app/app.h"
#include "app/paths.h"

namespace homeorhesis {

namespace fs = std::filesystem;
using sim::NodeKind;

namespace {

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> Tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    char quote = 0;
    bool any = false;
    for (char c : line) {
        if (quote) {
            if (c == quote) quote = 0; else cur += c;
        } else if (c == '"' || c == '\'') {
            quote = c;
            any = true;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty() || any) out.push_back(cur);
            cur.clear();
            any = false;
        } else {
            cur += c;
        }
    }
    if (!cur.empty() || any) out.push_back(cur);
    return out;
}

bool ToFloat(const std::string& s, float* out) {
    char* end = nullptr;
    float v = std::strtof(s.c_str(), &end);
    if (end == s.c_str() || *end != 0) return false;
    *out = v;
    return true;
}

std::string Join(const std::vector<std::string>& v, size_t from) {
    std::string s;
    for (size_t i = from; i < v.size(); ++i) {
        if (i > from) s += ' ';
        s += v[i];
    }
    return s;
}

std::string Num1(float v) {
    char b[32];
    std::snprintf(b, sizeof(b), "%.4g", v);
    return b;
}

// --- UTF-8 helpers for the editor ------------------------------------------------------------------
int CpCount(const std::string& s, int byte_end) {
    int n = 0;
    for (int i = 0; i < byte_end && i < static_cast<int>(s.size()); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) ++n;
    return n;
}
int ByteOfCp(const std::string& s, int cp) {
    int n = 0;
    for (int i = 0; i < static_cast<int>(s.size()); ++i) {
        if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) {
            if (n == cp) return i;
            ++n;
        }
    }
    return static_cast<int>(s.size());
}
int PrevCp(const std::string& s, int b) {
    if (b <= 0) return 0;
    --b;
    while (b > 0 && (static_cast<unsigned char>(s[b]) & 0xC0) == 0x80) --b;
    return b;
}
int NextCp(const std::string& s, int b) {
    int n = static_cast<int>(s.size());
    if (b >= n) return n;
    ++b;
    while (b < n && (static_cast<unsigned char>(s[b]) & 0xC0) == 0x80) ++b;
    return b;
}
bool IsWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || (static_cast<unsigned char>(c) & 0x80); }

std::string Utf8(unsigned int cp) {
    std::string s;
    if (cp < 0x80) s += static_cast<char>(cp);
    else if (cp < 0x800) { s += static_cast<char>(0xC0 | (cp >> 6)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { s += static_cast<char>(0xE0 | (cp >> 12)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
    else { s += static_cast<char>(0xF0 | (cp >> 18)); s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); s += static_cast<char>(0x80 | (cp & 0x3F)); }
    return s;
}

// --- editor buffer operations ----------------------------------------------------------------------
void Order(const CodeDoc& d, int* l0, int* c0, int* l1, int* c1) {
    bool fwd = d.al < d.cl || (d.al == d.cl && d.ac <= d.cc);
    *l0 = fwd ? d.al : d.cl; *c0 = fwd ? d.ac : d.cc;
    *l1 = fwd ? d.cl : d.al; *c1 = fwd ? d.cc : d.ac;
}

std::string SelText(const CodeDoc& d) {
    if (!d.HasSel()) return "";
    int l0, c0, l1, c1;
    Order(d, &l0, &c0, &l1, &c1);
    if (l0 == l1) return d.lines[l0].substr(c0, c1 - c0);
    std::string s = d.lines[l0].substr(c0) + "\n";
    for (int l = l0 + 1; l < l1; ++l) s += d.lines[l] + "\n";
    s += d.lines[l1].substr(0, c1);
    return s;
}

void Snapshot(CodeDoc& d) {
    d.undo.push_back(d.lines);
    if (d.undo.size() > 200) d.undo.erase(d.undo.begin());
}

void DeleteSel(CodeDoc& d) {
    if (!d.HasSel()) return;
    int l0, c0, l1, c1;
    Order(d, &l0, &c0, &l1, &c1);
    std::string tail = d.lines[l1].substr(c1);
    d.lines[l0] = d.lines[l0].substr(0, c0) + tail;
    d.lines.erase(d.lines.begin() + l0 + 1, d.lines.begin() + l1 + 1);
    d.cl = d.al = l0;
    d.cc = d.ac = c0;
}

void InsertText(CodeDoc& d, const std::string& text) {
    DeleteSel(d);
    std::string clean;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r') continue;
        if (text[i] == '\t') clean += "    "; else clean += text[i];
    }
    std::string tail = d.lines[d.cl].substr(d.cc);
    std::string head = d.lines[d.cl].substr(0, d.cc);
    size_t pos = 0;
    int line = d.cl;
    d.lines[line] = head;
    while (true) {
        size_t nl = clean.find('\n', pos);
        if (nl == std::string::npos) {
            d.lines[line] += clean.substr(pos);
            d.cl = line;
            d.cc = static_cast<int>(d.lines[line].size());
            d.lines[line] += tail;
            break;
        }
        d.lines[line] += clean.substr(pos, nl - pos);
        d.lines.insert(d.lines.begin() + line + 1, std::string());
        ++line;
        pos = nl + 1;
    }
    d.al = d.cl;
    d.ac = d.cc;
}

std::string DocText(const CodeDoc& d) {
    std::string s;
    for (size_t i = 0; i < d.lines.size(); ++i) {
        s += d.lines[i];
        s += '\n';
    }
    return s;
}

void SetDocText(CodeDoc& d, const std::string& text) {
    d.lines.assign(1, std::string());
    d.cl = d.cc = d.al = d.ac = 0;
    InsertText(d, text);
    if (d.lines.size() > 1 && d.lines.back().empty()) d.lines.pop_back();
    d.cl = d.cc = d.al = d.ac = 0;
    d.scroll_x = d.scroll_y = 0;
    d.undo.clear();
}

const char* kLangExt[] = {".py", ".js", ".sh"};
const char* kLangRun[] = {"python3", "node", "bash"};

const char* kTemplatePy = R"TPL(#!/usr/bin/env python3
"""A Homeorhesis worker - edit me, then press Save & Run.

Homeorhesis starts this file as a real process and injects two variables:
  DSSIM_NODE_ID    the id of the component this script is backing
  DSSIM_NODE_PORT  a free local port to listen on
Everything you print() appears in the output panel on the right.
"""

import os
import random
import time
from http.server import BaseHTTPRequestHandler, HTTPServer

node_id = os.environ.get("DSSIM_NODE_ID", "?")
port = int(os.environ.get("DSSIM_NODE_PORT", "0") or 0)
served = 0

print(f"[worker {node_id}] starting on port {port}")


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        global served
        served += 1
        # Pretend to do some work - change this to model your component.
        time.sleep(random.uniform(0.01, 0.05))
        self.send_response(200)
        self.send_header("Content-Type", "text/plain")
        self.end_headers()
        self.wfile.write(f"hello from node {node_id} (request #{served})\n".encode())

    def log_message(self, fmt, *args):
        print(f"[worker {node_id}] {fmt % args}")


if port > 0:
    server = HTTPServer(("127.0.0.1", port), Handler)
    server.timeout = 1.0
    last = time.time()
    while True:
        server.handle_request()
        if time.time() - last > 10:
            print(f"[worker {node_id}] alive, served={served}")
            last = time.time()
else:
    while True:
        time.sleep(5)
        print(f"[worker {node_id}] heartbeat")
)TPL";

const char* kTemplateJs = R"TPL(// A Homeorhesis worker in Node.js - edit me, then press Save & Run.
// DSSIM_NODE_ID / DSSIM_NODE_PORT are injected by Homeorhesis; console.log shows up on the right.
const http = require("http");

const nodeId = process.env.DSSIM_NODE_ID || "?";
const port = parseInt(process.env.DSSIM_NODE_PORT || "0", 10);
let served = 0;

console.log(`[worker ${nodeId}] starting on port ${port}`);

if (port > 0) {
  http
    .createServer((req, res) => {
      served += 1;
      setTimeout(() => {
        res.writeHead(200, { "Content-Type": "text/plain" });
        res.end(`hello from node ${nodeId} (request #${served})\n`);
        console.log(`[worker ${nodeId}] ${req.method} ${req.url}`);
      }, 10 + Math.random() * 40);
    })
    .listen(port, "127.0.0.1");
}

setInterval(() => console.log(`[worker ${nodeId}] alive, served=${served}`), 10000);
)TPL";

const char* kTemplateSh = R"TPL(#!/usr/bin/env bash
# A Homeorhesis worker in Bash - edit me, then press Save & Run.
# DSSIM_NODE_ID / DSSIM_NODE_PORT are injected by Homeorhesis; everything echoed shows up on the right.
echo "[worker ${DSSIM_NODE_ID:-?}] starting (port ${DSSIM_NODE_PORT:-none})"
n=0
while true; do
  n=$((n + 1))
  echo "[worker ${DSSIM_NODE_ID:-?}] heartbeat #$n"
  sleep 3
done
)TPL";

const char* const kPyKeywords[] = {"def", "class", "import", "from", "as", "if", "elif", "else", "for", "while", "return", "try",
                                   "except", "finally", "with", "in", "not", "and", "or", "is", "None", "True", "False", "pass",
                                   "break", "continue", "global", "lambda", "yield", "raise", "async", "await", nullptr};
const char* const kJsKeywords[] = {"const", "let", "var", "function", "return", "if", "else", "for", "while", "new", "class",
                                   "require", "async", "await", "try", "catch", "throw", "null", "undefined", "true", "false",
                                   "this", "switch", "case", "break", "continue", "import", "export", "of", "in", nullptr};
const char* const kShKeywords[] = {"if", "then", "else", "elif", "fi", "for", "while", "do", "done", "case", "esac", "function",
                                   "echo", "export", "local", "return", "exit", "sleep", "read", "true", "false", nullptr};

bool IsKeyword(int lang, const std::string& w) {
    const char* const* k = lang == 0 ? kPyKeywords : lang == 1 ? kJsKeywords : kShKeywords;
    for (; *k; ++k) if (w == *k) return true;
    return false;
}

struct Seg {
    std::string text;
    int cls;  // 0 plain, 1 keyword, 2 string, 3 comment, 4 number, 5 builtin
    int col;  // start column in codepoints
};

std::vector<Seg> Highlight(const std::string& line, int lang, bool& in_triple) {
    std::vector<Seg> segs;
    size_t i = 0;
    auto push = [&](size_t a, size_t b, int cls) {
        if (b > a) segs.push_back({line.substr(a, b - a), cls, CpCount(line, static_cast<int>(a))});
    };
    if (in_triple) {
        size_t e = line.find("\"\"\"");
        if (e == std::string::npos) { push(0, line.size(), 2); return segs; }
        push(0, e + 3, 2);
        in_triple = false;
        i = e + 3;
    }
    while (i < line.size()) {
        char c = line[i];
        bool comment = (lang != 1 && c == '#') || (lang == 1 && c == '/' && i + 1 < line.size() && line[i + 1] == '/');
        if (comment && !(lang == 2 && i > 0 && line[i - 1] == '$')) { push(i, line.size(), 3); return segs; }
        if (lang == 0 && line.compare(i, 3, "\"\"\"") == 0) {
            size_t e = line.find("\"\"\"", i + 3);
            if (e == std::string::npos) { push(i, line.size(), 2); in_triple = true; return segs; }
            push(i, e + 3, 2);
            i = e + 3;
            continue;
        }
        if (c == '"' || c == '\'' || (lang == 1 && c == '`')) {
            size_t j = i + 1;
            while (j < line.size() && line[j] != c) { if (line[j] == '\\') ++j; ++j; }
            j = std::min(line.size(), j + 1);
            push(i, j, 2);
            i = j;
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < line.size() && (std::isalnum(static_cast<unsigned char>(line[j])) || line[j] == '.')) ++j;
            push(i, j, 4);
            i = j;
            continue;
        }
        if (IsWord(c)) {
            size_t j = i;
            while (j < line.size() && IsWord(line[j])) ++j;
            std::string w = line.substr(i, j - i);
            int cls = IsKeyword(lang, w) ? 1 : 0;
            if (cls == 0 && j < line.size() && line[j] == '(') cls = 5;
            push(i, j, cls);
            i = j;
            continue;
        }
        size_t j = i + 1;
        while (j < line.size() && !IsWord(line[j]) && line[j] != '"' && line[j] != '\'' && line[j] != '#' && line[j] != '`' && line[j] != '/') ++j;
        push(i, j, 0);
        i = j;
    }
    return segs;
}

}  // namespace

// ======================================================================================================
// Shared helpers
// ======================================================================================================

int AppCore::FindNodeByName(const std::string& name) const {
    if (name.empty()) return -1;
    if (name[0] == '#' || std::isdigit(static_cast<unsigned char>(name[0]))) {
        int id = std::atoi(name.c_str() + (name[0] == '#' ? 1 : 0));
        if (m_.FindNode(id)) return id;
    }
    std::string q = Lower(name);
    for (const GraphNode& n : m_.nodes) if (Lower(n.label) == q) return n.id;
    int found = -1, cnt = 0;
    for (const GraphNode& n : m_.nodes) {
        if (Lower(n.label).find(q) != std::string::npos) { found = n.id; ++cnt; }
    }
    return cnt == 1 ? found : -1;
}

std::string AppCore::ScriptsDir() const {
    fs::path p = fs::path(projects_dir_.empty() ? paths::ProjectsDir() : projects_dir_) / "scripts";
    std::error_code ec;
    fs::create_directories(p, ec);
    return p.string();
}

int AppCore::PickThreatTarget() const {
    if (sel_.size() == 1 && m_.FindNode(sel_[0]) && m_.KindOf(sel_[0]) != NodeKind::Attacker) return sel_[0];
    static const NodeKind prefs[] = {NodeKind::CDN, NodeKind::Firewall, NodeKind::LoadBalancer, NodeKind::ApiGateway, NodeKind::Service};
    for (NodeKind k : prefs)
        for (const GraphNode& n : m_.nodes)
            if (m_.KindOf(n.id) == k) return n.id;
    return m_.nodes.empty() ? -1 : m_.nodes.front().id;
}

// ======================================================================================================
// Threats tab
// ======================================================================================================

namespace {
struct Card {
    const char* title;
    const char* blurb;
    Icon icon;
    int tone;  // 0 danger, 1 warning, 2 info
};
const Card kCards[] = {
    {"DDoS flood", "A botnet hammers the target with requests until it drowns.", Icon::Skull, 0},
    {"Slowloris", "Slow, half-open connections quietly eat capacity.", Icon::Clock, 0},
    {"SQL injection", "Malicious queries try to reach and breach the data tier.", Icon::Code, 0},
    {"Brute force", "Credential stuffing against a login endpoint.", Icon::Bolt, 0},
    {"Man-in-the-middle", "Intercepts a selected connection. TLS makes tampering detectable.", Icon::Link, 1},
    {"Network partition", "Cuts every link between the selection and the rest.", Icon::Layers, 1},
    {"Congestion", "Network-wide latency spike (x4).", Icon::Activity, 2},
    {"Chaos monkey", "Randomly crashes components and restarts them later.", Icon::Sparkle, 2},
    {"Zone outage", "Takes the selected components (or group) down together.", Icon::Power, 1},
};
constexpr int kCardCount = 9;
const float kDurations[] = {10.0f, 20.0f, 40.0f, 90.0f};
}  // namespace

void AppCore::LaunchScenarioCard(int card) {
    const float dur = kDurations[std::clamp(threat_duration_idx_, 0, 3)];
    if (m_.nodes.empty()) { ToastMsg("Add some components first", 2); return; }
    if (card <= 3) {
        int target = PickThreatTarget();
        if (target < 0) { ToastMsg("Nothing to attack yet", 2); return; }
        auto type = static_cast<sim::AttackType>(card);
        int a = EnsureAttacker(target, type);
        if (a < 0) return;
        m_.sim_nodes[a].attack_active = false;
        LaunchAttackFrom(a);
        const GraphNode* t = m_.FindNode(target);
        ToastMsg(std::string(sim::AttackLabel(type)) + " launched at " + (t ? t->label : "target"), 1);
        return;
    }
    std::vector<int> ids = sel_;
    if (sel_group_ >= 0) if (const NodeGroup* g = m_.FindGroup(sel_group_)) ids = g->member_ids;
    int r = -1;
    switch (card) {
        case 4:
            if (sel_edge_a_ < 0 || !m_.HasEdge(sel_edge_a_, sel_edge_b_)) { ToastMsg("Click a connection (arrow) first, then launch", 2); return; }
            r = LaunchThreat(kThreatMitm, {}, sel_edge_a_, sel_edge_b_, dur, 1.0f);
            break;
        case 5:
            if (ids.empty()) { ToastMsg("Select the components to isolate first", 2); return; }
            r = LaunchThreat(kThreatPartition, ids, -1, -1, dur, 1.0f);
            break;
        case 6: r = LaunchThreat(kThreatLatency, {}, -1, -1, dur, 4.0f); break;
        case 7: r = LaunchThreat(kThreatChaos, {}, -1, -1, dur, 1.0f); break;
        case 8:
            if (ids.empty()) { ToastMsg("Select the components to take down first", 2); return; }
            r = LaunchThreat(kThreatZone, ids, -1, -1, dur, 1.0f);
            break;
    }
    if (r >= 0) ToastMsg(std::string(kCards[card].title) + " started", 1);
}

void AppCore::DrawThreats(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    const float side_w = r.w > 760.0f ? 290.0f : 0.0f;
    Rect cards{r.x, r.y, r.w - side_w, r.h};

    // duration + hint strip
    const float strip = 38.0f;
    k_.Text(r.x + 14.0f, r.y + 12.0f, "Duration", p.text_faint, type::kXs, Face::Bold);
    static const std::vector<std::string> dl = {"10 s", "20 s", "40 s", "90 s"};
    k_.Segmented(Id("thr_dur"), r.x + 72.0f, r.y + 6.0f, 190.0f, 26.0f, dl, threat_duration_idx_, type::kXs);
    {
        int tg = PickThreatTarget();
        const GraphNode* t = tg >= 0 ? m_.FindNode(tg) : nullptr;
        std::string hint = t ? "Attack target: " + t->label + (sel_.size() == 1 ? "  (selected)" : "  (auto)") : "Add components to attack them";
        k_.TextFit(r.x + 280.0f, r.y + 19.0f, cards.w - 296.0f, hint, p.text_muted, type::kSm);
    }
    k_.HLine(r.x, r.y + strip, cards.w, p.border_soft);

    Rect body{cards.x, cards.y + strip + 1.0f, cards.w, cards.h - strip - 1.0f};
    threats_panel_.Begin(ui, threats_scroll_, body.x, body.y, body.w, body.h, k_.in, k_.in.wheel);
    const float pad = 12.0f, gap = 10.0f;
    int cols = std::max(1, static_cast<int>((body.w - pad * 2 + gap) / (230.0f + gap)));
    float cw = (body.w - pad * 2 - gap * (cols - 1)) / cols;
    const float ch = 74.0f;
    float y0 = body.y + pad - threats_scroll_.offset.value;
    for (int i = 0; i < kCardCount; ++i) {
        int col = i % cols, row = i / cols;
        Rect c{body.x + pad + col * (cw + gap), y0 + row * (ch + gap), cw, ch};
        if (c.B() < body.y || c.y > body.B()) continue;
        const Card& cd = kCards[i];
        UiColor tone = cd.tone == 0 ? p.danger : cd.tone == 1 ? p.warning : p.info;
        bool hov = k_.Over(c) && body.Contains(k_.in.mouse_x, k_.in.mouse_y);
        float t = k_.Hover(Id("thr_card", i), hov);
        k_.Card(c.x, c.y, c.w, c.h, 12.0f, LerpColor(p.surface, p.surface_hover, t), LerpColor(p.border_soft, tone, t * 0.8f));
        ui.DrawRoundedRect(c.x + 12.0f, c.y + 12.0f, 34.0f, 34.0f, 10.0f, theme::Faded(tone, 0.18f));
        DrawIcon(ui, cd.icon, c.x + 29.0f, c.y + 29.0f, 17.0f, tone);
        k_.TextMid(c.x + 58.0f, c.y + 20.0f, cd.title, p.text_primary, type::kBase, Face::Bold);
        k_.TextFit(c.x + 58.0f, c.y + 40.0f, c.w - 70.0f, cd.blurb, p.text_muted, type::kXs);
        k_.TextFit(c.x + 12.0f, c.y + 62.0f, c.w - 24.0f,
                   i <= 3 ? "Click to launch  -  stop it from the Active list" : i == 4 ? "Select a connection first" : (i == 5 || i == 8) ? "Select components first" : "Click to start",
                   t > 0.3f ? tone : p.text_faint, type::k2xs, Face::Bold);
        if (hov && k_.in.clicked) LaunchScenarioCard(i);
    }
    int rows = (kCardCount + cols - 1) / cols;
    threats_panel_.End(ui, p, threats_scroll_, pad * 2 + rows * (ch + gap), dt);

    if (side_w <= 0.0f) return;
    // ---- active list -------------------------------------------------------------------------------
    Rect a{r.R() - side_w, r.y, side_w, r.h};
    ui.DrawRect(a.x, a.y, 1.0f, a.h, p.border_soft);
    k_.Text(a.x + 14.0f, a.y + 12.0f, "ACTIVE NOW", p.text_faint, type::kXs, Face::Bold);
    bool any = false;
    float y = a.y + 36.0f;
    const double now = engine_.NowMs();
    int stop_threat = -1, stop_attacker = -1;
    for (size_t i = 0; i < threats_.size(); ++i) {
        const Threat& t = threats_[i];
        any = true;
        if (y + 40.0f > a.B()) break;
        k_.Card(a.x + 10.0f, y, a.w - 20.0f, 38.0f, 9.0f, p.surface, p.border_soft);
        k_.TextFit(a.x + 20.0f, y + 13.0f, a.w - 90.0f, t.title, p.text_primary, type::kSm, Face::Bold);
        float left = std::max(0.0f, static_cast<float>((t.end_ms - now) / 1000.0));
        k_.TextMid(a.x + 20.0f, y + 28.0f, Num1(std::ceil(left)) + " s left", p.text_faint, type::k2xs, Face::Mono);
        if (k_.Button(Id("thr_stop", static_cast<int>(i)), a.R() - 66.0f, y + 6.0f, 50.0f, 26.0f, "Stop", BtnStyle::Danger)) stop_threat = static_cast<int>(i);
        y += 44.0f;
    }
    for (const GraphNode& n : m_.nodes) {
        const auto& c = m_.sim_nodes[n.id];
        if (c.kind != NodeKind::Attacker || !c.attack_active) continue;
        any = true;
        if (y + 40.0f > a.B()) break;
        k_.Card(a.x + 10.0f, y, a.w - 20.0f, 38.0f, 9.0f, p.surface, p.border_soft);
        k_.TextFit(a.x + 20.0f, y + 13.0f, a.w - 90.0f, std::string(sim::AttackLabel(c.attack)) + " from " + n.label, p.text_primary, type::kSm, Face::Bold);
        k_.TextMid(a.x + 20.0f, y + 28.0f, Num1(c.attack_rate) + " req/s", p.text_faint, type::k2xs, Face::Mono);
        if (k_.Button(Id("atk_stop", n.id), a.R() - 66.0f, y + 6.0f, 50.0f, 26.0f, "Stop", BtnStyle::Danger)) stop_attacker = n.id;
        y += 44.0f;
    }
    if (!any) {
        k_.TextCenter(a.x + a.w * 0.5f, a.y + 80.0f, "All quiet", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(a.x + a.w * 0.5f, a.y + 100.0f, "Launch a scenario to stress-test the design.", p.text_faint, type::kXs);
    } else if (k_.Button(Id("thr_stop_all"), a.x + 10.0f, a.B() - 34.0f, a.w - 20.0f, 26.0f, "Stop everything", BtnStyle::Ghost)) {
        ClearThreats();
        for (auto& kv : m_.sim_nodes) kv.second.attack_active = false;
        threats_.clear();
    }
    if (stop_threat >= 0) StopThreat(stop_threat);
    if (stop_attacker >= 0) LaunchAttackFrom(stop_attacker);
}

// ======================================================================================================
// Terminal
// ======================================================================================================

void AppCore::TermPrint(const std::string& text, int kind) {
    std::stringstream ss(text);
    std::string line;
    bool any = false;
    while (std::getline(ss, line)) { term_lines_.push_back({line, kind}); any = true; }
    if (!any) term_lines_.push_back({"", kind});
    if (term_lines_.size() > 2000) term_lines_.erase(term_lines_.begin(), term_lines_.begin() + 500);
}

void AppCore::TermPoll() {
    if (term_proc_ == 0) return;
    const auto& log = supervisor_.GetLog(term_proc_);
    while (term_proc_seen_ < log.size()) {
        TermPrint(log[term_proc_seen_].text, log[term_proc_seen_].is_stderr ? 2 : 0);
        ++term_proc_seen_;
    }
    auto st = supervisor_.GetState(term_proc_);
    if (st != process::ProcessState::Running) {
        TermPrint("[process finished]", 4);
        term_proc_ = 0;
    }
}

namespace {
const char* kHelp =
    "Simulation\n"
    "  run | pause | reset | step [ms] | speed <0.25-4>\n"
    "  send <node>              send a request from a component\n"
    "  crash <node> | restart <node>\n"
    "Topology\n"
    "  nodes | edges | show <node>\n"
    "  add <kind> [name]        kinds: client gateway lb service worker db cache queue firewall cdn attacker\n"
    "  rm <node> | rename <node> <new name>\n"
    "  connect <a> <b> | disconnect <a> <b> | tls <a> <b> on|off\n"
    "Tuning   set <node> <property> <value>\n"
    "  latency capacity instances maxinstances autoscale queue retries timeout ratelimit cache block breaker\n"
    "  lb (broadcast|round|random|least|hash)   traffic (off|interval|random|burst)   interval  min  max  burst  limit\n"
    "  attack (ddos|slowloris|sqli|brute)   rate\n"
    "Threats\n"
    "  attack <ddos|slowloris|sqli|brute> <target>   stopattack\n"
    "  mitm <a> <b> | partition <nodes...> | zone <nodes...> | congest [factor] [s] | chaos [s]\n"
    "  threats | calm           list / stop everything\n"
    "Code & system\n"
    "  edit <node>              open the node's script in the Code tab\n"
    "  sh <command>  or  !<command>     run a system command (output streams here)\n"
    "  export <file.png|jpg|svg>   save the diagram as an image\n"
    "  save | clear | help";
}  // namespace

void AppCore::TermExec(const std::string& raw) {
    std::string line = raw;
    while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back()))) line.pop_back();
    size_t st = 0;
    while (st < line.size() && std::isspace(static_cast<unsigned char>(line[st]))) ++st;
    line = line.substr(st);
    if (line.empty()) return;
    TermPrint("> " + line, 1);
    if (term_hist_.empty() || term_hist_.back() != line) term_hist_.push_back(line);
    term_hist_pos_ = -1;

    // System shell.
    if (line[0] == '!' || line.rfind("sh ", 0) == 0) {
        std::string cmd = line[0] == '!' ? line.substr(1) : line.substr(3);
        if (term_proc_ != 0) { supervisor_.Stop(term_proc_); term_proc_ = 0; }
        static int counter = 0;
        int pid = 1000000 + (++counter);
        std::string dir = ScriptsDir();
        std::string file = (fs::path(dir) / (".term_" + std::to_string(counter) + ".sh")).string();
        {
            std::ofstream o(file);
            o << cmd << "\n";
        }
        std::string err;
        if (!supervisor_.Start(pid, "bash " + file, dir, {}, &err)) { TermPrint("could not start: " + err, 2); return; }
        term_proc_ = pid;
        term_proc_seen_ = 0;
        return;
    }

    std::vector<std::string> a = Tokenize(line);
    if (a.empty()) return;
    const std::string cmd = Lower(a[0]);
    auto err = [&](const std::string& s) { TermPrint(s, 2); };
    auto ok = [&](const std::string& s) { TermPrint(s, 3); };
    auto node = [&](size_t i) -> int {
        if (i >= a.size()) { err("missing component name"); return -1; }
        int id = FindNodeByName(a[i]);
        if (id < 0) err("no component matches '" + a[i] + "'  (try: nodes)");
        return id;
    };
    auto name = [&](int id) { const GraphNode* n = m_.FindNode(id); return n ? n->label : std::string("?"); };
    const float dur = kDurations[std::clamp(threat_duration_idx_, 0, 3)];

    if (cmd == "help" || cmd == "?" || cmd == "h") TermPrint(kHelp, 0);
    else if (cmd == "clear" || cmd == "cls") term_lines_.clear();
    else if (cmd == "nodes" || cmd == "ls") {
        for (const GraphNode& n : m_.nodes) {
            const auto& c = m_.sim_nodes[n.id];
            char b[200];
            std::snprintf(b, sizeof(b), "#%-3d %-22s %-16s %-8s x%d  %4.0f ms  cap %.0f/s", n.id, n.label.c_str(), sim::NodeKindLabel(c.kind),
                          c.status == sim::NodeStatus::Running ? "running" : c.status == sim::NodeStatus::Crashed ? "CRASHED" : "stopped",
                          c.Instances(), c.latency_ms, c.capacity_rps);
            TermPrint(b, c.status == sim::NodeStatus::Running ? 0 : 2);
        }
        if (m_.nodes.empty()) TermPrint("(empty - try: add client)", 4);
    } else if (cmd == "edges") {
        for (const GraphEdge& e : m_.edges) {
            auto it = m_.sim_edges.find(EdgeKey(e.from_id, e.to_id));
            std::string extra;
            if (it != m_.sim_edges.end()) {
                if (it->second.encrypted) extra += " [TLS]";
                if (it->second.mitm) extra += " [MITM]";
                if (it->second.cut) extra += " [CUT]";
            }
            TermPrint(name(e.from_id) + "  ->  " + name(e.to_id) + extra, 0);
        }
        if (m_.edges.empty()) TermPrint("(no connections)", 4);
    } else if (cmd == "status") {
        char b[200];
        std::snprintf(b, sizeof(b), "%s  t=%.1fs  %zu components  %zu connections  %zu active threats", engine_.IsRunning() ? "RUNNING" : "paused",
                      engine_.NowMs() / 1000.0, m_.nodes.size(), m_.edges.size(), threats_.size());
        TermPrint(b);
    } else if (cmd == "run" || cmd == "start") { SetRunning(true); ok("running"); }
    else if (cmd == "pause") { SetRunning(false); ok("paused"); }
    else if (cmd == "reset") { ResetSimulation(); ok("simulation reset"); }
    else if (cmd == "step") {
        float ms = 100.0f;
        if (a.size() > 1) ToFloat(a[1], &ms);
        engine_.Step(ms, m_.sim_nodes);
        ok("stepped " + Num1(ms) + " ms");
    } else if (cmd == "speed") {
        float v = 1.0f;
        if (a.size() < 2 || !ToFloat(a[1], &v)) { err("usage: speed <0.25|0.5|1|2|4>"); return; }
        int best = 0;
        for (int i = 0; i < kSpeedCount; ++i) if (std::fabs(kSpeeds[i] - v) < std::fabs(kSpeeds[best] - v)) best = i;
        speed_idx_ = best;
        ok("speed " + Num1(kSpeeds[best]) + "x");
    } else if (cmd == "send") {
        int id = node(1);
        if (id >= 0) { SendTestMessage(id); ok("sent from " + name(id)); }
    } else if (cmd == "crash" || cmd == "restart") {
        int id = node(1);
        if (id < 0) return;
        bool up = m_.sim_nodes[id].status == sim::NodeStatus::Running;
        if (cmd == "crash" && up) ToggleCrash(id);
        else if (cmd == "restart" && !up) ToggleCrash(id);
        ok(name(id) + (cmd == "crash" ? " crashed" : " restarted"));
    } else if (cmd == "show") {
        int id = node(1);
        if (id < 0) return;
        const auto& c = m_.sim_nodes[id];
        char b[256];
        std::snprintf(b, sizeof(b), "%s (%s): latency %.0f ms | capacity %.0f/s x%d (max %d, autoscale %s) | queue %d | retries %d | timeout %.0f ms",
                      name(id).c_str(), sim::NodeKindLabel(c.kind), c.latency_ms, c.capacity_rps, c.instances, c.max_instances,
                      c.autoscale ? "on" : "off", c.queue_limit, c.retries, c.timeout_ms);
        TermPrint(b);
        std::snprintf(b, sizeof(b), "cache hit %.0f%% | block %.0f%% | rate limit %.0f/s | breaker %s | traffic %d every %.2fs", c.cache_hit_pct,
                      c.block_pct, c.rate_limit_rps, c.circuit_breaker ? "on" : "off", static_cast<int>(c.traffic_mode), c.traffic_interval_s);
        TermPrint(b);
    } else if (cmd == "add") {
        if (a.size() < 2) { err("usage: add <kind> [name]"); return; }
        std::string k = Lower(a[1]);
        int found = -1;
        for (int i = 0; i < sim::kNodeKindCount; ++i) {
            auto kind = static_cast<NodeKind>(i);
            std::string lab = Lower(sim::NodeKindLabel(kind)), key = Lower(sim::NodeKindKey(kind));
            if (k == key || k == lab || lab.rfind(k, 0) == 0 || key.rfind(k, 0) == 0) { found = i; break; }
        }
        if (k == "db") found = static_cast<int>(NodeKind::Database);
        if (k == "lb") found = static_cast<int>(NodeKind::LoadBalancer);
        if (found < 0) { err("unknown kind '" + a[1] + "'"); return; }
        float mx = 0, my = 0;
        for (const GraphNode& n : m_.nodes) { mx = std::max(mx, n.x); my = n.y; }
        int id = AddNodeAt(static_cast<NodeKind>(found), m_.nodes.empty() ? 0.0f : mx + 190.0f, my, false);
        if (a.size() > 2 && id >= 0) m_.FindNode(id)->label = Join(a, 2);
        ok("added #" + std::to_string(id) + " " + name(id));
    } else if (cmd == "rm" || cmd == "delete") {
        int id = node(1);
        if (id < 0) return;
        PushUndo();
        std::string n = name(id);
        supervisor_.Stop(id);
        m_.RemoveNode(id);
        sel_.clear();
        ok("removed " + n);
    } else if (cmd == "rename") {
        int id = node(1);
        if (id < 0) return;
        if (a.size() < 3) { err("usage: rename <node> <new name>"); return; }
        PushUndo();
        m_.FindNode(id)->label = Join(a, 2);
        ok("renamed to " + name(id));
    } else if (cmd == "connect" || cmd == "disconnect" || cmd == "tls") {
        int x = node(1), y = node(2);
        if (x < 0 || y < 0) return;
        PushUndo();
        if (cmd == "connect") {
            if (m_.AddEdge(x, y)) ok(name(x) + " -> " + name(y)); else err("already connected or invalid");
        } else if (cmd == "disconnect") {
            m_.RemoveEdge(x, y);
            ok("disconnected");
        } else {
            if (!m_.HasEdge(x, y)) { err("no such connection"); return; }
            bool on = a.size() < 4 || Lower(a[3]) != "off";
            m_.sim_edges[EdgeKey(x, y)].encrypted = on;
            ok(std::string("TLS ") + (on ? "enabled" : "disabled"));
        }
    } else if (cmd == "set") {
        int id = node(1);
        if (id < 0) return;
        if (a.size() < 4) { err("usage: set <node> <property> <value>"); return; }
        std::string prop = Lower(a[2]), val = Lower(a[3]);
        auto& c = m_.sim_nodes[id];
        float v = 0;
        bool num = ToFloat(a[3], &v);
        bool on = val == "on" || val == "true" || val == "1" || val == "yes";
        PushUndo();
        auto setf = [&](float& f, float lo, float hi) { if (!num) { err("expected a number"); return false; } f = std::clamp(v, lo, hi); return true; };
        auto seti = [&](int& f, int lo, int hi) { if (!num) { err("expected a number"); return false; } f = std::clamp(static_cast<int>(v), lo, hi); return true; };
        bool good = true;
        if (prop == "latency") good = setf(c.latency_ms, 0, 5000);
        else if (prop == "capacity") good = setf(c.capacity_rps, 1, 100000);
        else if (prop == "instances") good = seti(c.instances, 1, 64);
        else if (prop == "maxinstances" || prop == "max") good = seti(c.max_instances, 1, 64);
        else if (prop == "autoscale") c.autoscale = on;
        else if (prop == "queue") good = seti(c.queue_limit, 0, 100000);
        else if (prop == "retries") good = seti(c.retries, 0, 8);
        else if (prop == "timeout") good = setf(c.timeout_ms, 0, 60000);
        else if (prop == "ratelimit") good = setf(c.rate_limit_rps, 0, 100000);
        else if (prop == "cache") good = setf(c.cache_hit_pct, 0, 100);
        else if (prop == "block") good = setf(c.block_pct, 0, 100);
        else if (prop == "breaker") c.circuit_breaker = on;
        else if (prop == "lb") {
            c.lb = val.rfind("br", 0) == 0 ? sim::LbAlgo::Broadcast : val.rfind("ro", 0) == 0 ? sim::LbAlgo::RoundRobin : val.rfind("ra", 0) == 0 ? sim::LbAlgo::Random
                 : val.rfind("le", 0) == 0 ? sim::LbAlgo::LeastLoaded : sim::LbAlgo::Hash;
        } else if (prop == "traffic") {
            c.traffic_mode = val == "interval" ? sim::TrafficMode::Interval : val == "random" ? sim::TrafficMode::Random : val == "burst" ? sim::TrafficMode::Burst : sim::TrafficMode::Off;
            if (c.traffic_mode != sim::TrafficMode::Off && !engine_.IsRunning()) SetRunning(true);
            c.traffic_next_ms = 0;
        } else if (prop == "interval") good = setf(c.traffic_interval_s, 0.02f, 600);
        else if (prop == "min") good = setf(c.traffic_min_s, 0.02f, 600);
        else if (prop == "max") good = setf(c.traffic_max_s, 0.02f, 600);
        else if (prop == "burst") good = seti(c.burst_size, 1, 1000);
        else if (prop == "limit") good = seti(c.traffic_limit, 0, 1000000);
        else if (prop == "attack") c.attack = val.rfind("sl", 0) == 0 ? sim::AttackType::Slowloris : val.rfind("sq", 0) == 0 ? sim::AttackType::SqlInjection : val.rfind("br", 0) == 0 ? sim::AttackType::BruteForce : sim::AttackType::DDoS;
        else if (prop == "rate") good = setf(c.attack_rate, 0.1f, 5000);
        else { err("unknown property '" + prop + "'  (see help)"); good = false; }
        if (good) { MarkDirty(); ok(name(id) + "." + prop + " = " + a[3]); }
    } else if (cmd == "attack") {
        if (a.size() < 3) { err("usage: attack <ddos|slowloris|sqli|brute> <target>"); return; }
        std::string t = Lower(a[1]);
        int card = t.rfind("sl", 0) == 0 ? 1 : t.rfind("sq", 0) == 0 ? 2 : t.rfind("br", 0) == 0 ? 3 : 0;
        int target = node(2);
        if (target < 0) return;
        int at = EnsureAttacker(target, static_cast<sim::AttackType>(card));
        if (at < 0) return;
        m_.sim_nodes[at].attack_active = false;
        LaunchAttackFrom(at);
        ok(std::string(sim::AttackLabel(static_cast<sim::AttackType>(card))) + " launched at " + name(target));
    } else if (cmd == "stopattack") {
        for (auto& kv : m_.sim_nodes) kv.second.attack_active = false;
        ok("all attackers stopped");
    } else if (cmd == "mitm") {
        int x = node(1), y = node(2);
        if (x < 0 || y < 0) return;
        if (LaunchThreat(kThreatMitm, {}, x, y, dur, 1.0f) >= 0) ok("intercepting " + name(x) + " -> " + name(y) + " for " + Num1(dur) + " s"); else err("those aren't connected");
    } else if (cmd == "partition" || cmd == "zone") {
        std::vector<int> ids;
        for (size_t i = 1; i < a.size(); ++i) { int id = node(i); if (id < 0) return; ids.push_back(id); }
        if (ids.empty()) { err("usage: " + cmd + " <node> [node...]"); return; }
        LaunchThreat(cmd == "zone" ? kThreatZone : kThreatPartition, ids, -1, -1, dur, 1.0f);
        ok(cmd + " started for " + Num1(dur) + " s");
    } else if (cmd == "congest") {
        float f = 4, s = dur;
        if (a.size() > 1) ToFloat(a[1], &f);
        if (a.size() > 2) ToFloat(a[2], &s);
        LaunchThreat(kThreatLatency, {}, -1, -1, s, f);
        ok("latency x" + Num1(f) + " for " + Num1(s) + " s");
    } else if (cmd == "chaos") {
        float s = dur;
        if (a.size() > 1) ToFloat(a[1], &s);
        LaunchThreat(kThreatChaos, {}, -1, -1, s, 1.0f);
        ok("chaos monkey released for " + Num1(s) + " s");
    } else if (cmd == "threats") {
        for (const Threat& t : threats_) TermPrint(t.title + "  (" + Num1(std::max(0.0, (t.end_ms - engine_.NowMs()) / 1000.0)) + " s left)");
        for (const GraphNode& n : m_.nodes) {
            const auto& c = m_.sim_nodes[n.id];
            if (c.kind == NodeKind::Attacker && c.attack_active) TermPrint(std::string(sim::AttackLabel(c.attack)) + " from " + n.label);
        }
        TermPrint("(end)", 4);
    } else if (cmd == "calm") {
        ClearThreats();
        threats_.clear();
        for (auto& kv : m_.sim_nodes) kv.second.attack_active = false;
        ok("all threats stopped");
    } else if (cmd == "edit") {
        int id = node(1);
        if (id < 0) return;
        SelectNode(id, false);
        dock_tab_ = DockTab::Code;
        show_dock_ = true;
        k_.Blur();
        code_focus_ = true;
    } else if (cmd == "export") {
        std::string path = a.size() > 1 ? a[1] : "diagram.png";
        std::string ext = Lower(fs::path(path).extension().string());
        int fmt = ext == ".svg" ? 2 : (ext == ".jpg" || ext == ".jpeg") ? 1 : 0;
        std::string e;
        if (ExportDiagram(path, fmt, 2, false, &e)) ok("wrote " + path); else err(e);
    } else if (cmd == "save") {
        QuickSave();
        ok("saved");
    } else {
        err("unknown command '" + a[0] + "'  - type help");
    }
}

void AppCore::DrawTerminal(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    if (term_lines_.empty()) {
        TermPrint("Homeorhesis shell  -  type 'help' for commands, or 'sh <cmd>' / '!<cmd>' to run a system command.", 4);
        TermPrint("Try:  add client | add lb | connect client lb | set client traffic interval | run | attack ddos lb", 4);
    }
    TermPoll();
    const float in_h = 38.0f;
    Rect log{r.x, r.y, r.w, r.h - in_h};
    term_panel_.Begin(ui, term_scroll_, log.x, log.y, log.w, log.h, k_.in, k_.in.wheel);
    bool stick = term_scroll_.NearBottom();
    const float lh = 17.0f;
    float y = log.y + 8.0f - term_scroll_.offset.value;
    const float top = y;
    for (const TermLine& l : term_lines_) {
        if (y + lh >= log.y && y <= log.B()) {
            UiColor c = l.kind == 1 ? p.accent_text : l.kind == 2 ? p.danger : l.kind == 3 ? p.success : l.kind == 4 ? p.text_faint : p.text_primary;
            k_.Text(log.x + 14.0f, y + 1.0f, l.text, c, type::kSm, Face::Mono);
        }
        y += lh;
    }
    term_panel_.End(ui, p, term_scroll_, (y - top) + 16.0f, dt);
    if (stick && term_scroll_.MaxOffset() > 0) term_scroll_.ScrollToBottom();

    // input row
    k_.HLine(r.x, r.B() - in_h, r.w, p.border_soft);
    const int fid = Id("term_in");
    k_.TextMid(r.x + 14.0f, r.B() - in_h * 0.5f, ">", p.accent_text, type::kBase, Face::Bold);
    k_.Field(fid, r.x + 30.0f, r.B() - in_h + 5.0f, r.w - 44.0f, in_h - 10.0f, term_in_, "type a command  (help)");
    if (k_.focus_id == fid && k_.enter_pressed) {
        std::string cmd = term_in_;
        term_in_.clear();
        k_.edit.SetText("");
        TermExec(cmd);
        term_scroll_.ScrollToBottom();
    }
    if (k_.in.pressed && log.Contains(k_.in.mouse_x, k_.in.mouse_y) && k_.focus_id == 0) k_.Focus(fid, term_in_, false);
}

// ======================================================================================================
// Code editor
// ======================================================================================================

CodeDoc& AppCore::CodeDocFor(int node) {
    CodeDoc& d = code_docs_[node];
    if (!d.loaded) {
        d.loaded = true;
        auto it = m_.code_nodes.find(node);
        std::string file = it != m_.code_nodes.end() ? it->second.file : "";
        std::ifstream f(file);
        if (!file.empty() && f) {
            std::stringstream ss;
            ss << f.rdbuf();
            SetDocText(d, ss.str());
            std::string ext = Lower(fs::path(file).extension().string());
            d.lang = ext == ".js" ? 1 : ext == ".sh" ? 2 : 0;
        } else {
            CodeLoadTemplate(node, 0);
            d.dirty = false;
        }
    }
    return d;
}

void AppCore::CodeLoadTemplate(int node, int lang) {
    CodeDoc& d = code_docs_[node];
    d.lang = std::clamp(lang, 0, 2);
    SetDocText(d, lang == 1 ? kTemplateJs : lang == 2 ? kTemplateSh : kTemplatePy);
    d.dirty = true;
}

bool AppCore::CodeSaveFile(int node, bool toast) {
    CodeDoc& d = CodeDocFor(node);
    CodeNodeConfig& cc = m_.code_nodes[node];
    const GraphNode* n = m_.FindNode(node);
    std::string base;
    for (char c : (n ? n->label : std::string("node"))) base += std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(c))) : '_';
    std::string path = (fs::path(ScriptsDir()) / (base + "_" + std::to_string(node) + kLangExt[d.lang])).string();
    // switching language leaves an old file behind; point at the new one
    {
        std::ofstream o(path, std::ios::binary);
        if (!o) { ToastMsg("Could not write " + path, 3); return false; }
        o << DocText(d);
    }
    std::error_code ec;
    if (d.lang != 1) fs::permissions(path, fs::perms::owner_exec | fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::add, ec);
    cc.file = path;
    d.dirty = false;
    MarkDirty();
    if (toast) ToastMsg("Saved " + fs::path(path).filename().string(), 1);
    return true;
}

void AppCore::RunCodeNode(int node) {
    CodeDoc& d = CodeDocFor(node);
    if (!CodeSaveFile(node, false)) return;
    CodeNodeConfig& cc = m_.code_nodes[node];
    cc.enabled = true;
    cc.dir = ScriptsDir();
    cc.command = std::string(kLangRun[d.lang]) + " " + fs::path(cc.file).filename().string();
    supervisor_.Stop(node);
    StartCodeNode(node);
    if (!engine_.IsRunning()) SetRunning(true);
}

void AppCore::CodeChar(unsigned int cp) {
    if (!code_focus_ || cp < 32 || cp == 127 || sel_.size() != 1) return;
    CodeDoc& d = CodeDocFor(sel_[0]);
    if (!d.typing) Snapshot(d);
    d.typing = true;
    InsertText(d, Utf8(cp));
    d.dirty = true;
    d.reveal = true;
}

bool AppCore::CodeKey(int key, int mods) {
    if (sel_.size() != 1) { code_focus_ = false; return false; }
    const int node = sel_[0];
    CodeDoc& d = CodeDocFor(node);
    const bool ctrl = (mods & GLFW_MOD_CONTROL) != 0, shift = (mods & GLFW_MOD_SHIFT) != 0;
    auto& L = d.lines;
    auto clamp_caret = [&]() {
        d.cl = std::clamp(d.cl, 0, static_cast<int>(L.size()) - 1);
        d.cc = std::clamp(d.cc, 0, static_cast<int>(L[d.cl].size()));
    };
    auto move_done = [&]() {
        if (!shift) { d.al = d.cl; d.ac = d.cc; }
        d.typing = false;
        d.reveal = true;
    };
    auto edit_begin = [&]() { Snapshot(d); d.typing = false; d.dirty = true; d.reveal = true; };

    if (ctrl) {
        switch (key) {
            case GLFW_KEY_S: CodeSaveFile(node, true); return true;
            case GLFW_KEY_ENTER: case GLFW_KEY_KP_ENTER: RunCodeNode(node); return true;
            case GLFW_KEY_A: d.al = d.ac = 0; d.cl = static_cast<int>(L.size()) - 1; d.cc = static_cast<int>(L.back().size()); return true;
            case GLFW_KEY_C: if (d.HasSel() && set_clipboard) set_clipboard(SelText(d)); return true;
            case GLFW_KEY_X:
                if (d.HasSel()) { if (set_clipboard) set_clipboard(SelText(d)); edit_begin(); DeleteSel(d); }
                return true;
            case GLFW_KEY_V:
                if (get_clipboard) { std::string t = get_clipboard(); if (!t.empty()) { edit_begin(); InsertText(d, t); } }
                return true;
            case GLFW_KEY_Z:
                if (!d.undo.empty()) { L = d.undo.back(); d.undo.pop_back(); clamp_caret(); d.al = d.cl; d.ac = d.cc; d.dirty = true; d.reveal = true; }
                return true;
            case GLFW_KEY_SLASH: {
                int l0, c0, l1, c1;
                Order(d, &l0, &c0, &l1, &c1);
                std::string mark = d.lang == 1 ? "// " : "# ";
                bool all = true;
                for (int l = l0; l <= l1; ++l) {
                    size_t f = L[l].find_first_not_of(' ');
                    if (f != std::string::npos && L[l].compare(f, mark.size() - 1, mark.substr(0, mark.size() - 1)) != 0) all = false;
                }
                edit_begin();
                for (int l = l0; l <= l1; ++l) {
                    size_t f = L[l].find_first_not_of(' ');
                    if (f == std::string::npos) continue;
                    if (all) { size_t n = L[l].compare(f, mark.size(), mark) == 0 ? mark.size() : mark.size() - 1; L[l].erase(f, n); }
                    else L[l].insert(f, mark);
                }
                d.cc = d.ac = 0; d.al = l0; d.cl = l1; d.cc = static_cast<int>(L[l1].size());
                return true;
            }
            case GLFW_KEY_LEFT: {
                if (d.cc == 0) { if (d.cl > 0) { --d.cl; d.cc = static_cast<int>(L[d.cl].size()); } }
                else { while (d.cc > 0 && !IsWord(L[d.cl][d.cc - 1])) --d.cc; while (d.cc > 0 && IsWord(L[d.cl][d.cc - 1])) --d.cc; }
                move_done();
                return true;
            }
            case GLFW_KEY_RIGHT: {
                int n = static_cast<int>(L[d.cl].size());
                if (d.cc >= n) { if (d.cl + 1 < static_cast<int>(L.size())) { ++d.cl; d.cc = 0; } }
                else { while (d.cc < n && !IsWord(L[d.cl][d.cc])) ++d.cc; while (d.cc < n && IsWord(L[d.cl][d.cc])) ++d.cc; }
                move_done();
                return true;
            }
            case GLFW_KEY_HOME: d.cl = d.cc = 0; move_done(); return true;
            case GLFW_KEY_END: d.cl = static_cast<int>(L.size()) - 1; d.cc = static_cast<int>(L.back().size()); move_done(); return true;
            case GLFW_KEY_BACKSPACE:
            case GLFW_KEY_DELETE:
                break;  // handled below as word delete
            default: return false;  // let global shortcuts (Ctrl+K, Ctrl+J...) through
        }
    }
    switch (key) {
        case GLFW_KEY_ESCAPE: code_focus_ = false; return true;
        case GLFW_KEY_LEFT:
            if (d.HasSel() && !shift) { int l0, c0, l1, c1; Order(d, &l0, &c0, &l1, &c1); d.cl = l0; d.cc = c0; }
            else if (d.cc > 0) d.cc = PrevCp(L[d.cl], d.cc);
            else if (d.cl > 0) { --d.cl; d.cc = static_cast<int>(L[d.cl].size()); }
            move_done();
            return true;
        case GLFW_KEY_RIGHT:
            if (d.HasSel() && !shift) { int l0, c0, l1, c1; Order(d, &l0, &c0, &l1, &c1); d.cl = l1; d.cc = c1; }
            else if (d.cc < static_cast<int>(L[d.cl].size())) d.cc = NextCp(L[d.cl], d.cc);
            else if (d.cl + 1 < static_cast<int>(L.size())) { ++d.cl; d.cc = 0; }
            move_done();
            return true;
        case GLFW_KEY_UP:
        case GLFW_KEY_DOWN: {
            int col = CpCount(L[d.cl], d.cc);
            d.cl = std::clamp(d.cl + (key == GLFW_KEY_UP ? -1 : 1), 0, static_cast<int>(L.size()) - 1);
            d.cc = ByteOfCp(L[d.cl], col);
            move_done();
            return true;
        }
        case GLFW_KEY_PAGE_UP:
        case GLFW_KEY_PAGE_DOWN: {
            int col = CpCount(L[d.cl], d.cc);
            d.cl = std::clamp(d.cl + (key == GLFW_KEY_PAGE_UP ? -8 : 8), 0, static_cast<int>(L.size()) - 1);
            d.cc = ByteOfCp(L[d.cl], col);
            move_done();
            return true;
        }
        case GLFW_KEY_HOME: {
            size_t f = L[d.cl].find_first_not_of(' ');
            int target = f == std::string::npos ? 0 : static_cast<int>(f);
            d.cc = d.cc == target ? 0 : target;
            move_done();
            return true;
        }
        case GLFW_KEY_END: d.cc = static_cast<int>(L[d.cl].size()); move_done(); return true;
        case GLFW_KEY_BACKSPACE:
            edit_begin();
            if (d.HasSel()) DeleteSel(d);
            else if (ctrl && d.cc > 0) {
                int c = d.cc;
                while (c > 0 && !IsWord(L[d.cl][c - 1])) --c;
                while (c > 0 && IsWord(L[d.cl][c - 1])) --c;
                L[d.cl].erase(c, d.cc - c);
                d.cc = d.ac = c;
            } else if (d.cc > 0) {
                int pc = PrevCp(L[d.cl], d.cc);
                // smart: erase a whole indent step when only spaces precede the caret
                std::string before = L[d.cl].substr(0, d.cc);
                if (before.find_first_not_of(' ') == std::string::npos && d.cc % 4 == 0) pc = d.cc - 4;
                L[d.cl].erase(pc, d.cc - pc);
                d.cc = d.ac = pc;
            } else if (d.cl > 0) {
                int pl = static_cast<int>(L[d.cl - 1].size());
                L[d.cl - 1] += L[d.cl];
                L.erase(L.begin() + d.cl);
                --d.cl;
                d.cc = d.ac = pl;
                d.al = d.cl;
            }
            d.al = d.cl; d.ac = d.cc;
            return true;
        case GLFW_KEY_DELETE:
            edit_begin();
            if (d.HasSel()) DeleteSel(d);
            else if (d.cc < static_cast<int>(L[d.cl].size())) L[d.cl].erase(d.cc, NextCp(L[d.cl], d.cc) - d.cc);
            else if (d.cl + 1 < static_cast<int>(L.size())) { L[d.cl] += L[d.cl + 1]; L.erase(L.begin() + d.cl + 1); }
            d.al = d.cl; d.ac = d.cc;
            return true;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: {
            edit_begin();
            DeleteSel(d);
            std::string cur = L[d.cl];
            size_t ind = cur.find_first_not_of(' ');
            if (ind == std::string::npos) ind = cur.size();
            std::string before = cur.substr(0, d.cc);
            while (!before.empty() && before.back() == ' ') before.pop_back();
            std::string add = std::string(std::min<size_t>(ind, static_cast<size_t>(d.cc)), ' ');
            if (!before.empty() && (before.back() == ':' || before.back() == '{' || before.back() == '(' || before.back() == '[')) add += "    ";
            std::string tail = cur.substr(d.cc);
            L[d.cl] = cur.substr(0, d.cc);
            L.insert(L.begin() + d.cl + 1, add + tail);
            ++d.cl;
            d.cc = static_cast<int>(add.size());
            d.al = d.cl; d.ac = d.cc;
            return true;
        }
        case GLFW_KEY_TAB: {
            edit_begin();
            int l0, c0, l1, c1;
            Order(d, &l0, &c0, &l1, &c1);
            if (l0 != l1 || shift) {
                for (int l = l0; l <= l1; ++l) {
                    if (!shift) L[l].insert(0, "    ");
                    else { size_t n = 0; while (n < 4 && n < L[l].size() && L[l][n] == ' ') ++n; L[l].erase(0, n); }
                }
                d.al = l0; d.ac = 0; d.cl = l1; d.cc = static_cast<int>(L[l1].size());
            } else {
                int col = CpCount(L[d.cl], d.cc);
                InsertText(d, std::string(static_cast<size_t>(4 - col % 4), ' '));
            }
            return true;
        }
        default: break;
    }
    return false;
}

void AppCore::DrawCode(const Rect& r, float dt) {
    const auto& p = *pal_;
    UiRenderer& ui = *ui_;
    if (sel_.size() != 1 || !m_.FindNode(sel_[0])) {
        DrawIcon(ui, Icon::Code, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 18.0f, 26.0f, p.text_faint);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 10.0f, "Select a component to edit its code", p.text_muted, type::kBase, Face::Bold);
        k_.TextCenter(r.x + r.w * 0.5f, r.y + r.h * 0.5f + 28.0f, "Any component can be backed by a real script - Python, Node.js or Bash.", p.text_faint, type::kSm);
        code_focus_ = false;
        return;
    }
    const int node = sel_[0];
    CodeDoc& d = CodeDocFor(node);
    code_node_ = node;
    const GraphNode* gn = m_.FindNode(node);
    const bool running = supervisor_.IsTracked(node) && supervisor_.GetState(node) == process::ProcessState::Running;

    // ---- toolbar -----------------------------------------------------------------------------------
    const float tb = 36.0f;
    float x = r.x + 12.0f;
    float cyb = r.y + tb * 0.5f;
    x += k_.Chip(x, cyb, gn->label, theme::Faded(gn->color, 0.2f), p.text_primary, type::kSm, Face::Bold, 9.0f, 22.0f) + 8.0f;
    static const std::vector<std::string> langs = {"Python", "Node.js", "Bash"};
    int lang = d.lang;
    if (k_.Segmented(Id("code_lang"), x, r.y + 5.0f, 200.0f, 26.0f, langs, lang, type::kXs) && lang != d.lang) {
        if (!d.dirty || DocText(d) == kTemplatePy || DocText(d) == kTemplateJs || DocText(d) == kTemplateSh) CodeLoadTemplate(node, lang);
        else { d.lang = lang; ToastMsg("Language changed - use Template to load a starter for it", 0); }
    }
    x += 208.0f;
    if (k_.Button(Id("code_tpl"), x, r.y + 5.0f, 84.0f, 26.0f, "Template", BtnStyle::Ghost, static_cast<int>(Icon::Sparkle), true, "Replace the buffer with the starter script")) { Snapshot(d); CodeLoadTemplate(node, d.lang); }
    x += 90.0f;
    if (k_.Button(Id("code_save"), x, r.y + 5.0f, 72.0f, 26.0f, "Save", BtnStyle::Secondary, static_cast<int>(Icon::Save), true, "Ctrl+S")) CodeSaveFile(node, true);
    x += 80.0f;
    if (k_.Button(Id("code_run"), x, r.y + 5.0f, 112.0f, 26.0f, running ? "Restart" : "Save & Run", BtnStyle::Primary, static_cast<int>(Icon::Play), true, "Ctrl+Enter")) RunCodeNode(node);
    x += 120.0f;
    if (running && k_.Button(Id("code_stop"), x, r.y + 5.0f, 64.0f, 26.0f, "Stop", BtnStyle::Danger, static_cast<int>(Icon::Close))) StopCodeNode(node);
    {
        char b[64];
        std::snprintf(b, sizeof(b), "Ln %d, Col %d%s", d.cl + 1, CpCount(d.lines[d.cl], d.cc) + 1, d.dirty ? "  - modified" : "");
        k_.TextRight(r.R() - 14.0f, cyb, b, d.dirty ? p.warning : p.text_faint, type::kXs, Face::Mono);
    }
    k_.HLine(r.x, r.y + tb, r.w, p.border_soft);

    // ---- layout ------------------------------------------------------------------------------------
    const bool split = r.w > 760.0f;
    const float out_w = split ? std::min(420.0f, r.w * 0.36f) : 0.0f;
    Rect ed{r.x + 8.0f, r.y + tb + 6.0f, r.w - 16.0f - out_w, r.h - tb - 12.0f};
    if (ed.h < 40.0f) return;
    const float gutter = 46.0f, lh = 18.0f;
    const float sz = type::kSm;
    const float cw = k_.Measure("M", sz, Face::Mono);
    const int nl = static_cast<int>(d.lines.size());

    // input ---------------------------------------------------------------------------------------------
    const int eid = Id("code_ed");
    Rect text{ed.x + gutter, ed.y, ed.w - gutter, ed.h};
    auto pos_at = [&](float mx, float my, int* line, int* col) {
        int l = static_cast<int>(std::floor((my - ed.y - 6.0f + d.scroll_y) / lh));
        l = std::clamp(l, 0, nl - 1);
        int cp = static_cast<int>(std::lround((mx - text.x - 8.0f + d.scroll_x) / cw));
        *line = l;
        *col = ByteOfCp(d.lines[l], std::max(0, cp));
    };
    bool overlay = modal_ != Modal::None || palette_open_ || menu_.open;
    if (!overlay && ed.Contains(k_.in.mouse_x, k_.in.mouse_y)) {
        if (k_.in.pressed && k_.active_id == 0) {
            code_focus_ = true;
            k_.Blur();
            int l, c;
            pos_at(k_.in.mouse_x, k_.in.mouse_y, &l, &c);
            d.cl = l; d.cc = c;
            if (!k_.in.shift) { d.al = l; d.ac = c; }
            if (k_.in.click_count >= 2) {  // select word
                const std::string& s = d.lines[l];
                int a = c, b = c;
                while (a > 0 && IsWord(s[a - 1])) --a;
                while (b < static_cast<int>(s.size()) && IsWord(s[b])) ++b;
                d.ac = a; d.cc = b;
            }
            k_.active_id = eid;
            d.typing = false;
        }
        float wy = k_.in.wheel;
        if (wy != 0.0f) d.scroll_y = std::max(0.0f, d.scroll_y - wy * 54.0f);
        if (k_.in.wheel_x != 0.0f) d.scroll_x = std::max(0.0f, d.scroll_x - k_.in.wheel_x * 54.0f);
    } else if (k_.in.pressed && !overlay) {
        code_focus_ = false;
    }
    if (k_.active_id == eid && k_.in.mouse_down) {
        int l, c;
        pos_at(k_.in.mouse_x, k_.in.mouse_y, &l, &c);
        d.cl = l; d.cc = c;
        if (k_.in.mouse_y < ed.y + 8.0f) d.scroll_y = std::max(0.0f, d.scroll_y - 400.0f * dt);
        if (k_.in.mouse_y > ed.B() - 8.0f) d.scroll_y += 400.0f * dt;
    }
    // keep within bounds / reveal caret
    float max_scroll = std::max(0.0f, nl * lh + 12.0f - ed.h);
    if (d.reveal) {
        float cy = d.cl * lh, cx = CpCount(d.lines[d.cl], d.cc) * cw;
        if (cy < d.scroll_y) d.scroll_y = cy;
        if (cy + lh + 12.0f > d.scroll_y + ed.h) d.scroll_y = cy + lh + 12.0f - ed.h;
        if (cx < d.scroll_x) d.scroll_x = std::max(0.0f, cx - 20.0f);
        if (cx + 24.0f > d.scroll_x + text.w - 16.0f) d.scroll_x = cx + 24.0f - (text.w - 16.0f);
        d.reveal = false;
    }
    d.scroll_y = std::clamp(d.scroll_y, 0.0f, max_scroll);
    d.scroll_x = std::max(0.0f, d.scroll_x);

    // draw ----------------------------------------------------------------------------------------------
    k_.Card(ed.x, ed.y, ed.w, ed.h, 10.0f, p.surface, code_focus_ ? p.accent : p.border_soft);
    ui.PushScissor(ed.x + 1.0f, ed.y + 1.0f, ed.w - 2.0f, ed.h - 2.0f);
    ui.DrawRect(ed.x + 1.0f, ed.y + 1.0f, gutter, ed.h - 2.0f, p.surface_alt);
    int first = static_cast<int>(d.scroll_y / lh);
    int last = std::min(nl - 1, static_cast<int>((d.scroll_y + ed.h) / lh));
    bool tq = false;
    if (d.lang == 0) {
        for (int l = 0; l < first; ++l) {
            size_t pos = 0;
            int c = 0;
            while ((pos = d.lines[l].find("\"\"\"", pos)) != std::string::npos) { ++c; pos += 3; }
            if (c % 2) tq = !tq;
        }
    }
    int l0, c0, l1, c1;
    Order(d, &l0, &c0, &l1, &c1);
    for (int l = first; l <= last; ++l) {
        float y = ed.y + 6.0f + l * lh - d.scroll_y;
        // current line wash
        if (l == d.cl && !d.HasSel()) ui.DrawRect(text.x, y, text.w - 1.0f, lh, theme::Faded(p.accent_soft, 0.5f));
        // selection
        if (d.HasSel() && l >= l0 && l <= l1) {
            int a = l == l0 ? CpCount(d.lines[l], c0) : 0;
            int b = l == l1 ? CpCount(d.lines[l], c1) : CpCount(d.lines[l], static_cast<int>(d.lines[l].size())) + 1;
            ui.PushScissor(text.x, ed.y + 1.0f, text.w - 1.0f, ed.h - 2.0f);
            ui.DrawRect(text.x + 8.0f + a * cw - d.scroll_x, y, std::max(2.0f, (b - a) * cw), lh, theme::Faded(p.accent, 0.35f));
            ui.PopScissor();
        }
        ui.PushScissor(text.x, ed.y + 1.0f, text.w - 1.0f, ed.h - 2.0f);
        std::vector<Seg> segs = Highlight(d.lines[l], d.lang, tq);
        for (const Seg& s : segs) {
            UiColor c = s.cls == 1 ? p.accent_text : s.cls == 2 ? p.success : s.cls == 3 ? p.text_faint : s.cls == 4 ? p.warning : s.cls == 5 ? p.info : p.text_primary;
            float sx = text.x + 8.0f + s.col * cw - d.scroll_x;
            if (sx > text.R() || sx + s.text.size() * cw < text.x) continue;
            k_.TextMid(sx, y + lh * 0.5f, s.text, c, sz, Face::Mono);
        }
        if (code_focus_ && l == d.cl && std::fmod(static_cast<float>(now_) * 1.0f, 1.1f) < 0.7f) {
            float cx = text.x + 8.0f + CpCount(d.lines[l], d.cc) * cw - d.scroll_x;
            ui.DrawRect(cx, y + 1.0f, 1.6f, lh - 2.0f, p.accent_text);
        }
        ui.PopScissor();
        k_.TextRight(ed.x + gutter - 9.0f, y + lh * 0.5f, std::to_string(l + 1), l == d.cl ? p.text_muted : p.text_faint, type::kXs, Face::Mono);
    }
    ui.DrawRect(ed.x + gutter, ed.y + 1.0f, 1.0f, ed.h - 2.0f, p.border_soft);
    ui.PopScissor();

    // ---- output ------------------------------------------------------------------------------------
    if (split) {
        Rect o{ed.R() + 8.0f, ed.y, out_w - 8.0f, ed.h};
        k_.Card(o.x, o.y, o.w, o.h, 10.0f, p.surface, p.border_soft);
        k_.Text(o.x + 12.0f, o.y + 9.0f, "OUTPUT", p.text_faint, type::kXs, Face::Bold);
        const char* st = running ? "running" : supervisor_.IsTracked(node) ? "exited" : "not started";
        k_.TextRight(o.R() - 12.0f, o.y + 15.0f, st, running ? p.success : p.text_faint, type::kXs, Face::Bold);
        k_.HLine(o.x, o.y + 28.0f, o.w, p.border_soft);
        Rect body{o.x, o.y + 29.0f, o.w, o.h - 30.0f};
        if (!supervisor_.IsTracked(node)) {
            k_.TextCenter(body.x + body.w * 0.5f, body.y + body.h * 0.5f - 6.0f, "Press Save & Run", p.text_muted, type::kSm, Face::Bold);
            k_.TextCenter(body.x + body.w * 0.5f, body.y + body.h * 0.5f + 12.0f, "stdout / stderr appear here", p.text_faint, type::kXs);
        } else {
            const auto& log = supervisor_.GetLog(node);
            console_panel_.Begin(ui, console_scroll_, body.x, body.y, body.w, body.h, k_.in, k_.in.wheel);
            bool stick = console_scroll_.NearBottom();
            float y = body.y + 6.0f - console_scroll_.offset.value;
            const float top = y;
            for (const auto& ln : log) {
                if (y + 16.0f >= body.y && y <= body.B()) k_.Text(body.x + 12.0f, y, k_.Fit(ln.text, body.w - 24.0f, type::kXs, Face::Mono), ln.is_stderr ? p.danger : p.text_primary, type::kXs, Face::Mono);
                y += 16.0f;
            }
            console_panel_.End(ui, p, console_scroll_, (y - top) + 12.0f, dt);
            if (stick && console_scroll_.MaxOffset() > 0) console_scroll_.ScrollToBottom();
        }
    }
}

}  // namespace homeorhesis
