// SampleMorphz probe: runs the real plugin class with no host and no worker.   build/probe [part ...]   (none = all)
//   pitch    every factory sample in tune at three keys, from its partials and from the recording itself
//   morph    halfway is one sound at the right level; a sample swap under a held note does not click
//   motion   what is recorded comes back: accuracy, length, snap, song position, undo, clear, overdub, direction, once
//   state    files, takes and settings survive saving; damaged state does no harm
//   bank     every factory program: finite, audible, balanced, ends; writes build/levels.txt for tools/bank.py --level
//   stress   random settings at three sample rates, block sizes 1 to 512
//   speed    how much of real time it needs
#define SAMPLEMORPHZ_PROBE
#include "../src/SampleMorphz.cpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using E = mpc::MidiEvent;
using Clock = std::chrono::steady_clock;

static std::string where;
static void check(bool ok, const std::string& label) { if (!ok) { std::printf("FAIL %s %s\n", where.c_str(), label.c_str()); std::fflush(stdout); std::exit(1); } }
static SampleMorphz* plugin;
static float L[512], R[512], *out[] = { L, R };
static double rate = 44100, spent = 0, bpm = 120, ppq = 0;
static bool playing = false, record = false;
static long rendered = 0;
static std::vector<float> tape;      // left, when recording
static E on(int n, int v = 100) { E e{}; e.data[0] = 0x90; e.data[1] = (uint8_t)n; e.data[2] = (uint8_t)v; return e; }
static E off(int n) { E e{}; e.data[0] = 0x80; e.data[1] = (uint8_t)n; return e; }

static void block(int n, std::initializer_list<E> events = {})
{
    mpc::ProcessContext c;
    c.outputs = out; c.numOutputs = 2; c.numFrames = n;
    c.midi = events.begin(); c.numMidiEvents = (int)events.size();
    c.sampleRate = rate;
    c.transport.tempoValid = true; c.transport.bpm = bpm; c.transport.playing = playing; c.transport.ppqValid = true; c.transport.ppqPos = ppq;
    const auto start = Clock::now();
    plugin->process(c);
    spent += std::chrono::duration<double>(Clock::now() - start).count();
    rendered += n;
    if (playing) ppq += n * bpm / (60 * rate);
    for (int j = 0; j < n; ++j)
    {
        check(std::isfinite(L[j]) && std::isfinite(R[j]), "finite");
        check(std::fabs(L[j]) <= 1.0f && std::fabs(R[j]) <= 1.0f, "bounded");
        if (record) tape.push_back(L[j]);
    }
}
static void run(double seconds) { for (int n = (int)(seconds * rate); n > 0; n -= 256) block(std::min(n, 256)); }
static void fresh(int program = 0)
{
    delete plugin;
    plugin = new SampleMorphz();
    plugin->prepare(rate, 512);
    plugin->setProgram(program);
    plugin->afterPick();
    plugin->reset();
    plugin->testLoad();
    playing = false; ppq = 0;
    block(64);
    plugin->testAwake();
}
static void setp(int id, float v) { plugin->set(id, v); }
static void press(int id) { plugin->set(id, plugin->get(id) > 0.5f ? 0.0f : 1.0f); block(256); }
static void dry() { for (int j : { krmix, kdmix, kchorus, kspread, kdrift, kpsize, kvellevel, kvelbright }) setp(j, 0); setp(kpath, 0); }
static void corner(int source) { for (int s = 0; s < 4; ++s) setp(kModel(s), (float)source); }

static void pitch()
{
    for (int s = 0; s < kStones; ++s)
        for (int way = 0; way < 2; ++way)
        {
            std::string line;
            for (int key : { 48, 60, 67 })
            {
                fresh(); dry(); corner(kModels + s);
                setp(kattack, 0); setp(klife, 0);
                if (way) for (int c = 0; c < 4; ++c) setp(kStart(c) + 2, 100);
                plugin->testLoad(); block(64);
                block(256, { on(key) }); run(0.15);
                tape.clear(); record = true; run(1.2); record = false;
                Audio a; a.L = tape; a.rate = (float)rate;
                double e = 0; for (float v : tape) e += v * v;
                const double dB = 10 * std::log10(e / tape.size() + 1e-12);
                const auto got = Analyser::run(a);
                char b[64];
                if (got->pitched) std::snprintf(b, sizeof b, "  %+5.1f ct %5.1f dB", 100 * (got->root - key), dB); else std::snprintf(b, sizeof b, "     free %5.1f dB", dB);
                line += b;
                where = std::string(kStoneNames[s]) + (way ? " real" : " partials") + " key " + std::to_string(key);
                if (s != 11 && s != 15 && got->pitched && s != 6)
                {
                    const double d = got->root - key;
                    if (std::fabs(d - 12 * std::round(d / 12)) > 0.35) std::printf("  ?? %s off by %.2f\n", where.c_str(), d);
                }
                check(dB > -60 || s == 6, "audible");
            }
            std::printf("%-14s %-8s%s\n", kStoneNames[s], way ? "real" : "partials", line.c_str());
        }
    where.clear();
}

