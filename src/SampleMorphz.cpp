// GreasyCratez SampleMorphz: a morphing synthesizer for the player's own samples. SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// Signal flow:
//   four corners, each a formula spectrum (sm_models.h) or a recording taken apart into 64 partials, 16 noise bands, a
//   pitch line and its body (sm_analysis.h, on a worker thread) -> up to twelve voices: the puck's place on the square
//   decides how much of each corner every partial, noise band and tuning is; the recordings themselves can lead the
//   attack or join in (sm_engine.h) -> Bright, Odd/Even, Stretch, spectral low-pass, vowel -> width -> drive -> shelves
//   -> chorus -> echo in time with the MPC -> reverb -> volume -> soft clip -> out
//   The puck is moved by hand, by ten fixed paths, or by the player's own recorded motion (sm_motion.h).
//
// Threads:
//   audio   plays, records and plays back motion; takes finished samples from pending_, gives the old ones back through
//           retired_; it alone calls the host, at most eight parameter reports a block, none in the 2 s after a load
//   worker  reads and analyses files, browses, writes the display's texts; raises flags for the reports
//
// The parameter list comes from tools/panel.py (src/sm_params.h), the factory programs from tools/bank.py
// (src/sm_bank.h). Parameter 0 is Volume, which the MPC nudges on every load.

#include "sm_engine.h"
#include "sm_files.h"
#include "sm_bank.h"
#include "gc_preset_report.h"
#include "gc_banks.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace sm;

namespace {
int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string noteName(int n)            // the MPC's octaves: 60 = C3
{
    static const char* const k[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return std::string(k[((n % 12) + 12) % 12]) + std::to_string(n / 12 - 2);
}
constexpr int kYours = kSourceCount - 1;
constexpr int kModel(int s) { return kmodelA + 4 * s; }        // then level, tune, tone
constexpr int kStart(int s) { return kstartA + 4 * s; }        // then loop, real, root
}  // namespace

class SampleMorphz : public mpc::Plugin
{
    typedef std::array<float, Count> Patch;
    // what the audio thread plays from: made and freed by the worker
    struct Load { std::shared_ptr<const Sample> s[4]; uint32_t serial[4] = { 0, 0, 0, 0 }; };
    struct Want
    {
        int source = -1;
        float cutLen = 0;
        uint32_t serial = 0;
        bool operator==(const Want& o) const { return source == o.source && cutLen == o.cutLen && serial == o.serial; }
    };

    static mpc::PluginInfo infoForHost()
    {
        mpc::PluginInfo i;
        i.name = "SampleMorphz";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('S', 'M', 'r', 'z');   // == "uid" in plugin.json
        i.version = 1010;                               // 0.1.1
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 441000;
        return i;
    }
    static int pick(float x, int n) { return std::min(n - 1, std::max(0, (int)(x + 0.5f))); }

public:
    SampleMorphz() : mpc::Plugin(infoForHost()), desk_(std::make_unique<MotionDesk>())
    {
        shared_.lib = &lib_;
        for (int i = 0; i < MAXV; ++i) voice_[i].index = i;
        std::vector<float> seed((size_t)Count);
        for (int j = 0; j < Count; ++j)
        {
            mpc::Param d = descriptor(j);
            if (j >= kSound || j == kbrowse || j == kloadto || j == kkeep || j == kcutlen) d.automatable = false;
            if (j == krec || j == kplay) d.automatable = true;          // so a pad or a sequence can press them
            if (j == kbank) d.automatable = true;          // the Bank knob: all a host without a touch screen needs
            addParam(d);
            seed[(size_t)j] = d.def;
        }
        for (const BankProgram& p : factoryBank)
        {
            std::vector<float> v = seed;
            for (int j = 0; j < p.count; ++j) v[(size_t)p.values[j].id] = p.values[j].value;
            addProgram(p.name, v);
        }
        std::fill(shown_, shown_ + kLive, -1);
        pluginDir_ = pluginFolder();   // (not mpc::pluginFolder(): its static crashes at unload)
        quietUntil_.store(nowMs() + 2000);
        shelf_.look(pluginDir_);
        openFolder("", "");
        for (int j = kSound; j < kLive0; ++j) keyLast_[j] = get(j);
#if defined(SAMPLEMORPHZ_PROBE)
        firstLoad();                                        // the probe has no worker
#endif
    }

    ~SampleMorphz() override
    {
        stopWorker();
        delete pending_.exchange(nullptr);
        delete retired_.exchange(nullptr);
        delete incoming_;
        delete playing_;
    }

