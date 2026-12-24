// sm_motion.h - the player's own path: recording the puck, playing it back. Audio thread only; no allocation, no locks.
//
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 GreasyCratez
//
// A take is the puck's position 32 times a beat, for up to 64 beats, so it is musical time that is recorded: play it
// at another tempo and it follows. There are eight takes. The recorder looks at Morph X / Morph Y once a block, so it
// does not care who moves them: a finger on the pad, the Q-Links, automation or a controller.
//
// Playing a take: position = puck + Size x Turn(point - centre of the take). So the take can be moved with the puck,
// scaled and turned; with the puck on the take's centre, Size 100 and Turn 0 it is exactly what was drawn. Direction,
// Step, Smooth, Human, Fan and Vel Size work the same way on the ten fixed paths.
//
// Time. One counter of cycles runs for everybody (Path Start = Free); while the MPC plays it is tied to the song
// position, so a take that began on bar 5 always comes round on the same beats: it jumps there when the transport
// starts or jumps, and is steered there gently (never a jump) after Speed or the length was changed in full flight.
#pragma once
#include "sm_params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace sm {

constexpr int kPerBeat = 32, kMaxBeats = 64, kMaxPoints = kPerBeat * kMaxBeats;
constexpr double kCycleWrap = 1024.0;               // the counter starts over here (an even number: Ping Pong)

inline float fastSin(float phase01) { // sin(2 pi phase), parabolic, within about 0.1 %
    float u = 2.0f * (phase01 - std::floor(phase01)) - 1.0f;
    float y = 4.0f * u * (1.0f - std::fabs(u));
    return -(0.225f * (y * std::fabs(y) - y) + y);
}

inline uint32_t packPoint(float x, float y)
{
    auto q = [](float v) { return (uint32_t)(std::min(1.0f, std::max(0.0f, v)) * 65535.0f + 0.5f); };
    return (q(x) << 16) | q(y);
}
inline void unpackPoint(uint32_t p, float& x, float& y) { x = (float)(p >> 16) * (1.0f / 65535.0f); y = (float)(p & 0xFFFFu) * (1.0f / 65535.0f); }