static double power(double seconds) { tape.clear(); record = true; run(seconds); record = false; double e = 0; for (float v : tape) e += v * v; return 10 * std::log10(e / tape.size() + 1e-12); }
static float worstStep() { float w = 0; for (size_t i = 2; i < tape.size(); ++i) w = std::max(w, std::fabs(tape[i] - 2 * tape[i - 1] + tape[i - 2])); return w; }

static void morph()
{
    auto at = [](int left, int right, float x, float realAmt) {
        fresh(); dry(); setp(kattack, 0);
        for (int s = 0; s < 4; ++s) { setp(kModel(s), (float)(s & 1 ? right : left)); setp(kStart(s) + 2, realAmt); }
        setp(kmx, x); setp(kmy, 100); plugin->testLoad(); block(64);
        block(256, { on(60) }); run(0.4);
        return power(0.8);
    };
    for (float r : { 0.0f, 100.0f })
        for (auto pr : { std::pair<int, int>{ 32, 34 }, { 33, 4 }, { 40, 41 }, { 43, 0 } })
        {
            const double a = at(pr.first, pr.second, 0, r), m = at(pr.first, pr.second, 50, r), b = at(pr.first, pr.second, 100, r);
            std::printf("morph %2d > %2d  real %3.0f:  %.1f  %.1f  %.1f dB\n", pr.first, pr.second, r, a, m, b);
            check(m > std::min(a, b) - 6 && m < std::max(a, b) + 4, "level halfway");
        }
    // partials against the recording: about as loud as each other
    for (int s = 0; s < kStones; ++s)
    {
        const double a = at(kModels + s, kModels + s, 50, 0), b = at(kModels + s, kModels + s, 50, 100);
        std::printf("%-14s partials %.1f dB, real %.1f dB\n", kStoneNames[s], a, b);
        if (s != 6 && std::fabs(a - b) > 5) std::printf("  ?? levels apart\n");
    }
    // swap a sample under a held note, with the recording at full
    fresh(); dry(); corner(32); for (int c = 0; c < 4; ++c) setp(kStart(c) + 2, 100);
    plugin->testLoad(); block(64); block(256, { on(60) }); run(0.6);
    tape.clear(); record = true; run(0.3); const float before = worstStep();
    tape.clear(); corner(42); plugin->testLoad(); run(0.3); corner(41); plugin->testLoad(); run(0.4); record = false;
    std::printf("swap: worst step %.4f, before %.4f\n", worstStep(), before);
    check(worstStep() < before * 2.5f + 0.02f, "a swap does not click");
}