    void startWorker() { if (!worker_.joinable()) worker_ = std::thread([this] { workerLoop(); }); }
    void stopWorker()
    {
        { std::lock_guard<std::mutex> lk(wakeMutex_); stop_.store(true); }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    // the probe (tests/probe.cpp) runs without the worker: one of its rounds, now; and an end to the quiet after a load
    void testLoad() { delete retired_.exchange(nullptr); if (restored_.exchange(false)) for (auto& u : userSerial_) ++u; browserTick(); sourcesTick(true); namesTick(); }
    void testAwake() { quietUntil_.store(0); }
    void testFile(int s, const std::string& path) { loadto(s); loadUser(path); testLoad(); }
    MotionDesk& desk() { return *desk_; }
    const Voice& voice(int i) const { return voice_[i]; }
    std::string testText(int j) { std::string s; formatValue(j, get(j), s); return s; }

    void prepare(double, int) override
    {
        reset();
        // the host's own thread, once: a moment for the first samples to arrive, so a quick offline render is not silent
        if (!waited_ && worker_.joinable())
            for (int k = 0; k < 50 && !loaded_.load(std::memory_order_acquire); ++k) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        waited_ = true;
    }
    void reset() override { clear_.store(true, std::memory_order_release); }

    // ----- a program pick leaves the keys, the displays and the recording settings alone; Keep holds on to more ----------
    void beforePick()
    {
        picking_.store(true, std::memory_order_release);
        for (int j = 0; j < Count; ++j) kept_[j] = get(j);
    }
    void afterPick()
    {
        auto keep = [&](int a, int b) { for (int j = a; j <= b; ++j) set(j, kept_[j]); };
        keep(kSound, Count - 1);
        keep(ktake, ktake); keep(kreclen, krecsnap); keep(kloadto, kcutlen);
        const int what = pick(kept_[kkeep], 4);
        if (what & 1) keep(kmodelA, krootD);
        if (what & 2) { keep(kmx, kptrig); keep(kmdir, kvelsize); }
        picked_.store(true, std::memory_order_release);
        fresh_.store(true, std::memory_order_release);
        picking_.store(false, std::memory_order_release);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        if (ctx.numOutputs < 1) return;
        Patch p{};
        for (int j = 0; j < kLive0; ++j) { const float x = get(j); p[(size_t)j] = std::isfinite(x) ? x : param(j).def; }
        const float rate = ctx.sampleRate >= 16000.0 && ctx.sampleRate <= 192000.0 ? (float)ctx.sampleRate : 44100.0f;
        if (clear_.exchange(false, std::memory_order_acq_rel) || sr_ != rate)
        {
            sr_ = rate;
            fx_.sr = rate; fx_.clear();
            for (Voice& v : voice_) v.kill();
            for (Controls& k : ctrl_) k = Controls{};
            stackN_ = 0; sequence_ = 0; lastPitch_ = -1; volume_ = 0;
            std::fill(shown_, shown_ + kLive, -1);
            std::fill(barLevel_, barLevel_ + kBars, 0.0f);
            liveClock_ = (int)(2.0f * rate);
            desk_->reset();
        }
        takeLoad(ctx.numFrames);
        report(ctx.numFrames);
        motion(p, ctx);
        derive(p, ctx);
        Fx::Set set = effects(p);
        const float volumeTarget = set.volume;
        if (volume_ <= 0) volume_ = volumeTarget;
        int event = 0, done = 0;
        while (done < ctx.numFrames)
        {
            while (event < ctx.numMidiEvents && ctx.midi[event].sampleOffset <= done) midi(ctx.midi[event++]);
            int n = std::min(TICK, ctx.numFrames - done);
            if (event < ctx.numMidiEvents) n = std::min(n, std::max(1, ctx.midi[event].sampleOffset - done));
            float l[TICK] = {}, r[TICK] = {};
            for (int i = 0; i < MAXV; ++i)
                if (voice_[i].active())
                {
                    if (i >= ctl_.limit && !voice_[i].releasing) voice_[i].off(false);     // beyond a lowered limit: let go
                    voice_[i].render(shared_, ctl_, ctrl_[voice_[i].ch], l, r, n);
                }
            volume_ += (volumeTarget - volume_) * std::min(1.0f, (float)n / (0.01f * sr_));
            set.volume = volume_;
            fx_.process(l, r, n, set);
            for (int i = 0; i < n; ++i)
            {
                ctx.outputs[0][done + i] = l[i];
                if (ctx.numOutputs > 1) ctx.outputs[1][done + i] = r[i];
            }
            done += n;
            ctl_.globalPhase += desk_->perTick * n;
        }
        while (event < ctx.numMidiEvents) midi(ctx.midi[event++]);
        show(ctx.numFrames);
    }

    bool formatValue(int j, float v, std::string& out) override
    {
        if (j == kbank) { out = shelf_.text((int)std::lround(v)); return true; }
        char b[64];
        auto text = [&](const std::string& s) { std::lock_guard<std::mutex> lk(txt_); out = s; return true; };
        auto print = [&](const char* f, double x) { std::snprintf(b, sizeof b, f, x); out = b; return true; };
        const int n = (int)std::lround(v);
        if (j >= kbrl1 && j < kbrl1 + kLines) return text(brLines_[j - kbrl1]);
        if (j >= knameA && j < knameA + 4) return text(name_[j - knameA]);
        if (j >= kmodelA && j < kstartA)
        {
            const int what = (j - kmodelA) & 3;
            if (what == 2) { std::snprintf(b, sizeof b, "%+d st", n); out = n ? b : "0 st"; return true; }
        }
        if (j >= kstartA && j <= krootD && ((j - kstartA) & 3) == 3) { out = n <= 0 ? "Auto" : noteName(n); return true; }
        switch (j)
        {
            case kstatus: return text(status_);
            case kinfo: return text(info_);
            case kbrpath: return text(brPath_);
            case kbrowse: return text(brPos_);
            case kmtext: out = motionText(); return true;
            case ktake: { const int c = desk_->take[pick(v - 1.0f, kTakes)].points(); out = std::to_string(n) + (c ? "" : " (empty)"); return true; }
            case kspeed: case ktime: return print("%.2f x", v);
            case kcutlen: return print("%.2f s", v);
            case kprotate: return print("%.0f deg", v);
            case kvowel:
            {
                const float pos = sat(v * 0.01f) * 4.0f;
                const int a = std::min(3, (int)pos);
                const float f = pos - (float)a;
                out = f < 0.12f ? lib_.vowelName[a] : f > 0.88f ? lib_.vowelName[a + 1] : std::string(lib_.vowelName[a]) + " > " + lib_.vowelName[a + 1];
                return true;
            }
            case kcutoff: if (v >= 99.5f) { out = "Open"; return true; } break;
            default:
                if (j >= kSound) { out.clear(); return true; }    // keys and pictures say nothing
                break;
        }
        // the MPC shows only this text, never the unit beside it: so the unit goes in the text
        const std::string& u = param(j).unit;
        if (u.empty()) return false;
        if (u == "ms" && v >= 999.5f) return print(v >= 9999.5f ? "%.1f s" : "%.2f s", v * 0.001);
        out = param(j).display(v) + " " + u;
        return true;
    }

    // ----- state: the player's files and takes (parameters are saved by the framework) ------------------------------------
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        std::string f[4];
        { std::lock_guard<std::mutex> lk(txt_); for (int s = 0; s < 4; ++s) f[s] = user_[s]; }
        auto word = [&](uint32_t v) { for (int k = 0; k < 4; ++k) out.push_back((uint8_t)(v >> (8 * k))); };
        out.clear();
        word(kMagic);
        for (const std::string& s : f) { word((uint32_t)s.size()); out.insert(out.end(), s.begin(), s.end()); }
        for (const Take& t : desk_->take)
        {
            const int n = t.points();
            uint32_t o; const float g = t.origin.load(); std::memcpy(&o, &g, 4);
            word((uint32_t)n); word(t.centre.load()); word(o);
            for (int i = 0; i < n; ++i) word(t.pt[i].load(std::memory_order_relaxed));
        }
    }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        quietUntil_.store(nowMs() + 2000);
        size_t at = 0;
        auto word = [&](uint32_t& v) { if (at + 4 > size) return false; v = (uint32_t)data[at] | (uint32_t)data[at + 1] << 8 | (uint32_t)data[at + 2] << 16 | (uint32_t)data[at + 3] << 24; at += 4; return true; };
        uint32_t w = 0;
        if (word(w) && w == kMagic)
        {
            bool ok = true;
            for (int s = 0; s < 4 && ok; ++s)
            {
                ok = word(w) && w <= 4096 && at + w <= size;
                if (!ok) break;
                std::lock_guard<std::mutex> lk(txt_);
                user_[s].assign((const char*)data + at, w);
                at += w;
            }
            for (Take& t : desk_->take)
            {
                uint32_t n = 0, c = 0, o = 0;
                t.n.store(0, std::memory_order_release);
                ok = ok && word(n) && word(c) && word(o) && n <= (uint32_t)kMaxPoints && at + 4 * (size_t)n <= size;
                if (!ok) continue;
                for (uint32_t i = 0; i < n; ++i) { word(w); t.pt[i].store(w, std::memory_order_relaxed); }
                float g; std::memcpy(&g, &o, 4);
                t.centre.store(c); t.origin.store(std::isfinite(g) ? g : 0.0f);
                t.n.store((int)n, std::memory_order_release);
            }
        }
        desk_->loaded();
        fresh_.store(true, std::memory_order_release);
        restored_.store(true, std::memory_order_release);
    }

