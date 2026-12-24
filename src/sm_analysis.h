// sm_analysis.h - takes a recording apart so it can be morphed: worker thread or tools only (it allocates).
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// What comes out (struct Sample) is what one corner of the square needs:
//   64 partials   their level at up to 256 moments of the recording (every 4 ms in the attack), and each one's tuning
//   pitch line    how far the recording is from its root at each moment (vibrato, a slide, an 808's fall)
//   16 noise bands  breath, bow, hiss, drums: what is left between the partials
//   body          the spectral envelope in 16 stretches of time, so formants can stay put while the key changes
//   the recording itself, for Real Attack and Real
//
// How. A pitched sound: its root comes from the normalised square difference (McLeod), the pitch line from the same
// measure followed outwards from the loudest moment. Every partial is then measured by projecting four periods of the
// recording on it, at the frequency it has at that moment; its own tuning (a piano's stretch) from how fast its phase
// turns. A sound with no single pitch (chords, bells, loops, drums): the partials are the up to 64 tones that stand
// out of the averaged spectrum. The noise is read in the gaps between partials, from the quiet quarter of the bins.
#pragma once
#include "sm_models.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace sm {

constexpr float kMaxSeconds = 12.0f;
constexpr int kMaxFrames = 256, kDense = 40, kSegs = 16, kPad = 4;
constexpr float kDenseStep = 0.004f;
constexpr double kPiD = 3.14159265358979323846;
typedef float af4 __attribute__((vector_size(16), aligned(4)));

struct Audio                       // one recording as it comes from the file
{
    std::vector<float> L, R;       // R empty: mono
    float rate = 44100.0f;
    std::string name, path;
    double fileSeconds = 0;
};

struct Sample
{
    std::string name;
    bool pitched = false, decays = false, rhythmic = false;   // rhythmic: a loop, it goes round as a whole
    float root = 60.0f, rootHz = 261.6256f;      // the key at which it sounds as recorded
    float rate = 44100.0f, seconds = 0.0f, fileSeconds = 0.0f, tonal = 0.0f;
    int frames = 0, parts = 0;                   // moments measured, partials in use
    float step1 = kDenseStep;                    // spacing of the moments after the dense attack
    float ratio[NP] = {}, lr[NP] = {};           // each partial's frequency / rootHz, and its log2
    std::vector<float> A, N, bend;               // frames x NP and x NB (square roots of levels), frames (semitones)
    float env[kSegs][NE] = {};                   // body: log2 level over log frequency
    float part[kSegs][NP] = {};                  // mean power of each partial in those stretches
    std::vector<float> pcm;                      // kPad frames, the recording, kPad frames; interleaved when stereo
    int channels = 1, length = 0;                // length in frames, without the padding
    float gain = 1.0f;                           // brings the recording to the level of the partials
    float loopA = 0.0f, loopB = 0.0f;            // the steady part, in seconds

    float timeOf(int f) const { return f <= kDense ? f * kDenseStep : kDense * kDenseStep + (f - kDense) * step1; }
    void place(float t, int& f, float& frac) const
    {
        const float d = kDense * kDenseStep;
        const float x = t <= d ? t / kDenseStep : kDense + (t - d) / step1;
        if (!(x > 0)) { f = 0; frac = 0; return; }
        if (x >= frames - 1) { f = frames - 2; frac = 1; return; }
        f = (int)x;
        frac = x - (float)f;
    }
};

// ---- FFT ------------------------------------------------------------------------------------------------------------
class Fft
{
public:
    explicit Fft(int size) : n(size), tw((size_t)size / 2), rev((size_t)size)
    {
        for (int i = 0; i < n / 2; ++i) tw[(size_t)i] = { (float)std::cos(2 * kPiD * i / n), (float)-std::sin(2 * kPiD * i / n) };
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t)i] = r; }
    }
    void run(std::complex<float>* a, bool inverse) const
    {
        for (int i = 0; i < n; ++i) if (rev[(size_t)i] > i) std::swap(a[i], a[rev[(size_t)i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len / 2, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int k = 0; k < half; ++k)
                {
                    const std::complex<float> w = tw[(size_t)(k * step)];
                    const float wi = inverse ? -w.imag() : w.imag();
                    const float br = a[i + k + half].real(), bi = a[i + k + half].imag();
                    const float tr = br * w.real() - bi * wi, ti = br * wi + bi * w.real();
                    const float ar = a[i + k].real(), ai = a[i + k].imag();
                    a[i + k] = { ar + tr, ai + ti };
                    a[i + k + half] = { ar - tr, ai - ti };
                }
        }
        if (inverse) { const float g = 1.0f / (float)n; for (int i = 0; i < n; ++i) a[i] *= g; }
    }
    const int n;
private:
    std::vector<std::complex<float>> tw;
    std::vector<int> rev;
};

