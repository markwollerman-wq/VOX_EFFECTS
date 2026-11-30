// VOX Effects engine checks: lengths, trim, lead-in placement, every effect alone and all stacked.
// Build: g++ -O2 -std=c++17 -I../Source EngineTest.cpp ../Source/VoxEngine.cpp -o EngineTest
#include "VoxEngine.h"
#include <cmath>
#include <cstdio>
#include <random>

using namespace vox;
static int fails = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++fails; std::printf ("  FAIL: " __VA_ARGS__); std::printf ("\n"); } } while (0)

// "hello": 0.25 s silence, h (noise), e, l, o (vowel-ish), 0.2 s silence. 0.4 s of sound = 1 beat at 150 BPM.
Audio makeHello (double sr)
{
    Audio a;
    const int pre = (int) (sr * 0.25), body = (int) (sr * 0.4), post = (int) (sr * 0.2);
    a.resize (pre + body + post);
    std::mt19937 rng (1);
    std::normal_distribution<float> nd (0.0f, 0.25f);
    const double f0[4] = { 0, 180, 165, 150 }, F1[4] = { 0, 500, 350, 450 };
    double ph = 0;
    for (int i = 0; i < body; ++i)
    {
        const int part = std::min (3, i * 4 / body);
        float x;
        if (part == 0) x = nd (rng) * 0.6f;
        else
        {
            ph += f0[part] / sr;
            x = 0.0f;
            for (int h = 1; h < 25; ++h)
            {
                const double fh = h * f0[part];
                const double formant = std::exp (-std::pow ((fh - F1[part]) / 250.0, 2)) + 0.5 * std::exp (-std::pow ((fh - 2200.0) / 400.0, 2));
                x += (float) (formant * std::sin (2 * M_PI * h * ph) / h * 1.5);
            }
        }
        const double env = std::min (1.0, std::min (i, body - i) / (sr * 0.01));
        a.ch[0][(size_t) (pre + i)] = a.ch[1][(size_t) (pre + i)] = (float) (x * env * 0.6);
    }
    return a;
}

bool sane (const RenderResult& r)
{
    for (auto& c : r.audio.ch)
        for (float x : c)
            if (! std::isfinite (x) || std::abs (x) > 1.0f) return false;
    return r.ok && r.audio.size() > 0;
}

double rmsDiff (const Audio& a, const Audio& b)
{
    double s = 0;
    const int n = std::min (a.size(), b.size());
    for (int i = 0; i < n; ++i) s += std::pow (a.ch[0][(size_t) i] - b.ch[0][(size_t) i], 2);
    return std::sqrt (s / std::max (1, n));
}