    void put(int j, float v)                                        // any thread
    {
        const mpc::Param& d = param(j);
        v = clampf(v, d.min, d.max);
        if (d.kind != mpc::Param::Kind::Float) v = std::round(v);
        if (get(j) == v) return;
        set(j, v);
        mark(j);
    }

private:
    static constexpr uint32_t kMagic = 0x314F4D53;   // "SMO1"

    // ================================================ audio thread ====================================================
    void takeLoad(int frames)
    {
        if (fresh_.exchange(false, std::memory_order_acq_rel)) { std::fill(formula_, formula_ + 4, -1); programTold_ = true; }
        if (!incoming_)
        {
            ctl_.duck = false;
            incoming_ = pending_.exchange(nullptr, std::memory_order_acq_rel);
            duckLeft_ = (int)(0.008f * sr_) + TICK;
            bool any = false;
            for (const Voice& v : voice_) any |= v.active();
            if (!any) duckLeft_ = 0;
        }
        if (!incoming_) return;
        if (duckLeft_ > 0) { ctl_.duck = true; duckLeft_ -= frames; return; }        // the recordings fade out before they go
        if (retired_.load(std::memory_order_acquire) != nullptr) return;
        retired_.store(playing_, std::memory_order_release);
        playing_ = incoming_;
        incoming_ = nullptr;
        ctl_.duck = false;
    }

    // A key flips its parameter at every touch; each flip is one press. Flips that come with a load are not.
    bool keyPressed(int j, float v)
    {
        if (std::fabs(v - keyLast_[j]) <= 0.25f) return false;
        keyLast_[j] = v;
        return nowMs() >= quietUntil_.load(std::memory_order_relaxed);
    }

    void report(int frames)
    {
        // after a program pick the preset report has the host's ear; ours follow a quarter second later
        if (picked_.exchange(false, std::memory_order_acq_rel)) hold_ = (int)(0.25f * sr_);
        if (hold_ > 0) { hold_ -= frames; return; }
        if (dirtyCount_.load(std::memory_order_acquire) <= 0) return;
        if (nowMs() < quietUntil_.load(std::memory_order_relaxed)) return;
        for (int sent = 0, i = 0; i < Count && sent < 8; ++i)
        {
            const int j = reportNext_;
            reportNext_ = (reportNext_ + 1) % Count;
            if (!dirty_[j].exchange(false, std::memory_order_acq_rel)) continue;
            dirtyCount_.fetch_sub(1, std::memory_order_acq_rel);
            notifyHostParameterChanged(j);
            ++sent;
        }
    }
    void mark(int j) { if (!dirty_[j].exchange(true, std::memory_order_acq_rel)) dirtyCount_.fetch_add(1, std::memory_order_acq_rel); }

    void motion(Patch& p, const mpc::ProcessContext& ctx)
    {
        MotionDesk::In i;
        i.x = p[kmx] * 0.01f; i.y = p[kmy] * 0.01f; i.size = p[kpsize] * 0.01f; i.turn = p[kprotate] / 360.0f;
        i.path = pick(p[kpath], kPathCount); i.take = pick(p[ktake] - 1.0f, kTakes);
        i.len = pick(p[kreclen], 8); i.begin = pick(p[krecbegin], 3); i.mode = pick(p[krecmode], 2); i.snap = pick(p[krecsnap], 3);
        i.dir = pick(p[kmdir], 3); i.step = pick(p[kmstep], 7); i.sync = pick(p[kpsync], 9);
        i.smooth = p[kmsmooth] * 0.01f; i.speed = p[kspeed]; i.rate = p[kprate];
        const int trig = pick(p[kptrig], 3);
        i.once = trig == 2; i.free = trig == 0;
        if (!picking_.load(std::memory_order_acquire))
        {
            i.rec = keyPressed(krec, p[krec]); i.play = keyPressed(kplay, p[kplay]);
            i.undo = keyPressed(kundo, p[kundo]); i.wipe = keyPressed(kwipe, p[kwipe]);
        }
        i.program = programTold_; programTold_ = false;
        for (int e = 0; e < ctx.numMidiEvents; ++e) i.note = i.note || ctx.midi[e].isNoteOn();
        const mpc::Transport& t = ctx.transport;
        bpm_ = t.tempoValid && t.bpm >= 20 && t.bpm <= 400 ? (float)t.bpm : 120.0f;
        i.bpm = bpm_; i.playing = t.playing && t.ppqValid; i.ppq = t.ppqPos;
        i.bar = t.timeSigDenominator > 0 && t.timeSigNumerator > 0 ? 4.0 * t.timeSigNumerator / t.timeSigDenominator : 4.0;
        if (!(i.bar >= 1.0 && i.bar <= 16.0)) i.bar = 4.0;
        i.frames = ctx.numFrames; i.sr = sr_;
        desk_->run(i, *this);
        ctl_.x = desk_->x; ctl_.y = desk_->y; ctl_.size = desk_->size; ctl_.rot = desk_->turn;
        ctl_.route = desk_->route;
        ctl_.trig = desk_->forceFree ? 0 : trig;
        ctl_.pathInc = desk_->perTick * TICK;
        ctl_.globalPhase = desk_->cycle - desk_->perTick * ctx.numFrames;      // the counter is at the block's end already
        // Smooth on a stepped walk is a glide between the steps
        float tau = 0.0f;
        const float smooth = p[kmsmooth] * 0.01f;
        if (ctl_.route.steps > 0.01) tau = smooth * 0.5f * (float)(desk_->cycleBeats / ctl_.route.steps) * 60.0f / bpm_;
        else if (ctl_.route.path == 9) tau = smooth * 0.12f * desk_->cycleBeats * 60.0f / bpm_;
        ctl_.slew = 1.0f - std::exp(-(float)TICK / (sr_ * std::max(0.005f, tau)));
    }

