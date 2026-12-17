// app.cpp - frame loop, layout, input routing, simulation tick, commands and undo.

#include "app/app.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include "app/paths.h"

namespace homeorhesis {

namespace {
constexpr float kToolbarH = 52.0f;
constexpr float kStatusH = 26.0f;
constexpr float kSidebarW = 256.0f;
constexpr float kInspectorW = 316.0f;
constexpr float kDockHeaderH = 38.0f;
}  // namespace

AppCore::AppCore() = default;
AppCore::~AppCore() = default;

// ======================================================================================================
// Init / shutdown
// ======================================================================================================

bool AppCore::Init(const std::string& path_arg) {
    projects_dir_ = paths::ProjectsDir();
    std::string open_file;
    if (!path_arg.empty()) {
        std::error_code ec;
        if (std::filesystem::is_directory(path_arg, ec)) {
            projects_dir_ = path_arg;
        } else {
            open_file = path_arg;
            projects_dir_ = std::filesystem::absolute(path_arg).parent_path().string();
        }
    }
    LoadSettings();
    InitCommands();

    k_.get_clipboard = [this]() { return get_clipboard ? get_clipboard() : std::string(); };
    k_.set_clipboard = [this](const std::string& s) { if (set_clipboard) set_clipboard(s); };

    std::string err;
    if (!open_file.empty()) {
        if (!LoadProjectFile(open_file, &err)) {
            std::fprintf(stderr, "Could not open \"%s\": %s\n", open_file.c_str(), err.c_str());
            LoadTemplate(0);
        }
    } else {
        LoadTemplate(0);
    }
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    if (open_file.empty()) project_name_ = "Untitled";
    fit_pending_ = true;
    sidebar_t_.SnapTo(show_sidebar_ ? 1.0f : 0.0f);
    inspector_t_.SnapTo(show_inspector_ ? 1.0f : 0.0f);
    dock_t_.SnapTo(show_dock_ ? 1.0f : 0.0f);

    if (open_file.empty() && !std::getenv("HOMEORHESIS_SCRIPT")) { ScanProjects(); home_open_ = true; home_t_.SnapTo(1.0f); }
    if (const char* script = std::getenv("HOMEORHESIS_SCRIPT")) ApplyDebugScript(script);
    return true;
}

void AppCore::Shutdown() {
    SaveSettings();
    supervisor_.StopAll();
}

std::string AppCore::WindowTitle() const {
    return project_name_ + (dirty_ ? "*" : "") + " - Homeorhesis";
}

// ======================================================================================================
// Frame
// ======================================================================================================

bool AppCore::OverlayActive() const {
    return modal_ != Modal::None || palette_open_ || menu_.open || home_open_;
}

void AppCore::ComputeLayout(float w, float h, float dt) {
    (void)dt;
    L_.toolbar = {0, 0, w, kToolbarH};
    L_.status = {0, h - kStatusH, w, kStatusH};
    float y0 = kToolbarH, y1 = h - kStatusH;
    float sw = kSidebarW * EaseOutCubic(sidebar_t_.value);
    float iw = kInspectorW * EaseOutCubic(inspector_t_.value);
    float dock_full = std::min(dock_h_, (y1 - y0) * 0.7f);
    float dh = (kDockHeaderH + (dock_full - kDockHeaderH)) * EaseOutCubic(dock_t_.value);
    L_.sidebar = {0, y0, sw, y1 - y0};
    L_.inspector = {w - iw, y0, iw, y1 - y0};
    float cx = sw, cw = std::max(100.0f, w - sw - iw);
    L_.dock = {cx, y1 - dh, cw, dh};
    L_.canvas = {cx, y0, cw, y1 - y0 - dh};
}

void AppCore::TickAnimations(float dt) {
    sidebar_t_.target = show_sidebar_ ? 1.0f : 0.0f;
    inspector_t_.target = show_inspector_ ? 1.0f : 0.0f;
    dock_t_.target = show_dock_ ? 1.0f : 0.0f;
    sidebar_t_.Update(dt);
    inspector_t_.Update(dt);
    dock_t_.Update(dt);
    pan_x_.Update(dt);
    pan_y_.Update(dt);
    zoom_.Update(dt);
    modal_t_.target = modal_ != Modal::None ? 1.0f : 0.0f;
    modal_t_.Update(dt);
    palette_t_.target = palette_open_ ? 1.0f : 0.0f;
    palette_t_.Update(dt);
    menu_.t.target = menu_.open ? 1.0f : 0.0f;
    menu_.t.Update(dt);
    for (auto& t : toasts_) t.age += dt;
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(), [](const Toast& t) { return t.age > t.life; }), toasts_.end());
    for (auto& f : fx_) f.age += dt;
    fx_.erase(std::remove_if(fx_.begin(), fx_.end(), [](const Fx& f) { return f.age > 0.9f; }), fx_.end());
    for (auto it = edge_flash_.begin(); it != edge_flash_.end();) {
        it->second -= dt * 1.6f;
        if (it->second <= 0.0f) it = edge_flash_.erase(it); else ++it;
    }
}

