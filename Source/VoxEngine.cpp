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
    void setShelf (bool high, double f, double gainDb, double sr)   // low / high shelf EQ
    {
        const double A = std::pow (10.0, gainDb / 40.0), w0 = 2.0 * kPi * std::min (f, sr * 0.45) / sr, cw = std::cos (w0), sw = std::sin (w0);
        const double al = sw / 2.0 * std::sqrt (2.0), sa = 2.0 * std::sqrt (A) * al;
        double a0;
        if (! high)
        {
            b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sa;
        }
        else
        {
            b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sa;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
    void setPeak (double f, double q, double gainDb, double sr)   // bell EQ boost/cut
    {
        const double A = std::pow (10.0, gainDb / 40.0), w0 = 2.0 * kPi * std::min (f, sr * 0.45) / sr, al = std::sin (w0) / (2.0 * q), cw = std::cos (w0);
        const double a0 = 1.0 + al / A;
        b0 = (1.0 + al * A) / a0; b1 = -2.0 * cw / a0; b2 = (1.0 - al * A) / a0; a1 = -2.0 * cw / a0; a2 = (1.0 - al / A) / a0;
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
// WSOLA time-stretch (keeps pitch). Each new grain is nudged (within +/-6 ms) to the spot whose waveform best
// lines up with the previous grain, so the result stays smooth instead of grainy. Works on both channels with
// the same grain positions so the stereo image doesn't smear. stretch = output length / input length.
Audio wsola (const Audio& in, double sr, double stretch, double grainSec = 0.030)
{
    const int N = std::max (128, ((int) (sr * grainSec)) & ~1), Ho = N / 2, tol = std::max (8, (int) (sr * 0.006));
    const int pad = N;
    const int nIn = in.size() + 2 * pad;
    std::vector<float> x[2], mono ((size_t) nIn, 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        x[c].assign ((size_t) nIn, 0.0f);
        std::copy (in.ch[c].begin(), in.ch[c].end(), x[c].begin() + pad);
    }
    for (int i = 0; i < nIn; ++i) mono[(size_t) i] = 0.5f * (x[0][(size_t) i] + x[1][(size_t) i]);
    const int outFull = (int) std::round (nIn * stretch);
    std::vector<float> y[2] = { std::vector<float> ((size_t) outFull + N, 0.0f), std::vector<float> ((size_t) outFull + N, 0.0f) };
    std::vector<float> w ((size_t) N);
    for (int i = 0; i < N; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));   // periodic Hann: 50% overlap sums to 1
    auto at = [&] (int i) { return i >= 0 && i < nIn ? mono[(size_t) i] : 0.0f; };
    int prev = 0;
    for (int k = 0; k * Ho < outFull; ++k)
    {
        const int nominal = (int) std::round (k * Ho / stretch);
        int pos = nominal;
        if (k > 0)
        {
            const int target = prev + Ho;   // where the previous grain would naturally continue
            // coarse search every 3 samples, then refine around the best spot
            auto score = [&] (int cand) {
                double sc = 0.0;
                if (target >= 0 && cand >= 0 && target + N < nIn && cand + N < nIn)
                    for (int i = 0; i < N; i += 4) sc += (double) mono[(size_t) (target + i)] * mono[(size_t) (cand + i)];
                else
                    for (int i = 0; i < N; i += 4) sc += (double) at (target + i) * at (cand + i);
                return sc;
            };
            double best = -1e30;
            for (int d = -tol; d <= tol; d += 3)
            {
                const double sc = score (nominal + d);
                if (sc > best) { best = sc; pos = nominal + d; }
            }
            const int c0 = pos;
            for (int d = -2; d <= 2; ++d)
            {
                if (d == 0) continue;
                const double sc = score (c0 + d);
                if (sc > best) { best = sc; pos = c0 + d; }
            }
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < N; ++i)
            {
                const int src = pos + i, dst = k * Ho + i;
                if (src >= 0 && src < nIn && dst < outFull + N) y[c][(size_t) dst] += x[c][(size_t) src] * w[(size_t) i];
            }
        prev = pos;
    }
    Audio out;
    const int padOut = (int) std::round (pad * stretch), len = (int) std::round (in.size() * stretch);
    out.resize (len);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < len; ++i) out.ch[c][(size_t) i] = padOut + i < (int) y[c].size() ? y[c][(size_t) (padOut + i)] : 0.0f;
    return out;
}

// Pitch shift whose amount changes over time (a smooth glide), keeping the length. Same WSOLA idea as above, but the
// stretch ratio follows the pitch curve sample by sample, and the read-back speed follows it too.
void pitchShiftGlide (Audio& a, double sr, const std::function<double (int)>& semisAt, double grainSec = 0.030)
{
    const int n = a.size();
    if (n < 64) return;
    const int N = std::max (128, ((int) (sr * grainSec)) & ~1), Ho = N / 2, tol = std::max (8, (int) (sr * 0.006));
    const int pad = N, nIn = n + 2 * pad;
    std::vector<float> x[2], mono ((size_t) nIn, 0.0f);
    for (int c = 0; c < 2; ++c)
    {
        x[c].assign ((size_t) nIn, 0.0f);
        std::copy (a.ch[c].begin(), a.ch[c].end(), x[c].begin() + pad);
    }
    for (int i = 0; i < nIn; ++i) mono[(size_t) i] = 0.5f * (x[0][(size_t) i] + x[1][(size_t) i]);
    // tau = position in the stretched signal for each input sample
    std::vector<double> tau ((size_t) nIn + 1, 0.0);
    for (int i = 0; i < nIn; ++i)
        tau[(size_t) i + 1] = tau[(size_t) i] + std::pow (2.0, semisAt (std::clamp (i - pad, 0, n - 1)) / 12.0);
    const int outFull = (int) std::ceil (tau[(size_t) nIn]);
    std::vector<float> y[2] = { std::vector<float> ((size_t) outFull + N, 0.0f), std::vector<float> ((size_t) outFull + N, 0.0f) };
    std::vector<float> w ((size_t) N);
    for (int i = 0; i < N; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * kPi * i / N));
    auto at = [&] (int i) { return i >= 0 && i < nIn ? mono[(size_t) i] : 0.0f; };
    int prev = 0;
    size_t ui = 0;
    for (int k = 0; k * Ho < outFull; ++k)
    {
        const double tk = (double) k * Ho;
        while (ui + 1 < tau.size() && tau[ui + 1] <= tk) ++ui;   // input sample whose stretched position is tk
        const int nominal = (int) ui;
        int pos = nominal;
        if (k > 0)
        {
            const int target = prev + Ho;
            auto score = [&] (int cand) {
                double sc = 0.0;
                for (int i = 0; i < N; i += 4) sc += (double) at (target + i) * at (cand + i);
                return sc;
            };
            double best = -1e30;
            for (int d = -tol; d <= tol; d += 3)
            {
                const double sc = score (nominal + d);
                if (sc > best) { best = sc; pos = nominal + d; }
            }
            const int c0 = pos;
            for (int d = -2; d <= 2; ++d)
                if (d != 0) { const double sc = score (c0 + d); if (sc > best) { best = sc; pos = c0 + d; } }
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < N; ++i)
            {
                const int src = pos + i, dst = k * Ho + i;
                if (src >= 0 && src < nIn && dst < outFull + N) y[c][(size_t) dst] += x[c][(size_t) src] * w[(size_t) i];
            }
        prev = pos;
    }
    for (int c = 0; c < 2; ++c)
        for (int t = 0; t < n; ++t) a.ch[c][(size_t) t] = sampleAt (y[c], tau[(size_t) (t + pad)]);
}

// Pitch shift that keeps the length: stretch by the ratio, then play back faster/slower by the same ratio.
void pitchShift (Audio& a, double sr, double semis)
{
    if (std::abs (semis) < 1e-6 || a.size() < 32) return;
    const double r = std::pow (2.0, semis / 12.0);
    const Audio st = wsola (a, sr, r);
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < a.size(); ++i) a.ch[c][(size_t) i] = sampleAt (st.ch[c], i * r);
}

// Same, for one section [start, start+len) only (used by Pitch Step on chop slices).
void pitchShiftSection (Audio& a, double sr, int start, int len, double semis)
{
    len = std::min (len, a.size() - start);
    if (len < 32 || std::abs (semis) < 1e-6) return;
    Audio part;
    part.resize (len);
    for (int c = 0; c < 2; ++c) std::copy (a.ch[c].begin() + start, a.ch[c].begin() + start + len, part.ch[c].begin());
    pitchShift (part, sr, semis);
    for (int c = 0; c < 2; ++c)
    {
        std::copy (part.ch[c].begin(), part.ch[c].end(), a.ch[c].begin() + start);
        fadeEdges (a.ch[c], start, len, std::max (8, (int) (sr * 0.001)), std::max (8, (int) (sr * 0.0015)));
    }
}

// Moves the formants (voice character) by semis without changing the note.
// Moves the formants (the voice's resonances: throat/mouth size) by semis without changing the note.
// Uses a "true envelope": an iterative cepstral fit that follows the tops of the harmonics, so the
// resonances are traced precisely instead of blurred. The envelope comes from the mid signal and the
// same gains go to both channels, so the stereo image doesn't move.
void formantShiftStereo (Audio& a, double sr, double semis)
{
    if (std::abs (semis) < 1e-3 || a.size() < 64) return;
    const double f = std::pow (2.0, semis / 12.0);
    const int N = sr > 50000.0 ? 4096 : 2048, H = N / 4, half = N / 2, n = a.size();
    const int note = detectNote (a, sr);
    const double f0 = note > 0 ? 440.0 * std::pow (2.0, (note - 69) / 12.0) : 150.0;
    const int L = std::clamp ((int) std::round (0.5 * sr / f0), 16, half - 2);   // follow the resonances, not the harmonics
    const auto w = hann (N);
    std::vector<float> out[2] = { std::vector<float> ((size_t) n + N, 0.0f), std::vector<float> ((size_t) n + N, 0.0f) };
    std::vector<float> norm ((size_t) n + N, 0.0f);
    std::vector<cpx> X0 ((size_t) N), X1 ((size_t) N), Mi ((size_t) N), cep ((size_t) N);
    std::vector<double> A ((size_t) half + 1), V ((size_t) half + 1), env ((size_t) half + 1);
    for (int pos = -N; pos < n; pos += H)
    {
        double frameE = 0.0;
        for (int i = 0; i < N; ++i)
        {
            const int idx = pos + i;
            const float x0 = idx >= 0 && idx < n ? a.ch[0][(size_t) idx] : 0.0f, x1 = idx >= 0 && idx < n ? a.ch[1][(size_t) idx] : 0.0f;
            X0[(size_t) i] = cpx (x0 * w[(size_t) i], 0.0f);
            X1[(size_t) i] = cpx (x1 * w[(size_t) i], 0.0f);
            Mi[(size_t) i] = cpx (0.5f * (x0 + x1) * w[(size_t) i], 0.0f);
            frameE += (double) x0 * x0 + (double) x1 * x1;
        }
        if (frameE < 1e-12) continue;
        fft (X0, false); fft (X1, false); fft (Mi, false);
        for (int k = 0; k <= half; ++k) V[(size_t) k] = A[(size_t) k] = std::log (std::abs (Mi[(size_t) k]) + 1e-7);
        for (int it = 0; it < 10; ++it)
        {
            for (int k = 0; k < N; ++k) cep[(size_t) k] = cpx ((float) V[(size_t) (k <= half ? k : N - k)], 0.0f);
            fft (cep, true);
            for (int k = L; k <= N - L; ++k) cep[(size_t) k] = 0.0f;
            fft (cep, false);
            double maxD = 0.0;
            for (int k = 0; k <= half; ++k)
            {
                env[(size_t) k] = cep[(size_t) k].real();
                const double d = A[(size_t) k] - env[(size_t) k];
                maxD = std::max (maxD, d);
                V[(size_t) k] = std::max (A[(size_t) k], env[(size_t) k]);
            }
            if (maxD < 0.23) break;   // within ~2 dB of every harmonic peak
        }
        for (int k = 0; k <= half; ++k)
        {
            const double srcK = k / f;
            const int k0 = (int) srcK;
            const double fr = srcK - k0;
            const double newEnv = k0 + 1 <= half ? env[(size_t) k0] + fr * (env[(size_t) k0 + 1] - env[(size_t) k0]) : env[(size_t) half] - 4.0;
            float g = (float) std::exp (std::clamp (newEnv - env[(size_t) k], -6.0, 3.0));
            if (k * sr / N < 1.6 * f0) g = std::max (g, 1.0f);   // never thin out the fundamental: the voice keeps its body and its pitch
            X0[(size_t) k] *= g;
            X1[(size_t) k] *= g;
            if (k > 0 && k < half) { X0[(size_t) (N - k)] = std::conj (X0[(size_t) k]); X1[(size_t) (N - k)] = std::conj (X1[(size_t) k]); }
        }
        fft (X0, true); fft (X1, true);
        for (int i = 0; i < N; ++i)
        {
            const int idx = pos + i;
            if (idx < 0 || idx >= n) continue;
            out[0][(size_t) idx] += X0[(size_t) i].real() * w[(size_t) i];
            out[1][(size_t) idx] += X1[(size_t) i].real() * w[(size_t) i];
            norm[(size_t) idx] += w[(size_t) i] * w[(size_t) i];
        }
    }
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < n; ++i)
            if (norm[(size_t) i] > 1e-3f) a.ch[c][(size_t) i] = out[c][(size_t) i] / norm[(size_t) i];
}