// Everything is atomic because the host's thread saves and loads projects while the audio thread plays and records.
struct Take
{
    std::atomic<uint32_t> pt[kMaxPoints];
    std::atomic<int> n{ 0 };                        // points; 0 = empty. n / 32 beats long
    std::atomic<uint32_t> centre{ 0x80008000u };
    std::atomic<float> origin{ 0.0f };              // the song beat (within 1024 of them) it began on
    Take() { for (auto& p : pt) p.store(0x80008000u, std::memory_order_relaxed); }
    int points() const { return n.load(std::memory_order_acquire); }
    float beats() const { return (float)points() / (float)kPerBeat; }
    void get(int i, float& x, float& y) const { unpackPoint(pt[i].load(std::memory_order_relaxed), x, y); }
    void set(int i, float x, float y) { pt[i].store(packPoint(x, y), std::memory_order_relaxed); }
    void middle(float& x, float& y) const { unpackPoint(centre.load(std::memory_order_relaxed), x, y); }
    void findMiddle()                               // of the box it fills, so Size grows it evenly
    {
        float x0 = 1, x1 = 0, y0 = 1, y1 = 0, x, y;
        const int c = points();
        for (int i = 0; i < c; ++i) { get(i, x, y); x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
        if (c) centre.store(packPoint(0.5f * (x0 + x1), 0.5f * (y0 + y1)), std::memory_order_relaxed);
    }
    void copy(const Take& o)
    {
        const int c = o.points();
        n.store(0, std::memory_order_release);
        for (int i = 0; i < c; ++i) pt[i].store(o.pt[i].load(std::memory_order_relaxed), std::memory_order_relaxed);
        centre.store(o.centre.load(std::memory_order_relaxed), std::memory_order_relaxed);
        origin.store(o.origin.load(std::memory_order_relaxed), std::memory_order_relaxed);
        n.store(c, std::memory_order_release);
    }
    void trade(Take& o)
    {
        const int a = points(), b = o.points(), c = std::max(a, b);
        n.store(0, std::memory_order_release); o.n.store(0, std::memory_order_release);
        for (int i = 0; i < c; ++i) { const uint32_t t = pt[i].load(std::memory_order_relaxed); pt[i].store(o.pt[i].load(std::memory_order_relaxed), std::memory_order_relaxed); o.pt[i].store(t, std::memory_order_relaxed); }
        const uint32_t m = centre.load(std::memory_order_relaxed); centre.store(o.centre.load(std::memory_order_relaxed), std::memory_order_relaxed); o.centre.store(m, std::memory_order_relaxed);
        const float g = origin.load(std::memory_order_relaxed); origin.store(o.origin.load(std::memory_order_relaxed), std::memory_order_relaxed); o.origin.store(g, std::memory_order_relaxed);
        o.n.store(a, std::memory_order_release); n.store(b, std::memory_order_release);
    }
    // position at `at` points, smoothed over seven neighbours `gap` points apart; loops, or stands still at the ends
    void read(double at, float gap, bool loops, float& x, float& y) const
    {
        const int c = points();
        if (c <= 0) { middle(x, y); return; }
        static constexpr float w[4] = { 0.25f, 0.21338835f, 0.125f, 0.03661165f };      // a Hann bell, sums to 1
        x = y = 0;
        const int reach = gap > 0.05f ? 3 : 0;
        for (int k = -reach; k <= reach; ++k)
        {
            double p = at + (double)(k * gap);
            if (loops) { p -= std::floor(p / c) * c; if (!(p >= 0 && p < c)) p = 0; }
            else p = std::min((double)(c - 1), std::max(0.0, p));
            const int i = std::min(c - 1, (int)p), j = i + 1 < c ? i + 1 : loops ? 0 : i;
            const float f = (float)(p - i);
            float ax, ay, bx, by;
            get(i, ax, ay); get(j, bx, by);
            // a jump from the end back to the beginning is a step, unless Smooth rounds it
            if (j < i && reach == 0) { bx = ax; by = ay; }
            const float g = reach ? w[k < 0 ? -k : k] : 1.0f;
            x += g * (ax + f * (bx - ax)); y += g * (ay + f * (by - ay));
        }
    }
};

inline void pathPoint(int path, float ph, float& px, float& py)
{
    const float s = fastSin(ph), c = fastSin(ph + 0.25f);
    auto lim = [](float v) { return std::min(1.0f, std::max(-1.0f, v)); };
    switch (path)
    {
        case 1: px = c; py = s; break;                                             // Circle
        case 2: px = s; py = fastSin(2 * ph); break;                               // Eight
        case 3: px = lim(1.7f * c); py = lim(1.7f * s); break;                     // Corners (a rounded square)
        case 4: px = s; py = s; break;                                             // Diagonal
        case 5: px = s; py = 0; break;                                             // Sweep X
        case 6: px = 0; py = s; break;                                             // Sweep Y
        case 7: { const float r = std::fabs(fastSin(0.5f * ph)); px = r * fastSin(3 * ph + 0.25f); py = r * fastSin(3 * ph); break; }
        case 8: px = 0.6f * fastSin(ph) + 0.4f * fastSin(2.618f * ph + 0.16f);     // Drift: never quite repeats
                py = 0.6f * fastSin(1.414f * ph + 0.32f) + 0.4f * fastSin(0.618f * ph + 0.08f); break;
        case 9: { uint32_t k = (uint32_t)((int)std::floor(ph * 4.0f)) * 2654435761u; k ^= k >> 15; k *= 2246822519u; k ^= k >> 13;
                  px = k & 1 ? 1.0f : -1.0f; py = k & 2 ? 1.0f : -1.0f; break; }   // Steps: a corner per quarter cycle
        default: px = py = 0;
    }
}
inline bool endless(int path) { return path == 8 || path == 9; }      // cycles that are not all alike

// what the voices need to know, worked out once a block
struct Route
{
    int path = 0, dir = 0;
    const Take* take = nullptr;                     // when path == kMine
    double steps = 0;                               // per cycle; 0 = smooth
    float gap = 0;                                  // Smooth, in points
    bool once = false;
    double end() const { return dir == 2 ? 2.0 : 1.0; }
    // offset from the puck, in half squares: +-1 is the whole square at Size 100
    void at(double cyc, float& qx, float& qy) const
    {
        if (once) cyc = std::min(cyc, end() - 1e-6);
        double ph = cyc;
        if (dir == 1) ph = -cyc;
        else if (dir == 2) { const double h = cyc - 2.0 * std::floor(cyc * 0.5); ph = h < 1.0 ? h : 2.0 - h; ph = std::min(ph, 1.0 - 1e-9); }
        if (steps > 0.01) ph = std::floor(ph * steps + 1e-4) / steps;
        if (path != kMine) { pathPoint(path, (float)ph, qx, qy); return; }
        qx = qy = 0;
        if (!take || take->points() <= 0) return;
        const int n = take->points();
        ph -= std::floor(ph);
        float x, y, mx, my;
        take->read(ph * n, steps > 0.01 ? 0.0f : gap, !once && dir != 2, x, y);
        take->middle(mx, my);
        qx = 2.0f * (x - mx); qy = 2.0f * (y - my);
    }
};

enum MotionSay { kSayPlain, kSayEmpty, kSayNoUndo, kSayCleared, kSayUndone, kSaySaved };
enum MotionState { kStill, kArmed, kRecording, kOverdub, kPlaying };

class MotionDesk
{
public:
    struct In
    {
        float x = 0.5f, y = 0.5f, size = 0, turn = 0;       // Morph X / Y, Path Size, Path Turn (0..1)
        int path = 0, take = 0, len = 0, begin = 0, mode = 0, snap = 0, dir = 0, step = 0, sync = 0;
        float smooth = 0, speed = 1, rate = 0.2f;
        bool once = false, free = true;
        bool rec = false, play = false, undo = false, wipe = false, note = false, program = false;
        double bpm = 120, ppq = 0, bar = 4;
        bool playing = false;                               // and the song position is known
        int frames = 0;
        float sr = 44100;
    };
    // what the engine plays this block
    float x = 0.5f, y = 0.5f, size = 0, turn = 0;
    bool forceFree = false;                                 // Overdub: every voice follows the one counter
    double cycle = 0, perTick = 0;                          // the shared counter, and cycles per second / sr per sample
    float cycleBeats = 4;
    Route route;
    // what the display says (read by the host's thread too)
    std::atomic<int> state{ kStill }, say{ kSayPlain }, sixteenth{ 0 }, takeShown{ 0 }, target{ 0 };