void AppCore::RunFrame(UiRenderer& ui, const UiInput& in, float dt) {
    ui_ = &ui;
    raw_in_ = in;
    W_ = ui.width();
    H_ = ui.height();
    time_since_start_ += dt;
    now_ = time_since_start_;

    const float anim_dt = animations_ ? dt : 0.3f;
    theme_.Update(anim_dt);
    static theme::Palette pal_copy;
    pal_copy = theme_.Current();
    if (!shadows_) pal_copy.shadow.a = 0.0f;
    pal_ = &pal_copy;

    TickSim(dt);
    ComputeLayout(W_, H_, dt);
    if (fit_pending_ && L_.canvas.w > 200) {
        FitView(false);
        fit_pending_ = false;
    }
    TickAnimations(anim_dt);

    UiInput effective = OverlayActive() ? Kit::Blocked(in) : in;
    k_.Begin(ui, pal_copy, effective, anim_dt, now_, W_, H_);

    ui.DrawRect(0, 0, W_, H_, pal_copy.bg);
    DrawCanvas(anim_dt);
    DrawSidebar(anim_dt);
    DrawInspector(anim_dt);
    DrawDock(anim_dt);
    DrawToolbar();
    DrawStatusBar();

    // Overlays get the real input; everything below was drawn with blocked input while one is open.
    k_.in = in;
    DrawHome(anim_dt);
    DrawOverlays(anim_dt);
    DrawToasts(anim_dt);
    k_.EndFrame();
}

// ======================================================================================================
// Simulation tick
// ======================================================================================================

void AppCore::TickSim(float dt) {
    const float speed = kSpeeds[speed_idx_];
    engine_.Update(dt, m_.sim_nodes, 1000.0f * speed);

    TickTraffic();
    TickAttackers(dt * speed);
    TickThreats();
    TickRetries();

    TickScenarioReplay();
    SyncCodeNodeStatus();
    ProcessSimEvents();
    stats_.Tick(engine_.NowMs(), engine_.InFlight().size(), dt);
}

void AppCore::ProcessSimEvents() {
    const auto& log = engine_.Log();
    if (!log.empty() && log.back().id < last_event_id_) last_event_id_ = 0;  // engine was reset
    int max_seen = last_event_id_;
    for (const sim::SimEvent& e : log) {
        if (e.id <= last_event_id_) continue;
        max_seen = std::max(max_seen, e.id);
        stats_.OnEvent(e);
        switch (e.type) {
            case sim::SimEvent::Type::Delivered:
                fx_.push_back({e.dest_id, 0, 0.0f});
                OnDelivered(e);
                break;
            case sim::SimEvent::Type::Failed:
                fx_.push_back({e.dest_id, 1, 0.0f});
                edge_flash_[EdgeKey(e.source_id, e.dest_id)] = 1.0f;
                OnFailed(e);
                break;
            case sim::SimEvent::Type::Info:
                fx_.push_back({e.dest_id, e.reason == sim::Reason::Breach ? 1 : 0, 0.0f});
                break;
            case sim::SimEvent::Type::NodeCrashed: fx_.push_back({e.source_id, 2, 0.0f}); break;
            case sim::SimEvent::Type::NodeRestarted: fx_.push_back({e.source_id, 3, 0.0f}); break;
            default: break;
        }
    }
    last_event_id_ = max_seen;
    if (fx_.size() > 120) fx_.erase(fx_.begin(), fx_.begin() + static_cast<long>(fx_.size() - 120));
}

void AppCore::StartScenarioReplay() {
    if (scenario_queue_.empty()) {
        ToastMsg("No scenario loaded - record one first or open a scenario file", 2);
        return;
    }
    engine_.SetSeed(scenario_seed_);
    ResetSimulation();
    scenario_cursor_ = 0;
    scenario_playing_ = true;
    engine_.Start();
    ToastMsg("Replaying scenario (" + std::to_string(scenario_queue_.size()) + " actions)", 1);
}

void AppCore::TickScenarioReplay() {
    if (!scenario_playing_) return;
    while (scenario_cursor_ < scenario_queue_.size() && engine_.NowMs() >= scenario_queue_[scenario_cursor_].time_ms) {
        const ScenarioAction& a = scenario_queue_[scenario_cursor_];
        switch (a.type) {
            case ScenarioAction::Type::Send:
                SendHop(a.from_id, a.to_id, a.label, sim::MsgMeta(), true);
                break;
            case ScenarioAction::Type::Crash: engine_.CrashNode(a.from_id, m_.sim_nodes); break;
            case ScenarioAction::Type::Restart: engine_.RestartNode(a.from_id, m_.sim_nodes); break;
        }
        ++scenario_cursor_;
    }
    if (scenario_cursor_ >= scenario_queue_.size()) {
        scenario_playing_ = false;
        ToastMsg("Scenario replay finished", 1);
    }
}

void AppCore::SetRunning(bool run) {
    if (run) engine_.Start(); else engine_.Pause();
}

void AppCore::ResetSimulation() {
    engine_.Reset();
    stats_.Reset();
    last_event_id_ = 0;
    auto_forward_last_id_ = 0;
    fx_.clear();
    edge_flash_.clear();
    attack_accum_.clear();
    ClearThreats();
    retries_.clear();
    breakers_.clear();
    net_latency_scale_ = 1.0f;
    scenario_playing_ = false;
    for (auto& kv : m_.sim_nodes) {
        auto cit = m_.code_nodes.find(kv.first);
        bool code = cit != m_.code_nodes.end() && cit->second.enabled;
        sim::NodeStatus keep = kv.second.status;
        kv.second.ResetRuntime();
        if (code) kv.second.status = keep;
    }
}

void AppCore::SendTestMessage(int node_id) {
    static int counter = 0;
    if (!engine_.IsRunning()) SetRunning(true);
    int sent = Dispatch(node_id, "msg #" + std::to_string(counter + 1), sim::MsgMeta(), 0.0f, true);
    if (sent == 0) {
        const GraphNode* n = m_.FindNode(node_id);
        ToastMsg((n ? n->label : std::string("Node")) + " has no outgoing connections", 2);
        return;
    }
    ++counter;
}

void AppCore::SendFromSelection() {
    if (sel_.empty()) {
        ToastMsg("Select a component first", 2);
        return;
    }
    for (int id : sel_) SendTestMessage(id);
}

