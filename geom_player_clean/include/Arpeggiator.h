#pragma once
#include "Dsp.h"
#include "GeomState.h"
#include <vector>
#include <random>
#include <cmath>
#include <algorithm>

// ─────────────────────────────────────────────────────────────
// Arpeggiator
//
// Canvas is divided into 4 quadrants:
//   top-left     → high notes,  dry (low FX wet)
//   top-right    → high notes,  wet (high FX wet)
//   bottom-left  → low notes,   dry
//   bottom-right → low notes,   wet (most effected)
//
// A note is picked from the selected scale at each BPM tick.
// The note's octave register is biased by the centroid Y
// (top=high, bottom=low). FX wet is biased by centroid X
// (left=dry, right=wet).
//
// Each oscillator is triggered with the ADSR envelope per note.
// ─────────────────────────────────────────────────────────────

struct ArpNote {
    double freq    = 220.0;
    double fxWet   = 0.5;
    double filterFreq = 400.0;
    int    scaleIdx   = 0;
    int    octave     = 0;
};

class Arpeggiator {
public:
    // Scale intervals (semitones) for each mode
    static const std::map<ScaleMode,std::vector<int>>& scales() {
        return SCALES;
    }

    Arpeggiator() { rng_.seed(std::random_device{}()); }

    void setBpm(double bpm)         { bpm_=std::max(1.0,bpm); updatePeriod(); }
    void setSampleRate(double sr)   { sr_=sr; updatePeriod(); }
    void setScaleMode(ScaleMode m)  { scaleMode_=m; noteIdx_=0; }
    void setBaseFreq(double f)      { baseFreq_=f; }
    void setEnabled(bool b)         { enabled_=b; }
    bool isEnabled()   const        { return enabled_; }
    double bpm()       const        { return bpm_; }

    // Advance one sample. Returns true on note trigger with `note` filled.
    bool tick(double centroidX, double centroidY,
              double canvasW,   double canvasH,
              ArpNote& note) {
        if (!enabled_) return false;

        counter_++;
        if (counter_ < period_) return false;
        counter_ = 0;

        // Pick note from scale
        auto& scale = getScale();
        if (scale.empty()) return false;

        // Direction: up, down, or random
        int semitone = scale[noteIdx_ % (int)scale.size()];
        noteIdx_ = (noteIdx_+1) % (int)scale.size();

        // Octave: top of canvas → octave 2, bottom → octave 0
        double yNorm = std::clamp(1.0 - centroidY/std::max(canvasH,1.0), 0.0, 1.0);
        int octave = (int)(yNorm * 2.5);  // 0,1,2

        note.freq = baseFreq_ * std::pow(2.0, (semitone + octave*12) / 12.0);
        note.octave = octave;
        note.scaleIdx = noteIdx_;

        // FX wet: right side of canvas → more wet
        double xNorm = std::clamp(centroidX/std::max(canvasW,1.0), 0.0, 1.0);
        note.fxWet = xNorm;

        // Filter freq: correlates with pitch (high note = brighter filter)
        note.filterFreq = note.freq * (2.0 + xNorm * 4.0);

        return true;
    }

    double fractionalBeat() const {
        return (double)counter_ / (double)std::max(period_,1L);
    }

private:
    const std::vector<int>& getScale() const {
        ScaleMode sm = scaleMode_;
        if (sm == ScaleMode::Random) {
            static const std::vector<ScaleMode> all={
                ScaleMode::PentatonicMajor,ScaleMode::PentatonicMinor,
                ScaleMode::Major,ScaleMode::Minor,ScaleMode::Dorian,
                ScaleMode::Phrygian,ScaleMode::Lydian,ScaleMode::Mixolydian,
                ScaleMode::HarmonicMinor,ScaleMode::MelodicMinor,
                ScaleMode::WholeTone,ScaleMode::Chromatic
            };
            sm = all[std::uniform_int_distribution<int>(0,(int)all.size()-1)(rng_)];
        }
        auto it = SCALES.find(sm);
        if (it!=SCALES.end()) return it->second;
        return SCALES.at(ScaleMode::PentatonicMajor);
    }

    void updatePeriod() {
        // samples per beat
        period_ = (long)std::max(1.0, sr_*60.0/bpm_);
    }

    double sr_      = 44100;
    double bpm_     = 120.0;
    double baseFreq_= 110.0;
    bool   enabled_ = false;
    ScaleMode scaleMode_ = ScaleMode::PentatonicMajor;
    long   counter_ = 0, period_ = 22050;
    int    noteIdx_ = 0;
    mutable std::mt19937 rng_;
};