    // ---- parameters -> engine settings, once a block ------------------------------------------------------
    void derive(const Patch& p, const mpc::ProcessContext&)
    {
        Ctl& c = ctl_;
        c.sr = sr_;
        c.fan = p[kfan] * 0.01f; c.velSize = p[kvelsize] * 0.01f; c.human = p[kmhuman] * 0.01f;
        c.bright = p[kbright] * 0.01f; c.formant = p[kformant]; c.speed = 1.0f / p[ktime];
        c.attack = p[kattack] * 0.01f; c.body = p[kbody] * 0.01f; c.life = p[klife] * 0.01f;
        for (int s = 0; s < 4; ++s)
        {
            const int src = pick(p[(size_t)kModel(s)], kSourceCount);
            c.smp[s] = nullptr;
            if (src < kModels) c.model[s] = formula_[s] = src;
            else if (playing_ && playing_->s[s]) { c.smp[s] = playing_->s[s].get(); c.serial[s] = playing_->serial[s]; c.model[s] = -1; }
            else c.model[s] = formula_[s];                   // the old spectrum plays until the sample is there
            c.level[s] = p[(size_t)kModel(s) + 1] * 0.01f;
            c.tune[s] = std::exp2(std::round(p[(size_t)kModel(s) + 2]) / 12.0f);
            c.tone[s] = p[(size_t)kModel(s) + 3] * 0.01f;
            c.start[s] = p[(size_t)kStart(s)] * 0.01f;
            c.loop[s] = pick(p[(size_t)kStart(s) + 1], 5);
            c.real[s] = p[(size_t)kStart(s) + 2] * 0.01f;
            const float root = std::round(p[(size_t)kStart(s) + 3]);
            c.rootMul[s] = root > 0.5f && c.smp[s] ? std::exp2((c.smp[s]->root - root) / 12.0f) : 1.0f;
        }
        c.oddEven = p[koddeven] * 0.01f; c.stretch = p[kstretch] * 0.01f;
        c.drift = p[kdrift] * 0.01f; c.spread = p[kspread] * 0.01f;
        c.cutoff = p[kcutoff] * 0.01f; c.peak = p[kpeak] * 0.01f; c.fenv = p[kfenv] * 0.01f; c.fkey = p[kfkey] * 0.01f;
        c.vowel = p[kvowel] * 0.01f; c.vowelMix = p[kvowelmix] * 0.01f;
        c.noise = p[knoise] * 0.01f; c.noiseTone = p[kncolor] * 0.01f;
        c.amp = { envCoef(p[kaatk], sr_), envCoef(p[kadec], sr_), p[kasus] * 0.01f, envCoef(p[karel], sr_) };
        c.mod = { envCoef(p[kmatk], sr_), envCoef(p[kmdec], sr_), p[kmsus] * 0.01f, envCoef(p[kmrel], sr_) };
        c.lfoInc = p[klforate] * TICK / sr_;
        c.vibrato = p[kvibrato] * 0.01f; c.wobble = p[kwobble] * 0.01f;
        c.lfoDelayTicks = p[klfodelay] * 0.001f * sr_ / TICK;
        c.envX = p[kenvx] * 0.01f; c.envY = p[kenvy] * 0.01f;
        c.velBright = p[kvelbright] * 0.01f; c.velLevel = p[kvellevel] * 0.01f;
        c.glide = p[kglide]; c.bendRange = p[kbend]; c.fine = p[ktune] * 0.01f;
        c.wheelDest = pick(p[kwheel], 5); c.touchDest = pick(p[ktouch], 5);
        c.wheelAmt = p[kwheelamt] * 0.01f; c.touchAmt = p[ktouchamt] * 0.01f;
        static constexpr int limits[] = { 1, 1, 4, 8, 12 };
        const int mode = pick(p[kvoices], 5);
        c.limit = limits[mode]; c.mono = mode < 2; c.legato = mode == 1;
        shared_.setup(sr_, c.peak);
    }
    Fx::Set effects(const Patch& p) const
    {
        Fx::Set s;
        static constexpr float beats[] = { 0.25f, 1.0f / 3, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
        s.drive = p[kdrive] * 0.01f;
        s.chorus = p[kchorus] * 0.01f; s.chRate = p[kchrate]; s.chDepth = p[kchdepth] * 0.01f;
        s.width = p[kwidth] * 0.01f;
        s.dMix = p[kdmix] * 0.01f;
        s.dSamples = clampf(beats[pick(p[kdtime], 7)] * 60.0f / bpm_ * sr_, 64.0f, Fx::kDl - 4.0f);
        s.dFb = p[kdfb] * 0.01f; s.dTone = p[kdtone] * 0.01f;
        s.rMix = p[krmix] * 0.01f * 0.9f; s.rSize = p[krsize] * 0.01f; s.rDamp = p[krdamp] * 0.01f; s.rMod = p[krmod] * 0.01f;
        s.low = std::pow(10.0f, p[klow] / 20.0f) - 1.0f; s.high = std::pow(10.0f, p[khigh] / 20.0f) - 1.0f;
        s.volume = std::pow(10.0f, p[kvolume] / 20.0f);
        return s;
    }

    // ---- notes ---------------------------------------------------------------------------------------------
    void noteOn(int ch, int n, int vel)
    {
        const Ctl& c = ctl_;
        float from = c.glide > 0 ? lastPitch_ : -1.0f;
        lastPitch_ = (float)n;
        if (c.mono)
        {
            if (stackN_ < 16) { stack_[stackN_] = n; stackCh_[stackN_++] = ch; }
            Voice& v = voice_[0];
            const bool tie = c.legato && v.active() && v.down;
            if (v.active() && c.glide > 0) from = v.pitch;
            v.start(shared_, c, n, ch, vel, ++sequence_, from, tie);
            return;
        }
        Voice* take = nullptr;
        for (int i = 0; i < c.limit && !take; ++i)
            if (voice_[i].active() && voice_[i].note == n && voice_[i].ch == ch) take = &voice_[i];   // re-struck: keeps ringing
        for (int i = 0; i < c.limit && !take; ++i)
            if (!voice_[i].active()) take = &voice_[i];
        if (!take)
        {
            take = &voice_[0];
            for (int i = 1; i < c.limit; ++i)
            {
                Voice& v = voice_[i];
                const bool better = v.releasing != take->releasing ? v.releasing : v.releasing ? v.level < take->level : v.stamp < take->stamp;
                if (better) take = &v;
            }
        }
        take->start(shared_, c, n, ch, vel, ++sequence_, from, false);
    }
    void noteOff(int ch, int n)
    {
        const Ctl& c = ctl_;
        if (c.mono)
        {
            for (int i = 0; i < stackN_; ++i)
                if (stack_[i] == n && stackCh_[i] == ch)
                {
                    for (int j = i; j + 1 < stackN_; ++j) { stack_[j] = stack_[j + 1]; stackCh_[j] = stackCh_[j + 1]; }
                    --stackN_;
                    break;
                }
            Voice& v = voice_[0];
            if (!v.active() || v.note != n) return;
            if (stackN_ > 0)                                  // fall back to the key still held
            {
                const float from = v.pitch;
                v.start(shared_, c, stack_[stackN_ - 1], stackCh_[stackN_ - 1], (int)(v.vel * 127), ++sequence_, c.glide > 0 ? from : -1.0f, true);
                return;
            }
            v.off(ctrl_[ch].pedal);
            return;
        }
        for (Voice& v : voice_)
            if (v.active() && v.ch == ch && v.note == n && v.down) v.off(ctrl_[ch].pedal);
    }
    void midi(const mpc::MidiEvent& e)
    {
        const int ch = e.channel();
        Controls& k = ctrl_[ch];
        if (e.isNoteOn()) { noteOn(ch, e.note(), e.velocity()); return; }
        if (e.isNoteOff()) { noteOff(ch, e.note()); return; }
        if (e.isPitchBend()) k.bend = e.pitchBend() / 8192.0f;
        if (e.isAftertouch()) k.pressure = e.data[1] / 127.0f;
        if (!e.isController()) return;
        const int cc = e.controller();
        const float x = e.controllerValue() / 127.0f;
        if (cc == 1) k.wheel = x;
        if (cc == 64)
        {
            k.pedal = x >= 0.5f;
            if (!k.pedal)
                for (Voice& v : voice_)
                    if (v.active() && v.ch == ch && !v.down && !v.releasing) v.off(false);
        }
        if (cc == 121) k = Controls{};
        if (cc == 123 || cc == 120)
        {
            stackN_ = 0;
            for (Voice& v : voice_)
                if (v.active() && v.ch == ch) { if (cc == 120) v.kill(); else v.off(false); }
        }
    }

    // ---- the live pictures: once a block, bounded ----------------------------------------------------------------------
    void show(int frames)
    {
        static constexpr int edge[kBars + 1] = { 0, 1, 2, 3, 4, 6, 8, 11, 14, 18, 23, 29, 36, 44, 52, 58, 64 };
        const Voice* newest = nullptr;
        float power[kBars] = {};
        for (const Voice& v : voice_)
            if (v.active())
            {
                if (!newest || v.stamp > newest->stamp) newest = &v;
                for (int b = 0; b < kBars; ++b)
                    for (int h = edge[b]; h < edge[b + 1]; ++h) power[b] += v.amp[h] * v.amp[h];
            }
        const float up = std::min(1.0f, (float)frames / (0.02f * sr_)), down = std::min(1.0f, (float)frames / (0.25f * sr_));
        for (int b = 0; b < kBars; ++b)
        {
            const float dB = 10.0f * std::log10(power[b] + 1e-12f) - 20.0f * std::log10(ctl_.gain);
            const float x = sat((dB + 46.0f) / 44.0f);
            barLevel_[b] += (x > barLevel_[b] ? up : down) * (x - barLevel_[b]);
        }
        const int state = desk_->state.load(std::memory_order_relaxed);
        dots(frames, state);
        if ((liveClock_ -= frames) > 0) return;
        liveClock_ = (int)(sr_ / 15.0f);
        // the puck: the newest note's, or where the shared counter has it
        float px = ctl_.x, py = ctl_.y;
        if (newest) { px = newest->px; py = newest->py; }
        else if (ctl_.size > 0)
        {
            float qx, qy;
            ctl_.route.at(desk_->cycle, qx, qy);
            const float cr = fastSin(ctl_.rot + 0.25f), sn = fastSin(ctl_.rot), size = 0.5f * ctl_.size;
            px += size * (qx * cr - qy * sn); py += size * (qx * sn + qy * cr);
        }
        put(kmstate, (float)state);
        progTick_ = !progTick_;
        if (progTick_) put(kmprog, std::floor(desk_->place() * kProgress));
        const int say = desk_->say.load(std::memory_order_relaxed), take = desk_->takeShown.load(std::memory_order_relaxed);
        const uint32_t key = (uint32_t)state + 8u * (uint32_t)say + 64u * (uint32_t)take + 512u * (uint32_t)(desk_->sixteenth.load(std::memory_order_relaxed) / 4)
                             + 65536u * (uint32_t)ctl_.route.path + 1048576u * (uint32_t)(desk_->take[take].points() & 4095) + 7u * (uint32_t)desk_->target.load(std::memory_order_relaxed) * 16777216u;
        if (key != textKey_) { textKey_ = key; set(kmtext, get(kmtext) > 0.5f ? 0.0f : 1.0f); mark(kmtext); }
        const int pts = desk_->take[pick(get(ktake) - 1.0f, kTakes)].points() > 0;
        if (pts != takeFull_) { takeFull_ = pts; mark(ktake); }
        for (int n = 0, sent = 0; n < kLive && sent < 6; ++n)
        {
            const int j = n < 2 ? n : 2 + (liveNext_ + n - 2) % kBars;
            const int steps = j < 2 ? 96 : 11;
            const int q = (int)(sat(j == 0 ? px : j == 1 ? py : barLevel_[j - 2]) * (float)steps + 0.5f);
            if (q == shown_[j]) continue;
            shown_[j] = q;
            put(klivex + j, (float)q / (float)steps);
            ++sent;
            if (j >= 2 && sent == 6) liveNext_ = (j - 1) % kBars;
        }
    }
    void dot(int k, float x, float y)
    {
        put(kdotx1 + 2 * k, std::round(sat(x) * 200.0f) / 200.0f);
        put(kdotx1 + 2 * k + 1, std::round(sat(y) * 200.0f) / 200.0f);
    }
    // 24 dots draw the way the puck goes. Redrawn when it has stopped changing for a moment, not while a knob turns.
    void dots(int frames, int state)
    {
        if (state == kRecording)
        {
            const int w = desk_->recordedPoints();
            if (dotStride_ == 0) { dotStride_ = 4; dotDone_ = 0; for (int k = 0; k < kDots; ++k) dot(k, ctl_.x, ctl_.y); }
            while (w > dotStride_ * kDots) { dotStride_ *= 2; dotDone_ = 0; }
            const Take& t = desk_->recordingTake();
            for (; dotDone_ < kDots && dotDone_ * dotStride_ < w; ++dotDone_) { float x, y; t.get(dotDone_ * dotStride_, x, y); dot(dotDone_, x, y); }
            dotSig_[0] = -1;
            return;
        }
        dotStride_ = 0;
        const float sig[6] = { (float)ctl_.route.path + 16.0f * (ctl_.route.path == kMine ? get(ktake) : 0.0f), ctl_.route.take ? (float)ctl_.route.take->points() + (float)(ctl_.route.take->centre.load(std::memory_order_relaxed) >> 20) * 0.0001f : 0.0f,
                               ctl_.size, ctl_.rot, ctl_.x, ctl_.y };
        if (std::memcmp(sig, dotNow_, sizeof sig) != 0) { std::memcpy(dotNow_, sig, sizeof sig); dotWait_ = (int)(0.12f * sr_); return; }
        if (dotWait_ > 0 && (dotWait_ -= frames) > 0) return;
        if (state == kOverdub && (dotAgain_ -= frames) <= 0) { dotAgain_ = (int)(0.5f * sr_); dotSig_[0] = -1; }       // the take is changing under it
        if (std::memcmp(sig, dotSig_, sizeof sig) == 0) return;
        std::memcpy(dotSig_, sig, sizeof sig);
        Route r = ctl_.route;
        r.steps = 0; r.dir = 0; r.once = false;
        const float cr = fastSin(ctl_.rot + 0.25f), sn = fastSin(ctl_.rot), size = 0.5f * ctl_.size;
        for (int k = 0; k < kDots; ++k)
        {
            float qx = 0, qy = 0;
            r.at((double)k / kDots * (endless(r.path) ? 3.0 : r.path == 7 ? 2.0 : 1.0), qx, qy);
            dot(k, ctl_.x + size * (qx * cr - qy * sn), ctl_.y + size * (qx * sn + qy * cr));
        }
    }

    // any thread: only atomics
    std::string motionText() const
    {
        const MotionDesk& d = *desk_;
        const int state = d.state.load(), say = d.say.load(), t = d.takeShown.load(), n = d.take[t].points();
        const double bar = std::max(1.0f, d.barBeats.load());
        const std::string take = "Take " + std::to_string(t + 1);
        auto length = [&](double beats) {
            char b[32];
            const double bars = beats / bar;
            if (std::fabs(bars - std::round(bars)) < 0.01 && bars > 0.5) std::snprintf(b, sizeof b, "%d bar%s", (int)std::lround(bars), bars > 1.5 ? "s" : "");
            else if (std::fabs(beats - std::round(beats)) < 0.01) std::snprintf(b, sizeof b, "%d beat%s", (int)std::lround(beats), beats > 1.5 ? "s" : "");
            else std::snprintf(b, sizeof b, "%.1f beats", beats);
            return std::string(b);
        };
        if (state == kArmed) { static const char* const w[3] = { "Move the puck to start", "Play a note to start", "Starts on the next bar" }; return w[pick(get(krecbegin), 3)]; }
        if (state == kRecording)
        {
            const int beat = d.sixteenth.load() / 4, perBar = std::max(1, (int)std::lround(bar)), goal = d.target.load();
            std::string s = "Recording " + std::to_string(beat / perBar + 1) + "." + std::to_string(beat % perBar + 1);
            if (goal > 0) s += " of " + length(goal / 4.0);
            return s;
        }
        if (state == kOverdub) return "Overdub: move the puck";
        if (say == kSayEmpty) return take + " is empty";
        if (say == kSayNoUndo) return "Nothing to undo";
        if (say == kSayCleared) return take + " cleared";
        if (say == kSayUndone) return "Undone: " + take;
        const int path = pick(get(kpath), kPathCount);
        if (path == kMine || path == 0) return n ? take + ": " + length((double)n / kPerBeat) + (path ? "" : ", off") : take + " is empty";
        return "Path: " + param(kpath).choices[(size_t)path];
    }

    // ================================================ worker thread ===================================================
    void workerLoop()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        firstLoad();                                        // not in the constructor: the MPC would stand still meanwhile
        std::unique_lock<std::mutex> lk(wakeMutex_);
        while (!stop_.load())
        {
            wake_.wait_for(lk, std::chrono::milliseconds(30), [this] { return stop_.load(); });
            if (stop_.load()) break;
            lk.unlock();
            delete retired_.exchange(nullptr, std::memory_order_acq_rel);
            if (!picking_.load(std::memory_order_acquire))
            {
                if (restored_.exchange(false, std::memory_order_acq_rel)) { bankShown_.clear(); syncKeys(); for (uint32_t& u : userSerial_) ++u; sourcesTick(true); }
                browserTick();
                banksTick();
                sourcesTick(false);
                namesTick();
            }
            lk.lock();
        }
    }