void AppCore::ToggleCrash(int node_id) {
    auto it = m_.sim_nodes.find(node_id);
    if (it == m_.sim_nodes.end()) return;
    auto cit = m_.code_nodes.find(node_id);
    if (cit != m_.code_nodes.end() && cit->second.enabled) {
        ToastMsg("Code-based nodes follow their real process - use Start / Stop", 2);
        return;
    }
    if (it->second.status == sim::NodeStatus::Running) engine_.CrashNode(node_id, m_.sim_nodes);
    else engine_.RestartNode(node_id, m_.sim_nodes);
}

void AppCore::CrashSelection() {
    for (int id : sel_) ToggleCrash(id);
}

void AppCore::StartCodeNode(int node_id) {
    CodeNodeConfig& cc = m_.code_nodes[node_id];
    if (cc.command.empty()) {
        ToastMsg("Enter a command first", 2);
        return;
    }
    if (cc.port == 0) cc.port = next_code_port_++;
    std::vector<std::pair<std::string, std::string>> env = {
        {"DSSIM_NODE_ID", std::to_string(node_id)},
        {"DSSIM_NODE_PORT", std::to_string(cc.port)},
    };
    std::string error;
    if (!supervisor_.Start(node_id, cc.command, cc.dir, env, &error)) {
        ToastMsg("Could not start: " + error, 3);
    }
}

void AppCore::StopCodeNode(int node_id) { supervisor_.Stop(node_id); }

void AppCore::SyncCodeNodeStatus() {
    supervisor_.Update();
    for (auto& kv : m_.code_nodes) {
        if (!kv.second.enabled) continue;
        auto sit = m_.sim_nodes.find(kv.first);
        if (sit == m_.sim_nodes.end()) continue;
        process::ProcessState ps = supervisor_.GetState(kv.first);
        if (ps == process::ProcessState::Running) sit->second.status = sim::NodeStatus::Running;
        else if (ps == process::ProcessState::Exited || ps == process::ProcessState::FailedToStart) sit->second.status = sim::NodeStatus::Crashed;
        else sit->second.status = sim::NodeStatus::Stopped;
    }
}

// ======================================================================================================
// Undo / redo and model operations
// ======================================================================================================

void AppCore::PushUndo() {
    undo_.push_back(m_);
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
    dirty_ = true;
}

namespace {
// Restores `snap` into `live`, but keeps the runtime status of nodes that exist in both (a crash is not an
// edit and must not be undone with the topology).
void RestoreKeepingStatus(Model& live, Model&& snap) {
    for (auto& kv : snap.sim_nodes) {
        auto it = live.sim_nodes.find(kv.first);
        if (it != live.sim_nodes.end()) kv.second.status = it->second.status;
    }
    live = std::move(snap);
}
}  // namespace

void AppCore::Undo() {
    if (undo_.empty()) {
        ToastMsg("Nothing to undo");
        return;
    }
    redo_.push_back(m_);
    Model snap = std::move(undo_.back());
    undo_.pop_back();
    RestoreKeepingStatus(m_, std::move(snap));
    sel_.erase(std::remove_if(sel_.begin(), sel_.end(), [&](int id) { return !m_.FindNode(id); }), sel_.end());
    if (sel_edge_a_ >= 0 && !m_.HasEdge(sel_edge_a_, sel_edge_b_)) sel_edge_a_ = sel_edge_b_ = -1;
    if (sel_group_ >= 0 && !m_.FindGroup(sel_group_)) sel_group_ = -1;
    dirty_ = true;
}

void AppCore::Redo() {
    if (redo_.empty()) {
        ToastMsg("Nothing to redo");
        return;
    }
    undo_.push_back(m_);
    Model snap = std::move(redo_.back());
    redo_.pop_back();
    RestoreKeepingStatus(m_, std::move(snap));
    sel_.erase(std::remove_if(sel_.begin(), sel_.end(), [&](int id) { return !m_.FindNode(id); }), sel_.end());
    if (sel_edge_a_ >= 0 && !m_.HasEdge(sel_edge_a_, sel_edge_b_)) sel_edge_a_ = sel_edge_b_ = -1;
    dirty_ = true;
}

int AppCore::AddNodeAt(sim::NodeKind kind, float wx, float wy, bool select) {
    PushUndo();
    Vec2 s = SnapWorld({wx, wy});
    int id = m_.AddNode(kind, s.x, s.y);
    if (select) {
        sel_.assign(1, id);
        sel_edge_a_ = sel_edge_b_ = -1;
        sel_group_ = -1;
    }
    return id;
}

void AppCore::DeleteSelection() {
    if (sel_edge_a_ >= 0) {
        PushUndo();
        m_.RemoveEdge(sel_edge_a_, sel_edge_b_);
        sel_edge_a_ = sel_edge_b_ = -1;
        return;
    }
    if (sel_.empty() && sel_group_ >= 0) {
        PushUndo();
        m_.groups.erase(std::remove_if(m_.groups.begin(), m_.groups.end(), [&](const NodeGroup& g) { return g.id == sel_group_; }), m_.groups.end());
        sel_group_ = -1;
        return;
    }
    if (sel_.empty()) return;
    PushUndo();
    int n = static_cast<int>(sel_.size());
    for (int id : sel_) {
        supervisor_.Stop(id);
        m_.RemoveNode(id);
    }
    sel_.clear();
    ToastMsg(n == 1 ? "Component deleted - Ctrl+Z to undo" : std::to_string(n) + " components deleted - Ctrl+Z to undo");
}