    Take take[kTakes], undo;

    void reset() { state.store(kStill); settle_ = 0; cycle = 0; lastPlaying_ = false; key_ = -1; touch_ = 0; }
    void loaded() { cancel_.store(true, std::memory_order_release); }       // a project came in: drop what was going on

    template <class Host> void run(const In& i, Host& host)
    {
        if (cancel_.exchange(false, std::memory_order_acq_rel)) { state.store(kStill); settle_ = 0; key_ = -1; undoTake_ = -1; }
        const double beatsNow = i.frames * i.bpm / (60.0 * i.sr);
        int st = state.load(std::memory_order_relaxed);
        const int t = std::min((int)kTakes - 1, std::max(0, i.take));
        if (sayLeft_ > 0 && (sayLeft_ -= i.frames) <= 0) say.store(kSayPlain, std::memory_order_relaxed);
        if ((i.rec || i.play || i.undo || i.wipe) && sayLeft_ > 0) { say.store(kSayPlain, std::memory_order_relaxed); sayLeft_ = 0; }
        int path = i.path;

        // ----- the four keys -----
        if (i.rec)
        {
            if (st == kArmed) st = kStill;
            else if (st == kRecording) finishAt(i);
            else if (st == kOverdub) { st = kStill; host.put(kmx, 100.0f * homeX_); host.put(kmy, 100.0f * homeY_); pin(homeX_, homeY_, i); }
            else if (i.mode == 1 && take[t].points() > 0)
            {
                keep(t);
                st = kOverdub; recTake_ = t; touch_ = 0; lastAt_ = -1;
                if (path != kMine) { host.put(kpath, kMine); path = kMine; take[t].middle(homeX_, homeY_); snapNow_ = true; }
                else { homeX_ = i.x; homeY_ = i.y; }
                homeSize_ = std::max(0.05f, i.size); homeTurn_ = i.turn;
            }
            else { st = kArmed; recTake_ = t; heldX_ = i.x; heldY_ = i.y; settle_ = 0; }
        }
        if (i.play && st != kRecording)
        {
            st = kStill; settle_ = 0;
            if (path == kMine) { host.put(kpath, 0.0f); path = 0; }
            else if (take[t].points() > 0) { host.put(kpath, kMine); path = kMine; centre(t, host, i); snapNow_ = true; }
            else tell(kSayEmpty, i);
        }
        if (i.wipe)
        {
            if (st == kArmed || st == kRecording || st == kOverdub) st = kStill;
            if (take[t].points() > 0) { keep(t); take[t].n.store(0, std::memory_order_release); tell(kSayCleared, i); }
            else tell(kSayEmpty, i);
        }
        if (i.undo && st != kRecording && st != kArmed)
        {
            st = kStill;
            if (undoTake_ < 0) tell(kSayNoUndo, i);
            else
            {
                take[undoTake_].trade(undo);
                if (undoTake_ != t) host.put(ktake, (float)(undoTake_ + 1));
                tell(kSayUndone, i);
                if (path == kMine && take[undoTake_].points() > 0) centre(undoTake_, host, i);
                snapNow_ = true;
            }
        }
        // another take picked while they play: put the puck in the middle of that one
        if (t != lastTake_ && lastTake_ >= 0 && !i.program && !i.undo && path == kMine && st != kRecording && take[t].points() > 0) centre(t, host, i);
        lastTake_ = t;

        // ----- begin -----
        if (st == kArmed)
        {
            const bool moved = std::fabs(i.x - heldX_) > 0.002f || std::fabs(i.y - heldY_) > 0.002f;
            bool go = i.begin == 0 ? moved : i.begin == 1 ? i.note : moved && !i.playing;
            double late = 0;
            if (i.begin == 2 && i.playing)
            {
                const double b = std::max(1.0, i.bar), into = i.ppq - b * std::floor(i.ppq / b);
                if (into < beatsNow * 1.5 || (lastPlaying_ && std::floor(i.ppq / b) != std::floor(lastPpq_ / b))) { go = true; late = into; }
            }
            if (go)
            {
                st = kRecording;
                recBeats_ = late; written_ = 0; undoSaved_ = false;
                static constexpr float lens[8] = { 0, 1, 2, -1, -2, -4, -8, -16 };       // below 0: bars
                const double want = lens[std::min(7, std::max(0, i.len))];
                goal_ = want == 0 ? (double)kMaxBeats : std::min((double)kMaxBeats, want < 0 ? -want * i.bar : want);
                fixed_ = want != 0;
                started_ = i.playing;
                from_ = i.ppq - late;
                lastX_ = i.begin == 0 ? heldX_ : i.x; lastY_ = i.begin == 0 ? heldY_ : i.y;
                put(0, lastX_, lastY_);
            }
        }

        // ----- write -----
        if (st == kRecording)
        {
            const double before = recBeats_;
            recBeats_ = started_ && i.playing && i.ppq >= from_ && i.ppq - from_ < before + 1.0 ? i.ppq - from_ + beatsNow : before + beatsNow;
            const double span = std::max(1e-9, recBeats_ - before);
            while (written_ < kMaxPoints && (double)written_ / kPerBeat <= recBeats_)
            {
                const float f = (float)std::min(1.0, std::max(0.0, ((double)written_ / kPerBeat - before) / span));
                put(written_, lastX_ + f * (i.x - lastX_), lastY_ + f * (i.y - lastY_));
            }
            lastX_ = i.x; lastY_ = i.y;
            if (recBeats_ >= goal_ - 1e-6)
            {
                Take& k = take[recTake_];
                k.n.store(std::min((int)kMaxPoints, std::max(4, (int)std::lround(goal_ * kPerBeat))), std::memory_order_release);
                k.findMiddle();
                const double o = started_ ? from_ : 0.0;
                k.origin.store((float)(o - kCycleWrap * std::floor(o / kCycleWrap)), std::memory_order_relaxed);
                st = kStill;
                host.put(kpath, kMine); path = kMine;
                if (i.take != recTake_) host.put(ktake, (float)(recTake_ + 1));
                host.put(kpsync, 0.0f); host.put(kspeed, 1.0f);
                tell(kSaySaved, i);
                float mx, my;
                k.middle(mx, my);
                pin(mx, my, i);
                size_ = 1.0f; turn_ = 0.0f;
                host.put(kpsize, 100.0f); host.put(kprotate, 0.0f);
                fresh_ = true;
                cycle = (recBeats_ - goal_) / goal_;
                key_ = -1;                                  // steer from here, do not jump
            }
        }

        // ----- where the puck is: the player's hand, unless something finished a moment ago and the hand is still on it -----
        x = i.x; y = i.y; size = i.size; turn = i.turn; forceFree = false;
        if (settle_ > 0)
        {
            if (std::fabs(i.x - seenX_) > 0.0015f || std::fabs(i.y - seenY_) > 0.0015f) { seenX_ = i.x; seenY_ = i.y; settle_ = (int)(0.35f * i.sr); }
            else if ((settle_ -= i.frames) <= 0) { settle_ = 0; host.put(kmx, 100.0f * pinX_); host.put(kmy, 100.0f * pinY_); }
            x = pinX_; y = pinY_;
            if (fresh_) { size = size_; turn = turn_; if (settle_ == 0) fresh_ = false; }
        }
        if (st == kRecording || st == kArmed) { size = st == kRecording ? 0.0f : size; }

        // ----- the counter -----
        const bool mine = path == kMine && take[t].points() > 0;
        static constexpr double syncBars[9] = { 0, 8, 4, 2, 1, 0.5, 0.25, 0.125, 0.0625 };
        const int sy = std::min(8, std::max(0, i.sync));
        double beats = sy ? syncBars[sy] * 4.0 : mine ? (double)take[t].beats() : i.bpm / (60.0 * std::max(0.001f, i.rate));
        const bool ties = sy > 0 || mine;
        const float sp = settle_ > 0 && fresh_ ? 1.0f : i.speed;
        beats = std::max(0.02, beats / std::max(0.01f, sp));
        cycleBeats = (float)beats;
        const double now = beatsNow / beats;
        perTick = i.bpm / (60.0 * i.sr * beats);
        cycle += now;
        const int key = path * 4096 + (mine ? t * 128 : 0) + sy * 4 + i.dir;
        const bool jumped = i.playing && (!lastPlaying_ || std::fabs(i.ppq - lastPpq_ - lastBeats_) > 0.05);
        if (i.playing && ties)
        {
            double ppq = i.ppq;
            if (mine) ppq -= take[t].origin.load(std::memory_order_relaxed);
            const double aim = ppq / beats + now;
            const double round = endless(path) ? kCycleWrap : i.dir == 2 ? 2.0 : 1.0;
            double err = aim - cycle;
            err -= round * std::floor(err / round + 0.5);
            if (jumped || snapNow_ || (key != key_ && key_ >= 0)) cycle += err;
            else if (!endless(path)) cycle += std::min(0.08 * now, std::max(-0.08 * now, err));
        }
        else if (snapNow_) cycle = 0;
        snapNow_ = false;
        key_ = key;
        cycle -= kCycleWrap * std::floor(cycle / kCycleWrap);
        lastPlaying_ = i.playing; lastPpq_ = i.ppq; lastBeats_ = beatsNow;

        route.path = st == kRecording ? 0 : path;
        route.dir = std::min(2, std::max(0, i.dir));
        route.take = &take[t];
        static constexpr double stepBeats[7] = { 0, 1, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };
        const double sb = stepBeats[std::min(6, std::max(0, i.step))];
        route.steps = sb > 0 ? beats / sb : 0.0;
        route.gap = i.smooth * i.smooth * std::min(12.0f, 0.12f * (float)take[t].points()) + (i.smooth > 0.005f ? 0.4f : 0.0f);
        route.once = i.once;

        // ----- Overdub: while the hand moves, the take under the playhead becomes the hand's -----
        if (st == kOverdub)
        {
            Take& k = take[recTake_];
            if (recTake_ != t || path != kMine || k.points() <= 0) st = kStill;
            else
            {
                forceFree = true; route.once = false;
                if (touch_ <= 0 && lastAt_ < 0) { handX_ = i.x; handY_ = i.y; }
                if (std::fabs(i.x - handX_) > 0.0015f || std::fabs(i.y - handY_) > 0.0015f) { touch_ = (int)(0.25f * i.sr); handX_ = i.x; handY_ = i.y; }
                else touch_ = std::max(0, touch_ - i.frames);
                double ph = cycle;
                if (route.dir == 1) ph = -ph;
                else if (route.dir == 2) { const double h = ph - 2 * std::floor(ph * 0.5); ph = std::min(1 - 1e-9, h < 1 ? h : 2 - h); }
                ph -= std::floor(ph);
                const int n = k.points(), at = std::min(n - 1, (int)(ph * n));
                if (touch_ > 0)
                {
                    x = i.x; y = i.y; size = 0;
                    const float a = homeTurn_ * 6.2831853f, c = std::cos(a), s = std::sin(a);
                    float mx, my;
                    k.middle(mx, my);
                    const float dx = (i.x - homeX_) / homeSize_, dy = (i.y - homeY_) / homeSize_;
                    const float wx = mx + dx * c + dy * s, wy = my - dx * s + dy * c;
                    int gapN = lastAt_ < 0 ? 0 : at - lastAt_;
                    if (gapN > n / 2) gapN -= n;
                    if (gapN < -n / 2) gapN += n;
                    if (std::abs(gapN) > 64) gapN = 0;
                    const int stepN = gapN < 0 ? -1 : 1;
                    for (int q = 0; q != gapN; q += stepN) k.set(((at - q) % n + n) % n, wx, wy);
                    k.set(at, wx, wy);
                }
                else { x = homeX_; y = homeY_; }
                lastAt_ = at;
            }
        }
        if (st == kStill || st == kPlaying) st = path == kMine && take[t].points() > 0 ? kPlaying : kStill;
        state.store(st, std::memory_order_relaxed);
        takeShown.store(st == kRecording || st == kArmed ? recTake_ : t, std::memory_order_relaxed);
        sixteenth.store(st == kRecording ? (int)(recBeats_ * 4.0) : 0, std::memory_order_relaxed);
        target.store(st == kRecording && (fixed_ || goal_ < kMaxBeats) ? (int)std::lround(goal_ * 4.0) : 0, std::memory_order_relaxed);
        barBeats.store((float)i.bar, std::memory_order_relaxed);
    }
    std::atomic<float> barBeats{ 4.0f };