    void firstLoad() { sourcesTick(true); namesTick(); loaded_.store(true, std::memory_order_release); }
    void syncKeys() { for (int j = kbrback; j < kLive0; ++j) keyLast_[j] = get(j); }

    // the page re-reads a text when its parameter's value changes, so flip it
    void say(int j, std::string& slot, const std::string& s)
    {
        {
            std::lock_guard<std::mutex> lk(txt_);
            if (slot == s) return;
            slot = s;
        }
        set(j, get(j) > 0.5f ? 0.0f : 1.0f);
        mark(j);
    }
    void sayStatus(const std::string& s) { say(kstatus, status_, s); }

    static std::string pluginFolder()
    {
#if defined(SAMPLEMORPHZ_PROBE)
        return ".";
#else
        return mpc::detail::computePluginFolder();
#endif
    }

    // ----- what is on the corners ------------------------------------------------------------------------------------
    std::string stonePath(int n) const { return pluginDir_ + "/Content/Samples/" + kStoneNames[n] + ".wav"; }

    void sourcesTick(bool now)
    {
        Want w[4];
        for (int s = 0; s < 4; ++s)
        {
            w[s].source = pick(get(kModel(s)), kSourceCount);
            if (w[s].source < kModels) { w[s].source = 0; continue; }                 // any formula: nothing to load
            if (w[s].source == kYours) { w[s].serial = userSerial_[s]; w[s].cutLen = get(kcutlen); }
        }
        const int64_t t = nowMs();
        bool same = true, urgent = now;
        for (int s = 0; s < 4; ++s)
        {
            if (!(w[s] == seen_[s])) { seen_[s] = w[s]; seenAt_ = t; }
            same = same && w[s] == have_[s];
            urgent = urgent || (w[s].source == kYours && w[s].serial != have_[s].serial);
        }
        if (same || (!urgent && t - seenAt_ < 220)) return;          // a turning knob settles first
        // one corner at a time, each handed over as soon as it is ready
        for (int s = 0; s < 4 && !stop_.load(); ++s)
        {
            if (w[s] == have_[s]) continue;
            have_[s] = w[s];
            if (w[s].source == 0) { now_.s[s].reset(); }
            else
            {
                std::shared_ptr<const Sample> got = fetch(s, w[s]);
                if (!got && w[s].source == kYours && now_.s[s] && !restoring(s)) continue;      // unreadable: what was there stays
                now_.s[s] = got;
            }
            now_.serial[s] = ++serial_;
            delete pending_.exchange(new Load(now_), std::memory_order_acq_rel);      // one the audio thread has not taken yet
        }
        infoTick();
    }
    bool restoring(int s) const { return have_[s].serial != lastGood_[s] && !now_.s[s]; }

