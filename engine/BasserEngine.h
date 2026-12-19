// Basser engine: a bass chain in a fixed order. No JUCE dependency; real-time safe after prepare().
//
//   in -> [4x oversample] -> 3-band split (sub | mid | top, Linkwitz-Riley 4th order)
//     sub : pitch tracker -> Rebuild (phase-locked clean sine) -> Steady -> + Harmonics (additive, from the tracked
//           phase) -> Gate -> Duck -> level -> width (side only)
//     mid : drive (6 curves, auto gain) -> Squash (OTT-style up + down) -> level -> width
//     top : Top tone (tame <-> excite) -> Squash -> level
//   sum -> Glue -> Clip (CLPN's peak curve) -> [downsample] -> ceiling safety -> mix with aligned dry -> out
//
// Harmonic profiles were measured from the user's reference tracks (Dec 2026, full mixes, so approximate):
//   Light = B E N N "Mazu Pilgrimage", Odd = Dirty K remix of LJC "By Your Side", Even = Intersecta "I Told Ya",
//   Full = Noah B "Exit 41". Clean = Imaabs "Sonic Assamblage" (harmonics below -27 dB).
#pragma once
#include "Oversampler.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

#ifndef M_SQRT1_2
#define M_SQRT1_2 0.70710678118654752440
#endif

namespace bsr {

constexpr double kTwoPi = 2.0 * M_PI;
inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }
inline double gainToDb (double g) { return 20.0 * std::log10 (std::max (g, 1e-12)); }
inline double fastDbToGain (double db) { return std::exp (db * 0.11512925464970229); }
inline double fastPowDb (double e) { return 4.3429448190325175 * std::log (e); } // 10*log10(e)

enum class Flavour { Clean = 0, Light, Odd, Even, Full, Count };
enum class DriveType { Off = 0, Warm, Tube, Clip, Fold, Fuzz, Rectify, Count };
enum class DuckTarget { Sub = 0, SubMid, All, Count };

struct Params
{
    double inDb = 0, outDb = 0, mix = 1;
    bool bypass = false;
    double xSub = 110, xTop = 3000;
    // sub
    double subDb = 0, subWidth = 0, rebuild = 0;
    Flavour flavour = Flavour::Clean;
    double harm = 1.0;          // 0..2, 1 = the measured profile
    double steady = 0, gate = 0; // 0..1
    double duckDb = 0, duckRelMs = 120;
    DuckTarget duckTarget = DuckTarget::Sub;
    // mid
    double midDb = 0;
    DriveType driveType = DriveType::Off;
    double driveDb = 0, driveTone = 0, driveMix = 1, squash = 0, midWidth = 1;
    // top
    double topDb = 0, topTone = 0;
    // bus
    double glue = 0;
    bool clipOn = true;
    double clipDb = 0, ceilingDb = -0.3, knee = 0.1;
};

// Profiles: harmonic 2..9 level in dB relative to the fundamental (-200 = none).
struct Profile { std::array<double, 8> db; std::array<int, 8> phase; }; // phase: 0 = +sin, 1 = -sin, 2 = +cos, 3 = -cos
inline const Profile& profile (Flavour f)
{
    static const Profile P[] = {
        { { -200, -200, -200, -200, -200, -200, -200, -200 }, { 0, 0, 0, 0, 0, 0, 0, 0 } },
        { { -20, -17, -31, -32, -35, -39, -42, -45 }, { 3, 0, 3, 0, 3, 0, 3, 0 } },             // Light (B E N N)
        { { -44, -15, -37, -16, -40, -30, -42, -32 }, { 3, 0, 3, 0, 3, 0, 3, 0 } },             // Odd (Dirty K): square-like
        { { -13, -22, -26, -26, -26, -29, -29, -32 }, { 3, 0, 3, 0, 3, 0, 3, 0 } },             // Even (Intersecta): tube-like
        { { -12, -14, -19, -22, -22, -24, -26, -28 }, { 1, 0, 1, 0, 1, 0, 1, 0 } },             // Full (Noah B): saw-like
    };
    return P[std::clamp ((int) f, 0, (int) Flavour::Count - 1)];
}

struct Smooth
{
    double v = 0, a = 0;
    void setTime (double samples) { a = std::exp (-1.0 / std::max (1.0, samples)); }
    void snap (double x) { v = x; }
    inline double next (double t) { v = t + a * (v - t); return v; }
};

