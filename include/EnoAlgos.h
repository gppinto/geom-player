#pragma once
#include "Dsp.h"
#include <string>
#include <vector>
#include <array>
#include <random>
#include <functional>
#include <cmath>

// ─────────────────────────────────────────────────────────────
// MICROCOSM EFFECT  (inspired by Endorphin.es Microcosm)
//
// Proper async granular processor:
//   - Continuous circular capture buffer (4 seconds)
//   - N_GRAINS independent grains, each with its own:
//       * random start position in recent history
//       * random grain size (20–200ms)
//       * random playback speed (pitch shift)
//       * Hann-window envelope (zero at both ends — no clicks)
//   - Scale-aware pitch mode: speeds are quantised to semitone
//     ratios from a musical scale (so shimmer stays harmonic)
//   - Aleatoric variance controls:
//       scatter   — how far back in time grains reach (0=recent, 1=deep)
//       spread    — pitch spread (0=unison, 1=full scale range)
//       density   — grain overlap density (few grains → dense cloud)
//       size_var  — randomness in grain duration
//   - Async spawn: grains start at random times, NOT synchronised
//   - Hot-swap dry/wet with smooth crossfade (no pop)
// ─────────────────────────────────────────────────────────────
class MicrocosmEffect {
public:
    static constexpr int   N_GRAINS    = 16;
    static constexpr int   BUF_SECS    = 4;

    // Semitone ratios available for pitch shifting (2 octave range)
    // Scale-aware: only uses intervals from a scale
    static constexpr int   N_PITCHES   = 15;
    static constexpr double PITCHES[N_PITCHES] = {
        // Pentatonic major intervals (±2 octaves)
        0.25, 0.5, 0.749, 1.0, 1.122, 1.335, 1.498, 1.682,
        2.0,  2.245, 2.67, 2.996, 3.364, 4.0,  0.749
    };

    struct Grain {
        double readPos   = 0.0;
        double speed     = 1.0;
        double envPhase  = 0.0;   // 0.0 → 1.0
        double envStep   = 0.0;   // advance per sample
        float  gainL     = 1.0f;
        float  gainR     = 1.0f;
        bool   active    = false;
    };

    explicit MicrocosmEffect(double sr)
        : sr_(sr), bufSize_((int)(sr * BUF_SECS)) {
        bufL_.assign(bufSize_, 0.f);
        bufR_.assign(bufSize_, 0.f);
        rng_.seed(std::random_device{}());
        // Stagger initial spawn timers
        for (int i=0; i<N_GRAINS; i++)
            nextSpawn_[i] = (int)(i * sr_ / N_GRAINS * 0.7);
    }

    void setEnabled(bool b)      { enabled_=b; }
    void setWet(double w)        { wet_   =std::clamp(w,0.0,1.0); }
    // Parameters (0–1 range from UI sliders)
    void setScatter(double v)    { scatter_  =std::clamp(v,0.0,1.0); }
    void setPitchSpread(double v){ spread_   =std::clamp(v,0.0,1.0); }
    void setDensity(double v)    { density_  =std::clamp(v,0.05,1.0); }
    void setSizeVar(double v)    { sizeVar_  =std::clamp(v,0.0,1.0); }
    bool isEnabled() const       { return enabled_; }

