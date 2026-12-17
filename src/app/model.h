// model.h - the plain data of a project: components (nodes), connections (edges), groups and their simulation
// settings. Copyable on purpose: the undo stack stores whole `Model` snapshots.

#ifndef HOMEORHESIS_APP_MODEL_H
#define HOMEORHESIS_APP_MODEL_H

#include <algorithm>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "sim/engine.h"
#include "ui/theme.h"
#include "ui/ui_renderer.h"

namespace homeorhesis {

struct GraphNode {
    int id = 0;
    std::string label;
    float x = 0, y = 0;  // world space (centre of the tile)
    UiColor color{0.4f, 0.5f, 0.9f, 1.0f};
};

struct GraphEdge {
    int from_id = 0;
    int to_id = 0;
};

struct SimEdgeConfig {
    float latency_ms = 0.0f;
    float packet_loss_percent = 0.0f;
    bool encrypted = false;  // TLS: a man-in-the-middle can't tamper without being detected
    bool mitm = false;       // an attacker is intercepting this link right now
    bool cut = false;        // the link is down (network partition)
};

struct NodeGroup {
    int id = 0;
    std::string label;
    std::vector<int> member_ids;
};

// Code-Based Mode: a node backed by a real local process.
struct CodeNodeConfig {
    bool enabled = false;
    std::string command;
    std::string dir = ".";
    int port = 0;
    std::string file;  // script edited in the Code tab (absolute path), may be empty
};

inline int64_t EdgeKey(int from_id, int to_id) { return (static_cast<int64_t>(from_id) << 32) | static_cast<uint32_t>(to_id); }

inline UiColor KindColor(sim::NodeKind k) {
    switch (k) {
        case sim::NodeKind::Firewall: return UiColor{0.96f, 0.56f, 0.20f, 1.0f};
        case sim::NodeKind::CDN: return UiColor{0.22f, 0.78f, 0.82f, 1.0f};
        case sim::NodeKind::Attacker: return UiColor{0.94f, 0.27f, 0.32f, 1.0f};
        default: return theme::TagColor(static_cast<int>(k));
    }
}

inline const char* KindBlurb(sim::NodeKind k) {
    switch (k) {
        case sim::NodeKind::Client: return "Generates requests";
        case sim::NodeKind::ApiGateway: return "Single entry point";
        case sim::NodeKind::LoadBalancer: return "Spreads traffic out";
        case sim::NodeKind::Service: return "Business logic";
        case sim::NodeKind::Worker: return "Background jobs";
        case sim::NodeKind::Database: return "Durable storage";
        case sim::NodeKind::Cache: return "Fast in-memory reads";
        case sim::NodeKind::MessageQueue: return "Async buffering";
        case sim::NodeKind::Firewall: return "Filters bad traffic";
        case sim::NodeKind::CDN: return "Edge cache + absorption";
        case sim::NodeKind::Attacker: return "Launch attacks";
    }
    return "";
}

// Sensible starting values per kind: finite capacity so overload (and DDoS) is observable, an appropriate
// routing algorithm, and so on.
inline sim::SimNodeConfig DefaultConfig(sim::NodeKind kind) {
    using K = sim::NodeKind;
    sim::SimNodeConfig c;
    c.kind = kind;
    switch (kind) {
        case K::Client: c.latency_ms = 10.0f; break;
        case K::ApiGateway: c.latency_ms = 25.0f; c.capacity_rps = 120.0f; break;
        case K::LoadBalancer: c.latency_ms = 5.0f; c.capacity_rps = 400.0f; c.lb = sim::LbAlgo::RoundRobin; break;
        case K::Service: c.latency_ms = 40.0f; c.capacity_rps = 40.0f; break;
        case K::Worker: c.latency_ms = 80.0f; c.capacity_rps = 25.0f; break;
        case K::Database: c.latency_ms = 60.0f; c.capacity_rps = 60.0f; break;
        case K::Cache: c.latency_ms = 8.0f; c.capacity_rps = 500.0f; c.cache_hit_pct = 70.0f; break;
        case K::MessageQueue: c.latency_ms = 15.0f; c.capacity_rps = 300.0f; c.lb = sim::LbAlgo::RoundRobin; break;
        case K::Firewall: c.latency_ms = 5.0f; c.capacity_rps = 800.0f; c.block_pct = 90.0f; break;
        case K::CDN: c.latency_ms = 6.0f; c.capacity_rps = 2000.0f; c.cache_hit_pct = 80.0f; c.block_pct = 70.0f; break;
        case K::Attacker: c.latency_ms = 5.0f; c.attack = sim::AttackType::DDoS; c.attack_rate = 60.0f; break;
    }
    return c;
}

struct Model {
    std::vector<GraphNode> nodes;
    std::vector<GraphEdge> edges;
    std::unordered_map<int, sim::SimNodeConfig> sim_nodes;
    std::unordered_map<int64_t, SimEdgeConfig> sim_edges;
    std::vector<NodeGroup> groups;
    std::unordered_map<int, CodeNodeConfig> code_nodes;
    int next_node_id = 1;
    int next_group_id = 1;

