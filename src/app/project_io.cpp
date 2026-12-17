// project_io.cpp - saving/loading projects, scenarios and settings, plus the built-in templates.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "app/app.h"
#include "app/paths.h"

namespace homeorhesis {

namespace fs = std::filesystem;

namespace {

bool ReadFile(const std::string& path, std::string* out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    *out = ss.str();
    return true;
}

bool WriteFile(const std::string& path, const std::string& text) {
    std::error_code ec;
    fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << text;
        if (!f) return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << text;
        return static_cast<bool>(f);
    }
    return true;
}

json::Value Num(double d) { return json::Value::Number(d); }
json::Value Str(const std::string& s) { return json::Value::String(s); }

double GetNum(const json::Value& o, const char* key, double fb) {
    const json::Value* v = o.Find(key);
    return v ? v->AsNumber(fb) : fb;
}
std::string GetStr(const json::Value& o, const char* key, const std::string& fb = "") {
    const json::Value* v = o.Find(key);
    return v ? v->AsString(fb) : fb;
}
bool GetBool(const json::Value& o, const char* key, bool fb) {
    const json::Value* v = o.Find(key);
    return v ? v->AsBool(fb) : fb;
}

std::string StemOf(const std::string& path) {
    std::string n = fs::path(path).filename().string();
    for (const char* ext : {".scenario.json", ".json"}) {
        std::string e = ext;
        if (n.size() > e.size() && n.compare(n.size() - e.size(), e.size(), e) == 0) return n.substr(0, n.size() - e.size());
    }
    return n;
}

}  // namespace

// ======================================================================================================
// Project JSON
// ======================================================================================================

std::string AppCore::BuildProjectJson() const {
    json::Value root = json::Value::Object();
    root.Set("format", Str("homeorhesis.project"));
    root.Set("version", Num(2));

    json::Value nodes = json::Value::Array();
    for (const GraphNode& n : m_.nodes) {
        json::Value jn = json::Value::Object();
        jn.Set("id", Num(n.id));
        jn.Set("label", Str(n.label));
        jn.Set("x", Num(n.x));
        jn.Set("y", Num(n.y));
        auto it = m_.sim_nodes.find(n.id);
        sim::SimNodeConfig cfg;
        if (it != m_.sim_nodes.end()) cfg = it->second;
        jn.Set("kind", Str(sim::NodeKindKey(cfg.kind)));
        jn.Set("latency_ms", Num(cfg.latency_ms));
        jn.Set("traffic_mode", Num(static_cast<int>(cfg.traffic_mode)));
        jn.Set("traffic_interval_s", Num(cfg.traffic_interval_s));
        jn.Set("traffic_min_s", Num(cfg.traffic_min_s));
        jn.Set("traffic_max_s", Num(cfg.traffic_max_s));
        jn.Set("burst_size", Num(cfg.burst_size));
        jn.Set("traffic_limit", Num(cfg.traffic_limit));
        jn.Set("instances", Num(cfg.instances));
        jn.Set("autoscale", json::Value::Bool(cfg.autoscale));
        jn.Set("max_instances", Num(cfg.max_instances));
        jn.Set("capacity_rps", Num(cfg.capacity_rps));
        jn.Set("queue_limit", Num(cfg.queue_limit));
        jn.Set("lb", Num(static_cast<int>(cfg.lb)));
        jn.Set("retries", Num(cfg.retries));
        jn.Set("timeout_ms", Num(cfg.timeout_ms));
        jn.Set("circuit_breaker", json::Value::Bool(cfg.circuit_breaker));
        jn.Set("rate_limit_rps", Num(cfg.rate_limit_rps));
        jn.Set("cache_hit_pct", Num(cfg.cache_hit_pct));
        jn.Set("block_pct", Num(cfg.block_pct));
        jn.Set("attack", Num(static_cast<int>(cfg.attack)));
        jn.Set("attack_rate", Num(cfg.attack_rate));
        auto cit = m_.code_nodes.find(n.id);
        if (cit != m_.code_nodes.end() && (cit->second.enabled || !cit->second.command.empty())) {
            json::Value jc = json::Value::Object();
            jc.Set("enabled", json::Value::Bool(cit->second.enabled));
            jc.Set("command", Str(cit->second.command));
            jc.Set("dir", Str(cit->second.dir));
            jc.Set("file", Str(cit->second.file));
            jn.Set("code", jc);
        }
        nodes.Push(jn);
    }
    root.Set("nodes", nodes);

    json::Value edges = json::Value::Array();
    for (const GraphEdge& e : m_.edges) {
        json::Value je = json::Value::Object();
        je.Set("from", Num(e.from_id));
        je.Set("to", Num(e.to_id));
        auto it = m_.sim_edges.find(EdgeKey(e.from_id, e.to_id));
        if (it != m_.sim_edges.end()) {
            je.Set("latency_ms", Num(it->second.latency_ms));
            je.Set("packet_loss_percent", Num(it->second.packet_loss_percent));
            je.Set("encrypted", json::Value::Bool(it->second.encrypted));
        }
        edges.Push(je);
    }
    root.Set("edges", edges);

    json::Value groups = json::Value::Array();
    for (const NodeGroup& g : m_.groups) {
        json::Value jg = json::Value::Object();
        jg.Set("id", Num(g.id));
        jg.Set("label", Str(g.label));
        json::Value members = json::Value::Array();
        for (int id : g.member_ids) members.Push(Num(id));
        jg.Set("member_ids", members);
        groups.Push(jg);
    }
    root.Set("groups", groups);
    root.Set("next_node_id", Num(m_.next_node_id));
    root.Set("next_group_id", Num(m_.next_group_id));

    json::Value view = json::Value::Object();
    view.Set("pan_x", Num(pan_x_.target));
    view.Set("pan_y", Num(pan_y_.target));
    view.Set("zoom", Num(zoom_.target));
    root.Set("view", view);
    return json::Serialize(root);
}

