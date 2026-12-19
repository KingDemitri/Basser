// Polyphase IIR half-band oversampling (allpass pairs), minimum phase, near-zero latency.
// Coefficient design follows the classic elliptic half-band method (as in
// Laurent de Soras' HIIR library, WTFPL).
#pragma once
#include <cmath>
#include <vector>
#include <array>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace bsr {

inline std::vector<double> designHalfband (int nbrCoefs, double transition)
{
    double k = std::tan ((1.0 - transition * 2.0) * M_PI / 4.0);
    k *= k;
    const double kksqrt = std::pow (1.0 - k * k, 0.25);
    const double e = 0.5 * (1.0 - kksqrt) / (1.0 + kksqrt);
    const double e2 = e * e, e4 = e2 * e2;
    const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
    const int order = nbrCoefs * 2 + 1;

    std::vector<double> c ((size_t) nbrCoefs);
    for (int idx = 0; idx < nbrCoefs; ++idx)
    {
        const int cc = idx + 1;
        double num = 0.0, t;
        int i = 0, j = 1;
        do { t = std::pow (q, (double) (i * (i + 1))) * std::sin ((i * 2 + 1) * cc * M_PI / order) * j;
             num += t; j = -j; ++i; } while (std::fabs (t) > 1e-100);
        num *= std::pow (q, 0.25);
        double den = 0.0; i = 1; j = -1;
        do { t = std::pow (q, (double) (i * i)) * std::cos (i * 2 * cc * M_PI / order) * j;
             den += t; j = -j; ++i; } while (std::fabs (t) > 1e-100);
        den += 0.5;
        const double ww = num / den, wwsq = ww * ww;
        const double x = std::sqrt ((1.0 - wwsq * k) * (1.0 - wwsq / k)) / (1.0 + wwsq);
        c[(size_t) idx] = (1.0 - x) / (1.0 + x);
    }
    return c;
}

// Chain of first-order allpass sections running at the low rate.
struct AllpassChain
{
    std::vector<double> c, mx, my;
    void init (const std::vector<double>& coefs) { c = coefs; mx.assign (c.size(), 0.0); my.assign (c.size(), 0.0); }
    void reset() { std::fill (mx.begin(), mx.end(), 0.0); std::fill (my.begin(), my.end(), 0.0); }
    inline double process (double x)
    {
        for (size_t i = 0; i < c.size(); ++i)
        {
            const double y = (x - my[i]) * c[i] + mx[i];
            mx[i] = x; my[i] = y; x = y;
        }
        return x;
    }
};

struct HalfbandStage
{
    AllpassChain upA, upB, dnA, dnB;
    void init (const std::vector<double>& coefs)
    {
        std::vector<double> ev, od;
        for (size_t i = 0; i < coefs.size(); ++i) (i % 2 == 0 ? ev : od).push_back (coefs[i]);
        upA.init (ev); upB.init (od); dnA.init (ev); dnB.init (od);
    }
    void reset() { upA.reset(); upB.reset(); dnA.reset(); dnB.reset(); }
    inline void up (double x, double& o0, double& o1) { o0 = upA.process (x); o1 = upB.process (x); }
    inline double down (double i0, double i1) { return 0.5 * (dnA.process (i1) + dnB.process (i0)); }
};

// 4x = two 2x stages. Stage 1 (base<->2x) is steep, stage 2 (2x<->4x) is gentle.
struct Oversampler4x
{
    HalfbandStage s1, s2;
    Oversampler4x()
    {
        s1.init (designHalfband (12, 0.0365)); // ~20.2 kHz passband edge at 44.1 kHz
        s2.init (designHalfband (4, 0.255));
    }
    void reset() { s1.reset(); s2.reset(); }
    inline void up (double x, double* out4)
    {
        double a, b; s1.up (x, a, b);
        s2.up (a, out4[0], out4[1]);
        s2.up (b, out4[2], out4[3]);
    }
    inline double down (const double* in4)
    {
        const double a = s2.down (in4[0], in4[1]);
        const double b = s2.down (in4[2], in4[3]);
        return s1.down (a, b);
    }
};

} // namespace bsr