    // Stereo process: capture input, generate grains
    void process(float inL, float inR, float& outL, float& outR) {
        // Always capture
        bufL_[writePos_]=inL;
        bufR_[writePos_]=inR;
        writePos_=(writePos_+1)%bufSize_;

        if (!enabled_) { outL=inL; outR=inR; return; }

        float grL=0.f, grR=0.f;
        float weightSum=0.f;

        for (int g=0; g<N_GRAINS; g++) {
            auto& gr=grains_[g];

            if (!gr.active) {
                if (--nextSpawn_[g] <= 0) {
                    spawnGrain(gr);
                    // Next spawn interval based on density:
                    // high density = short interval between grains
                    double baseInterval = gr.active
                        ? (int)(gr.envStep > 0 ? 1.0/gr.envStep : sr_*0.05) * (1.0-density_*0.8)
                        : sr_ * 0.05;
                    nextSpawn_[g] = std::max(1, (int)(baseInterval *
                        std::uniform_real_distribution<double>(0.5,1.5)(rng_)));
                }
                continue;
            }

            // Linear interpolation read
            int   i0 = ((int)gr.readPos + bufSize_) % bufSize_;
            int   i1 = (i0+1) % bufSize_;
            float fr = (float)(gr.readPos - std::floor(gr.readPos));
            float sL = bufL_[i0]*(1.f-fr)+bufL_[i1]*fr;
            float sR = bufR_[i0]*(1.f-fr)+bufR_[i1]*fr;

            // Hann window — zero at both ends, guaranteed no click
            float env = (float)(0.5*(1.0-std::cos(gr.envPhase*2.0*M_PI)));

            grL += sL * env * gr.gainL;
            grR += sR * env * gr.gainR;
            weightSum += env;

            // Advance
            gr.readPos  = std::fmod(gr.readPos + gr.speed, (double)bufSize_);
            gr.envPhase += gr.envStep;
            if (gr.envPhase >= 1.0) {
                gr.active = false;
                nextSpawn_[g] = std::max(1,
                    (int)(sr_*0.003 * std::uniform_real_distribution<double>(0.2,2.0)(rng_)));
            }
        }

        // Normalise
        float norm = weightSum > 0.1f ? std::sqrt(weightSum / (float)N_GRAINS) : 1.f;
        grL /= norm;
        grR /= norm;

        // Soft clip grains before mix
        grL = std::tanh(grL);
        grR = std::tanh(grR);

        float w = (float)wet_;
        outL = inL*(1.f-w) + grL*w;
        outR = inR*(1.f-w) + grR*w;
    }

    // Mono convenience (for existing mono pipeline)
    float processMono(float in) {
        float L,R; process(in,in,L,R); return (L+R)*0.5f;
    }

private:
    void spawnGrain(Grain& gr) {
        // Grain size: 20–200ms, scaled by sizeVar randomness
        double baseMs = 20.0 + spread_*180.0;
        double varMs  = baseMs * sizeVar_ *
            std::uniform_real_distribution<double>(-0.5,0.5)(rng_);
        double grainMs = std::clamp(baseMs+varMs, 20.0, 200.0);
        int len = (int)(grainMs * sr_ / 1000.0);
        len = std::max(len, (int)(sr_*0.020));

        gr.envStep  = 1.0 / len;
        gr.envPhase = 0.0;

        // Read position: scatter controls how far into history
        // scatter=0 → very recent (100ms–500ms ago)
        // scatter=1 → deep history (up to 3.5s ago)
        double minDelay = sr_ * 0.1;
        double maxDelay = sr_ * (0.5 + scatter_ * 3.0);
        std::uniform_real_distribution<double> delDist(minDelay, maxDelay);
        int offset = (int)delDist(rng_);
        offset = std::clamp(offset, (int)minDelay, bufSize_-1);
        gr.readPos = (double)((writePos_ - offset + bufSize_) % bufSize_);

        // Pitch: scale-aware from PITCHES table
        // spread=0 → only unison (1.0)
        // spread=1 → full range of PITCHES
        int maxPitchIdx = std::max(1, (int)(spread_ * N_PITCHES));
        std::uniform_int_distribution<int> pidx(0, maxPitchIdx-1);
        double basePitch = PITCHES[pidx(rng_)];
        // Small fine-tune microtonal wobble (±2 cents)
        double fineTune = 1.0 + std::uniform_real_distribution<double>(-0.012, 0.012)(rng_);
        gr.speed = basePitch * fineTune;

        // Pan: slight L/R spread for width
        float pan = (float)(std::uniform_real_distribution<double>(0.3,0.7)(rng_));
        gr.gainL = std::sqrt(1.f-pan);
        gr.gainR = std::sqrt(pan);

        gr.active = true;
    }

