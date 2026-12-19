// Listen: measures a captured stretch of the incoming bass, compares it with a reference profile and
// works out settings that move it there. Fix is checked by rendering the capture through the real engine
// (formulas alone miss by several dB), then correcting. No JUCE dependency.
#pragma once
#include "ParamTable.h"
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace bsr {

struct Analysis
{
    bool valid = false;
    double peakDb = -200, rmsDb = -200;     // whole band, active parts
    double subDb = -200;                    // sub (below 120 Hz) RMS, active parts
    double subSideDb = -200;                // side vs mid below 120 Hz
    double dipsDb = 0;                      // sub level swing (90th - 20th percentile of 20 ms frames)
    double bodyVsSubDb = 0, topVsSubDb = 0; // 120-500 Hz and 3-10 kHz against the sub
    double voiced = 0, medianHz = 0;        // share of active time the sub pitch is locked, and its median
};

// Profiles measured from the user's reference tracks (Dec 2026; full mixes, bass sections).
struct Target
{
    const char* name;
    Flavour flavour;
    double width, rebuild, dips, bodyVsSub, topVsSub;
    bool gappy; // the sub cuts out between hits
};

inline const std::vector<Target>& targets()
{
    static const std::vector<Target> t = {
        { "General",                      Flavour::Light, 0.00, 0.70,  5.0, -10.0, -18.0, false },
        { "Imaabs - Sonic Assamblage",    Flavour::Clean, 0.00, 1.00,  1.7, -19.0, -31.7, false },
        { "B E N N - Mazu Pilgrimage",    Flavour::Light, 0.00, 0.85,  4.3, -11.1, -17.1, false },
        { "Dirty K - By Your Side",       Flavour::Odd,   0.00, 0.75,  6.9,  -9.8, -17.1, false },
        { "Intersecta - I Told Ya",       Flavour::Even,  0.00, 0.65, 26.6, -12.7, -19.6, true  },
        { "Noah B - Exit 41",             Flavour::Full,  0.25, 0.40,  8.2,  -4.2, -18.4, false },
    };
    return t;
}

namespace listen_detail {
struct Bands
{
    LR4 sub, body1, body2, top1, top2; Biquad dc;
    double fs = 48000;
    void prepare (double f) { fs = f; sub.set (120, fs); body1.set (120, fs); body2.set (500, fs); top1.set (3000, fs); top2.set (10000, fs); dc.highpass (18, M_SQRT1_2, fs); }
};
inline double pct (std::vector<double> v, double p)
{
    if (v.empty()) return 0;
    std::sort (v.begin(), v.end());
    return v[(size_t) std::clamp ((int) std::lround (p * (double) (v.size() - 1)), 0, (int) v.size() - 1)];
}
}

inline Analysis analyse (const std::vector<float>& L, const std::vector<float>& R, double fs)
{
    using namespace listen_detail;
    Analysis a;
    const size_t n = std::min (L.size(), R.size());
    if (n < (size_t) (fs * 0.5)) return a;
    Bands bm, bs; bm.prepare (fs); bs.prepare (fs);
    SubTracker tr; tr.prepare (fs);
    const size_t F = (size_t) (fs * 0.02);
    struct Frame { double all = 0, sub = 0, side = 0, body = 0, top = 0, pk = 0; double hz = 0; bool locked = false; };
    std::vector<Frame> fr ((n + F - 1) / F);
    for (size_t i = 0; i < n; ++i)
    {
        const double m = 0.5 * ((double) L[i] + (double) R[i]), s = 0.5 * ((double) L[i] - (double) R[i]);
        double lo, hi, b, t, x, y, sl, sh;
        bm.sub.split (bm.dc.process (m), lo, hi);
        bm.body1.split (m, x, hi); bm.body2.split (hi, b, y);
        bm.top1.split (m, x, hi); bm.top2.split (hi, t, y);
        bs.sub.split (bs.dc.process (s), sl, sh);
        tr.process (lo);
        auto& f = fr[i / F];
        f.all += 0.5 * ((double) L[i] * L[i] + (double) R[i] * R[i]);
        f.sub += lo * lo + sl * sl; f.side += sl * sl; f.body += b * b; f.top += t * t;
        f.pk = std::max (f.pk, (double) std::max (std::fabs (L[i]), std::fabs (R[i])));
        if (i % F == F - 1) { f.locked = tr.conf > 0.8; f.hz = tr.freq; }
    }
    double mx = 0; for (auto& f : fr) mx = std::max (mx, f.all);
    if (mx < 1e-12 * (double) F) return a;
    double all = 0, sub = 0, side = 0, body = 0, top = 0, pk = 0; size_t act = 0, locked = 0;
    std::vector<double> subLv, hz;
    for (auto& f : fr)
        if (f.all > mx * 1e-3) // within 30 dB of the loudest frame
        {
            all += f.all; sub += f.sub; side += f.side; body += f.body; top += f.top; pk = std::max (pk, f.pk); ++act;
            subLv.push_back (10 * std::log10 (f.sub / (double) F + 1e-20));
            if (f.locked) { ++locked; hz.push_back (f.hz); }
        }
    const double cnt = (double) (act * F);
    a.valid = true;
    a.peakDb = gainToDb (pk);
    a.rmsDb = 10 * std::log10 (all / cnt + 1e-20);
    a.subDb = 10 * std::log10 (sub / cnt + 1e-20);
    a.subSideDb = 10 * std::log10 ((side + 1e-20) / (sub - side + 1e-20));
    // swing of the sub while it plays (frames within 30 dB of the loudest sub frame)
    const double sm = subLv.empty() ? 0 : *std::max_element (subLv.begin(), subLv.end());
    std::vector<double> playing; for (double v : subLv) if (v > sm - 30) playing.push_back (v);
    a.dipsDb = pct (playing, 0.9) - pct (playing, 0.2);
    a.bodyVsSubDb = 10 * std::log10 ((body + 1e-20) / (sub + 1e-20));
    a.topVsSubDb = 10 * std::log10 ((top + 1e-20) / (sub + 1e-20));
    a.voiced = (double) locked / (double) std::max<size_t> (act, 1);
    a.medianHz = pct (hz, 0.5);
    return a;
}

inline std::string noteName (double hz)
{
    if (hz <= 0) return "-";
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int m = (int) std::lround (69 + 12 * std::log2 (hz / 440.0));
    return std::string (names[((m % 12) + 12) % 12]) + std::to_string (m / 12 - 1 + 1); // FL Studio octave naming (middle C = C5)
}

struct Tip { bool ok; std::string text; };

inline std::vector<Tip> tipsFor (const Analysis& a, const Target& t)
{
    std::vector<Tip> out;
    if (! a.valid) { out.push_back ({ false, "Nothing to listen to yet: play the bass for a few seconds." }); return out; }
    char b[300];
    if (a.peakDb > -1) std::snprintf (b, sizeof b, "Input peaks at %.1f dB: hot. Fix turns Input down so the chain has room.", a.peakDb), out.push_back ({ false, b });
    else if (a.peakDb < -20) std::snprintf (b, sizeof b, "Input peaks at %.1f dB: quiet. Fix turns Input up so Squash and Glue react.", a.peakDb), out.push_back ({ false, b });
    else std::snprintf (b, sizeof b, "Input level is fine (peaks %.1f dB).", a.peakDb), out.push_back ({ true, b });

    if (a.voiced > 0.5) std::snprintf (b, sizeof b, "Sub pitch locks %.0f%% of the time (mostly %s, %.0f Hz): Rebuild will work well.", 100 * a.voiced, noteName (a.medianHz).c_str(), a.medianHz), out.push_back ({ true, b });
    else std::snprintf (b, sizeof b, "Sub pitch only locks %.0f%% of the time: Rebuild falls back to your own sub where it can't follow (fast slides, noise, chords).", 100 * a.voiced), out.push_back ({ false, b });

    const double wantSide = t.width > 0 ? -12.0 : -20.0;
    if (a.subSideDb > wantSide + 2) std::snprintf (b, sizeof b, "Sub is %s (side %.0f dB). %s keeps it %s. Fix sets Sub Width.", a.subSideDb > -10 ? "wide" : "partly stereo", a.subSideDb, t.name, t.width > 0 ? "slightly wide" : "mono"), out.push_back ({ false, b });
    else std::snprintf (b, sizeof b, "Sub width is fine (side %.0f dB).", a.subSideDb), out.push_back ({ true, b });

    if (! t.gappy && a.dipsDb > t.dips + 3) std::snprintf (b, sizeof b, "Sub level swings %.0f dB; %s swings %.0f. Fix adds Steady.", a.dipsDb, t.name, t.dips), out.push_back ({ false, b });
    else if (t.gappy && a.dipsDb < t.dips - 8) std::snprintf (b, sizeof b, "Sub rings between hits (swing %.0f dB); %s cuts out (%.0f dB). Fix adds Sub Gate.", a.dipsDb, t.name, t.dips), out.push_back ({ false, b });
    else std::snprintf (b, sizeof b, "Sub movement is close to %s (%.0f dB).", t.name, a.dipsDb), out.push_back ({ true, b });

    const double db = a.bodyVsSubDb - t.bodyVsSub;
    if (std::fabs (db) > 3) std::snprintf (b, sizeof b, "Body (120-500 Hz) is %.0f dB %s than %s against the sub. Fix sets Body.", std::fabs (db), db > 0 ? "louder" : "quieter", t.name), out.push_back ({ false, b });
    else std::snprintf (b, sizeof b, "Body-to-sub balance is close to %s.", t.name), out.push_back ({ true, b });

    const double dt = a.topVsSubDb - t.topVsSub;
    if (std::fabs (dt) > 4) std::snprintf (b, sizeof b, "Top (3-10 kHz) is %.0f dB %s than %s. Fix sets Top.", std::fabs (dt), dt > 0 ? "brighter" : "darker", t.name), out.push_back ({ false, b });
    else std::snprintf (b, sizeof b, "Top end is close to %s.", t.name), out.push_back ({ true, b });
    if (dt < -10) out.push_back ({ false, "There is very little top end to work with: Drive (Fold, Fuzz or Clip) creates some; Top and Fizz can only shape what is there." });

    if (a.bodyVsSubDb < -14 && t.flavour == Flavour::Clean)
        out.push_back ({ false, "Almost nothing above the sub: on phones and laptops this bass will vanish. If that matters, try Harmonics Light or Odd." });
    return out;
}

struct FixResult { Params p; Analysis before, after; std::string summary; };

// Renders the capture through the engine with p and analyses the output.
inline Analysis renderAndAnalyse (const Params& p, const std::vector<float>& L, const std::vector<float>& R, double fs)
{
    auto e = std::make_unique<BasserEngine>(); // big object: keep it off the stack
    e->p = p; e->prepare (fs, 512, 2);
    const size_t n = std::min (L.size(), R.size()), pad = BasserEngine::kLatency;
    std::vector<double> l (n + pad, 0.0), r (n + pad, 0.0);
    for (size_t i = 0; i < n; ++i) { l[i] = L[i]; r[i] = R[i]; }
    for (size_t i = 0; i < l.size(); i += 512)
    {
        const int k = (int) std::min<size_t> (512, l.size() - i);
        double* io[2] = { l.data() + i, r.data() + i };
        e->process (io, nullptr, 0, k);
    }
    std::vector<float> ol (n), orr (n);
    for (size_t i = 0; i < n; ++i) { ol[i] = (float) l[i + pad]; orr[i] = (float) r[i + pad]; }
    return analyse (ol, orr, fs);
}

// shouldStop lets a background thread give up early (plugin closing).
inline FixResult fix (const Params& current, const Target& t, const std::vector<float>& L, const std::vector<float>& R, double fs,
                      const std::function<bool()>& shouldStop = {})
{
    FixResult res; res.p = current;
    res.before = analyse (L, R, fs);
    if (! res.before.valid) { res.summary = "Nothing to fix: no audio was captured."; return res; }
    Params& p = res.p;
    const auto& a = res.before;
    if (a.peakDb > -3 || a.peakDb < -14) p.inDb = std::clamp (-6.0 - a.peakDb, -24.0, 24.0);
    p.subWidth = t.width;
    p.flavour = t.flavour; p.harm = 1.0;
    if (a.voiced > 0.4) p.rebuild = std::max (p.rebuild, t.rebuild);
    if (t.gappy) { if (a.dipsDb < t.dips - 8) p.gate = std::max (p.gate, 0.6); }
    else if (a.dipsDb > t.dips + 2) p.steady = std::clamp ((a.dipsDb - t.dips) / 8.0, std::max (0.3, p.steady), 0.9);
    p.subDb = 0; // balance is set on body and top, relative to the sub
    // balance: render, measure, correct (twice: compression and clipping make the response non-linear)
    for (int it = 0; it < 3; ++it)
    {
        if (shouldStop && shouldStop()) return res;
        const Analysis o = renderAndAnalyse (p, L, R, fs);
        if (! o.valid) break;
        const double dB = t.bodyVsSub - o.bodyVsSubDb, dT = t.topVsSub - o.topVsSubDb;
        if (std::fabs (dB) < 0.7 && std::fabs (dT) < 1.0) break;
        p.midDb = std::clamp (p.midDb + dB, -24.0, 12.0);
        p.topDb = std::clamp (p.topDb + dT, -24.0, 6.0); // can't boost a top end that isn't there
    }
    // level: same loudness as the input, so you judge the sound and not the volume (Clip Drive makes it loud)
    for (int it = 0; it < 2; ++it)
    {
        if (shouldStop && shouldStop()) return res;
        const Analysis o = renderAndAnalyse (p, L, R, fs);
        if (! o.valid) break;
        const double d = a.rmsDb - o.rmsDb;
        if (std::fabs (d) < 0.3) break;
        p.outDb = std::clamp (p.outDb + d, -24.0, 24.0);
    }
    res.after = renderAndAnalyse (p, L, R, fs);
    char b[400];
    std::snprintf (b, sizeof b, "Matched to %s: body %+.1f dB, top %+.1f dB against it; sub side %.0f dB; output at your input's loudness (%+.1f dB).",
                   t.name, res.after.bodyVsSubDb - t.bodyVsSub, res.after.topVsSubDb - t.topVsSub, res.after.subSideDb, res.after.rmsDb - a.rmsDb);
    res.summary = b;
    if (res.after.topVsSubDb < t.topVsSub - 6)
        res.summary += " This bass has much less top end than the reference: add Drive (Fold or Fuzz) if you want it brighter.";
    return res;
}

} // namespace bsr