bool AppCore::ApplyProjectJson(const json::Value& root, std::string* err) {
    if (!root.Find("format") || !paths::FormatIs(GetStr(root, "format"), "project") || !root.Find("nodes")) {
        if (err) *err = "not a Homeorhesis project file";
        return false;
    }
    Model m;
    code_docs_.clear();
    code_focus_ = false;
    for (const json::Value& jn : root.Find("nodes")->arr_v) {
        GraphNode n;
        n.id = jn.Find("id") ? jn.Find("id")->AsInt() : 0;
        if (n.id <= 0 || m.FindNode(n.id)) continue;
        n.label = GetStr(jn, "label", "Node");
        n.x = static_cast<float>(GetNum(jn, "x", 0));
        n.y = static_cast<float>(GetNum(jn, "y", 0));
        sim::SimNodeConfig cfg = DefaultConfig(sim::NodeKindFromKey(GetStr(jn, "kind", "service")));
        auto F = [&](const char* k, float fb) { return static_cast<float>(GetNum(jn, k, fb)); };
        auto I = [&](const char* k, int fb) { return static_cast<int>(GetNum(jn, k, fb)); };
        cfg.latency_ms = F("latency_ms", cfg.latency_ms);
        if (double legacy = GetNum(jn, "traffic_per_sec", 0.0); legacy > 0.0) {  // files from the first version
            cfg.traffic_mode = sim::TrafficMode::Interval;
            cfg.traffic_interval_s = static_cast<float>(1.0 / legacy);
        }
        cfg.traffic_mode = static_cast<sim::TrafficMode>(std::clamp(I("traffic_mode", static_cast<int>(cfg.traffic_mode)), 0, 3));
        cfg.traffic_interval_s = F("traffic_interval_s", cfg.traffic_interval_s);
        cfg.traffic_min_s = F("traffic_min_s", cfg.traffic_min_s);
        cfg.traffic_max_s = F("traffic_max_s", cfg.traffic_max_s);
        cfg.burst_size = I("burst_size", cfg.burst_size);
        cfg.traffic_limit = I("traffic_limit", cfg.traffic_limit);
        cfg.instances = std::max(1, I("instances", cfg.instances));
        cfg.autoscale = GetBool(jn, "autoscale", cfg.autoscale);
        cfg.max_instances = std::max(1, I("max_instances", cfg.max_instances));
        cfg.capacity_rps = F("capacity_rps", cfg.capacity_rps);
        cfg.queue_limit = std::max(1, I("queue_limit", cfg.queue_limit));
        cfg.lb = static_cast<sim::LbAlgo>(std::clamp(I("lb", static_cast<int>(cfg.lb)), 0, 4));
        cfg.retries = std::clamp(I("retries", cfg.retries), 0, 10);
        cfg.timeout_ms = F("timeout_ms", cfg.timeout_ms);
        cfg.circuit_breaker = GetBool(jn, "circuit_breaker", cfg.circuit_breaker);
        cfg.rate_limit_rps = F("rate_limit_rps", cfg.rate_limit_rps);
        cfg.cache_hit_pct = F("cache_hit_pct", cfg.cache_hit_pct);
        cfg.block_pct = F("block_pct", cfg.block_pct);
        cfg.attack = static_cast<sim::AttackType>(std::clamp(I("attack", static_cast<int>(cfg.attack)), 0, 3));
        cfg.attack_rate = F("attack_rate", cfg.attack_rate);
        cfg.ResetRuntime();
        n.color = KindColor(cfg.kind);
        m.nodes.push_back(n);
        m.sim_nodes[n.id] = cfg;
        if (const json::Value* jc = jn.Find("code")) {
            CodeNodeConfig cc;
            cc.enabled = GetBool(*jc, "enabled", false);
            cc.command = GetStr(*jc, "command");
            cc.dir = GetStr(*jc, "dir", ".");
            cc.file = GetStr(*jc, "file");
            m.code_nodes[n.id] = cc;
        }
        m.next_node_id = std::max(m.next_node_id, n.id + 1);
    }
    if (const json::Value* je = root.Find("edges")) {
        for (const json::Value& e : je->arr_v) {
            int a = e.Find("from") ? e.Find("from")->AsInt() : 0;
            int b = e.Find("to") ? e.Find("to")->AsInt() : 0;
            if (!m.AddEdge(a, b)) continue;
            if (e.Find("latency_ms") || e.Find("packet_loss_percent") || e.Find("encrypted")) {
                SimEdgeConfig c;
                c.latency_ms = static_cast<float>(GetNum(e, "latency_ms", 0));
                c.packet_loss_percent = static_cast<float>(GetNum(e, "packet_loss_percent", 0));
                c.encrypted = GetBool(e, "encrypted", false);
                m.sim_edges[EdgeKey(a, b)] = c;
            }
        }
    }
    if (const json::Value* jg = root.Find("groups")) {
        for (const json::Value& g : jg->arr_v) {
            NodeGroup ng;
            ng.id = g.Find("id") ? g.Find("id")->AsInt() : 0;
            ng.label = GetStr(g, "label", "Group");
            if (const json::Value* mm = g.Find("member_ids"))
                for (const json::Value& v : mm->arr_v)
                    if (m.FindNode(v.AsInt())) ng.member_ids.push_back(v.AsInt());
            if (ng.id > 0 && ng.member_ids.size() >= 2) {
                m.groups.push_back(ng);
                m.next_group_id = std::max(m.next_group_id, ng.id + 1);
            }
        }
    }
    m.next_node_id = std::max(m.next_node_id, static_cast<int>(GetNum(root, "next_node_id", 1)));
    m.next_group_id = std::max(m.next_group_id, static_cast<int>(GetNum(root, "next_group_id", 1)));

    supervisor_.StopAll();
    m_ = std::move(m);
    for (auto& kv : m_.code_nodes)
        if (kv.second.enabled) { auto it = m_.sim_nodes.find(kv.first); if (it != m_.sim_nodes.end()) it->second.status = sim::NodeStatus::Stopped; }
    sel_.clear();
    sel_edge_a_ = sel_edge_b_ = sel_group_ = -1;
    ResetSimulation();
    scenario_queue_.clear();
    undo_.clear();
    redo_.clear();
    fit_pending_ = true;
    if (const json::Value* v = root.Find("view")) {
        // The saved viewport is applied after the first fit request is consumed; fitting is the safe default.
        (void)v;
    }
    return true;
}