// Extreme, smeared stretch: keeps each moment's spectrum but randomises the phases (dreamy pad sound).
std::vector<float> ambientStretch (const std::vector<float>& in, int outLen, double factor, int N, std::mt19937& rng)
{
    const int H = N / 4;
    std::vector<float> out ((size_t) outLen, 0.0f), norm ((size_t) outLen, 0.0f);
    const auto w = hann (N);
    std::uniform_real_distribution<float> ph (0.0f, (float) (2.0 * kPi));
    std::vector<cpx> buf ((size_t) N);
    for (int pos = -N; pos < outLen; pos += H)
    {
        const int inStart = (int) ((pos + N / 2) / factor) - N / 2;
        for (int i = 0; i < N; ++i)
        {
            const int idx = inStart + i;
            buf[(size_t) i] = cpx (idx >= 0 && idx < (int) in.size() ? in[(size_t) idx] * w[(size_t) i] : 0.0f, 0.0f);
        }
        fft (buf, false);
        buf[0] = std::abs (buf[0]);
        buf[(size_t) N / 2] = std::abs (buf[(size_t) N / 2]);
        for (int k = 1; k < N / 2; ++k)
        {
            buf[(size_t) k] = std::polar (std::abs (buf[(size_t) k]), ph (rng));
            buf[(size_t) (N - k)] = std::conj (buf[(size_t) k]);
        }
        fft (buf, true);
        for (int i = 0; i < N; ++i)
        {
            const int o = pos + i;
            if (o < 0 || o >= outLen) continue;
            out[(size_t) o] += buf[(size_t) i].real() * w[(size_t) i];
            norm[(size_t) o] += w[(size_t) i] * w[(size_t) i];
        }
    }
    for (int i = 0; i < outLen; ++i) out[(size_t) i] = norm[(size_t) i] > 1e-3f ? out[(size_t) i] / norm[(size_t) i] : 0.0f;
    // keep the same loudness as the input
    double e1 = 1e-12, e2 = 1e-12;
    for (float x : in) e1 += (double) x * x;
    for (float x : out) e2 += (double) x * x;
    const float g = (float) std::min (8.0, std::sqrt ((e1 / std::max<size_t> (1, in.size())) / (e2 / std::max (1, outLen))));
    for (auto& x : out) x *= g;
    return out;
}

// End of the first sound (the "pum" in "pumpin"): the first clear dip in loudness 40-250 ms after onset.
int firstSoundLen (const Audio& a, int onset, double sr, int fallback)
{
    const int avail = a.size() - onset;
    const int win = std::max (16, (int) (sr * 0.005));
    const int from = (int) (sr * 0.04), to = std::min (avail - win, (int) (sr * 0.25));
    std::vector<float> env;
    for (int p = 0; p + win <= std::min (avail, to + win); p += win)
    {
        double e = 0;
        for (int i = 0; i < win; ++i) e += 0.5 * (std::pow (a.ch[0][(size_t) (onset + p + i)], 2) + std::pow (a.ch[1][(size_t) (onset + p + i)], 2));
        env.push_back ((float) std::sqrt (e / win));
    }
    float maxSoFar = 0.0f;
    for (int k = 1; k + 1 < (int) env.size(); ++k)
    {
        maxSoFar = std::max (maxSoFar, env[(size_t) k - 1]);
        if (k * win < from) continue;
        if (env[(size_t) k] < 0.6f * maxSoFar && env[(size_t) k] <= env[(size_t) k - 1] && env[(size_t) k] <= env[(size_t) k + 1])
            return k * win;
    }
    return std::min (fallback, avail);
}

// The vowel to freeze: the loudest *pitched* spot (sung, not breathy), preferring the first syllable.
int voicedVowelPoint (const Audio& a, int firstSyl, double sr)
{
    const int win = std::max (64, (int) (sr * 0.030)), hop = std::max (16, (int) (sr * 0.008));
    const int minLag = (int) (sr / 1000.0), maxLag = (int) (sr / 70.0);
    int best = std::min (a.size() / 2, firstSyl / 2);
    double bestScore = -1.0;
    for (int p = 0; p + win + maxLag <= a.size(); p += hop)
    {
        double e = 0;
        for (int i = 0; i < win; i += 2) e += std::pow (0.5 * (a.ch[0][(size_t) (p + i)] + a.ch[1][(size_t) (p + i)]), 2);
        if (e <= 1e-9) continue;
        double bestR = 0.0;   // periodicity: best normalised autocorrelation over voice pitches
        for (int lag = minLag; lag <= maxLag; lag += 2)
        {
            double num = 0, d2 = 0;
            for (int i = 0; i < win; i += 3)
            {
                const double x = 0.5 * (a.ch[0][(size_t) (p + i)] + a.ch[1][(size_t) (p + i)]);
                const double y = 0.5 * (a.ch[0][(size_t) (p + i + lag)] + a.ch[1][(size_t) (p + i + lag)]);
                num += x * y;
                d2 += y * y;
            }
            bestR = std::max (bestR, num / std::sqrt ((e / 2.0 * 3.0 / 2.0 + 1e-12) * (d2 + 1e-12)) * 1.0);
        }
        const double periodic = std::clamp ((bestR - 0.5) / 0.5, 0.0, 1.0);
        const double score = e * periodic * periodic * (p + win / 2 < firstSyl ? 1.5 : 1.0);
        if (score > bestScore) { bestScore = score; best = p + win / 2; }
    }
    return best;
}

struct OnePole   // simple low-pass, used to darken echoes
{
    float a = 1.0f, y = 0.0f;
    void set (double fc, double sr) { a = (float) (1.0 - std::exp (-2.0 * kPi * fc / sr)); }
    float process (float x) { y += a * (x - y); return y; }
};
} // namespace

// Tracks the pitch through a vocal: one MIDI note (with a loudness weight) per voiced frame.
static void trackPitch (const Audio& in, double srIn, int maxFrames, std::vector<double>& notes, std::vector<double>& weights)
{
    // analyse at half rate above 32 kHz: 4x less work, plenty of resolution for voice pitch
    const int dec = srIn > 32000.0 ? 2 : 1;
    const double sr = srIn / dec;
    Audio a;
    a.resize (in.size() / dec);
    for (int i = 0; i < a.size(); ++i)
        for (int c = 0; c < 2; ++c)
        {
            float acc = 0.0f;
            for (int j = 0; j < dec; ++j) acc += in.ch[c][(size_t) (i * dec + j)];
            a.ch[c][(size_t) i] = acc / dec;
        }
    const int n = a.size();
    const int N = (int) (sr * 0.046), minLag = (int) (sr / 1000.0), maxLag = (int) (sr / 70.0);
    if (n < N + maxLag) return;
    std::vector<float> m ((size_t) n);
    for (int i = 0; i < n; ++i) m[(size_t) i] = 0.5f * (a.ch[0][(size_t) i] + a.ch[1][(size_t) i]);
    const int hop = N / 2, frames = (n - N - maxLag) / hop + 1;
    std::vector<double> fr ((size_t) frames);
    double maxE = 0.0;
    for (int f = 0; f < frames; ++f)
    {
        double e = 0;
        for (int i = 0; i < N; ++i) e += (double) m[(size_t) (f * hop + i)] * m[(size_t) (f * hop + i)];
        fr[(size_t) f] = e;
        maxE = std::max (maxE, e);
    }
    const int stride = std::max (1, frames / std::max (1, maxFrames));
    std::vector<double> d ((size_t) maxLag + 1);
    for (int f = 0; f < frames; f += stride)
    {
        if (fr[(size_t) f] < maxE * 0.1) continue;
        const float* x = m.data() + f * hop;
        // YIN: cumulative mean normalised difference
        double run = 0.0;
        int best = -1;
        for (int tau = 1; tau <= maxLag; ++tau)
        {
            double sum = 0;
            for (int i = 0; i < N; ++i) { const double df = x[i] - x[i + tau]; sum += df * df; }
            run += sum;
            d[(size_t) tau] = run > 0 ? sum * tau / run : 1.0;
        }
        for (int tau = minLag; tau < maxLag; ++tau)
            if (d[(size_t) tau] < 0.15)
            {
                while (tau + 1 < maxLag && d[(size_t) tau + 1] < d[(size_t) tau]) ++tau;
                best = tau;
                break;
            }
        if (best < 0) continue;
        // parabolic refinement
        double t = best;
        const double y0 = d[(size_t) best - 1], y1 = d[(size_t) best], y2 = d[(size_t) best + 1], den = y0 - 2 * y1 + y2;
        if (std::abs (den) > 1e-12) t += 0.5 * (y0 - y2) / den;
        notes.push_back (69.0 + 12.0 * std::log2 ((sr / t) / 440.0));
        weights.push_back (std::sqrt (fr[(size_t) f]));
    }
}

int detectNote (const Audio& in, double srIn)
{
    std::vector<double> notes, w;
    trackPitch (in, srIn, 120, notes, w);
    if (notes.size() < 3) return -1;
    std::nth_element (notes.begin(), notes.begin() + (long) notes.size() / 2, notes.end());
    return (int) std::lround (notes[notes.size() / 2]);
}

KeyInfo detectKey (const Audio& in, double sr)
{
    KeyInfo k;
    std::vector<double> notes, w;
    trackPitch (in, sr, 400, notes, w);
    if (notes.size() < 3) return k;
    // how much time (weighted by loudness) the vocal spends on each of the 12 notes
    double hist[12] = {}, total = 0.0;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const int pc = (((int) std::lround (notes[i])) % 12 + 12) % 12;
        hist[pc] += w[i];
        total += w[i];
    }
    int distinct = 0, mainPc = 0;
    for (int pc = 0; pc < 12; ++pc)
    {
        if (hist[pc] > 0.05 * total) ++distinct;
        if (hist[pc] > hist[mainPc]) mainPc = pc;
    }
    if (distinct < 3)   // one or two notes: there's a main note, but no way to tell the key
    {
        k.tonic = mainPc;
        k.status = 1;
        return k;
    }
    // compare with the classic major / minor key profiles (Krumhansl-Kessler) in all 12 positions
    static const double maj[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double mnr[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    auto corr = [&] (const double* prof, int tonic) {
        double mx = 0, my = 0;
        for (int i = 0; i < 12; ++i) { mx += hist[i]; my += prof[i]; }
        mx /= 12; my /= 12;
        double sxy = 0, sxx = 0, syy = 0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = hist[(i + tonic) % 12] - mx, y = prof[i] - my;
            sxy += x * y; sxx += x * x; syy += y * y;
        }
        return sxy / std::sqrt (sxx * syy + 1e-12);
    };
    double best = -2, second = -2;
    int bi = 0, si = 0;
    for (int idx = 0; idx < 24; ++idx)
    {
        const double r = corr (idx < 12 ? maj : mnr, idx % 12);
        if (r > best) { second = best; si = bi; best = r; bi = idx; }
        else if (r > second) { second = r; si = idx; }
    }
    k.tonic = bi % 12; k.mode = bi / 12;
    k.altTonic = si % 12; k.altMode = si / 12;
    k.confidence = best;
    // the relative major/minor (same notes) is a common runner-up; it doesn't change the move to a new key
    const bool relative = (k.mode == 1 && k.altMode == 0 && k.altTonic == (k.tonic + 3) % 12) || (k.mode == 0 && k.altMode == 1 && k.altTonic == (k.tonic + 9) % 12);
    k.status = (best > 0.6 && (best - second > 0.06 || relative)) ? 3 : 2;
    return k;
}

namespace
{
} // namespace

float Audio::peak() const { return Audio_peak (*this); }