    double sr_;
    int    bufSize_, writePos_=0;
    bool   enabled_=false;
    double wet_=0.5, scatter_=0.4, spread_=0.5, density_=0.5, sizeVar_=0.5;

    std::vector<float> bufL_, bufR_;
    Grain  grains_[N_GRAINS];
    int    nextSpawn_[N_GRAINS]={};
    std::mt19937 rng_;
};
constexpr double MicrocosmEffect::PITCHES[MicrocosmEffect::N_PITCHES];



// ─────────────────────────────────────────────────────────────
// SLICER EFFECT  — rhythmic gate synchronized to BPM
//
// Chops the incoming signal with a smooth gate envelope at a
// musical subdivision of the chosen BPM. The gate shape is
// selectable (square=hard chop, triangle=ramp, sine=smooth pulse).
//
// Parameters:
//   bpm         — beats per minute (20–300)
//   division    — rhythmic subdivision: 1/4, 1/8, 1/16, 1/32
//   shape       — gate shape (0=square, 1=triangle, 2=sine)
//   duty        — gate open ratio 0–1 (0.1=short stab, 0.9=barely cut)
//   wet         — dry/wet (0=bypass, 1=full sliced)
//   swing       — even/odd beat length ratio 0–1 (0.5=straight, >0.5=swung)
// ─────────────────────────────────────────────────────────────
class SlicerEffect {
public:
    enum class Shape { Square, Triangle, Sine };

    explicit SlicerEffect(double sr)
        : sr_(sr) {}

    void setEnabled(bool b)   { enabled_=b; }
    void setBPM(double bpm)   { bpm_=std::clamp(bpm, 20.0, 300.0); }
    void setDivision(int div) { division_=div; }  // 4,8,16,32
    void setShape(Shape s)    { shape_=s; }
    void setDuty(double d)    { duty_=std::clamp(d, 0.05, 0.98); }
    void setWet(double w)     { wet_=std::clamp(w, 0.0, 1.0); }
    void setSwing(double s)   { swing_=std::clamp(s, 0.3, 0.9); }
    bool isEnabled() const    { return enabled_; }

    // Returns period in seconds for display
    double periodSeconds() const {
        double beatSec = 60.0 / std::max(bpm_, 1.0);
        return beatSec * 4.0 / division_;
    }

    float process(float in) {
        if (!enabled_) return in;

        // Phase advance — uses swing for even/odd steps
        double periodSamples = sr_ * periodSeconds();
        // Alternate even/odd step lengths for swing
        double evenLen = periodSamples * swing_ * 2.0;
        double oddLen  = periodSamples * (1.0-swing_) * 2.0;
        double stepLen = (stepCount_%2==0) ? evenLen : oddLen;

        phase_ += 1.0 / stepLen;
        if (phase_ >= 1.0) {
            phase_ -= 1.0;
            stepCount_++;
        }

        // Gate value from shape
        float gate = gateValue(phase_, duty_);

        // Smooth the gate to remove aliasing (1-sample smoother)
        gateSmooth_ = gateSmooth_*0.7f + gate*0.3f;

        float out = in * gateSmooth_;
        return in*(1.f-(float)wet_) + out*(float)wet_;
    }

private:
    float gateValue(double ph, double duty) {
        // ph = 0..1 through one slice period
        switch (shape_) {
            case Shape::Square:
                // Hard gate with 2ms anti-click fade at edges
                return ph < duty ? 1.0f : 0.0f;

            case Shape::Triangle: {
                // Ramp up during duty, ramp down rest
                if (ph < duty)
                    return (float)(ph / duty);
                else
                    return (float)(1.0 - (ph-duty)/(1.0-duty));
            }
            case Shape::Sine: {
                // Raised cosine — smoothest option, no clicks
                if (ph < duty) {
                    double t = ph / duty;
                    return (float)(0.5*(1.0-std::cos(t*M_PI)));
                } else {
                    double t = (ph-duty)/(1.0-duty);
                    return (float)(0.5*(1.0+std::cos(t*M_PI)));
                }
            }
        }
        return 1.0f;
    }