inline double coefFor (double ms, double fs) { return std::exp (-1.0 / std::max (1.0, ms * 0.001 * fs)); }

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    inline double process (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void lowpass (double f, double q, double fs)
    {
        const double w = kTwoPi * std::min (f, 0.49 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q), n = 1 + al;
        b0 = (1 - c) / 2 / n; b1 = (1 - c) / n; b2 = b0; a1 = -2 * c / n; a2 = (1 - al) / n;
    }
    void highpass (double f, double q, double fs)
    {
        const double w = kTwoPi * std::min (f, 0.49 * fs) / fs, c = std::cos (w), al = std::sin (w) / (2 * q), n = 1 + al;
        b0 = (1 + c) / 2 / n; b1 = -(1 + c) / n; b2 = b0; a1 = -2 * c / n; a2 = (1 - al) / n;
    }
    void lowShelf (double f, double db, double fs) { shelf (f, db, fs, true); }
    void highShelf (double f, double db, double fs) { shelf (f, db, fs, false); }
    void shelf (double f, double db, double fs, bool low)
    {
        const double A = std::pow (10.0, db / 40.0), w = kTwoPi * std::min (f, 0.49 * fs) / fs, c = std::cos (w), s = std::sin (w);
        const double al = s / 2 * std::sqrt (2.0), sa = 2 * std::sqrt (A) * al;
        double B0, B1, B2, A0, A1, A2;
        if (low) { B0 = A * ((A + 1) - (A - 1) * c + sa); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - sa);
                   A0 = (A + 1) + (A - 1) * c + sa; A1 = -2 * ((A - 1) + (A + 1) * c); A2 = (A + 1) + (A - 1) * c - sa; }
        else     { B0 = A * ((A + 1) + (A - 1) * c + sa); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - sa);
                   A0 = (A + 1) - (A - 1) * c + sa; A1 = 2 * ((A - 1) - (A + 1) * c); A2 = (A + 1) - (A - 1) * c - sa; }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    std::complex<double> response (double f, double fs) const
    {
        const std::complex<double> z1c = std::polar (1.0, -kTwoPi * f / fs), z2c = z1c * z1c;
        return (b0 + b1 * z1c + b2 * z2c) / (1.0 + a1 * z1c + a2 * z2c);
    }
};

// Linkwitz-Riley 4th order: two Butterworth sections.
struct LR4
{
    Biquad lp1, lp2, hp1, hp2;
    void set (double f, double fs) { lp1.lowpass (f, M_SQRT1_2, fs); lp2 = lp1; hp1.highpass (f, M_SQRT1_2, fs); hp2 = hp1; keepState(); }
    void keepState() {} // coefficients only; states are kept so a moving crossover does not click
    void reset() { lp1.reset(); lp2.reset(); hp1.reset(); hp2.reset(); }
    inline void split (double x, double& lo, double& hi) { lo = lp2.process (lp1.process (x)); hi = hp2.process (hp1.process (x)); }
};

// Pitch tracker for the sub: zero crossings of a narrowed copy, phase-locked oscillator, analytic amplitude.
struct SubTracker
{
    Biquad hp, lp1, lp2;
    double fs = 192000, prev = 0, pk = 0, pkRel = 0;
    bool armed = false;
    double sinceCross = 1e9, period = 0, freq = 50, conf = 0, confTarget = 0, confA = 0;
    double theta = 0, corrRate = 0; int corrLeft = 0;
    double amp = 0, ampA = 0, yPrev = 0;
    double lagPhase = 0, magInv = 1;

    void prepare (double f)
    {
        fs = f;
        hp.highpass (18.0, M_SQRT1_2, fs);
        lp1.lowpass (100.0, M_SQRT1_2, fs); lp2 = lp1;
        pkRel = coefFor (60, fs); confA = coefFor (25, fs); ampA = coefFor (2, fs);
        reset();
    }
    void reset()
    {
        hp.reset(); lp1.reset(); lp2.reset();
        prev = pk = 0; armed = false; sinceCross = 1e9; period = 0; freq = 50; conf = confTarget = 0;
        theta = 0; corrRate = 0; corrLeft = 0; amp = 0; yPrev = 0; updateResponse();
    }
    void updateResponse()
    {
        const auto h = hp.response (freq, fs) * lp1.response (freq, fs) * lp2.response (freq, fs);
        lagPhase = -std::arg (h);
        magInv = 1.0 / std::max (std::abs (h), 0.05);
    }

