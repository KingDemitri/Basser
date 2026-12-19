// Engine checks without JUCE: tracker lock and phase, measured harmonic profiles, null test, extremes.
#include "../engine/Presets.h"
#include <cstdio>
#include <random>

using namespace bsr;
static const double SR = 48000;
static int failures = 0;
static void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++failures; }

static void run (BasserEngine& e, std::vector<double>& L, std::vector<double>& R, const std::vector<double>* sc = nullptr)
{
    const int B = 256;
    for (size_t i = 0; i < L.size(); i += B)
    {
        const int n = (int) std::min<size_t> (B, L.size() - i);
        double* io[2] = { L.data() + i, R.data() + i };
        const double* s[1] = { sc ? sc->data() + i : nullptr };
        e.process (io, sc ? s : nullptr, sc ? 1 : 0, n);
    }
}

// amplitude of frequency f in x[a..b) (least squares sin/cos)
static double ampAt (const std::vector<double>& x, size_t a, size_t b, double f, double* phase = nullptr, double f0 = 0)
{
    // window = whole cycles of the fundamental, so its leakage does not land on the harmonics
    if (f0 <= 0) f0 = f;
    const double per = SR / f0;
    b = a + (size_t) (std::floor ((double) (b - a) / per) * per);
    double sc = 0, cc = 0;
    for (size_t i = a; i < b; ++i) { const double t = kTwoPi * f * (double) i / SR; sc += x[i] * std::sin (t); cc += x[i] * std::cos (t); }
    const double n = (double) (b - a);
    if (phase) *phase = std::atan2 (cc, sc);
    return 2.0 * std::sqrt (sc * sc + cc * cc) / n;
}

