// analysis.cpp - what the analyser makes of known signals and of the factory samples.   build/analysis [folder [--write]]
// --write leaves each sample's analysis beside it (.morph), as shipped.
#include "../src/sm_files.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace sm;
static void check(bool ok, const char* s) { if (!ok) { std::printf("FAIL %s\n", s); std::exit(1); } }
static void show(const Sample& s, double ms) {
    std::printf("%-14s %s root %6.2f  tonal %.2f  parts %d frames %d  %s loop %.2f-%.2f of %.2f  %.0f ms\n", s.name.c_str(), s.pitched ? "pitched" : "free   ", s.root, s.tonal,
                s.parts, s.frames, s.rhythmic ? "loop  " : s.decays ? "decays" : "holds ", s.loopA, s.loopB, s.seconds, ms);
    int f; float fr; s.place(0.3f * s.seconds, f, fr);
    std::printf("     ratio"); for (int h = 0; h < 12; h++) std::printf(" %.3f", s.ratio[h]);
    std::printf("\n     dB   "); for (int h = 0; h < 12; h++) std::printf(" %5.1f", 40 * std::log10(s.A[f * NP + h] + 1e-6f));
    std::printf("\n     noise"); for (int b = 0; b < NB; b++) std::printf(" %5.1f", 40 * std::log10(s.N[f * NB + b] + 1e-6f));
    std::printf("\n     bend "); for (int k = 0; k < 12; k++) std::printf(" %.2f", s.bend[k * (s.frames - 1) / 11]); std::printf("\n");
}
static std::shared_ptr<Sample> go(Audio& a) { auto t = std::chrono::steady_clock::now(); auto s = Analyser::run(a);
    show(*s, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count()); return s; }
int main(int c, char** v) {
    auto tone = [](const char* name, double hz, double B, double vib, double noise) {
        Audio a; a.name = name; a.rate = 44100; a.fileSeconds = 3; a.L.resize(132300); double ph = 0; unsigned r = 1;
        for (size_t i = 0; i < a.L.size(); i++) { double t = i / 44100.0; ph += hz * std::exp2(vib * std::sin(2 * kPiD * 5 * t) / 12) / 44100; double s = 0;
            for (int h = 1; h <= 30; h++) { double q = h * std::sqrt(1 + B * h * h); if (q * hz < 20000) s += std::sin(2 * kPiD * q * ph) / h; }
            r = r * 1664525u + 1013904223u; a.L[i] = float(0.3 * s + noise * (int)r / 2147483648.0); }
        return a; };
    { Audio a = tone("saw 220", 220, 0, 0, 0); auto s = go(a); check(s->pitched && std::fabs(s->root - 57) < .03f, "root of a saw"); check(std::fabs(40 * std::log10(s->A[60 * NP + 3] / s->A[60 * NP]) + 12.04) < .3, "4th partial -12 dB"); }
    { Audio a = tone("stiff 110", 110, 0.0004, 0, 0); auto s = go(a); check(s->pitched && std::fabs(s->ratio[19] / s->ratio[0] / (20 * std::sqrt(1.16 / 1.0004)) - 1) < .004, "a stiff string's 20th partial"); }
    { Audio a = tone("vibrato 330", 330, 0, 0.5, 0); auto s = go(a); float lo = 9, hi = -9; for (float b : s->bend) { lo = std::min(lo, b); hi = std::max(hi, b); } std::printf("     vibrato %.2f .. %.2f\n", lo, hi); check(hi > .38f && hi < .6f && lo < -.38f && lo > -.6f, "the pitch line follows a vibrato"); }
    { Audio a = tone("breathy 440", 440, 0, 0, 0.1); auto s = go(a); double n = 0; for (int b = 0; b < NB; b++) n += std::pow(s->N[80 * NB + b], 4); double got = 10 * std::log10(n) - 20 * std::log10(s->gain), want = 10 * std::log10(2 * .01 / 3 * (19000. / 22050)); std::printf("     noise %.1f dB, put in %.1f dB\n", got, want); check(std::fabs(got - want) < 2, "the noise between the partials"); }
    if (c > 1) for (auto& e : listFolder(v[1], true)) { Audio a; check(loadWav(e.path, 0, 12, a), e.path.c_str()); auto s = go(a);
        const std::string side = e.path.substr(0, e.path.size() - 4) + ".morph";
        if (c > 2) check(morphFile(side, *s, true), "written");
        if (fileExists(side)) { auto r = Analyser::run(a, -1, false, [&](Sample& q) { return morphFile(side, q, false); }); check(r->A == s->A && r->N == s->N && r->bend == s->bend && r->root == s->root && r->loopB == s->loopB && r->decays == s->decays, "the .morph beside it is up to date"); } }
    std::printf("analysis: all checks passed\n");
}