void AppCore::SetProjectPath(const std::string& path) {
    project_path_ = path;
    project_name_ = StemOf(path);
    dirty_ = false;
}

bool AppCore::SaveProject(const std::string& path, std::string* err) {
    if (!WriteFile(path, BuildProjectJson())) {
        if (err) *err = "could not write " + path;
        return false;
    }
    return true;
}

bool AppCore::LoadProjectFile(const std::string& path, std::string* err) {
    std::string text;
    if (!ReadFile(path, &text)) {
        if (err) *err = "could not read " + path;
        return false;
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(text, &root, &perr)) {
        if (err) *err = "invalid JSON: " + perr;
        return false;
    }
    if (paths::FormatIs(GetStr(root, "format"), "scenario")) {
        return LoadScenarioFile(path, err);
    }
    if (!ApplyProjectJson(root, err)) return false;
    SetProjectPath(path);
    return true;
}

void AppCore::QuickSave() {
    if (project_path_.empty()) {
        OpenModal(Modal::Projects);
        return;
    }
    std::string err;
    if (SaveProject(project_path_, &err)) {
        dirty_ = false;
        ToastMsg("Saved " + project_name_, 1);
    } else {
        ToastMsg("Could not save: " + err, 3);
    }
}

bool AppCore::NewProject() {
    PushUndo();
    supervisor_.StopAll();
    code_docs_.clear();
    code_focus_ = false;
    m_.Clear();
    sel_.clear();
    sel_edge_a_ = sel_edge_b_ = sel_group_ = -1;
    ResetSimulation();
    scenario_queue_.clear();
    project_path_.clear();
    project_name_ = "Untitled";
    fit_pending_ = true;
    return true;
}

