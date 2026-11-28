#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

// Wait-free single-producer / single-consumer "latest window" tap.
//
// The audio thread pushes samples (never blocks, never allocates, never fails: old data is
// overwritten). The UI thread copies the most recent N samples whenever it wants a frame.
//
// Storage is std::atomic<float> with relaxed ordering. On x86-64 and ARM64 this compiles to
// plain loads/stores (zero overhead) but keeps the cross-thread access free of data races.
// The write counter is published with release / read with acquire.
class AnalysisTap
{
public:
    static constexpr int capacityLog2 = 17;                 // 131072 samples per channel
    static constexpr int capacity     = 1 << capacityLog2;  // > 2x the largest FFT (32768)
    static constexpr uint32_t mask    = capacity - 1;

    AnalysisTap()
        : left  (new std::atomic<float>[capacity]),
          right (new std::atomic<float>[capacity])
    {
        for (size_t i = 0; i < static_cast<size_t> (capacity); ++i)
        {
            left[i].store  (0.0f, std::memory_order_relaxed);
            right[i].store (0.0f, std::memory_order_relaxed);
        }
    }

    // Audio thread. `r` may equal `l` (mono).
    template <typename SampleType>
    void push (const SampleType* l, const SampleType* r, int numSamples) noexcept
    {
        auto pos = writePos.load (std::memory_order_relaxed);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto idx = static_cast<uint32_t> (pos + static_cast<uint64_t> (i)) & mask;
            left[idx].store  (static_cast<float> (l[i]), std::memory_order_relaxed);
            right[idx].store (static_cast<float> (r[i]), std::memory_order_relaxed);
        }

        writePos.store (pos + static_cast<uint64_t> (numSamples), std::memory_order_release);
    }

    // UI thread. Copies the latest `n` samples (n <= capacity / 2). Returns the write counter
    // that the copy corresponds to, so callers can detect "no new audio".
    uint64_t readLatest (float* dstL, float* dstR, int n) const noexcept
    {
        const auto end   = writePos.load (std::memory_order_acquire);
        const auto avail = static_cast<int64_t> (end < static_cast<uint64_t> (n) ? end : static_cast<uint64_t> (n));
        const auto pad   = n - static_cast<int> (avail);

        for (int i = 0; i < pad; ++i)
            dstL[i] = dstR[i] = 0.0f;

        const auto start = end - static_cast<uint64_t> (avail);

        for (int i = 0; i < static_cast<int> (avail); ++i)
        {
            const auto idx = static_cast<uint32_t> (start + static_cast<uint64_t> (i)) & mask;
            dstL[pad + i] = left[idx].load  (std::memory_order_relaxed);
            dstR[pad + i] = right[idx].load (std::memory_order_relaxed);
        }

        return end;
    }

    uint64_t getWritePosition() const noexcept { return writePos.load (std::memory_order_acquire); }

private:
    std::unique_ptr<std::atomic<float>[]> left, right;
    std::atomic<uint64_t> writePos { 0 };
};
