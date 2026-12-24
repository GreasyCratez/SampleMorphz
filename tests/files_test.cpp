// files_test.cpp - the player's own samples and motions, end to end, on Linux with the real folder layout
// (tools/files_test.py): browse, load, play, record the puck, save, reopen, change program with Keep, broken and missing files.
#include "mpc_vst2_abi.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <string>
#include <thread>
#include <vector>
static int bad;
static void check(bool ok, const char* what) { std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); bad += !ok; }
static VstIntPtr host(AEffect* e, VstInt32 op, VstInt32 i, VstIntPtr, void*, float v)
{
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterAutomate && e) e->setParameter(e, i, v);
    return 0;
}
struct Rig
{
    AEffect* fx; std::map<std::string, int> id; std::vector<float> L;
    VstIntPtr d(int op, int i = 0, VstIntPtr v = 0, void* p = nullptr, float o = 0) { return fx->dispatcher(fx, op, i, v, p, o); }
    explicit Rig(AEffect* e) : fx(e)
    {
        d(effOpen); d(effSetSampleRate, 0, 0, nullptr, 44100); d(effSetBlockSize, 0, 128); d(effMainsChanged, 0, 1);
        for (int i = 0; i < fx->numParams; ++i) { char b[256] = {}; d(effGetParamName, i, 0, b); id[b] = i; }
    }
    ~Rig() { d(effClose); }
    std::string text(const char* n) { char b[256] = {}; d(effGetParamDisplay, id.at(n), 0, b); return b; }
    void run(double sec) { float l[128], r[128]; float* o[2] = { l, r }; L.clear();
        for (int b = 0; b < sec * 344.5; ++b) { fx->processReplacing(fx, o, o, 128); L.insert(L.end(), l, l + 128); std::this_thread::sleep_for(std::chrono::microseconds(1200)); } }
    void press(const char* n) { const int i = id.at(n); fx->setParameter(fx, i, fx->getParameter(fx, i) > .5f ? 0.f : 1.f); run(.15); }
    void set(const char* n, float v) { fx->setParameter(fx, id.at(n), v); }
    void note(int k, bool on) { VstMidiEvent m{}; m.type = kVstMidiType; m.byteSize = sizeof m; m.midiData[0] = (char)(on ? 0x90 : 0x80); m.midiData[1] = (char)k; m.midiData[2] = 100;
        VstEvents e{}; e.numEvents = 1; e.events[0] = (VstEvent*)&m; d(effProcessEvents, 0, 0, &e); }
    int line(const std::string& want) { for (int k = 1; k <= 7; ++k) if (text(("Browse Line " + std::to_string(k)).c_str()).find(want) != std::string::npos) return k; return 0; }
    bool pick(const std::string& want) { const int k = line(want); if (!k) return false; press(("Browse Pick " + std::to_string(k)).c_str()); return true; }
    void show(const char* t) { std::printf("   %s: %s\n", t, text("Browse Path").c_str()); for (int k = 1; k <= 7; ++k) std::printf("      | %s\n", text(("Browse Line " + std::to_string(k)).c_str()).c_str()); std::printf("      status: %s / %s\n", text("Status").c_str(), text("Sample Info").c_str()); }
    double hz()                                                        // autocorrelation: the first strong peak, 80..800 Hz
    {
        std::vector<double> c(560); const size_t o = L.size() / 3; double top = 0;
        for (int lag = 50; lag < 560; ++lag) { double s = 0, e = 1e-9; for (size_t i = o; i < o + 12000; ++i) { s += L[i] * L[i + lag]; e += .5 * (L[i] * L[i] + L[i + lag] * L[i + lag]); } top = std::fmax(top, c[lag] = s / e); }
        for (int g = 55; g < 550; ++g) if (c[g] > .9 * top && c[g] >= c[g - 1] && c[g] >= c[g + 1])
            return 44100.0 / (g + .5 * (c[g - 1] - c[g + 1]) / (c[g - 1] - 2 * c[g] + c[g + 1]));
        return 0;
    }
    double peak() { double m = 0; for (float x : L) m = std::fmax(m, std::fabs(x)); return m; }
};
int main(int, char** a)
{
    void* h = dlopen(a[1], RTLD_NOW);
    if (!h) { std::printf("%s\n", dlerror()); return 1; }
    auto entry = (AEffect* (*)(audioMasterCallback))dlsym(h, "VSTPluginMain");
    auto t0 = std::chrono::steady_clock::now();
    AEffect* made = entry(host);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("made in %.0f ms\n", ms); check(ms < 60, "the host does not wait for the first sample");
    Rig* r = new Rig(made);
    std::printf("open: %.0f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    std::this_thread::sleep_for(std::chrono::milliseconds(2100));                // touches within 2 s of a load are not taken for presses
    r->run(3); r->show("start");
    const auto corner = [&](int c) {                        // the puck in a corner, no path
        r->set("Path", 0); r->set("Morph X", c % 2 ? 1.f : 0.f); r->set("Morph Y", c / 2 ? 0.f : 1.f); };
    r->press("To B"); r->run(.3);
    if (r->line("SampleMorphz Samples")) r->pick("SampleMorphz Samples");
    r->show("SampleMorphz Samples");
    check(r->line("Tone A3") > 0 && r->line("Sub") > 0, "the folder lists the files and the sub-folder");
    check(r->line("notes") == 0, "and not other kinds of file");
    r->pick("Tone A3"); r->run(1.5); r->show("loaded");
    check(r->text("Name B") == "Tone A3" && r->text("B Source") == "Your Sample", "a touch puts the file on corner B");
    corner(1); r->run(.3); r->note(69, true); r->run(1.5); std::printf("   key A4 sounds at %.1f Hz, peak %.3f\n", r->hz(), r->peak());
    check(std::fabs(r->hz() / 440 - 1) < .01 && r->peak() > .02, "it plays in tune, the root found by itself"); r->note(69, false); r->run(1);
    r->press("To C"); r->pick("Sub"); r->run(.3); r->show("sub-folder");
    check(r->pick("Deep"), "a file in the sub-folder"); r->run(2); check(r->text("Name C") == "Deep" && r->text("Name B") == "Tone A3", "loads on corner C (24-bit stereo 96 kHz)");
    // the puck, recorded: two seconds from the bottom left to the top right and back
    r->press("Record"); std::printf("   armed: %s\n", r->text("Motion Text").c_str());
    check(r->text("Motion Text") == "Move the puck to start", "REC waits for the puck");
    for (int k = 0; k <= 80; ++k) { const float t = 1 - std::fabs(k / 40.f - 1); r->set("Morph X", .1f + .8f * t); r->set("Morph Y", .1f + .8f * t); r->run(.025); }
    std::printf("   recording: %s\n", r->text("Motion Text").c_str());
    check(r->text("Motion Text").find("Recording") == 0, "it records as soon as it moves");
    r->press("Record"); r->run(1.2); std::printf("   after: %s, path %s, take %s\n", r->text("Motion Text").c_str(), r->text("Path").c_str(), r->text("Take").c_str());
    check(r->text("Path") == "My Motion" && r->text("Take") == "1", "the second press plays it back");
    const auto travel = [](Rig& q, float& lo, float& hi) { lo = 1; hi = 0; q.note(60, true); for (int k = 0; k < 60; ++k) { q.run(.04); const float x = q.fx->getParameter(q.fx, q.id.at("Live X")); lo = std::fmin(lo, x); hi = std::fmax(hi, x); } q.note(60, false); };
    float lo, hi; travel(*r, lo, hi); std::printf("   the light travels %.2f .. %.2f\n", lo, hi);
    check(lo < .25f && hi > .75f, "and the light goes where the puck went");
    void* chunk = nullptr; const VstIntPtr size = r->d(effGetChunk, 0, 0, &chunk); std::vector<char> state((char*)chunk, (char*)chunk + size);
    { Rig q(entry(host)); q.d(effSetChunk, 0, size, state.data()); q.run(3); check(q.text("Name B") == "Tone A3" && q.text("Name C") == "Deep", "a saved project finds both files again");
      travel(q, lo, hi); std::printf("   reopened, the light travels %.2f .. %.2f\n", lo, hi); check(q.text("Path") == "My Motion" && lo < .25f && hi > .75f, "and the motion"); }
    r->set("Keep", 1); r->run(.2); r->d(effSetProgram, 0, 7); r->run(1.5); std::printf("   Keep Both, program 8: B is %s, path %s\n", r->text("Name B").c_str(), r->text("Path").c_str());
    check(r->text("Name B") == "Tone A3" && r->text("Path") == "My Motion", "Keep: a program change leaves the samples and the motion");
    r->press("Browse Back"); r->run(.3); r->press("To B");
    check(r->pick("Broken"), "a broken file"); r->run(1); std::printf("   status: %s\n", r->text("Status").c_str());
    check(r->text("Status").find("Cannot read") == 0, "says it cannot be read"); r->note(60, true); r->run(.8); check(r->peak() > .01, "and it still plays"); r->note(60, false);
    delete r;
    std::rename((std::string(a[2]) + "/Sub/Deep.wav").c_str(), (std::string(a[2]) + "/Sub/gone.wav").c_str());
    { Rig q(entry(host)); q.d(effSetChunk, 0, size, state.data()); q.run(3); std::printf("   status: %s\n", q.text("Status").c_str());
      check(q.text("Status").find("Missing") == 0, "a missing file is named"); q.note(60, true); q.run(1); check(q.peak() > .01, "and the rest still plays"); }
    std::printf(bad ? "FAILED\n" : "PASS\n");
    return bad != 0;
}