// ======================================================================================================
// Scenarios
// ======================================================================================================

bool AppCore::SaveScenario(const std::string& path, std::string* err) {
    json::Value root = json::Value::Object();
    root.Set("format", Str("homeorhesis.scenario"));
    root.Set("version", Num(1));
    root.Set("seed", Num(engine_.Seed()));
    json::Value actions = json::Value::Array();
    const auto& rec = engine_.RecordedActions();
    if (rec.empty()) {
        if (err) *err = "nothing recorded yet - run the simulation and send some messages first";
        return false;
    }
    for (const sim::SimEvent& e : rec) {
        json::Value ja = json::Value::Object();
        ja.Set("time_ms", Num(e.sim_time_ms));
        switch (e.type) {
            case sim::SimEvent::Type::Sent:
                ja.Set("type", Str("send"));
                ja.Set("from", Num(e.source_id));
                ja.Set("to", Num(e.dest_id));
                ja.Set("label", Str(e.label));
                break;
            case sim::SimEvent::Type::NodeCrashed:
                ja.Set("type", Str("crash"));
                ja.Set("node", Num(e.source_id));
                break;
            case sim::SimEvent::Type::NodeRestarted:
                ja.Set("type", Str("restart"));
                ja.Set("node", Num(e.source_id));
                break;
            default: continue;
        }
        actions.Push(ja);
    }
    root.Set("actions", actions);
    if (!WriteFile(path, json::Serialize(root))) {
        if (err) *err = "could not write " + path;
        return false;
    }
    return true;
}