    // x: mono sub band (oversampled). Returns nothing; read theta / amp / conf.
    inline void process (double x)
    {
        const double y = lp2.process (lp1.process (hp.process (x)));
        pk = std::max (std::fabs (y), pk * pkRel);
        sinceCross += 1.0;
        const double thr = 0.15 * pk;
        if (y < -thr) armed = true;
        if (armed && prev < 0 && y >= 0 && pk > 1e-5)
        {
            armed = false;
            const double frac = -prev / (y - prev);          // crossing at (i-1) + frac
            const double since = 1.0 - frac;
            const double T = sinceCross - since;               // samples since the previous crossing
            sinceCross = since;
            if (T > fs / 170.0 && T < fs / 17.0)
            {
                const double rel = period > 0 ? std::fabs (T - period) / period : 1.0;
                confTarget = rel < 0.12 ? 1.0 : (rel < 0.3 ? 0.4 : 0.0);
                period = (rel < 0.12) ? 0.5 * (period + T) : T;
                freq = fs / period;
                updateResponse();
                const double target = kTwoPi * freq * since / fs + lagPhase;
                double e = std::remainder (target - theta, kTwoPi);
                const int n = std::max (8, (int) (0.25 * period));
                corrRate = e / n; corrLeft = n;
            }
            else confTarget = 0;
        }
        if (sinceCross > fs / 15.0 || pk < 1e-5) confTarget = 0;
        prev = y;

        theta += kTwoPi * freq / fs;
        if (corrLeft > 0) { theta += corrRate; --corrLeft; }
        if (theta >= kTwoPi) theta -= kTwoPi;
        if (theta < 0) theta += kTwoPi;

        const double w = kTwoPi * freq;
        const double dy = (y - yPrev) * fs; yPrev = y;
        const double a = std::sqrt (y * y + (dy / w) * (dy / w)) * magInv;
        amp = a + ampA * (amp - a);
        conf = confTarget + confA * (conf - confTarget);
    }
};

// Feed-forward compressor gain computer (dB domain), RMS-ish detector.
struct Detector
{
    double env = 0, aA = 0, aR = 0;
    void set (double attMs, double relMs, double fs) { aA = coefFor (attMs, fs); aR = coefFor (relMs, fs); }
    void reset() { env = 0; }
    inline double process (double sq) { const double a = sq > env ? aA : aR; env = sq + a * (env - sq); return env; }
};

inline double shape (DriveType t, double u)
{
    switch (t)
    {
        case DriveType::Warm:    return std::tanh (u);
        case DriveType::Tube:    return std::tanh (u + 0.35) - 0.336376; // tanh(0.35): asymmetric, even harmonics
        case DriveType::Clip:    { const double a = std::fabs (u); const double k = 0.15;
                                   double h = a < 1 - k ? a : (a > 1 + k ? 1.0 : a - (a - (1 - k)) * (a - (1 - k)) / (4 * k));
                                   return u < 0 ? -h : h; }
        case DriveType::Fold:    return std::sin (1.3 * u) * (1.0 / (1.0 + 0.04 * u * u));
        case DriveType::Fuzz:    return u > 0 ? std::min (u, 0.9) / 0.9 : -0.55 * std::tanh (-2.2 * u);
        case DriveType::Rectify: return 0.55 * std::tanh (u) + 0.7 * std::fabs (std::tanh (1.2 * u));
        case DriveType::Off:
        case DriveType::Count:   break;
    }
    return u;
}

// CLPN's measured peak curve (Softube Clipper match) at unit ceiling, knee 0..1.
inline double peakCurve (double u, double knee)
{
    const double au = std::fabs (u), sg = u < 0 ? -1.0 : 1.0;
    const double k = std::min (0.25, knee);
    double hard = std::min (au, 1.0);
    if (k > 1e-6 && au > 1.0 - k && au < 1.0 + k) { const double d = au - (1.0 - k); hard = au - d * d / (4.0 * k); }
    const double w = knee <= 0.25 ? 0.2 * knee : std::min (0.95, 0.053 + (knee - 0.25) * 1.2);
    const double soft = au / std::sqrt (1.0 + au * au);
    return sg * ((1.0 - w) * hard + w * soft);
}

struct Stats
{
    // input analysis (for Listen)
    double inPeak = 0, inSq = 0, inSubSq = 0, inSubSideSq = 0, inMidSq = 0, inTopSq = 0;
    double trackHz = 0, trackConf = 0;
    int n = 0;
    // processing
    double grGlueDb = 0, grClipDb = 0, outPeak = 0, outSq = 0, duckDb = 0, purity = 0;
};

class BasserEngine
{
public:
    static constexpr int OS = 4;
    static constexpr int kLatency = 6; // samples at the base rate: the oversampling round trip

    void prepare (double sampleRate, int maxBlock, int channels)
    {
        (void) maxBlock;
        fs = sampleRate; fsOS = fs * OS; numCh = std::clamp (channels, 1, 2);
        tracker.prepare (fsOS);
        const double t = 0.02 * fs;
        for (Smooth* s : allSmooths()) s->setTime (t);
        compsSet();
        lastXSub = lastXTop = -1;
        setParams (p);
        reset();
    }

    void reset()
    {
        for (auto& c : ch) c.reset();
        tracker.reset();
        for (auto& d : demod) d = Demod{};
        subSteadyFast.reset(); subSteadySlow.reset(); gateDet.reset(); subRms.reset(); glueRms.reset(); gatePeak = 0; duckEnv = 0;
        for (auto& d : sqMid) d.reset();
        for (auto& d : sqTop) d.reset();
        topDet.reset(); glueDet.reset();
        safety[0] = safety[1] = 1;
        snapSmooths();
        idle = false;
    }

