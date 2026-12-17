// sim/engine.h - the simulation core: a virtual clock, in-flight
// messages that arrive after a configured latency, per-node runtime
// status (Running/Crashed/Stopped), and a capped event log the UI
// timeline reads from. Deliberately has zero dependency on GPU/UI -
// this is the "control plane" logic the architecture doc called for,
// kept separate so it can eventually be unit-tested or reused headless
// (e.g. from a future CLI) without dragging in a window and a GPU
// device.
//
// This is the Version-0.1-scope engine: one virtual node per graph
// node, real message latency and failure propagation, no persistence,
// no scenario/replay format yet (see the project's README/roadmap
// notes for what's intentionally deferred).

#ifndef HOMEORHESIS_SIM_ENGINE_H
#define HOMEORHESIS_SIM_ENGINE_H

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace homeorhesis {
namespace sim {

enum class NodeKind {
    Client,
    ApiGateway,
    LoadBalancer,
    Service,
    Worker,
    Database,
    Cache,
    MessageQueue,
    Firewall,
    CDN,
    Attacker,
};
constexpr int kNodeKindCount = 11;

inline const char* NodeKindLabel(NodeKind k) {
    switch (k) {
        case NodeKind::Client: return "Client";
        case NodeKind::ApiGateway: return "API Gateway";
        case NodeKind::LoadBalancer: return "Load Balancer";
        case NodeKind::Service: return "Service";
        case NodeKind::Worker: return "Worker";
        case NodeKind::Database: return "Database";
        case NodeKind::Cache: return "Cache";
        case NodeKind::MessageQueue: return "Message Queue";
        case NodeKind::Firewall: return "Firewall / WAF";
        case NodeKind::CDN: return "CDN / Edge";
        case NodeKind::Attacker: return "Attacker";
        default: return "?";
    }
}

// A stable machine-readable key for save files - deliberately separate from NodeKindLabel (the display text)
// so relabeling the UI later can't silently break every project file saved before the rename.
inline const char* NodeKindKey(NodeKind k) {
    switch (k) {
        case NodeKind::Client: return "client";
        case NodeKind::ApiGateway: return "api_gateway";
        case NodeKind::LoadBalancer: return "load_balancer";
        case NodeKind::Service: return "service";
        case NodeKind::Worker: return "worker";
        case NodeKind::Database: return "database";
        case NodeKind::Cache: return "cache";
        case NodeKind::MessageQueue: return "message_queue";
        case NodeKind::Firewall: return "firewall";
        case NodeKind::CDN: return "cdn";
        case NodeKind::Attacker: return "attacker";
        default: return "service";
    }
}

inline NodeKind NodeKindFromKey(const std::string& key) {
    for (int i = 0; i < kNodeKindCount; ++i)
        if (key == NodeKindKey(static_cast<NodeKind>(i))) return static_cast<NodeKind>(i);
    return NodeKind::Service;
}

enum class NodeStatus { Running, Crashed, Stopped };

inline const char* NodeStatusLabel(NodeStatus s) {
    switch (s) {
        case NodeStatus::Running: return "Running";
        case NodeStatus::Crashed: return "Crashed";
        case NodeStatus::Stopped: return "Stopped";
        default: return "?";
    }
}

// How a component generates requests on its own.
enum class TrafficMode { Off, Interval, Random, Burst };
inline const char* TrafficModeLabel(TrafficMode m) {
    switch (m) {
        case TrafficMode::Off: return "Manual";
        case TrafficMode::Interval: return "Interval";
        case TrafficMode::Random: return "Random";
        case TrafficMode::Burst: return "Burst";
    }
    return "?";
}

// How a component with several downstream connections picks where a message goes next.
enum class LbAlgo { Broadcast, RoundRobin, Random, LeastLoaded, Hash };
inline const char* LbAlgoLabel(LbAlgo a) {
    switch (a) {
        case LbAlgo::Broadcast: return "Broadcast to all";
        case LbAlgo::RoundRobin: return "Round robin";
        case LbAlgo::Random: return "Random";
        case LbAlgo::LeastLoaded: return "Least loaded";
        case LbAlgo::Hash: return "Sticky (hash)";
    }
    return "?";
}

enum class AttackType { DDoS, Slowloris, SqlInjection, BruteForce };
inline const char* AttackLabel(AttackType a) {
    switch (a) {
        case AttackType::DDoS: return "DDoS flood";
        case AttackType::Slowloris: return "Slowloris";
        case AttackType::SqlInjection: return "SQL injection";
        case AttackType::BruteForce: return "Brute force";
    }
    return "?";
}

// Message flags.
enum MsgFlag : uint8_t { kMsgMalicious = 1, kMsgTampered = 2, kMsgEncrypted = 4 };

struct MsgMeta {
    uint8_t flags = 0;
    int attack = -1;   // AttackType for malicious traffic
    int origin = -1;   // node that originally produced the request (sticky routing, retries)
    int attempt = 0;   // retry counter
};

// Why an event happened (drives colours, counters and the timeline wording).
enum class Reason { None, Lost, Down, Blocked, Overloaded, RateLimited, Timeout, CircuitOpen, LinkCut, Tampered, CacheHit,
                    Breach, Scaled, Intercepted, Chaos, Threat };

// Per-node simulation config/runtime-state, keyed by the owning graph node's id.
struct SimNodeConfig {
    NodeKind kind = NodeKind::Service;
    NodeStatus status = NodeStatus::Running;
    float latency_ms = 40.0f;  // this node's own processing latency, added on top of edge latency

    // --- traffic generation ---
    TrafficMode traffic_mode = TrafficMode::Off;
    float traffic_interval_s = 2.0f;   // Interval / Burst period
    float traffic_min_s = 0.5f;        // Random: gap range
    float traffic_max_s = 3.0f;
    int burst_size = 10;
    int traffic_limit = 0;             // 0 = unlimited, else stop after N requests

    // --- capacity (cloud / scaling) ---
    int instances = 1;
    bool autoscale = false;
    int max_instances = 6;
    float capacity_rps = 0.0f;         // per instance; 0 = unlimited
    int queue_limit = 60;

    // --- routing / resilience policies ---
    LbAlgo lb = LbAlgo::Broadcast;
    int retries = 0;
    float timeout_ms = 0.0f;           // 0 = none
    bool circuit_breaker = false;
    float rate_limit_rps = 0.0f;       // 0 = none
    float cache_hit_pct = 70.0f;       // Cache / CDN
    float block_pct = 90.0f;           // Firewall / CDN: share of malicious traffic stopped

    // --- attacker ---
    AttackType attack = AttackType::DDoS;
    float attack_rate = 40.0f;         // messages per second
    bool attack_active = false;

    // --- runtime state (not persisted) ---
    bool compromised = false;
    float cap_penalty = 0.0f;          // 0..1 capacity lost to e.g. Slowloris
    double rate_ewma = 0.0;            // arrivals per second (1 s time constant)
    double rate_at_ms = 0.0;
    double backlog = 0.0;              // queued messages waiting for capacity
    int live_instances = 0;            // autoscaler's current count (0 = use `instances`)
    double scale_apply_ms = 0.0;
    double last_scale_ms = -1e9;
    int traffic_sent = 0;
    double traffic_next_ms = -1.0;
    int rr_counter = 0;
    int stat_dropped = 0;

    int Instances() const { return autoscale && live_instances > 0 ? live_instances : std::max(1, instances); }
    float Capacity() const { return capacity_rps > 0.0f ? capacity_rps * static_cast<float>(Instances()) * (1.0f - cap_penalty) : 0.0f; }
    void ResetRuntime() {
        status = NodeStatus::Running;
        compromised = false; cap_penalty = 0.0f; rate_ewma = 0.0; rate_at_ms = 0.0; backlog = 0.0;
        live_instances = autoscale ? std::max(1, instances) : 0;
        scale_apply_ms = 0.0; last_scale_ms = -1e9; traffic_sent = 0; traffic_next_ms = -1.0; rr_counter = 0; stat_dropped = 0;
        attack_active = false;
    }
    // Current arrival rate (decayed to `now_ms`) and utilisation of capacity (0..>1).
    double Rate(double now_ms) const { return rate_ewma * std::exp(-std::max(0.0, now_ms - rate_at_ms) / 1000.0); }
    float Utilization(double now_ms) const {
        float c = Capacity();
        return c > 0.0f ? static_cast<float>(Rate(now_ms) / c) : 0.0f;
    }
};

struct SimEvent {
    enum class Type { Sent, Delivered, Failed, NodeCrashed, NodeRestarted, Info };
    int id = 0;
    double sim_time_ms = 0.0;
    Type type = Type::Sent;
    int source_id = -1;
    int dest_id = -1;
    std::string label;
    // True only for the original action a person took (clicking "Send Test Message", Crash, Restart) - never
    // for a Delivered/Failed resolution or an auto-forward hop. This is exactly the subset a scenario
    // recording needs.
    bool user_initiated = false;
    // For Delivered / Failed: how long the message spent in flight (virtual ms) and its id, so the UI can
    // build latency statistics and match the event to the pulse it animated.
    float latency_ms = 0.0f;
    int message_id = 0;
    // Extra detail so the app can route, retry and count.
    Reason reason = Reason::None;
    MsgMeta meta;
    float queue_ms = 0.0f;  // time the message waited for capacity at the destination
};

inline const char* SimEventTypeLabel(SimEvent::Type t) {
    switch (t) {
        case SimEvent::Type::Sent: return "SENT";
        case SimEvent::Type::Delivered: return "DELIVERED";
        case SimEvent::Type::Failed: return "FAILED";
        case SimEvent::Type::NodeCrashed: return "CRASHED";
        case SimEvent::Type::NodeRestarted: return "RESTARTED";
        case SimEvent::Type::Info: return "INFO";
        default: return "?";
    }
}

struct InFlightMessage {
    int id = 0;
    int from_id = -1;
    int to_id = -1;
    double depart_ms = 0.0;
    double arrive_ms = 0.0;
    std::string label;
    bool lost = false;  // packet-loss roll already decided at send time; resolved (as Failed) on arrival
    MsgMeta meta;
};

// The event-driven core. Owns the virtual clock and the message/event bookkeeping, and models what happens
// when a message reaches a component: firewalls and CDNs stopping attack traffic, rate limits, finite
// capacity with a queue, timeouts, break-ins. Routing decisions (load balancing, retries, circuit breakers)
// are made by the app when it forwards the Delivered message.
class SimEngine {
public:
    void Start() { running_ = true; }
    void Pause() { running_ = false; }
    bool IsRunning() const { return running_; }
    double NowMs() const { return sim_time_ms_; }

    // Advances the clock by exactly `ms` virtual milliseconds even while paused (the "Step" button).
    void Step(float ms, std::unordered_map<int, SimNodeConfig>& nodes) {
        bool was = running_;
        running_ = true;
        Update(ms / 1000.0f, nodes, 1000.0f);
        running_ = was;
    }

    void Reset() {
        running_ = false;
        sim_time_ms_ = 0.0;
        next_event_id_ = 1;
        next_message_id_ = 1;
        log_.clear();
        in_flight_.clear();
        recorded_actions_.clear();
        // Re-seeding on every Reset is what makes a replay deterministic.
        rng_.seed(seed_);
    }

    void SetSeed(unsigned seed) { seed_ = seed; }
    unsigned Seed() const { return seed_; }

    float Rand01() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_); }
    bool Roll(float percent) { return percent > 0.0f && Rand01() * 100.0f < percent; }

    // Advances the virtual clock, drains capacity queues, runs the autoscaler and resolves messages whose
    // latency has elapsed. `speed` is virtual-ms per real-second (1000 = real-time).
    void Update(float real_dt_seconds, std::unordered_map<int, SimNodeConfig>& nodes, float speed_ms_per_sec = 1000.0f) {
        if (!running_) return;
        const double dt_ms = static_cast<double>(real_dt_seconds) * speed_ms_per_sec;
        sim_time_ms_ += dt_ms;

        for (auto& kv : nodes) {
            SimNodeConfig& c = kv.second;
            float cap = c.Capacity();
            if (cap > 0.0f) c.backlog = std::max(0.0, c.backlog - static_cast<double>(cap) * dt_ms / 1000.0);
            else c.backlog = 0.0;
            Autoscale(kv.first, c);
        }

        for (size_t i = 0; i < in_flight_.size();) {
            if (sim_time_ms_ >= in_flight_[i].arrive_ms) {
                InFlightMessage m = std::move(in_flight_[i]);
                in_flight_.erase(in_flight_.begin() + static_cast<long>(i));
                Arrive(m, nodes);
            } else {
                ++i;
            }
        }
    }

    // Sends a message along a direct edge (from_id -> to_id). Fails immediately if the source isn't Running;
    // with probability `loss_percent` the packet is dropped in transit and logged as Failed on arrival time.
    // `edge_latency_ms` should include both nodes' processing latency and the connection's own latency.
    // Named EnqueueMessage rather than "SendMessage" because SendMessage is a WinUser.h macro.
    void EnqueueMessage(int from_id, int to_id, float edge_latency_ms, const std::string& label,
                        std::unordered_map<int, SimNodeConfig>& nodes, float loss_percent = 0.0f,
                        bool user_initiated = false, MsgMeta meta = MsgMeta()) {
        auto sit = nodes.find(from_id);
        if (sit != nodes.end() && sit->second.status != NodeStatus::Running) {
            PushEvent(SimEvent::Type::Failed, from_id, to_id, label + " (source down)", user_initiated, 0.0f, 0, Reason::Down, meta);
            return;
        }
        if (meta.origin < 0) meta.origin = from_id;
        InFlightMessage m;
        m.id = next_message_id_++;
        m.from_id = from_id;
        m.to_id = to_id;
        m.depart_ms = sim_time_ms_;
        m.arrive_ms = sim_time_ms_ + static_cast<double>(std::max(0.0f, edge_latency_ms));
        m.label = label;
        m.meta = meta;
        if (loss_percent > 0.0f) m.lost = Roll(loss_percent);
        in_flight_.push_back(m);
        PushEvent(SimEvent::Type::Sent, from_id, to_id, label, user_initiated, 0.0f, m.id, Reason::None, meta);
    }

    // A message that never leaves (open circuit breaker, cut link...): logged as an immediate failure.
    void FailFast(int from_id, int to_id, const std::string& label, Reason reason, MsgMeta meta = MsgMeta()) {
        PushEvent(SimEvent::Type::Failed, from_id, to_id, label, false, 0.0f, 0, reason, meta);
    }

    // A free-form note attached to a node (scaling, break-ins, cache hits...).
    void Note(int node_id, const std::string& label, Reason reason, MsgMeta meta = MsgMeta()) {
        PushEvent(SimEvent::Type::Info, node_id, node_id, label, false, 0.0f, 0, reason, meta);
    }

    void CrashNode(int id, std::unordered_map<int, SimNodeConfig>& nodes, bool user = true) {
        nodes[id].status = NodeStatus::Crashed;
        PushEvent(SimEvent::Type::NodeCrashed, id, id, "node crashed", user);
    }

    void RestartNode(int id, std::unordered_map<int, SimNodeConfig>& nodes, bool user = true) {
        nodes[id].status = NodeStatus::Running;
        nodes[id].backlog = 0.0;
        PushEvent(SimEvent::Type::NodeRestarted, id, id, "node restarted", user);
    }

    const std::vector<SimEvent>& Log() const { return log_; }
    const std::vector<InFlightMessage>& InFlight() const { return in_flight_; }
    const std::vector<SimEvent>& RecordedActions() const { return recorded_actions_; }

    // Fraction (0..1) of the way from depart to arrive - used to draw an animated pulse along an edge.
    static float Progress(const InFlightMessage& m, double now_ms) {
        double span = m.arrive_ms - m.depart_ms;
        if (span <= 0.0) return 1.0f;
        return static_cast<float>(std::clamp((now_ms - m.depart_ms) / span, 0.0, 1.0));
    }

private:
    void Autoscale(int id, SimNodeConfig& c) {
        if (!c.autoscale || c.capacity_rps <= 0.0f) return;
        if (c.live_instances <= 0) c.live_instances = std::max(1, c.instances);
        if (c.scale_apply_ms > 0.0 && sim_time_ms_ >= c.scale_apply_ms) {
            c.scale_apply_ms = 0.0;
            if (c.live_instances < c.max_instances) {
                ++c.live_instances;
                char b[96];
                std::snprintf(b, sizeof(b), "autoscaler: scaled out to %d instances", c.live_instances);
                Note(id, b, Reason::Scaled);
            }
        }
        float util = c.Utilization(sim_time_ms_);
        if (c.scale_apply_ms == 0.0 && util > 0.8f && c.live_instances < c.max_instances && sim_time_ms_ - c.last_scale_ms > 3000.0) {
            c.scale_apply_ms = sim_time_ms_ + 2000.0;  // instance warm-up time
            c.last_scale_ms = sim_time_ms_;
        } else if (c.scale_apply_ms == 0.0 && util < 0.3f && c.live_instances > std::max(1, c.instances) && sim_time_ms_ - c.last_scale_ms > 10000.0) {
            --c.live_instances;
            c.last_scale_ms = sim_time_ms_;
            char b[96];
            std::snprintf(b, sizeof(b), "autoscaler: scaled in to %d instances", c.live_instances);
            Note(id, b, Reason::Scaled);
        }
    }

    void Arrive(const InFlightMessage& m, std::unordered_map<int, SimNodeConfig>& nodes) {
        const float flight = static_cast<float>(m.arrive_ms - m.depart_ms);
        auto fail = [&](const char* why, Reason r, float queue_ms = 0.0f) {
            PushEvent(SimEvent::Type::Failed, m.from_id, m.to_id, m.label + why, false, flight + queue_ms, m.id, r, m.meta);
            auto d = nodes.find(m.to_id);
            if (d != nodes.end()) ++d->second.stat_dropped;
        };
        auto dit = nodes.find(m.to_id);
        if (m.lost) return fail(" (packet lost)", Reason::Lost);
        if (dit == nodes.end() || dit->second.status != NodeStatus::Running) return fail(" (destination down)", Reason::Down);
        SimNodeConfig& d = dit->second;
        const bool malicious = (m.meta.flags & kMsgMalicious) != 0;

        if ((m.meta.flags & kMsgTampered) && (m.meta.flags & kMsgEncrypted)) return fail(" (tampering detected - TLS)", Reason::Tampered);
        if (malicious && (d.kind == NodeKind::Firewall || d.kind == NodeKind::CDN) && Roll(d.block_pct))
            return fail(d.kind == NodeKind::Firewall ? " (blocked by firewall)" : " (absorbed by CDN)", Reason::Blocked);

        // arrival rate bookkeeping (1 s time constant)
        d.rate_ewma = d.Rate(sim_time_ms_) + 1.0;
        d.rate_at_ms = sim_time_ms_;
        if (d.rate_limit_rps > 0.0f && d.rate_ewma > d.rate_limit_rps) return fail(" (rate limited - 429)", Reason::RateLimited);

        float queue_ms = 0.0f;
        const float cap = d.Capacity();
        if (d.capacity_rps > 0.0f) {
            if (cap <= 0.01f || d.backlog >= d.queue_limit) return fail(" (overloaded - queue full)", Reason::Overloaded);
            queue_ms = static_cast<float>(d.backlog / cap * 1000.0);
            d.backlog += 1.0;
        }
        auto sit = nodes.find(m.from_id);
        if (sit != nodes.end() && sit->second.timeout_ms > 0.0f && flight + queue_ms > sit->second.timeout_ms)
            return fail(" (timed out)", Reason::Timeout, queue_ms);

        // break-ins
        if (malicious && (m.meta.attack == static_cast<int>(AttackType::SqlInjection) || m.meta.attack == static_cast<int>(AttackType::BruteForce)) &&
            !d.compromised) {
            float chance = 0.0f;
            if (m.meta.attack == static_cast<int>(AttackType::SqlInjection))
                chance = d.kind == NodeKind::Database ? 60.0f : (d.kind == NodeKind::Service || d.kind == NodeKind::Worker) ? 35.0f : 5.0f;
            else
                chance = d.kind == NodeKind::ApiGateway ? 30.0f : d.kind == NodeKind::Service ? 20.0f : 3.0f;
            if (d.kind == NodeKind::Client || d.kind == NodeKind::Firewall || d.kind == NodeKind::Attacker) chance = 0.0f;
            if (Roll(chance)) {
                d.compromised = true;
                Note(m.to_id, std::string("BREACH: ") + AttackLabel(static_cast<AttackType>(m.meta.attack)) + " succeeded", Reason::Breach, m.meta);
            }
        }
        PushEvent(SimEvent::Type::Delivered, m.from_id, m.to_id, m.label, false, flight + queue_ms, m.id, Reason::None, m.meta, queue_ms);
    }

    void PushEvent(SimEvent::Type type, int from_id, int to_id, const std::string& label, bool user_initiated = false,
                   float latency_ms = 0.0f, int message_id = 0, Reason reason = Reason::None, MsgMeta meta = MsgMeta(),
                   float queue_ms = 0.0f) {
        SimEvent e;
        e.id = next_event_id_++;
        e.sim_time_ms = sim_time_ms_;
        e.type = type;
        e.source_id = from_id;
        e.dest_id = to_id;
        e.label = label;
        e.user_initiated = user_initiated;
        e.latency_ms = latency_ms;
        e.message_id = message_id;
        e.reason = reason;
        e.meta = meta;
        e.queue_ms = queue_ms;
        if (user_initiated) recorded_actions_.push_back(e);
        log_.push_back(std::move(e));
        constexpr size_t kMaxLog = 800;  // rolling window - the timeline only ever shows the recent tail
        if (log_.size() > kMaxLog) log_.erase(log_.begin(), log_.begin() + static_cast<long>(log_.size() - kMaxLog));
    }

    bool running_ = false;
    double sim_time_ms_ = 0.0;
    int next_event_id_ = 1;
    int next_message_id_ = 1;
    std::vector<SimEvent> log_;
    std::vector<SimEvent> recorded_actions_;
    std::vector<InFlightMessage> in_flight_;
    unsigned seed_ = 1;
    std::mt19937 rng_{1};
};

}  // namespace sim
}  // namespace homeorhesis

#endif  // HOMEORHESIS_SIM_ENGINE_H