int main()
{
    for (double sr : { 44100.0, 48000.0 })
    {
        std::printf ("== %.0f Hz, 150 BPM ==\n", sr);
        const double bpm = 150.0, spb = sr * 60.0 / bpm, bar = 4 * spb;
        const Audio src = makeHello (sr);

        // Trim
        Settings s = Settings::defaults();
        auto r = render (src, sr, bpm, s, 1);
        std::printf ("  trim only: %d -> %d samples (%.3f s), %s\n", src.size(), r.audio.size(), r.audio.size() / sr, r.summary.c_str());
        CHECK (std::abs (r.trimStart - sr * 0.25) < sr * 0.004, "trim start %d", r.trimStart);
        CHECK (std::abs (r.audio.size() - spb) < 2, "original length should snap to 1 beat (%d vs %.0f)", r.audio.size(), spb);

        // Chop to every length
        s.set ("chop.on", 1);
        const char* lenNames[6] = { "Original", "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars" };
        const double lenBeats[6] = { 1, 2, 4, 8, 16, 32 };
        for (int li = 0; li < 6; ++li)
            for (int d = 0; d < 4; ++d)
            {
                s.set ("length", li);
                s.set ("chop.div", d);
                r = render (src, sr, bpm, s, 1);
                CHECK (sane (r), "insane chop");
                CHECK (std::abs (r.audio.size() - lenBeats[li] * spb) <= 1, "chop len %s div %d: %d vs %.0f", lenNames[li], d, r.audio.size(), lenBeats[li] * spb);
                if (d == 2) std::printf ("  chop 1/16, %-8s: %s\n", lenNames[li], r.summary.c_str());
            }
        // the h,h,h,h e,e,e,e pattern: at 1 bar, 1/16, slice repeats must be identical copies
        s.set ("length", 2); s.set ("chop.div", 2);
        r = render (src, sr, bpm, s, 1);
        {
            const int sx = (int) (spb / 4);
            double d01 = 0, d04 = 0;
            for (int i = 100; i < sx - 100; ++i)
            {
                d01 += std::abs (r.audio.ch[0][(size_t) (sx + i)] - r.audio.ch[0][(size_t) (2 * sx + i)]);
                d04 += std::abs (r.audio.ch[0][(size_t) (2 * sx + i)] - r.audio.ch[0][(size_t) (5 * sx + i)]);
            }
            CHECK (d01 < 1e-3 && d04 > 1.0, "repeat pattern wrong (%.4f, %.4f)", d01, d04);
        }

        // Each effect alone on top of chop 1/16 / 1 bar, then everything
        const Audio base = r.audio;
        for (auto& e : effects())
        {
            if (e.id == "trim" || e.id == "chop") continue;
            Settings t = s;
            t.set (e.id + ".on", 1);
            auto rr = render (src, sr, bpm, t, 7);
            const double diff = rmsDiff (rr.audio, base);
            std::printf ("  + %-9s len %.2f beats, vocal at %.2f beats, diff %.4f, peak %.2f  [%s]\n", e.name.c_str(),
                         rr.audio.size() / spb, rr.vocalStart / spb, diff, rr.audio.peak(), rr.summary.c_str());
            CHECK (sane (rr), "%s not sane", e.id.c_str());
            CHECK (diff > 1e-3 || e.id == "leadin", "%s did nothing", e.id.c_str());
        }
        Settings all = s;
        for (auto& e : effects()) all.set (e.id + ".on", 1);
        auto ra = render (src, sr, bpm, all, 3);
        std::printf ("  ALL on: %.2f beats, vocal at beat %.2f, tag %s\n", ra.audio.size() / spb, ra.vocalStart / spb, ra.tag.c_str());
        CHECK (sane (ra), "all-on not sane");

        // Lead In: lands exactly on a bar line, no gap before the transient
        for (int ll = 0; ll < 3; ++ll)
            for (int st = 0; st < 3; ++st)
            {
                Settings t = Settings::defaults();
                t.set ("leadin.on", 1); t.set ("leadin.length", ll); t.set ("leadin.style", st);
                auto rl = render (src, sr, bpm, t, 1);
                CHECK (sane (rl), "leadin not sane");
                CHECK (std::abs (rl.vocalStart - rl.leadBars * bar) <= 1, "vocal not on bar line");
                // energy right before the vocal (last 1/16 of the lead) must be non-zero: no gap
                double e = 0;
                for (int i = rl.vocalStart - (int) (spb / 4); i < rl.vocalStart - (int) (sr * 0.003); ++i) e += std::abs (rl.audio.ch[0][(size_t) i]);
                CHECK (e / (spb / 4) > 0.01, "gap before vocal (len %d style %d): %.4f", ll, st, e / (spb / 4));
                // the vocal itself starts within 3 ms of vocalStart
                int first = -1;
                for (int i = rl.vocalStart; i < rl.audio.size(); ++i) if (std::abs (rl.audio.ch[0][(size_t) i]) > 0.02f) { first = i; break; }
                CHECK (first >= 0 && first - rl.vocalStart < sr * 0.004, "vocal transient late: %d", first - rl.vocalStart);
            }
        // Lead in with trim OFF must still strip leading silence
        {
            Settings t = Settings::defaults();
            t.set ("trim.on", 0); t.set ("leadin.on", 1);
            auto rl = render (src, sr, bpm, t, 1);
            CHECK (rl.trimStart > sr * 0.24, "lead in did not snap to transient with trim off");
        }
        // Loud breath before the vocal: the old -20 dB limit can't remove it, the new range can
        {
            Audio b = src;
            std::mt19937 rr (5);
            std::normal_distribution<float> nd (0.0f, 0.10f);
            const int bs = (int) (sr * 0.05), be = (int) (sr * 0.25);
            for (int i = bs; i < be; ++i) b.ch[0][(size_t) i] = b.ch[1][(size_t) i] = nd (rr);   // loud breath
            const int vocal = (int) (sr * 0.25);
            std::printf ("  breath test (vocal starts at %.3f s):", vocal / sr);
            int prev = -1, at20 = 0, at6 = 0;
            for (double sens : { -45.0, -30.0, -20.0, -12.0, -6.0, -3.0 })
            {
                int ts2, te2;
                findTrim (b, sr, sens, true, true, ts2, te2);
                std::printf ("  %g dB -> %.3f s", sens, ts2 / sr);
                CHECK (ts2 >= prev, "higher sensitivity should never trim less");
                prev = ts2;
                if (sens == -20.0) at20 = ts2;
                if (sens == -6.0) at6 = ts2;
            }
            std::printf ("\n");
            CHECK (at20 < vocal - sr * 0.1, "breath should survive at -20 dB (old max)");
            CHECK (at6 >= vocal - sr * 0.004, "at -6 dB the breath should be gone (%.3f s)", at6 / sr);
            Settings t = Settings::defaults();
            t.set ("trim.sens", -6); t.set ("length", 5); t.set ("chop.on", 1);
            auto r8 = render (b, sr, bpm, t, 1);
            CHECK (sane (r8) && std::abs (r8.audio.size() - 32 * spb) <= 1, "8 bars at -6 dB");
            std::printf ("  8 bars, chop 1/16: %s\n", r8.summary.c_str());
        }
        // Shatter only, no chop: keeps vocal timing
        {
            Settings t = Settings::defaults();
            t.set ("shatter.on", 1);
            auto rs = render (src, sr, bpm, t, 1);
            CHECK (sane (rs) && std::abs (rs.audio.size() - spb) < 2, "shatter only length");
        }
        // determinism
        auto r1 = render (src, sr, bpm, all, 42), r2 = render (src, sr, bpm, all, 42);
        CHECK (rmsDiff (r1.audio, r2.audio) == 0.0, "not deterministic");
    }
    std::printf (fails ? "\n%d CHECKS FAILED\n" : "\nALL CHECKS PASSED\n", fails);
    return fails ? 1 : 0;
}
