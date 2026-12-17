// behavior.cpp - what components *do* with messages: routing (load-balancing algorithms), caching, retries with
// backoff, circuit breakers, request generators (interval / random / burst), attackers and threat scenarios
// (MITM, network partitions, latency spikes, chaos monkey, zone outages).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

#include "app/app.h"

namespace homeorhesis {

using sim::Reason;

namespace {
const sim::NodeKind kAttackerKind = sim::NodeKind::Attacker;
}

// ======================================================================================================
// Sending
// ======================================================================================================

bool AppCore::BreakerOpen(int from, int to) {
    auto sit = m_.sim_nodes.find(from);
    if (sit == m_.sim_nodes.end() || !sit->second.circuit_breaker) return false;
    auto it = breakers_.find(EdgeKey(from, to));
    if (it == breakers_.end()) return false;
    Breaker& b = it->second;
    if (b.open_until_ms <= 0.0) return false;
    if (engine_.NowMs() >= b.open_until_ms) {  // half-open: the next failure re-opens it straight away
        b.open_until_ms = 0.0;
        b.fails = 4;
        return false;
    }
    return true;
}

bool AppCore::SendHop(int from, int to, const std::string& label, sim::MsgMeta meta, bool user, float extra_ms) {
    const int64_t key = EdgeKey(from, to);
    const SimEdgeConfig* ec = nullptr;
    auto eit = m_.sim_edges.find(key);
    if (eit != m_.sim_edges.end()) ec = &eit->second;

    if (ec && ec->cut) {
        engine_.FailFast(from, to, label + " (link cut)", Reason::LinkCut, meta);
        return false;
    }
    if (BreakerOpen(from, to)) {
        engine_.FailFast(from, to, label + " (circuit open)", Reason::CircuitOpen, meta);
        return false;
    }
    meta.flags &= static_cast<uint8_t>(~sim::kMsgEncrypted);
    if (ec && ec->encrypted) meta.flags |= sim::kMsgEncrypted;
    if (ec && ec->mitm) {
        meta.flags |= sim::kMsgTampered;
        ++stats_.intercepted;
    }
    const float lat = (m_.EdgeTotalLatencyMs(from, to) + extra_ms) * net_latency_scale_;
    engine_.EnqueueMessage(from, to, lat, label, m_.sim_nodes, m_.EdgeLossPercent(from, to), user, meta);
    return true;
}

// Sends a message from `node` to its downstream components, honouring the node's routing algorithm.
// Returns how many messages were put on the wire.
int AppCore::Dispatch(int node, const std::string& label, sim::MsgMeta meta, float extra_ms, bool user) {
    auto nit = m_.sim_nodes.find(node);
    if (nit == m_.sim_nodes.end()) return 0;
    sim::SimNodeConfig& cfg = nit->second;
    std::vector<int> outs;
    for (const GraphEdge& e : m_.edges)
        if (e.from_id == node) outs.push_back(e.to_id);
    if (outs.empty()) return 0;
    if (meta.origin < 0) meta.origin = node;

    if (cfg.lb == sim::LbAlgo::Broadcast || outs.size() == 1) {
        int n = 0;
        for (int t : outs) n += SendHop(node, t, label, meta, user, extra_ms) ? 1 : 0;
        return n;
    }

    // Health-check: skip crashed backends, cut links and open breakers.
    std::vector<int> ok;
    for (int t : outs) {
        auto tit = m_.sim_nodes.find(t);
        if (tit == m_.sim_nodes.end() || tit->second.status != sim::NodeStatus::Running) continue;
        auto eit = m_.sim_edges.find(EdgeKey(node, t));
        if (eit != m_.sim_edges.end() && eit->second.cut) continue;
        if (BreakerOpen(node, t)) continue;
        ok.push_back(t);
    }
    if (ok.empty()) {
        engine_.FailFast(node, outs[0], label + " (no healthy backend)", Reason::Down, meta);
        return 0;
    }
    int pick = ok[0];
    const double now = engine_.NowMs();
    switch (cfg.lb) {
        case sim::LbAlgo::RoundRobin: pick = ok[static_cast<size_t>(cfg.rr_counter++) % ok.size()]; break;
        case sim::LbAlgo::Random: pick = ok[std::min(ok.size() - 1, static_cast<size_t>(engine_.Rand01() * static_cast<float>(ok.size())))]; break;
        case sim::LbAlgo::LeastLoaded: {
            double best = 1e18;
            for (int t : ok) {
                const sim::SimNodeConfig& tc = m_.sim_nodes[t];
                double load = tc.Capacity() > 0.0f ? tc.Rate(now) / tc.Capacity() : tc.Rate(now) * 0.001;
                load += tc.backlog * 0.01;
                if (load < best) { best = load; pick = t; }
            }
            break;
        }
        case sim::LbAlgo::Hash: {
            size_t h = static_cast<size_t>(meta.origin * 2654435761u);
            int want = outs[h % outs.size()];
            pick = std::find(ok.begin(), ok.end(), want) != ok.end() ? want : ok[h % ok.size()];
            break;
        }
        default: break;
    }
    return SendHop(node, pick, label, meta, user, extra_ms) ? 1 : 0;
}

// ======================================================================================================
// Reacting to what the engine reports
// ======================================================================================================

void AppCore::OnDelivered(const sim::SimEvent& e) {
    auto bit = breakers_.find(EdgeKey(e.source_id, e.dest_id));
    if (bit != breakers_.end()) bit->second = Breaker();
    if (!auto_forward_ || engine_.InFlight().size() > 300) return;

    auto dit = m_.sim_nodes.find(e.dest_id);
    if (dit == m_.sim_nodes.end()) return;
    const sim::SimNodeConfig& d = dit->second;
    const bool bad = (e.meta.flags & sim::kMsgMalicious) != 0;
    if (!bad && (d.kind == sim::NodeKind::Cache || d.kind == sim::NodeKind::CDN)) {
        if (engine_.Roll(d.cache_hit_pct)) {
            engine_.Note(e.dest_id, "cache hit: " + e.label + " served without going further", Reason::CacheHit, e.meta);
            return;
        }
        ++stats_.cache_misses;
    }
    sim::MsgMeta meta = e.meta;
    meta.attempt = 0;
    Dispatch(e.dest_id, e.label, meta, e.queue_ms);
}

void AppCore::OnFailed(const sim::SimEvent& e) {
    const bool bad = (e.meta.flags & sim::kMsgMalicious) != 0;
    auto sit = m_.sim_nodes.find(e.source_id);
    if (sit == m_.sim_nodes.end() || e.source_id == e.dest_id) return;
    const sim::SimNodeConfig& src = sit->second;
    const double now = engine_.NowMs();

    if (src.circuit_breaker && e.reason != Reason::CircuitOpen) {
        Breaker& b = breakers_[EdgeKey(e.source_id, e.dest_id)];
        if (++b.fails >= 5 && b.open_until_ms <= 0.0) {
            b.open_until_ms = now + 5000.0;
            const GraphNode* dn = m_.FindNode(e.dest_id);
            engine_.Note(e.source_id, "circuit breaker OPEN towards " + (dn ? dn->label : std::string("backend")) + " (5 s)", Reason::CircuitOpen);
        }
    }

    const bool retryable = e.reason == Reason::Lost || e.reason == Reason::Down || e.reason == Reason::Overloaded ||
                           e.reason == Reason::Timeout || e.reason == Reason::RateLimited || e.reason == Reason::LinkCut;
    if (!bad && retryable && src.kind != kAttackerKind && e.meta.attempt < src.retries &&
        e.label.find("source down") == std::string::npos && retries_.size() < 400) {
        PendingRetry r;
        r.at_ms = now + 200.0 * std::pow(2.0, e.meta.attempt);  // exponential backoff
        r.from = e.source_id;
        r.to = e.dest_id;
        size_t cut = e.label.find(" (");
        r.label = cut == std::string::npos ? e.label : e.label.substr(0, cut);
        r.meta = e.meta;
        r.meta.attempt = e.meta.attempt + 1;
        retries_.push_back(r);
    }
}

void AppCore::TickRetries() {
    if (!engine_.IsRunning() || retries_.empty()) return;
    const double now = engine_.NowMs();
    for (size_t i = 0; i < retries_.size();) {
        if (retries_[i].at_ms <= now) {
            PendingRetry r = retries_[i];
            retries_.erase(retries_.begin() + static_cast<long>(i));
            ++stats_.retries;
            if (engine_.InFlight().size() < 400) SendHop(r.from, r.to, r.label + " (retry " + std::to_string(r.meta.attempt) + ")", r.meta);
        } else {
            ++i;
        }
    }
}

// ======================================================================================================
// Request generators
// ======================================================================================================

void AppCore::TickTraffic() {
    if (!engine_.IsRunning() || engine_.InFlight().size() >= 400) return;
    const double now = engine_.NowMs();
    for (const GraphNode& n : m_.nodes) {
        auto it = m_.sim_nodes.find(n.id);
        if (it == m_.sim_nodes.end()) continue;
        sim::SimNodeConfig& c = it->second;
        if (c.traffic_mode == sim::TrafficMode::Off || c.kind == kAttackerKind) continue;
        if (c.status != sim::NodeStatus::Running) continue;
        if (c.traffic_limit > 0 && c.traffic_sent >= c.traffic_limit) continue;
        if (c.traffic_next_ms < 0.0) c.traffic_next_ms = now;  // first request right away
        int guard = 0;
        while (now >= c.traffic_next_ms && guard++ < 6) {
            int count = c.traffic_mode == sim::TrafficMode::Burst ? std::max(1, c.burst_size) : 1;
            for (int i = 0; i < count; ++i) {
                if (c.traffic_limit > 0 && c.traffic_sent >= c.traffic_limit) break;
                ++c.traffic_sent;
                Dispatch(n.id, "request #" + std::to_string(++req_counter_), sim::MsgMeta());
            }
            double gap_s = c.traffic_interval_s;
            if (c.traffic_mode == sim::TrafficMode::Random) {
                float lo = std::min(c.traffic_min_s, c.traffic_max_s), hi = std::max(c.traffic_min_s, c.traffic_max_s);
                gap_s = lo + (hi - lo) * engine_.Rand01();
            }
            c.traffic_next_ms += std::max(20.0, gap_s * 1000.0);
            if (c.traffic_next_ms < now) c.traffic_next_ms = now + std::max(20.0, gap_s * 1000.0);
        }
    }
}

// ======================================================================================================
// Attackers
// ======================================================================================================

void AppCore::TickAttackers(float vdt) {
    // Slowloris holds connections open: it eats a share of its targets' capacity for as long as it runs.
    for (auto& kv : m_.sim_nodes) kv.second.cap_penalty = 0.0f;
    for (const GraphNode& n : m_.nodes) {
        auto it = m_.sim_nodes.find(n.id);
        if (it == m_.sim_nodes.end() || it->second.kind != kAttackerKind) continue;
        sim::SimNodeConfig& c = it->second;
        if (!c.attack_active || c.status != sim::NodeStatus::Running || !engine_.IsRunning()) continue;
        if (c.attack == sim::AttackType::Slowloris)
            for (const GraphEdge& e : m_.edges)
                if (e.from_id == n.id) {
                    auto t = m_.sim_nodes.find(e.to_id);
                    if (t != m_.sim_nodes.end()) t->second.cap_penalty = std::max(t->second.cap_penalty, 0.7f);
                }
        if (engine_.InFlight().size() >= 400) continue;
        double& acc = attack_accum_[n.id];
        acc += static_cast<double>(vdt) * c.attack_rate;
        int guard = 0;
        while (acc >= 1.0 && guard++ < 12) {
            acc -= 1.0;
            sim::MsgMeta meta;
            meta.flags = sim::kMsgMalicious;
            meta.attack = static_cast<int>(c.attack);
            meta.origin = n.id;
            const char* label = c.attack == sim::AttackType::DDoS ? "SYN flood"
                              : c.attack == sim::AttackType::Slowloris ? "slow headers"
                              : c.attack == sim::AttackType::SqlInjection ? "' OR 1=1 --" : "login guess";
            Dispatch(n.id, label, meta);
        }
    }
}

int AppCore::EnsureAttacker(int target, sim::AttackType type) {
    for (const GraphEdge& e : m_.edges) {
        if (e.to_id == target && m_.KindOf(e.from_id) == kAttackerKind) {
            m_.sim_nodes[e.from_id].attack = type;
            return e.from_id;
        }
    }
    const GraphNode* t = m_.FindNode(target);
    if (!t) return -1;
    PushUndo();
    int id = m_.AddNode(kAttackerKind, t->x - 260.0f, t->y - 150.0f);
    m_.FindNode(id)->label = std::string(sim::AttackLabel(type)) + " source";
    m_.sim_nodes[id].attack = type;
    m_.sim_nodes[id].attack_rate = type == sim::AttackType::DDoS ? 60.0f : type == sim::AttackType::Slowloris ? 4.0f
                                 : type == sim::AttackType::SqlInjection ? 3.0f : 25.0f;
    m_.AddEdge(id, target);
    return id;
}

void AppCore::LaunchAttackFrom(int attacker_id) {
    auto it = m_.sim_nodes.find(attacker_id);
    if (it == m_.sim_nodes.end()) return;
    sim::SimNodeConfig& c = it->second;
    c.attack_active = !c.attack_active;
    if (c.attack_active) {
        bool has_target = false;
        for (const GraphEdge& e : m_.edges) has_target |= e.from_id == attacker_id;
        if (!has_target) {
            c.attack_active = false;
            ToastMsg("Connect the attacker to a target first (drag from its edge dot)", 2);
            return;
        }
        if (!engine_.IsRunning()) SetRunning(true);
        engine_.Note(attacker_id, std::string("THREAT: ") + sim::AttackLabel(c.attack) + " started", Reason::Threat);
    } else {
        engine_.Note(attacker_id, std::string("attack stopped: ") + sim::AttackLabel(c.attack), Reason::Threat);
    }
}

// ======================================================================================================
// Scenario-level threats
// ======================================================================================================

int AppCore::LaunchThreat(int type, const std::vector<int>& ids, int a, int b, float duration_s, float param) {
    if (!engine_.IsRunning()) SetRunning(true);
    Threat t;
    t.type = type;
    t.ids = ids;
    t.a = a;
    t.b = b;
    t.param = param;
    t.start_ms = engine_.NowMs();
    t.end_ms = t.start_ms + duration_s * 1000.0;
    t.next_ms = t.start_ms;
    auto label = [&](int id) { const GraphNode* n = m_.FindNode(id); return n ? n->label : std::string("?"); };
    switch (type) {
        case kThreatMitm: {
            if (!m_.HasEdge(a, b)) return -1;
            m_.sim_edges[EdgeKey(a, b)].mitm = true;
            t.edge_keys.push_back(EdgeKey(a, b));
            t.title = "Man-in-the-middle on " + label(a) + " > " + label(b);
            break;
        }
        case kThreatPartition: {
            if (ids.empty()) return -1;
            for (const GraphEdge& e : m_.edges) {
                bool fi = std::find(ids.begin(), ids.end(), e.from_id) != ids.end();
                bool ti = std::find(ids.begin(), ids.end(), e.to_id) != ids.end();
                if (fi != ti) {
                    m_.sim_edges[EdgeKey(e.from_id, e.to_id)].cut = true;
                    t.edge_keys.push_back(EdgeKey(e.from_id, e.to_id));
                }
            }
            t.title = "Network partition isolating " + std::to_string(ids.size()) + " component" + (ids.size() == 1 ? "" : "s");
            break;
        }
        case kThreatLatency:
            net_latency_scale_ = std::max(1.0f, param);
            t.title = "Network congestion (latency x" + std::to_string(static_cast<int>(param)) + ")";
            break;
        case kThreatChaos: t.title = "Chaos monkey"; break;
        case kThreatZone: {
            if (ids.empty()) return -1;
            for (int id : ids) {
                auto it = m_.sim_nodes.find(id);
                if (it == m_.sim_nodes.end() || it->second.status != sim::NodeStatus::Running) continue;
                engine_.CrashNode(id, m_.sim_nodes, false);
                t.restore.push_back({id, t.end_ms});
            }
            t.title = "Zone outage (" + std::to_string(ids.size()) + " components down)";
            break;
        }
        default: return -1;
    }
    engine_.Note(ids.empty() ? a : ids[0], "THREAT: " + t.title, Reason::Threat);
    threats_.push_back(t);
    return static_cast<int>(threats_.size()) - 1;
}

void AppCore::StopThreat(int idx) {
    if (idx < 0 || idx >= static_cast<int>(threats_.size())) return;
    Threat t = threats_[idx];
    threats_.erase(threats_.begin() + idx);
    for (int64_t key : t.edge_keys) {
        auto it = m_.sim_edges.find(key);
        if (it == m_.sim_edges.end()) continue;
        if (t.type == kThreatMitm) it->second.mitm = false;
        if (t.type == kThreatPartition) it->second.cut = false;
    }
    if (t.type == kThreatLatency) {
        bool other = false;
        for (const Threat& o : threats_) other |= o.type == kThreatLatency;
        if (!other) net_latency_scale_ = 1.0f;
    }
    for (auto& r : t.restore) {
        auto it = m_.sim_nodes.find(r.first);
        if (it != m_.sim_nodes.end() && it->second.status == sim::NodeStatus::Crashed) engine_.RestartNode(r.first, m_.sim_nodes, false);
    }
    engine_.Note(t.ids.empty() ? t.a : t.ids[0], "threat ended: " + t.title, Reason::Threat);
}

void AppCore::ClearThreats() {
    while (!threats_.empty()) {
        Threat t = threats_.back();
        threats_.pop_back();
        for (int64_t key : t.edge_keys) {
            auto it = m_.sim_edges.find(key);
            if (it != m_.sim_edges.end()) { it->second.mitm = false; it->second.cut = false; }
        }
    }
    for (auto& kv : m_.sim_edges) { kv.second.mitm = false; kv.second.cut = false; }
    net_latency_scale_ = 1.0f;
}

void AppCore::TickThreats() {
    if (!engine_.IsRunning() || threats_.empty()) return;
    const double now = engine_.NowMs();
    for (int i = static_cast<int>(threats_.size()) - 1; i >= 0; --i) {
        Threat& t = threats_[i];
        if (now >= t.end_ms) { StopThreat(i); continue; }
        if (t.type == kThreatChaos) {
            // Bring back nodes whose downtime is over.
            for (size_t r = 0; r < t.restore.size();) {
                if (now >= t.restore[r].second) {
                    int id = t.restore[r].first;
                    t.restore.erase(t.restore.begin() + static_cast<long>(r));
                    auto it = m_.sim_nodes.find(id);
                    if (it != m_.sim_nodes.end() && it->second.status == sim::NodeStatus::Crashed) engine_.RestartNode(id, m_.sim_nodes, false);
                } else {
                    ++r;
                }
            }
            if (now >= t.next_ms) {
                std::vector<int> cand;
                for (const GraphNode& n : m_.nodes) {
                    const auto& c = m_.sim_nodes[n.id];
                    auto cit = m_.code_nodes.find(n.id);
                    bool code = cit != m_.code_nodes.end() && cit->second.enabled;
                    if (c.status == sim::NodeStatus::Running && c.kind != kAttackerKind && c.kind != sim::NodeKind::Client && !code) cand.push_back(n.id);
                }
                if (!cand.empty()) {
                    int id = cand[std::min(cand.size() - 1, static_cast<size_t>(engine_.Rand01() * static_cast<float>(cand.size())))];
                    engine_.CrashNode(id, m_.sim_nodes, false);
                    t.restore.push_back({id, now + 5000.0 + 3000.0 * engine_.Rand01()});
                }
                t.next_ms = now + 4000.0 / std::max(0.5f, t.param);
            }
        }
    }
}

}  // namespace homeorhesis