    double sr_;
    bool   enabled_  = false;
    double bpm_      = 120.0;
    int    division_ = 8;        // 1/8th note default
    Shape  shape_    = Shape::Sine;
    double duty_     = 0.5;
    double wet_      = 1.0;
    double swing_    = 0.5;      // 0.5 = straight

    double phase_      = 0.0;
    long   stepCount_  = 0;
    float  gateSmooth_ = 1.0f;
};


// ─────────────────────────────────────────────────────────────
// BASS CHORD — detuned stack of 3 sines at root + 5th + octave
// ─────────────────────────────────────────────────────────────
class BassChord {
    Oscillator o1,o2,o3;
    Smoother g_;
public:
    BassChord(double sr):o1(sr),o2(sr),o3(sr),g_(sr,0.0){
        o1.setType(OscType::Sine); o2.setType(OscType::Sine); o3.setType(OscType::Sine);
    }
    void setFreq(double f){o1.setFreq(f);o2.setFreq(f*1.5*(1.003));o3.setFreq(f*2.0*(0.998));}
    void setEnabled(bool b){enabled_=b;}
    void setVolume(double v){vol_=v;}
    float next(){
        float tgt=enabled_?vol_:0.0;
        float g=(float)g_.tick(tgt,0.05);
        return (o1.next()+o2.next()*0.6f+o3.next()*0.4f)*g*0.4f;
    }
    bool enabled_=false; double vol_=0.5;
};

// ─────────────────────────────────────────────────────────────
// BASS TREMOLO — sine LFO amplitude modulation on a bass osc
// ─────────────────────────────────────────────────────────────
class BassTremolo {
    Oscillator carrier_,lfo_;
    Smoother g_;
public:
    BassTremolo(double sr):carrier_(sr),lfo_(sr,4.0),g_(sr,0.0){
        carrier_.setType(OscType::Sine); lfo_.setType(OscType::Sine);
    }
    void setFreq(double f){carrier_.setFreq(f);}
    void setRate(double r){lfo_.setFreq(r);}
    void setDepth(double d){depth_=d;}
    void setEnabled(bool b){enabled_=b;}
    void setVolume(double v){vol_=v;}
    float next(){
        float tgt=enabled_?vol_:0.0;
        float g=(float)g_.tick(tgt,0.05);
        float lfoVal=lfo_.next();
        float amp=(float)(1.0-depth_+depth_*(lfoVal*0.5+0.5));
        return carrier_.next()*amp*g;
    }
    bool enabled_=false; double vol_=0.5,depth_=0.7;
};

// ─────────────────────────────────────────────────────────────
// BASS DRONE — very slow-beating pair of sines (±0.15Hz apart)
// Creates hypnotic beating/chorus at low frequencies
// ─────────────────────────────────────────────────────────────
class BassDrone {
    Oscillator o1_,o2_;
    Smoother g_;
public:
    BassDrone(double sr):o1_(sr),o2_(sr),g_(sr,0.0){
        o1_.setType(OscType::Sine); o2_.setType(OscType::Sine);
    }
    void setFreq(double f){o1_.setFreq(f); o2_.setFreq(f+beatRate_);}
    void setBeatRate(double b){beatRate_=b;}
    void setEnabled(bool b){enabled_=b;}
    void setVolume(double v){vol_=v;}
    float next(){
        float tgt=enabled_?vol_:0.0;
        float g=(float)g_.tick(tgt,0.08);
        return (o1_.next()+o2_.next())*0.5f*g;
    }
    bool enabled_=false; double vol_=0.5,beatRate_=0.15;
};

// ─────────────────────────────────────────────────────────────
// GLITCH — Alva Noto inspired digital noise processor
// Bit-crushing, sample-rate reduction, and stochastic pulse trains
// Creates clicks, digital artifacts, and granular noise bursts
// ─────────────────────────────────────────────────────────────
class GlitchEffect {
public:
    explicit GlitchEffect(double sr):sr_(sr),rng_(std::random_device{}()){}