    void setParams (const Params& np)
    {
        p = np;
        if (std::fabs (p.xSub - lastXSub) > 1e-6 || std::fabs (p.xTop - lastXTop) > 1e-6)
        {
            const double xs = std::clamp (p.xSub, 40.0, 400.0), xt = std::clamp (p.xTop, std::max (500.0, xs * 2), 12000.0);
            for (auto& c : ch) { c.x1.set (xs, fsOS); c.x2.set (xt, fsOS); c.ap.set (xt, fsOS); }
            lastXSub = p.xSub; lastXTop = p.xTop;
        }
        driveComp = autoGainFor (p.driveType, p.driveDb);
        const double tone = std::clamp (p.driveTone, -1.0, 1.0) * 9.0; // dB tilt into the shaper, undone after
        for (auto& c : ch)
        {
            c.preLo.lowShelf (700, -tone, fsOS); c.preHi.highShelf (700, tone, fsOS);
            c.postLo.lowShelf (700, tone, fsOS); c.postHi.highShelf (700, -tone, fsOS);
            c.topLp.lowpass (std::max (5000.0, 16000.0 - 9000.0 * std::max (0.0, -p.topTone)), M_SQRT1_2, fsOS);
        }
    }

    bool isNeutral() const
    {
        // host parameters come back through 0..1 floats, so "100 %" can read 0.99999: compare with a tolerance
        auto zero = [] (double v) { return std::fabs (v) < 1e-3; };
        return zero (p.subDb) && p.subWidth > 0.999 && p.rebuild < 1e-3 && (p.flavour == Flavour::Clean || p.harm < 1e-3)
            && p.steady < 1e-3 && p.gate < 1e-3 && p.duckDb < 1e-3 && zero (p.midDb) && p.driveType == DriveType::Off
            && p.squash < 1e-3 && zero (p.midWidth - 1) && zero (p.topDb) && zero (p.topTone) && p.glue < 1e-3 && ! p.clipOn;
    }

