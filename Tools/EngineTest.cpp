// VOX Effects engine checks: lengths, trim, lead-in placement, every effect alone and all stacked.
// Build: g++ -O2 -std=c++17 -I../Source EngineTest.cpp ../Source/VoxEngine.cpp -o EngineTest
#include "VoxEngine.h"
#include <cmath>
#include <cstdio>
#include <functional>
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


// a "sung" line: harmonic tones with a vowel-ish formant shape, one per note (MIDI), with small gaps
Audio makeMelody (double sr, const std::vector<std::pair<int, double>>& line)
{
    Audio a;
    int total = 0;
    for (auto& nl : line) total += (int) (nl.second * sr);
    a.resize (total + (int) (sr * 0.2));
    int pos = (int) (sr * 0.1);
    for (auto& nl : line)
    {
        const double f0 = 440.0 * std::pow (2.0, (nl.first - 69) / 12.0);
        const int len = (int) (nl.second * sr), gap = (int) (sr * 0.02);
        double ph = 0;
        for (int i = 0; i < len - gap && pos + i < a.size(); ++i)
        {
            ph += f0 / sr;
            double x = 0;
            for (int h = 1; h * f0 < 5000.0; ++h)
            {
                const double fh = h * f0;
                const double fm = std::exp (-std::pow ((fh - 600.0) / 300.0, 2)) + 0.6 * std::exp (-std::pow ((fh - 1100.0) / 350.0, 2)) + 0.3 * std::exp (-std::pow ((fh - 2500.0) / 500.0, 2));
                x += fm * std::sin (2 * M_PI * h * ph) / std::sqrt ((double) h);
            }
            const double env = std::min (1.0, std::min (i, len - gap - i) / (sr * 0.01));
            a.ch[0][(size_t) (pos + i)] = a.ch[1][(size_t) (pos + i)] = (float) (x * env * 0.25);
        }
        pos += len;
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
            CHECK (diff > 1e-3 || e.id == "leadin" || e.id == "tailout" || e.id == "leadout", "%s did nothing", e.id.c_str());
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






        // ---------- v1.6: Freeze Riser ----------
        {
            static const double rb[5] = { 1, 2, 4, 8, 16 };
            for (int ln = 0; ln < 5; ++ln)
                for (int en = 0; en < 3; ++en)
                {
                    Settings t = Settings::defaults();
                    t.set ("freezeriser.on", 1); t.set ("freezeriser.length", ln); t.set ("freezeriser.ending", en); t.set ("freezeriser.phrase", 0);
                    auto rr = render (src, sr, bpm, t, 1);
                    const int RL = (int) std::round (rb[ln] * bar), want = RL + (en == 2 ? (int) std::round (spb) : 0);
                    CHECK (sane (rr) && std::abs (rr.audio.size() - want) <= 1, "riser %g bars ending %d: %d vs %d", rb[ln], en, rr.audio.size(), want);
                    double before = 0, after = 0, endE = 0;
                    for (int i = RL - (int) (spb / 4); i < RL - (int) (sr * 0.004); ++i) before = std::max (before, (double) std::abs (rr.audio.ch[0][(size_t) i]));
                    for (int i = RL; i < std::min (rr.audio.size(), RL + (int) (spb / 2)); ++i) after = std::max (after, (double) std::abs (rr.audio.ch[0][(size_t) i]));
                    for (int i = rr.audio.size() - (int) (sr * 0.005); i < rr.audio.size(); ++i) endE = std::max (endE, (double) std::abs (rr.audio.ch[0][(size_t) i]));
                    if (en != 1) CHECK (before > 0.05, "riser ending %d: the freeze should still be loud right before the bar line (%.3f)", en, before);
                    if (en == 2) CHECK (after > 0.01, "splash rings past the bar (%.4f)", after);
                    const float lastS = std::abs (rr.audio.ch[0].back());
                    if (en == 0) CHECK (lastS < 0.01f, "cut: the very last sample is silent (%.4f)", lastS);
                    else CHECK (endE < 0.01, "fade/splash end tapered to silence (%.5f)", endE);
                    if (ln == 3 && en == 0) std::printf ("  freeze riser 8 bars: %s\n", rr.riserText.c_str());
                }
            // pitch really rises: the frozen end sits ~Pitch Rise above the first word
            Settings t = Settings::defaults();
            t.set ("freezeriser.on", 1); t.set ("freezeriser.length", 2); t.set ("freezeriser.rise", 12); t.set ("freezeriser.curve", 0); t.set ("freezeriser.phrase", 0);
            auto rp = render (src, sr, bpm, t, 1);
            Audio firstWord, lastBeat;
            firstWord.resize ((int) (spb * 0.9)); lastBeat.resize ((int) spb);
            for (int c = 0; c < 2; ++c)
            {
                std::copy (rp.audio.ch[c].begin(), rp.audio.ch[c].begin() + firstWord.size(), firstWord.ch[c].begin());
                std::copy (rp.audio.ch[c].end() - lastBeat.size() - (int) (spb * 0.05), rp.audio.ch[c].end() - (int) (spb * 0.05), lastBeat.ch[c].begin());
            }
            const int n0 = detectNote (firstWord, sr), n1 = detectNote (lastBeat, sr);
            std::printf ("  riser pitch: start note %d -> end note %d (Pitch Rise +12)\n", n0, n1);
            CHECK (n0 > 0 && n1 > 0 && std::abs ((n1 - n0) - 11.5) <= 2.0, "riser should climb ~12 semitones (%d -> %d)", n0, n1);
            // Word knob gives the word more repeats and squeezes the other stages
            int prevW = -1, prevRest = 1 << 30;
            for (int wv : { 0, 50, 100 })
            {
                Settings tw = Settings::defaults();
                tw.set ("freezeriser.on", 1); tw.set ("freezeriser.word", wv);
                auto rw = render (src, sr, bpm, tw, 1);
                std::printf ("  word knob %3d%%: %s\n", wv, rw.riserText.c_str());
                CHECK (rw.riserCounts[0] > prevW && rw.riserCounts[1] + rw.riserCounts[2] < prevRest, "word knob %d: more words, fewer syllables/sounds", wv);
                prevW = rw.riserCounts[0];
                prevRest = rw.riserCounts[1] + rw.riserCounts[2];
            }
            // time-based effects and Length are bypassed while it's on
            Settings tb = Settings::defaults();
            tb.set ("freezeriser.on", 1);
            auto ra = render (src, sr, bpm, tb, 1);
            tb.set ("chop.on", 1); tb.set ("stretch.on", 1); tb.set ("shuffle.on", 1); tb.set ("halfdbl.on", 1); tb.set ("length", 5);
            CHECK (rmsDiff (render (src, sr, bpm, tb, 1).audio, ra.audio) == 0.0, "Stretch/Chop/Shuffle/Speed/Length are ignored with Freeze Riser on");
            // highlight: use only part of the vocal ("lo" = the last half)
            Settings ts2 = Settings::defaults();
            ts2.set ("freezeriser.on", 1); ts2.set ("sel.start", 0.25 + 0.2); ts2.set ("sel.end", 0.65);
            auto rsel = render (src, sr, bpm, ts2, 1);
            CHECK (rsel.riserUsedSelection && rmsDiff (rsel.audio, ra.audio) > 0.01 && sane (rsel), "riser uses the highlighted section");
            ts2.set ("sel.start", 0.0); ts2.set ("sel.end", 0.01);   // too short / in silence: falls back to the whole vocal
            CHECK (! render (src, sr, bpm, ts2, 1).riserUsedSelection, "tiny highlight falls back to the whole vocal");
            // accelerating grid, sweep, build, plus sound effects / OTT / lead in on top
            Settings tx = Settings::defaults();
            tx.set ("freezeriser.on", 1); tx.set ("freezeriser.grid", 1); tx.set ("freezeriser.filter", 80); tx.set ("freezeriser.build", 100);
            auto racc = render (src, sr, bpm, tx, 1);
            CHECK (sane (racc) && racc.riserCounts[2] > 10, "accelerating riser (%s)", racc.riserText.c_str());
            tx.set ("shatter.on", 1); tx.set ("ott", 1); tx.set ("leadin.on", 1); tx.set ("reverse.on", 1); tx.set ("stutter.on", 1);
            auto rfx = render (src, sr, bpm, tx, 1);
            CHECK (sane (rfx) && std::abs (std::fmod ((double) rfx.vocalStart, bar)) < 1.0, "riser + effects + lead in on top");

            // ---------- v1.6.1: phrase first, then the full build; Smooth mode ----------
            {
                // quieter copy so the safety limiter never rescales (lets us compare samples exactly)
                Audio q = src;
                for (auto& c : q.ch) for (auto& x : c) x *= 0.5f;
                Settings tp = Settings::defaults();
                tp.set ("freezeriser.on", 1); tp.set ("sel.start", 0.25 + 0.2); tp.set ("sel.end", 0.65);   // highlight "lo"
                auto rp2 = render (q, sr, bpm, tp, 1);
                auto trimOnly = render (q, sr, bpm, Settings::defaults(), 1);
                const int phraseEnd = (int) std::round (0.65 * sr) - rp2.trimStart;
                const int B0 = (int) std::round (std::ceil (phraseEnd / spb - 0.02) * spb);
                const int total = (int) std::round (std::ceil ((B0 + 32 * spb) / bar - 1e-6) * bar);
                CHECK (rp2.riserBuildStart == B0 && rp2.audio.size() == total && rp2.riserBuildLen >= (int) (32 * spb) - 1,
                       "phrase then a full 8-bar build ending on a bar line (start %d/%d, size %d/%d, build %.2f bars)", rp2.riserBuildStart, B0, rp2.audio.size(), total, rp2.riserBuildLen / bar);
                double d = 0;
                for (int i = 0; i < phraseEnd - (int) (sr * 0.008); ++i) d = std::max (d, (double) std::abs (rp2.audio.ch[0][(size_t) i] - trimOnly.audio.ch[0][(size_t) i]));
                CHECK (d < 1e-5, "the phrase plays exactly as sung (%.6f)", d);
                std::printf ("  phrase + riser: %s\n", rp2.riserText.c_str());
                // the LENGTH buttons don't matter
                tp.set ("length", 5);
                CHECK (rmsDiff (render (q, sr, bpm, tp, 1).audio, rp2.audio) == 0.0, "top LENGTH has no effect on the riser");
                // a long 8-bar phrase: build adds its own length after it
                Audio longP;
                longP.resize ((int) (bar * 8));
                for (int rep2 = 0; rep2 < 8; ++rep2)
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < q.size() && rep2 * (int) bar + i < longP.size(); ++i) longP.ch[c][(size_t) (rep2 * (int) bar + i)] += q.ch[c][(size_t) i];
                Settings tl = Settings::defaults();
                tl.set ("trim.end", 0);
                tl.set ("freezeriser.on", 1); tl.set ("freezeriser.length", 2);   // 4-bar build
                tl.set ("sel.start", 7 * bar / sr + 0.25); tl.set ("sel.end", 7 * bar / sr + 0.65);   // last "hello"
                auto rl = render (longP, sr, bpm, tl, 1);
                std::printf ("  8-bar phrase + 4-bar build: %s (%.2f bars)\n", rl.summary.c_str(), rl.audio.size() / bar);
                CHECK (sane (rl) && rl.riserBuildStart > 7 * bar && rl.riserBuildLen >= 4 * bar - 1 && std::abs (std::fmod ((double) rl.audio.size(), bar)) < 1.0,
                       "long phrase keeps its length, the build is added after it");
                // Smooth: piece lengths only shrink, spacing changes gradually (no jumps)
                Settings ts3 = Settings::defaults();
                ts3.set ("freezeriser.on", 1); ts3.set ("freezeriser.phrase", 0);
                auto rs3 = render (src, sr, bpm, ts3, 1);
                bool shrink = true, gradual = true;
                double worstJump = 1.0;
                for (size_t k = 1; k < rs3.riserHitLens.size(); ++k) shrink &= rs3.riserHitLens[k] <= rs3.riserHitLens[k - 1];
                for (size_t k = 2; k < rs3.riserHitTimes.size(); ++k)
                {
                    const double a1 = rs3.riserHitTimes[k - 1] - rs3.riserHitTimes[k - 2], a2 = rs3.riserHitTimes[k] - rs3.riserHitTimes[k - 1];
                    if (k + 1 < rs3.riserHitTimes.size() && a2 > 0) { worstJump = std::max (worstJump, a1 / a2); gradual &= a1 / a2 < 1.6; }
                }
                std::printf ("  smooth: %zu repeats, biggest spacing change x%.2f\n", rs3.riserHitTimes.size(), worstJump);
                CHECK (shrink && gradual, "smooth: pieces only get shorter, spacing changes gradually (worst x%.2f)", worstJump);
                // steps mode for comparison has the big jumps
                ts3.set ("freezeriser.grid", 0);
                auto rst = render (src, sr, bpm, ts3, 1);
                double stepJump = 1.0;
                for (size_t k = 2; k + 1 < rst.riserHitTimes.size(); ++k)
                {
                    const double a1 = rst.riserHitTimes[k - 1] - rst.riserHitTimes[k - 2], a2 = rst.riserHitTimes[k] - rst.riserHitTimes[k - 1];
                    if (a2 > 0) stepJump = std::max (stepJump, a1 / a2);
                }
                CHECK (stepJump >= 1.9, "steps mode keeps its hard stage changes (x%.2f)", stepJump);
                // freeze blends in: no drop in level around the freeze point
                auto rmsAt = [&] (const Audio& o, int c0, int w2) { double e = 0; for (int i = c0; i < c0 + w2; ++i) e += std::pow (o.ch[0][(size_t) i], 2); return std::sqrt (e / w2); };
                const int Fp = (int) std::round (std::round (rs3.riserBuildLen * 0.75 / (spb / 4)) * (spb / 4));
                const double before = rmsAt (rs3.audio, Fp - (int) (spb / 2), (int) (spb / 2)), after = rmsAt (rs3.audio, Fp, (int) (spb / 2));
                CHECK (after / before > 0.4 && after / before < 2.5, "freeze blends in smoothly (level ratio %.2f)", after / before);
                // pitch glides continuously: notes at 25%, 50%, end keep rising
                Settings tg = Settings::defaults();
                tg.set ("freezeriser.on", 1); tg.set ("freezeriser.phrase", 0); tg.set ("freezeriser.curve", 0); tg.set ("freezeriser.length", 2);
                auto rg = render (src, sr, bpm, tg, 1);
                auto noteAt = [&] (double frac) {
                    Audio seg; seg.resize ((int) (spb * 0.9));
                    const int st = std::min (rg.audio.size() - seg.size() - (int) (spb * 0.1), (int) (frac * rg.audio.size()));
                    for (int c = 0; c < 2; ++c) std::copy (rg.audio.ch[c].begin() + st, rg.audio.ch[c].begin() + st + seg.size(), seg.ch[c].begin());
                    return detectNote (seg, sr);
                };
                const int nA = noteAt (0.0), nB = noteAt (0.5), nC = noteAt (1.0);
                std::printf ("  glide: notes %d -> %d -> %d\n", nA, nB, nC);
                CHECK (nA > 0 && nB > nA && nC > nB && nC - nA >= 10, "pitch keeps gliding up (%d, %d, %d)", nA, nB, nC);
            }
        }

        // ---------- v1.6.3: Airline PA / Airport Terminal + chime ----------
        {
            auto rClean = render (src, sr, bpm, Settings::defaults(), 1);
            for (int ty : { 4, 5 })
            {
                Settings t = Settings::defaults();
                t.set ("telephone.on", 1); t.set ("telephone.type", ty);
                auto rt = render (src, sr, bpm, t, 1);
                double e1 = 0, e2 = 0;
                for (int i = 0; i < rt.audio.size(); ++i) { e1 += std::pow (rt.audio.ch[0][(size_t) i], 2); e2 += std::pow (rClean.audio.ch[0][(size_t) i], 2); }
                const double lvl = 10 * std::log10 (e1 / e2);
                CHECK (sane (rt) && std::abs (lvl) < 4.0 && rmsDiff (rt.audio, rClean.audio) > 0.02, "PA type %d: level %.1f dB", ty, lvl);
                // the boxy ceiling-speaker band: play 80 Hz + 1.6 kHz + 9 kHz together, measure each inside one render
                Audio tn;
                tn.resize ((int) (sr * 0.6));
                for (int i = 0; i < tn.size(); ++i)
                    tn.ch[0][(size_t) i] = tn.ch[1][(size_t) i] = (float) (0.1 * (std::sin (2 * M_PI * 80.0 * i / sr) + std::sin (2 * M_PI * 1600.0 * i / sr) + std::sin (2 * M_PI * 9000.0 * i / sr)));
                Settings tt = Settings::defaults();
                tt.set ("trim.on", 0); tt.set ("telephone.on", 1); tt.set ("telephone.type", ty); tt.set ("telephone.noise", 0); tt.set ("telephone.drive", 0);
                auto rb2 = render (tn, sr, bpm, tt, 1);
                auto goertzel = [&] (double f) {
                    double s1 = 0, s2 = 0;
                    const double k = 2 * std::cos (2 * M_PI * f / sr);
                    const int a0 = (int) (sr * 0.2), a1 = (int) (sr * 0.5);
                    for (int i = a0; i < a1; ++i) { const double s0 = rb2.audio.ch[0][(size_t) i] + k * s1 - s2; s2 = s1; s1 = s0; }
                    return 10 * std::log10 (s1 * s1 + s2 * s2 - k * s1 * s2 + 1e-12);
                };
                const double g80 = goertzel (80.0), g1600 = goertzel (1600.0), g9k = goertzel (9000.0);
                std::printf ("  PA type %d: 80 Hz %.1f dB, 9 kHz %.1f dB, relative to 1.6 kHz\n", ty, g80 - g1600, g9k - g1600);
                CHECK (g1600 - g80 > 15.0 && g1600 - g9k > 10.0, "PA type %d: narrow speaker band with the boxy mid bump", ty);
            }
            // chime before: ding 2 beats and dong 1 beat before the vocal, vocal on a bar line
            Settings tc = Settings::defaults();
            tc.set ("telephone.on", 1); tc.set ("telephone.type", 4); tc.set ("telephone.chime", 1); tc.set ("telephone.noise", 0);
            auto rc = render (src, sr, bpm, tc, 1);
            auto peakIn = [&] (const Audio& o, int a0, int a1) { double m = 0; for (int i = std::max (0, a0); i < std::min (o.size(), a1); ++i) m = std::max (m, (double) std::abs (o.ch[0][(size_t) i])); return m; };
            const int vs = rc.vocalStart;
            CHECK (vs == (int) std::round (bar), "chime: vocal moves to bar 2 (%d)", vs);
            CHECK (peakIn (rc.audio, 0, vs - (int) (2 * spb) - (int) (sr * 0.002)) < 1e-4, "nothing before the ding");
            CHECK (peakIn (rc.audio, vs - (int) (2 * spb), vs - (int) (2 * spb) + (int) (sr * 0.05)) > 0.05, "ding 2 beats before the vocal");
            CHECK (peakIn (rc.audio, vs - (int) spb, vs - (int) spb + (int) (sr * 0.05)) > 0.05, "dong 1 beat before the vocal");
            // before + after
            tc.set ("telephone.chime", 2);
            auto rc2 = render (src, sr, bpm, tc, 1);
            CHECK (rc2.audio.size() > rc.audio.size() && std::abs (std::fmod ((double) (rc2.audio.size() - rc2.vocalStart), bar)) < 1.0, "chime after the announcement, file ends on a bar line");
            std::printf ("  chimes: %s (%.2f bars)\n", rc2.summary.c_str(), rc2.audio.size() / bar);
            // telephone off: no chime
            tc.set ("telephone.on", 0);
            CHECK (render (src, sr, bpm, tc, 1).vocalStart == 0, "no chime when Telephone is off");
            // chime with lead in + pre stutter: still on a bar line
            tc.set ("telephone.on", 1); tc.set ("leadin.on", 1); tc.set ("prestutter.on", 1); tc.set ("telephone.type", 5);
            auto rc3 = render (src, sr, bpm, tc, 1);
            CHECK (sane (rc3) && std::abs (std::fmod ((double) rc3.vocalStart, bar)) < 1.0, "chime + lead in + pre stutter + terminal: on the bar line");
        }

        // ---------- v1.6.4: hand-placed trim markers ----------
        {
            Settings t = Settings::defaults();
            auto ra2 = render (src, sr, bpm, t, 1);
            t.set ("trim.out", 0.5);   // cut right after "he"
            auto ro2 = render (src, sr, bpm, t, 1);
            CHECK (ro2.trimStart == ra2.trimStart && std::abs (ro2.trimEnd - (int) std::round (0.5 * sr)) <= 1, "trim OUT by hand (%d), IN stays automatic", ro2.trimEnd);
            t.set ("trim.in", 0.30);
            auto rio = render (src, sr, bpm, t, 1);
            CHECK (std::abs (rio.trimStart - (int) std::round (0.30 * sr)) <= 1, "trim IN by hand");
            t.set ("trim.out", (double) src.size() / sr);   // "removed": marker at the very end
            t.v.erase ("trim.in");
            auto rrm = render (src, sr, bpm, t, 1);
            CHECK (rrm.trimEnd == src.size(), "removed OUT trim keeps the whole tail (%d of %d)", rrm.trimEnd, src.size());
            t.set ("trim.in", 0.6); t.set ("trim.out", 0.55);   // crossed markers: still at least 20 ms
            auto rx = render (src, sr, bpm, t, 1);
            CHECK (sane (rx) && rx.trimEnd - rx.trimStart >= (int) (sr * 0.02) - 1, "crossed markers stay sane");
            Settings off = Settings::defaults();
            off.set ("trim.on", 0); off.set ("trim.out", 0.5);
            CHECK (render (src, sr, bpm, off, 1).trimEnd == src.size(), "markers do nothing with Trim off");
        }

        // ---------- v1.6.5: key detection, NEW KEY, Formant voice types ----------
        {
            auto eMinor = makeMelody (sr, { { 52, 0.5 }, { 55, 0.25 }, { 57, 0.25 }, { 59, 0.5 }, { 62, 0.25 }, { 59, 0.25 }, { 55, 0.25 }, { 57, 0.25 }, { 52, 0.75 }, { 54, 0.25 }, { 55, 0.25 }, { 52, 0.5 } });
            auto aMajor = makeMelody (sr, { { 57, 0.5 }, { 61, 0.25 }, { 64, 0.25 }, { 66, 0.25 }, { 64, 0.25 }, { 61, 0.5 }, { 59, 0.25 }, { 62, 0.25 }, { 57, 0.75 }, { 56, 0.25 }, { 57, 0.5 } });
            auto oneNote = makeMelody (sr, { { 52, 1.0 } });
            auto k1 = detectKey (eMinor, sr), k2 = detectKey (aMajor, sr), k3 = detectKey (oneNote, sr);
            std::printf ("  key: E minor line -> %s (%s, r=%.2f), A major line -> %s (%s), one note -> %s (status %d)\n",
                         keyName (k1.tonic, k1.mode).c_str(), k1.status == 3 ? "likely" : "unclear", k1.confidence,
                         keyName (k2.tonic, k2.mode).c_str(), k2.status == 3 ? "likely" : "unclear", keyName (k3.tonic, k3.mode).c_str(), k3.status);
            CHECK (k1.tonic == 4 && k1.mode == 1, "E minor melody detected as E minor");
            CHECK (k2.tonic == 9 && k2.mode == 0, "A major melody detected as A major");
            CHECK (k3.status == 1 && k3.tonic == 4, "single note: not enough notes, main note E");
            // shortest move, relative major/minor
            int eff = -1;
            CHECK (keyShiftSemis (4, 1, 12 + 9) == 5, "E minor -> A minor = +5");
            CHECK (keyShiftSemis (4, 1, 0, &eff) == 5 && eff == 9, "E minor -> C major uses A minor (+5)");
            CHECK (keyShiftSemis (4, 0, 9) == 5, "E major -> A major = +5");
            CHECK (keyShiftSemis (5, 0, 0) == -5, "F -> C = -5 (shortest)");
            CHECK (keyShiftSemis (4, 1, 12 + 11) == -5, "E minor -> B minor = -5");
            CHECK (keyShiftSemis (4, -1, 9) == 5, "unknown mode: tonic E -> A = +5");
            // NEW KEY move in a render
            Settings tk = Settings::defaults();
            tk.set ("keyshift.top", 5);
            auto rk2 = render (eMinor, sr, bpm, tk, 1);
            const int nBefore = detectNote (render (eMinor, sr, bpm, Settings::defaults(), 1).audio, sr), nAfter = detectNote (rk2.audio, sr);
            CHECK (rk2.keyShift == 5 && std::abs ((nAfter - nBefore) - 5) <= 1, "NEW KEY +5 moves the vocal up 5 (%d -> %d)", nBefore, nAfter);
            tk.set ("key", 2);
            CHECK (render (eMinor, sr, bpm, tk, 1).keyShift == 7, "NEW KEY and the bottom KEY add together");

            // voice types: a deep male (A2, 110 Hz), a higher male (E3, 165 Hz), a female (A3, 220 Hz)
            auto deep = makeMelody (sr, { { 45, 0.5 }, { 47, 0.5 }, { 45, 0.5 } });
            auto midM = makeMelody (sr, { { 52, 0.5 }, { 54, 0.5 }, { 52, 0.5 } });
            auto fem  = makeMelody (sr, { { 57, 0.5 }, { 59, 0.5 }, { 57, 0.5 } });
            auto runType = [&] (const Audio& in, int type, double strength = 70.0) {
                Settings tf = Settings::defaults();
                tf.set ("trim.on", 0); tf.set ("formant.on", 1); tf.set ("formant.type", type); tf.set ("formant.strength", strength);
                return render (in, sr, bpm, tf, 1);
            };
            struct Case { const char* name; const Audio* in; int type; int wantOct; };
            const Case cases[] = { { "deep male -> female", &deep, 1, 12 }, { "E3 male -> female", &midM, 1, 0 }, { "female -> male", &fem, 2, -12 },
                                   { "E3 male -> male", &midM, 2, 0 }, { "child", &midM, 3, 12 }, { "giant", &midM, 4, -12 }, { "chipmunk", &midM, 5, 12 },
                                   { "elder", &midM, 8, 0 }, { "demon", &midM, 9, -12 }, { "alien", &midM, 7, 0 } };
            for (auto& c : cases)
            {
                auto rr = runType (*c.in, c.type);
                const int n0 = detectNote (*c.in, sr), n1 = detectNote (rr.audio, sr);
                double e0 = 0, e1 = 0;
                for (int i = 0; i < c.in->size(); ++i) { e0 += std::pow (c.in->ch[0][(size_t) i], 2); e1 += std::pow (rr.audio.ch[0][(size_t) i], 2); }
                const double lvl = 10 * std::log10 (e1 / e0);
                std::printf ("  formant %-20s note %d -> %d (octave %+d), level %+.1f dB\n", c.name, n0, n1, rr.formantOctave, lvl);
                CHECK (sane (rr) && rr.formantOctave == c.wantOct && std::abs (lvl) < 3.0, "%s: octave %d (want %d)", c.name, rr.formantOctave, c.wantOct);
                if (c.type != 7) CHECK (n1 >= 0 && std::abs ((n1 - n0) - c.wantOct) <= 1, "%s: lands an octave move away, same key (%d -> %d)", c.name, n0, n1);
            }
            auto rw = runType (midM, 6, 100.0);
            std::printf ("  formant whisper: note %d -> %d\n", detectNote (midM, sr), detectNote (rw.audio, sr));
            CHECK (sane (rw) && detectNote (rw.audio, sr) == -1, "whisper removes the pitch");
            // manual type still behaves exactly as before
            Settings tm2 = Settings::defaults();
            tm2.set ("formant.on", 1);
            auto rman = render (src, sr, bpm, tm2, 1);
            CHECK (rman.formantOctave == 0 && rman.tag.find ("formant") != std::string::npos, "Manual formant unchanged");
        }
        // ---------- v1.5: Lead Out ----------
        for (int st = 0; st < 3; ++st)
            for (int ll = 0; ll < 3; ++ll)
            {
                Settings t = s;   // chop 1/16, 1 bar
                t.set ("leadout.on", 1); t.set ("leadout.style", st); t.set ("leadout.length", ll);
                auto ro = render (src, sr, bpm, t, 1);
                CHECK (sane (ro), "leadout not sane");
                CHECK (std::abs (std::fmod ((double) (ro.audio.size() - ro.vocalStart), bar)) < 1.0 || std::abs (std::fmod ((double) (ro.audio.size() - ro.vocalStart), bar) - bar) < 1.0,
                       "lead out style %d len %d: file must end on a bar line (%.3f bars)", st, ll, (ro.audio.size() - ro.vocalStart) / bar);
                double endE = 0;
                for (int i = ro.audio.size() - (int) (sr * 0.005); i < ro.audio.size(); ++i) endE = std::max (endE, (double) std::abs (ro.audio.ch[0][(size_t) i]));
                CHECK (endE < 1e-3, "lead out must end in silence (%.5f)", endE);
                // no gap right after the vocal, and the vocal itself is untouched
                int vEnd = 0;
                for (int i = base.size() - 1; i >= 0; --i) if (std::abs (base.ch[0][(size_t) i]) > base.peak() * 0.03f) { vEnd = i + 1; break; }
                double after = 0, d = 0;
                for (int i = vEnd; i < vEnd + (int) (spb / 4); ++i) after = std::max (after, (double) std::abs (ro.audio.ch[0][(size_t) i]));
                for (int i = 0; i < vEnd - (int) (sr * 0.002); ++i) d = std::max (d, (double) std::abs (ro.audio.ch[0][(size_t) i] - base.ch[0][(size_t) i]));
                CHECK (after > 0.02, "lead out style %d: gap after the vocal (%.4f)", st, after);
                CHECK (d < 1e-5, "lead out changed the vocal (%.5f)", d);
                if (ll == 1) std::printf ("  lead out %s 1 bar: %.2f bars total\n", st == 0 ? "swell" : (st == 1 ? "roll" : "both"), ro.audio.size() / bar);
            }
        {
            // Lead Out + Tail Out start together at the end of the vocal; with Lead In + Pre Stutter too
            Settings t = s;
            t.set ("leadout.on", 1); t.set ("leadout.length", 2); t.set ("tailout.on", 1); t.set ("tailout.length", 2);
            t.set ("leadin.on", 1); t.set ("prestutter.on", 1);
            auto rb = render (src, sr, bpm, t, 1);
            CHECK (sane (rb) && rb.vocalStart > 0 && std::abs (std::fmod ((double) (rb.audio.size() - rb.vocalStart), bar)) < 1.0, "lead in + pre stutter + lead out + tail out: bar aligned");
            std::printf ("  full front+back: %s\n", rb.summary.c_str());
        }
        // ---------- v1.5: OTT ----------
        {
            Settings t = Settings::defaults();
            auto r0 = render (src, sr, bpm, t, 1);
            t.set ("ott.depth", 100);
            CHECK (rmsDiff (render (src, sr, bpm, t, 1).audio, r0.audio) == 0.0, "OTT off changes nothing");
            t.set ("ott", 1); t.set ("ott.depth", 0);
            CHECK (rmsDiff (render (src, sr, bpm, t, 1).audio, r0.audio) < 1e-7, "OTT depth 0 changes nothing");
            // OTT lifts quiet details: test on a loud/quiet alternating signal
            Audio lq;
            lq.resize ((int) (spb * 8));
            for (int i = 0; i < lq.size(); ++i)
            {
                const bool loud = ((int) (i / (spb * 2))) % 2 == 0;   // 2 beats loud, 2 beats quiet
                lq.ch[0][(size_t) i] = lq.ch[1][(size_t) i] = (float) ((loud ? 0.7 : 0.02) * std::sin (2 * M_PI * 440.0 * i / sr));
            }
            Settings to = Settings::defaults();
            to.set ("trim.on", 0); to.set ("ott", 1); to.set ("ott.depth", 100);
            auto ro = render (lq, sr, bpm, to, 1), rd = render (lq, sr, bpm, Settings::defaults(), 1);
            auto rmsSeg = [&] (const Audio& o, double b0) { double e = 0; const int a0 = (int) (b0 * spb), w = (int) (spb * 0.6); for (int i = a0; i < a0 + w; ++i) e += std::pow (o.ch[0][(size_t) i], 2); return std::sqrt (e / w); };
            const double ratioDry = rmsSeg (rd.audio, 1.2) / rmsSeg (rd.audio, 3.2), ratioOtt = rmsSeg (ro.audio, 1.2) / rmsSeg (ro.audio, 3.2);
            std::printf ("  OTT loud/quiet ratio: dry %.1f dB -> OTT %.1f dB\n", 20 * std::log10 (ratioDry), 20 * std::log10 (ratioOtt));
            CHECK (sane (ro) && ratioOtt < ratioDry / 4.0, "OTT should squash the loud/quiet difference");
            to.set ("ott.depth", 50);
            CHECK (sane (render (lq, sr, bpm, to, 1)), "OTT 50%% sane");
            // a sharp first transient must not make the whole file quiet: overall loudness should go UP with OTT
            Settings tc = s;   // chop 1 bar
            tc.set ("overdrive.on", 1); tc.set ("delay.on", 1); tc.set ("autopan.on", 1); tc.set ("leadout.on", 1);
            auto rNo = render (src, sr, bpm, tc, 1);
            tc.set ("ott", 1); tc.set ("ott.depth", 100);
            auto rYes = render (src, sr, bpm, tc, 1);
            double eN = 0, eY = 0;
            for (int i = 0; i < rNo.audio.size(); ++i) eN += std::pow (rNo.audio.ch[0][(size_t) i], 2);
            for (int i = 0; i < rYes.audio.size(); ++i) eY += std::pow (rYes.audio.ch[0][(size_t) i], 2);
            const double gainDb = 10 * std::log10 (eY / eN);
            std::printf ("  OTT on a full chain: %+.1f dB louder overall, peak %.2f\n", gainDb, rYes.audio.peak());
            CHECK (sane (rYes) && gainDb > 1.0, "OTT should make the chain denser/louder, not quieter (%.1f dB)", gainDb);
            Settings all = s;
            for (auto& e : effects()) all.set (e.id + ".on", 1);
            all.set ("ott", 1);
            CHECK (sane (render (src, sr, bpm, all, 2)), "all 23 effects + OTT sane");
        }
        // ---------- v1.4: Overdrive / Delay / Auto Pan ----------
        {
            const Settings d = Settings::defaults();
            CHECK (d.get ("overdrive.freq") == 1960 && d.get ("overdrive.width") == 3.16 && d.get ("overdrive.drive") == 41 && d.get ("overdrive.tone") == 50
                   && d.get ("overdrive.dynamics") == 21 && d.get ("overdrive.mix") == 100, "overdrive defaults = screenshot");
            CHECK (d.geti ("delay.left") == 1 && d.geti ("delay.right") == 1 && d.geti ("delay.link") == 1 && d.get ("delay.offl") == 0 && d.get ("delay.feedback") == 50
                   && d.geti ("delay.filter") == 1 && d.get ("delay.freq") == 1060 && d.get ("delay.width") == 2.51 && d.geti ("delay.pingpong") == 0 && d.get ("delay.mix") == 25, "delay defaults = screenshot");
            CHECK (d.get ("autopan.amount") == 78.6 && d.geti ("autopan.rate") == 2 && d.get ("autopan.phase") == 0 && d.get ("autopan.offset") == 0
                   && d.get ("autopan.shape") == 36.5 && d.geti ("autopan.wave") == 2 && d.geti ("autopan.invert") == 1, "auto pan defaults = screenshot");

            // click source for echo timing
            Audio click;
            click.resize ((int) (spb * 2));
            for (int i = 0; i < (int) (sr * 0.003); ++i) click.ch[0][(size_t) i] = click.ch[1][(size_t) i] = (float) std::sin (2 * M_PI * 1000.0 * i / sr) * 0.8f;
            auto echoAt = [&] (const Audio& o, int c, int from, int to) {
                int best = -1; float bv = 0;
                for (int i = std::max (0, from); i < std::min (o.size(), to); ++i) if (std::abs (o.ch[c][(size_t) i]) > bv) { bv = std::abs (o.ch[c][(size_t) i]); best = i; }
                return std::make_pair (best, bv);
            };
            auto runDelay = [&] (std::function<void (Settings&)> fn) {
                Settings t = Settings::defaults();
                t.set ("trim.on", 0); t.set ("delay.on", 1); t.set ("delay.mix", 100);
                fn (t);
                return render (click, sr, bpm, t, 1);
            };
            const int eighth = (int) std::round (spb / 2);
            auto rd = runDelay ([] (Settings&) {});
            auto e1 = echoAt (rd.audio, 0, eighth - 200, eighth + 400), e2 = echoAt (rd.audio, 0, 2 * eighth - 200, 2 * eighth + 400);
            CHECK (std::abs (e1.first - eighth) < sr * 0.004 && std::abs (e2.first - 2 * eighth) < sr * 0.006 && e2.second < e1.second && e1.second > 0.05f,
                   "delay 2/16 echoes at 1/8 and 1/4 (got %d, %d; want %d)", e1.first, e2.first, eighth);
            // ring-out: (repeats until -60 dB) x 1/8, rounded up to whole beats, ends in silence
            const double reps = std::log (0.001) / std::log (0.5);
            const int wantRing = (int) std::round (std::ceil ((reps + 1.0) * eighth / spb - 1e-6) * spb);
            auto rr = runDelay ([] (Settings& t) { t.set ("delay.mix", 25); });
            double endE = 0;
            for (int i = rr.audio.size() - (int) (sr * 0.005); i < rr.audio.size(); ++i) endE = std::max (endE, (double) std::abs (rr.audio.ch[0][(size_t) i]));
            CHECK (std::abs (rr.audio.size() - (click.size() + wantRing)) <= 2 && endE < 1e-3, "delay rings out %.2f beats then silence (got %.2f, end %.5f)", wantRing / spb, (rr.audio.size() - click.size()) / spb, endE);
            std::printf ("  delay ring-out at 50%% feedback, 1/8: +%.0f beats\n", (rr.audio.size() - click.size()) / spb);
            // link off, right = 3/16; offset +10% on left
            auto ru = runDelay ([] (Settings& t) { t.set ("delay.link", 0); t.set ("delay.right", 2); t.set ("delay.offl", 10); });
            const int wantL = (int) std::round (eighth * 1.1), wantR = (int) std::round (spb / 4 * 3);
            auto eL = echoAt (ru.audio, 0, wantL - 300, wantL + 500), eR = echoAt (ru.audio, 1, wantR - 300, wantR + 500);
            CHECK (std::abs (eL.first - wantL) < sr * 0.004 && std::abs (eR.first - wantR) < sr * 0.004, "unlinked L 1/8+10%%, R 3/16 (got %d/%d, want %d/%d)", eL.first, eR.first, wantL, wantR);
            // ping pong: first echo left only, second echo right
            auto rp = runDelay ([] (Settings& t) { t.set ("delay.pingpong", 1); t.set ("delay.filter", 0); });
            auto p1L = echoAt (rp.audio, 0, eighth - 200, eighth + 400), p1R = echoAt (rp.audio, 1, eighth - 200, eighth + 400);
            auto p2R = echoAt (rp.audio, 1, 2 * eighth - 200, 2 * eighth + 400), p2L = echoAt (rp.audio, 0, 2 * eighth - 200, 2 * eighth + 400);
            CHECK (p1L.second > 0.1f && p1R.second < 0.01f && p2R.second > 0.05f && p2L.second < 0.01f, "ping pong bounces L then R");

            // Auto Pan on a steady tone
            Audio tone;
            tone.resize ((int) (spb * 4));
            for (int i = 0; i < tone.size(); ++i) tone.ch[0][(size_t) i] = tone.ch[1][(size_t) i] = (float) (0.5 * std::sin (2 * M_PI * 220.0 * i / sr));
            auto gainAt = [&] (const Audio& o, int c, double beat) {   // rms over 5 ms
                const int c0 = (int) (beat * spb), w = (int) (sr * 0.005);
                double e = 0;
                for (int i = c0; i < c0 + w; ++i) e += std::pow (o.ch[c][(size_t) i], 2);
                return std::sqrt (e / w) / (0.5 / std::sqrt (2.0));
            };
            Settings ta = Settings::defaults();
            ta.set ("trim.on", 0); ta.set ("autopan.on", 1);
            auto ra = render (tone, sr, bpm, ta, 1);
            double lr = 0;
            for (int i = 0; i < ra.audio.size(); ++i) lr = std::max (lr, (double) std::abs (ra.audio.ch[0][(size_t) i] - ra.audio.ch[1][(size_t) i]));
            const double gEarly = gainAt (ra.audio, 0, 1.05), gLate = gainAt (ra.audio, 0, 1.9), gNext = gainAt (ra.audio, 0, 2.05);
            CHECK (lr < 1e-6, "phase 0: left and right move together (tremolo)");
            CHECK (gEarly > gLate + 0.3 && std::abs (gNext - gEarly) < 0.05, "saw down + invert, 1/4: loud at each beat, quiet at its end (%.2f %.2f %.2f)", gEarly, gLate, gNext);
            CHECK (gLate > 1.0 - 0.786 - 0.02, "amount 78.6%% sets the floor (%.3f)", gLate);
            ta.set ("autopan.phase", 180);
            ra = render (tone, sr, bpm, ta, 1);
            CHECK (std::abs (gainAt (ra.audio, 0, 1.1) - gainAt (ra.audio, 1, 1.1)) > 0.3, "phase 180: real left/right panning");
            for (int wv = 0; wv < 4; ++wv) { ta.set ("autopan.wave", wv); CHECK (sane (render (tone, sr, bpm, ta, 1)), "auto pan wave %d", wv); }

            // Overdrive: level matched, actually distorts
            Settings to = Settings::defaults();
            to.set ("overdrive.on", 1);
            auto ro = render (src, sr, bpm, to, 1), rclean = render (src, sr, bpm, Settings::defaults(), 1);
            double e1o = 0, e2o = 0;
            for (int i = 0; i < ro.audio.size(); ++i) { e1o += std::pow (ro.audio.ch[0][(size_t) i], 2); e2o += std::pow (rclean.audio.ch[0][(size_t) i], 2); }
            const double ratioDb = 10.0 * std::log10 (e1o / e2o);
            CHECK (sane (ro) && std::abs (ratioDb) < 3.0 && rmsDiff (ro.audio, rclean.audio) > 0.02, "overdrive level-matched (%.1f dB) and distorting", ratioDb);
            for (int dd : { 0, 100 }) { to.set ("overdrive.drive", dd); to.set ("overdrive.dynamics", 100 - dd); CHECK (sane (render (src, sr, bpm, to, 1)), "overdrive extremes"); }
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