    std::shared_ptr<const Sample> fetch(int s, const Want& w)
    {
        std::string path, name;
        const char letter[3] = { (char)('A' + s), 0, 0 };
        float len = kMaxSeconds;
        if (w.source < kYours) { path = stonePath(w.source - kModels); name = kStoneNames[w.source - kModels]; }
        else
        {
            { std::lock_guard<std::mutex> lk(txt_); path = user_[s]; }
            if (path.empty()) { sayStatus(std::string("Corner ") + letter + ": load a WAV here"); return nullptr; }
            name = stem(path);
            std::string found = relocate(path, pluginDir_);
            if (found.empty()) { shelf_.look(pluginDir_); found = shelf_.path(shelf_.find(path)); }     // the plugin was moved
            if (found.empty()) { sayStatus("Missing: " + fitText(name, 24)); return nullptr; }
            path = found;
            len = w.cutLen;
        }
        char key[32];
        std::snprintf(key, sizeof key, "|%.2f", (double)len);
        for (size_t i = 0; i < cache_.size(); ++i)
            if (cache_[i].first == path + key)
            {
                auto hit = cache_[i];
                cache_.erase(cache_.begin() + (long)i);
                cache_.insert(cache_.begin(), hit);
                if (w.source == kYours) { lastGood_[s] = w.serial; sayStatus(std::string(letter) + " is " + fitText(name, 24)); }
                return hit.second;
            }
        const bool mine = w.source == kYours;
        if (mine) sayStatus("Listening to " + fitText(name, 20) + "...");
        Audio a;
        if (!loadWav(path, 0.0f, len, a)) { sayStatus("Cannot read " + fitText(name, 22)); return nullptr; }
        std::shared_ptr<const Sample> got = Analyser::run(a, -1.0f, false, mine ? std::function<bool(Sample&)>() : [&](Sample& x) {
            return morphFile(path.substr(0, path.size() - 4) + ".morph", x, false);
        });
        cache_.insert(cache_.begin(), { path + key, got });
        if (cache_.size() > 6) cache_.pop_back();
        if (mine) { lastGood_[s] = w.serial; sayStatus(std::string(letter) + " is " + fitText(name, 24)); }
        return got;
    }

