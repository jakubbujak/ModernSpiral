#pragma once

#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace ms
{
// Iterative radix-2 complex FFT (forward, unnormalised) with precomputed twiddles and
// bit-reversal table. Size: power of two. Allocation only in the constructor.
class FFT
{
public:
    using cf = std::complex<float>;

    explicit FFT (int order) : n (1 << order), log2n (order), twiddle ((size_t) (n / 2)), rev ((size_t) n)
    {
        for (int i = 0; i < n / 2; ++i)
        {
            const double a = -2.0 * 3.14159265358979323846 * (double) i / (double) n;
            twiddle[(size_t) i] = cf ((float) std::cos (a), (float) std::sin (a));
        }
        for (int i = 0; i < n; ++i)
        {
            uint32_t r = 0, x = (uint32_t) i;
            for (int b = 0; b < log2n; ++b) { r = (r << 1) | (x & 1u); x >>= 1; }
            rev[(size_t) i] = r;
        }
    }

    int size() const noexcept { return n; }

    // out must not alias in.
    void forward (const cf* in, cf* out) const noexcept
    {
        for (int i = 0; i < n; ++i)
            out[rev[(size_t) i]] = in[i];

        // First two stages specialised (twiddles 1 and -i).
        for (int i = 0; i < n; i += 2)
        {
            const cf a = out[i], b = out[i + 1];
            out[i] = a + b; out[i + 1] = a - b;
        }
        if (n >= 4)
        {
            for (int i = 0; i < n; i += 4)
            {
                const cf a = out[i], b = out[i + 2], c = out[i + 1], d = out[i + 3];
                const cf dj (d.imag(), -d.real());   // d * -i
                out[i]     = a + b; out[i + 2] = a - b;
                out[i + 1] = c + dj; out[i + 3] = c - dj;
            }
        }

        for (int len = 8; len <= n; len <<= 1)
        {
            const int half = len >> 1;
            const int step = n / len;
            for (int i = 0; i < n; i += len)
            {
                cf* p = out + i;
                cf* q = p + half;
                for (int k = 0; k < half; ++k)
                {
                    const cf w = twiddle[(size_t) (k * step)];
                    const float tr = q[k].real() * w.real() - q[k].imag() * w.imag();
                    const float ti = q[k].real() * w.imag() + q[k].imag() * w.real();
                    const cf t (tr, ti);
                    q[k] = p[k] - t;
                    p[k] = p[k] + t;
                }
            }
        }
    }

private:
    int n, log2n;
    std::vector<cf> twiddle;
    std::vector<uint32_t> rev;
};
} // namespace ms
