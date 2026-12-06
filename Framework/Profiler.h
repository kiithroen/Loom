#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace framework {

// 가벼운 계층형 프레임 프로파일러. 헤더만이라 raylib 없는 시뮬레이션 계층에서도 구역을 표시한다.
// 구역은 LOOM_PROFILE_SCOPE("이름") 으로 감싸고, 같은 부모 아래 같은 이름은 한 노드로 모은다.
// 앱 루프가 프레임마다 BeginFrame·EndFrame 을 부르며, 그 사이가 아니거나 꺼져 있으면 구역 표시는 아무것도 하지 않는다.
// 한 스레드(게임 루프)에서만 쓴다. 재는 것만 하고 시뮬레이션에 영향을 주지 않는다
class Profiler {
public:
    // 평균·최대를 내는 최근 프레임 수
    static constexpr int kHistory = 120;

    // 한 구역의 최근 kHistory 프레임 통계. 시간은 밀리초, 프레임 평균은 기록된 프레임으로만 낸다
    struct ZoneStat {
        const char* name = "";
        int depth = 0;
        bool idle = false;      // 기다리는 구역(버퍼 교체·프레임 제한). 바쁜 시간에서 뺀다
        double avgMs = 0.0;     // 자식을 포함한 프레임당 평균
        double maxMs = 0.0;
        double selfAvgMs = 0.0; // 자식을 뺀 프레임당 평균
        double avgCalls = 0.0;  // 프레임당 평균 호출 수
    };

    struct CounterStat {
        const char* name = "";
        double avg = 0.0;
        int64_t max = 0;
        int64_t last = 0;
    };

    static Profiler& Instance() {
        static Profiler profiler;
        return profiler;
    }

    bool Enabled() const { return enabled_; }
    // 켜고 끄기는 다음 BeginFrame 부터 적용한다. 켤 때 지난 기록을 지운다
    void SetEnabled(bool enabled) { wantEnabled_ = enabled; }

    void BeginFrame() {
        if (wantEnabled_ != enabled_) {
            enabled_ = wantEnabled_;
            if (enabled_) {
                Clear();
            }
        }
        active_ = enabled_;
        if (!active_) {
            return;
        }
        if (nodes_.empty()) {
            nodes_.push_back(Node{"Frame", -1, 0, false, {}});
        }
        for (Node& n : nodes_) {
            n.frameNs = 0;
            n.frameCalls = 0;
        }
        stack_.clear();
        stack_.push_back({0, Now()});
    }

    // intervalSeconds 는 지난 프레임에서 이번 프레임까지의 벽시계 간격(raylib GetFrameTime)
    void EndFrame(float intervalSeconds) {
        if (!active_) {
            return;
        }
        while (stack_.size() > 1) {
            Pop();
        }
        Node& root = nodes_[0];
        root.frameNs = Now() - stack_[0].startNs;
        root.frameCalls = 1;
        stack_.clear();
        const size_t slot = static_cast<size_t>(frame_ % kHistory);
        for (Node& n : nodes_) {
            n.historyNs[slot] = n.frameNs;
            n.historyCalls[slot] = n.frameCalls;
        }
        for (Counter& c : counters_) {
            c.history[slot] = c.frameValue;
        }
        intervalNs_[slot] = static_cast<int64_t>(static_cast<double>(intervalSeconds) * 1e9);
        ++frame_;
        active_ = false;
    }

    // 구역을 연다. 연 구역이면 true 이고 그때만 Pop 한다(ProfileScope 가 짝을 맞춘다)
    bool Push(const char* name, bool idle = false) {
        if (!active_) {
            return false;
        }
        const int parent = stack_.back().node;
        const int node = FindOrAddChild(parent, name, idle);
        stack_.push_back({node, Now()});
        return true;
    }

    void Pop() {
        if (!active_ || stack_.size() <= 1) {
            return;
        }
        const Open open = stack_.back();
        stack_.pop_back();
        Node& n = nodes_[static_cast<size_t>(open.node)];
        n.frameNs += Now() - open.startNs;
        n.frameCalls++;
    }

    // 이번 프레임의 값. 한 프레임에 여러 번 부르면 마지막 값이, 부르지 않으면 지난 값이 남는다(틱이 돌지 않은 프레임)
    void SetCounter(const char* name, int64_t value) {
        if (!active_) {
            return;
        }
        FindOrAddCounter(name).frameValue = value;
    }