    void infoTick()
    {
        const int s = pick(get(kloadto), 4);
        std::string line = "Corner ";
        line += (char)('A' + s);
        const int src = pick(get(kModel(s)), kSourceCount);
        if (src < kModels) line += ": a built-in spectrum";
        else if (!now_.s[s]) line += ": empty";
        else
        {
            const Sample& x = *now_.s[s];
            char b[80];
            std::snprintf(b, sizeof b, ": %.1f s, %s", (double)x.seconds, x.pitched ? noteName((int)std::lround(x.root)).c_str() : x.rhythmic ? "a loop" : "no single pitch");
            line += b;
        }
        say(kinfo, info_, line);
    }
    void namesTick()
    {
        for (int s = 0; s < 4; ++s)
        {
            const int src = pick(get(kModel(s)), kSourceCount);
            std::string n;
            if (src == kYours) { std::lock_guard<std::mutex> lk(txt_); n = user_[s].empty() ? "No file yet" : fitText(stem(user_[s]), 16); }
            else n = param(kModel(s)).choices[(size_t)src];
            say(knameA + s, name_[s], n);
        }
        infoTick();
    }

    // The Bank knob: a file of the plugin's Banks folder goes on the corner Load To names. It follows what is there.
    void banksTick()
    {
        const int n = bankKnob_.turned((int)std::lround(get(kbank)), nowMs() < quietUntil_.load(std::memory_order_relaxed));
        if (n == 0 && shelf_.look(pluginDir_)) mark(kbank);                       // back at None: look for new files
        const std::string file = n > 0 ? shelf_.path(n) : std::string();
        if (!file.empty())
        {
            Audio a;
            if (loadWav(file, 0.0f, get(kcutlen), a)) loadUser(file);
            else sayStatus("Cannot read " + fitText(stem(file), 22));
        }
        if (!bankKnob_.idle()) return;
        const int s = pick(get(kloadto), 4);
        std::string there;                                                       // the player's file on that corner
        if (pick(get(kModel(s)), kSourceCount) == kYours) { std::lock_guard<std::mutex> lk(txt_); there = user_[s]; }
        const std::string now = std::to_string(s) + there;
        if (now == bankShown_) return;
        bankShown_ = now;
        const int place = shelf_.find(there);
        put(kbank, (float)place); bankKnob_.set(place);
        mark(kbank);                                                             // the same number may have another name now
    }

