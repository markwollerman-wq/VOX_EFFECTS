// VOX Effects (WOLLER) - offline render engine.
#include "VoxEngine.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <numeric>
#include <random>

namespace vox
{
namespace
{
constexpr double kPi = 3.14159265358979323846;
using cpx = std::complex<float>;

float Audio_peak (const Audio& a)
{
    float p = 0.0f;
    for (auto& c : a.ch)
        for (float x : c) p = std::max (p, std::abs (x));
    return p;
}

inline float sampleAt (const std::vector<float>& v, double pos)
{
    if (pos < 0.0) return 0.0f;
    const int i = (int) pos;
    if (i + 1 >= (int) v.size()) return i < (int) v.size() ? v[(size_t) i] : 0.0f;
    const float f = (float) (pos - i);
    return v[(size_t) i] + f * (v[(size_t) i + 1] - v[(size_t) i]);
}

void fadeEdges (std::vector<float>& v, int start, int len, int fadeIn, int fadeOut)
{
    fadeIn = std::min (fadeIn, len / 2);
    fadeOut = std::min (fadeOut, len / 2);
    for (int i = 0; i < fadeIn; ++i) v[(size_t) (start + i)] *= (float) i / (float) fadeIn;
    for (int i = 0; i < fadeOut; ++i) v[(size_t) (start + len - 1 - i)] *= (float) i / (float) fadeOut;
}

// ---------------------------------------------------------------- FFT
void fft (std::vector<cpx>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = 2.0 * kPi / (double) len * (inverse ? 1.0 : -1.0);
        const cpx wl ((float) std::cos (ang), (float) std::sin (ang));
        for (size_t i = 0; i < n; i += len)
        {
            cpx w (1.0f, 0.0f);
            for (size_t j = 0; j < len / 2; ++j)
            {
                const cpx u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    if (inverse)
        for (auto& x : a) x /= (float) n;
}

std::vector<float> hann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / n));
    return w;
}

// Short-time Fourier processing with overlap-add. frameFn edits the spectrum in place.
std::vector<float> stftProcess (const std::vector<float>& in, int N, int H, const std::function<void (std::vector<cpx>&)>& frameFn)
{
    const int len = (int) in.size();
    std::vector<float> out ((size_t) len + (size_t) N, 0.0f), norm ((size_t) len + (size_t) N, 0.0f);
    const auto w = hann (N);
    std::vector<cpx> buf ((size_t) N);
    for (int pos = -N; pos < len; pos += H)
    {
        for (int i = 0; i < N; ++i)
        {
            const int idx = pos + i;
            buf[(size_t) i] = cpx (idx >= 0 && idx < len ? in[(size_t) idx] * w[(size_t) i] : 0.0f, 0.0f);
        }
        fft (buf, false);
        frameFn (buf);
        fft (buf, true);
        for (int i = 0; i < N; ++i)
        {
            const int idx = pos + i;
            if (idx < 0 || idx >= len) continue;
            out[(size_t) idx] += buf[(size_t) i].real() * w[(size_t) i];
            norm[(size_t) idx] += w[(size_t) i] * w[(size_t) i];
        }
    }
    out.resize ((size_t) len);
    for (int i = 0; i < len; ++i) out[(size_t) i] = norm[(size_t) i] > 1e-3f ? out[(size_t) i] / norm[(size_t) i] : 0.0f;
    return out;
}

// ---------------------------------------------------------------- granular (pitch, stretch, freeze)
// For every output grain centred at time c, read the input around posFn(c) at playback speed rateFn(c).
std::vector<float> granular (const std::vector<float>& in, int outLen, int grain,
                             const std::function<double (double)>& posFn, const std::function<double (double)>& rateFn)
{
    grain = std::max (64, grain);
    const int hop = grain / 4;
    std::vector<float> out ((size_t) outLen, 0.0f), wsum ((size_t) outLen, 0.0f);
    const auto w = hann (grain);
    for (int g = -grain; g < outLen; g += hop)
    {
        const double c = g + grain * 0.5;
        const double rate = rateFn (c);
        const double inStart = posFn (c) - grain * 0.5 * rate;
        for (int i = 0; i < grain; ++i)
        {
            const int o = g + i;
            if (o < 0 || o >= outLen) continue;
            out[(size_t) o] += w[(size_t) i] * sampleAt (in, inStart + i * rate);
            wsum[(size_t) o] += w[(size_t) i];
        }
    }
    for (int i = 0; i < outLen; ++i) out[(size_t) i] = wsum[(size_t) i] > 0.05f ? out[(size_t) i] / wsum[(size_t) i] : 0.0f;
    return out;
}

// ---------------------------------------------------------------- filters / reverb
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set (bool highpass, double f, double q, double sr)
    {
        const double w0 = 2.0 * kPi * std::min (f, sr * 0.45) / sr, cw = std::cos (w0), al = std::sin (w0) / (2.0 * q);
        const double a0 = 1.0 + al;
        if (highpass) { b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2; }
        else          { b0 = (1 - cw) / 2; b1 = 1 - cw;    b2 = (1 - cw) / 2; }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 = -2 * cw / a0; a2 = (1 - al) / a0;
    }
    float process (float x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }
};