    // 기록된 프레임 수(최대 kHistory)
    int RecordedFrames() const { return static_cast<int>(std::min<int64_t>(frame_, kHistory)); }

    // 구역 통계를 트리 전위 순서(자식은 처음 연 순서)로 돌려준다. 첫 원소가 프레임 전체다
    std::vector<ZoneStat> Zones() const {
        std::vector<ZoneStat> out;
        if (!nodes_.empty()) {
            AppendZone(0, out);
        }
        return out;
    }

    std::vector<CounterStat> Counters() const {
        std::vector<CounterStat> out;
        const int frames = RecordedFrames();
        for (const Counter& c : counters_) {
            CounterStat s;
            s.name = c.name;
            int64_t sum = 0;
            for (int i = 0; i < frames; ++i) {
                sum += c.history[static_cast<size_t>(i)];
                s.max = std::max(s.max, c.history[static_cast<size_t>(i)]);
            }
            s.avg = frames > 0 ? static_cast<double>(sum) / frames : 0.0;
            s.last = frame_ > 0 ? c.history[static_cast<size_t>((frame_ - 1) % kHistory)] : 0;
            out.push_back(s);
        }
        return out;
    }

    // 프레임 간격의 평균(밀리초)
    double AvgIntervalMs() const { return AvgMs(intervalNs_); }

    // 프레임 전체에서 기다리는 구역을 뺀 평균(밀리초). 이것이 프레임 예산과 견줄 값이다
    double AvgBusyMs() const {
        if (nodes_.empty()) {
            return 0.0;
        }
        double idle = 0.0;
        for (const Node& n : nodes_) {
            if (n.idle) {
                idle += AvgMs(n.historyNs);
            }
        }
        return AvgMs(nodes_[0].historyNs) - idle;
    }

    // 최근 프레임의 전체·바쁜 시간(밀리초). ago 0 이 가장 최근이다
    double FrameMs(int ago) const { return HistoryMs(0, ago); }
    double BusyMs(int ago) const {
        if (nodes_.empty()) {
            return 0.0;
        }
        double ms = HistoryMs(0, ago);
        for (size_t i = 0; i < nodes_.size(); ++i) {
            if (nodes_[i].idle) {
                ms -= HistoryMs(static_cast<int>(i), ago);
            }
        }
        return ms;
    }

    // 사람이 읽는 한 덩어리 보고서. 로그로 남길 때 쓴다
    std::string FormatReport() const {
        std::string out;
        char line[160];
        std::snprintf(line, sizeof(line), "profile: %d frames, busy %.3f ms, interval %.3f ms\n", RecordedFrames(),
                      AvgBusyMs(), AvgIntervalMs());
        out += line;
        out += "zone                             avg ms   self ms    max ms   calls\n";
        for (const ZoneStat& z : Zones()) {
            std::string label(static_cast<size_t>(z.depth) * 2, ' ');
            label += z.name;
            if (z.idle) {
                label += " (idle)";
            }
            std::snprintf(line, sizeof(line), "%-30s %9.3f %9.3f %9.3f %7.1f\n", label.c_str(), z.avgMs, z.selfAvgMs,
                          z.maxMs, z.avgCalls);
            out += line;
        }
        for (const CounterStat& c : Counters()) {
            std::snprintf(line, sizeof(line), "counter %-22s avg %.1f max %lld\n", c.name, c.avg,
                          static_cast<long long>(c.max));
            out += line;
        }
        return out;
    }

private:
    struct Node {
        const char* name;
        int parent;
        int depth;
        bool idle;
        std::vector<int> children;
        int64_t frameNs = 0;
        int frameCalls = 0;
        std::array<int64_t, kHistory> historyNs{};
        std::array<int, kHistory> historyCalls{};
    };
    struct Counter {
        const char* name;
        int64_t frameValue = 0;
        std::array<int64_t, kHistory> history{};
    };
    struct Open {
        int node;
        int64_t startNs;
    };