bool AppCore::LoadScenarioFile(const std::string& path, std::string* err) {
    std::string text;
    if (!ReadFile(path, &text)) {
        if (err) *err = "could not read " + path;
        return false;
    }
    json::Value root;
    std::string perr;
    if (!json::Parse(text, &root, &perr)) {
        if (err) *err = "invalid JSON: " + perr;
        return false;
    }
    if (!paths::FormatIs(GetStr(root, "format"), "scenario") || !root.Find("actions")) {
        if (err) *err = "not a Homeorhesis scenario file";
        return false;
    }
    scenario_queue_.clear();
    scenario_seed_ = static_cast<unsigned>(GetNum(root, "seed", 1));
    for (const json::Value& ja : root.Find("actions")->arr_v) {
        ScenarioAction a;
        a.time_ms = GetNum(ja, "time_ms", 0);
        std::string type = GetStr(ja, "type");
        if (type == "send") {
            a.type = ScenarioAction::Type::Send;
            a.from_id = static_cast<int>(GetNum(ja, "from", -1));
            a.to_id = static_cast<int>(GetNum(ja, "to", -1));
            a.label = GetStr(ja, "label");
        } else if (type == "crash" || type == "restart") {
            a.type = type == "crash" ? ScenarioAction::Type::Crash : ScenarioAction::Type::Restart;
            a.from_id = static_cast<int>(GetNum(ja, "node", -1));
        } else {
            continue;
        }
        scenario_queue_.push_back(a);
    }
    StartScenarioReplay();
    return true;
}

// ======================================================================================================
// Project browser
// ======================================================================================================

void AppCore::ScanProjects() {
    project_files_.clear();
    std::error_code ec;
    if (!fs::is_directory(projects_dir_, ec)) return;
    auto sys_now = std::chrono::system_clock::now();
    auto file_now = fs::file_time_type::clock::now();
    for (const auto& de : fs::directory_iterator(projects_dir_, ec)) {
        if (!de.is_regular_file(ec)) continue;
        if (de.path().extension() != ".json") continue;
        ProjectFile pf;
        pf.path = de.path().string();
        pf.name = StemOf(pf.path);
        pf.size = static_cast<long long>(de.file_size(ec));
        if (pf.size > 8 * 1024 * 1024) continue;
        auto ft = de.last_write_time(ec);
        auto sys_t = sys_now + std::chrono::duration_cast<std::chrono::system_clock::duration>(ft - file_now);
        pf.mtime = static_cast<long long>(std::chrono::system_clock::to_time_t(sys_t));
        std::string text;
        json::Value root;
        if (!ReadFile(pf.path, &text) || !json::Parse(text, &root, nullptr)) continue;
        std::string fmt = GetStr(root, "format");
        if (paths::FormatIs(fmt, "project")) {
            pf.kind = "Project";
            if (const json::Value* n = root.Find("nodes")) pf.nodes = static_cast<int>(n->arr_v.size());
        } else if (paths::FormatIs(fmt, "scenario")) {
            pf.kind = "Scenario";
        } else {
            continue;
        }
        project_files_.push_back(pf);
    }
    std::sort(project_files_.begin(), project_files_.end(), [](const ProjectFile& a, const ProjectFile& b) { return a.mtime > b.mtime; });
}

// ======================================================================================================
// Settings
// ======================================================================================================

void AppCore::SaveSettings() {
    json::Value s = json::Value::Object();
    s.Set("theme", Str(theme_.mode() == theme::Mode::Dark ? "dark" : "light"));
    s.Set("animations", json::Value::Bool(animations_));
    s.Set("shadows", json::Value::Bool(shadows_));
    s.Set("snap", json::Value::Bool(snap_));
    s.Set("minimap", json::Value::Bool(minimap_));
    s.Set("edge_labels", json::Value::Bool(edge_labels_));
    s.Set("wheel_zooms", json::Value::Bool(wheel_zooms_));
    s.Set("auto_forward", json::Value::Bool(auto_forward_));
    s.Set("show_sidebar", json::Value::Bool(show_sidebar_));
    s.Set("show_inspector", json::Value::Bool(show_inspector_));
    s.Set("show_dock", json::Value::Bool(show_dock_));
    s.Set("dock_h", Num(dock_h_));
    s.Set("speed", Num(speed_idx_));
    s.Set("dock_tab", Num(static_cast<int>(dock_tab_)));
    WriteFile(paths::SettingsFile(), json::Serialize(s));
}

