#pragma once

#include <atomic>
#include <cmath>

// One beat clock for everything that keeps time: the metronome, the sequencer, the
// piano roll, and the Sampler's arp. They all run at the Tempo device's tempo; this
// keeps them on the same beat too. The audio side moves it on after each block. A part
// that starts while another is running joins on the next step, where that step falls in
// the bar, instead of starting a clock of its own from step 1. A part that starts with
// nothing else running starts the clock again from its first step.
namespace TempoClock
{
inline double atLeastZero (double value) { return value > 0.0 ? value : 0.0; }

enum Part { metronome = 1, sequencer = 2, roll = 4 };

// Beats since the clock last started, as of the start of the next audio block.
inline std::atomic<double> beats { 0.0 };
inline std::atomic<int> running { 0 };

inline void setRunning (int part, bool on)
{
    if (on)
        running.fetch_or (part);
    else
        running.fetch_and (~part);
}

inline bool othersRunning (int part) { return (running.load() & ~part) != 0; }

inline void restart() { beats.store (0.0); }

// Called by the audio side after each block.
inline void advance (int samples, double rate, double bpm)
{
    if (rate > 1000.0 && bpm > 0.0 && samples > 0)
        beats.store (beats.load() + (double) samples * bpm / 60.0 / rate);
}

// For a part starting now whose steps are stepBeats long: which step it joins on, counted
// from the clock's start, and how many samples until that step.
inline void join (double stepBeats, double rate, double bpm, long long& stepIndex, double& samplesUntil)
{
    const double step = stepBeats > 0.0 ? stepBeats : 0.25;
    const double at = beats.load() / step;
    double next = std::ceil (at - 1.0e-6);

    // A start a hair after a step (as when a count-in hands over) plays that step now
    // rather than skipping to the next one.
    const double since = (at - std::floor (at)) * step * (bpm > 0.0 ? 60.0 / bpm : 0.5);

    if (since < 0.035)
        next = std::floor (at);

    stepIndex = (long long) next;
    samplesUntil = bpm > 0.0 ? atLeastZero ((next - at) * step * 60.0 / bpm * rate) : 0.0;
}

// Where the clock is inside a step stepBeats long, 0 to 1, offset by samples into the block.
inline double phaseIn (double stepBeats, double samplesIntoBlock, double rate, double bpm)
{
    const double now = beats.load() + (rate > 0.0 ? samplesIntoBlock * bpm / 60.0 / rate : 0.0);
    const double step = stepBeats > 0.0 ? stepBeats : 0.25;
    return now / step - std::floor (now / step);
}
} // namespace TempoClock
