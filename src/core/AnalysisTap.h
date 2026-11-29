#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace ms
{
// Wait-free single-producer / single-consumer "latest window" tap.
// The audio thread pushes (never blocks, never allocates, overwrites old data).
// The render thread copies the most recent N samples when it wants a frame.
// Relaxed std::atomic<float> compiles to plain moves on x86-64 / ARM64 (zero overhead)
// while keeping the cross-thread access free of data races.
class AnalysisTap
{
public:
    static constexpr int capacityLog2 = 17;                 // 131072 samples per channel
    static constexpr int capacity     = 1 << capacityLog2;  // > 2x the largest FFT (32768)
    static constexpr uint32_t mask    = capacity - 1;

    AnalysisTap()
        : left (new std::atomic<float>[capacity]), right (new std::atomic<float>[capacity])
    {
        for (size_t i = 0; i < (size_t) capacity; ++i)
        {
            left[i].store (0.0f, std::memory_order_relaxed);
            right[i].store (0.0f, std::memory_order_relaxed);
        }
    }

    template <typename T>
    void push (const T* l, const T* r, int numSamples) noexcept
    {
        const auto pos = writePos.load (std::memory_order_relaxed);
        for (int i = 0; i < numSamples; ++i)
        {
            const auto idx = (uint32_t) (pos + (uint64_t) i) & mask;
            left[idx].store ((float) l[i], std::memory_order_relaxed);
            right[idx].store ((float) r[i], std::memory_order_relaxed);
        }
        writePos.store (pos + (uint64_t) numSamples, std::memory_order_release);
    }

    uint64_t readLatest (float* dstL, float* dstR, int n) const noexcept
    {
        const auto end   = writePos.load (std::memory_order_acquire);
        const int avail  = (int) (end < (uint64_t) n ? end : (uint64_t) n);
        const int pad    = n - avail;
        for (int i = 0; i < pad; ++i)
            dstL[i] = dstR[i] = 0.0f;

        const auto start = end - (uint64_t) avail;
        for (int i = 0; i < avail; ++i)
        {
            const auto idx = (uint32_t) (start + (uint64_t) i) & mask;
            dstL[pad + i] = left[idx].load (std::memory_order_relaxed);
            dstR[pad + i] = right[idx].load (std::memory_order_relaxed);
        }
        return end;
    }

    uint64_t getWritePosition() const noexcept { return writePos.load (std::memory_order_acquire); }

private:
    std::unique_ptr<std::atomic<float>[]> left, right;
    std::atomic<uint64_t> writePos { 0 };
};
} // namespace ms