class Analyser
{
    typedef std::vector<float> Vec;
    std::function<bool(Sample&)> known;

    // a windowed-sinc resampler, `step` input samples per output sample
    static Vec resample(const Vec& x, double step, size_t maxOut)
    {
        constexpr int kZeros = 12, kRes = 128;
        Vec table((size_t)(kZeros * kRes + 2));
        for (size_t i = 0; i < table.size(); ++i)
        {
            const double u = (double)i / kRes, w = u / kZeros;
            const double win = w >= 1.0 ? 0.0 : 0.42 + 0.5 * std::cos(kPiD * w) + 0.08 * std::cos(2 * kPiD * w);
            table[i] = (float)((u == 0.0 ? 1.0 : std::sin(kPiD * u) / (kPiD * u)) * win);
        }
        const double fc = std::min(1.0, 1.0 / step) * 0.95, reach = kZeros / fc;
        const size_t n = std::min(maxOut, (size_t)((double)x.size() / step));
        Vec y(n);
        for (size_t i = 0; i < n; ++i)
        {
            const double c = (double)i * step;
            const long a = std::max(0L, (long)std::ceil(c - reach)), b = std::min((long)x.size() - 1, (long)std::floor(c + reach));
            float s = 0.0f;
            for (long k = a; k <= b; ++k)
            {
                const float u = (float)(std::fabs((double)k - c) * fc * kRes);
                const int q = std::min((int)u, kZeros * kRes);
                s += x[(size_t)k] * (table[(size_t)q] + (table[(size_t)q + 1] - table[(size_t)q]) * (u - (float)q));
            }
            y[i] = (float)(s * fc);
        }
        return y;
    }

    // The root (from GreasyCratez Spoolz): the normalised square difference over many windows of the loud part; the
    // answer is the average of the ones that agree. False when too few of them hear a pitch.
    static bool detectPitch(const Vec& in, float rate, float& midi)
    {
        const double dec = std::max(1.0, (double)rate / 12000.0);
        const Vec x = dec > 1.01 ? resample(in, dec, 12000 * 8) : in;
        const double sr = rate / dec;
        constexpr int W = 1024, N = 2048;
        if (x.size() < (size_t)W + 8) return false;
        const Fft fft(N);
        const int hops = (int)std::min<size_t>(48, (x.size() - W) / 256 + 1);
        const double hop = hops > 1 ? (double)(x.size() - W) / (hops - 1) : 0.0;
        std::vector<double> level((size_t)hops);
        double top = 0;
        for (int h = 0; h < hops; ++h)
        {
            const float* p = &x[(size_t)(h * hop)];
            double e = 0;
            for (int i = 0; i < W; ++i) e += (double)p[i] * p[i];
            level[(size_t)h] = e;
            top = std::max(top, e);
        }
        std::vector<std::complex<float>> z((size_t)N);
        std::vector<double> found;
        int loud = 0;
        for (int h = 0; h < hops; ++h)
        {
            if (level[(size_t)h] < 0.03 * top || top <= 0) continue;
            ++loud;
            const float* p = &x[(size_t)(h * hop)];
            double mean = 0;
            for (int i = 0; i < W; ++i) mean += p[i];
            mean /= W;
            for (int i = 0; i < N; ++i) z[(size_t)i] = i < W ? std::complex<float>((float)(p[i] - mean), 0) : std::complex<float>(0, 0);
            fft.run(z.data(), false);
            for (auto& v : z) v = std::norm(v);
            fft.run(z.data(), true);
            double m = 0;
            for (int i = 0; i < W; ++i) m += 2.0 * (p[i] - mean) * (p[i] - mean);
            const int hi = std::min(W - 200, (int)(sr / 30.0)), lo = std::max(3, (int)(sr / 2200.0));
            std::vector<double> q((size_t)hi + 1);
            for (int t = 0; t <= hi; ++t)
            {
                q[(size_t)t] = m > 1e-12 ? 2.0 * z[(size_t)t].real() / m : 0.0;
                const double a = p[t] - mean, b = p[W - 1 - t] - mean;
                m -= a * a + b * b;
            }
            int t = 1;
            while (t < hi && q[(size_t)t] > 0) ++t;             // past the peak at zero
            auto top3 = [&](int k) { const double a = q[(size_t)k - 1], b = q[(size_t)k], c = q[(size_t)k + 1], d = a - 2 * b + c; return b >= a && b >= c && d < -1e-12 ? std::min(1.0, b - (a - c) * (a - c) / (8 * d)) : b; };
            double best = 0;
            for (int k = std::max(std::max(t, lo), 1); k < hi; ++k) best = std::max(best, top3(k));
            if (best < 0.72) continue;
            for (int k = std::max(std::max(t, lo), 1); k < hi; ++k)
                if (top3(k) >= (k < 24 ? 0.86 : 0.92) * best && q[(size_t)k] >= q[(size_t)k - 1] && q[(size_t)k] >= q[(size_t)k + 1])
                {
                    const double a = q[(size_t)k - 1], b = q[(size_t)k], c = q[(size_t)k + 1], d = a - 2 * b + c;
                    const double lag = k + (std::fabs(d) > 1e-12 ? 0.5 * (a - c) / d : 0.0);
                    found.push_back(69.0 + 12.0 * std::log2(sr / lag / 440.0));
                    break;
                }
        }
        if (found.size() < 2 && !(found.size() == 1 && loud == 1)) return false;
        std::vector<double> s = found;
        std::sort(s.begin(), s.end());
        const double mid = s[s.size() / 2];
        double sum = 0;
        int agree = 0;
        for (double v : found) if (std::fabs(v - mid) < 0.7) { sum += v; ++agree; }
        if (agree * 100 < loud * 45) return false;
        midi = (float)(sum / agree);
        return true;
    }

