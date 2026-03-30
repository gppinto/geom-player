#pragma once
#include <cmath>
#include <vector>
#include <string>
#include <algorithm>
#include <memory>
#include <random>
#include <atomic>
#include <cstring>

static constexpr double TAU = 2.0 * M_PI;

// ─────────────────────────────────────────────
// Exponential smoother (replaces Web Audio setTargetAtTime)
// ─────────────────────────────────────────────
class Smoother {
    double v_, sr_;
public:
    Smoother(double sr, double init=0.0) : v_(init), sr_(sr) {}
    double tick(double target, double tc) {
        double a = 1.0 - std::exp(-1.0 / (sr_ * std::max(tc, 0.001)));
        v_ += a * (target - v_);
        return v_;
    }
    void set(double v) { v_ = v; }
    double value() const { return v_; }
};

// ─────────────────────────────────────────────
// Oscillator
// ─────────────────────────────────────────────
enum class OscType { Sine, Triangle, Sawtooth, Square, Random };

class Oscillator {
    double phase_ = 0.0, sr_;
    OscType type_ = OscType::Sine;
    float randVal_ = 0.0f;
    int randTimer_ = 0, randPeriod_ = 100;
    Smoother freqS_;
    double targetFreq_ = 440.0;
    std::mt19937 rng_{std::random_device{}()};
    std::uniform_real_distribution<float> dist_{-1.0f, 1.0f};
public:
    Oscillator(double sr, double freq=440.0)
        : sr_(sr), freqS_(sr, freq), targetFreq_(freq) {}

    void setFreq(double f) {
        targetFreq_ = std::max(f, 1.0);
        randPeriod_ = std::max(1, (int)(sr_ / targetFreq_ / 2));
    }
    void setType(OscType t) { type_ = t; }
    double getPhase() const { return phase_; }

    float next() {
        double freq = freqS_.tick(targetFreq_, 0.05);
        phase_ += freq / sr_;
        if (phase_ >= 1.0) phase_ -= 1.0;
        switch (type_) {
            case OscType::Sine:     return (float)std::sin(phase_ * TAU);
            case OscType::Triangle: return (float)(phase_ < 0.5 ? 4*phase_-1 : 3-4*phase_);
            case OscType::Sawtooth: return (float)(2.0*phase_ - 1.0);
            case OscType::Square:   return phase_ < 0.5 ? 1.0f : -1.0f;
            case OscType::Random:
                if (++randTimer_ >= randPeriod_) { randVal_=dist_(rng_); randTimer_=0; }
                return randVal_;
        }
        return 0.0f;
    }
};

// ─────────────────────────────────────────────
// Biquad Filter (Audio EQ Cookbook)
// ─────────────────────────────────────────────
enum class FilterType { Lowpass, Highpass, Bandpass, Notch, Clean };

class BiquadFilter {
    double b0=1,b1=0,b2=0,a1=0,a2=0;
    double x1=0,x2=0,y1=0,y2=0;
    double sr_, freq_, Q_;
    FilterType type_;
    Smoother fS_, qS_, wetSmooth_;
    double tFreq_, tQ_, tWet_=1.0;
    FilterType targetType_=FilterType::Lowpass;

    void calc(double f, double q) {
        f = std::clamp(f, 10.0, sr_/2-100.0); q = std::max(q, 0.1);
        double w=TAU*f/sr_, cw=std::cos(w), sw=std::sin(w), alpha=sw/(2*q), a0=1.0;
        switch(type_) {
            case FilterType::Lowpass:
                b0=(1-cw)/2; b1=1-cw; b2=(1-cw)/2; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
            case FilterType::Highpass:
                b0=(1+cw)/2; b1=-(1+cw); b2=(1+cw)/2; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
            case FilterType::Bandpass:
                b0=sw/2; b1=0; b2=-sw/2; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
            case FilterType::Notch:
                b0=1; b1=-2*cw; b2=1; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
            case FilterType::Clean:
                b0=1; b1=0; b2=0; a0=1; a1=0; a2=0; break; // passthrough coeffs
        }
        b0/=a0; b1/=a0; b2/=a0; a1/=a0; a2/=a0;
    }
public:
    BiquadFilter(double sr, double f=1000, double q=1.0, FilterType t=FilterType::Lowpass)
        : sr_(sr), freq_(f), Q_(q), type_(t), fS_(sr,f), qS_(sr,q),
          wetSmooth_(sr,1.0), tFreq_(f), tQ_(q), targetType_(t) { calc(f,q); }

    void setFreq(double f)  { tFreq_ = std::max(f, 20.0); }
    void setQ(double q)     { tQ_    = std::max(q, 0.1);  }
    void setType(FilterType t) {
        if (t != FilterType::Clean) { type_=t; calc(freq_,Q_); x1=x2=y1=y2=0; }
        targetType_=t;
    }
    // filterWet: 0=dry (bypass), 1=full filter
    void setWet(double w) { tWet_=std::clamp(w,0.0,1.0); }