constexpr double kEndTrimDb = -50.0;   // end trim only removes true silence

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
    if (doEnd)
    {
        // The end uses its own gentle threshold so the Sensitivity knob (start) never shaves the tail of the word.
        const float endThr = maxRms * (float) std::pow (10.0, kEndTrimDb / 20.0);
        int lastEnd = last;
        for (int w = nWin - 1; w >= 0; --w)
            if (rms[(size_t) w] >= endThr) { lastEnd = w; break; }
        end = std::min (a.size(), (std::max (last, lastEnd) + 1) * win + (int) (sr * 0.030));
    }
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
    const bool frontOn = leadOn || s.on ("prestutter");   // both need the vocal to start right on its first sound
    int ts = 0, te = source.size();
    if (s.on ("trim"))
        findTrim (source, sr, s.get ("trim.sens"), s.geti ("trim.start") == 1 || frontOn, s.geti ("trim.end") == 1, ts, te);
    else if (frontOn)
    {
        int dummyEnd;
        findTrim (source, sr, -45.0, true, false, ts, dummyEnd);
    }
    if (s.on ("trim"))   // trim markers dragged by hand (seconds into the source) override the automatic points
    {
        const auto mi = s.v.find ("trim.in"), mo = s.v.find ("trim.out");
        if (mi != s.v.end() && mi->second >= 0.0) ts = std::clamp ((int) std::round (mi->second * sr), 0, source.size());
        if (mo != s.v.end() && mo->second >= 0.0) te = std::clamp ((int) std::round (mo->second * sr), 0, source.size());
        if (te - ts < (int) (sr * 0.02))   // keep at least 20 ms
        {
            if (mo != s.v.end() && mo->second >= 0.0) ts = std::max (0, te - (int) (sr * 0.02));
            te = std::min (source.size(), std::max (te, ts + (int) (sr * 0.02)));
        }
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

    // ---------------- KEY (global, right after Trim) ----------------
    R.detectedMidi = detectNote (a, sr);
    const auto topIt = s.v.find ("keyshift.top");   // NEW KEY (source row): set by the plugin, not saved in recipes
    const int topShift = topIt != s.v.end() ? (int) std::lround (std::clamp (topIt->second, -6.0, 6.0)) : 0;
    const int keySemis = (int) std::lround (std::clamp (s.get ("key"), -12.0, 12.0)) + topShift;
    R.keyShift = keySemis;
    if (keySemis != 0)
    {
        pitchShift (a, sr, (double) keySemis);
        if (s.geti ("key.natural") == 1)
            formantShiftStereo (a, sr, -keySemis);   // keep the same voice character
        char b[16];
        std::snprintf (b, sizeof (b), "key%+d", keySemis);
        tags.push_back (b);
    }

    // ---------------- FREEZE RISER ----------------
    // The phrase plays as sung up to the end of the highlight, then the build runs for its full Riser Length:
    // the highlighted word repeats and melts down (word -> syllable -> vowel), ending frozen on the vowel,
    // with the pitch gliding up the whole way. The LENGTH buttons don't apply (the phrase keeps its own length).
    const bool riserOn = s.on ("freezeriser");
    std::vector<Step> riserSteps;
    if (riserOn)
    {
        static const double riserBars[6] = { 1.0, 2.0, 4.0, 8.0, 16.0, 32.0 };
        const int lenSel = std::clamp (s.geti ("freezeriser.length"), 0, 5);
        const int buildWanted = (int) std::round (riserBars[lenSel] * bar);
        const bool includePhrase = s.geti ("freezeriser.phrase") == 1;
        const double sixteenth = spb / 4.0;

        // the material: the highlighted section (seconds in the source), else the whole vocal
        int mStart = 0, mEnd = a.size();
        {
            const auto selS = s.v.find ("sel.start"), selE = s.v.find ("sel.end");
            if (selS != s.v.end() && selE != s.v.end() && selS->second >= 0.0 && selE->second > selS->second)
            {
                const int s0 = std::clamp ((int) std::round (selS->second * sr) - ts, 0, a.size());
                const int s1 = std::clamp ((int) std::round (selE->second * sr) - ts, 0, a.size());
                if (s1 - s0 > (int) (sr * 0.03)) { mStart = s0; mEnd = s1; R.riserUsedSelection = true; }
            }
        }
        const int phraseEnd = includePhrase ? mEnd : 0;   // the phrase = everything up to the end of the highlight
        Audio m;
        {
            m.resize (mEnd - mStart);
            for (int c = 0; c < 2; ++c) std::copy (a.ch[c].begin() + mStart, a.ch[c].begin() + mEnd, m.ch[c].begin());
            int t0 = 0, t1 = m.size();
            findTrim (m, sr, -40.0, true, true, t0, t1);   // start right on its first sound
            if (t1 - t0 > (int) (sr * 0.03))
            {
                Audio cropped;
                cropped.resize (t1 - t0);
                for (int c = 0; c < 2; ++c) std::copy (m.ch[c].begin() + t0, m.ch[c].begin() + t1, cropped.ch[c].begin());
                m = std::move (cropped);
            }
            if (m.size() < 64) m.resize (64);
        }
        const int Lm = m.size();
        const int syl = std::clamp (firstSoundLen (m, 0, sr, (int) (spb * 0.25)), 32, Lm);
        const int vowelC = voicedVowelPoint (m, syl, sr);
        const int soundLen = std::max (32, std::min ((int) (spb * 0.125), Lm));
        const int soundStart = std::clamp (vowelC - soundLen / 2, 0, Lm - soundLen);

        // timeline: the build starts on the next beat after the phrase, runs its full length,
        // and is stretched by less than a bar so the whole segment ends exactly on a bar line
        const int B0 = includePhrase ? (int) std::round (std::ceil (phraseEnd / spb - 0.02) * spb) : 0;
        const int total = (int) std::round (std::ceil ((B0 + buildWanted) / bar - 1e-6) * bar);
        const int RL = total - B0;
        R.riserBuildStart = B0;
        R.riserBuildLen = RL;

        const int grid = std::clamp (s.geti ("freezeriser.grid"), 0, 2);   // 0 steps, 1 accelerating, 2 smooth
        const double Iw = std::max (1.0, std::ceil (Lm / spb - 0.15)) * spb;      // the word repeats on beats
        const double Is = Iw / 2.0;
        const double Iu0 = Is / 2.0, Iu1 = std::min (Iu0, spb / 8.0);
        const int F = (int) std::round (std::round (RL * std::clamp (s.get ("freezeriser.freeze") / 100.0, 0.1, 0.95) / sixteenth) * sixteenth);
        const double w = s.get ("freezeriser.word") / 100.0, fw = 0.1 + 0.75 * w;   // Word knob: time for the whole word
        int nW = std::max (1, (int) std::round (fw * F / Iw));
        if (nW * Iw > F * (grid == 2 ? 0.9 : 1.0)) nW = std::max (1, (int) std::floor (F * (grid == 2 ? 0.9 : 1.0) / Iw));
        const double Ew = std::min ((double) F, nW * Iw);
        const double restT = F - Ew;
        int nS = std::max (restT >= Is ? 1 : 0, (int) std::round (restT * 0.5 / Is));
        if (Ew + nS * Is > F) nS = (int) std::floor (restT / Is);
        const double Es = Ew + nS * Is;

        struct Hit { double t, len; int stage, rep, cs, cl; };
        std::vector<Hit> hits;
        auto chunkFor = [&] (int stage, int& cs, int& cl) {
            cs = stage == 2 ? soundStart : 0;
            cl = stage == 0 ? Lm : (stage == 1 ? syl : soundLen);
        };
        if (grid == 0)   // Steps: each stage locks to its note value
        {
            int cs, cl;
            chunkFor (0, cs, cl); for (int k = 0; k < nW; ++k) hits.push_back ({ k * Iw, Iw, 0, k, cs, cl });
            chunkFor (1, cs, cl); for (int k = 0; k < nS; ++k) hits.push_back ({ Ew + k * Is, Is, 1, k, cs, cl });
            chunkFor (2, cs, cl);
            const double mid = Es + (F - Es) * 0.5;
            int k = 0;
            for (double t = Es; t < F - 1.0; ++k) { const double iv = t < mid ? Iu0 : Iu1; hits.push_back ({ t, std::min (iv, F - t), 2, k, cs, cl }); t += iv; }
        }
        else if (grid == 1)   // Accelerating: repeats speed up smoothly, stages still switch
        {
            const double Imin = spb / 16.0;
            int k = 0;
            for (double t = 0.0; t < F - 1.0; ++k)
            {
                const double iv = std::max (Imin, Iw * std::pow (Imin / Iw, t / std::max (1, F)));
                const int stage = t < Ew ? 0 : (t < Es ? 1 : 2);
                int cs, cl;
                chunkFor (stage, cs, cl);
                hits.push_back ({ t, std::min (iv, F - t), stage, k, cs, cl });
                t += iv;
            }
        }
        else   // Smooth: after the full-word repeats, every repeat is a little shorter and a little sooner
        {
            int k = 0;
            double t = 0.0;
            for (; t < Ew - 1.0; t += Iw, ++k) hits.push_back ({ t, Iw, 0, k, 0, Lm });
            const double D = std::max (1.0, (double) F - t), meltStart = t, r0 = Iw / Lm;
            while (t < F - 1.0)
            {
                const double z = std::clamp ((t - meltStart) / D, 0.0, 1.0);
                const int len = std::max (32, (int) std::round (Lm * std::pow ((double) soundLen / Lm, z)));
                const double mv = std::clamp ((z - 0.45) / 0.55, 0.0, 1.0);
                const int cs = std::min ((int) std::round (soundStart * mv * mv * (3.0 - 2.0 * mv)), Lm - len);   // slide towards the vowel
                const double iv = std::clamp (len * r0, spb / 16.0, Iw);
                const int stage = len >= (int) (0.97 * Lm) ? 0 : (len > soundLen * 1.6 ? 1 : 2);
                hits.push_back ({ t, std::min (iv, F - t), stage, k++, cs, len });
                t += iv;
            }
        }

        // assemble the build (no pitch yet; it glides over the whole build at the end)
        const double blend = s.get ("freezeriser.blend") / 100.0;
        const bool softFreeze = grid != 0;
        const int xfStart = softFreeze ? std::max ((int) Ew, F - (int) spb) : F;   // the freeze fades in under the last beat
        Audio build;
        build.resize (RL);
        int counts[3] = { 0, 0, 0 };
        for (auto& h : hits)
        {
            const int at = (int) std::round (h.t);
            if (at >= RL) continue;
            const int ext = std::min (Lm - h.cs, (int) std::round (h.cl * (1.0 + 0.5 * blend)));
            const int play = std::max (16, std::min (ext, (int) std::round (h.len * (1.0 + 0.5 * blend))));
            const float g = (softFreeze && at > xfStart) ? (float) (1.0 - 0.85 * (at - xfStart) / std::max (1, F - xfStart)) : 1.0f;
            for (int c = 0; c < 2; ++c)
            {
                std::vector<float> ch ((size_t) play);
                for (int i = 0; i < play; ++i) ch[(size_t) i] = h.cs + i < Lm ? m.ch[c][(size_t) (h.cs + i)] : 0.0f;
                fadeEdges (ch, 0, play, (h.stage == 0 && h.rep == 0) ? 0 : std::max (4, (int) (sr * 0.0005)),
                           std::min (play / 2, std::max ((int) (sr * 0.004), (int) (play * (0.05 + 0.3 * blend)))));
                for (int i = 0; i < play && at + i < RL; ++i) build.ch[c][(size_t) (at + i)] += ch[(size_t) i] * g;
            }
            riserSteps.push_back ({ B0 + at, std::min ((int) std::round (h.len), RL - at), h.stage, h.rep });
            R.riserHitTimes.push_back (at);
            R.riserHitLens.push_back (h.cl);
            ++counts[h.stage];
        }
        // the freeze: the vowel held as one smooth tone (pitch is added with the glide below)
        {
            const int fs = xfStart, frLen = RL - fs;
            const int grain = (int) (sr * 0.060);
            std::vector<double> jitter (4096);
            for (auto& j : jitter) j = (uni (rng) - 0.5) * 0.15 * soundLen;
            for (int c = 0; c < 2; ++c)
            {
                auto fr = granular (m.ch[c], frLen, grain,
                                    [&] (double t) { return vowelC + jitter[(size_t) ((int) (t / (grain / 4.0)) & 4095)]; },
                                    [] (double) { return 1.0; });
                const int fadeIn = softFreeze ? std::max ((int) (sr * 0.015), F - fs) : (int) (sr * 0.015);
                for (int i = 0; i < std::min (fadeIn, frLen); ++i) fr[(size_t) i] *= (float) (0.5 - 0.5 * std::cos (kPi * i / fadeIn));
                for (int i = 0; i < frLen; ++i) build.ch[c][(size_t) (fs + i)] += fr[(size_t) i];
            }
            for (int k = 0; F + k * (int) sixteenth < RL; ++k)
                riserSteps.push_back ({ B0 + F + k * (int) sixteenth, std::min ((int) sixteenth, RL - F - k * (int) sixteenth), 3, k });
        }
        // Blend: a short room so the repeats run into each other
        if (blend > 0.0)
        {
            Reverb rv (sr, 0.45 + 0.3 * blend, 0.45);
            for (int i = 0; i < RL; ++i)
            {
                const float mm = 0.5f * (build.ch[0][(size_t) i] + build.ch[1][(size_t) i]);
                build.ch[0][(size_t) i] += rv.tick (0, mm) * (float) (0.35 * blend);
                build.ch[1][(size_t) i] += rv.tick (1, mm) * (float) (0.35 * blend);
            }
        }
        // one continuous pitch glide over the whole build
        const double rise = s.get ("freezeriser.rise"), curveP = 1.0 + 3.0 * s.get ("freezeriser.curve") / 100.0;
        if (rise > 0.0)
            pitchShiftGlide (build, sr, [&] (int t) { return rise * std::pow (std::clamp ((double) t / RL, 0.0, 1.0), curveP); });
        // Build (louder towards the end) + Filter Sweep (starts thin and opens up)
        const double buildAmt = s.get ("freezeriser.build") / 100.0, sweep = s.get ("freezeriser.filter") / 100.0;
        for (int c = 0; c < 2; ++c)
        {
            Biquad lp;
            const double f0 = 20000.0 * std::pow (400.0 / 20000.0, sweep);
            for (int i = 0; i < RL; ++i)
            {
                const double x = (double) i / RL;
                float v = build.ch[c][(size_t) i] * (float) (1.0 - 0.8 * buildAmt * (1.0 - x));
                if (sweep > 0.0)
                {
                    if ((i & 31) == 0) lp.set (false, std::min (sr * 0.45, f0 * std::pow (20000.0 / f0, x)), 0.707, sr);
                    v = lp.process (v);
                }
                build.ch[c][(size_t) i] = v;
            }
        }
        // Ending
        const int ending = std::clamp (s.geti ("freezeriser.ending"), 0, 2);
        if (ending == 1)
            for (auto& c : build.ch) { fadeEdges (c, 0, RL, 0, (int) spb); c[(size_t) RL - 1] = 0.0f; }
        else
            for (auto& c : build.ch) fadeEdges (c, 0, RL, 0, std::max (8, (int) (sr * 0.003)));   // dead stop on the bar line
        const int splashLen = ending == 2 ? (int) std::round (spb) : 0;

        // put it together: phrase, then the build
        Audio out;
        out.resize (total + splashLen);
        for (int c = 0; c < 2; ++c)
        {
            if (phraseEnd > 0)
            {
                std::vector<float> ph (a.ch[c].begin(), a.ch[c].begin() + phraseEnd);
                fadeEdges (ph, 0, phraseEnd, 0, std::min (phraseEnd / 4, (int) (sr * 0.006)));
                std::copy (ph.begin(), ph.end(), out.ch[c].begin());
            }
            for (int i = 0; i < RL; ++i) out.ch[c][(size_t) (B0 + i)] += build.ch[c][(size_t) i];
        }
        for (int k = 0; k * sixteenth < B0; ++k)   // grid steps over the phrase (used by Reverse / Stutter)
            riserSteps.insert (riserSteps.begin() + k, { (int) std::round (k * sixteenth), std::min ((int) std::round (sixteenth), B0 - (int) std::round (k * sixteenth)), 4, k });
        if (ending == 2)
        {
            // a short burst of reverb + echo from the last sound, ringing about a beat into the drop
            Reverb rv (sr, 0.9, 0.3);
            Audio sp;
            sp.resize (splashLen);
            for (int i = std::max (B0, total - (int) (spb / 2.0)); i < total; ++i)
            {
                const float mm = 0.5f * (out.ch[0][(size_t) i] + out.ch[1][(size_t) i]);
                rv.tick (0, mm);
                rv.tick (1, mm);
            }
            const int echoD = (int) (spb / 2.0), echoLen = (int) (spb / 4.0), echoSrc = total - echoLen;
            for (int i = 0; i < splashLen; ++i)
            {
                sp.ch[0][(size_t) i] = rv.tick (0, 0.0f);
                sp.ch[1][(size_t) i] = rv.tick (1, 0.0f);
                const int e = i - (echoD - echoLen);
                if (e >= 0 && e < echoLen && echoSrc + e >= 0)
                {
                    sp.ch[0][(size_t) i] += 0.35f * out.ch[1][(size_t) (echoSrc + e)];
                    sp.ch[1][(size_t) i] += 0.35f * out.ch[0][(size_t) (echoSrc + e)];
                }
            }
            const float spk = sp.peak(), target = 0.5f * std::max (1e-4f, out.peak());
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < splashLen; ++i)
                    out.ch[c][(size_t) (total + i)] = sp.ch[c][(size_t) i] * (target / std::max (1e-6f, spk)) * (float) std::pow (1.0 - (double) (i + 1) / splashLen, 2.0);
        }
        a = std::move (out);

        auto lenTxt = [&] (int samples) {
            const double beats = samples / spb;
            char t2[40];
            const int barsW = (int) std::floor (beats / 4.0 + 1e-6);
            const double restB = std::round ((beats - barsW * 4.0) * 4.0) / 4.0;
            if (barsW >= 1 && restB < 0.01) std::snprintf (t2, sizeof (t2), "%d bar%s", barsW, barsW > 1 ? "s" : "");
            else if (barsW >= 1) std::snprintf (t2, sizeof (t2), "%d bar%s %g beat%s", barsW, barsW > 1 ? "s" : "", restB, std::abs (restB - 1.0) < 0.01 ? "" : "s");
            else std::snprintf (t2, sizeof (t2), "%g beat%s", restB, std::abs (restB - 1.0) < 0.01 ? "" : "s");
            return std::string (t2);
        };
        std::string txt;
        if (B0 > 0) txt = "phrase " + lenTxt (B0) + " + build " + lenTxt (RL) + " = " + lenTxt (total) + "  |  ";
        char buf[160];
        std::snprintf (buf, sizeof (buf), "word x%d \xC2\xB7 syllable x%d \xC2\xB7 sound x%d \xC2\xB7 freeze %s", counts[0], counts[1], counts[2], lenTxt (RL - F).c_str());
        R.riserText = txt + buf;
        for (int k = 0; k < 3; ++k) R.riserCounts[k] = counts[k];
        R.summary = (B0 > 0 ? "phrase + riser " : "riser ") + lenTxt (RL) + " = " + lenTxt (total) + (ending == 2 ? " + splash" : "");
        tags.push_back ("freezeriser");
    }

    // ---------------- STRETCH ----------------
    if (s.on ("stretch") && ! riserOn)
    {
        const int n0 = a.size();
        double factor;
        if (s.geti ("stretch.mode") == 0)   // Fit to Length
        {
            static const double lb[6] = { 0.0, 0.5, 1.0, 2.0, 4.0, 8.0 };
            const int li = std::clamp (s.geti ("length"), 0, 5);
            const double tgt = li == 0 ? std::max (1.0, std::round (n0 / spb)) * spb : lb[li] * bar;
            factor = tgt / n0;
        }
        else
        {
            static const double am[5] = { 1.5, 2.0, 3.0, 4.0, 8.0 };
            factor = am[std::clamp (s.geti ("stretch.amount"), 0, 4)];
        }
        factor = std::clamp (factor, 0.25, 32.0);
        const int outLen = std::max (16, (int) std::round (n0 * factor));
        const int style = s.geti ("stretch.style");
        const double sm = s.get ("stretch.smooth") / 100.0;
        const Audio clean = style == 0 ? wsola (a, sr, factor, 0.020 + 0.050 * sm) : Audio();
        for (int ci = 0; ci < 2; ++ci)
        {
            auto& c = a.ch[ci];
            std::vector<float> o;
            if (style == 1)   // Tape: slower and lower, like a slowed record
            {
                o.assign ((size_t) outLen, 0.0f);
                for (int i = 0; i < outLen; ++i) o[(size_t) i] = sampleAt (c, i / factor);
            }
            else if (style == 0)   // Clean: keeps the pitch
            {
                o = clean.ch[ci];
                o.resize ((size_t) outLen, 0.0f);
            }
            else   // Ambient
            {
                int N = 1024;
                while (N < sr * (0.08 + 0.25 * sm)) N *= 2;
                o = ambientStretch (c, outLen, factor, N, rng);
            }
            fadeEdges (o, 0, outLen, style == 2 ? (int) (sr * 0.04) : (int) (sr * 0.0005), (int) (sr * 0.01));
            c = std::move (o);
        }
        tags.push_back ("stretch");
    }
    const int L = a.size();

    // ---------------- target length ----------------
    const int lenIdx = std::clamp (s.geti ("length"), 0, 5);
    static const double lenBars[6] = { 0.0, 0.5, 1.0, 2.0, 4.0, 8.0 };
    const bool chopOn = s.on ("chop") && ! riserOn;
    const int divIdx = s.geti ("chop.div");
    const double div = divToSamples (divIdx, spb);
    static const int divDen[4] = { 4, 8, 16, 32 };

    double target;
    if (lenIdx == 0)
        target = chopOn ? std::max (1.0, std::round (L / spb)) * spb
                        : std::max (1.0, std::ceil (L / (spb / 4.0) - 1e-6)) * (spb / 4.0);   // never cut: round up to the next 1/16
    else
    {
        target = lenBars[lenIdx] * bar;
        if (! chopOn && L > target) target = std::ceil (L / bar - 1e-6) * bar;  // never cut a vocal short
    }

    // ---------------- 2+3. CHOP + SHUFFLE ----------------
    std::vector<Step> steps = riserSteps;
    const bool shufOn = s.on ("shuffle") && ! riserOn;
    const double shufAmt = s.get ("shuffle.amount") / 100.0;
    if (! riserOn)   // Freeze Riser makes its own timeline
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

    // ---------------- 4. SPEED (half / double / triple / quad) ----------------
    if (s.on ("halfdbl") && ! riserOn)
    {
        static const double speeds[4] = { 0.5, 2.0, 3.0, 4.0 };
        static const char* names[4] = { "half", "double", "triple", "quad" };
        const int mode = std::clamp (s.geti ("halfdbl.mode"), 0, 3);
        const double speed = speeds[mode];
        const bool tape = s.geti ("halfdbl.style") == 1;
        const int n = a.size();
        const int stretchedLen = std::max (1, (int) std::round (n / speed));
        const int outLen = mode == 0 ? stretchedLen : n;
        const Audio kept = tape ? Audio() : wsola (a, sr, 1.0 / speed, speed > 1.0 ? 0.025 / std::sqrt (speed) : 0.030);
        for (int ci = 0; ci < 2; ++ci)
        {
            auto& c = a.ch[ci];
            std::vector<float> o;
            if (tape)
            {
                o.assign ((size_t) stretchedLen, 0.0f);
                for (int i = 0; i < stretchedLen; ++i) o[(size_t) i] = sampleAt (c, i * speed);
            }
            else
            {
                o = kept.ch[ci];
                o.resize ((size_t) stretchedLen, 0.0f);
            }
            if (mode > 0)   // faster speeds repeat the pattern to keep the length
            {
                o.resize ((size_t) outLen, 0.0f);
                for (int i = stretchedLen; i < outLen; ++i) o[(size_t) i] = o[(size_t) (i % stretchedLen)];
            }
            c = std::move (o);
        }
        std::vector<Step> ns;
        if (mode == 0)
            for (auto st : steps) ns.push_back ({ st.start * 2, st.len * 2, st.slice, st.rep });
        else
            for (int pass = 0; pass < (int) speed; ++pass)
                for (auto st : steps)
                {
                    const int ss = (int) std::round (st.start / speed) + pass * stretchedLen;
                    if (ss < outLen) ns.push_back ({ ss, std::max (1, std::min ((int) std::round (st.len / speed), outLen - ss)), st.slice, st.rep });
                }
        steps = ns;
        tags.push_back (names[mode]);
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
        if (chopOn && step != 0.0)
        {
            for (auto& st : steps) pitchShiftSection (a, sr, st.start, st.len, semis + step * st.rep);
        }
        else
            pitchShift (a, sr, semis);
        char b[32];
        std::snprintf (b, sizeof (b), "pitch%+d", (int) semis);
        tags.push_back (b);
    }

    // ---------------- 8. FORMANT ----------------
    if (s.on ("formant"))
    {
        const int ftype = std::clamp (s.geti ("formant.type"), 0, 9);
        if (ftype == 0)   // Manual: just the Shift knob, as before
        {
            formantShiftStereo (a, sr, s.get ("formant.amount"));
            tags.push_back ("formant");
        }
        else
        {
            static const char* typeTags[10] = { "formant", "to-female", "to-male", "child", "giant", "chipmunk", "whisper", "alien", "elder", "demon" };
            const double st = s.get ("formant.strength") / 100.0, fine = s.get ("formant.fine");
            double eIn = 1e-12;
            for (int c = 0; c < 2; ++c) for (float x : a.ch[c]) eIn += (double) x * x;
            const int note = detectNote (a, sr);   // where the voice sits right now (after any key change)
            int oct = 0;
            double fmt = 0, bright = 0, lowDb = 0, breath = 0, drive = 0, ring = 0, ringHz = 0, wobble = 0, whisper = 0, h1Db = 0;
            switch (ftype)
            {
                // female voices: resonances ~15-20% higher, a stronger fundamental (softer, breathier), a touch brighter
                case 1: fmt = 3.5 * st; bright = 2.5 * st; lowDb = -1.5 * st; h1Db = 5 * st; breath = 0.03 * st; oct = (note >= 0 && note < 50) ? 12 : 0; break;   // up an octave only if below ~147 Hz
                case 2: fmt = -3.5 * st; bright = -2 * st; lowDb = 3 * st; h1Db = -3 * st; oct = (note > 52) ? -12 : 0; break;                                    // down only if above ~165 Hz
                case 3: oct = 12; fmt = 5 * st; bright = 3 * st; lowDb = -4 * st; break;
                case 4: oct = -12; fmt = -5 * st; lowDb = 4 * st; bright = -2 * st; break;
                case 5: oct = 12; fmt = 12 * st; break;                        // formants ride up with the pitch
                case 6: whisper = st; bright = 3 * st; break;
                case 7: fmt = 4 * st; ring = 0.5 * st; ringHz = 180.0; bright = 2 * st; break;
                case 8: fmt = -1.5 * st; wobble = st; breath = 0.04 * st; bright = -1 * st; break;
                case 9: oct = -12; fmt = -4 * st; lowDb = 5 * st; drive = st; break;
                default: break;
            }
            // shape the resonances first, on the original voice (most accurate), pre-compensating the octave move;
            // then the octave shift carries them to exactly where the type wants them
            const double fTotal = -oct + fmt + fine;
            if (std::abs (fTotal) > 1e-3)
                formantShiftStereo (a, sr, fTotal);
            if (oct != 0) pitchShift (a, sr, (double) oct);
            if (wobble > 0.0)   // Elder: a slight shaky vibrato and tremolo
                pitchShiftGlide (a, sr, [&] (int t) { return 0.35 * wobble * std::sin (2.0 * kPi * 5.5 * t / sr); });
            if (whisper > 0.0)   // Whisper: keep the words (the spectrum), throw away the pitch (random phases)
            {
                std::uniform_real_distribution<float> ph (0.0f, (float) (2.0 * kPi));
                const auto rngStart = rng;   // identical random phases on both channels (keeps the stereo image and the level)
                for (auto& c : a.ch)
                {
                    rng = rngStart;
                    auto wet = stftProcess (c, 512, 128, [&] (std::vector<cpx>& X) {
                        const int N = (int) X.size();
                        for (int k = 1; k < N / 2; ++k)
                        {
                            X[(size_t) k] = std::polar (std::abs (X[(size_t) k]), ph (rng));
                            X[(size_t) (N - k)] = std::conj (X[(size_t) k]);
                        }
                    });
                    for (size_t i = 0; i < c.size(); ++i) c[i] = (float) (c[i] * (1.0 - whisper) + wet[i] * whisper * 1.4);
                }
            }
            const int n = a.size();
            std::normal_distribution<float> gauss (0.0f, 1.0f);
            const float envA = (float) (1.0 - std::exp (-1.0 / (sr * 0.010)));
            float env = 0.0f;
            Biquad hsL, hsR, lsL, lsR, bnL, bnR;
            hsL.setShelf (true, 3000.0, bright, sr); hsR.setShelf (true, 3000.0, bright, sr);
            lsL.setShelf (false, 110.0, lowDb, sr);  lsR.setShelf (false, 110.0, lowDb, sr);   // below the fundamental: only chest rumble
            bnL.set (true, 2500.0, 0.7, sr); bnR.set (true, 2500.0, 0.7, sr);
            Biquad h1L, h1R;   // the fundamental (first harmonic)
            const double f0Hz = note >= 0 ? 440.0 * std::pow (2.0, (note + oct - 69) / 12.0) : 200.0;
            h1L.setPeak (f0Hz, 1.0, h1Db, sr); h1R.setPeak (f0Hz, 1.0, h1Db, sr);
            for (int i = 0; i < n; ++i)
            {
                float l = a.ch[0][(size_t) i], r = a.ch[1][(size_t) i];
                if (ring > 0.0) { const float m = (float) std::sin (2.0 * kPi * ringHz * i / sr); l = (float) (l * (1.0 - ring) + l * m * ring * 1.5); r = (float) (r * (1.0 - ring) + r * m * ring * 1.5); }
                if (drive > 0.0) { const double g = 1.0 + drive * 8.0; l = (float) (std::tanh (l * g) / std::sqrt (g)); r = (float) (std::tanh (r * g) / std::sqrt (g)); }
                if (wobble > 0.0) { const float tr = (float) (1.0 - 0.15 * wobble * (0.5 + 0.5 * std::sin (2.0 * kPi * 5.5 * i / sr))); l *= tr; r *= tr; }
                if (bright != 0.0) { l = hsL.process (l); r = hsR.process (r); }
                if (lowDb != 0.0) { l = lsL.process (l); r = lsR.process (r); }
                if (h1Db != 0.0) { l = h1L.process (l); r = h1R.process (r); }
                if (breath > 0.0)   // a little air that follows the voice
                {
                    env += envA * (0.5f * (std::abs (l) + std::abs (r)) - env);
                    l += bnL.process (gauss (rng)) * env * (float) breath * 2.0f;
                    r += bnR.process (gauss (rng)) * env * (float) breath * 2.0f;
                }
                a.ch[0][(size_t) i] = l;
                a.ch[1][(size_t) i] = r;
            }
            double eOut = 1e-12;   // keep the same loudness
            for (int c = 0; c < 2; ++c) for (float x : a.ch[c]) eOut += (double) x * x;
            const float g = (float) std::clamp (std::sqrt (eIn / eOut), 0.1, 10.0);
            for (auto& c : a.ch) for (auto& x : c) x *= g;
            R.formantOctave = oct;
            tags.push_back (typeTags[ftype]);
        }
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
            pitchShift (lay, sr, st);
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

    // ---------------- OVERDRIVE (Ableton-style) ----------------
    // Band-pass into a soft-clipping drive; Tone darkens/brightens; Dynamics brings back the vocal's natural loud/quiet movement.
    if (s.on ("overdrive"))
    {
        const double f = s.get ("overdrive.freq"), w = s.get ("overdrive.width");
        const double drive = s.get ("overdrive.drive") / 100.0, tone = s.get ("overdrive.tone") / 100.0;
        const double dyn = s.get ("overdrive.dynamics") / 100.0, mix = s.get ("overdrive.mix") / 100.0;
        const double lo = std::max (20.0, f / std::pow (2.0, w / 2.0)), hi = std::min (sr * 0.45, f * std::pow (2.0, w / 2.0));
        const double g = std::pow (10.0, (drive * 36.0) / 20.0);
        const double toneHz = 800.0 * std::pow (18000.0 / 800.0, tone);
        const Audio dry = a;
        const int n = a.size();
        double eIn = 1e-9, eOut = 1e-9;
        const float envA = (float) (1.0 - std::exp (-1.0 / (sr * 0.010)));
        for (int c = 0; c < 2; ++c)
        {
            Biquad hp1, hp2, lp1, lp2;
            hp1.set (true, lo, 0.707, sr); hp2.set (true, lo, 0.707, sr);
            lp1.set (false, hi, 0.707, sr); lp2.set (false, hi, 0.707, sr);
            OnePole toneLp;
            toneLp.set (toneHz, sr);
            float envIn = 0.0f, envOut = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float x = lp2.process (lp1.process (hp2.process (hp1.process (dry.ch[c][(size_t) i]))));
                eIn += (double) dry.ch[c][(size_t) i] * dry.ch[c][(size_t) i];
                float y = (float) std::tanh (x * g);
                // Dynamics: re-impose some of the input envelope onto the squashed signal
                envIn += envA * (std::abs (x) - envIn);
                envOut += envA * (std::abs (y) - envOut);
                if (dyn > 0.0 && envOut > 1e-6f)
                    y *= (float) std::pow (std::clamp ((double) envIn / std::max (1e-6, (double) envOut), 0.0, 4.0), dyn);   // loud stays loud, quiet stays quieter
                y = toneLp.process (y) * (float) (1.0 - 0.3 * tone) + y * (float) (0.3 * tone);
                eOut += (double) y * y;
                a.ch[c][(size_t) i] = y;
            }
        }
        const float comp = (float) std::clamp (std::sqrt (eIn / eOut), 0.05, 20.0);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) a.ch[c][(size_t) i] = (float) (dry.ch[c][(size_t) i] * (1.0 - mix) + a.ch[c][(size_t) i] * comp * mix);
        tags.push_back ("overdrive");
    }

    // ---------------- TELEPHONE: Airline PA / Airport Terminal + chime ----------------
    Audio chimeAudio;          // the two-tone "ding-dong", placed before and/or after the vocal further down
    int chimeMode = 0;         // 0 off, 1 before, 2 before + after
    if (s.on ("telephone") && s.geti ("telephone.chime") > 0)
    {
        chimeMode = std::clamp (s.geti ("telephone.chime"), 0, 2);
        const bool terminalChime = s.geti ("telephone.type") == 5;
        const int gap = (int) std::round (spb);                       // "ding" ... one beat ... "dong"
        const int len = gap + (int) (sr * 1.8);
        chimeAudio.resize (len);
        const double tones[2] = { 987.77, 783.99 };                   // B5 then G5
        for (int t = 0; t < 2; ++t)
            for (int i = 0; i < len - t * gap; ++i)
            {
                const double tt = i / sr;
                const double env = std::min (1.0, tt / 0.003);
                const double f = tones[t];
                const double v = env * (0.80 * std::exp (-tt / 0.55) * std::sin (2 * kPi * f * tt)
                                      + 0.25 * std::exp (-tt / 0.20) * std::sin (2 * kPi * 2.0 * f * tt)
                                      + 0.08 * std::exp (-tt / 0.10) * std::sin (2 * kPi * 3.01 * f * tt));
                chimeAudio.ch[0][(size_t) (t * gap + i)] += (float) v;
                chimeAudio.ch[1][(size_t) (t * gap + i)] += (float) v;
            }
        for (int c = 0; c < 2; ++c)   // it plays through the same ceiling speakers
        {
            Biquad hp, lp, pk;
            hp.set (true, 280.0, 0.7, sr); lp.set (false, 4500.0, 0.7, sr); pk.setPeak (1600.0, 1.2, 6.0, sr);
            for (auto& x : chimeAudio.ch[c]) x = pk.process (lp.process (hp.process (x)));
        }
        if (terminalChime)
        {
            Reverb rv (sr, 0.97, 0.45);
            for (int i = 0; i < len; ++i)
            {
                const float m = 0.5f * (chimeAudio.ch[0][(size_t) i] + chimeAudio.ch[1][(size_t) i]);
                chimeAudio.ch[0][(size_t) i] += 0.5f * rv.tick (0, m);
                chimeAudio.ch[1][(size_t) i] += 0.5f * rv.tick (1, m);
            }
        }
        for (auto& c : chimeAudio.ch) fadeEdges (c, 0, len, 0, (int) (sr * 0.3));
        const float g = 0.6f * std::max (0.05f, a.peak()) / std::max (1e-6f, chimeAudio.peak());
        for (auto& c : chimeAudio.ch) for (auto& x : c) x *= g;
    }
    if (s.on ("telephone") && s.geti ("telephone.type") >= 4)
    {
        const bool terminal = s.geti ("telephone.type") == 5;
        const double drive = s.get ("telephone.drive") / 100.0, noise = s.get ("telephone.noise") / 100.0, mix = s.get ("telephone.mix") / 100.0;
        const Audio dry = a;
        const int n = a.size();
        double eIn = 1e-12;
        for (int c = 0; c < 2; ++c) for (float x : dry.ch[c]) eIn += (double) x * x;

        // 1) handset mic + PA leveller: strong, fast compression, so everything sits at one loud level
        Audio w = dry;
        {
            const double aA = std::exp (-1.0 / (sr * 0.003)), aR = std::exp (-1.0 / (sr * 0.080));
            double env = 0.0, pk = 1e-6;
            for (int i = 0; i < n; ++i) pk = std::max (pk, (double) std::max (std::abs (dry.ch[0][(size_t) i]), std::abs (dry.ch[1][(size_t) i])));
            const double thr = pk * 0.1;   // -20 dB under the loudest part
            for (int i = 0; i < n; ++i)
            {
                const double x = std::max (std::abs (dry.ch[0][(size_t) i]), std::abs (dry.ch[1][(size_t) i]));
                env = x > env ? aA * env + (1 - aA) * x : aR * env + (1 - aR) * x;
                const float g = (float) (env > thr ? std::pow (thr / env, 1.0 - 1.0 / 8.0) : 1.0);
                w.ch[0][(size_t) i] *= g;
                w.ch[1][(size_t) i] *= g;
            }
        }
        // 2) small ceiling speakers: narrow, with the boxy/nasal bump, a little breakup
        for (int c = 0; c < 2; ++c)
        {
            Biquad hp1, hp2, lp1, lp2, pk1;
            hp1.set (true, terminal ? 350.0 : 280.0, 0.7, sr); hp2.set (true, terminal ? 350.0 : 280.0, 0.7, sr);
            lp1.set (false, 4000.0, 0.7, sr); lp2.set (false, 4000.0, 0.7, sr);   // steep top cut: small, dull ceiling speakers
            pk1.setPeak (1600.0, 1.2, 7.0, sr);
            const double g = 1.0 + drive * 6.0;
            for (int i = 0; i < n; ++i)
            {
                float x = pk1.process (lp2.process (lp1.process (hp2.process (hp1.process (w.ch[c][(size_t) i])))));
                w.ch[c][(size_t) i] = (float) (std::tanh (x * g * 4.0) / 4.0);
            }
        }
        // 3) many speakers along the cabin / hall: the same voice arriving a little later from further away
        {
            static const double cabL[4] = { 0.0, 6.0, 14.0, 23.0 }, cabR[4] = { 0.0, 9.0, 17.0, 27.0 }, cabG[4] = { 1.0, 0.55, 0.40, 0.28 };
            static const double halL[4] = { 0.0, 38.0, 77.0, 121.0 }, halR[4] = { 0.0, 47.0, 93.0, 140.0 }, halG[4] = { 0.8, 0.55, 0.42, 0.30 };
            const double* dl = terminal ? halL : cabL; const double* dr = terminal ? halR : cabR; const double* gg = terminal ? halG : cabG;
            Audio sm;
            sm.resize (n);
            for (int k = 0; k < 4; ++k)
            {
                const int oL = (int) (sr * dl[k] / 1000.0), oR = (int) (sr * dr[k] / 1000.0);
                for (int i = 0; i < n; ++i)
                {
                    if (i - oL >= 0) sm.ch[0][(size_t) i] += (float) gg[k] * w.ch[0][(size_t) (i - oL)];
                    if (i - oR >= 0) sm.ch[1][(size_t) i] += (float) gg[k] * w.ch[1][(size_t) (i - oR)];
                }
            }
            w = std::move (sm);
        }
        // 4) the space: a tight metal tube (cabin) or a big echoey terminal
        {
            Reverb rv (sr, terminal ? 0.97 : 0.25, terminal ? 0.45 : 0.7);
            const float wet = terminal ? 0.55f : 0.18f;
            const int pre = terminal ? (int) (sr * 0.06) : 0;
            std::vector<float> pd ((size_t) pre + 1, 0.0f);
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (w.ch[0][(size_t) i] + w.ch[1][(size_t) i]);
                pd[(size_t) (i % (pre + 1))] = m;
                const float in = pre > 0 ? pd[(size_t) ((i + 1) % (pre + 1))] : m;
                w.ch[0][(size_t) i] += wet * rv.tick (0, in);
                w.ch[1][(size_t) i] += wet * rv.tick (1, in);
            }
        }
        // level back to the dry vocal's loudness
        double eW = 1e-12;
        for (int c = 0; c < 2; ++c) for (float x : w.ch[c]) eW += (double) x * x;
        const float lm = (float) std::clamp (std::sqrt (eIn / eW), 0.05, 30.0);
        const float rms = (float) std::sqrt (eIn / (2.0 * std::max (1, n)));
        // 5) background: engine drone + air hiss (cabin), or distant crowd murmur (terminal)
        {
            std::normal_distribution<float> gauss (0.0f, 1.0f);
            Biquad nl[2], nh[2], bp1[2], bp2[2];
            float brown[2] = { 0.0f, 0.0f };
            for (int c = 0; c < 2; ++c)
            {
                nl[c].set (false, 220.0, 0.7, sr); nh[c].set (true, 4000.0, 0.7, sr);
                bp1[c].set (true, 300.0, 0.7, sr); bp2[c].set (false, 1500.0, 0.7, sr);
            }
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    float nz;
                    if (! terminal)
                    {
                        brown[c] = 0.995f * brown[c] + 0.05f * gauss (rng);
                        nz = nl[c].process (brown[c]) * 2.5f + 0.12f * nh[c].process (gauss (rng))
                           + 0.15f * (float) std::sin (2 * kPi * 110.0 * i / sr);
                    }
                    else
                        nz = bp2[c].process (bp1[c].process (gauss (rng))) * (float) (0.6 + 0.4 * std::sin (2 * kPi * 0.7 * i / sr + c));
                    a.ch[c][(size_t) i] = (float) (dry.ch[c][(size_t) i] * (1.0 - mix) + (w.ch[c][(size_t) i] * lm + nz * noise * rms * 0.5f) * mix);
                }
        }
        tags.push_back (terminal ? "terminal-pa" : "airline-pa");
    }
    else if (s.on ("telephone"))
    {
        const int type = std::clamp (s.geti ("telephone.type"), 0, 3);   // landline, cell, walkie, old radio
        const double drive = s.get ("telephone.drive") / 100.0, noise = s.get ("telephone.noise") / 100.0, mix = s.get ("telephone.mix") / 100.0;
        static const double hpF[4] = { 300.0, 400.0, 500.0, 220.0 }, lpF[4] = { 3400.0, 3000.0, 2700.0, 2400.0 }, driveMax[4] = { 8.0, 14.0, 30.0, 5.0 };
        const Audio dry = a;
        const int n = a.size();
        std::normal_distribution<float> gauss (0.0f, 1.0f);

        // Cell: short dropouts, more of them with more Noise
        std::vector<float> mask ((size_t) n, 1.0f);
        if (type == 1)
        {
            const int stepLen = (int) (sr * 0.2);
            for (int p = 0; p < n; p += stepLen)
                if (uni (rng) < 0.15 + 0.5 * noise)
                {
                    const int gs = p + (int) (uni (rng) * stepLen * 0.5), gl = (int) (sr * (0.015 + 0.045 * uni (rng)));
                    const int ramp = (int) (sr * 0.002);
                    for (int i = 0; i < gl + 2 * ramp && gs + i < n; ++i)
                    {
                        const float g = i < ramp ? 1.0f - (float) i / ramp : (i >= gl + ramp ? (float) (i - gl - ramp) / ramp : 0.0f);
                        mask[(size_t) (gs + i)] = std::min (mask[(size_t) (gs + i)], g);
                    }
                }
        }
        double eIn = 1e-9, eOut = 1e-9;
        const double g = 1.0 + drive * driveMax[type];
        for (int c = 0; c < 2; ++c)
        {
            Biquad hp1, hp2, lp1, lp2;
            hp1.set (true, hpF[type], 0.7, sr); hp2.set (true, hpF[type], 0.7, sr);
            lp1.set (false, lpF[type], 0.8, sr); lp2.set (false, lpF[type], 0.8, sr);
            const int hold = type == 1 ? std::max (1, (int) (sr / 8000.0)) : 1;
            float held = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                float x = dry.ch[c][(size_t) i];
                eIn += x * x;
                x = hp2.process (hp1.process (x));
                x = (float) std::tanh (x * g);
                if (type == 1)   // cheap digital codec: low sample rate + few bits
                {
                    if (i % hold == 0) held = std::round (x * 48.0f) / 48.0f;
                    x = held;
                }
                x = lp2.process (lp1.process (x)) * mask[(size_t) i];
                eOut += x * x;
                a.ch[c][(size_t) i] = x;
            }
        }
        const float comp = (float) std::clamp (std::sqrt (eIn / eOut), 0.05, 20.0);
        const float rms = (float) std::sqrt (eIn / (2.0 * std::max (1, n)));
        for (int c = 0; c < 2; ++c)
        {
            Biquad nh, nl;
            nh.set (true, hpF[type], 0.7, sr);
            nl.set (false, type == 3 ? 2000.0 : lpF[type], 0.7, sr);
            for (int i = 0; i < n; ++i)
            {
                float nz = nl.process (nh.process (gauss (rng)));
                if (type == 0) nz = nz * 0.6f + 0.4f * (float) std::sin (2.0 * kPi * 50.0 * i / sr);   // line hum
                if (type == 1) nz *= (uni (rng) < 0.02 ? 3.0f : 0.5f);                                  // digital crunch
                if (type == 3 && uni (rng) < 0.0004) nz += (uni (rng) < 0.5 ? -1.0f : 1.0f) * 6.0f;     // crackle
                a.ch[c][(size_t) i] = a.ch[c][(size_t) i] * comp + nz * (float) (noise * rms * (type == 2 ? 0.6 : 0.3));
            }
        }
        if (type == 2)   // walkie-talkie squelch at the start and end of the vocal
        {
            int lastLoud = 0;
            const float pk = dry.peak() * 0.05f;
            for (int i = n - 1; i >= 0; --i) if (std::abs (dry.ch[0][(size_t) i]) > pk) { lastLoud = i; break; }
            const int sq = (int) (sr * 0.07);
            for (int at : { 0, std::min (n - sq, lastLoud + (int) (sr * 0.01)) })
            {
                if (at < 0) continue;
                Biquad bh, bl;
                bh.set (true, 900.0, 0.7, sr); bl.set (false, 3000.0, 0.7, sr);
                for (int i = 0; i < sq && at + i < n; ++i)
                {
                    const float env = (float) std::exp (-4.0 * i / sq);
                    const float nz = bl.process (bh.process (gauss (rng))) * env * rms * 2.5f;
                    a.ch[0][(size_t) (at + i)] += nz;
                    a.ch[1][(size_t) (at + i)] += nz;
                }
            }
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) a.ch[c][(size_t) i] = (float) (dry.ch[c][(size_t) i] * (1.0 - mix) + a.ch[c][(size_t) i] * mix);
        tags.push_back ("telephone");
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

    // ---------------- DELAY (Ableton-style, rings out past the end) ----------------
    if (s.on ("delay"))
    {
        static const int sixteenths[8] = { 1, 2, 3, 4, 5, 6, 8, 16 };
        const bool link = s.geti ("delay.link") == 1;
        const int li = std::clamp (s.geti ("delay.left"), 0, 7), ri = link ? li : std::clamp (s.geti ("delay.right"), 0, 7);
        const double offL = s.get ("delay.offl") / 100.0, offR = (link ? s.get ("delay.offl") : s.get ("delay.offr")) / 100.0;
        const int dL = std::max (8, (int) std::round (spb / 4.0 * sixteenths[li] * (1.0 + offL)));
        const int dR = std::max (8, (int) std::round (spb / 4.0 * sixteenths[ri] * (1.0 + offR)));
        const double fb = std::clamp (s.get ("delay.feedback") / 100.0, 0.0, 0.95);
        const bool filt = s.geti ("delay.filter") == 1, ping = s.geti ("delay.pingpong") == 1;
        const double mix = s.get ("delay.mix") / 100.0;
        const float dryG = (float) std::cos (mix * kPi / 2.0), wetG = (float) std::sin (mix * kPi / 2.0);
        // ring-out time: until the repeats have died away (-60 dB), rounded up to whole beats, max 8 bars
        const int maxD = std::max (dL, dR);
        const double repeats = fb > 0.001 ? std::log (0.001) / std::log (fb) : 1.0;
        const double ringBeats = std::min (32.0, std::ceil ((repeats + 1.0) * maxD / spb - 1e-6));
        const int ring = (int) std::round (ringBeats * spb);
        const int n = a.size(), total = n + ring;
        const double f = s.get ("delay.freq"), w = s.get ("delay.width");
        const double lo = std::max (20.0, f / std::pow (2.0, w / 2.0)), hi = std::min (sr * 0.45, f * std::pow (2.0, w / 2.0));
        Biquad hpL, lpL, hpR, lpR;
        hpL.set (true, lo, 0.707, sr); lpL.set (false, hi, 0.707, sr);
        hpR.set (true, lo, 0.707, sr); lpR.set (false, hi, 0.707, sr);
        std::vector<float> bufL ((size_t) dL, 0.0f), bufR ((size_t) dR, 0.0f);
        Audio out;
        out.resize (total);
        for (int i = 0; i < total; ++i)
        {
            const float inL = i < n ? a.ch[0][(size_t) i] : 0.0f, inR = i < n ? a.ch[1][(size_t) i] : 0.0f;
            const size_t iL = (size_t) (i % dL), iR = (size_t) (i % dR);
            float eL = bufL[iL], eR = bufR[iR];
            if (filt) { eL = lpL.process (hpL.process (eL)); eR = lpR.process (hpR.process (eR)); }
            if (ping)
            {
                bufL[iL] = 0.5f * (inL + inR) + eR * (float) fb;   // input enters left, then bounces
                bufR[iR] = eL * (float) fb;
            }
            else
            {
                bufL[iL] = inL + eL * (float) fb;
                bufR[iR] = inR + eR * (float) fb;
            }
            out.ch[0][(size_t) i] = inL * dryG + eL * wetG;
            out.ch[1][(size_t) i] = inR * dryG + eR * wetG;
        }
        // make sure the ring-out ends in silence
        const int fadeLen = std::min (ring, (int) (spb));
        for (int i = 0; i < fadeLen; ++i)
        {
            const float gn = (float) (0.5 + 0.5 * std::cos (kPi * i / std::max (1, fadeLen)));
            out.ch[0][(size_t) (total - fadeLen + i)] *= gn;
            out.ch[1][(size_t) (total - fadeLen + i)] *= gn;
        }
        a = std::move (out);
        tags.push_back ("delay");
    }

    // ---------------- AUTO PAN (Ableton Auto Pan Legacy-style) ----------------
    // Phase 0 = both sides move together (a rhythmic volume pulse); 180 = true left/right panning.
    if (s.on ("autopan"))
    {
        static const double rates[7] = { 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0 };   // in beats
        const double period = spb * rates[std::clamp (s.geti ("autopan.rate"), 0, 6)];
        const double amount = s.get ("autopan.amount") / 100.0, shape = s.get ("autopan.shape") / 100.0;
        const double phase = s.get ("autopan.phase") / 360.0, offset = s.get ("autopan.offset") / 360.0;
        const int wave = std::clamp (s.geti ("autopan.wave"), 0, 3);
        const bool invert = s.geti ("autopan.invert") == 1;
        std::vector<double> rnd (4096);
        for (auto& r : rnd) r = uni (rng);
        auto lfo = [&] (double ph) {   // 0..1
            const double fr = ph - std::floor (ph);
            double y;
            switch (wave)
            {
                case 0:  y = 0.5 + 0.5 * std::sin (2.0 * kPi * fr); break;
                case 1:  y = fr < 0.5 ? fr * 2.0 : 2.0 - fr * 2.0; break;
                case 2:  y = 1.0 - fr; break;
                default: y = rnd[(size_t) ((long long) std::floor (ph) & 4095)]; break;
            }
            if (shape > 0.0)   // push towards a square
            {
                const double k = 1.0 / std::max (0.02, 1.0 - shape * 0.98);
                y = std::clamp ((y - 0.5) * k + 0.5, 0.0, 1.0);
            }
            return invert ? 1.0 - y : y;
        };
        const float sm = (float) (1.0 - std::exp (-1.0 / (sr * 0.001)));   // 1 ms smoothing so jumps don't click
        float gL = 1.0f, gR = 1.0f;
        for (int i = 0; i < a.size(); ++i)
        {
            const double ph = i / period + offset;
            const float tL = (float) (1.0 - amount * lfo (ph)), tR = (float) (1.0 - amount * lfo (ph + phase));
            gL += sm * (tL - gL);
            gR += sm * (tR - gR);
            a.ch[0][(size_t) i] *= gL;
            a.ch[1][(size_t) i] *= gR;
        }
        tags.push_back ("autopan");
    }

    // ---------------- PRE STUTTER ----------------
    // Builds the stutter that plays in front of the vocal ("ro · rororo · rock"). Placed together with Lead In below.
    int vocalStart = 0, leadBars = 0;
    Audio stutAudio, leadAudio;
    if (s.on ("prestutter"))
    {
        static const double rates[3] = { 0.5, 0.25, 0.125 };      // step length in beats: 1/8, 1/16, 1/32
        static const double pieces[4] = { 0.0, 0.125, 0.25, 0.5 }; // piece size in beats (0 = Auto)
        const int variance = std::clamp ((int) std::lround (s.get ("prestutter.variance")), 1, 11);
        const bool gapOn = s.geti ("prestutter.gap") == 1;
        const double stepLen = spb * rates[std::clamp (s.geti ("prestutter.rate"), 0, 2)];
        const auto& groups = preStutterGroups (variance);
        const int totalSteps = preStutterSteps (variance, gapOn);
        const int onset = firstLoud (a, 0.03f);
        const int avail = a.size() - onset;

        // how much of the word each stutter grabs
        int piece;
        const int pieceIdx = std::clamp (s.geti ("prestutter.piece"), 0, 3);
        if (pieceIdx > 0) piece = (int) (spb * pieces[pieceIdx]);
        else
        {
            // Auto: the end of the first sound = the first clear dip in loudness 40-250 ms after the start
            piece = (int) (spb * 0.25);
            const int win = std::max (16, (int) (sr * 0.005));
            const int from = (int) (sr * 0.04), to = std::min (avail - win, (int) (sr * 0.25));
            float maxSoFar = 0.0f;
            std::vector<float> env;
            for (int p = 0; p + win <= std::min (avail, to + win); p += win)
            {
                double e = 0;
                for (int i = 0; i < win; ++i) e += 0.5 * (std::pow (a.ch[0][(size_t) (onset + p + i)], 2) + std::pow (a.ch[1][(size_t) (onset + p + i)], 2));
                env.push_back ((float) std::sqrt (e / win));
            }
            for (int k = 1; k + 1 < (int) env.size(); ++k)
            {
                maxSoFar = std::max (maxSoFar, env[(size_t) k - 1]);
                const int pos = k * win;
                if (pos < from) continue;
                if (env[(size_t) k] < 0.6f * maxSoFar && env[(size_t) k] <= env[(size_t) k - 1] && env[(size_t) k] <= env[(size_t) k + 1])
                {
                    piece = pos;
                    break;
                }
            }
        }
        piece = std::max (32, std::min (piece, avail));

        const int S = (int) std::round (totalSteps * stepLen);
        stutAudio.resize (S);
        int numHits = 0;
        for (int gq : groups) numHits += gq < 0 ? 8 : gq;
        const double build = s.get ("prestutter.build") / 100.0, rise = s.get ("prestutter.rise");
        const float vocalPeak = std::max (1e-4f, a.peak());
        double stepPos = 0.0;
        int hit = 0;
        for (size_t gi = 0; gi < groups.size(); ++gi)
        {
            const bool roll = groups[gi] < 0;
            const int hits = roll ? 8 : groups[gi];
            const double hitLen = roll ? stepLen * 0.5 : stepLen;
            // the piece, pitched for this group (Pitch Rise: each group a little higher, the word stays normal)
            const int len = std::max (16, std::min (piece, (int) hitLen));
            Audio chunk;
            chunk.resize (len);
            for (int c = 0; c < 2; ++c) std::copy (a.ch[c].begin() + onset, a.ch[c].begin() + onset + len, chunk.ch[c].begin());
            if (rise > 0.0) pitchShift (chunk, sr, rise * (double) (gi + 1) / (double) groups.size());
            for (auto& c : chunk.ch) fadeEdges (c, 0, len, std::max (4, (int) (sr * 0.0005)), std::min (len / 3, std::max (8, (int) (sr * 0.004))));
            for (int h = 0; h < hits; ++h, ++hit)
            {
                const int at = (int) std::round (stepPos + h * hitLen);
                const float g = (float) (1.0 - build + build * (numHits > 1 ? (double) hit / (numHits - 1) : 1.0));
                for (int c = 0; c < 2; ++c)
                    for (int i = 0; i < len && at + i < S; ++i) stutAudio.ch[c][(size_t) (at + i)] += chunk.ch[c][(size_t) i] * g;
            }
            stepPos += hits * hitLen + stepLen;   // one-step gap after each group
        }
        (void) vocalPeak;
        tags.push_back ("prestutter" + std::to_string (variance));
    }

    // ---------------- 14. LEAD IN ----------------
    if (leadOn)
    {
        static const double leadLens[3] = { 0.5, 1.0, 2.0 };
        static const double srcSizes[4] = { 0.125, 0.25, 0.5, 1.0 };   // in beats
        const double barsLead = leadLens[std::clamp (s.geti ("leadin.length"), 0, 2)];
        const int style = s.geti ("leadin.style");   // 0 swell, 1 roll, 2 both
        const int leadLen = (int) std::round (barsLead * bar);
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

        leadAudio = std::move (lead);
        tags.push_back ("leadin");
    }

    // ---------------- place Pre Stutter + Lead In in front of the vocal ----------------
    // Both end exactly where the vocal starts; the front is padded to whole bars so the vocal lands on a bar line.
    const int chimeLead = chimeMode > 0 ? (int) std::round (2.0 * spb) : 0;   // "ding" 2 beats before the vocal, "dong" 1 beat before
    if (stutAudio.size() > 0 || leadAudio.size() > 0 || chimeLead > 0)
    {
        const int front = std::max ({ stutAudio.size(), leadAudio.size(), chimeLead });
        leadBars = std::max (1, (int) std::ceil (front / bar - 1e-6));
        const int prefix = (int) std::round (leadBars * bar);
        Audio out;
        out.resize (prefix + a.size());
        for (int c = 0; c < 2; ++c)
        {
            for (int i = 0; i < leadAudio.size(); ++i) out.ch[c][(size_t) (prefix - leadAudio.size() + i)] += leadAudio.ch[c][(size_t) i];
            for (int i = 0; i < stutAudio.size(); ++i) out.ch[c][(size_t) (prefix - stutAudio.size() + i)] += stutAudio.ch[c][(size_t) i];
            for (int i = 0; i < a.size(); ++i) out.ch[c][(size_t) (prefix + i)] += a.ch[c][(size_t) i];
            for (int i = 0; i < chimeAudio.size() && prefix - chimeLead + i < out.size(); ++i)
                out.ch[c][(size_t) (prefix - chimeLead + i)] += chimeAudio.ch[c][(size_t) i];
        }
        a = std::move (out);
        vocalStart = prefix;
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

    // ---------------- LEAD OUT (mirror of Lead In) ----------------
    // Built here from the end of the vocal; placed after Tail Out so both start together where the vocal ends.
    Audio leadOutAudio;
    int vocalEnd = a.size();
    if (s.on ("leadout"))
    {
        static const double lens[3] = { 0.5, 1.0, 2.0 };
        static const double srcSizes[4] = { 0.125, 0.25, 0.5, 1.0 };   // in beats
        const double barsOut = lens[std::clamp (s.geti ("leadout.length"), 0, 2)];
        const int style = s.geti ("leadout.style");   // 0 swell, 1 roll, 2 both
        const int outLen = (int) std::round (barsOut * bar);
        const float pk = std::max (1e-6f, a.peak());
        vocalEnd = vocalStart;
        for (int i = a.size() - 1; i >= vocalStart; --i)
            if (std::abs (a.ch[0][(size_t) i]) > pk * 0.03f || std::abs (a.ch[1][(size_t) i]) > pk * 0.03f) { vocalEnd = i + 1; break; }
        const int chunkLen = std::max (16, std::min (vocalEnd - vocalStart, (int) (spb * srcSizes[std::clamp (s.geti ("leadout.source"), 0, 3)])));
        const int chunkStart = vocalEnd - chunkLen;
        const double curve = 1.0 + s.get ("leadout.curve") / 100.0 * 4.0;
        leadOutAudio.resize (outLen);

        if (style == 0 || style == 2)
        {
            // Swell: the last sound washes away into a big reverb (Lead In's swell, played forwards)
            Reverb rv (sr, 0.80 + 0.199 * s.get ("leadout.size") / 100.0, 0.15);
            Audio sw;
            sw.resize (outLen);
            for (int i = 0; i < chunkLen; ++i)   // prime the reverb with the last sound so the wash starts full
            {
                const float w = (float) std::sin (kPi * i / chunkLen);
                const float m = 0.5f * (a.ch[0][(size_t) (chunkStart + i)] + a.ch[1][(size_t) (chunkStart + i)]) * w;
                rv.tick (0, m);
                rv.tick (1, m);
            }
            for (int i = 0; i < outLen; ++i)
            {
                sw.ch[0][(size_t) i] = rv.tick (0, 0.0f);
                sw.ch[1][(size_t) i] = rv.tick (1, 0.0f);
            }
            for (int i = 0; i < outLen; ++i)
            {
                const float env = (float) std::pow (1.0 - (double) i / outLen, curve);
                sw.ch[0][(size_t) i] *= env;
                sw.ch[1][(size_t) i] *= env;
            }
            const float g = 0.9f * pk / std::max (1e-6f, sw.peak()) * (style == 2 ? 0.8f : 1.0f);
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < outLen; ++i) leadOutAudio.ch[c][(size_t) i] += sw.ch[c][(size_t) i] * g;
        }
        if (style == 1 || style == 2)
        {
            // Roll: the last piece repeats slower and slower as it fades (Lead In's roll, backwards)
            const double secs[4] = { 0.0625, barsOut >= 1.0 ? 0.125 : 0.0625, barsOut >= 1.0 ? 0.25 : 0.125, barsOut >= 1.0 ? 0.5 : 0.25 };
            float chunkPk = 1e-4f;
            for (int i = 0; i < chunkLen; ++i) chunkPk = std::max (chunkPk, std::abs (a.ch[0][(size_t) (chunkStart + i)]));
            const float g = 0.8f * pk / chunkPk * (style == 2 ? 0.85f : 1.0f);
            for (int sec = 0; sec < 4; ++sec)
            {
                const int secStart = (int) std::round (outLen * sec / 4.0), secEnd = (int) std::round (outLen * (sec + 1) / 4.0);
                const int interval = std::max (16, (int) (spb * secs[sec]));
                for (int p = secStart; p < secEnd; p += interval)
                {
                    const int l = std::min ({ interval, chunkLen, secEnd - p });
                    const float env = (float) (0.88 * std::pow (1.0 - (double) p / outLen, curve * 0.6));
                    for (int c = 0; c < 2; ++c)
                    {
                        std::vector<float> hit ((size_t) l);
                        for (int i = 0; i < l; ++i) hit[(size_t) i] = a.ch[c][(size_t) (chunkStart + i)];
                        fadeEdges (hit, 0, l, std::min (fadeShort, l / 4), std::min (fadeShort * 2, l / 3));
                        for (int i = 0; i < l; ++i) leadOutAudio.ch[c][(size_t) (p + i)] += hit[(size_t) i] * g * env;
                    }
                }
            }
        }
        for (auto& c : leadOutAudio.ch) fadeEdges (c, 0, outLen, (int) (sr * 0.002), (int) (sr * 0.02));   // ends in silence
        const float lp = leadOutAudio.peak();
        if (lp > 0.9f * pk)   // never louder than the vocal itself
            for (auto& c : leadOutAudio.ch)
                for (auto& x : c) x *= 0.9f * pk / lp;
        tags.push_back ("leadout");
    }

    // ---------------- TAIL OUT ----------------
    if (s.on ("tailout"))
    {
        static const double tailBeats[5] = { 1.0, 2.0, 4.0, 8.0, 16.0 };
        static const double echoBeats[4] = { 1.0, 0.5, 0.75, 2.0 / 3.0 };
        const int style = std::clamp (s.geti ("tailout.style"), 0, 2);   // echo, reverb, both
        const int tailLen = (int) std::round (spb * tailBeats[std::clamp (s.geti ("tailout.length"), 0, 4)]);
        const double fb = 0.15 + 0.77 * s.get ("tailout.feedback") / 100.0, darken = s.get ("tailout.darken") / 100.0;
        const bool lastWord = s.geti ("tailout.feed") == 1;
        const int oldLen = a.size();
        const float pk = std::max (1e-6f, a.peak());

        // what goes into the echo / reverb
        int ws = vocalStart, we = oldLen;
        if (lastWord)
        {
            we = vocalStart;
            for (int i = oldLen - 1; i >= vocalStart; --i)
                if (std::abs (a.ch[0][(size_t) i]) > pk * 0.03f || std::abs (a.ch[1][(size_t) i]) > pk * 0.03f) { we = i + 1; break; }
            int lastAudible = -1;
            if (chopOn)
                for (int k = (int) steps.size() - 1; k >= 0 && lastAudible < 0; --k)
                {
                    const int st0 = vocalStart + steps[(size_t) k].start, en0 = std::min (oldLen, st0 + steps[(size_t) k].len);
                    for (int i = st0; i < en0; ++i)
                        if (std::abs (a.ch[0][(size_t) i]) > pk * 0.03f || std::abs (a.ch[1][(size_t) i]) > pk * 0.03f) { lastAudible = k; break; }
                }
            if (lastAudible >= 0)
                ws = vocalStart + steps[(size_t) lastAudible].start;   // the last chop slice you can hear
            else
            {
                // walk back to the silence before the last word (gap of 40 ms or more)
                const int win = std::max (16, (int) (sr * 0.01)), need = 4;
                int quiet = 0;
                ws = std::max (vocalStart, we - (int) spb);
                for (int p = we - win; p >= std::max (vocalStart, we - (int) spb); p -= win)
                {
                    double e = 0;
                    for (int i = 0; i < win; ++i) e = std::max (e, (double) std::abs (a.ch[0][(size_t) (p + i)]));
                    quiet = e < pk * 0.02 ? quiet + 1 : 0;
                    if (quiet >= need) { ws = p + need * win; break; }
                }
            }
            ws = std::clamp (ws, vocalStart, std::max (vocalStart, we - (int) (spb / 8)));
        }

        Audio out;
        out.resize (oldLen + tailLen);
        for (int c = 0; c < 2; ++c) std::copy (a.ch[c].begin(), a.ch[c].end(), out.ch[c].begin());

        const int dly = std::max (16, (int) std::round (spb * echoBeats[std::clamp (s.geti ("tailout.time"), 0, 3)]));
        std::vector<float> dl0 ((size_t) dly, 0.0f), dl1 ((size_t) dly, 0.0f);
        OnePole lp0, lp1;
        const double fc = 12000.0 * std::pow (1200.0 / 12000.0, darken);
        lp0.set (fc, sr); lp1.set (fc, sr);
        Reverb rv (sr, 0.6 + 0.39 * s.get ("tailout.size") / 100.0, 0.15 + 0.6 * darken);
        const float wetGain = lastWord ? 1.0f : 0.6f;
        const int edge = (int) (sr * 0.004);
        for (int i = 0; i < oldLen + tailLen; ++i)
        {
            float in0 = 0.0f, in1 = 0.0f;
            if (i >= ws && i < we)
            {
                const float e = std::min ({ 1.0f, (float) (i - ws) / edge, (float) (we - 1 - i) / edge });
                in0 = a.ch[0][(size_t) i] * e;
                in1 = a.ch[1][(size_t) i] * e;
            }
            float w0 = 0.0f, w1 = 0.0f;
            float e0 = 0.0f, e1 = 0.0f;
            if (style != 1)   // ping-pong echo, darker on every repeat
            {
                const size_t di = (size_t) (i % dly);
                e0 = dl0[di];
                e1 = dl1[di];
                dl0[di] = lp0.process (0.5f * (in0 + in1) + e1 * (float) fb);
                dl1[di] = lp1.process (e0 * (float) fb);
                w0 += e0 * (style == 2 ? 0.7f : 0.9f);
                w1 += e1 * (style == 2 ? 0.7f : 0.9f);
            }
            if (style != 0)
            {
                const float rin = style == 2 ? 0.5f * (in0 + in1) + 0.5f * (e0 + e1) : in0 + in1;
                w0 += rv.tick (0, rin) * (style == 2 ? 0.7f : 0.9f);
                w1 += rv.tick (1, rin) * (style == 2 ? 0.7f : 0.9f);
            }
            out.ch[0][(size_t) i] += w0 * wetGain;
            out.ch[1][(size_t) i] += w1 * wetGain;
        }
        // the tail always fades fully to silence by the end of the file
        for (int i = 0; i < tailLen; ++i)
        {
            const double x = (double) i / tailLen;
            const float gn = x < 0.35 ? 1.0f : (float) (0.5 + 0.5 * std::cos (kPi * (x - 0.35) / 0.65));
            out.ch[0][(size_t) (oldLen + i)] *= gn;
            out.ch[1][(size_t) (oldLen + i)] *= gn;
        }
        a = std::move (out);
        tags.push_back ("tailout");
    }

    // ---------------- place Lead Out (overlaps Tail Out; the end is padded to whole bars) ----------------
    if (leadOutAudio.size() > 0)
    {
        const int needEnd = std::max (a.size(), vocalEnd + leadOutAudio.size());
        const int newLen = vocalStart + (int) std::round (std::ceil ((needEnd - vocalStart) / bar - 1e-6) * bar);
        Audio out;
        out.resize (std::max (newLen, a.size()));
        for (int c = 0; c < 2; ++c)
        {
            std::copy (a.ch[c].begin(), a.ch[c].end(), out.ch[c].begin());
            for (int i = 0; i < leadOutAudio.size(); ++i) out.ch[c][(size_t) (vocalEnd + i)] += leadOutAudio.ch[c][(size_t) i];
        }
        a = std::move (out);
    }

    // ---------------- chime after the announcement ----------------
    if (chimeMode == 2 && chimeAudio.size() > 0)
    {
        const float pk = std::max (1e-6f, a.peak());
        int lastLoud = vocalStart;
        for (int i = a.size() - 1; i >= vocalStart; --i)
            if (std::abs (a.ch[0][(size_t) i]) > pk * 0.05f || std::abs (a.ch[1][(size_t) i]) > pk * 0.05f) { lastLoud = i; break; }
        const int at = lastLoud + (int) std::round (spb / 2.0);
        const int needEnd = std::max (a.size(), at + chimeAudio.size());
        const int newLen = vocalStart + (int) std::round (std::ceil ((needEnd - vocalStart) / bar - 1e-6) * bar);
        Audio out;
        out.resize (std::max (newLen, a.size()));
        for (int c = 0; c < 2; ++c)
        {
            std::copy (a.ch[c].begin(), a.ch[c].end(), out.ch[c].begin());
            for (int i = 0; i < chimeAudio.size(); ++i) out.ch[c][(size_t) (at + i)] += chimeAudio.ch[c][(size_t) i];
        }
        a = std::move (out);
    }

    // ---------------- OTT (global, runs last) ----------------
    // Three-band upward + downward compression in the style of the famous "over the top" preset. Depth = dry/wet.
    if (s.geti ("ott") == 1 && s.get ("ott.depth") > 0.0)
    {
        const double depth = s.get ("ott.depth") / 100.0;
        const int n = a.size();
        const Audio dry = a;
        Audio band[3];
        for (auto& b : band) b.resize (n);
        for (int c = 0; c < 2; ++c)
        {
            // Linkwitz-Riley (2 x Butterworth) crossovers at 88 Hz and 2.5 kHz
            Biquad l1, l2, h1, h2, m1, m2, k1, k2;
            l1.set (false, 88.3, 0.7071, sr); l2.set (false, 88.3, 0.7071, sr);
            h1.set (true, 88.3, 0.7071, sr);  h2.set (true, 88.3, 0.7071, sr);
            m1.set (false, 2500.0, 0.7071, sr); m2.set (false, 2500.0, 0.7071, sr);
            k1.set (true, 2500.0, 0.7071, sr);  k2.set (true, 2500.0, 0.7071, sr);
            for (int i = 0; i < n; ++i)
            {
                const float x = a.ch[c][(size_t) i];
                band[0].ch[c][(size_t) i] = l2.process (l1.process (x));
                const float rest = h2.process (h1.process (x));
                band[1].ch[c][(size_t) i] = m2.process (m1.process (rest));
                band[2].ch[c][(size_t) i] = k2.process (k1.process (rest));
            }
        }
        static const double att[3] = { 0.0135, 0.0224, 0.0135 }, rel[3] = { 0.132, 0.282, 0.132 }, makeupDb[3] = { 6.0, 3.0, 6.0 };
        Audio out;
        out.resize (n);
        for (int b = 0; b < 3; ++b)
        {
            // thresholds follow this band's own loudest level, so quiet and loud vocals react the same way
            // level detector: fast RMS, then attack/release smoothing in decibels (recovers like a real compressor)
            const double aA = std::exp (-1.0 / (sr * att[b])), aR = std::exp (-1.0 / (sr * rel[b])), aMs = std::exp (-1.0 / (sr * 0.005));
            std::vector<float> envDb ((size_t) n);
            double ms = 0.0, lev = -120.0, peakDb = -120.0;
            for (int i = 0; i < n; ++i)
            {
                const double x0 = band[b].ch[0][(size_t) i], x1 = band[b].ch[1][(size_t) i];
                ms = aMs * ms + (1.0 - aMs) * std::max (x0 * x0, x1 * x1);
                const double inst = 10.0 * std::log10 (ms * 2.0 + 1e-12);
                lev = inst > lev ? aA * lev + (1 - aA) * inst : aR * lev + (1 - aR) * inst;
                envDb[(size_t) i] = (float) lev;
                peakDb = std::max (peakDb, lev);
            }
            const double thrDown = peakDb - 18.0, thrUp = peakDb - 30.0, floorDb = peakDb - 60.0;
            for (int i = 0; i < n; ++i)
            {
                const double L = envDb[(size_t) i];
                double gDb = 0.0;
                if (L > thrDown) gDb = -(L - thrDown) * (1.0 - 1.0 / 66.7);                   // squash the loud parts
                else if (L < thrUp && L > floorDb)                                              // lift the quiet details
                    gDb = std::min (24.0, (thrUp - L) * (1.0 - 1.0 / 4.17)) * std::min (1.0, (L - floorDb) / 10.0);
                const float g = (float) std::pow (10.0, (gDb + makeupDb[b]) / 20.0);
                out.ch[0][(size_t) i] += band[b].ch[0][(size_t) i] * g;
                out.ch[1][(size_t) i] += band[b].ch[1][(size_t) i] * g;
            }
        }
        // match the dry loudness (+4 dB, OTT is meant to sound denser), then a fast limiter catches the transient spikes
        double eD = 1e-12, eO = 1e-12;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) { eD += (double) dry.ch[c][(size_t) i] * dry.ch[c][(size_t) i]; eO += (double) out.ch[c][(size_t) i] * out.ch[c][(size_t) i]; }
        const float og = (float) std::min (30.0, std::sqrt (eD / eO) * std::pow (10.0, 4.0 / 20.0));
        const float ceiling = std::max (0.05f, std::min (0.95f, dry.peak()));
        const double limRel = std::exp (-1.0 / (sr * 0.060));
        double lg = 1.0;
        for (int i = 0; i < n; ++i)
        {
            const float x0 = out.ch[0][(size_t) i] * og, x1 = out.ch[1][(size_t) i] * og;
            const double need = std::min (1.0, (double) (ceiling / std::max (1e-9f, std::max (std::abs (x0), std::abs (x1)))));
            lg = need < lg ? need : limRel * lg + (1.0 - limRel) * need;   // instant attack, 60 ms release
            const float g = (float) lg;
            a.ch[0][(size_t) i] = (float) (dry.ch[0][(size_t) i] * (1.0 - depth) + x0 * g * depth);
            a.ch[1][(size_t) i] = (float) (dry.ch[1][(size_t) i] * (1.0 - depth) + x1 * g * depth);
        }
        tags.push_back ("ott");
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
    if (s.on ("delay")) R.summary += " + delay ring-out";
    if (s.on ("tailout")) R.summary += " + tail";
    if (s.on ("leadout")) R.summary += " + lead out";
    if (s.geti ("ott") == 1) R.summary += " + OTT";
    if (s.on ("prestutter")) R.summary += " + pre stutter";
    if (leadOn) R.summary += " + lead in";
    if (chimeMode > 0) R.summary += chimeMode == 2 ? " + chimes" : " + chime";
    if (vocalStart > 0) R.summary += ", vocal at bar " + std::to_string (leadBars + 1);

    for (size_t i = 0; i < tags.size(); ++i) R.tag += (i ? "-" : "") + tags[i];
    if (R.tag.empty()) R.tag = "trim";
    R.audio = std::move (a);
    R.vocalStart = vocalStart;
    R.leadBars = leadBars;
    R.ok = true;
    return R;
}
} // namespace vox
