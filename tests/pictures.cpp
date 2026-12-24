// pictures.cpp - numbers for the skin's pictures: each formula source and factory sample.   build/pictures > build/pictures.json
#include "sm_models.h"
#include "sm_analysis.h"
#include "sm_files.h"
#include "sm_params.h"
#include <cstdio>
using namespace sm;

static void row(const char* key, const float* v, int n) { std::printf("\"%s\":[", key); for (int i = 0; i < n; ++i) std::printf("%s%.5f", i ? "," : "", v[i]); std::printf("]"); }

int main()
{
    static Library lib;
    std::printf("[");
    for (int i = 0; i < kModels; ++i)
    {
        const Model& mo = lib.m[i];
        float early[NP], late[NP], wave[256] = {};
        for (int h = 0; h < NP; ++h)
        {
            auto at = [&](int f) { return mo.fr[f].amp[h] * envRead(mo.fr[f].env, envPos(110.0f * mo.ratio[h])); };
            early[h] = at(1); late[h] = at(3);
            for (int k = 0; k < 256; ++k) wave[k] += early[h] * std::sin(6.2831853f * mo.ratio[h] * k / 85.0f + h * h * 0.7f);     // three turns
        }
        std::printf("%s\n{\"name\":\"%s\",", i ? "," : "", mo.name);
        row("ratio", mo.ratio, NP); std::printf(","); row("early", early, NP); std::printf(","); row("late", late, NP); std::printf(",");
        row("noise", mo.fr[2].noise, NB); std::printf(","); row("wave", wave, 256); std::printf("}");
    }
    for (int i = 0; i < kStones; ++i)
    {
        const std::string path = std::string("Content/Samples/") + kStoneNames[i] + ".wav";
        Audio a;
        if (!loadWav(path, 0.0f, 12.0f, a)) { std::fprintf(stderr, "cannot read %s\n", path.c_str()); return 1; }
        auto s = Analyser::run(a, -1, false, [&](Sample& q) { return morphFile(path.substr(0, path.size() - 4) + ".morph", q, false); });
        float early[NP], late[NP], noise[NB] = {}, peaks[256] = {};
        int f0, f1; float fr;
        s->place(0.08f, f0, fr); s->place(0.6f * s->seconds, f1, fr);
        for (int h = 0; h < NP; ++h)
        {
            auto at = [&](int f) { const float q = s->A[(size_t)f * NP + h]; return q * q; };
            early[h] = at(f0); late[h] = at(f1);
        }
        for (int b = 0; b < NB; ++b) { const float q = s->N[(size_t)f0 * NB + b]; noise[b] = q * q; }
        for (int k = 0; k < s->length; ++k)
        {
            float& p = peaks[std::min(255, (int)((int64_t)k * 256 / s->length))];
            p = std::max(p, std::fabs(s->pcm[(size_t)(kPad + k) * s->channels]));
        }
        std::printf(",\n{\"name\":\"%s\",", kStoneNames[i]);
        row("ratio", s->ratio, NP); std::printf(","); row("early", early, NP); std::printf(","); row("late", late, NP); std::printf(",");
        row("noise", noise, NB); std::printf(","); row("peaks", peaks, 256); std::printf("}");
    }
    std::printf("]\n");
}
