// Offline renderer (no JUCE):
//   render levels <wav...>                     -> output trim per preset so every preset plays at Default's loudness
//   render one "<Style>/<Preset>" in.wav out.wav -> one file through one preset (latency removed)
// Reads 16/24-bit PCM or 32-bit float WAV; writes 24-bit WAV.
#include "../engine/Presets.h"
#include "../engine/Listen.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

using namespace bsr;

struct Audio { std::vector<double> L, R; int sr = 48000; };

static bool readWav (const char* path, Audio& a)
{
    FILE* f = std::fopen (path, "rb");
    if (! f) return false;
    std::vector<uint8_t> d;
    uint8_t buf[65536]; size_t n;
    while ((n = std::fread (buf, 1, sizeof buf, f)) > 0) d.insert (d.end(), buf, buf + n);
    std::fclose (f);
    if (d.size() < 44 || std::memcmp (d.data(), "RIFF", 4) != 0) return false;
    size_t pos = 12; int ch = 2, bits = 16, fmt = 1;
    auto u16 = [&] (size_t o) { return (int) (d[o] | (d[o + 1] << 8)); };
    auto u32 = [&] (size_t o) { return (uint32_t) (d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | ((uint32_t) d[o + 3] << 24)); };
    while (pos + 8 <= d.size())
    {
        const uint32_t len = u32 (pos + 4);
        if (std::memcmp (&d[pos], "fmt ", 4) == 0) { fmt = u16 (pos + 8); ch = u16 (pos + 10); a.sr = (int) u32 (pos + 12); bits = u16 (pos + 22); if (fmt == 0xFFFE) fmt = u16 (pos + 32); }
        else if (std::memcmp (&d[pos], "data", 4) == 0)
        {
            const size_t bps = (size_t) bits / 8, frames = std::min<size_t> (len, d.size() - pos - 8) / (bps * (size_t) ch);
            a.L.resize (frames); a.R.resize (frames);
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < std::min (ch, 2); ++c)
                {
                    const uint8_t* s = &d[pos + 8 + (i * (size_t) ch + (size_t) c) * bps];
                    double v = 0;
                    if (fmt == 3 && bits == 32) { float x; std::memcpy (&x, s, 4); v = x; }
                    else if (bits == 24) { int32_t x = (s[0] << 8) | (s[1] << 16) | (s[2] << 24); v = x / 2147483648.0; }
                    else if (bits == 16) { int16_t x = (int16_t) (s[0] | (s[1] << 8)); v = x / 32768.0; }
                    (c == 0 ? a.L : a.R)[i] = v;
                    if (ch == 1) a.R[i] = v;
                }
            return true;
        }
        pos += 8 + len + (len & 1);
    }
    return false;
}

static void writeWav (const char* path, const Audio& a)
{
    FILE* f = std::fopen (path, "wb");
    if (! f) return;
    const uint32_t n = (uint32_t) a.L.size(), bytes = n * 6;
    auto w32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    auto w16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    w32 (16); w16 (1); w16 (2); w32 ((uint32_t) a.sr); w32 ((uint32_t) a.sr * 6); w16 (6); w16 (24);
    std::fwrite ("data", 1, 4, f); w32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
        for (double v : { a.L[i], a.R[i] })
        {
            const int32_t s = (int32_t) std::lrint (std::clamp (v, -1.0, 1.0) * 8388607.0);
            const uint8_t b[3] = { (uint8_t) (s & 255), (uint8_t) ((s >> 8) & 255), (uint8_t) ((s >> 16) & 255) };
            std::fwrite (b, 1, 3, f);
        }
    std::fclose (f);
}

static Audio process (BasserEngine& e, const Audio& in)
{
    Audio o = in;
    const int pad = BasserEngine::kLatency;
    o.L.resize (in.L.size() + (size_t) pad, 0.0); o.R.resize (in.R.size() + (size_t) pad, 0.0);
    for (size_t i = 0; i < o.L.size(); i += 256)
    {
        const int n = (int) std::min<size_t> (256, o.L.size() - i);
        double* io[2] = { o.L.data() + i, o.R.data() + i };
        e.process (io, nullptr, 0, n);
    }
    o.L.erase (o.L.begin(), o.L.begin() + pad); o.R.erase (o.R.begin(), o.R.begin() + pad);
    return o;
}

// RMS over the parts where the input is playing (input within 40 dB of its peak, 50 ms blocks).
static double activeRms (const Audio& in, const Audio& out)
{
    const size_t B = (size_t) (in.sr / 20);
    double pk = 0;
    std::vector<double> blk;
    for (size_t i = 0; i + B <= in.L.size(); i += B)
    {
        double s = 0; for (size_t j = i; j < i + B; ++j) s += in.L[j] * in.L[j] + in.R[j] * in.R[j];
        blk.push_back (s); pk = std::max (pk, s);
    }
    double so = 0; size_t cnt = 0;
    for (size_t b = 0; b < blk.size(); ++b)
        if (blk[b] > pk * 1e-4)
        {
            for (size_t j = b * B; j < (b + 1) * B; ++j) so += out.L[j] * out.L[j] + out.R[j] * out.R[j];
            cnt += B;
        }
    return std::sqrt (so / std::max<size_t> (cnt * 2, 1));
}

