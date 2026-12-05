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
        {
            const int L = r.trimEnd - r.trimStart, six = (int) std::round (spb / 4);
            CHECK (r.audio.size() >= L - 1 && r.audio.size() - L < six + 2, "original length rounds UP to the next 1/16 (%d for %d)", r.audio.size(), L);
        }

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
            CHECK (diff > 1e-3 || e.id == "leadin" || e.id == "tailout", "%s did nothing", e.id.c_str());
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



        // ---------- v1.3.1: high Sensitivity must not shave the end ----------
        {
            // a word with a long natural fade-out (the tail of "o")
            Audio t = src;
            const int tailStart = (int) (sr * 0.62), tailLen = (int) (sr * 0.15);
            double ph = 0;
            for (int i = 0; i < tailLen && tailStart + i < t.size(); ++i)
            {
                ph += 150.0 / sr;
                const float v = (float) (0.35 * std::sin (2 * M_PI * ph) * std::pow (1.0 - (double) i / tailLen, 3.0));
                t.ch[0][(size_t) (tailStart + i)] = t.ch[1][(size_t) (tailStart + i)] = v;
            }
            int s45, e45, s6, e6;
            findTrim (t, sr, -45.0, true, true, s45, e45);
            findTrim (t, sr, -6.0, true, true, s6, e6);
            std::printf ("  end trim: -45 dB -> ends %.3f s, -6 dB -> ends %.3f s (tail fades out by %.3f s)\n", e45 / sr, e6 / sr, (tailStart + tailLen) / sr);
            CHECK (e6 == e45, "Sensitivity must not change the end (%d vs %d)", e6, e45);
            CHECK (e6 >= tailStart + tailLen * 0.85, "end trim cut the fading tail (%.3f s)", e6 / sr);
            CHECK (s6 > s45, "Sensitivity still moves the start");
            // full render, Original length, no chop: nothing of the tail is lost
            Settings st = Settings::defaults();
            st.set ("trim.sens", -6);
            auto rr = render (t, sr, bpm, st, 1);
            CHECK (rr.audio.size() >= rr.trimEnd - rr.trimStart - 1, "Original length cut the vocal (%d < %d)", rr.audio.size(), rr.trimEnd - rr.trimStart);
            // compare shapes (the safety limiter may turn the whole file down a little)
            const int tailInOut = tailStart - rr.trimStart, n70 = (int) (tailLen * 0.7);
            double num = 0, den = 1e-12;
            for (int i = tailInOut; i < tailInOut + n70; ++i) { num += rr.audio.ch[0][(size_t) i] * t.ch[0][(size_t) (i + rr.trimStart)]; den += std::pow (t.ch[0][(size_t) (i + rr.trimStart)], 2); }
            const double gsc = num / den;
            double resid = 0;
            for (int i = tailInOut; i < tailInOut + n70; ++i) resid = std::max (resid, std::abs (rr.audio.ch[0][(size_t) i] - gsc * t.ch[0][(size_t) (i + rr.trimStart)]));
            CHECK (gsc > 0.8 && resid < 1e-3, "tail changed in the output (gain %.3f, residual %.5f)", gsc, resid);
        }
        // ---------- v1.3: Pre Stutter ----------
        for (int v = 1; v <= 11; ++v)
            for (int rate = 0; rate < 3; ++rate)
                for (int gap = 0; gap < 2; ++gap)
                {
                    Settings t = Settings::defaults();
                    t.set ("prestutter.on", 1); t.set ("prestutter.variance", v); t.set ("prestutter.rate", rate); t.set ("prestutter.gap", gap);
                    t.set ("prestutter.piece", 2);   // fixed 1/16 piece so hit edges are predictable
                    auto rp = render (src, sr, bpm, t, 1);
                    static const double stepBeats[3] = { 0.5, 0.25, 0.125 };
                    const int S = (int) std::round (preStutterSteps (v, gap == 1) * stepBeats[rate] * spb);
                    CHECK (sane (rp), "prestutter %d not sane", v);
                    CHECK (rp.vocalStart > 0 && std::abs (std::fmod (rp.vocalStart, bar)) < 1.0 && rp.vocalStart >= S, "prestutter %d rate %d: vocal not on a bar line", v, rate);
                    // first sound in the file = exactly where the stutter should start
                    int first = -1;
                    for (int i = 0; i < rp.audio.size(); ++i) if (std::abs (rp.audio.ch[0][(size_t) i]) > 0.01f) { first = i; break; }
                    CHECK (first >= 0 && std::abs (first - (rp.vocalStart - S)) < sr * 0.004, "prestutter %d rate %d gap %d starts at %d, expected %d", v, rate, gap, first, rp.vocalStart - S);
                    // gap before word: the last step before the vocal is silent when gap is on
                    if (gap == 1)
                    {
                        double e = 0;
                        const int stepS = (int) (stepBeats[rate] * spb);
                        for (int i = rp.vocalStart - stepS + (int) (sr * 0.002); i < rp.vocalStart - (int) (sr * 0.001); ++i) e = std::max (e, (double) std::abs (rp.audio.ch[0][(size_t) i]));
                        CHECK (e < 1e-3, "prestutter %d: gap before word not silent (%.4f)", v, e);
                    }
                    if (rate == 1 && gap == 1)
                        std::printf ("  pre stutter %2d: %-46s %2d steps, vocal at bar %d\n", v, preStutterText (v, true).c_str(), preStutterSteps (v, true), rp.leadBars + 1);
                }
        {
            // Auto piece, pitch rise, build, with Lead In + Shatter + Tail: vocal still lands on the bar line
            Settings t = Settings::defaults();
            t.set ("prestutter.on", 1); t.set ("prestutter.variance", 11); t.set ("prestutter.rise", 7); t.set ("prestutter.build", 80);
            t.set ("leadin.on", 1); t.set ("leadin.length", 2); t.set ("shatter.on", 1); t.set ("tailout.on", 1); t.set ("trim.on", 0);
            auto rp = render (src, sr, bpm, t, 1);
            CHECK (sane (rp) && rp.vocalStart == (int) std::round (2 * bar) && rp.trimStart > sr * 0.24, "prestutter + 2-bar lead in: vocal at bar 3, trimmed to transient");
            std::printf ("  combo: %s [%s]\n", rp.summary.c_str(), rp.tag.c_str());
        }
        // ---------- v1.2: Stretch ----------
        for (int li = 1; li < 6; ++li)
            for (int st = 0; st < 3; ++st)
            {
                Settings t = Settings::defaults();
                t.set ("stretch.on", 1); t.set ("stretch.style", st); t.set ("length", li);
                auto rs = render (src, sr, bpm, t, 1);
                CHECK (sane (rs) && std::abs (rs.audio.size() - lenBeats[li] * spb) <= 2, "stretch fit %s style %d: %.3f beats", lenNames[li], st, rs.audio.size() / spb);
                CHECK (rs.audio.peak() > 0.05f, "stretch style %d silent", st);
            }
        {
            Settings t = Settings::defaults();
            t.set ("stretch.on", 1); t.set ("chop.on", 1); t.set ("length", 3);
            auto rs = render (src, sr, bpm, t, 1);
            std::printf ("  stretch to 2 bars then chop 1/16: %s\n", rs.summary.c_str());
            CHECK (rs.summary.rfind ("32 slices x 1 = 2 bars", 0) == 0, "stretch+chop summary %s", rs.summary.c_str());
            t = Settings::defaults();
            t.set ("stretch.on", 1); t.set ("stretch.mode", 1); t.set ("stretch.amount", 3);   // x4, no chop
            rs = render (src, sr, bpm, t, 1);
            const auto r0 = render (src, sr, bpm, Settings::defaults(), 1);
            const double six = spb / 4.0, expLen = std::ceil (4.0 * (r0.trimEnd - r0.trimStart) / six - 1e-6) * six;
            CHECK (std::abs (rs.audio.size() - expLen) <= 3, "stretch x4 rounds up to the next 1/16 (%.3f vs %.3f beats)", rs.audio.size() / spb, expLen / spb);
        }
        // ---------- v1.2: Speed ----------
        for (int m = 0; m < 4; ++m)
            for (int st = 0; st < 2; ++st)
            {
                Settings t = s;   // chop 1/16, 1 bar
                t.set ("halfdbl.on", 1); t.set ("halfdbl.mode", m); t.set ("halfdbl.style", st);
                auto rs = render (src, sr, bpm, t, 1);
                const double want = m == 0 ? 8 * spb : 4 * spb;
                CHECK (sane (rs) && std::abs (rs.audio.size() - want) <= 2, "speed mode %d len %.3f", m, rs.audio.size() / spb);
                if (m >= 2)
                {
                    const int seg = (int) std::round (4 * spb / (m + 1));
                    double d = 0;
                    for (int i = 0; i < seg; ++i) d += std::abs (rs.audio.ch[0][(size_t) i] - rs.audio.ch[0][(size_t) (i + seg)]);
                    CHECK (d < 1e-2, "speed mode %d should repeat the pattern (%.4f)", m, d);
                }
            }
        // ---------- v1.2: Telephone ----------
        for (int ty = 0; ty < 4; ++ty)
        {
            Settings t = Settings::defaults();
            t.set ("telephone.on", 1); t.set ("telephone.type", ty);
            auto rt = render (src, sr, bpm, t, 1);
            CHECK (sane (rt) && rt.audio.peak() > 0.05f && rmsDiff (rt.audio, render (src, sr, bpm, Settings::defaults(), 1).audio) > 0.01, "telephone type %d", ty);
        }
        // ---------- v1.2: Tail Out ----------
        for (int fe = 0; fe < 2; ++fe)
            for (int sty = 0; sty < 3; ++sty)
                for (int tl = 0; tl < 5; ++tl)
                {
                    Settings t = s;   // chop 1/16, 1 bar
                    t.set ("tailout.on", 1); t.set ("tailout.style", sty); t.set ("tailout.length", tl); t.set ("tailout.feed", fe);
                    auto rt = render (src, sr, bpm, t, 1);
                    static const double tb[5] = { 1, 2, 4, 8, 16 };
                    CHECK (sane (rt) && std::abs (rt.audio.size() - (4 + tb[tl]) * spb) <= 1, "tail len %d: %.3f beats", tl, rt.audio.size() / spb);
                    double endE = 0, tailE = 0;
                    for (int i = rt.audio.size() - (int) (sr * 0.005); i < rt.audio.size(); ++i) endE = std::max (endE, (double) std::abs (rt.audio.ch[0][(size_t) i]));
                    for (int i = (int) (4 * spb); i < (int) ((4 + tb[tl]) * spb); ++i) tailE = std::max (tailE, (double) std::abs (rt.audio.ch[0][(size_t) i]) + std::abs (rt.audio.ch[1][(size_t) i]));
                    CHECK (endE < 0.01, "tail must end in silence (%.4f)", endE);
                    CHECK (tailE > 0.02, "tail should be audible (feed %d style %d len %d: %.4f)", fe, sty, tl, tailE);
                    if (fe == 1 && sty == 0)
                    {
                        // last word only: the first 3/4 of the vocal stays dry
                        double d = 0;
                        for (int i = 0; i < (int) (3 * spb); ++i) d = std::max (d, (double) std::abs (rt.audio.ch[0][(size_t) i] - base.ch[0][(size_t) i]));
                        CHECK (d < 1e-4, "last word mode changed the dry vocal (%.5f)", d);
                    }
                }
        // ---------- v1.2: Key ----------
        {
            const int det = detectNote (Settings::defaults().on ("trim") ? render (src, sr, bpm, Settings::defaults(), 1).audio : src, sr);
            std::printf ("  detected note: %d\n", det);
            CHECK (det >= 50 && det <= 56, "detects the ~150-180 Hz vowels (got %d)", det);
            for (int k : { -7, -3, 5, 12 })
                for (int nat = 0; nat < 2; ++nat)
                {
                    Settings t = Settings::defaults();
                    t.set ("key", k); t.set ("key.natural", nat);
                    auto rk = render (src, sr, bpm, t, 1);
                    const int d2 = detectNote (rk.audio, sr);
                    CHECK (sane (rk) && rk.detectedMidi == det && std::abs (d2 - (det + k)) <= 1, "key %+d natural %d: note %d -> %d", k, nat, det, d2);
                }
        }
        // ---------- everything on (all 18) ----------
        {
            Settings t = s;
            for (auto& e : effects()) t.set (e.id + ".on", 1);
            t.set ("key", 3);
            auto r18 = render (src, sr, bpm, t, 9);
            std::printf ("  ALL 18 + key: %.2f beats [%s]\n", r18.audio.size() / spb, r18.tag.c_str());
            CHECK (sane (r18), "all 18 not sane");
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
            CHECK (sane (rs) && rs.audio.size() >= rs.trimEnd - rs.trimStart - 1, "shatter only never cuts the vocal");
        }
        // determinism
        auto r1 = render (src, sr, bpm, all, 42), r2 = render (src, sr, bpm, all, 42);
        CHECK (rmsDiff (r1.audio, r2.audio) == 0.0, "not deterministic");
    }
    std::printf (fails ? "\n%d CHECKS FAILED\n" : "\nALL CHECKS PASSED\n", fails);
    return fails ? 1 : 0;
}