    GraphNode* FindNode(int id) {
        for (auto& n : nodes) if (n.id == id) return &n;
        return nullptr;
    }
    const GraphNode* FindNode(int id) const {
        for (auto& n : nodes) if (n.id == id) return &n;
        return nullptr;
    }
    NodeGroup* FindGroup(int id) {
        for (auto& g : groups) if (g.id == id) return &g;
        return nullptr;
    }
    bool HasEdge(int a, int b) const {
        for (auto& e : edges) if (e.from_id == a && e.to_id == b) return true;
        return false;
    }
    const NodeGroup* GroupContaining(int node_id) const {
        for (const auto& g : groups)
            if (std::find(g.member_ids.begin(), g.member_ids.end(), node_id) != g.member_ids.end()) return &g;
        return nullptr;
    }
    sim::NodeKind KindOf(int id) const {
        auto it = sim_nodes.find(id);
        return it != sim_nodes.end() ? it->second.kind : sim::NodeKind::Service;
    }
    float EdgeTotalLatencyMs(int from_id, int to_id) const {
        float lat = 0.0f;
        auto f = sim_nodes.find(from_id);
        auto t = sim_nodes.find(to_id);
        if (f != sim_nodes.end()) lat += f->second.latency_ms;
        if (t != sim_nodes.end()) lat += t->second.latency_ms;
        auto e = sim_edges.find(EdgeKey(from_id, to_id));
        if (e != sim_edges.end()) lat += e->second.latency_ms;
        return lat;
    }
    float EdgeLossPercent(int from_id, int to_id) const {
        auto e = sim_edges.find(EdgeKey(from_id, to_id));
        return e != sim_edges.end() ? e->second.packet_loss_percent : 0.0f;
    }

    // Adds a component; returns its id.
    int AddNode(sim::NodeKind kind, float x, float y) {
        GraphNode n;
        n.id = next_node_id++;
        n.label = sim::NodeKindLabel(kind);
        // Make labels unique-ish: "Service", "Service 2", ...
        int same = 0;
        for (auto& o : nodes) if (o.label == n.label || o.label.rfind(n.label + " ", 0) == 0) ++same;
        if (same > 0) n.label += " " + std::to_string(same + 1);
        n.x = x;
        n.y = y;
        n.color = KindColor(kind);
        nodes.push_back(n);
        sim::SimNodeConfig cfg = DefaultConfig(kind);
        sim_nodes[n.id] = cfg;
        return n.id;
    }

    bool AddEdge(int a, int b) {
        if (a == b || HasEdge(a, b) || !FindNode(a) || !FindNode(b)) return false;
        edges.push_back({a, b});
        return true;
    }

    void RemoveNode(int id) {
        nodes.erase(std::remove_if(nodes.begin(), nodes.end(), [&](const GraphNode& n) { return n.id == id; }), nodes.end());
        edges.erase(std::remove_if(edges.begin(), edges.end(), [&](const GraphEdge& e) { return e.from_id == id || e.to_id == id; }),
                    edges.end());
        sim_nodes.erase(id);
        code_nodes.erase(id);
        for (auto it = sim_edges.begin(); it != sim_edges.end();) {
            int f = static_cast<int>(it->first >> 32), t = static_cast<int>(static_cast<uint32_t>(it->first));
            if (f == id || t == id) it = sim_edges.erase(it); else ++it;
        }
        for (auto& g : groups) g.member_ids.erase(std::remove(g.member_ids.begin(), g.member_ids.end(), id), g.member_ids.end());
        groups.erase(std::remove_if(groups.begin(), groups.end(), [](const NodeGroup& g) { return g.member_ids.size() < 2; }), groups.end());
    }

    void RemoveEdge(int a, int b) {
        edges.erase(std::remove_if(edges.begin(), edges.end(), [&](const GraphEdge& e) { return e.from_id == a && e.to_id == b; }), edges.end());
        sim_edges.erase(EdgeKey(a, b));
    }

    void Clear() {
        nodes.clear(); edges.clear(); sim_nodes.clear(); sim_edges.clear(); groups.clear(); code_nodes.clear();
        next_node_id = 1; next_group_id = 1;
    }
};

}  // namespace homeorhesis

#endif  // HOMEORHESIS_APP_MODEL_H