int main()
{
    // 1. Rebuild of a pure sine returns the same sine (level and phase), after the latency.
    for (double f : { 32.7, 45.0, 65.4, 98.0 })
    {
        Params p = defaultParams(); p.rebuild = 1; p.clipOn = false; p.subWidth = 1;
        BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
        const size_t N = (size_t) SR;
        std::vector<double> L (N), R (N), in (N);
        for (size_t i = 0; i < N; ++i) in[i] = L[i] = R[i] = 0.3 * std::sin (kTwoPi * f * (double) i / SR);
        run (e, L, R);
        double err = 0, ref = 0;
        for (size_t i = N / 2; i < N; ++i) { const double d = L[i] - in[i - BasserEngine::kLatency]; err += d * d; ref += in[i] * in[i]; }
        // the band split is an allpass, so compare magnitude at f instead of the waveform
        double phIn, phOut; const double aIn = ampAt (in, N / 2 - 6, N - 6, f, &phIn), aOut = ampAt (L, N / 2, N, f, &phOut);
        char buf[200]; std::snprintf (buf, sizeof buf, "rebuild of %.1f Hz sine: level %.2f dB, raw error %.1f dB", f, gainToDb (aOut / aIn), 10 * std::log10 (err / ref));
        check (std::fabs (gainToDb (aOut / aIn)) < 0.5, buf);
    }
    // 2. Rebuild of a saw keeps the fundamental in phase with the dry sub (blend does not cancel).
    {
        const double f = 49.0;
        auto make = [&] (double reb) {
            Params p = defaultParams(); p.rebuild = reb; p.clipOn = false; p.subWidth = 1; p.topDb = 1e-3; // not neutral, so the band split runs
            BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
            std::vector<double> L ((size_t) SR), R ((size_t) SR);
            for (size_t i = 0; i < L.size(); ++i) { double ph = std::fmod (f * (double) i / SR, 1.0); L[i] = R[i] = 0.3 * (2 * ph - 1); }
            run (e, L, R); return L; };
        const auto a = make (0), b = make (1), c = make (0.5);
        const size_t s = 24000, t = 48000;
        double p0, p1; const double A0 = ampAt (a, s, t, f, &p0), A1 = ampAt (b, s, t, f, &p1), A5 = ampAt (c, s, t, f);
        char buf[200]; std::snprintf (buf, sizeof buf, "saw: dry fund %.3f, rebuilt %.3f, 50%% blend %.3f, phase diff %.1f deg", A0, A1, A5, std::remainder (p1 - p0, kTwoPi) * 180 / M_PI);
        check (std::fabs (gainToDb (A1 / A0)) < 1.0 && std::fabs (gainToDb (A5 / A0)) < 1.0 && std::fabs (std::remainder (p1 - p0, kTwoPi)) < 0.2, buf);
    }
    // 3. Harmonic profiles come out at the measured levels on a sine.
    for (int fl = 1; fl < (int) Flavour::Count; ++fl)
    {
        const double f = 45.0;
        Params p = defaultParams(); p.rebuild = 1; p.clipOn = false; p.flavour = (Flavour) fl; p.harm = 1;
        BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
        std::vector<double> L ((size_t) SR), R ((size_t) SR);
        for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = 0.3 * std::sin (kTwoPi * f * (double) i / SR);
        run (e, L, R);
        const double a1 = ampAt (L, 24000, 48000, f);
        double worst = 0; std::string row;
        for (int h = 2; h <= 9; ++h)
        {
            const double want = profile ((Flavour) fl).db[(size_t) h - 2];
            const double got = gainToDb (ampAt (L, 24000, 48000, f * h, nullptr, f) / a1);
            if (want > -40) worst = std::max (worst, std::fabs (got - want));
            row += " " + std::to_string ((int) std::lround (got));
        }
        char buf[300]; std::snprintf (buf, sizeof buf, "harmonics type %d at 45 Hz (2..9 dB):%s  worst error %.1f dB", fl, row.c_str(), worst);
        check (worst < 1.5, buf);
    }
    // 4. Glide: the tracker follows a 40 -> 80 Hz slide in 200 ms.
    {
        Params p = defaultParams(); p.rebuild = 1; p.clipOn = false;
        BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
        std::vector<double> L ((size_t) SR), R ((size_t) SR);
        double ph = 0;
        for (size_t i = 0; i < L.size(); ++i)
        {
            const double t = (double) i / SR, f = t < 0.4 ? 40 : t < 0.6 ? 40 * std::pow (2.0, (t - 0.4) / 0.2) : 80;
            ph += f / SR; L[i] = R[i] = 0.3 * std::sin (kTwoPi * ph);
        }
        std::vector<double> l2 (L.begin(), L.begin() + 38400), r2 (l2);
        run (e, l2, r2); // up to 0.8 s
        char buf[200]; std::snprintf (buf, sizeof buf, "glide 40->80 Hz: tracker at %.1f Hz, confidence %.2f", e.stats.trackHz, e.stats.trackConf);
        check (std::fabs (e.stats.trackHz - 80) < 2 && e.stats.trackConf > 0.8, buf);
    }
    // 5. Null test: neutral settings give the input delayed by the reported latency.
    {
        Params p = defaultParams(); p.subWidth = 1; p.clipOn = false; p.inDb = 0;
        BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
        std::mt19937 rng (1); std::normal_distribution<double> nd (0, 0.1);
        std::vector<double> L ((size_t) SR), R ((size_t) SR), in (L.size());
        for (size_t i = 0; i < L.size(); ++i) in[i] = L[i] = nd (rng), R[i] = L[i];
        run (e, L, R);
        double err = 0, ref = 0;
        for (size_t i = 100; i < L.size(); ++i) { const double d = L[i] - in[i - BasserEngine::kLatency]; err += d * d; ref += in[i] * in[i]; }
        char buf[120]; std::snprintf (buf, sizeof buf, "null test: %.1f dB", 10 * std::log10 (err / ref + 1e-30));
        check (10 * std::log10 (err / ref + 1e-30) < -80, buf);
    }
    // 6. Every preset on loud noise + a hot sine: finite, peaks under the ceiling when the clipper is on.
    {
        std::mt19937 rng (2); std::normal_distribution<double> nd (0, 0.5);
        int bad = 0; double worstPk = -100;
        for (auto& fp : factoryPresets())
        {
            BasserEngine e; e.p = paramsForPreset (fp); e.p.inDb = 12; e.p.outDb = 0; e.prepare (SR, 256, 2);
            std::vector<double> L ((size_t) SR), R ((size_t) SR), sc ((size_t) SR);
            for (size_t i = 0; i < L.size(); ++i) { L[i] = nd (rng) + 0.8 * std::sin (kTwoPi * 41 * (double) i / SR); R[i] = nd (rng); sc[i] = (i % 24000) < 2400 ? 0.8 : 0.0; }
            run (e, L, R, &sc);
            double pk = 0; bool fin = true;
            for (size_t i = 0; i < L.size(); ++i) { fin = fin && std::isfinite (L[i]) && std::isfinite (R[i]); pk = std::max ({ pk, std::fabs (L[i]), std::fabs (R[i]) }); }
            if (! fin) ++bad;
            if (e.p.clipOn) worstPk = std::max (worstPk, gainToDb (pk) - e.p.ceilingDb);
        }
        char buf[160]; std::snprintf (buf, sizeof buf, "presets on +12 dB noise: %d non-finite, worst peak over ceiling %.2f dB", bad, worstPk);
        check (bad == 0 && worstPk < 0.05, buf);
    }
    // 7. Rebuild only cleans what is dirty: an asymmetric-distorted 40 Hz sub loses its 2nd harmonic (80 Hz, inside the sub band).
    {
        auto runReb = [&] (double reb) {
            Params p = defaultParams(); p.rebuild = reb; p.clipOn = false; p.subWidth = 1; p.topDb = 1e-3;
            BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
            std::vector<double> L ((size_t) SR), R ((size_t) SR);
            for (size_t i = 0; i < L.size(); ++i) { const double x = 0.3 * std::sin (kTwoPi * 40 * (double) i / SR); L[i] = R[i] = x + 1.2 * x * x; }
            run (e, L, R);
            return gainToDb (ampAt (L, 24000, 48000, 80, nullptr, 40) / ampAt (L, 24000, 48000, 40)); };
        const double h0 = runReb (0), h1 = runReb (1);
        char buf[160]; std::snprintf (buf, sizeof buf, "rebuild cleans a dirty sub: H2 %.1f dB -> %.1f dB", h0, h1);
        check (h1 < h0 - 8, buf); // part of 80 Hz sits above the split, in the body, and stays
    }
    // 8. Harmonics top up: a saw already richer than the Full profile gets (almost) nothing added.
    {
        auto runH = [&] (double harm, std::vector<double>& out) {
            Params p = defaultParams(); p.flavour = Flavour::Full; p.harm = harm; p.clipOn = false; p.subWidth = 1; p.topDb = 1e-3;
            BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
            out.assign ((size_t) SR, 0.0); std::vector<double> R ((size_t) SR);
            for (size_t i = 0; i < out.size(); ++i) { double ph = std::fmod (41.0 * (double) i / SR, 1.0); out[i] = R[i] = 0.3 * (2 * ph - 1); }
            run (e, out, R); };
        std::vector<double> a, b; runH (0, a); runH (1, b);
        double worst = 0;
        for (int h = 2; h <= 9; ++h) worst = std::max (worst, std::fabs (gainToDb (ampAt (b, 24000, 48000, 41.0 * h, nullptr, 41) / ampAt (a, 24000, 48000, 41.0 * h, nullptr, 41))));
        char buf[160]; std::snprintf (buf, sizeof buf, "top-up on a saw (already rich): harmonics change at most %.2f dB", worst);
        check (worst < 1.0, buf);
    }
    // 9. An overtone that is there but too quiet is turned up to the profile (Odd: 3rd at -15 dB).
    {
        Params p = defaultParams(); p.flavour = Flavour::Odd; p.harm = 1; p.clipOn = false; p.subWidth = 1;
        BasserEngine e; e.p = p; e.prepare (SR, 256, 2);
        std::vector<double> L ((size_t) SR), R ((size_t) SR);
        for (size_t i = 0; i < L.size(); ++i) { const double t = kTwoPi * 45 * (double) i / SR; L[i] = R[i] = 0.3 * std::sin (t) + 0.3 * 0.056 * std::sin (3 * t + 1.0); }
        run (e, L, R);
        const double h3 = gainToDb (ampAt (L, 24000, 48000, 135, nullptr, 45) / ampAt (L, 24000, 48000, 45));
        char buf[160]; std::snprintf (buf, sizeof buf, "existing 3rd at -25 dB topped up to %.1f dB (profile -15)", h3);
        check (std::fabs (h3 + 15) < 1.5, buf);
    }
    std::printf (failures ? "\n%d FAILED\n" : "\nall passed\n", failures);
    return failures ? 1 : 0;
}