    static int64_t Now() {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    static bool SameName(const char* a, const char* b) { return a == b || std::strcmp(a, b) == 0; }

    void Clear() {
        nodes_.clear();
        counters_.clear();
        frame_ = 0;
        intervalNs_.fill(0);
    }

    // 부모의 자식 목록을 처음 연 순서로 찾는다. 구역 수가 적어 선형 탐색이 해시보다 싸고 순서도 고정된다
    int FindOrAddChild(int parent, const char* name, bool idle) {
        for (int child : nodes_[static_cast<size_t>(parent)].children) {
            if (SameName(nodes_[static_cast<size_t>(child)].name, name)) {
                return child;
            }
        }
        const int index = static_cast<int>(nodes_.size());
        nodes_.push_back(Node{name, parent, nodes_[static_cast<size_t>(parent)].depth + 1, idle, {}});
        nodes_[static_cast<size_t>(parent)].children.push_back(index);
        return index;
    }

    Counter& FindOrAddCounter(const char* name) {
        for (Counter& c : counters_) {
            if (SameName(c.name, name)) {
                return c;
            }
        }
        counters_.push_back(Counter{name});
        return counters_.back();
    }

    template <typename Array>
    double AvgMs(const Array& history) const {
        const int frames = RecordedFrames();
        if (frames == 0) {
            return 0.0;
        }
        int64_t sum = 0;
        for (int i = 0; i < frames; ++i) {
            sum += history[static_cast<size_t>(i)];
        }
        return static_cast<double>(sum) / frames / 1e6;
    }

    double HistoryMs(int node, int ago) const {
        if (ago < 0 || ago >= RecordedFrames()) {
            return 0.0;
        }
        const size_t slot = static_cast<size_t>((frame_ - 1 - ago) % kHistory);
        return static_cast<double>(nodes_[static_cast<size_t>(node)].historyNs[slot]) / 1e6;
    }

    void AppendZone(int index, std::vector<ZoneStat>& out) const {
        const Node& n = nodes_[static_cast<size_t>(index)];
        const int frames = RecordedFrames();
        ZoneStat s;
        s.name = n.name;
        s.depth = n.depth;
        s.idle = n.idle;
        int64_t sum = 0;
        int64_t calls = 0;
        int64_t maxNs = 0;
        for (int i = 0; i < frames; ++i) {
            sum += n.historyNs[static_cast<size_t>(i)];
            calls += n.historyCalls[static_cast<size_t>(i)];
            maxNs = std::max(maxNs, n.historyNs[static_cast<size_t>(i)]);
        }
        s.avgMs = frames > 0 ? static_cast<double>(sum) / frames / 1e6 : 0.0;
        s.maxMs = static_cast<double>(maxNs) / 1e6;
        s.avgCalls = frames > 0 ? static_cast<double>(calls) / frames : 0.0;
        double children = 0.0;
        for (int child : n.children) {
            children += AvgMs(nodes_[static_cast<size_t>(child)].historyNs);
        }
        s.selfAvgMs = s.avgMs - children;
        out.push_back(s);
        for (int child : n.children) {
            AppendZone(child, out);
        }
    }

    bool enabled_ = false;
    bool wantEnabled_ = false;
    bool active_ = false;
    int64_t frame_ = 0;
    std::vector<Node> nodes_;  // 0 은 프레임 전체
    std::vector<Counter> counters_;
    std::vector<Open> stack_;
    std::array<int64_t, kHistory> intervalNs_{};
};

// 구역 하나를 범위로 잰다. 프로파일러가 꺼져 있으면 플래그 하나만 본다
class ProfileScope {
public:
    explicit ProfileScope(const char* name, bool idle = false) : pushed_(Profiler::Instance().Push(name, idle)) {}
    ~ProfileScope() {
        if (pushed_) {
            Profiler::Instance().Pop();
        }
    }
    ProfileScope(const ProfileScope&) = delete;
    ProfileScope& operator=(const ProfileScope&) = delete;

private:
    bool pushed_;
};

}  // namespace framework

#define LOOM_PROFILE_CONCAT_INNER(a, b) a##b
#define LOOM_PROFILE_CONCAT(a, b) LOOM_PROFILE_CONCAT_INNER(a, b)
// 이 범위를 이름 붙은 구역으로 잰다. 이름은 프로그램이 끝날 때까지 살아 있는 문자열(보통 리터럴)이어야 한다
#define LOOM_PROFILE_SCOPE(name) ::framework::ProfileScope LOOM_PROFILE_CONCAT(loomProfileScope_, __LINE__)(name)
// 기다리는 구역(버퍼 교체·프레임 제한). 바쁜 시간에서 뺀다
#define LOOM_PROFILE_IDLE_SCOPE(name) \
    ::framework::ProfileScope LOOM_PROFILE_CONCAT(loomProfileScope_, __LINE__)(name, true)