    float process(float x) {
        // Smooth type transition: crossfade over ~30ms
        double w = wetSmooth_.tick(targetType_==FilterType::Clean ? 0.0 : tWet_, 0.03);
        if (w < 0.001) return x;  // fully bypassed — skip DSP

        double f=fS_.tick(tFreq_,0.2), q=qS_.tick(tQ_,0.2);
        if (std::abs(f-freq_)>0.5 || std::abs(q-Q_)>0.01) { freq_=f; Q_=q; calc(f,q); }
        double y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
        x2=x1; x1=x; y2=y1; y1=y;
        if (!std::isfinite(y)) { y=0; x1=x2=y1=y2=0; }
        return x*(float)(1.0-w) + (float)y*(float)w;
    }
    double getFreq() const { return freq_; }
};

// ─────────────────────────────────────────────
// Delay Line with feedback
// ─────────────────────────────────────────────
class DelayLine {
    std::vector<float> buf_;
    int wpos_=0, maxD_=0;
    double sr_;
    Smoother dS_;
    double tDelay_=0.35, feedback_=0.4;
public:
    DelayLine(double sr, double maxSec=2.0)
        : maxD_((int)(sr*maxSec)+1), sr_(sr), dS_(sr,0.35) {
        buf_.resize(maxD_,0);
    }
    void setDelay(double s)    { tDelay_   = std::clamp(s, 0.001, (maxD_-1)/sr_); }
    void setFeedback(double f) { feedback_ = std::clamp(f, 0.0, 0.95); }
    float process(float in) {
        int n = std::clamp((int)(dS_.tick(tDelay_,0.1)*sr_), 1, maxD_-1);
        int r = wpos_-n; if(r<0) r+=maxD_;
        float d = buf_[r];
        buf_[wpos_] = in + d*(float)feedback_;
        wpos_ = (wpos_+1)%maxD_;
        return d;
    }
};

// ─────────────────────────────────────────────
// Algorithmic Reverb (Freeverb-style)
// ─────────────────────────────────────────────
class AlgoReverb {
    struct Comb {
        std::vector<float> b; int p=0; float fb,damp,s=0;
        Comb(int sz,float f,float d):b(sz,0),fb(f),damp(d){}
        float tick(float in){ float o=b[p]; s=o*(1-damp)+s*damp; b[p]=in+s*fb; p=(p+1)%b.size(); return o; }
    };
    struct AP {
        std::vector<float> b; int p=0; float fb;
        AP(int sz,float f=0.5f):b(sz,0),fb(f){}
        float tick(float in){ float o=b[p]; b[p]=in+o*fb; p=(p+1)%b.size(); return o-in; }
    };
    std::vector<Comb> combs_; std::vector<AP> aps_;
public:
    AlgoReverb(double sr) {
        float s=sr/44100.0f;
        combs_.emplace_back((int)(1116*s),0.84f,0.2f);
        combs_.emplace_back((int)(1188*s),0.84f,0.2f);
        combs_.emplace_back((int)(1277*s),0.84f,0.2f);
        combs_.emplace_back((int)(1356*s),0.84f,0.2f);
        combs_.emplace_back((int)(1422*s),0.84f,0.2f);
        combs_.emplace_back((int)(1491*s),0.84f,0.2f);
        aps_.emplace_back((int)(556*s));
        aps_.emplace_back((int)(441*s));
    }
    float process(float in) {
        float out=0;
        for(auto&c:combs_) out+=c.tick(in*0.015f);
        for(auto&a:aps_) out=a.tick(out);
        return out;
    }
};

// ─────────────────────────────────────────────
// Kick Voice
// ─────────────────────────────────────────────
class KickVoice {
    double sr_, phase_=0, freq_=80, freqEnd_=30, duration_=0.25;
    double elapsed_=0, gainPeak_=0.5;
    bool active_=false;
public:
    KickVoice(double sr):sr_(sr){}
    void trigger(double power) {
        power=std::clamp(power,0.01,1.0);
        freq_=80+power*80; freqEnd_=30+power*20;
        duration_=0.25; gainPeak_=power; elapsed_=0; phase_=0; active_=true;
    }
    float next() {
        if(!active_) return 0;
        float t=(float)(elapsed_/(duration_*sr_));
        double freq=freq_+(freqEnd_-freq_)*t;
        phase_+=freq/sr_; if(phase_>=1.0) phase_-=1.0;
        double at=0.01*sr_;
        float g = elapsed_<at ? (float)(elapsed_/at)*gainPeak_
                              : (float)(gainPeak_*std::exp(-((elapsed_-at)/(duration_*sr_-at))*8.0));
        elapsed_+=1;
        if(elapsed_>=duration_*sr_) active_=false;
        return (float)std::sin(phase_*TAU)*g;
    }
    bool isActive() const { return active_; }
};