    // In-place processing of non-interleaved channels. sc: optional sidechain (kick) channels, may be null.
    void process (double* const* io, const double* const* sc, int numSc, int n)
    {
        const bool neutral = isNeutral();
        const double tIn = dbToGain (p.inDb), tOut = p.bypass ? 1.0 : dbToGain (p.outDb), tMix = p.bypass ? 0.0 : p.mix;
        const double tActive = neutral ? 0.0 : 1.0;
        const double safetyRel = coefFor (10, fs);
        const Profile& prof = profile (p.flavour);
        std::array<double, 8> hg {};
        for (int k = 0; k < 8; ++k) hg[(size_t) k] = prof.db[(size_t) k] < -150 ? 0.0 : dbToGain (prof.db[(size_t) k]);
        const double duckRel = coefFor (std::max (5.0, p.duckRelMs), fsOS), duckAtt = coefFor (1.0, fsOS);
        const double ceil = dbToGain (p.ceilingDb);
        const double gateThrDb = -40.0 + 34.0 * std::clamp (p.gate, 0.0, 1.0);
        const double glueThrDb = -6.0 - 22.0 * std::clamp (p.glue, 0.0, 1.0), glueMakeup = dbToGain (4.0 * p.glue);
        const double topT = std::clamp (p.topTone, -1.0, 1.0);
        const DriveType dt = p.driveType;
        const bool stereo = numCh == 2;

        const double tSub = dbToGain (p.subDb), tMid = dbToGain (p.midDb), tTop = dbToGain (p.topDb);
        const double tDrive = p.driveType == DriveType::Off ? 0.0 : dbToGain (p.driveDb), tClip = p.clipOn ? dbToGain (p.clipDb) : 1.0;
        for (int i = 0; i < n; ++i)
        {
            const double gIn = sIn.next (tIn), gOut = sOut.next (tOut), mix = sMix.next (tMix), active = sActive.next (tActive);
            const double gSub = sSub.next (tSub), wSub = sSubW.next (p.subWidth), reb = sReb.next (p.rebuild);
            const double harm = sHarm.next (p.flavour == Flavour::Clean ? 0.0 : p.harm);
            const double steady = sSteady.next (p.steady), gate = sGate.next (p.gate > 0 ? 1.0 : 0.0);
            const double duckDepth = sDuck.next (p.duckDb);
            const double gMid = sMid.next (tMid), wMid = sMidW.next (p.midWidth);
            const double drive = sDrive.next (tDrive), dMix = sDMix.next (dt == DriveType::Off ? 0.0 : p.driveMix);
            const double comp = sComp.next (driveComp);
            const double squash = sSquash.next (p.squash), gTop = sTop.next (tTop);
            const double clipPre = sClip.next (tClip), clipAmt = sClipOn.next (p.clipOn ? 1.0 : 0.0);
            const double glueAmt = sGlue.next (p.glue);

            double in[2] = { io[0][i], stereo ? io[1][i] : io[0][i] };
            for (double& v : in) if (! (std::fabs (v) < 1e6)) v = 0;
            double scl = 0;
            if (sc != nullptr) for (int c = 0; c < numSc; ++c) if (sc[c] != nullptr) scl = std::max (scl, std::fabs (sc[c][i]));

            // input analysis (pre everything, after input gain)
            stats.inPeak = std::max (stats.inPeak, std::max (std::fabs (in[0]), std::fabs (in[1])) * gIn);
            stats.inSq += 0.5 * (in[0] * in[0] + in[1] * in[1]) * gIn * gIn;

            double dry[2];
            for (int c = 0; c < 2; ++c)
            {
                auto& C = ch[(size_t) c];
                C.delay[(size_t) C.dpos] = in[c];
                C.dpos = (C.dpos + 1) % (kLatency + 1);
                dry[c] = C.delay[(size_t) C.dpos];
            }

            double wet[2] = { dry[0] * gIn, dry[1] * gIn };
            if (active > 1e-6 || ! idle)
            {
                double up[2][OS];
                ch[0].os.up (in[0] * gIn, up[0]);
                ch[1].os.up (in[1] * gIn, up[1]);
                for (int k = 0; k < OS; ++k)
                {
                    double lo[2], mi[2], hi[2];
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& C = ch[(size_t) c];
                        double l, h, m, t, a1, a2;
                        C.x1.split (up[c][k], l, h);
                        C.x2.split (h, m, t);
                        C.ap.split (l, a1, a2); // keep the sub in phase with the upper bands
                        lo[c] = a1 + a2; mi[c] = m; hi[c] = t;
                    }
                    if (k == 0)
                    {
                        const double sm = 0.5 * (lo[0] + lo[1]), ss = 0.5 * (lo[0] - lo[1]);
                        stats.inSubSq += sm * sm + ss * ss; stats.inSubSideSq += ss * ss;
                        stats.inMidSq += 0.5 * (mi[0] * mi[0] + mi[1] * mi[1]);
                        stats.inTopSq += 0.5 * (hi[0] * hi[0] + hi[1] * hi[1]);
                    }

                    // ---------------- SUB (mid/side)
                    double sM = 0.5 * (lo[0] + lo[1]), sS = 0.5 * (lo[0] - lo[1]);
                    tracker.process (sM);
                    const double conf = tracker.conf;
                    // sin/cos of n*theta (n = 1..9) by recurrence
                    double sn[10], cn[10];
                    sn[0] = 0; cn[0] = 1; sn[1] = std::sin (tracker.theta); cn[1] = std::cos (tracker.theta);
                    for (int h = 2; h <= 9; ++h) { sn[h] = 2 * cn[1] * sn[h - 1] - sn[h - 2]; cn[h] = 2 * cn[1] * cn[h - 1] - cn[h - 2]; }

                    // Measure what the bass already has: each harmonic of the tracked note, in the band sum
                    // before processing (same phase as the output), demodulated at the base rate.
                    if (k == 0 && (harm > 1e-6 || reb > 1e-6))
                    {
                        const double xin = 0.5 * (lo[0] + lo[1] + mi[0] + mi[1] + hi[0] + hi[1]);
                        {   // smooth energy of the sub band (same smoothing), for purity
                            auto& d = demod[0]; const double e = sM * sM + sS * sS;
                            d.e1 += demodA * (e - d.e1); d.e2 += demodA * (d.e1 - d.e2); d.e3 += demodA * (d.e2 - d.e3); d.e4 += demodA * (d.e3 - d.e4);
                        }
                        for (int h = 1; h <= 9; ++h)
                        {
                            auto& d = demod[(size_t) h];
                            // four one-pole stages: the fundamental's ripple (at f, from 30 Hz up) is down > 50 dB
                            d.i1 += demodA * (xin * sn[h] - d.i1); d.i2 += demodA * (d.i1 - d.i2); d.i3 += demodA * (d.i2 - d.i3); d.i4 += demodA * (d.i3 - d.i4);
                            d.q1 += demodA * (xin * cn[h] - d.q1); d.q2 += demodA * (d.q1 - d.q2); d.q3 += demodA * (d.q2 - d.q3); d.q4 += demodA * (d.q3 - d.q4);
                        }
                    }
                    const double A1 = 2.0 * std::hypot (demod[1].i4, demod[1].q4);

                    // Rebuild only what is not already a clean sine: a sub that is already pure is left alone.
                    const double subRms2 = subRms.process (sM * sM + sS * sS);
                    // purity = share of the sub band's energy that is the fundamental (1 = a clean sine)
                    const double purity = std::clamp (0.5 * A1 * A1 / (demod[0].e4 + 1e-20), 0.0, 1.0);
                    // fully on once the dirt is above about -16 dB, off below about -23 dB
                    const double effReb = reb * conf * std::clamp ((0.995 - purity) / 0.02, 0.0, 1.0);
                    stats.purity = purity;
                    sM += effReb * (tracker.amp * sn[1] - sM);

                    // ripple-free level of the sub: the tracker's amplitude when it is locked, an RMS otherwise
                    const double lvl2 = conf * 0.5 * tracker.amp * tracker.amp + (1.0 - conf) * subRms2;
                    if (steady > 1e-6)
                    {
                        const double e2 = lvl2;
                        const double f = subSteadyFast.process (e2), s = subSteadySlow.process (e2);
                        double gdb = fastPowDb ((s + 1e-12) / (f + 1e-12)); // dB of slow/fast energy
                        gdb = std::clamp (gdb * steady * 0.9, -12.0, 3.0 * steady);
                        const double g = fastDbToGain (gdb);
                        sM *= g; sS *= g;
                    }
                    // Harmonics top up: add only the gap between what the bass has and the reference profile.
                    // An overtone that is already there is turned up in its own phase; a missing one is added
                    // in the profile's phase.
                    if (harm > 1e-6 && conf > 1e-3 && A1 > 1e-6)
                    {
                        double add = 0;
                        for (int h = 2; h <= 9; ++h)
                        {
                            const double g = hg[(size_t) (h - 2)] * harm;
                            if (g <= 0 || h * tracker.freq > 0.45 * fs) continue;
                            const auto& d = demod[(size_t) h];
                            const double An = 2.0 * std::hypot (d.i4, d.q4), re = An / A1;
                            const double deficit = g - re;
                            if (deficit <= 0) continue;
                            const double w = std::clamp ((re / g - 0.15) / 0.3, 0.0, 1.0);
                            const double own = 2.0 * (d.i4 * sn[h] + d.q4 * cn[h]);            // the existing overtone
                            const int ph = prof.phase[(size_t) (h - 2)];
                            const double prf = ph == 0 ? sn[h] : ph == 1 ? -sn[h] : ph == 2 ? cn[h] : -cn[h];
                            add += w * own * std::min (3.0, deficit / std::max (re, 1e-9)) + (1.0 - w) * deficit * A1 * prf;
                        }
                        sM += conf * add;
                    }
                    if (gate > 1e-6)
                    {
                        const double e = gateDet.process (lvl2);
                        gatePeak = std::max (e, gatePeak * gatePeakRel);
                        const double rel = fastPowDb ((e + 1e-20) / (gatePeak + 1e-20));
                        const double tg = rel < gateThrDb ? 0.0 : 1.0;
                        gateGain = tg + (tg < gateGain ? gateRelA : gateAttA) * (gateGain - tg);
                        const double g = 1.0 - gate * (1.0 - gateGain);
                        sM *= g; sS *= g;
                    }
                    double duckG = 1.0;
                    if (duckDepth > 1e-6)
                    {
                        duckEnv = scl + (scl > duckEnv ? duckAtt : duckRel) * (duckEnv - scl);
                        const double key = std::clamp (duckEnv / 0.25, 0.0, 1.0);
                        duckG = fastDbToGain (-duckDepth * key);
                        stats.duckDb = std::max (stats.duckDb, duckDepth * key);
                    }
                    sM *= gSub * duckG; sS *= gSub * wSub * duckG;
                    lo[0] = sM + sS; lo[1] = sM - sS;

                    // ---------------- MID
                    const double midDuck = p.duckTarget != DuckTarget::Sub ? duckG : 1.0;
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& C = ch[(size_t) c];
                        double x = mi[c];
                        if (dMix > 1e-6)
                        {
                            double u = C.preHi.process (C.preLo.process (x)) * drive;
                            double y = shape (dt, u);
                            y = C.dcb.process (y);
                            y = C.postHi.process (C.postLo.process (y)) * comp;
                            x += dMix * (y - x);
                        }
                        mi[c] = x;
                    }
                    // ---------------- TOP tone
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& C = ch[(size_t) c];
                        double x = hi[c];
                        if (topT > 0) x += topT * (0.4 * x - 1.5 * (std::tanh (4.0 * x) * 0.25 - x)); // lift + odd harmonics on peaks
                        else if (topT < 0) x += -topT * (C.topLp.process (x) - x);
                        hi[c] = x;
                    }
                    if (topT < 0)
                    {   // tame: fast compression of the top band (de-fizz)
                        const double e = topDet.process (std::max (hi[0] * hi[0], hi[1] * hi[1]));
                        const double lv = fastPowDb (e + 1e-20), thr = -34.0;
                        const double gr = lv > thr ? (lv - thr) * (1.0 - 1.0 / (1.0 + 4.0 * -topT)) : 0.0;
                        const double g = fastDbToGain (-gr);
                        hi[0] *= g; hi[1] *= g;
                    }
                    // ---------------- SQUASH (OTT-style, per band, linked)
                    if (squash > 1e-6)
                    {
                        squashBand (mi, sqMid[0], squash);
                        squashBand (hi, sqTop[0], squash);
                    }
                    // mid width + level
                    {
                        const double m = 0.5 * (mi[0] + mi[1]), s = 0.5 * (mi[0] - mi[1]) * wMid;
                        mi[0] = (m + s) * gMid * midDuck; mi[1] = (m - s) * gMid * midDuck;
                    }
                    const double allDuck = p.duckTarget == DuckTarget::All ? duckG : 1.0;
                    double y[2] = { (lo[0] + mi[0] + hi[0] * gTop) * allDuck, (lo[1] + mi[1] + hi[1] * gTop) * allDuck };

                    // ---------------- GLUE
                    if (glueAmt > 1e-6)
                    {
                        const double e = glueDet.process (glueRms.process (0.5 * (y[0] * y[0] + y[1] * y[1])));
                        const double lv = fastPowDb (e + 1e-20);
                        const double over = lv - glueThrDb, knee = 6.0;
                        double gr = 0;
                        if (over > knee * 0.5) gr = over * (1 - 1 / 3.0);
                        else if (over > -knee * 0.5) gr = (1 - 1 / 3.0) * (over + knee * 0.5) * (over + knee * 0.5) / (2 * knee);
                        stats.grGlueDb = std::max (stats.grGlueDb, gr * glueAmt);
                        const double g = fastDbToGain (-gr * std::min (1.0, glueAmt * 4.0)) * glueMakeup;
                        y[0] *= g; y[1] *= g;
                    }
                    // ---------------- CLIP
                    if (clipAmt > 1e-6)
                    {
                        for (double& v : y)
                        {
                            const double b = v * clipPre;
                            const double c = ceil * peakCurve (b / ceil, p.knee);
                            if (std::fabs (b) > 1e-9 && std::fabs (c) < std::fabs (b))
                                stats.grClipDb = std::max (stats.grClipDb, clipAmt * gainToDb (std::fabs (b) / std::fabs (c)));
                            v += clipAmt * (c - v);
                        }
                    }
                    up[0][k] = y[0]; up[1][k] = y[1];
                }
                double w[2] = { ch[0].os.down (up[0]), ch[1].os.down (up[1]) };
                for (int c = 0; c < 2; ++c)
                {
                    if (p.clipOn)
                    {
                        const double need = std::fabs (w[c]) > ceil ? ceil / std::fabs (w[c]) : 1.0;
                        safety[c] = std::min (need, 1.0 - (1.0 - safety[c]) * safetyRel);
                        w[c] *= 1.0 - clipAmt * (1.0 - safety[c]);
                    }
                    else safety[c] = 1.0 - (1.0 - safety[c]) * safetyRel;
                    wet[c] = dry[c] * gIn + active * (w[c] - dry[c] * gIn);
                }
                idle = neutral && active < 1e-6;
                if (idle) { for (auto& C : ch) C.resetDsp(); tracker.reset(); for (auto& d : demod) d = Demod{}; }
            }
            stats.trackHz = tracker.freq; stats.trackConf = tracker.conf;
            for (int c = 0; c < numCh; ++c)
            {
                double out = (dry[c] + mix * (wet[c] - dry[c])) * gOut;
                if (! std::isfinite (out)) { out = 0; reset(); }
                io[c][i] = out;
                stats.outPeak = std::max (stats.outPeak, std::fabs (out));
                stats.outSq += out * out / numCh;
            }
            ++stats.n;
        }
    }

    void clearStats() { stats = Stats{}; }
    Params p;
    Stats stats;

    // Output level of a drive curve at a reference input, used to keep the drive knob level-neutral.
    static double autoGainFor (DriveType t, double driveDb)
    {
        if (t == DriveType::Off) return 1.0;
        const double d = dbToGain (driveDb);
        double si = 0, so = 0, mean = 0;
        const int N = 256;
        for (int i = 0; i < N; ++i) mean += shape (t, 0.3 * d * std::sin (kTwoPi * i / N));
        mean /= N;
        for (int i = 0; i < N; ++i)
        {
            const double x = 0.3 * std::sin (kTwoPi * i / N);
            const double yv = shape (t, x * d) - mean;
            si += x * x; so += yv * yv;
        }
        return std::sqrt (si / std::max (so, 1e-12));
    }