// Freeverb-style reverb (8 combs + 4 allpasses per side).
struct Reverb
{
    struct Comb { std::vector<float> buf; size_t i = 0; float store = 0; };
    struct Allp { std::vector<float> buf; size_t i = 0; };
    Comb comb[2][8];
    Allp ap[2][4];
    float feedback = 0.84f, damp = 0.2f;

    Reverb (double sr, double roomSize, double damping)
    {
        static const int ct[8] = { 1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617 };
        static const int at[4] = { 556, 441, 341, 225 };
        const double sc = sr / 44100.0;
        for (int c = 0; c < 2; ++c)
        {
            for (int k = 0; k < 8; ++k) comb[c][k].buf.assign ((size_t) ((ct[k] + c * 23) * sc), 0.0f);
            for (int k = 0; k < 4; ++k) ap[c][k].buf.assign ((size_t) ((at[k] + c * 23) * sc), 0.0f);
        }
        feedback = (float) (0.70 + 0.28 * std::clamp (roomSize, 0.0, 1.0));
        damp = (float) std::clamp (damping, 0.0, 1.0) * 0.4f;
    }
    float tick (int c, float x)
    {
        float out = 0.0f;
        const float in = x * 0.015f;
        for (auto& cb : comb[c])
        {
            const float y = cb.buf[cb.i];
            cb.store = y * (1.0f - damp) + cb.store * damp;
            cb.buf[cb.i] = in + cb.store * feedback;
            if (++cb.i >= cb.buf.size()) cb.i = 0;
            out += y;
        }
        for (auto& a : ap[c])
        {
            const float b = a.buf[a.i];
            a.buf[a.i] = out + b * 0.5f;
            out = b - out;
            if (++a.i >= a.buf.size()) a.i = 0;
        }
        return out;
    }
};

double divToSamples (int divIdx, double spb)   // 0:1/4 1:1/8 2:1/16 3:1/32
{
    static const double d[4] = { 1.0, 0.5, 0.25, 0.125 };
    return spb * d[std::clamp (divIdx, 0, 3)];
}

int stepIndexAt (const std::vector<Step>& steps, double t)
{
    if (steps.empty()) return -1;
    int lo = 0, hi = (int) steps.size() - 1;
    while (lo < hi)
    {
        const int mid = (lo + hi + 1) / 2;
        if (steps[(size_t) mid].start <= t) lo = mid; else hi = mid - 1;
    }
    return lo;
}

std::vector<int> shuffledOrder (int n, double amount, std::mt19937& rng)
{
    std::vector<int> order ((size_t) n);
    std::iota (order.begin(), order.end(), 0);
    if (n < 2 || amount <= 0.0) return order;
    std::uniform_real_distribution<double> u (0.0, 1.0);
    for (int attempt = 0; attempt < 12; ++attempt)
    {
        for (int i = n - 1; i > 0; --i)
            if (u (rng) < amount)
                std::swap (order[(size_t) i], order[(size_t) std::uniform_int_distribution<int> (0, i) (rng)]);
        bool changed = false;
        for (int i = 0; i < n; ++i) changed |= order[(size_t) i] != i;
        if (changed) break;
    }
    return order;
}

int firstLoud (const Audio& a, float rel)
{
    const float thr = a.peak() * rel;
    for (int i = 0; i < a.size(); ++i)
        if (std::abs (a.ch[0][(size_t) i]) >= thr || std::abs (a.ch[1][(size_t) i]) >= thr) return i;
    return 0;
}

// Pitch shift that keeps length; semitones may change over time (per step).
void pitchShift (Audio& a, double sr, const std::function<double (double)>& semisAt)
{
    const int grain = (int) (sr * 0.040);
    for (auto& c : a.ch)
        c = granular (c, (int) c.size(), grain, [] (double t) { return t; },
                      [&] (double t) { return std::pow (2.0, semisAt (t) / 12.0); });
}
} // namespace

float Audio::peak() const { return Audio_peak (*this); }