void AppCore::DuplicateSelection() {
    if (sel_.empty()) return;
    PushUndo();
    std::unordered_map<int, int> remap;
    std::vector<int> created;
    for (int id : sel_) {
        const GraphNode* src = m_.FindNode(id);
        if (!src) continue;
        GraphNode copy = *src;
        copy.id = m_.next_node_id++;
        copy.x += kGridWorld * 2.0f;
        copy.y += kGridWorld * 2.0f;
        copy.label = src->label + " copy";
        m_.nodes.push_back(copy);
        m_.sim_nodes[copy.id] = m_.sim_nodes[id];
        m_.sim_nodes[copy.id].status = sim::NodeStatus::Running;
        auto cit = m_.code_nodes.find(id);
        if (cit != m_.code_nodes.end()) {
            CodeNodeConfig cc = cit->second;
            cc.port = 0;
            m_.code_nodes[copy.id] = cc;
        }
        remap[id] = copy.id;
        created.push_back(copy.id);
    }
    std::vector<GraphEdge> new_edges;
    for (const GraphEdge& e : m_.edges) {
        auto a = remap.find(e.from_id), b = remap.find(e.to_id);
        if (a != remap.end() && b != remap.end()) {
            new_edges.push_back({a->second, b->second});
            auto sit = m_.sim_edges.find(EdgeKey(e.from_id, e.to_id));
            if (sit != m_.sim_edges.end()) m_.sim_edges[EdgeKey(a->second, b->second)] = sit->second;
        }
    }
    for (auto& e : new_edges) m_.edges.push_back(e);
    sel_ = created;
    ToastMsg(std::to_string(created.size()) + (created.size() == 1 ? " component duplicated" : " components duplicated"), 1);
}

void AppCore::GroupSelection() {
    if (sel_.size() < 2) {
        ToastMsg("Select two or more components to group them", 2);
        return;
    }
    PushUndo();
    NodeGroup g;
    g.id = m_.next_group_id++;
    g.label = "Group " + std::to_string(g.id);
    g.member_ids = sel_;
    // A component belongs to one group at a time.
    for (auto& other : m_.groups)
        other.member_ids.erase(std::remove_if(other.member_ids.begin(), other.member_ids.end(),
                                              [&](int id) { return IsSelected(id); }), other.member_ids.end());
    m_.groups.erase(std::remove_if(m_.groups.begin(), m_.groups.end(), [](const NodeGroup& x) { return x.member_ids.size() < 2; }), m_.groups.end());
    m_.groups.push_back(g);
    sel_group_ = g.id;
    sel_.clear();
    ToastMsg("Grouped into \"" + g.label + "\"", 1);
}

void AppCore::UngroupSelection() {
    bool any = false;
    PushUndo();
    if (sel_group_ >= 0) {
        m_.groups.erase(std::remove_if(m_.groups.begin(), m_.groups.end(), [&](const NodeGroup& g) { return g.id == sel_group_; }), m_.groups.end());
        sel_group_ = -1;
        any = true;
    }
    for (int id : sel_) {
        for (auto& g : m_.groups) {
            auto it = std::find(g.member_ids.begin(), g.member_ids.end(), id);
            if (it != g.member_ids.end()) {
                g.member_ids.erase(it);
                any = true;
            }
        }
    }
    m_.groups.erase(std::remove_if(m_.groups.begin(), m_.groups.end(), [](const NodeGroup& g) { return g.member_ids.size() < 2; }), m_.groups.end());
    if (!any) {
        undo_.pop_back();
        ToastMsg("Nothing to ungroup", 2);
    }
}

void AppCore::SelectAll() {
    sel_.clear();
    for (auto& n : m_.nodes) sel_.push_back(n.id);
    sel_edge_a_ = sel_edge_b_ = -1;
    sel_group_ = -1;
}

void AppCore::ClearSelection() {
    sel_.clear();
    sel_edge_a_ = sel_edge_b_ = -1;
    sel_group_ = -1;
}

void AppCore::SelectNode(int id, bool additive) {
    sel_edge_a_ = sel_edge_b_ = -1;
    sel_group_ = -1;
    if (additive) {
        auto it = std::find(sel_.begin(), sel_.end(), id);
        if (it != sel_.end()) sel_.erase(it); else sel_.push_back(id);
    } else {
        sel_.assign(1, id);
    }
}

void AppCore::AlignSelection(int mode) {
    if (sel_.size() < 2) return;
    PushUndo();
    std::vector<GraphNode*> ns;
    for (int id : sel_) if (GraphNode* n = m_.FindNode(id)) ns.push_back(n);
    if (ns.size() < 2) return;
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
    for (auto* n : ns) {
        minx = std::min(minx, n->x); maxx = std::max(maxx, n->x);
        miny = std::min(miny, n->y); maxy = std::max(maxy, n->y);
    }
    switch (mode) {
        case 0: for (auto* n : ns) n->x = minx; break;
        case 1: for (auto* n : ns) n->x = (minx + maxx) * 0.5f; break;
        case 2: for (auto* n : ns) n->x = maxx; break;
        case 3: for (auto* n : ns) n->y = miny; break;
        case 4: for (auto* n : ns) n->y = (miny + maxy) * 0.5f; break;
        case 5: for (auto* n : ns) n->y = maxy; break;
        case 6:
        case 7: {
            bool h = mode == 6;
            std::sort(ns.begin(), ns.end(), [&](GraphNode* a, GraphNode* b) { return h ? a->x < b->x : a->y < b->y; });
            float lo = h ? minx : miny, hi = h ? maxx : maxy;
            for (size_t i = 0; i < ns.size(); ++i) {
                float v = lo + (hi - lo) * static_cast<float>(i) / static_cast<float>(ns.size() - 1);
                if (h) ns[i]->x = v; else ns[i]->y = v;
            }
            break;
        }
        default: break;
    }
}

void AppCore::ToastMsg(const std::string& text, int kind) {
    Toast t;
    t.text = text;
    t.kind = kind;
    t.life = kind >= 2 ? 4.5f : 3.0f;
    toasts_.push_back(t);
    if (toasts_.size() > 5) toasts_.erase(toasts_.begin());
}