void AppCore::LoadSettings() {
    std::string text;
    json::Value s;
    if (!ReadFile(paths::SettingsFile(), &text) || !json::Parse(text, &s, nullptr)) return;
    theme_.SetMode(GetStr(s, "theme", "dark") == "light" ? theme::Mode::Light : theme::Mode::Dark, false);
    animations_ = GetBool(s, "animations", true);
    shadows_ = GetBool(s, "shadows", true);
    snap_ = GetBool(s, "snap", true);
    minimap_ = GetBool(s, "minimap", true);
    edge_labels_ = GetBool(s, "edge_labels", true);
    wheel_zooms_ = GetBool(s, "wheel_zooms", false);
    auto_forward_ = GetBool(s, "auto_forward", true);
    show_sidebar_ = GetBool(s, "show_sidebar", true);
    show_inspector_ = GetBool(s, "show_inspector", true);
    show_dock_ = GetBool(s, "show_dock", true);
    dock_h_ = std::clamp(static_cast<float>(GetNum(s, "dock_h", 250)), 130.0f, 700.0f);
    speed_idx_ = std::clamp(static_cast<int>(GetNum(s, "speed", 2)), 0, kSpeedCount - 1);
    int tab = static_cast<int>(GetNum(s, "dock_tab", 0));
    dock_tab_ = static_cast<DockTab>(std::clamp(tab, 0, 5));
}

// ======================================================================================================
// Templates
// ======================================================================================================