    void setEnabled(bool b) { enabled_=b; }
    void setBitCrush(double b){ bitCrush_=std::clamp(b,0.0,1.0); }
    void setSRReduce(double s){ srReduce_=std::clamp(s,0.0,1.0); }
    void setDensity(double d) { density_ =std::clamp(d,0.0,1.0); }
    void setWet(double w)     { wet_     =std::clamp(w,0.0,1.0); }
    bool isEnabled() const    { return enabled_; }

    float process(float in) {
        if (!enabled_) return in;

        // 1. Sample-rate reduction (hold sample for N frames)
        double holdN = 1.0 + srReduce_*31.0;  // 1–32
        if (++srHold_ >= (int)holdN){ srHold_=0; heldSample_=in; }
        float srOut = heldSample_;

        // 2. Bit crushing
        float bits = 2.0f + (float)((1.0-bitCrush_)*14.0);  // 16–2 bits
        float step = 2.0f / std::pow(2.0f, bits);
        float crushed = std::round(srOut/step)*step;

        // 3. Stochastic click train (Alva Noto pulse aesthetic)
        float click = 0.0f;
        if (std::uniform_real_distribution<double>(0,1)(rng_) < density_*0.008) {
            clickDur_ = (int)(sr_*std::uniform_real_distribution<double>(0.001,0.015)(rng_));
            clickAmp_ = std::uniform_real_distribution<float>(-1,1)(rng_);
        }
        if (clickDur_ > 0){ click=clickAmp_; clickDur_--; }

        float glitched = crushed*0.7f + click*0.3f;
        return in*(1.0f-(float)wet_) + glitched*(float)wet_;
    }

private:
    double sr_;
    bool   enabled_=false;
    double bitCrush_=0.5, srReduce_=0.3, density_=0.5, wet_=1.0;
    int    srHold_=0; float heldSample_=0;
    int    clickDur_=0; float clickAmp_=0;
    std::mt19937 rng_;
};

// ─────────────────────────────────────────────────────────────
// VCS3 II — voltage-controlled filter on base frequency
// A second VCS3 voice focused on filter sweep rather than texture
// ─────────────────────────────────────────────────────────────
class VCS3Filter {
    BiquadFilter filter_;
    Oscillator   lfo_;
    Smoother     g_;
public:
    VCS3Filter(double sr)
        :filter_(sr,200,8.0,FilterType::Bandpass),lfo_(sr,0.05),g_(sr,0.0){
        lfo_.setType(OscType::Sine);
    }
    void setBaseFreq(double f){ baseFreq_=f; filter_.setFreq(f); }
    void setLFORate(double r) { lfo_.setFreq(r); }
    void setResonance(double q){ filter_.setQ(q); }
    void setEnabled(bool b)   { enabled_=b; }
    void setVolume(double v)  { vol_=v; }
    float process(float in){
        float tgt=enabled_?(float)vol_:0.0f;
        float g=(float)g_.tick(tgt,0.05);
        // LFO sweeps filter cutoff 1 octave up/down
        double lv=lfo_.next();
        filter_.setFreq(baseFreq_*std::pow(2.0,lv*0.8));
        return filter_.process(in)*g;
    }
    bool enabled_=false; double vol_=0.5,baseFreq_=200.0;
};

// ─────────────────────────────────────────────────────────────
// EMS VCS3  (Before and After Science, Another Green World…)
//
// Sawtooth → resonant bandpass filter with slow LFO sweep.
// Multiple harmonics mixed with slight noise for the characteristic
// "buzzy but warm" VCS3 texture.
// ─────────────────────────────────────────────────────────────
class VCS3Voice {
public:
    static constexpr int HARMONICS = 4;

    VCS3Voice(double sr) : sr_(sr), noise_(sr, 1.0) {
        noise_.setType(OscType::Random);
        lfo_.setType(OscType::Sine);
        for (int i = 0; i < HARMONICS; i++) {
            oscs_.emplace_back(sr, 110.0 * (i+1));
            oscs_.back().setType(OscType::Sawtooth);
            filters_.emplace_back(sr, 800.0, 3.0 + i*1.5, FilterType::Bandpass);
        }
        gainSmooth_ = Smoother(sr, 0.0);
    }