// ======================================================================================================
// Input
// ======================================================================================================

void AppCore::OnChar(unsigned int codepoint) {
    if (code_focus_ && k_.focus_id == 0 && modal_ == Modal::None && !palette_open_) { CodeChar(codepoint); return; }
    k_.OnChar(codepoint);
}

void AppCore::OnDrop(const std::vector<std::string>& dropped) {
    if (dropped.empty()) return;
    const std::string& path = dropped.front();
    std::string text, err;
    {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            ToastMsg("Could not read the dropped file", 3);
            return;
        }
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
        std::fclose(f);
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(text, &root, &perr)) {
        ToastMsg("Not a valid JSON file: " + perr, 3);
        return;
    }
    std::string format = root.Find("format") ? root.Find("format")->AsString() : "";
    if (paths::FormatIs(format, "project")) {
        if (LoadProjectFile(path, &err)) ToastMsg("Opened " + project_name_, 1); else ToastMsg("Open failed: " + err, 3);
    } else if (paths::FormatIs(format, "scenario")) {
        if (LoadScenarioFile(path, &err)) ToastMsg("Scenario loaded - use Replay to play it", 1); else ToastMsg("Load failed: " + err, 3);
    } else {
        ToastMsg("Not a Homeorhesis project or scenario file", 2);
    }
}

void AppCore::OnKey(int key, int action, int mods) {
    if (action == GLFW_RELEASE) return;
    const bool press = action == GLFW_PRESS;
    if (palette_open_ && (key == GLFW_KEY_DOWN || key == GLFW_KEY_UP || key == GLFW_KEY_PAGE_DOWN || key == GLFW_KEY_PAGE_UP)) {
        int n = static_cast<int>(FilterCommands(palette_query_).size());
        if (n > 0) {
            if (key == GLFW_KEY_DOWN) palette_sel_ = (palette_sel_ + 1) % n;
            else if (key == GLFW_KEY_UP) palette_sel_ = (palette_sel_ + n - 1) % n;
            else if (key == GLFW_KEY_PAGE_DOWN) palette_sel_ = std::min(n - 1, palette_sel_ + 6);
            else palette_sel_ = std::max(0, palette_sel_ - 6);
        }
        return;
    }
    // While a text field has focus every plain key belongs to it: Space, R, T, X, Delete... must never
    // trigger the global shortcuts (this is what used to make renaming a component impossible - typing a
    // space started the simulation, an 'x' crashed the component, Delete removed it).
    if (k_.focus_id != 0 && k_.focus_id == Id("term_in") && (key == GLFW_KEY_UP || key == GLFW_KEY_DOWN) && !term_hist_.empty()) {
        if (key == GLFW_KEY_UP) term_hist_pos_ = term_hist_pos_ < 0 ? static_cast<int>(term_hist_.size()) - 1 : std::max(0, term_hist_pos_ - 1);
        else term_hist_pos_ = term_hist_pos_ < 0 ? -1 : term_hist_pos_ + 1 >= static_cast<int>(term_hist_.size()) ? -1 : term_hist_pos_ + 1;
        term_in_ = term_hist_pos_ < 0 ? "" : term_hist_[term_hist_pos_];
        k_.edit.SetText(term_in_);
        return;
    }
    if (home_open_ && modal_ == Modal::None && !palette_open_ && !menu_.open) {
        if (key == GLFW_KEY_ESCAPE && !m_.nodes.empty()) { CloseHome(); return; }
        if (!(mods & GLFW_MOD_CONTROL)) return;
    }
    if (code_focus_) {
        if (k_.focus_id != 0 || modal_ != Modal::None || palette_open_ || menu_.open) code_focus_ = false;
        else {
            if (CodeKey(key, mods)) return;
            if (!(mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER))) return;
        }
    }
    if (k_.focus_id != 0) {
        if (k_.OnKey(key, mods)) return;
        if (!(mods & (GLFW_MOD_CONTROL | GLFW_MOD_ALT | GLFW_MOD_SUPER))) return;
    }

    const bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;

    if (key == GLFW_KEY_ESCAPE && press) {
        if (k_.focus_id != 0) { k_.Blur(); return; }
        if (menu_.open) { CloseMenu(); return; }
        if (palette_open_) { ClosePalette(); return; }
        if (modal_ != Modal::None) { CloseModal(); return; }
        if (drag_.kind == DragKind::Connect || drag_.kind == DragKind::PaletteItem) { drag_ = Drag(); pal_drag_kind_ = -1; return; }
        if (rename_node_ >= 0 || rename_group_ >= 0) { rename_node_ = rename_group_ = -1; return; }
        ClearSelection();
        return;
    }

    if (palette_open_) {
        auto results = FilterCommands(palette_query_);
        int n = static_cast<int>(results.size());
        if (key == GLFW_KEY_DOWN && n > 0) palette_sel_ = (palette_sel_ + 1) % n;
        else if (key == GLFW_KEY_UP && n > 0) palette_sel_ = (palette_sel_ + n - 1) % n;
        else if (key == GLFW_KEY_PAGE_DOWN && n > 0) palette_sel_ = std::min(n - 1, palette_sel_ + 6);
        else if (key == GLFW_KEY_PAGE_UP && n > 0) palette_sel_ = std::max(0, palette_sel_ - 6);
        else if (ctrl && (key == GLFW_KEY_K || key == GLFW_KEY_P) && press) ClosePalette();
        return;
    }
    if (menu_.open || modal_ != Modal::None) {
        if (ctrl && press && key == GLFW_KEY_K) { CloseMenu(); CloseModal(); OpenPalette(); }
        return;
    }
    if (!press && !(key == GLFW_KEY_LEFT || key == GLFW_KEY_RIGHT || key == GLFW_KEY_UP || key == GLFW_KEY_DOWN)) return;
    HandleGlobalKey(key, mods);
}