void findTrim (const Audio& a, double sr, double sensDb, bool doStart, bool doEnd, int& start, int& end)
{
    start = 0;
    end = a.size();
    if (a.size() == 0) return;
    const int win = std::max (16, (int) (sr * 0.005));
    const int nWin = (a.size() + win - 1) / win;
    std::vector<float> rms ((size_t) nWin, 0.0f);
    float maxRms = 0.0f;
    for (int w = 0; w < nWin; ++w)
    {
        double sum = 0;
        int cnt = 0;
        for (int i = w * win; i < std::min (a.size(), (w + 1) * win); ++i, ++cnt)
            sum += 0.5 * (a.ch[0][(size_t) i] * a.ch[0][(size_t) i] + a.ch[1][(size_t) i] * a.ch[1][(size_t) i]);
        rms[(size_t) w] = (float) std::sqrt (sum / std::max (1, cnt));
        maxRms = std::max (maxRms, rms[(size_t) w]);
    }
    if (maxRms <= 0.0f) return;
    const float thr = maxRms * (float) std::pow (10.0, sensDb / 20.0);
    int first = -1, last = -1;
    for (int w = 0; w < nWin; ++w)
        if (rms[(size_t) w] >= thr) { if (first < 0) first = w; last = w; }
    if (first < 0) return;
    if (doStart)
    {
        // step back to the exact sample where the sound rises, minus a 2 ms safety margin
        int s = first * win;
        const float sthr = thr * 0.5f;
        const int from = std::max (0, s - win);
        for (int i = from; i < s + win && i < a.size(); ++i)
            if (std::abs (a.ch[0][(size_t) i]) >= sthr || std::abs (a.ch[1][(size_t) i]) >= sthr) { s = i; break; }
        start = std::max (0, s - (int) (sr * 0.002));
    }
    if (doEnd) end = std::min (a.size(), (last + 1) * win + (int) (sr * 0.030));
    if (end <= start) { start = 0; end = a.size(); }
}