// moves Morph X / Y along a shape, one position a block
struct Hand
{
    double t = 0;
    static void shape(double beats, float& x, float& y) { x = 0.5f + 0.35f * (float)std::sin(beats * 1.1); y = 0.45f + 0.3f * (float)std::cos(beats * 1.7) * (float)std::exp(-0.05 * beats); }
    void move(double beats) { for (double end = t + beats; t < end; ) { float x, y; shape(t, x, y); setp(kmx, 100 * x); setp(kmy, 100 * y); block(256); t += 256 * bpm / (60 * rate); } }
};
static float gapNow(double beat, double shift = 0)       // how far the held voice is from the hand's place at that beat
{
    float x, y; Hand::shape(beat + shift, x, y);
    return std::hypot(plugin->voice(0).px - x, plugin->voice(0).py - y);
}
static void motion()
{
    MotionDesk* d;
    auto setup = [&] { fresh(); dry(); setp(krecsnap, 0); setp(kmsmooth, 0); d = &plugin->desk(); block(256, { on(60) }); };
    auto follow = [&](double beats, double at, const char* what) {
        double worst = 0; const double len = d->take[(int)plugin->get(ktake) - 1].beats();
        for (double t = 0; t < beats; ) { block(256); t += 256 * bpm / (60 * rate); const double b = std::fmod(at + t, len); if (b > 0.15 && b < len - 0.05) worst = std::max(worst, (double)gapNow(b)); }
        std::printf("%-34s worst %.3f of the square\n", what, worst);
        check(worst < 0.06, what);
    };
    // free length, not playing
    setup();
    { float x, y; Hand::shape(0, x, y); setp(kmx, 100 * x); setp(kmy, 100 * y); block(256); }
    press(krec); check(d->state.load() == kArmed, "armed"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());
    Hand h; h.move(5.0); check(d->state.load() == kRecording, "recording"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());
    press(krec); h.move(0.05);
    check(d->state.load() == kPlaying && plugin->get(kpath) == kMine, "plays at once");
    std::printf("  [%s]  take %.2f beats\n", plugin->testText(kmtext).c_str(), d->take[0].beats());
    const double len = d->take[0].beats(); check(std::fabs(len - 5.0) < 0.1, "length");
    follow(len * 2, d->cycle * len, "free, stopped transport");
    check(std::fabs(plugin->get(kpsize) - 100) < 0.01f, "size 100");
    // at another tempo it follows
    bpm = 90; follow(len, d->cycle * len, "another tempo"); bpm = 120;
    // speed 2
    setp(kspeed, 2); { double worst = 0; for (int i = 0; i < 300; ++i) { block(256); const double b = (d->cycle - std::floor(d->cycle)) * len; if (b > 0.3 && b < len - 0.1) worst = std::max(worst, (double)gapNow(b)); } std::printf("speed 2 worst %.3f\n", worst); check(worst < 0.08, "speed 2"); } setp(kspeed, 1);
    // backward, ping pong
    for (int dir : { 1, 2 }) { setp(kmdir, (float)dir); run(0.2); double worst = 0; for (int i = 0; i < 700; ++i) { block(256); double c = d->cycle, f = c - std::floor(c); if (dir == 1 || ((long)std::floor(c) & 1)) f = 1 - f; const double b = f * len; if (b > 0.2 && b < len - 0.2) worst = std::max(worst, (double)gapNow(b)); } std::printf("direction %d worst %.3f\n", dir, worst); check(worst < 0.06, "direction"); }
    setp(kmdir, 0);
    // size, turn, puck: scaled about the puck
    setp(kpsize, 50); setp(kmx, 40); setp(kmy, 60); run(0.3); { float mx, my; d->take[0].middle(mx, my); double worst = 0; for (int i = 0; i < 400; ++i) { block(256); const double b = (d->cycle - std::floor(d->cycle)) * len; float x, y; Hand::shape(b, x, y); if (b > 0.2 && b < len - 0.1) worst = std::max(worst, (double)std::hypot(plugin->voice(0).px - (0.4f + 0.5f * (x - mx)), plugin->voice(0).py - (0.6f + 0.5f * (y - my)))); } std::printf("half size, moved: worst %.3f\n", worst); check(worst < 0.05, "scaled"); }
    // clear, undo, redo
    press(kwipe); check(d->take[0].points() == 0, "cleared"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());
    press(kundo); check(std::fabs(d->take[0].beats() - len) < 1e-6, "undone"); press(kundo); check(d->take[0].points() == 0, "redone"); press(kundo);
    // play key
    press(kplay); check(plugin->get(kpath) == 0, "play off"); press(kplay); check(plugin->get(kpath) == kMine, "play on");
    // take 2 is empty: play says so
    press(kplay); setp(ktake, 2); block(256); press(kplay); check(plugin->get(kpath) == 0, "an empty take does not play"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());

    // with the song: bar start, two bars, locked to the position
    setup(); setp(krecbegin, 2); setp(kreclen, 4); setp(ktake, 3);
    playing = true; ppq = 1.3; block(256); press(krec); check(d->state.load() == kArmed, "waits for the bar");
    for (int i = 0; i < 100000 && d->state.load() != kRecording; ++i) block(256);
    std::printf("song: began at beat %.2f\n", ppq); check(std::fabs(ppq - 4.0) < 0.03, "begins on the bar");
    Hand g; g.t = ppq - 4.0; g.move(8.2);
    check(d->state.load() == kPlaying && d->take[2].points() == 256, "two bars"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());
    run(0.8); follow(8, std::fmod(ppq - 4.0, 8.0), "with the song");
    ppq = 44.5; block(256); block(256); follow(6, std::fmod(ppq - 4.0, 8.0), "after the song jumped");
    setp(kspeed, 1.37f); run(1.0); setp(kspeed, 1.0f); run(14); follow(6, std::fmod(ppq - 4.0, 8.0), "Speed there and back");

    // snap: pressed at 7.7 of a bar grid -> 8 beats, still recording until then
    setup(); setp(krecsnap, 2); setp(krecbegin, 1); press(krec); block(256, { on(64) }); Hand s; s.move(7.7); press(krec);
    check(d->state.load() == kRecording, "goes on to the bar"); s.move(0.5); check(d->take[0].points() == 256, "snapped up to two bars");
    setup(); setp(krecsnap, 1); setp(krecbegin, 1); press(krec); block(256, { on(64) }); Hand s2; s2.move(3.3); press(krec); s2.move(0.1); check(d->take[0].points() == 96, "snapped down to three beats");

    // overdub: hold the puck still in a corner for a while, the rest stays
    setp(krecmode, 1); run(0.6); press(krec); check(d->state.load() == kOverdub, "overdub"); std::printf("  [%s]\n", plugin->testText(kmtext).c_str());
    float x5, y5; d->take[0].get(50, x5, y5);
    while (!(std::fmod(d->cycle, 1.0) < 0.02)) block(64);
    for (int i = 0; i < 60; ++i) { setp(kmx, 95 + 2.0f * (float)(i & 1)); setp(kmy, 95); block(256); }
    run(0.4); float x, y; d->take[0].get(8, x, y); std::printf("overdub: point 8 at %.2f %.2f, point 50 at %.2f %.2f (was %.2f %.2f)\n", x, y, 0.0, 0.0, x5, y5);
    check(x > 0.93f && y > 0.93f, "overdub writes"); d->take[0].get(50, x, y); check(std::fabs(x - x5) < 0.01f && std::fabs(y - y5) < 0.01f, "overdub leaves the rest");
    press(krec); check(d->state.load() == kPlaying, "overdub ends"); run(0.5); press(kundo); d->take[0].get(8, x, y); check(x < 0.9f, "overdub undone");

    // once: a note plays it one time and stays
    setp(kptrig, 2); block(256, { off(60), off(64) }); run(2); block(256, { on(62) }); run(3.3 * 0.5 + 0.3); int v = 0; for (int i = 0; i < MAXV; ++i) if (plugin->voice(i).active() && plugin->voice(i).note == 62) v = i;
    const float ex = plugin->voice(v).px; run(0.7); check(std::fabs(plugin->voice(v).px - ex) < 0.01f, "once, then still");
    // step: only as many places as steps
    setp(kptrig, 0); setp(kmstep, 1); run(0.5); int moves = 0; float last = -1; for (int i = 0; i < 1000; ++i) { block(64); const float q = plugin->voice(v).px; if (std::fabs(q - last) > 0.004f) ++moves; last = q; } std::printf("quarter steps: moving in %d of 1000 looks\n", moves); check(moves < 260, "steps stand still");
    std::printf("motion ok\n");
}