void AppCore::HandleGlobalKey(int key, int mods) {
    const bool ctrl = (mods & GLFW_MOD_CONTROL) != 0;
    const bool shift = (mods & GLFW_MOD_SHIFT) != 0;

    if (ctrl) {
        switch (key) {
            case GLFW_KEY_K: case GLFW_KEY_P: OpenPalette(); return;
            case GLFW_KEY_S: if (shift) { OpenModal(Modal::Projects); } else QuickSave(); return;
            case GLFW_KEY_O: OpenModal(Modal::Projects); return;
            case GLFW_KEY_N: OpenModal(Modal::Templates); return;
            case GLFW_KEY_Z: if (shift) Redo(); else Undo(); return;
            case GLFW_KEY_Y: Redo(); return;
            case GLFW_KEY_A: SelectAll(); return;
            case GLFW_KEY_D: if (shift) DuplicateSelection(); else theme_.Toggle(); return;
            case GLFW_KEY_G: if (shift) UngroupSelection(); else GroupSelection(); return;
            case GLFW_KEY_B: show_sidebar_ = !show_sidebar_; return;
            case GLFW_KEY_I: show_inspector_ = !show_inspector_; return;
            case GLFW_KEY_J: show_dock_ = !show_dock_; return;
            case GLFW_KEY_E: OpenModal(Modal::Export); return;
            case GLFW_KEY_GRAVE_ACCENT: RunCommand("view.terminal"); return;
            case GLFW_KEY_COMMA: OpenModal(Modal::Settings); return;
            case GLFW_KEY_EQUAL: case GLFW_KEY_KP_ADD: ZoomAt(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f, 1.2f); return;
            case GLFW_KEY_MINUS: case GLFW_KEY_KP_SUBTRACT: ZoomAt(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f, 1.0f / 1.2f); return;
            case GLFW_KEY_0: {
                float cx = L_.canvas.x + L_.canvas.w * 0.5f, cy = L_.canvas.y + L_.canvas.h * 0.5f;
                ZoomAt(cx, cy, 1.0f / zoom_.target);
                return;
            }
            case GLFW_KEY_Q:
                if (dirty_ && !quit_confirm_) {
                    quit_confirm_ = true;
                    ToastMsg("Unsaved changes - press Ctrl+Q again to quit without saving", 2);
                } else if (request_quit) request_quit();
                return;
            default: return;
        }
    }

    switch (key) {
        case GLFW_KEY_SPACE: SetRunning(!engine_.IsRunning()); break;
        case GLFW_KEY_PERIOD: engine_.Step(100.0f, m_.sim_nodes); break;
        case GLFW_KEY_R: ResetSimulation(); ToastMsg("Simulation reset"); break;
        case GLFW_KEY_DELETE: case GLFW_KEY_BACKSPACE: DeleteSelection(); break;
        case GLFW_KEY_F: FitView(true, shift); break;
        case GLFW_KEY_V: tool_ = Tool::Select; break;
        case GLFW_KEY_H: tool_ = Tool::Pan; break;
        case GLFW_KEY_T: SendFromSelection(); break;
        case GLFW_KEY_X: CrashSelection(); break;
        case GLFW_KEY_F2: case GLFW_KEY_ENTER:
            if (sel_.size() == 1) rename_node_ = sel_[0];
            else if (sel_group_ >= 0) rename_group_ = sel_group_;
            break;
        case GLFW_KEY_F1: OpenModal(Modal::Help); break;
        case GLFW_KEY_SLASH: if (shift) OpenModal(Modal::Help); break;
        case GLFW_KEY_1: case GLFW_KEY_2: case GLFW_KEY_3: case GLFW_KEY_4: case GLFW_KEY_5:
            speed_idx_ = key - GLFW_KEY_1;
            break;
        case GLFW_KEY_LEFT: case GLFW_KEY_RIGHT: case GLFW_KEY_UP: case GLFW_KEY_DOWN: {
            if (sel_.empty()) break;
            float step = shift ? kGridWorld * 2.0f : (snap_ ? kGridWorld : 4.0f);
            float dx = key == GLFW_KEY_LEFT ? -step : key == GLFW_KEY_RIGHT ? step : 0.0f;
            float dy = key == GLFW_KEY_UP ? -step : key == GLFW_KEY_DOWN ? step : 0.0f;
            PushUndo();
            for (int id : sel_) if (GraphNode* n = m_.FindNode(id)) { n->x += dx; n->y += dy; }
            break;
        }
        default: break;
    }
}

// ======================================================================================================
// Commands
// ======================================================================================================