    // ----- browser: seven lines around the cursor, any of them can be touched ---------------------------------------------
    void setCursor(int c, bool moveKnob)
    {
        const int n = (int)brList_.size();
        brCursor_ = std::clamp(c, 0, n > 0 ? n - 1 : 0);
        if (!moveKnob) return;
        lastBrowse_ = n <= 1 ? 0 : (int)std::lround((double)brCursor_ * 999.0 / (double)(n - 1));
        put(kbrowse, (float)lastBrowse_);
    }
    void openFolder(const std::string& dir, const std::string& select)
    {
        brDir_ = dir;
        int other = 0;
        brList_ = dir.empty() ? listPlaces(pluginDir_) : listFolder(dir, false, &other);
        if (other > 0) sayStatus(std::to_string(other) + " AIFF/MP3/FLAC here: WAV only");
        int c = 0;
        for (size_t i = 0; i < brList_.size(); ++i) if (brList_[i].path == select) c = (int)i;
        setCursor(c, true);
        browserText();
    }
    void browserText()
    {
        const int n = (int)brList_.size();
        for (int k = 0; k < kLines; ++k)
        {
            const int i = brCursor_ + k - kLines / 2;
            std::string s;
            if (i >= 0 && i < n) s = brList_[(size_t)i].dir ? "[" + fitText(brList_[(size_t)i].name, 32) + "]" : fitText(brList_[(size_t)i].name, 34);
            if (n == 0 && k == kLines / 2) s = brDir_.empty() ? "(no drives found)" : "(no folders or WAV files)";
            say(kbrl1 + k, brLines_[k], s);
        }
        { std::lock_guard<std::mutex> lk(txt_); brPos_ = std::to_string(n > 0 ? brCursor_ + 1 : 0) + " / " + std::to_string(n); }
        mark(kbrowse);
        say(kbrpath, brPath_, brDir_.empty() ? std::string("Drives & places") : fitText(brDir_, 40));
    }
    void loadto(int s) { put(kloadto, (float)s); }
    void loadUser(const std::string& path)
    {
        const int s = pick(get(kloadto), 4);
        for (int i = 0; i < kStones; ++i) if (path == stonePath(i)) { put(kModel(s), (float)(kModels + i)); return; }
        { std::lock_guard<std::mutex> lk(txt_); user_[s] = path; }
        ++userSerial_[s];
        put(kStart(s), 0.0f); put(kStart(s) + 3, 0.0f);           // the new one from its beginning, its root by itself
        put(kModel(s), (float)kYours);
    }
    void browserOpen()
    {
        if (brCursor_ < 0 || brCursor_ >= (int)brList_.size()) return;
        const BrowseEntry e = brList_[(size_t)brCursor_];
        if (e.dir) openFolder(e.path, ""); else loadUser(e.path);
    }
    void browserBack()
    {
        if (brDir_.empty()) return;
        const std::string from = brDir_;
        for (const BrowseEntry& pl : listPlaces(pluginDir_)) if (pl.path == from) { openFolder("", from); return; }
        const size_t k = from.find_last_of('/');
        openFolder(k == std::string::npos || k == 0 ? std::string() : from.substr(0, k), from);
    }
    bool pressed(int j) { return keyPressed(j, get(j)); }
    void browserTick()
    {
        for (int s = 0; s < 4; ++s) if (pressed(ktoA + s)) loadto(s);
        if (pressed(kbrup)) { setCursor(brCursor_ - 1, true); browserText(); }
        if (pressed(kbrdown)) { setCursor(brCursor_ + 1, true); browserText(); }
        if (pressed(kbrback)) browserBack();
        if (pressed(kbropen)) browserOpen();
        for (int k = 0; k < kLines; ++k)
            if (pressed(kbrpk1 + k))
            {
                const int i = brCursor_ + k - kLines / 2;
                if (i < 0 || i >= (int)brList_.size()) continue;
                if (i != brCursor_) { setCursor(i, true); browserText(); }
                browserOpen();
            }
        const int v = (int)std::lround(get(kbrowse));               // the Browse knob: its whole travel is the list
        if (v != lastBrowse_)
        {
            lastBrowse_ = v;
            const int n = (int)brList_.size();
            const int c = n <= 1 ? 0 : std::clamp((int)std::lround((double)v * (double)(n - 1) / 999.0), 0, n - 1);
            if (c != brCursor_) { brCursor_ = c; browserText(); }
        }
    }

    // ----------------------------------------------------------------------------------------------------------------
    Library lib_;
    Shared shared_;
    Ctl ctl_;
    Fx fx_;
    Voice voice_[MAXV];
    Controls ctrl_[16] = {};
    std::unique_ptr<MotionDesk> desk_;
    std::string pluginDir_;
    // hand-over: worker -> pending_ -> audio (incoming_, then playing_) -> retired_ -> the worker frees it
    std::atomic<Load*> pending_{ nullptr }, retired_{ nullptr };
    Load* incoming_ = nullptr;
    Load* playing_ = nullptr;
    std::atomic<bool> clear_{ true }, picking_{ false }, restored_{ false }, stop_{ false }, picked_{ false }, loaded_{ false }, fresh_{ false };
    std::atomic<int64_t> quietUntil_{ 0 };
    std::atomic<bool> dirty_[Count] = {};
    std::atomic<int> dirtyCount_{ 0 };
    // audio thread
    float sr_ = 44100, lastPitch_ = -1, volume_ = 0, bpm_ = 120;
    unsigned sequence_ = 0;
    int stack_[16] = {}, stackCh_[16] = {}, stackN_ = 0;       // held notes, for Mono and Legato
    int formula_[4] = { -1, -1, -1, -1 }, duckLeft_ = 0, hold_ = 0, reportNext_ = 0;
    bool programTold_ = false, waited_ = false, progTick_ = false;
    static constexpr int kLive = 2 + kBars;
    int shown_[kLive], liveClock_ = 0, liveNext_ = 0, takeFull_ = -1;
    uint32_t textKey_ = 0xFFFFFFFFu;
    float barLevel_[kBars] = {};
    int dotStride_ = 0, dotDone_ = 0, dotWait_ = 0, dotAgain_ = 0;
    float dotSig_[6] = { -1 }, dotNow_[6] = { -1 };
    float keyLast_[Count] = {};        // rec .. wipe belong to the audio thread, the others to the worker
    float kept_[Count] = {};
    // worker
    std::thread worker_;
    std::mutex wakeMutex_, txt_;
    std::condition_variable wake_;
    Load now_;
    Want seen_[4], have_[4];
    int64_t seenAt_ = 0;
    uint32_t serial_ = 0, userSerial_[4] = { 0, 0, 0, 0 }, lastGood_[4] = { 0, 0, 0, 0 };
    std::vector<std::pair<std::string, std::shared_ptr<const Sample>>> cache_;
    gcbanks::Shelf shelf_{ gcbanks::wav }; gcbanks::Knob bankKnob_; std::string bankShown_;
    std::vector<BrowseEntry> brList_;
    std::string brDir_;
    int brCursor_ = 0, lastBrowse_ = 0;
    // texts, under txt_
    std::string user_[4], name_[4], status_, info_, brPath_, brPos_, brLines_[kLines];
};

#if !defined(SAMPLEMORPHZ_PROBE)
// The entry: GC_PLUGIN_ENTRY's, plus the worker (started once the object is completely built, stopped on effClose before
// it is deleted) and the program pick.
namespace {
VstIntPtr sampleMorphzDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    SampleMorphz* p = e != nullptr && e->object != nullptr ? static_cast<SampleMorphz*>(static_cast<mpc::Plugin*>(e->object)) : nullptr;
    if (p != nullptr && opcode == effClose) p->stopWorker();
    const bool program = p != nullptr && opcode == effSetProgram;
    if (program) p->beforePick();
    const VstIntPtr r = gc::PresetReporting<SampleMorphz>::dispatcher(e, opcode, index, value, ptr, opt);
    if (program) p->afterPick();
    return r;
}
}  // namespace

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    AEffect* e = gc::PresetReporting<SampleMorphz>::create(host);
    if (e == nullptr) return nullptr;
    e->dispatcher = &sampleMorphzDispatcher;
    if (e->object != nullptr) static_cast<SampleMorphz*>(static_cast<mpc::Plugin*>(e->object))->startWorker();
    return e;
}
#if defined(__APPLE__)
extern "C" MPC_EXPORT AEffect* main_macho(audioMasterCallback host) { return VSTPluginMain(host); }
#endif
#endif