    // ---- projections: how much of a sine of `hz` is in the recording round sample c -----------------------------------
    const Vec* x_ = nullptr;
    float rate_ = 44100;
    Vec win_, seg_;
    double winSum_ = 1;
    int winN_ = 0;
    void cut(double centre, int n)                        // the windowed stretch every projection of a moment shares
    {
        n &= ~3;
        if (n != winN_)
        {
            winN_ = n;
            win_.resize((size_t)n); seg_.resize((size_t)n);
            for (int i = 0; i < n; ++i) win_[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2 * kPiD * (i + 0.5) / n));
        }
        const long a = (long)std::lround(centre) - n / 2, len = (long)x_->size();
        double in = 0, all = 0;
        for (int i = 0; i < n; ++i)
        {
            const long k = a + i;
            const bool there = k >= 0 && k < len;
            seg_[(size_t)i] = there ? win_[(size_t)i] * (*x_)[(size_t)k] : 0.0f;
            all += win_[(size_t)i];
            if (there) in += win_[(size_t)i];
        }
        winSum_ = std::max(in, 0.3 * all);                // at the edges only what is there counts
    }
    void project4(const double* hz, std::complex<float>* out) const     // phases are those at the centre
    {
        af4 c, s, X, Y, re = { 0, 0, 0, 0 }, im = { 0, 0, 0, 0 };
        for (int k = 0; k < 4; ++k)
        {
            const double w = 2 * kPiD * hz[k] / rate_, p = -w * (winN_ / 2);
            c[k] = (float)std::cos(w); s[k] = (float)std::sin(w);
            X[k] = (float)std::cos(p); Y[k] = (float)std::sin(p);
        }
        for (int i = 0; i < winN_; ++i)
        {
            const float v = seg_[(size_t)i];
            re += X * v; im -= Y * v;
            const af4 t = X * c - Y * s;
            Y = X * s + Y * c;
            X = t;
        }
        const float g = (float)(2.0 / winSum_);
        for (int k = 0; k < 4; ++k) out[k] = { re[k] * g, im[k] * g };
    }

public:
    // forceMidi > 0: the root is known (a factory sample). forceFree: treat it as having no single pitch.
    // known: fills in an analysis made earlier (the factory samples have one beside them), false when it has none.
    static std::shared_ptr<Sample> run(const Audio& a, float forceMidi = -1.0f, bool forceFree = false, std::function<bool(Sample&)> known = nullptr)
    {
        Analyser z;
        z.known = std::move(known);
        return z.work(a, forceMidi, forceFree);
    }