void AppCore::InitCommands() {
    commands_.clear();
    auto add = [&](const char* id, const char* label, const char* cat, const char* sc, Icon icon, std::function<void()> run,
                   std::function<bool()> enabled = nullptr) {
        Command c;
        c.id = id; c.label = label; c.category = cat; c.shortcut = sc; c.icon = icon;
        c.run = std::move(run);
        c.enabled = std::move(enabled);
        commands_.push_back(std::move(c));
    };
    auto has_sel = [this]() { return !sel_.empty(); };

    add("sim.toggle", "Run / pause simulation", "Simulation", "Space", Icon::Play, [this]() { SetRunning(!engine_.IsRunning()); });
    add("sim.step", "Step forward 100 ms", "Simulation", ".", Icon::Step, [this]() { engine_.Step(100.0f, m_.sim_nodes); });
    add("sim.reset", "Reset simulation", "Simulation", "R", Icon::Reset, [this]() { ResetSimulation(); ToastMsg("Simulation reset"); });
    add("sim.send", "Send test message from selection", "Simulation", "T", Icon::Send, [this]() { SendFromSelection(); }, has_sel);
    add("sim.crash", "Crash / restart selected component", "Simulation", "X", Icon::Power, [this]() { CrashSelection(); }, has_sel);
    for (int i = 0; i < kSpeedCount; ++i) {
        static const char* ids[] = {"sim.speed.0", "sim.speed.1", "sim.speed.2", "sim.speed.3", "sim.speed.4"};
        static const char* labels[] = {"Speed: 0.25x (slow motion)", "Speed: 0.5x", "Speed: 1x (real time)", "Speed: 2x", "Speed: 4x (fast forward)"};
        static const char* keys[] = {"1", "2", "3", "4", "5"};
        add(ids[i], labels[i], "Simulation", keys[i], Icon::Clock, [this, i]() { speed_idx_ = i; });
    }
    add("sim.autoforward", "Toggle auto-forward downstream", "Simulation", "", Icon::Link, [this]() { auto_forward_ = !auto_forward_; ToastMsg(auto_forward_ ? "Auto-forward on" : "Auto-forward off"); });
    add("scn.save", "Save recorded scenario", "Scenario", "", Icon::Record, [this]() {
        std::string err;
        std::string path = (std::filesystem::path(projects_dir_) / (project_name_ + ".scenario.json")).string();
        if (SaveScenario(path, &err)) ToastMsg("Scenario saved to " + path, 1); else ToastMsg(err, 2);
    });
    add("scn.replay", "Replay loaded scenario", "Scenario", "", Icon::Play, [this]() { StartScenarioReplay(); });

    add("file.new", "New project from template...", "File", "Ctrl+N", Icon::File, [this]() { OpenModal(Modal::Templates); });
    add("file.open", "Open project...", "File", "Ctrl+O", Icon::Open, [this]() { OpenModal(Modal::Projects); });
    add("file.save", "Save project", "File", "Ctrl+S", Icon::Save, [this]() { QuickSave(); });
    add("file.saveas", "Save project as...", "File", "Ctrl+Shift+S", Icon::Save, [this]() { OpenModal(Modal::Projects); });

    add("edit.undo", "Undo", "Edit", "Ctrl+Z", Icon::Undo, [this]() { Undo(); });
    add("edit.redo", "Redo", "Edit", "Ctrl+Shift+Z", Icon::Redo, [this]() { Redo(); });
    add("edit.selectall", "Select all", "Edit", "Ctrl+A", Icon::Cursor, [this]() { SelectAll(); });
    add("edit.duplicate", "Duplicate selection", "Edit", "Ctrl+Shift+D", Icon::Copy, [this]() { DuplicateSelection(); }, has_sel);
    add("edit.delete", "Delete selection", "Edit", "Del", Icon::Trash, [this]() { DeleteSelection(); }, has_sel);
    add("edit.group", "Group selected components", "Edit", "Ctrl+G", Icon::Layers, [this]() { GroupSelection(); }, [this]() { return sel_.size() >= 2; });
    add("edit.ungroup", "Ungroup", "Edit", "Ctrl+Shift+G", Icon::Ungroup, [this]() { UngroupSelection(); });
    static const char* align_ids[] = {"align.l", "align.c", "align.r", "align.t", "align.m", "align.b", "align.dh", "align.dv"};
    static const char* align_labels[] = {"Align left", "Align centres (horizontal)", "Align right", "Align top", "Align middles (vertical)", "Align bottom", "Distribute horizontally", "Distribute vertically"};
    for (int i = 0; i < 8; ++i) add(align_ids[i], align_labels[i], "Arrange", "", Icon::Grid, [this, i]() { AlignSelection(i); }, [this]() { return sel_.size() >= 2; });

    add("view.fit", "Fit diagram to view", "View", "F", Icon::Fit, [this]() { FitView(true); });
    add("view.fitsel", "Zoom to selection", "View", "Shift+F", Icon::Fit, [this]() { FitView(true, true); }, has_sel);
    add("view.zoomin", "Zoom in", "View", "Ctrl+=", Icon::Plus, [this]() { ZoomAt(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f, 1.25f); });
    add("view.zoomout", "Zoom out", "View", "Ctrl+-", Icon::Minus, [this]() { ZoomAt(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f, 0.8f); });
    add("view.sidebar", "Toggle components sidebar", "View", "Ctrl+B", Icon::SidebarLeft, [this]() { show_sidebar_ = !show_sidebar_; });
    add("view.inspector", "Toggle inspector", "View", "Ctrl+I", Icon::SidebarRight, [this]() { show_inspector_ = !show_inspector_; });
    add("view.dock", "Toggle timeline & metrics panel", "View", "Ctrl+J", Icon::PanelBottom, [this]() { show_dock_ = !show_dock_; });
    add("view.timeline", "Show timeline", "View", "", Icon::List, [this]() { dock_tab_ = DockTab::Timeline; show_dock_ = true; });
    add("view.metrics", "Show metrics", "View", "", Icon::Chart, [this]() { dock_tab_ = DockTab::Metrics; show_dock_ = true; });
    add("file.export", "Export diagram as image...", "File", "Ctrl+E", Icon::Image, [this]() { OpenModal(Modal::Export); });
    add("file.home", "Go to Home", "File", "", Icon::Home, [this]() { OpenHome(); });
    add("view.threats", "Open Threats & scenarios", "Security", "", Icon::Skull, [this]() { dock_tab_ = DockTab::Threats; show_dock_ = true; dock_h_ = std::max(dock_h_, 280.0f); });
    add("view.terminal", "Open Terminal", "View", "Ctrl+`", Icon::Terminal, [this]() { dock_tab_ = DockTab::Terminal; show_dock_ = true; dock_h_ = std::max(dock_h_, 300.0f); k_.Focus(Id("term_in"), term_in_, false); });
    add("view.code", "Open Code editor", "View", "", Icon::Code, [this]() { dock_tab_ = DockTab::Code; show_dock_ = true; dock_h_ = std::max(dock_h_, 380.0f); });
    add("threat.chaos", "Threat: Chaos monkey", "Security", "", Icon::Sparkle, [this]() { LaunchScenarioCard(7); });
    add("threat.congest", "Threat: Network congestion", "Security", "", Icon::Activity, [this]() { LaunchScenarioCard(6); });
    add("threat.ddos", "Threat: DDoS flood", "Security", "", Icon::Skull, [this]() { LaunchScenarioCard(0); });
    add("threat.sqli", "Threat: SQL injection", "Security", "", Icon::Code, [this]() { LaunchScenarioCard(2); });
    add("threat.calm", "Stop all threats", "Security", "", Icon::Shield, [this]() { TermExec("calm"); });
    add("view.console", "Show console", "View", "", Icon::Terminal, [this]() { dock_tab_ = DockTab::Console; show_dock_ = true; });
    add("view.minimap", "Toggle minimap", "View", "", Icon::Map, [this]() { minimap_ = !minimap_; });
    add("view.labels", "Toggle connection labels", "View", "", Icon::Link, [this]() { edge_labels_ = !edge_labels_; });
    add("view.theme", "Toggle dark / light theme", "View", "Ctrl+D", Icon::Moon, [this]() { theme_.Toggle(); });
    add("view.select", "Select tool", "View", "V", Icon::Cursor, [this]() { tool_ = Tool::Select; });
    add("view.pan", "Pan tool", "View", "H", Icon::Hand, [this]() { tool_ = Tool::Pan; });

    for (int k = 0; k < sim::kNodeKindCount; ++k) {
        sim::NodeKind kind = static_cast<sim::NodeKind>(k);
        static std::string labels[sim::kNodeKindCount];
        labels[k] = std::string("Add ") + sim::NodeKindLabel(kind);
        Command c;
        c.id = std::string("add.") + sim::NodeKindKey(kind);
        c.label = labels[k];
        c.category = "Components";
        c.icon = Icon::Plus;
        c.run = [this, kind]() {
            Vec2 w = ToWorld(L_.canvas.x + L_.canvas.w * 0.5f, L_.canvas.y + L_.canvas.h * 0.5f);
            AddNodeAt(kind, w.x + static_cast<float>(m_.nodes.size() % 5) * 24.0f, w.y + static_cast<float>(m_.nodes.size() % 4) * 24.0f);
        };
        commands_.push_back(std::move(c));
    }

    add("app.settings", "Open settings", "App", "Ctrl+,", Icon::Gear, [this]() { OpenModal(Modal::Settings); });
    add("app.help", "Keyboard shortcuts", "App", "F1", Icon::Keyboard, [this]() { OpenModal(Modal::Help); });
    add("app.quit", "Quit", "App", "Ctrl+Q", Icon::Power, [this]() { if (request_quit) request_quit(); });
}