void AppCore::LoadTemplate(int index) {
    PushUndo();
    supervisor_.StopAll();
    m_.Clear();
    sel_.clear();
    sel_edge_a_ = sel_edge_b_ = sel_group_ = -1;
    using K = sim::NodeKind;
    auto add = [&](K kind, const char* label, float x, float y, float lat = -1.0f) {
        int id = m_.AddNode(kind, x, y);
        m_.FindNode(id)->label = label;
        if (lat >= 0.0f) m_.sim_nodes[id].latency_ms = lat;
        return id;
    };
    auto link = [&](int a, int b, float lat = 0.0f, float loss = 0.0f) {
        m_.AddEdge(a, b);
        if (lat > 0.0f || loss > 0.0f) m_.sim_edges[EdgeKey(a, b)] = SimEdgeConfig{lat, loss};
    };

    switch (index) {
        default:
        case 0: {  // Event pipeline
            int client = add(K::Client, "Client", -360, 0, 10);
            int gw = add(K::ApiGateway, "API Gateway", -160, 0, 25);
            int q = add(K::MessageQueue, "Job Queue", 40, -80, 15);
            int w1 = add(K::Worker, "Worker A", 240, -170, 80);
            int w2 = add(K::Worker, "Worker B", 240, 10, 80);
            int db = add(K::Database, "Database", 440, -80, 60);
            int cache = add(K::Cache, "Cache", 40, 130, 8);
            link(client, gw, 20);
            link(gw, q, 10);
            link(q, w1, 10);
            link(q, w2, 10);
            link(w1, db, 15);
            link(w2, db, 15, 5);
            link(gw, cache, 5);
                        break;
        }
        case 1: {  // Web stack
            int user = add(K::Client, "Browser", -400, 0, 12);
            int lb = add(K::LoadBalancer, "Load Balancer", -190, 0, 6);
            int a = add(K::Service, "Web 1", 20, -100, 35);
            int b = add(K::Service, "Web 2", 20, 100, 35);
            int cache = add(K::Cache, "Redis", 230, -100, 6);
            int db = add(K::Database, "Postgres", 440, 0, 70);
            link(user, lb, 30);
            link(lb, a, 4);
            link(lb, b, 4);
            link(a, cache, 2);
            link(b, db, 6);
            link(a, db, 6);
            link(cache, db, 4);
                        break;
        }
        case 2: {  // Microservices
            int client = add(K::Client, "Mobile app", -420, 0, 15);
            int gw = add(K::ApiGateway, "Gateway", -210, 0, 20);
            int auth = add(K::Service, "Auth", 20, -190, 30);
            int orders = add(K::Service, "Orders", 20, 0, 45);
            int pay = add(K::Service, "Payments", 20, 190, 60);
            int udb = add(K::Database, "Users DB", 250, -190, 50);
            int odb = add(K::Database, "Orders DB", 250, 0, 55);
            int bus = add(K::MessageQueue, "Event bus", 250, 190, 12);
            link(client, gw, 40);
            link(gw, auth, 5);
            link(gw, orders, 5);
            link(gw, pay, 5);
            link(auth, udb, 5);
            link(orders, odb, 5);
            link(orders, bus, 3);
            link(pay, bus, 3, 3);
            NodeGroup g;
            g.id = m_.next_group_id++;
            g.label = "Backend";
            g.member_ids = {auth, orders, pay, udb, odb, bus};
            m_.groups.push_back(g);
                        break;
        }
        case 3: {  // Secure edge
            int bot = add(K::Attacker, "Botnet", -560, -170);
            int users = add(K::Client, "Users", -560, 60, 10);
            int cdn = add(K::CDN, "CDN", -330, -50);
            int waf = add(K::Firewall, "WAF", -110, -50);
            int lb = add(K::LoadBalancer, "Load Balancer", 110, -50);
            int a = add(K::Service, "App 1", 330, -140);
            int b = add(K::Service, "App 2", 330, 40);
            int db = add(K::Database, "Database", 550, -50);
            auto& u = m_.sim_nodes[users];
            u.traffic_mode = sim::TrafficMode::Interval;
            u.traffic_interval_s = 0.5f;
            m_.sim_nodes[bot].attack = sim::AttackType::DDoS;
            m_.sim_nodes[bot].attack_rate = 120.0f;
            link(bot, cdn, 15);
            link(users, cdn, 25);
            link(cdn, waf, 8);
            link(waf, lb, 3);
            link(lb, a, 4);
            link(lb, b, 4);
            link(a, db, 6);
            link(b, db, 6);
            m_.sim_edges[EdgeKey(users, cdn)].encrypted = true;
            m_.sim_edges[EdgeKey(cdn, waf)].encrypted = true;
            NodeGroup g;
            g.id = m_.next_group_id++;
            g.label = "Origin";
            g.member_ids = {lb, a, b, db};
            m_.groups.push_back(g);
            break;
        }
        case 4: {  // Autoscaled shop
            int user = add(K::Client, "Shoppers", -520, 0, 12);
            int gw = add(K::ApiGateway, "Gateway", -310, 0, 20);
            int lb = add(K::LoadBalancer, "Balancer", -100, 0, 5);
            int svc = add(K::Service, "Checkout", 120, -90, 40);
            int cache = add(K::Cache, "Session cache", 340, -170, 6);
            int db = add(K::Database, "Orders DB", 340, 10, 60);
            int q = add(K::MessageQueue, "Email queue", 340, 150, 12);
            int wk = add(K::Worker, "Mailer", 560, 150, 70);
            auto& u = m_.sim_nodes[user];
            u.traffic_mode = sim::TrafficMode::Random;
            u.traffic_min_s = 0.15f;
            u.traffic_max_s = 0.9f;
            auto& s = m_.sim_nodes[svc];
            s.instances = 2; s.autoscale = true; s.max_instances = 6; s.capacity_rps = 20.0f; s.retries = 2; s.timeout_ms = 1500.0f;
            m_.sim_nodes[gw].rate_limit_rps = 200.0f;
            m_.sim_nodes[gw].circuit_breaker = true;
            link(user, gw, 30);
            link(gw, lb, 4);
            link(lb, svc, 3);
            link(svc, cache, 2);
            link(svc, db, 5);
            link(svc, q, 3);
            link(q, wk, 5);
            break;
        }
    }
    scenario_queue_.clear();
    ResetSimulation();
    project_path_.clear();
    project_name_ = "Untitled";
    fit_pending_ = true;
}

}  // namespace homeorhesis