// ─────────────────────────────────────────────
// Hit Voice (noise burst)
// ─────────────────────────────────────────────
class HitVoice {
    double sr_, elapsed_=0, duration_=0.1, intensity_=0.5;
    BiquadFilter filter_;
    bool active_=false;
    std::mt19937 rng_{std::random_device{}()};
    std::uniform_real_distribution<float> dist_{-1.0f,1.0f};
public:
    HitVoice(double sr):sr_(sr),filter_(sr,800,3.0,FilterType::Bandpass){}
    void trigger(double intensity) {
        intensity_=std::clamp(intensity,0.01,1.0);
        filter_.setFreq(200+intensity_*1200);
        filter_.setQ(0.5+intensity_*6);
        duration_=0.04+intensity_*0.12; elapsed_=0; active_=true;
    }
    float next() {
        if(!active_) return 0;
        double at=0.005*sr_;
        float g = elapsed_<at ? (float)(elapsed_/at)*(float)intensity_
                              : (float)(intensity_*std::exp(-((elapsed_-at)/(duration_*sr_-at))*6.0));
        float out=filter_.process(dist_(rng_))*g;
        elapsed_+=1; if(elapsed_>=duration_*sr_) active_=false;
        return out;
    }
    bool isActive() const { return active_; }
};

// ─────────────────────────────────────────────
// Brass Voice
// ─────────────────────────────────────────────
class BrassVoice {
    double sr_;
    Oscillator osc_, lfo_;
    BiquadFilter filter_;
    Smoother gS_, fS_, lS_;
    double tGain_,tFfreq_,tLGain_,releaseAmt_=0.6;
    bool stopping_=false; double stopT_=0,stopDur_=0;
public:
    BrassVoice(double sr,double freq,double intensity)
        :sr_(sr),osc_(sr,freq),lfo_(sr,4.5+intensity*2)
        ,filter_(sr,900+intensity*900,4+intensity*6,FilterType::Bandpass)
        ,gS_(sr,0.0001),fS_(sr,900+intensity*900),lS_(sr,6+intensity*10)
        ,tGain_(intensity*0.7),tFfreq_(900+intensity*900),tLGain_(6+intensity*10) {
        osc_.setType(OscType::Sawtooth); lfo_.setType(OscType::Sine);
    }
    void setIntensity(double v) {
        v=std::clamp(v,0.1,1.0);
        tGain_=v*0.7; tFfreq_=900+v*900; tLGain_=6+v*10;
    }
    void setFrequency(double f) { osc_.setFreq(f); }
    void setReleaseAmount(double r) { releaseAmt_=r; }
    void stop() {
        stopping_=true;
        double rel=0.3+releaseAmt_*2.0;
        stopDur_=rel*3.0*sr_; stopT_=0; tGain_=0.0001;
    }
    bool isDone() const { return stopping_ && stopT_>=stopDur_; }
    float next() {
        if(isDone()) return 0;
        lfo_.next(); // tick LFO (simplified: no detune coupling for stability)
        float raw=osc_.next();
        double g=gS_.tick(tGain_, stopping_?(0.3+releaseAmt_*2.0):0.4);
        double ff=fS_.tick(tFfreq_,0.2);
        filter_.setFreq(ff);
        float out=filter_.process(raw)*(float)g;
        if(stopping_) {
            stopT_++;
            out*=(float)(1.0-stopT_/stopDur_);
        }
        return out;
    }
};

// ─────────────────────────────────────────────
// Shimmer Voice
// ─────────────────────────────────────────────
class ShimmerVoice {
    double sr_;
    Oscillator osc_, lfo_;
    BiquadFilter filter_;
    Smoother gS_;
    double tGain_=0; bool stopping_=false; double stopT_=0;
public:
    ShimmerVoice(double sr,double freq,double amount)
        :sr_(sr),osc_(sr,freq*3.0),lfo_(sr,0.2)
        ,filter_(sr,800,1.0,FilterType::Highpass),gS_(sr,0.0001) {
        osc_.setType(OscType::Sine); tGain_=amount*0.2;
    }
    void setAmount(double a) { tGain_=std::clamp(a,0.0,1.0)*0.2; if(a<=0) stopping_=true; }
    void setFrequency(double f) { osc_.setFreq(f*3.0); }
    void stop() { stopping_=true; }
    bool isDone() const { return stopping_ && stopT_>6.0*sr_; }
    float next() {
        if(isDone()) return 0;
        lfo_.next();
        float raw=osc_.next();
        float filt=filter_.process(raw);
        double g=gS_.tick(stopping_?0.0001:tGain_, stopping_?2.5:1.5);
        if(stopping_) stopT_++;
        return filt*(float)g;
    }
};