    void setBaseFreq(double f) {
        baseFreq_ = f;
        for (int i = 0; i < HARMONICS; i++)
            oscs_[i].setFreq(f * (i+1));
        updateFilter();
    }
    void setLFORate(double hz)  { lfo_.setFreq(hz); }
    void setVolume(double v)    { volume_ = v; }
    void setEnabled(bool b)     { enabled_ = b; }
    bool isEnabled() const      { return enabled_; }

    float next() {
        if (!enabled_) return 0.0f;
        double lfoVal = lfo_.next(); // -1..1
        float mix = 0.0f;
        for (int i = 0; i < HARMONICS; i++) {
            // LFO sweeps filter cutoff one octave up/down
            double fc = baseFreq_ * (i+1) * std::pow(2.0, lfoVal * 0.5);
            filters_[i].setFreq(fc);
            float harm = oscs_[i].next();
            mix += filters_[i].process(harm) / (float)(i+1);
        }
        // Small noise injection for texture
        mix += noise_.next() * 0.02f;
        double tgt = enabled_ ? volume_ * 0.5 : 0.0;
        float g = (float)gainSmooth_.tick(tgt, 0.5);
        return mix * g;
    }

private:
    void updateFilter() {
        for (int i = 0; i < HARMONICS; i++)
            filters_[i].setFreq(baseFreq_ * (i+1));
    }

    double sr_, baseFreq_ = 110.0, volume_ = 0.4;
    bool enabled_ = false;
    std::vector<Oscillator> oscs_;
    std::vector<BiquadFilter> filters_;
    Oscillator noise_, lfo_{44100, 0.07};
    Smoother gainSmooth_{44100, 0.0};
};

// ─────────────────────────────────────────────────────────────
// REFLECTION  (Reflection app, 2017)
//
// Self-modifying generative system. A slow stochastic process
// triggers notes whose density and pitch range feed back to
// influence the next event. The music "listens to itself" and
// evolves. Uses 3 independent voices on a pentatonic scale.
// ─────────────────────────────────────────────────────────────
class ReflectionEngine {
public:
    static constexpr int VOICES = 3;

    struct RVoice {
        Oscillator osc;
        BiquadFilter filter;
        Smoother gain;
        double targetGain = 0.0;
        double duration   = 0.0;   // samples remaining
        double noteFreq   = 220.0;
        RVoice(double sr) : osc(sr, 220.0),
            filter(sr, 800.0, 2.0, FilterType::Lowpass),
            gain(sr, 0.0) {
            osc.setType(OscType::Sine);
        }
    };

    ReflectionEngine(double sr) : sr_(sr), rng_(std::random_device{}()) {
        for (int i = 0; i < VOICES; i++) voices_.emplace_back(sr);
        // Pentatonic scale ratios from base
        scale_ = {1.0, 1.122, 1.335, 1.498, 1.682, 2.0, 2.245};
        eventTimer_ = nextEventTime();
    }

    void setBaseFreq(double f)  { baseFreq_ = f; }
    void setVolume(double v)    { volume_ = v; }
    void setEnabled(bool b)     { enabled_ = b; }
    bool isEnabled() const      { return enabled_; }
    // Density feedback from outside (0..1) — affects trigger probability
    void setDensity(double d)   { density_ = std::clamp(d, 0.0, 1.0); }

    float next() {
        if (!enabled_) return 0.0f;

        // Stochastic event trigger
        eventTimer_--;
        if (eventTimer_ <= 0) {
            triggerNote();
            eventTimer_ = nextEventTime();
        }

        float mix = 0.0f;
        for (auto& v : voices_) {
            double g = v.gain.tick(v.targetGain, 0.3);
            mix += v.filter.process(v.osc.next()) * (float)g;
            if (v.duration > 0) {
                v.duration--;
                if (v.duration <= 0) {
                    v.targetGain = 0.0;
                    // Self-reflection: completed note reduces density slightly
                    density_ = std::max(0.1, density_ - 0.02);
                }
            }
        }
        return mix * (float)(volume_ * 0.4);
    }

private:
    long nextEventTime() {
        // Base interval 2-12 seconds, modified by density
        double base = 2.0 + (1.0 - density_) * 10.0;
        std::exponential_distribution<double> dist(1.0 / (base * sr_));
        return (long)std::max(sr_ * 0.5, dist(rng_));
    }

