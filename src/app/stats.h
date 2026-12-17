// stats.h - live simulation statistics fed from the engine's event stream: totals, per-component counters,
// and short rolling time series for the Metrics tab.

#ifndef HOMEORHESIS_APP_STATS_H
#define HOMEORHESIS_APP_STATS_H

#include <algorithm>
#include <deque>
#include <unordered_map>
#include <vector>

#include "sim/engine.h"

namespace homeorhesis {

struct NodeStats {
    int sent = 0, received = 0, failed = 0;
    float heat = 0.0f;  // decays towards 0; bumped by activity (drives the glow on a node)
};

struct Series {
    static constexpr size_t kMax = 90;
    std::deque<float> v;
    void Push(float x) {
        v.push_back(x);
        if (v.size() > kMax) v.pop_front();
    }
    float Last() const { return v.empty() ? 0.0f : v.back(); }
    float Max() const {
        float m = 0.0f;
        for (float x : v) m = std::max(m, x);
        return m;
    }
};

struct SimStats {
    int sent = 0, delivered = 0, failed = 0;
    // security / capacity counters
    int attack_sent = 0, attack_blocked = 0, attack_through = 0;
    int breaches = 0, intercepted = 0, tampered = 0, cache_hits = 0, cache_misses = 0, scale_events = 0, retries = 0;
    int by_reason[32] = {0};  // failures by sim::Reason
    double latency_sum = 0.0;
    int latency_n = 0;
    std::unordered_map<int, NodeStats> per_node;

    // One sample per kBucketMs of simulated time.
    static constexpr double kBucketMs = 500.0;
    Series throughput;  // delivered per second
    Series failures;    // failed per second
    Series in_flight;
    Series latency;     // mean delivery latency in the bucket (ms)
    Series attack;      // attack messages per second reaching their target
    int b_attack = 0;
    double bucket_start = 0.0;
    int b_delivered = 0, b_failed = 0, b_lat_n = 0;
    double b_lat_sum = 0.0;

    void Reset() { *this = SimStats(); }

    double AvgLatency() const { return latency_n ? latency_sum / latency_n : 0.0; }
    float SuccessRate() const {
        int done = delivered + failed;
        return done ? 100.0f * static_cast<float>(delivered) / static_cast<float>(done) : 100.0f;
    }

    void OnEvent(const sim::SimEvent& e) {
        const bool bad = (e.meta.flags & sim::kMsgMalicious) != 0;
        switch (e.type) {
            case sim::SimEvent::Type::Sent:
                if (bad) ++attack_sent; else ++sent;
                ++per_node[e.source_id].sent;
                per_node[e.source_id].heat = std::min(1.0f, per_node[e.source_id].heat + 0.5f);
                break;
            case sim::SimEvent::Type::Delivered:
                if (e.meta.flags & sim::kMsgTampered) ++tampered;
                if (bad) {
                    ++attack_through;
                    ++b_attack;
                    per_node[e.dest_id].heat = std::min(1.0f, per_node[e.dest_id].heat + 0.4f);
                    break;
                }
                ++delivered;
                ++b_delivered;
                ++per_node[e.dest_id].received;
                per_node[e.dest_id].heat = std::min(1.0f, per_node[e.dest_id].heat + 0.6f);
                latency_sum += e.latency_ms;
                ++latency_n;
                b_lat_sum += e.latency_ms;
                ++b_lat_n;
                break;
            case sim::SimEvent::Type::Failed:
                ++by_reason[static_cast<int>(e.reason) & 31];
                ++per_node[e.dest_id].failed;
                if (bad) { ++attack_blocked; break; }
                ++failed;
                ++b_failed;
                break;
            case sim::SimEvent::Type::Info:
                if (e.reason == sim::Reason::Breach) ++breaches;
                else if (e.reason == sim::Reason::Scaled) ++scale_events;
                else if (e.reason == sim::Reason::CacheHit) ++cache_hits;
                break;
            default: break;
        }
    }

    // Called once per frame with the engine clock.
    void Tick(double now_ms, size_t in_flight_count, float dt) {
        for (auto& kv : per_node) kv.second.heat = std::max(0.0f, kv.second.heat - dt * 1.4f);
        if (now_ms < bucket_start) bucket_start = now_ms;  // engine was reset
        while (now_ms - bucket_start >= kBucketMs) {
            bucket_start += kBucketMs;
            const float per_sec = 1000.0f / static_cast<float>(kBucketMs);
            throughput.Push(static_cast<float>(b_delivered) * per_sec);
            failures.Push(static_cast<float>(b_failed) * per_sec);
            in_flight.Push(static_cast<float>(in_flight_count));
            latency.Push(b_lat_n ? static_cast<float>(b_lat_sum / b_lat_n) : (latency.v.empty() ? 0.0f : latency.Last()));
            attack.Push(static_cast<float>(b_attack) * per_sec);
            b_attack = 0;
            b_delivered = b_failed = b_lat_n = 0;
            b_lat_sum = 0.0;
        }
    }
};

}  // namespace homeorhesis

#endif  // HOMEORHESIS_APP_STATS_H