    // 0..1 through the recording or the cycle, for the progress line
    float place() const
    {
        const int st = state.load(std::memory_order_relaxed);
        if (st == kArmed) return 0.0f;
        if (st == kRecording) { const double g = fixed_ || goal_ < kMaxBeats ? goal_ : std::max(4.0, 4.0 * std::ceil((recBeats_ + 1e-3) / 4.0)); return (float)std::min(1.0, recBeats_ / g); }
        if (route.path <= 0) return 0.0f;
        double c = cycle;
        if (route.dir == 1) c = -c;
        if (route.dir == 2) { const double h = c - 2 * std::floor(c * 0.5); return (float)(h < 1 ? h : 2 - h); }
        return (float)(c - std::floor(c));
    }
    double recordedBeats() const { return recBeats_; }
    int recordedPoints() const { return written_; }
    const Take& recordingTake() const { return take[recTake_]; }

private:
    void tell(int what, const In& i) { say.store(what, std::memory_order_relaxed); sayLeft_ = (int)(1.8f * i.sr); }
    void keep(int t) { undo.copy(take[t]); undoTake_ = t; }
    void put(int i, float px, float py)
    {
        if (!undoSaved_) { keep(recTake_); undoSaved_ = true; take[recTake_].n.store(0, std::memory_order_release); }
        if (i < kMaxPoints) take[recTake_].set(i, px, py);
        written_ = i + 1;
    }
    void pin(float px, float py, const In& i) { pinX_ = px; pinY_ = py; seenX_ = i.x; seenY_ = i.y; settle_ = std::max(1, (int)(0.35f * i.sr)); fresh_ = false; }
    template <class Host> void centre(int t, Host& host, const In& i)
    {
        float mx, my;
        take[t].middle(mx, my);
        host.put(kmx, 100.0f * mx); host.put(kmy, 100.0f * my);
        pin(mx, my, i);
        seenX_ = mx; seenY_ = my;
    }
    // REC again: the end is the nearest beat or bar; when that is still to come, it goes on until then
    void finishAt(const In& i)
    {
        const double unit = i.snap == 0 ? 1.0 / kPerBeat : i.snap == 1 ? 1.0 : std::max(1.0, i.bar);
        const double least = i.snap == 0 ? 0.25 : unit;
        goal_ = std::min((double)kMaxBeats, std::max(least, unit * std::floor(recBeats_ / unit + 0.5)));
    }

    std::atomic<bool> cancel_{ false };
    int recTake_ = 0, undoTake_ = -1, lastTake_ = -1, written_ = 0, settle_ = 0, touch_ = 0, lastAt_ = -1, key_ = -1, sayLeft_ = 0;
    double recBeats_ = 0, goal_ = 0, from_ = 0, lastPpq_ = 0, lastBeats_ = 0;
    bool fixed_ = false, started_ = false, undoSaved_ = false, lastPlaying_ = false, snapNow_ = false, fresh_ = false;
    float heldX_ = 0, heldY_ = 0, lastX_ = 0, lastY_ = 0, pinX_ = 0, pinY_ = 0, seenX_ = 0, seenY_ = 0, size_ = 1, turn_ = 0;
    float homeX_ = 0.5f, homeY_ = 0.5f, homeSize_ = 1, homeTurn_ = 0, handX_ = 0, handY_ = 0;
};

}  // namespace sm