private:
    std::shared_ptr<Sample> work(const Audio& a, float forceMidi, bool forceFree)
    {
        auto out = std::make_shared<Sample>();
        Sample& s = *out;
        const size_t len = std::min(a.L.size(), (size_t)(kMaxSeconds * a.rate));
        const bool stereo = a.R.size() >= len && !a.R.empty();
        Vec x(len);
        double dc = 0;
        for (size_t i = 0; i < len; ++i) { x[i] = stereo ? 0.5f * (a.L[i] + a.R[i]) : a.L[i]; dc += x[i]; }
        dc /= (double)std::max<size_t>(1, len);
        double eMono = 0, eBoth = 0;
        for (size_t i = 0; i < len; ++i) { x[i] -= (float)dc; eMono += x[i] * x[i]; if (stereo) eBoth += 0.5 * ((double)a.L[i] * a.L[i] + (double)a.R[i] * a.R[i]); }
        if (stereo && eMono < 0.05 * eBoth) for (size_t i = 0; i < len; ++i) x[i] = a.L[i];     // out of phase: one side
        x_ = &x; rate_ = a.rate;
        s.name = a.name; s.rate = a.rate; s.seconds = (float)len / a.rate; s.fileSeconds = (float)a.fileSeconds;
        s.channels = stereo ? 2 : 1; s.length = (int)len;
        s.pcm.assign((len + 2 * kPad) * (size_t)s.channels, 0.0f);
        for (size_t i = 0; i < len; ++i)
        {
            s.pcm[(i + kPad) * (size_t)s.channels] = a.L[i];
            if (stereo) s.pcm[(i + kPad) * 2 + 1] = a.R[i];
        }
        if (known && known(s)) return out;
        const float dense = kDense * kDenseStep;
        if (s.seconds <= dense + 0.02f) { s.frames = std::max(4, (int)(s.seconds / kDenseStep) + 1); s.step1 = kDenseStep; }
        else
        {
            const int rest = std::min(kMaxFrames - kDense - 1, std::max(2, (int)((s.seconds - dense) / 0.012f)));
            s.step1 = (s.seconds - dense) / (float)rest;
            s.frames = kDense + rest + 1;
        }
        s.A.assign((size_t)s.frames * NP, 0.0f);
        s.N.assign((size_t)s.frames * NB, 0.0f);
        s.bend.assign((size_t)s.frames, 0.0f);

        float midi = 60.0f;
        s.pitched = !forceFree && detectPitch(x, a.rate, midi);
        if (s.pitched)
        {
            s.root = midi;
            s.rootHz = 440.0f * std::exp2((midi - 69.0f) / 12.0f);
            follow(s, x);
            tunePartials(s);
            measure(s);
            if (!(forceMidi > 0) && (s.tonal < 0.45f || bellLike(s))) s.pitched = false;    // a drum with a hum; a bell or a chord
        }
        if (!s.pitched)
        {
            s.root = 60.0f; s.rootHz = 261.6256f;
            std::fill(s.bend.begin(), s.bend.end(), 0.0f);
            pickTones(s, x);
            measure(s);
        }
        measureNoise(s, x);
        level(s);
        body(s);
        for (int h = 0; h < NP; ++h) s.lr[h] = std::log2(std::max(0.02f, s.ratio[h]));
        for (float& v : s.A) v = std::sqrt(v);
        for (float& v : s.N) v = std::sqrt(v);
        return out;
    }

    // the pitch line: the period, followed from the loudest moment to both ends
    void follow(Sample& s, const Vec& x)
    {
        const double dec = std::max(1.0, std::floor(rate_ / (60.0 * s.rootHz)));
        const Vec y = dec > 1.01 ? resample(x, dec, x.size()) : x;
        const double r2 = rate_ / dec, P0 = r2 / s.rootHz;
        const long len = (long)y.size();
        auto period = [&](double centre, double prev, double& clear) {
            const int lo = std::max(2, (int)(std::max(prev * 0.80, P0 / 3.0))), hi = (int)(std::min(prev * 1.25, P0 * 3.0)) + 1, W = (int)(2.2 * prev);
            double best = -1, lag = prev;
            std::vector<double> q((size_t)(hi - lo + 3), 0.0);
            for (int t = lo - 1; t <= hi + 1; ++t)
            {
                const long o = std::max(0L, std::min((long)std::lround(centre - 0.5 * (W + t)), len - W - t));   // never past the ends
                double c = 0, e = 1e-12;
                for (int i = 0; i < W; ++i)
                {
                    const long k = o + i;
                    if (k < 0 || k + t >= len) continue;
                    const double u = y[(size_t)k], v = y[(size_t)(k + t)];
                    c += u * v; e += 0.5 * (u * u + v * v);
                }
                q[(size_t)(t - lo + 1)] = c / e;
            }
            for (int t = lo; t <= hi; ++t)
            {
                const double b = q[(size_t)(t - lo + 1)], l = q[(size_t)(t - lo)], r = q[(size_t)(t - lo + 2)];
                if (b >= l && b >= r && b > best) { best = b; const double d = l - 2 * b + r; lag = t + (std::fabs(d) > 1e-12 ? 0.5 * (l - r) / d : 0.0); }
            }
            clear = best;
            return lag;
        };
        const int F = s.frames;
        std::vector<double> e((size_t)F, 0.0);
        int top = 0;
        for (int f = 0; f < F; ++f)
        {
            const long c = (long)(s.timeOf(f) * r2);
            for (long k = std::max(0L, c - (long)P0); k < std::min(len, c + (long)P0); ++k) e[(size_t)f] += (double)y[(size_t)k] * y[(size_t)k];
            if (e[(size_t)f] > e[(size_t)top]) top = f;
        }
        // start where it is loud and close to the root
        double start = P0, bestScore = -1;
        int from = top;
        for (int f = 0; f < F; f += std::max(1, F / 40))
        {
            double clear;
            const double p = period(s.timeOf(f) * r2, P0, clear);
            const double score = clear * std::sqrt(e[(size_t)f] / (e[(size_t)top] + 1e-12)) * (std::fabs(std::log2(p / P0)) < 0.08 ? 1.0 : 0.4);
            if (score > bestScore) { bestScore = score; from = f; start = p; }
        }
        for (int dir : { 1, -1 })
        {
            double prev = start;
            for (int f = from; f >= 0 && f < F; f += dir)
            {
                double clear;
                const double p = period(s.timeOf(f) * r2, prev, clear);
                if (clear > 0.7 && e[(size_t)f] > 1e-5 * e[(size_t)top]) prev = p;
                s.bend[(size_t)f] = (float)std::clamp(12.0 * std::log2(P0 / prev), -24.0, 24.0);
            }
        }
        Vec b = s.bend;
        for (int f = 1; f + 1 < F; ++f) { float t[3] = { b[(size_t)f - 1], b[(size_t)f], b[(size_t)f + 1] }; std::sort(t, t + 3); s.bend[(size_t)f] = t[1]; }
    }

    double hzAt(const Sample& s, int f, int h) const { return s.rootHz * s.ratio[h] * std::exp2(s.bend[(size_t)f] / 12.0); }
    int spanOf(double hz) const { return (int)std::clamp(4.0 * rate_ / hz, 512.0 * rate_ / 44100.0, 0.15 * rate_); }

    // each partial's own tuning, from how fast its phase turns in the loud moments; a stiff string's stretch is predicted
    // from the partials below, so the search stays on the right one
    void tunePartials(Sample& s)
    {
        const int F = s.frames;
        std::vector<std::pair<double, int>> loud;
        for (int f = 2; f < F - 2; ++f)
        {
            const long c = (long)(s.timeOf(f) * rate_), w = (long)(rate_ / s.rootHz);
            double e = 0;
            for (long k = std::max(0L, c - w); k < std::min((long)x_->size(), c + w); ++k) e += (double)(*x_)[(size_t)k] * (*x_)[(size_t)k];
            loud.push_back({ e, f });
        }
        for (int h = 0; h < NP; ++h) s.ratio[h] = (float)(h + 1);
        if (loud.empty()) return;
        std::sort(loud.rbegin(), loud.rend());
        std::vector<int> pickf;
        for (auto& l : loud)
        {
            bool around = false;
            for (int f : pickf) around |= std::abs(f - l.second) < std::max(2, F / 40);
            if (!around && l.first > 0.02 * loud[0].first) pickf.push_back(l.second);
            if (pickf.size() >= 12) break;
        }
        double B = 0, sy = 0, sw = 1e-9, first = 1e-12;
        for (int h = 1; h <= NP; ++h)
        {
            const double guess = h * std::sqrt(1.0 + B * h * h);
            s.ratio[h - 1] = (float)guess;
            double num = 0, den = 0, sq = 0;
            for (int f : pickf)
            {
                const double f0 = s.rootHz * std::exp2(s.bend[(size_t)f] / 12.0), hz = guess * f0, d = 0.5 * rate_ / f0, c = s.timeOf(f) * rate_;
                if (hz > 0.45 * rate_) continue;
                const double q[4] = { hz, hz, hz, hz };
                std::complex<float> a[4], b[4];
                const long c0 = (long)std::lround(c - 0.5 * d), c1 = (long)std::lround(c + 0.5 * d);
                cut((double)c0, spanOf(f0)); project4(q, a);
                cut((double)c1, spanOf(f0)); project4(q, b);
                double turn = std::arg(b[0]) - std::arg(a[0]) - 2 * kPiD * hz * (double)(c1 - c0) / rate_;
                turn -= 2 * kPiD * std::round(turn / (2 * kPiD));
                const double off = turn * rate_ / (2 * kPiD * (double)(c1 - c0)) / f0, w = std::norm(a[0]) + std::norm(b[0]);
                num += w * off; sq += w * off * off; den += w;
            }
            if (den <= 0) continue;
            if (h == 1) first = den;
            first = std::max(first, den);
            const double m = num / den, spread = std::sqrt(std::max(0.0, sq / den - m * m));
            if (den < 1e-6 * first || spread > 0.12 || std::fabs(m) > 0.45) continue;
            const double r = guess + m;
            if (std::fabs(r / h - 1.0) > 0.0015) s.ratio[h - 1] = (float)r;
            else s.ratio[h - 1] = (float)h;
            if (h > 1)
            {
                const double w = std::sqrt(den / first), y = (r / h) * (r / h) - 1.0, h2 = (double)h * h;
                sy += w * y * h2; sw += w * h2 * h2;
                B = std::clamp(sy / sw, 0.0, 0.004);
                if (B < 2e-6) B = 0;
            }
        }
        for (int h = 1; h < NP; ++h) if (s.ratio[h] <= s.ratio[h - 1]) s.ratio[h] = s.ratio[h - 1] + 0.5f;
    }

    // no single pitch: the tones that stand out of the averaged spectrum
    void pickTones(Sample& s, const Vec& x)
    {
        const int M = rate_ > 30000 ? 8192 : 4096;
        const Fft fft(M);
        const double bin = rate_ / M;
        std::vector<double> mag((size_t)M / 2, 0.0);
        std::vector<std::complex<float>> z((size_t)M);
        const long len = (long)x.size(), hop = std::max(1L, std::min((long)(0.05 * rate_), std::max(1L, len / 4)));
        for (long c = std::min(len / 2, (long)M / 4); c < len; c += hop)
        {
            for (int i = 0; i < M; ++i)
            {
                const long k = c - M / 2 + i;
                z[(size_t)i] = k >= 0 && k < len ? (float)(0.5 - 0.5 * std::cos(2 * kPiD * i / M)) * x[(size_t)k] : 0.0f;
            }
            fft.run(z.data(), false);
            for (int i = 0; i < M / 2; ++i) mag[(size_t)i] += std::abs(z[(size_t)i]);
        }
        struct Tone { double hz, m; };
        std::vector<Tone> all;
        double top = 1e-12;
        for (double m : mag) top = std::max(top, m);
        std::vector<double> around;
        for (int i = std::max(3, (int)(28.0 / bin)); i < std::min(M / 2 - 3, (int)(14000.0 / bin)); ++i)
        {
            const double b = mag[(size_t)i], l = mag[(size_t)i - 1], r = mag[(size_t)i + 1];
            if (b < l || b < r || b < 3e-4 * top) continue;
            const int w = std::max(12, i / 12);
            around.clear();
            for (int k = std::max(1, i - w); k <= std::min(M / 2 - 1, i + w); ++k) around.push_back(mag[(size_t)k]);
            std::nth_element(around.begin(), around.begin() + (long)around.size() / 2, around.end());
            if (b < 2.3 * around[around.size() / 2]) continue;
            const double ll = std::log(l + 1e-12), bb = std::log(b + 1e-12), rr = std::log(r + 1e-12), d = ll - 2 * bb + rr;
            all.push_back({ (i + (std::fabs(d) > 1e-9 ? 0.5 * (ll - rr) / d : 0.0)) * bin, b });
        }
        std::sort(all.begin(), all.end(), [](const Tone& p, const Tone& q) { return p.m > q.m; });
        std::vector<double> hz;
        for (const Tone& t : all)
        {
            bool close = false;
            for (double o : hz) close |= std::fabs(o - t.hz) < (t.hz < 600 ? 22.0 : 44.0);
            if (!close) hz.push_back(t.hz);
            if (hz.size() == (size_t)NP) break;
        }
        std::sort(hz.begin(), hz.end());
        s.parts = (int)hz.size();
        double last = s.rootHz * 0.5;
        for (int h = 0; h < NP; ++h)
        {
            last = h < s.parts ? hz[(size_t)h] : last * 1.06 + s.rootHz * 0.25;
            s.ratio[h] = (float)(last / s.rootHz);
        }
    }

    // every partial's level at every moment, and how much of the sound they are together
    void measure(Sample& s)
    {
        double tone = 0, whole = 1e-12;
        const int n = s.pitched ? NP : s.parts;
        if (s.pitched) s.parts = NP;
        for (int f = 0; f < s.frames; ++f)
        {
            const double c = s.timeOf(f) * rate_;
            int span = 0;
            double sum = 0;
            for (int h = 0; h < NP; h += 4)
            {
                double hz[4];
                for (int k = 0; k < 4; ++k) hz[k] = hzAt(s, f, h + k);
                const int want = s.pitched ? spanOf(s.rootHz * std::exp2(s.bend[(size_t)f] / 12.0))
                                           : (int)((hz[0] < 600 ? 0.0929 : 0.0464) * rate_);
                if (h >= n) break;
                if (want != span) { span = want; cut(c, span); }
                std::complex<float> a[4];
                project4(hz, a);
                for (int k = 0; k < 4; ++k)
                {
                    const float v = h + k < n && hz[k] < 0.45 * rate_ ? std::abs(a[k]) : 0.0f;
                    s.A[(size_t)(f * NP + h + k)] = v;
                    sum += 0.5 * v * v;
                }
            }
            double e = 0;                                             // power of the same stretch
            if (span == 0) { span = (int)(0.0464 * rate_); cut(c, span); }
            double w2 = 1e-12;
            for (int i = 0; i < winN_; ++i) { e += (double)seg_[(size_t)i] * seg_[(size_t)i]; w2 += (double)win_[(size_t)i] * win_[(size_t)i]; }
            tone += std::min(sum, e / w2); whole += e / w2;
        }
        s.tonal = (float)(tone / whole);
    }

    // hardly anything on the lowest partials and the rest out of tune with them: the root is only where they would meet
    static bool bellLike(const Sample& s)
    {
        double low = 0, all = 1e-12, off = 0;
        for (int h = 0; h < NP; ++h)
        {
            double e = 0;
            for (int f = 0; f < s.frames; ++f) { const double a = s.A[(size_t)(f * NP + h)]; e += a * a; }
            all += e;
            if (h < 5) low += e;
            const double d = s.ratio[h] - (h + 1) * (double)s.ratio[0] / 1.0;
            off += e * std::min(0.25, d * d);
        }
        return low < 0.2 * all && std::sqrt(off / all) > 0.03;
    }

    void measureNoise(Sample& s, const Vec& x)
    {
        const bool low = s.pitched && s.rootHz < 130.0f;
        const int M = (rate_ > 30000 ? 2048 : 1024) * (low ? 2 : 1);
        const Fft fft(M);
        const double bin = rate_ / M;
        const long len = (long)x.size();
        std::vector<std::complex<float>> z((size_t)M);
        std::vector<float> w((size_t)M), pw((size_t)M / 2);
        double w2 = 0;
        for (int i = 0; i < M; ++i) { w[(size_t)i] = (float)(0.5 - 0.5 * std::cos(2 * kPiD * (i + 0.5) / M)); w2 += (double)w[(size_t)i] * w[(size_t)i]; }
        std::vector<char> taken((size_t)M / 2);
        std::vector<float> bins;
        float edge[NB + 1];
        for (int b = 0; b <= NB; ++b) edge[b] = b == 0 ? 50.0f : b == NB ? std::min(0.46f * rate_, 19000.0f) : std::sqrt(noiseBandHz(b - 1) * noiseBandHz(b));
        const long fast = (long)(std::max(0.005, s.pitched ? 1.0 / s.rootHz : 0.0) * rate_);
        for (int f = 0; f < s.frames; ++f)
        {
            const long c = (long)(s.timeOf(f) * rate_);
            double in = 1e-9, eSlow = 1e-12, eFast = 0;
            for (int i = 0; i < M; ++i)
            {
                const long k = c - M / 2 + i;
                const bool there = k >= 0 && k < len;
                const float v = there ? w[(size_t)i] * x[(size_t)k] : 0.0f;
                z[(size_t)i] = v;
                eSlow += (double)v * v;
                if (there) in += (double)w[(size_t)i] * w[(size_t)i];
            }
            in = std::max(in, 0.3 * w2);
            long nf = 0;
            for (long k = std::max(0L, c - fast / 2); k < std::min(len, c + fast / 2 + 1); ++k, ++nf) eFast += (double)x[(size_t)k] * x[(size_t)k];
            // the window is 46 ms long, a stick is shorter: follow the quick level of the whole sound inside it
            const double quick = std::sqrt(std::clamp(eFast / (double)std::max(1L, nf) / (eSlow / in), 0.0, 6.0));
            fft.run(z.data(), false);
            for (int i = 0; i < M / 2; ++i) pw[(size_t)i] = (float)(2.0 * std::norm(z[(size_t)i]) / (M * in));
            std::fill(taken.begin(), taken.end(), 0);
            for (int h = 0; h < s.parts; ++h)
            {
                if (s.A[(size_t)(f * NP + h)] <= 0) continue;
                const double at = hzAt(s, f, h) / bin;
                for (int i = std::max(0, (int)std::ceil(at - 2.4)); i <= std::min(M / 2 - 1, (int)std::floor(at + 2.4)); ++i) taken[(size_t)i] = 1;
            }
            for (int b = 0; b < NB; ++b)
            {
                const int i0 = std::max(1, (int)std::lround(edge[b] / bin)), i1 = std::min(M / 2 - 1, (int)std::lround(edge[b + 1] / bin));
                bins.clear();
                for (int i = i0; i <= i1; ++i) if (!taken[(size_t)i]) bins.push_back(pw[(size_t)i]);
                if (bins.empty() || (s.pitched && edge[b + 1] < s.rootHz * 0.8f)) continue;
                double p;
                if (bins.size() < 4) p = *std::min_element(bins.begin(), bins.end());
                else
                {
                    std::nth_element(bins.begin(), bins.begin() + (long)bins.size() / 4, bins.end());
                    p = bins[bins.size() / 4] / 0.288;               // the lower quarter of a noise's bins, seen as its mean
                }
                s.N[(size_t)(f * NB + b)] = (float)(std::sqrt(2.0 * p * (i1 - i0 + 1)) * quick);
            }
        }
    }

    // loudest moment = 1 (as the formula spectra), then what the end is like and where the steady part lies
    void level(Sample& s)
    {
        const int F = s.frames;
        std::vector<double> p((size_t)F, 0.0);
        double top = 1e-12;
        int at = 0;
        for (int f = 0; f < F; ++f)
        {
            for (int h = 0; h < NP; ++h) p[(size_t)f] += (double)s.A[(size_t)(f * NP + h)] * s.A[(size_t)(f * NP + h)];
            for (int b = 0; b < NB; ++b) p[(size_t)f] += (double)s.N[(size_t)(f * NB + b)] * s.N[(size_t)(f * NB + b)];
            if (p[(size_t)f] > top) { top = p[(size_t)f]; at = f; }
        }
        s.gain = (float)(1.0 / std::sqrt(top));
        float most = 0;
        for (float& v : s.A) { v *= s.gain; most = std::max(most, v); }
        for (float& v : s.A) if (v < 2e-4f * most) v = 0.0f;
        for (float& v : s.N) v = v * s.gain < 1e-4f ? 0.0f : v * s.gain;
        auto mean = [&](float a, float b) {
            double e = 0; int n = 0;
            for (int f = 0; f < F; ++f) { const float t = s.timeOf(f) / s.seconds; if (t >= a && t <= b) { e += p[(size_t)f]; ++n; } }
            return n ? e / n : 0.0;
        };
        // a loop: strikes again and again
        double low = top;
        int strikes = 0;
        for (int f = 1; f < F; ++f)
        {
            const double v = p[(size_t)f];
            if (v > 3.0 * low && v > 0.06 * top) { ++strikes; low = v; }
            else low = std::min(low * 1.02, std::max(v, 1e-9));
            if (v > low * 3.0) low = v;
        }
        s.rhythmic = !s.pitched && strikes >= 3;
        const double mid = mean(0.35f, 0.65f);
        // struck and plucked sounds end by themselves; a held one is only cut off (its last fade does not count)
        s.decays = mean(0.72f, 0.82f) < 0.012 * top || (mid < 0.10 * top && mean(0.70f, 0.82f) < 0.30 * mid)
                   || (!s.pitched && mid < 0.35 * top && mean(0.70f, 0.95f) < 0.75 * mid);
        if (s.rhythmic) s.decays = false;
        s.loopA = std::max(0.30f * s.seconds, std::min(0.6f * s.seconds, s.timeOf(at)));
        s.loopB = 0.94f * s.seconds;
        for (; s.loopB > s.loopA + 0.15f * s.seconds; s.loopB -= 0.02f * s.seconds)
        {
            int f; float fr;
            s.place(s.loopB, f, fr);
            if (p[(size_t)f] > 0.30 * mid) break;
        }
    }

    // the spectral envelope: partial levels smoothed over log frequency, at least as wide as the gap between partials
    void body(Sample& s)
    {
        for (int g = 0; g < kSegs; ++g)
        {
            const int f0 = g * s.frames / kSegs, f1 = std::max(f0 + 1, (g + 1) * s.frames / kSegs);
            double p[NP] = {};
            for (int f = f0; f < std::min(f1, s.frames); ++f) for (int h = 0; h < NP; ++h) p[h] += (double)s.A[(size_t)(f * NP + h)] * s.A[(size_t)(f * NP + h)] / (f1 - f0);
            for (int h = 0; h < NP; ++h) s.part[g][h] = (float)p[h];
            for (int e = 0; e < NE; ++e)
            {
                const double lf = std::log2(kEnvLo) + e * (kEnvOct / (NE - 1)), hz = std::exp2(lf);
                const double sigma = std::max(0.20, 0.8 * std::log2(1.0 + s.rootHz / std::max(hz, (double)s.rootHz)));
                double a = 0, w = 1e-30, nearest = 1e9, atNearest = 0;
                for (int h = 0; h < s.parts; ++h)
                {
                    if (s.rootHz * s.ratio[h] > 0.45 * s.rate) break;
                    const double d = std::log2(s.rootHz * s.ratio[h]) - lf, k = std::exp(-0.5 * d * d / (sigma * sigma));
                    a += k * p[h]; w += k;
                    if (std::fabs(d) < nearest) { nearest = std::fabs(d); atNearest = p[h]; }
                }
                const double v = w > 1e-6 ? a / w : atNearest;
                s.env[g][e] = (float)std::max(-13.0, 0.5 * std::log2(v + 1e-12));
            }
        }
    }
};

}  // namespace sm