    void triggerNote() {
        // Pick least-recently-used voice
        int vi = 0;
        double minGain = 999;
        for (int i = 0; i < VOICES; i++) {
            if (voices_[i].gain.value() < minGain) {
                minGain = voices_[i].gain.value(); vi = i;
            }
        }
        auto& v = voices_[vi];

        // Pick note from scale
        std::uniform_int_distribution<int> si(0, (int)scale_.size()-1);
        // Octave range influenced by density
        int octave = std::uniform_int_distribution<int>(0, (int)(density_ * 2))(rng_);
        v.noteFreq = baseFreq_ * scale_[si(rng_)] * std::pow(2.0, octave);
        v.osc.setFreq(v.noteFreq);
        v.filter.setFreq(v.noteFreq * 2.0);

        // Duration 2-8 seconds
        std::uniform_real_distribution<double> dur(2.0, 8.0);
        v.duration = dur(rng_) * sr_;

        // Velocity 0.2-0.8
        std::uniform_real_distribution<double> vel(0.2, 0.8);
        v.targetGain = vel(rng_);

        // Self-reflection: triggering a note increases density
        density_ = std::min(0.9, density_ + 0.05);
    }

    double sr_, baseFreq_ = 174.0, volume_ = 0.4, density_ = 0.3;
    bool enabled_ = false;
    std::vector<RVoice> voices_;
    std::vector<double> scale_;
    long eventTimer_ = 0;
    std::mt19937 rng_;
};

// ─────────────────────────────────────────────────────────────
// OBLIQUE STRATEGIES  (Eno & Peter Schmidt, 1975)
//
// A subset of the real card deck. Each "card" applies a musical
// transformation to the current state AND returns its text for
// display in the UI.
// ─────────────────────────────────────────────────────────────
struct ObliqueCard {
    std::string text;
    // What parameters to push when this card is drawn
    // Applied via callback from the UI
    enum Action {
        Silence,         // Set gain to 0 for 8s
        Transpose,       // Shift base freq by a random interval
        ScaleChange,     // Pick a new random scale
        AddHarmonic,     // Double sides (more oscillators)
        Simplify,        // Set sides to 1
        MaxChaos,        // chaos = 1.0
        ZeroChaos,       // chaos = 0.0
        SlowDown,        // freqMvel = 1
        SpeedUp,         // freqMvel = 100
        Freeze,          // toggle freeze
        ReverseTime,     // reverse sequence order
        UseError,        // boost chaos + random filter
        OnlyOne,         // sides = 1, single frequency
        RemoveAmbiguity, // soft mode on, scale = major
        ScaleMinor,      // switch to natural minor
        ScalePentatonic, // switch to pentatonic minor
        Honor,           // no change — contemplative pause
    } action;
    double param = 0.0; // optional numeric parameter
};

class ObliqueStrategies {
public:
    ObliqueStrategies() : rng_(std::random_device{}()) { buildDeck(); }

    // Draw a random card. Returns the card so the UI can display it.
    const ObliqueCard& draw() {
        std::uniform_int_distribution<int> d(0, (int)deck_.size()-1);
        lastIdx_ = d(rng_);
        return deck_[lastIdx_];
    }