private:
    struct Chan
    {
        Oversampler4x os;
        LR4 x1, x2, ap;
        Biquad preLo, preHi, postLo, postHi, topLp;
        struct Dcb { double x1 = 0, y1 = 0, r = 0.9997; inline double process (double x) { const double y = x - x1 + r * y1; x1 = x; y1 = y; return y; } void reset() { x1 = y1 = 0; } } dcb;
        std::array<double, kLatency + 1> delay {};
        int dpos = 0;
        void resetDsp() { os.reset(); x1.reset(); x2.reset(); ap.reset(); preLo.reset(); preHi.reset(); postLo.reset(); postHi.reset(); topLp.reset(); dcb.reset(); }
        void reset() { resetDsp(); delay.fill (0); dpos = 0; }
    };

    // OTT-style: downward above, upward below, amount blends the gain in dB. Linked stereo detector.
    void squashBand (double* x, Detector& d, double amount)
    {
        const double e = d.process (std::max (x[0] * x[0], x[1] * x[1]));
        const double lv = fastPowDb (e + 1e-20);
        double g = 0;
        const double tDown = -26.0, tUp = -42.0;
        if (lv > tDown) g -= (lv - tDown) * (1.0 - 1.0 / 12.0);
        else if (lv < tUp && lv > -80) g += std::min (18.0, (tUp - lv) * (1.0 - 1.0 / 3.5));
        g = (g + 8.0) * amount; // + makeup, as OTT does
        const double gl = fastDbToGain (g);
        x[0] *= gl; x[1] *= gl;
    }

    void compsSet()
    {
        subSteadyFast.set (12, 40, fsOS); subSteadySlow.set (250, 400, fsOS); subRms.set (25, 25, fsOS); glueRms.set (20, 20, fsOS);
        demodA = 1.0 - coefFor (25, fs); // four 25 ms stages, updated once per base-rate sample
        gateDet.set (1, 20, fsOS); gatePeakRel = coefFor (600, fsOS);
        gateAttA = coefFor (1, fsOS); gateRelA = coefFor (25, fsOS);
        for (auto& d : sqMid) d.set (3, 110, fsOS);
        for (auto& d : sqTop) d.set (2, 90, fsOS);
        topDet.set (1, 40, fsOS); glueDet.set (10, 120, fsOS);
        for (auto& c : ch) c.dcb.r = std::exp (-kTwoPi * 8.0 / fsOS);
    }

    std::vector<Smooth*> allSmooths() { return { &sIn, &sOut, &sMix, &sActive, &sSub, &sSubW, &sReb, &sHarm, &sSteady, &sGate, &sDuck, &sMid, &sMidW, &sDrive, &sDMix, &sComp, &sSquash, &sTop, &sClip, &sClipOn, &sGlue }; }
    void snapSmooths()
    {
        sIn.snap (dbToGain (p.inDb)); sOut.snap (p.bypass ? 1.0 : dbToGain (p.outDb)); sMix.snap (p.bypass ? 0.0 : p.mix);
        sActive.snap (isNeutral() ? 0.0 : 1.0); sSub.snap (dbToGain (p.subDb)); sSubW.snap (p.subWidth); sReb.snap (p.rebuild);
        sHarm.snap (p.flavour == Flavour::Clean ? 0.0 : p.harm); sSteady.snap (p.steady); sGate.snap (p.gate > 0 ? 1.0 : 0.0);
        sDuck.snap (p.duckDb); sMid.snap (dbToGain (p.midDb)); sMidW.snap (p.midWidth);
        sDrive.snap (p.driveType == DriveType::Off ? 0.0 : dbToGain (p.driveDb)); sDMix.snap (p.driveType == DriveType::Off ? 0.0 : p.driveMix);
        sComp.snap (driveComp); sSquash.snap (p.squash); sTop.snap (dbToGain (p.topDb));
        sClip.snap (p.clipOn ? dbToGain (p.clipDb) : 1.0); sClipOn.snap (p.clipOn ? 1.0 : 0.0); sGlue.snap (p.glue);
    }

    double fs = 48000, fsOS = 192000;
    int numCh = 2;
    std::array<Chan, 2> ch;
    SubTracker tracker;
    struct Demod { double i1 = 0, i2 = 0, i3 = 0, i4 = 0, q1 = 0, q2 = 0, q3 = 0, q4 = 0, e1 = 0, e2 = 0, e3 = 0, e4 = 0; };
    std::array<Demod, 10> demod {};
    double demodA = 0.05;
    Detector subSteadyFast, subSteadySlow, gateDet, topDet, glueDet, subRms, glueRms;
    std::array<Detector, 1> sqMid, sqTop;
    double gatePeak = 0, gatePeakRel = 0, gateGain = 1, gateAttA = 0, gateRelA = 0, duckEnv = 0;
    double safety[2] = { 1, 1 };
    double driveComp = 1, lastXSub = -1, lastXTop = -1;
    bool idle = false;
    Smooth sIn, sOut, sMix, sActive, sSub, sSubW, sReb, sHarm, sSteady, sGate, sDuck, sMid, sMidW, sDrive, sDMix, sComp, sSquash, sTop, sClip, sClipOn, sGlue;
};

} // namespace bsr