int main (int argc, char** argv)
{
    if (argc < 2) { std::printf ("usage: render levels <wav...> | render one <Style/Preset> in.wav out.wav\n"); return 1; }
    const std::string mode = argv[1];
    if (mode == "levels")
    {
        std::vector<Audio> ins;
        for (int i = 2; i < argc; ++i) { Audio a; if (readWav (argv[i], a)) ins.push_back (a); }
        std::vector<double> ref;
        for (auto& fp : factoryPresets())
        {
            Params p = paramsForPreset (fp); p.outDb = 0;
            BasserEngine e; e.p = p; e.prepare (ins.empty() ? 48000 : ins[0].sr, 256, 2); // one engine across files, like a host
            std::vector<double> lv;
            for (auto& a : ins) lv.push_back (gainToDb (activeRms (a, process (e, a))));
            if (ref.empty()) ref = lv;
            double d = 0; for (size_t i = 0; i < lv.size(); ++i) d += lv[i] - ref[i];
            d /= (double) std::max<size_t> (lv.size(), 1);
            double spread = 0; for (size_t i = 0; i < lv.size(); ++i) spread = std::max (spread, std::fabs (lv[i] - ref[i] - d));
            std::printf ("%-22s %-20s  %+6.2f dB vs Default  (per-bass spread %.1f dB)  trim %+.1f\n", fp.style, fp.name, d, spread, -d);
        }
        return 0;
    }
    if (mode == "change")
    {
        // change <wav...>: per preset, how far the output's bands move from the dry input (level-matched), in dB.
        // On finished basses a gentle chain should move little.
        std::vector<Audio> ins;
        for (int i = 2; i < argc; ++i) { Audio a; if (readWav (argv[i], a)) ins.push_back (a); }
        auto bands = [] (const Audio& a, double* out) {
            LR4 x1, x2, x3; Biquad dummy; x1.set (110, a.sr); x2.set (500, a.sr); x3.set (3000, a.sr);
            double e[4] = { 0, 0, 0, 0 };
            for (size_t i = 0; i < a.L.size(); ++i) { const double m = 0.5 * (a.L[i] + a.R[i]); double lo, hi, b, h2, t, h3;
                x1.split (m, lo, hi); x2.split (hi, b, h2); x3.split (h2, t, h3); e[0] += lo * lo; e[1] += b * b; e[2] += t * t; e[3] += h3 * h3; }
            const double tot = e[0] + e[1] + e[2] + e[3];
            for (int k = 0; k < 4; ++k) out[k] = 10 * std::log10 (e[k] / tot + 1e-20); };
        for (auto& fp : factoryPresets())
        {
            double worst[4] = { 0, 0, 0, 0 }, pur = 0; int np = 0;
            for (auto& a : ins)
            {
                BasserEngine e; e.p = paramsForPreset (fp); e.prepare (a.sr, 256, 2);
                Audio o = process (e, a); pur += e.stats.purity; ++np;
                double bi[4], bo[4]; bands (a, bi); bands (o, bo);
                for (int k = 0; k < 4; ++k) if (std::fabs (bo[k] - bi[k]) > std::fabs (worst[k])) worst[k] = bo[k] - bi[k];
            }
            std::printf ("%-22s %-20s worst band change: sub %+5.1f  110-500 %+5.1f  0.5-3k %+5.1f  3k+ %+5.1f dB\n",
                         fp.style, fp.name, worst[0], worst[1], worst[2], worst[3]);
        }
        return 0;
    }
    if (mode == "fix")
    {
        // fix <wav...>: Listen + Fix against every reference target, report how close the result lands
        for (int i = 2; i < argc; ++i)
        {
            Audio a; if (! readWav (argv[i], a)) continue;
            std::vector<float> L (a.L.begin(), a.L.end()), R (a.R.begin(), a.R.end());
            std::printf ("\n%s\n", argv[i]);
            for (auto& t : targets())
            {
                const auto r = fix (defaultParams(), t, L, R, a.sr);
                std::printf ("  %-28s before body %+5.1f top %+5.1f side %5.0f dips %4.1f | after body %+5.1f top %+5.1f side %5.0f dips %4.1f lvl %+4.1f | in %+.1f mid %+.1f top %+.1f out %+.1f\n",
                    t.name, r.before.bodyVsSubDb - t.bodyVsSub, r.before.topVsSubDb - t.topVsSub, r.before.subSideDb, r.before.dipsDb,
                    r.after.bodyVsSubDb - t.bodyVsSub, r.after.topVsSubDb - t.topVsSub, r.after.subSideDb, r.after.dipsDb, r.after.rmsDb - r.before.rmsDb,
                    r.p.inDb, r.p.midDb, r.p.topDb, r.p.outDb);
            }
        }
        return 0;
    }
    if (mode == "one" && argc >= 5)
    {
        const std::string want = argv[2];
        for (auto& fp : factoryPresets())
            if (want == std::string (fp.style) + "/" + fp.name)
            {
                Audio a; if (! readWav (argv[3], a)) { std::printf ("can't read %s\n", argv[3]); return 1; }
                BasserEngine e; e.p = paramsForPreset (fp); e.prepare (a.sr, 256, 2);
                writeWav (argv[4], process (e, a));
                return 0;
            }
        std::printf ("no preset %s\n", want.c_str());
        return 1;
    }
    return 1;
}