// ─────────────────────────────────────────────
// Sample Player (MP3/WAV decoded to PCM float32)
// ─────────────────────────────────────────────
class SamplePlayer {
    std::vector<float> pcm_;
    double pcmSr_=44100, engSr_;
    size_t pos_=0;
    bool playing_=false, paused_=false, looping_=true;
    float volume_=1.0f, loaded_=false;
public:
    SamplePlayer(double sr):engSr_(sr){}
    void load(std::vector<float>&& data, double sr) {
        playing_=false; paused_=false; pcm_=std::move(data); pcmSr_=sr; pos_=0; loaded_=true;
    }
    void play()  { if(loaded_){ pos_=0; playing_=true; paused_=false; } }
    void pause() { if(loaded_) paused_=!paused_; }
    void stop()  { playing_=false; paused_=false; pos_=0; }
    void setLoop(bool b)   { looping_=b; }
    void setVolume(float v){ volume_=std::clamp(v,0.0f,1.5f); }
    bool isLoaded()  const { return loaded_; }
    bool isPlaying() const { return playing_ && !paused_; }
    bool isPaused()  const { return loaded_ && paused_; }
    float getPosition() const { return pos_ > 0 ? (float)pos_ / (float)pcmSr_ : 0.f; }
    float getDuration() const { return pcmSr_ > 0 ? (float)pcm_.size() / (float)pcmSr_ : 0.f; }

    float next() {
        if(!playing_||paused_||pcm_.empty()) return 0;
        double ratio=pcmSr_/engSr_;
        double srcPos=pos_*ratio;
        size_t i0=(size_t)srcPos;
        double frac=srcPos-i0;
        if(i0+1>=pcm_.size()) {
            if(looping_){ pos_=0; return pcm_[0]*volume_; }
            else { playing_=false; return 0; }
        }
        float s=(float)((1.0-frac)*pcm_[i0]+frac*pcm_[i0+1]);
        pos_++;
        return s*volume_;
    }
};

// ─────────────────────────────────────────────
// ADSR Envelope  (sample-accurate, logarithmic curves)
// ─────────────────────────────────────────────
enum class AdsrStage { Idle, Attack, Decay, Sustain, Release };

class AdsrEnvelope {
public:
    double attack  = 0.01;  // seconds
    double decay   = 0.1;
    double sustain = 0.7;   // 0–1 level
    double release = 0.3;

    AdsrEnvelope() : stage_(AdsrStage::Sustain), out_(1.0) {}
    explicit AdsrEnvelope(double sr) : sr_(sr), stage_(AdsrStage::Sustain), out_(1.0) {}
    void setSampleRate(double sr) { sr_=sr; }

    void gate(bool on) {
        if (on && stage_!=AdsrStage::Attack && stage_!=AdsrStage::Decay && stage_!=AdsrStage::Sustain) {
            stage_=AdsrStage::Attack; out_=0.0;
        } else if (!on && stage_!=AdsrStage::Idle && stage_!=AdsrStage::Release) {
            stage_=AdsrStage::Release; releaseStart_=out_;
        }
    }

    void trigger() { stage_=AdsrStage::Attack; out_=0.0; }

    double tick() {
        switch(stage_) {
            case AdsrStage::Idle: return out_;
            case AdsrStage::Attack: {
                double step = 1.0/(std::max(attack,0.001)*sr_);
                out_ = std::min(out_+step, 1.0);
                if (out_>=1.0) stage_=AdsrStage::Decay;
                break;
            }
            case AdsrStage::Decay: {
                double step = (1.0-sustain)/(std::max(decay,0.001)*sr_);
                out_ = std::max(out_-step, sustain);
                if (out_<=sustain+0.001) { out_=sustain; stage_=AdsrStage::Sustain; }
                break;
            }
            case AdsrStage::Sustain:
                out_=sustain; break;
            case AdsrStage::Release: {
                double step = releaseStart_/(std::max(release,0.001)*sr_);
                out_ = std::max(out_-step, 0.0);
                if (out_<=0.001) { out_=0; stage_=AdsrStage::Idle; }
                break;
            }
        }
        return out_;
    }

    double value() const { return out_; }
    AdsrStage stage() const { return stage_; }
    bool isActive() const { return stage_!=AdsrStage::Idle; }

private:
    double sr_=44100, out_=1.0, releaseStart_=0.0;
    AdsrStage stage_=AdsrStage::Sustain;
};

// ─────────────────────────────────────────────
// ADSR Graphical Widget (Digitone-style display)
// ─────────────────────────────────────────────
