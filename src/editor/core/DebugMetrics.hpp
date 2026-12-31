#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mega::editor {

struct FrameMetrics {
    float frameMs = 0.0f;
    float fps = 0.0f;
    float simMs = 0.0f;
    float meshMs = 0.0f;
    float drawMs = 0.0f;
    uint32_t drawCalls = 0;
    uint32_t triangles = 0;
    uint32_t activeChunks = 0;
    uint32_t visibleChunks = 0;
    uint32_t culledChunks = 0;
};

// Fixed-capacity ring buffer of recent frame metrics for ProfilerPanel & status bar.
template <size_t Capacity = 300>
class DebugMetricsBuffer {
public:
    void push(const FrameMetrics& m) {
        samples_[writeIdx_] = m;
        writeIdx_ = (writeIdx_ + 1) % Capacity;
        if (count_ < Capacity) ++count_;
    }

    size_t count() const { return count_; }
    static constexpr size_t capacity() { return Capacity; }

    FrameMetrics latest() const {
        if (count_ == 0) return {};
        size_t idx = (writeIdx_ + Capacity - 1) % Capacity;
        return samples_[idx];
    }

    // Returns oldest-to-newest frame times in ms.
    void copyFrameTimes(std::vector<float>& out) const {
        out.resize(count_);
        size_t start = (count_ == Capacity) ? writeIdx_ : 0;
        for (size_t i = 0; i < count_; ++i) {
            out[i] = samples_[(start + i) % Capacity].frameMs;
        }
    }

    float avgFrameMs() const {
        if (count_ == 0) return 0.0f;
        float sum = 0.0f;
        for (size_t i = 0; i < count_; ++i) sum += samples_[i].frameMs;
        return sum / static_cast<float>(count_);
    }

    float avgFps() const {
        float avg = avgFrameMs();
        return avg > 1e-4f ? (1000.0f / avg) : 0.0f;
    }

    float onePercentLowFps() const {
        if (count_ == 0) return 0.0f;
        std::vector<float> ms;
        copyFrameTimes(ms);
        std::sort(ms.begin(), ms.end(), std::greater<float>());
        size_t topN = std::max<size_t>(1, ms.size() / 100);
        float sum = 0.0f;
        for (size_t i = 0; i < topN; ++i) sum += ms[i];
        float worstMs = sum / static_cast<float>(topN);
        return worstMs > 1e-4f ? (1000.0f / worstMs) : 0.0f;
    }

    void clear() {
        writeIdx_ = 0;
        count_ = 0;
    }

private:
    std::array<FrameMetrics, Capacity> samples_{};
    size_t writeIdx_ = 0;
    size_t count_ = 0;
};

} // namespace mega::editor