void AppCore::RunCommand(const std::string& id) {
    for (auto& c : commands_) {
        if (c.id == id) {
            if (c.run) c.run();
            return;
        }
    }
}

// Debug hook (HOMEORHESIS_SCRIPT="light;run;metrics;select:Worker;modal:help") used for automated screenshots.
void AppCore::ApplyDebugScript(const std::string& script) {
    size_t pos = 0;
    while (pos <= script.size()) {
        size_t semi = script.find(';', pos);
        std::string op = script.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
        pos = semi == std::string::npos ? script.size() + 1 : semi + 1;
        if (op == "light") theme_.SetMode(theme::Mode::Light, false);
        else if (op == "run") SetRunning(true);
        else if (op == "metrics") dock_tab_ = DockTab::Metrics;
        else if (op == "console") dock_tab_ = DockTab::Console;
        else if (op == "threats") { dock_tab_ = DockTab::Threats; dock_h_ = 300; }
        else if (op == "terminal") { dock_tab_ = DockTab::Terminal; dock_h_ = 320; }
        else if (op == "code") { dock_tab_ = DockTab::Code; dock_h_ = 400; }
        else if (op == "home") OpenHome();
        else if (op.rfind("term:", 0) == 0) { TermExec(op.substr(5)); }
        else if (op.rfind("export:", 0) == 0) { std::string e; ExportDiagram(op.substr(7), op.find(".svg") != std::string::npos ? 2 : op.find(".jpg") != std::string::npos ? 1 : 0, 2, false, &e); if (!e.empty()) std::fprintf(stderr, "%s\n", e.c_str()); }
        else if (op == "exportmodal") OpenModal(Modal::Export);
        else if (op == "palette") OpenPalette();
        else if (op == "traffic") {
            for (auto& kv : m_.sim_nodes) if (kv.second.kind == sim::NodeKind::Client) { kv.second.traffic_mode = sim::TrafficMode::Interval; kv.second.traffic_interval_s = 0.4f; }
        } else if (op.rfind("modal:", 0) == 0) {
            std::string m = op.substr(6);
            if (m == "settings") OpenModal(Modal::Settings);
            else if (m == "help") OpenModal(Modal::Help);
            else if (m == "projects") OpenModal(Modal::Projects);
            else if (m == "templates") OpenModal(Modal::Templates);
        } else if (op.rfind("select:", 0) == 0) {
            std::string name = op.substr(7);
            for (auto& n : m_.nodes) if (n.label == name) { sel_.assign(1, n.id); }
        } else if (op == "selall") SelectAll();
        else if (op == "group") GroupSelection();
        else if (op == "empty") { m_.Clear(); }
        else if (op.rfind("template:", 0) == 0) LoadTemplate(std::atoi(op.c_str() + 9));
    }
}

}  // namespace homeorhesis