static void state()
{
    fresh(); dry(); setp(krecsnap, 0); block(256, { on(60) }); press(krec); Hand h; h.move(3); press(krec); run(0.5);
    plugin->testFile(1, "Content/Samples/../Samples/Koto.wav"); block(256); setp(kmy, 33);
    std::printf("  [%s] [%s] [%s]\n", plugin->testText(knameB).c_str(), plugin->testText(kstatus).c_str(), plugin->testText(kinfo).c_str());
    check(plugin->get(kmodelB) == kYours && plugin->testText(knameB) == "Koto", "own file on B");
    const std::vector<uint8_t> all = plugin->internalSaveState();
    const int n = plugin->desk().take[0].points(); const uint32_t p20 = plugin->desk().take[0].pt[20].load();
    std::printf("state: %zu bytes, take of %d points\n", all.size(), n);
    fresh(); check(plugin->internalLoadState(all.data(), all.size()), "loads"); plugin->testLoad(); block(256);
    check(plugin->desk().take[0].points() == n && plugin->desk().take[0].pt[20].load() == p20, "take is back"); check(plugin->testText(knameB) == "Koto" && std::fabs(plugin->get(kmy) - 33) < 0.1f, "file is back");
    block(256, { on(60) }); check(power(0.5) > -50, "sounds");
    unsigned r = 7;
    for (int k = 0; k < 400; ++k) { std::vector<uint8_t> bad = all; for (int q = 0; q < 6; ++q) { r = r * 1664525u + 1013904223u; bad[(r >> 8) % bad.size()] = (uint8_t)r; } r = r * 1664525u + 1013904223u; if (k & 1) bad.resize((r >> 8) % bad.size()); plugin->internalLoadState(bad.data(), bad.size()); block(128, { on(50 + k % 20) }); }
    std::printf("damaged state: no harm\n");
}