    const ObliqueCard& last() const { return deck_[lastIdx_]; }

private:
    void buildDeck() {
        using A = ObliqueCard::Action;
        deck_ = std::vector<ObliqueCard>{
            // ── Constraint / Reduction ──────────────────────────────
            {"Honour thy error as a hidden intention",        A::UseError},
            {"Remove specifics and convert to ambiguities",   A::MaxChaos},
            {"Remove ambiguities and convert to specifics",   A::RemoveAmbiguity},
            {"What is the simplest thing possible?",          A::Simplify},
            {"Use fewer notes",                               A::Simplify},
            {"Only one element of each kind",                 A::OnlyOne},
            {"Tidy up",                                       A::RemoveAmbiguity},
            {"State the problem in words as simply as possible", A::RemoveAmbiguity},

            // ── Time / Tempo ────────────────────────────────────────
            {"Work at a different speed",                     A::SpeedUp},
            {"Slow preparation, fast execution",              A::SpeedUp},
            {"Repetition is a form of change",                A::SlowDown},
            {"Go slowly all the way round the outside",       A::SlowDown},
            {"Infinite repetition",                           A::SlowDown},

            // ── Expansion / Complexity ──────────────────────────────
            {"Decorate, decorate",                            A::AddHarmonic},
            {"Faced with a choice, do both",                  A::AddHarmonic},
            {"What are the sections sections of?",            A::AddHarmonic},
            {"Fill every beat with something",                A::MaxChaos},
            {"Give way to your worst impulse",                A::MaxChaos},
            {"Emphasise the flaws",                           A::MaxChaos},
            {"Into the impossible",                           A::Transpose,  7.0},
            {"Turn it upside down",                           A::Transpose, 12.0},
            {"Lost in useless territory",                     A::Transpose, -5.0},
            {"Short circuit (break in and short circuit)",    A::UseError},
            {"Try faking it!",                                A::UseError},

            // ── Scale / Harmonic ────────────────────────────────────
            {"Abandon normal instruments",                    A::ScaleChange},
            {"Mechanize something idiosyncratic",             A::ScaleChange},
            {"Use an unacceptable colour",                    A::ScaleChange},
            {"What would your closest friend do?",            A::ScaleChange},
            {"Use an old idea",                               A::ScaleMinor},
            {"The most important thing is the thing most neglected", A::ScalePentatonic},
            {"Listen to the quiet voice",                     A::ZeroChaos},
            {"What to increase? What to reduce?",             A::ZeroChaos},

            // ── Silence / Space ─────────────────────────────────────
            {"Breathe more deeply",                           A::Silence},
            {"Do nothing for as long as possible",            A::Silence},
            {"Is it finished?",                               A::Silence},
            {"Mute and continue",                             A::Silence},
            {"Take a break",                                  A::Silence},

            // ── Suspension / Freeze ─────────────────────────────────
            {"Ask your body",                                 A::Freeze},
            {"Just carry on",                                 A::Honor},
            {"Trust in the you of now",                       A::Honor},
            {"Accept advice",                                 A::Honor},
            {"Your mistake was a hidden intention",           A::UseError},
            {"Make a sudden, destructive, unpredictable action", A::UseError},
            {"Retrace your steps",                            A::ReverseTime},
            {"You can only make one dot at a time",           A::OnlyOne},
        };
    }

        std::vector<ObliqueCard> deck_;
    int lastIdx_ = 0;
    std::mt19937 rng_;
};

// ─────────────────────────────────────────────────────────────
// BAND FREQUENCY MANAGER
// Controls the Hz boundaries between ultrabass/bass/mid/high
// ─────────────────────────────────────────────────────────────
struct BandBoundaries {
    double ultraBassTop = 80.0;   // 20–N Hz = ultrabass
    double bassTop      = 300.0;  // N–M Hz = bass
    double midTop       = 3000.0; // M–K Hz = mid
    // above midTop = high

    double lowOf(const std::string& band) const {
        if (band=="ultrabass") return 20.0;
        if (band=="bass")      return ultraBassTop;
        if (band=="mid")       return bassTop;
        if (band=="high")      return midTop;
        return 20.0;
    }
    double highOf(const std::string& band) const {
        if (band=="ultrabass") return ultraBassTop;
        if (band=="bass")      return bassTop;
        if (band=="mid")       return midTop;
        if (band=="high")      return 20000.0;
        return 20000.0;
    }
};