RenderResult render (const Audio& source, double sr, double bpm, const Settings& s, uint32_t seed)
{
    RenderResult R;
    R.sampleRate = sr;
    R.bpm = bpm = std::clamp (bpm, 40.0, 300.0);
    if (source.size() < 16) return R;

    std::mt19937 rng (seed);
    std::uniform_real_distribution<double> uni (0.0, 1.0);
    const double spb = sr * 60.0 / bpm, bar = spb * 4.0;
    const int fadeShort = std::max (8, (int) (sr * 0.0015));
    std::vector<std::string> tags;

    // ---------------- 1. TRIM (on the root sample) ----------------
    const bool leadOn = s.on ("leadin");
    int ts = 0, te = source.size();
    if (s.on ("trim"))
        findTrim (source, sr, s.get ("trim.sens"), s.geti ("trim.start") == 1 || leadOn, s.geti ("trim.end") == 1, ts, te);
    else if (leadOn)
    {
        int dummyEnd;
        findTrim (source, sr, -45.0, true, false, ts, dummyEnd);
    }
    R.trimStart = ts;
    R.trimEnd = te;
    Audio a;
    a.resize (te - ts);
    for (int c = 0; c < 2; ++c) std::copy (source.ch[c].begin() + ts, source.ch[c].begin() + te, a.ch[c].begin());
    if (s.on ("trim"))
    {
        const int fo = (int) (sr * s.get ("trim.fade") / 1000.0);
        for (auto& c : a.ch) fadeEdges (c, 0, a.size(), (int) (sr * 0.0005), fo);
    }
    const int L = a.size();

    // ---------------- target length ----------------
    const int lenIdx = std::clamp (s.geti ("length"), 0, 5);
    static const double lenBars[6] = { 0.0, 0.5, 1.0, 2.0, 4.0, 8.0 };
    const bool chopOn = s.on ("chop");
    const int divIdx = s.geti ("chop.div");
    const double div = divToSamples (divIdx, spb);
    static const int divDen[4] = { 4, 8, 16, 32 };

    double target;
    if (lenIdx == 0)
        target = (chopOn ? std::max (1.0, std::round (L / spb)) : std::max (1.0, std::ceil (L / spb - 0.15))) * spb;  // a short tail past the beat is faded off
    else
    {
        target = lenBars[lenIdx] * bar;
        if (! chopOn && L > target) target = std::ceil (L / bar - 0.04) * bar;  // never cut a vocal short
    }

    // ---------------- 2+3. CHOP + SHUFFLE ----------------
    std::vector<Step> steps;
    const bool shufOn = s.on ("shuffle");
    const double shufAmt = s.get ("shuffle.amount") / 100.0;
    {
        const int N = std::max (1, (int) std::round (L / div));
        const int T = std::max (1, (int) std::round (target / div));
        Audio out;
        out.resize ((int) std::round (T * div));
        if (chopOn || shufOn)
        {
            const int nSlices = chopOn ? N : std::max (1, (int) std::ceil (L / div - 0.01));
            const auto order = shuffledOrder (nSlices, shufOn ? shufAmt : 0.0, rng);
            std::vector<int> counts ((size_t) nSlices, 1);
            if (chopOn)
            {
                if (T >= nSlices)
                    for (int i = 0; i < nSlices; ++i) counts[(size_t) i] = T / nSlices + (i < T % nSlices ? 1 : 0);
                else
                    for (int i = 0; i < nSlices; ++i) counts[(size_t) i] = i < T ? 1 : 0;
            }
            int k = 0;
            for (int oi = 0; oi < nSlices; ++oi)
            {
                const int slice = order[(size_t) oi];
                for (int r = 0; r < counts[(size_t) oi]; ++r, ++k)
                {
                    const int st = (int) std::round (k * div), en = std::min (out.size(), (int) std::round ((k + 1) * div));
                    if (st >= en) continue;
                    const int src = (int) std::round (slice * div);
                    for (int c = 0; c < 2; ++c)
                    {
                        for (int i = 0; i < en - st; ++i)
                            out.ch[c][(size_t) (st + i)] = src + i < L ? a.ch[c][(size_t) (src + i)] : 0.0f;
                        fadeEdges (out.ch[c], st, en - st, (r == 0 && slice == 0) ? 0 : fadeShort, fadeShort);
                    }
                    steps.push_back ({ st, en - st, slice, r });
                }
            }
            if (chopOn)
            {
                const double beatsOut = T * div / spb;
                char buf[160];
                const std::string lenTxt = beatsOut >= 4.0 ? (std::fmod (beatsOut, 4.0) < 0.01 ? std::to_string ((int) (beatsOut / 4.0)) + (beatsOut / 4.0 > 1.01 ? " bars" : " bar") : std::to_string ((int) beatsOut) + " beats")
                                                           : (std::abs (beatsOut - 2.0) < 0.01 ? "1/2 bar" : (std::abs (beatsOut - 1.0) < 0.01 ? "1 beat" : std::to_string (beatsOut).substr (0, 4) + " beats"));
                const int minC = *std::min_element (counts.begin(), counts.end()), maxC = *std::max_element (counts.begin(), counts.end());
                if (minC == maxC)
                    std::snprintf (buf, sizeof (buf), "%d slices x %d = %s", nSlices, minC, lenTxt.c_str());
                else
                    std::snprintf (buf, sizeof (buf), "%d slices x %d-%d = %s", nSlices, minC, maxC, lenTxt.c_str());
                R.summary = buf;
                tags.push_back ("chop" + std::to_string (divDen[divIdx]));
            }
            if (shufOn) tags.push_back ("shuffle");
        }
        else
        {
            out.resize ((int) std::round (target));
            for (int c = 0; c < 2; ++c)
            {
                std::copy (a.ch[c].begin(), a.ch[c].begin() + std::min (L, out.size()), out.ch[c].begin());
                if (L > out.size()) fadeEdges (out.ch[c], 0, out.size(), 0, (int) (sr * 0.015));
            }
            for (int k = 0; k * div < out.size(); ++k)
            {
                const int st = (int) std::round (k * div);
                steps.push_back ({ st, std::min (out.size(), (int) std::round ((k + 1) * div)) - st, k, 0 });
            }
        }
        a = std::move (out);
    }

    // ---------------- 4. HALF / DOUBLE ----------------
    if (s.on ("halfdbl"))
    {
        const bool half = s.geti ("halfdbl.mode") == 0, tape = s.geti ("halfdbl.style") == 1;
        const double speed = half ? 0.5 : 2.0;
        const int n = a.size(), outLen = half ? n * 2 : n;
        for (auto& c : a.ch)
        {
            std::vector<float> o;
            const int stretchedLen = half ? n * 2 : n / 2;
            if (tape)
            {
                o.assign ((size_t) stretchedLen, 0.0f);
                for (int i = 0; i < stretchedLen; ++i) o[(size_t) i] = sampleAt (c, i * speed);
            }
            else
                o = granular (c, stretchedLen, (int) (sr * 0.050), [speed] (double t) { return t * speed; }, [] (double) { return 1.0; });
            if (! half)   // double speed plays the pattern twice to keep the length
            {
                o.resize ((size_t) outLen, 0.0f);
                for (int i = stretchedLen; i < outLen; ++i) o[(size_t) i] = o[(size_t) (i - stretchedLen)];
            }
            c = std::move (o);
        }
        std::vector<Step> ns;
        if (half)
            for (auto st : steps) ns.push_back ({ st.start * 2, st.len * 2, st.slice, st.rep });
        else
            for (int pass = 0; pass < 2; ++pass)
                for (auto st : steps) ns.push_back ({ st.start / 2 + pass * (n / 2), std::max (1, st.len / 2), st.slice, st.rep });
        steps = ns;
        tags.push_back (half ? "half" : "double");
    }

    // ---------------- 5. REVERSE ----------------
    if (s.on ("reverse"))
    {
        if (s.geti ("reverse.what") == 1)
            for (auto& c : a.ch) std::reverse (c.begin(), c.end());
        else
            for (auto& st : steps)
                for (auto& c : a.ch)
                {
                    const int en = std::min ((int) c.size(), st.start + st.len);
                    std::reverse (c.begin() + st.start, c.begin() + en);
                    fadeEdges (c, st.start, en - st.start, fadeShort, fadeShort);
                }
        tags.push_back ("reverse");
    }

    // ---------------- 6. FREEZE ----------------
    if (s.on ("freeze"))
    {
        const int n = a.size(), grain = (int) (sr * s.get ("freeze.grain") / 1000.0);
        // find a loud spot near the chosen position
        int pos = (int) (s.get ("freeze.pos") / 100.0 * std::max (1, std::min (n, (int) std::round (target)) - grain));
        const float pk = a.peak();
        for (int tries = 0, best = pos; tries < 2; ++tries)
        {
            float bestE = -1.0f;
            const int win = grain, range = (int) sr / 2;
            for (int p = std::max (0, pos - range); p < std::min (n - win, pos + range); p += win / 4)
            {
                float e = 0;
                for (int i = 0; i < win; i += 16) e += std::abs (a.ch[0][(size_t) (p + i)]);
                const float penalty = 1.0f - 0.5f * std::abs (p - pos) / (float) range;
                if (e * penalty > bestE) { bestE = e * penalty; best = p + win / 2; }
            }
            pos = best;
            (void) pk;
            break;
        }
        const double mix = s.get ("freeze.mix") / 100.0;
        std::uniform_real_distribution<double> jit (-0.25, 0.25);
        std::vector<double> jitter (4096);
        for (auto& j : jitter) j = jit (rng) * grain;
        for (auto& c : a.ch)
        {
            auto fr = granular (c, n, grain, [&] (double t) { return pos + jitter[(size_t) ((int) (t / (grain / 4.0)) & 4095)]; }, [] (double) { return 1.0; });
            fadeEdges (fr, 0, n, (int) (sr * 0.03), (int) (sr * 0.05));
            for (int i = 0; i < n; ++i) c[(size_t) i] = (float) (c[(size_t) i] * (1.0 - mix) + fr[(size_t) i] * mix);
        }
        tags.push_back ("freeze");
    }

    // ---------------- 7. PITCH ----------------
    if (s.on ("pitch"))
    {
        const double semis = std::round (s.get ("pitch.semis")), step = std::round (s.get ("pitch.step"));
        if (semis != 0.0 || step != 0.0)
        {
            const bool useStep = chopOn && step != 0.0;
            pitchShift (a, sr, [&] (double t) {
                if (! useStep) return semis;
                const int si = stepIndexAt (steps, t);
                return semis + step * (si >= 0 ? steps[(size_t) si].rep : 0);
            });
        }
        char b[32];
        std::snprintf (b, sizeof (b), "pitch%+d", (int) semis);
        tags.push_back (b);
    }

    // ---------------- 8. FORMANT ----------------
    if (s.on ("formant"))
    {
        const double f = std::pow (2.0, s.get ("formant.amount") / 12.0);
        const int N = sr > 50000.0 ? 2048 : 1024, H = N / 4, lifter = std::max (8, N / 40);
        for (auto& c : a.ch)
            c = stftProcess (c, N, H, [&] (std::vector<cpx>& X) {
                const int half = N / 2;
                std::vector<cpx> cep ((size_t) N);
                std::vector<float> logMag ((size_t) N);
                for (int k = 0; k < N; ++k)
                {
                    logMag[(size_t) k] = std::log (std::abs (X[(size_t) k]) + 1e-6f);
                    cep[(size_t) k] = cpx (logMag[(size_t) k], 0.0f);
                }
                fft (cep, true);
                for (int k = lifter; k <= N - lifter; ++k) cep[(size_t) k] = 0.0f;
                fft (cep, false);
                std::vector<float> env ((size_t) half + 1);
                for (int k = 0; k <= half; ++k) env[(size_t) k] = cep[(size_t) k].real();
                for (int k = 0; k <= half; ++k)
                {
                    const double srcK = k / f;
                    const int k0 = (int) srcK;
                    const float fr = (float) (srcK - k0);
                    const float newEnv = k0 + 1 <= half ? env[(size_t) k0] + fr * (env[(size_t) k0 + 1] - env[(size_t) k0]) : env[(size_t) half] - 4.0f;
                    const float gain = std::exp (std::clamp (newEnv - env[(size_t) k], -8.0f, 4.0f));
                    X[(size_t) k] *= gain;
                    if (k > 0 && k < half) X[(size_t) (N - k)] = std::conj (X[(size_t) k]);
                }
            });
        tags.push_back ("formant");
    }

    // ---------------- 9. HARMONY ----------------
    if (s.on ("harmony"))
    {
        static const std::vector<std::vector<double>> layerSets = { { 12 }, { -12 }, { 7 }, { 12, -12 }, { 12, -12, 7 } };
        const auto& layers = layerSets[(size_t) std::clamp (s.geti ("harmony.layers"), 0, 4)];
        const double mix = s.get ("harmony.mix") / 100.0;
        Audio wet;
        wet.resize (a.size());
        for (size_t li = 0; li < layers.size(); ++li)
        {
            Audio lay = a;
            const double st = layers[li];
            pitchShift (lay, sr, [st] (double) { return st; });
            const float gl = li % 2 == 0 ? 0.85f : 0.55f, gr = li % 2 == 0 ? 0.55f : 0.85f;
            const int delay = (int) (sr * 0.008 * (li + 1));   // tiny offsets widen the layers
            for (int i = 0; i < a.size(); ++i)
            {
                const int j = i - delay;
                if (j < 0) continue;
                wet.ch[0][(size_t) i] += gl * lay.ch[0][(size_t) j] / (float) layers.size();
                wet.ch[1][(size_t) i] += gr * lay.ch[1][(size_t) j] / (float) layers.size();
            }
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < a.size(); ++i) a.ch[c][(size_t) i] = (float) (a.ch[c][(size_t) i] + mix * 1.2 * wet.ch[c][(size_t) i]);
        tags.push_back ("harmony");
    }

    // ---------------- 10. STUTTER ----------------
    if (s.on ("stutter"))
    {
        static const double rateDiv[3] = { 0.125, 0.0625, 0.03125 };   // in beats: 1/32, 1/64, 1/128
        const int seg = std::max (32, (int) (spb * rateDiv[std::clamp (s.geti ("stutter.rate"), 0, 2)]));
        const double amt = s.get ("stutter.amount") / 100.0;
        const bool ramp = s.geti ("stutter.ramp") == 1;
        const int n = a.size();
        const int rampLen = ramp ? (int) std::min (spb, n * 0.5) : 0;
        const int rampStart = n - rampLen;
        const Audio src = a;
        auto repeatChunk = [&] (int dst, int len, int from, int segLen) {
            for (int p = 0; p < len; p += segLen)
            {
                const int l = std::min (segLen, len - p);
                for (int c = 0; c < 2; ++c)
                {
                    for (int i = 0; i < l; ++i)
                        a.ch[c][(size_t) (dst + p + i)] = from + i < n ? src.ch[c][(size_t) (from + i)] : 0.0f;
                    fadeEdges (a.ch[c], dst + p, l, std::min (fadeShort, l / 4), std::min (fadeShort, l / 4));
                }
            }
        };
        for (auto& st : steps)
        {
            if (st.start + st.len > rampStart || uni (rng) >= amt) continue;
            repeatChunk (st.start, st.len, st.start, std::min (seg, std::max (16, st.len / 2)));
        }
        if (ramp && rampLen > 0)
        {
            // stutter roll: the same chunk repeats faster and faster into the end
            const double startSeg = spb / 4.0, endSeg = spb / 32.0;
            int p = rampStart;
            while (p < n)
            {
                const double x = (double) (p - rampStart) / rampLen;
                const int segLen = std::max (16, (int) (startSeg * std::pow (endSeg / startSeg, x)));
                const int l = std::min (segLen, n - p);
                for (int c = 0; c < 2; ++c)
                {
                    for (int i = 0; i < l; ++i) a.ch[c][(size_t) (p + i)] = src.ch[c][(size_t) (rampStart + i)];
                    fadeEdges (a.ch[c], p, l, std::min (fadeShort, l / 4), std::min (fadeShort, l / 4));
                }
                p += l;
            }
        }
        tags.push_back ("stutter");
    }

    // ---------------- 11. GATE ----------------
    if (s.on ("gate"))
    {
        static const char* pats[6] = { "x.x.x.x.x.x.x.x.", "xxxxxxxxxxxxxxxx", ".x.x.x.x.x.x.x.x",
                                       "x.xx.xx.x.xx.xx.", "xx.x.xx.xx.x.x.x", "x..x..x..x..x.x." };
        const int pi = std::clamp (s.geti ("gate.pattern"), 0, 5);
        const double depth = s.get ("gate.depth") / 100.0, sixteenth = spb / 4.0;
        const double coef = std::exp (-1.0 / (sr * 0.002));
        double g = 1.0;
        for (int i = 0; i < a.size(); ++i)
        {
            const double pos = i / sixteenth;
            const int stepI = (int) pos % 16;
            bool open = pats[pi][stepI] == 'x';
            if (pi == 1) open = (pos - std::floor (pos)) < 0.6;   // 16ths: short open per 16th
            const double tgt = open ? 1.0 : 1.0 - depth;
            g = tgt + (g - tgt) * coef;
            a.ch[0][(size_t) i] *= (float) g;
            a.ch[1][(size_t) i] *= (float) g;
        }
        tags.push_back ("gate");
    }

    // ---------------- 12. ROBOT ----------------
    if (s.on ("robot"))
    {
        const int H = std::max (32, (int) (sr / std::clamp (s.get ("robot.tone"), 30.0, 400.0)));
        int N = 256;
        while (N < H * 4 && N < 8192) N *= 2;
        const double mix = s.get ("robot.mix") / 100.0;
        for (auto& c : a.ch)
        {
            auto rb = stftProcess (c, N, H, [&] (std::vector<cpx>& X) {
                for (int k = 0; k < N; ++k)
                {
                    const float m = std::abs (X[(size_t) k]);
                    X[(size_t) k] = cpx ((k & 1) ? -m : m, 0.0f);   // zero phase, centred in the frame
                }
            });
            // robotisation loses some level; match loudness roughly
            double e1 = 1e-9, e2 = 1e-9;
            for (size_t i = 0; i < c.size(); ++i) { e1 += c[i] * c[i]; e2 += rb[i] * rb[i]; }
            const float gm = (float) std::min (4.0, std::sqrt (e1 / e2));
            for (size_t i = 0; i < c.size(); ++i) c[i] = (float) (c[i] * (1.0 - mix) + rb[i] * gm * mix);
        }
        tags.push_back ("robot");
    }

    // ---------------- 13. SHATTER ----------------
    if (s.on ("shatter"))
    {
        const double amt = s.get ("shatter.amount") / 100.0, crush = s.get ("shatter.crush") / 100.0;
        const double space = s.get ("shatter.space") / 100.0, mix = s.get ("shatter.mix") / 100.0;
        const Audio dry = a;
        const double drive = std::pow (10.0, (3.0 + amt * 33.0) / 20.0);
        const double bits = 16.0 - crush * 12.0, q = std::pow (2.0, bits - 1.0);
        const int hold = 1 + (int) std::round (crush * crush * 10.0 * sr / 44100.0);
        const int n = a.size();
        double eIn = 1e-9, eOut = 1e-9;
        for (int c = 0; c < 2; ++c)
        {
            Biquad pre, hp1, hp2, lp1;
            pre.set (true, 120.0, 0.7, sr);
            hp1.set (true, 300.0 + amt * 600.0, 0.8, sr);
            hp2.set (true, 300.0 + amt * 600.0, 0.8, sr);
            lp1.set (false, 7500.0 - amt * 3500.0, 0.9, sr);
            float held = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float x = pre.process (a.ch[c][(size_t) i]);
                eIn += x * x;
                x = (float) (std::tanh (x * drive + 0.25) - std::tanh (0.25));   // asymmetric = grittier
                if (i % hold == 0) held = (float) (std::round (x * q) / q);
                x = held;
                x = lp1.process (hp2.process (hp1.process (x)));
                eOut += x * x;
                a.ch[c][(size_t) i] = x;
            }
        }
        const float comp = (float) std::clamp (std::sqrt (eIn / eOut) * 1.4, 0.05, 8.0);
        for (auto& c : a.ch)
            for (auto& x : c) x *= comp;
        if (space > 0.001)
        {
            Reverb rv (sr, 0.55 + 0.45 * space, 0.3);
            const int dly = (int) (spb * 0.75);   // dotted 8th slap
            const float fb = (float) (0.25 + 0.3 * space);
            std::vector<float> dl[2] = { std::vector<float> ((size_t) dly, 0.0f), std::vector<float> ((size_t) dly, 0.0f) };
            for (int i = 0; i < n; ++i)
            {
                const float in0 = a.ch[0][(size_t) i], in1 = a.ch[1][(size_t) i];
                const size_t di = (size_t) (i % dly);
                const float d0 = dl[0][di], d1 = dl[1][di];
                dl[0][di] = in0 + d1 * fb;   // ping-pong
                dl[1][di] = in1 + d0 * fb;
                const float r0 = rv.tick (0, in0 + in1), r1 = rv.tick (1, in0 + in1);
                a.ch[0][(size_t) i] = (float) (in0 + space * (0.9 * r0 + 0.35 * d0));
                a.ch[1][(size_t) i] = (float) (in1 + space * (0.9 * r1 + 0.35 * d1));
            }
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                a.ch[c][(size_t) i] = (float) (dry.ch[c][(size_t) i] * (1.0 - mix) + a.ch[c][(size_t) i] * mix);
        tags.push_back ("shatter");
    }

    // ---------------- 14. LEAD IN ----------------
    int vocalStart = 0, leadBars = 0;
    if (leadOn)
    {
        static const double leadLens[3] = { 0.5, 1.0, 2.0 };
        static const double srcSizes[4] = { 0.125, 0.25, 0.5, 1.0 };   // in beats
        const double barsLead = leadLens[std::clamp (s.geti ("leadin.length"), 0, 2)];
        const int style = s.geti ("leadin.style");   // 0 swell, 1 roll, 2 both
        const int leadLen = (int) std::round (barsLead * bar);
        leadBars = (int) std::ceil (barsLead);
        const int prefix = (int) std::round (leadBars * bar);
        const int onset = firstLoud (a, 0.03f);
        const int chunkLen = std::max (1, std::min (a.size() - onset, std::max (64, (int) (spb * srcSizes[std::clamp (s.geti ("leadin.source"), 0, 3)]))));
        const double curve = 1.0 + s.get ("leadin.curve") / 100.0 * 4.0;
        const float vocalPeak = std::max (0.05f, a.peak());
        Audio lead;
        lead.resize (leadLen);

        if (style == 0 || style == 2)
        {
            Reverb rv (sr, 0.80 + 0.199 * s.get ("leadin.size") / 100.0, 0.15);
            Audio sw;
            sw.resize (leadLen);
            for (int i = 0; i < leadLen; ++i)
            {
                float x0 = 0.0f, x1 = 0.0f;
                if (i < chunkLen)
                {
                    const float w = (float) std::sin (kPi * i / chunkLen);   // smooth the grabbed chunk
                    x0 = a.ch[0][(size_t) (onset + i)] * w;
                    x1 = a.ch[1][(size_t) (onset + i)] * w;
                }
                const float m = 0.5f * (x0 + x1);
                sw.ch[0][(size_t) i] = rv.tick (0, m) + 0.3f * x0;
                sw.ch[1][(size_t) i] = rv.tick (1, m) + 0.3f * x1;
            }
            for (auto& c : sw.ch) std::reverse (c.begin(), c.end());
            for (int i = 0; i < leadLen; ++i)
            {
                const float env = (float) std::pow ((double) i / leadLen, curve);
                sw.ch[0][(size_t) i] *= env;
                sw.ch[1][(size_t) i] *= env;
            }
            const float g = 0.9f * vocalPeak / std::max (1e-6f, sw.peak()) * (style == 2 ? 0.8f : 1.0f);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < leadLen; ++i) lead.ch[c][(size_t) i] += sw.ch[c][(size_t) i] * g;
        }
        if (style == 1 || style == 2)
        {
            // drum-roll style: 4 sections, each twice as fast as the one before
            const double secs[4] = { barsLead >= 1.0 ? 0.5 : 0.25, barsLead >= 1.0 ? 0.25 : 0.125, barsLead >= 1.0 ? 0.125 : 0.0625, 0.0625 };
            const float chunkPk = std::max (1e-4f, [&] { float p = 0; for (int i = 0; i < chunkLen; ++i) p = std::max (p, std::abs (a.ch[0][(size_t) (onset + i)])); return p; }());
            const float g = 0.8f * vocalPeak / chunkPk * (style == 2 ? 0.85f : 1.0f);
            for (int sec = 0; sec < 4; ++sec)
            {
                const int secStart = (int) std::round (leadLen * sec / 4.0), secEnd = (int) std::round (leadLen * (sec + 1) / 4.0);
                const int interval = std::max (16, (int) (spb * secs[sec]));
                for (int p = secStart; p < secEnd; p += interval)
                {
                    const int l = std::min ({ interval, chunkLen, secEnd - p });
                    const float env = (float) (0.12 + 0.88 * std::pow ((double) p / leadLen, curve * 0.6));
                    for (int c = 0; c < 2; ++c)
                    {
                        std::vector<float> hit ((size_t) l);
                        for (int i = 0; i < l; ++i) hit[(size_t) i] = a.ch[c][(size_t) (onset + i)];
                        fadeEdges (hit, 0, l, 0, std::min (fadeShort * 2, l / 3));
                        for (int i = 0; i < l; ++i) lead.ch[c][(size_t) (p + i)] += hit[(size_t) i] * g * env;
                    }
                }
            }
        }
        // tiny fade so the lead-in flows straight into the transient with no click
        for (auto& c : lead.ch) fadeEdges (c, 0, leadLen, (int) (sr * 0.01), (int) (sr * 0.002));

        Audio out;
        out.resize (prefix + a.size());
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < leadLen; ++i) out.ch[c][(size_t) (prefix - leadLen + i)] = lead.ch[c][(size_t) i];
            for (int i = 0; i < a.size(); ++i) out.ch[c][(size_t) (prefix + i)] += a.ch[c][(size_t) i];
        }
        a = std::move (out);
        vocalStart = prefix;
        tags.push_back ("leadin");
    }

    // ---------------- 15. TAPE STOP ----------------
    if (s.on ("tapestop"))
    {
        static const double lens[4] = { 0.5, 1.0, 2.0, 4.0 };
        const int vocalLen = a.size() - vocalStart;
        const int Ls = std::min (vocalLen, (int) (spb * lens[std::clamp (s.geti ("tapestop.length"), 0, 3)]));
        const double p = 0.5 + s.get ("tapestop.curve") / 100.0 * 2.5;
        const int rs = a.size() - Ls;
        const Audio src = a;
        double pos = 0.0;
        for (int t = 0; t < Ls; ++t)
        {
            const double speed = std::pow (1.0 - (double) t / Ls, p);
            for (int c = 0; c < 2; ++c) a.ch[c][(size_t) (rs + t)] = sampleAt (src.ch[c], rs + pos);
            pos += speed;
        }
        for (auto& c : a.ch) fadeEdges (c, rs, Ls, 0, (int) (sr * 0.005));
        tags.push_back ("tapestop");
    }

    // ---------------- safety: no NaNs, no clipping ----------------
    for (auto& c : a.ch)
        for (auto& x : c)
            if (! std::isfinite (x)) x = 0.0f;
    const float pk = a.peak();
    if (pk > 0.98f)
        for (auto& c : a.ch)
            for (auto& x : c) x *= 0.95f / pk;

    if (R.summary.empty())
    {
        const double beats = (a.size() - vocalStart) / spb;
        char buf[64];
        if (std::fmod (beats, 4.0) < 0.01 && beats >= 4.0)
            std::snprintf (buf, sizeof (buf), "%d bar%s", (int) std::round (beats / 4.0), beats > 4.01 ? "s" : "");
        else
            std::snprintf (buf, sizeof (buf), "%.4g beat%s", beats, std::abs (beats - 1.0) < 0.01 ? "" : "s");
        R.summary = buf;
    }
    if (leadOn) R.summary += " + lead in, vocal at bar " + std::to_string (leadBars + 1);

    for (size_t i = 0; i < tags.size(); ++i) R.tag += (i ? "-" : "") + tags[i];
    if (R.tag.empty()) R.tag = "trim";
    R.audio = std::move (a);
    R.vocalStart = vocalStart;
    R.leadBars = leadBars;
    R.ok = true;
    return R;
}
} // namespace vox