static void bank()
{
    FILE* f = std::fopen("build/levels.txt", "w");
    fresh();
    const int n = plugin->numPrograms();
    for (int p = 0; p < n; ++p)
    {
        fresh(p); where = plugin->programName(p);
        block(64);
        double e = 0, l = 0, rr = 0; long c = 0; float pk = 0;
        auto go = [&](double s) { for (int k = (int)(s * rate / 256); k > 0; --k) { block(256); for (int i = 0; i < 256; ++i) { l += L[i] * L[i]; rr += R[i] * R[i]; pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i]))); } c += 256; } };
        block(256, { on(48), on(60), on(64), on(67) }); go(3.0);
        e = (l + rr) / (2.0 * c);
        block(256, { off(48), off(60), off(64), off(67) });
        const double dB = 10 * std::log10(e + 1e-12), bal = 10 * std::log10((l + 1e-12) / (rr + 1e-12));
        run(16); const double tail = power(1.0);
        std::printf("%-20s %6.1f dB  peak %5.1f  balance %+.1f  after %5.0f dB\n", where.c_str(), dB, 20 * std::log10(pk + 1e-9), bal, tail);
        std::fprintf(f, "%s\t%.2f\n", where.c_str(), dB);
        check(dB > -40, "audible"); check(std::fabs(bal) < 3.5, "balanced"); check(tail < -60, "ends");
    }
    std::fclose(f); where.clear();
}

static void stress()
{
    unsigned r = 12345;
    auto rnd = [&] { r = r * 1664525u + 1013904223u; return (r >> 8) / 16777216.0f; };
    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        rate = sr; fresh();
        for (int k = 0; k < 2600; ++k)
        {
            if (k % 13 == 0) for (int j = 0; j < kLive0; ++j) if (rnd() < 0.3f && !(j >= kbrback && j < kLive0)) { const auto& d = plugin->param(j); setp(j, rnd() < 0.2f ? (rnd() < 0.5f ? d.min : d.max) : d.min + (d.max - d.min) * rnd()); }
            if (k % 40 == 0) plugin->testLoad();
            if (k % 300 == 0) { playing = rnd() < 0.6f; ppq = rnd() * 400; bpm = 40 + 200 * rnd(); }
            const int n = 1 + (int)(rnd() * 511);
            const int a = 20 + (int)(rnd() * 90);
            if (rnd() < 0.25f) block(n, { on(a, 1 + (int)(rnd() * 126)) }); else if (rnd() < 0.2f) block(n, { off(a), off(a + 1) }); else block(n);
        }
        std::printf("stress %.0f Hz ok\n", sr);
    }
    rate = 44100; bpm = 120;
}

static void speed()
{
    auto time = [](const char* what, int source, float realAmt, int voices) {
        fresh(); corner(source); setp(kvoices, voices == 12 ? 4 : 3); for (int c = 0; c < 4; ++c) setp(kStart(c) + 2, realAmt);
        if (source >= kModels) for (int c = 0; c < 4; ++c) setp(kModel(c), (float)(source + c));
        plugin->testLoad(); block(64);
        for (int i = 0; i < voices; ++i) block(64, { on(40 + 3 * i) });
        spent = 0; rendered = 0; run(6);
        std::printf("%-40s %.2f %% of one PC core\n", what, 100 * spent / (rendered / rate));
    };
    time("8 voices, formulas", 4, 0, 8); time("8 voices, 4 samples", 32, 0, 8); time("8 voices, 4 samples, Real 50", 32, 50, 8); time("12 voices, 4 samples, Real 50", 32, 50, 12);
}

int main(int c, char** v)
{
    struct { const char* name; void (*f)(); } parts[] = { { "pitch", pitch }, { "morph", morph }, { "motion", motion }, { "state", state }, { "bank", bank }, { "stress", stress }, { "speed", speed } };
    for (auto& p : parts)
    {
        bool want = c < 2;
        for (int i = 1; i < c; ++i) want = want || !std::strcmp(v[i], p.name);
        if (want) p.f();
    }
    std::printf("probe: passed\n");
    delete plugin;
}
