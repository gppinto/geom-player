#pragma once
#include "Dsp.h"
#include "GeomState.h"
#include "EnoAlgos.h"
#include "Arpeggiator.h"
#include <vector>
#include <memory>
#include <thread>
#include <mutex>
#include <atomic>
#include <string>
#include <alsa/asoundlib.h>

struct AudioSnapshot {
    // Geometry oscillators
    std::vector<double> oscFreqs;
    OscType  oscType      = OscType::Sine;

    // Main filter (shared — affects blended signal)
    double   filterFreq   = 174.0;
    double   filterQ      = 5.0;
    FilterType filterType = FilterType::Lowpass;
    double   filterWet    = 1.0;   // 0=bypass(clean), 1=full filter

    // Master volume (overall — post everything)
    double   masterGain   = 0.05;

    // A/B fader — applied BEFORE filter and BEFORE mix
    // gainA: oscillator signal scale  (0.0 = silent, 1.0 = full)
    // gainB: sample player scale      (0.0 = silent, 1.0 = full)
    double   gainA        = 1.0;
    double   gainB        = 0.0;

    // FX (shared)
    bool     delayOn      = false;  double delayMix  = 0.0;
    bool     reverbOn     = false;  double reverbMix = 0.0;

    // Sample player (pre-fader volume, fader gainB applied on top)
    double   sampleVolume = 1.0;

    // Microcosm insert (on the A/B mixed signal, pre-master)
    bool     microcosmOn    = false;
    double   microcosmWet   = 0.5;    // dry/wet
    double   microcosmScatter = 0.4;  // time scatter into history
    double   microcosmSpread  = 0.5;  // pitch spread (scale-aware)
    double   microcosmDensity = 0.5;  // grain cloud density
    double   microcosmSizeVar = 0.5;  // grain size randomness
    // Eno generative engines (independent, go to master)
    bool     vcs3On       = false;  double vcs3Vol       = 0.4;
    bool     reflectionOn = false;  double reflectionVol = 0.4;
    double   enoBaseFreq  = 174.0;
    // Master FX dry/wet — scales delay+reverb+microcosm together
    double   fxMasterWet  = 1.0;

    // Bass voices
    bool   bassChordOn=false;   double bassChordVol=0.5;
    bool   bassTremoOn=false;   double bassTremoVol=0.5;  double bassTremoRate=4.0; double bassTremoDepth=0.7;
    bool   bassDroneOn=false;   double bassDroneVol=0.5;  double bassDroneBeat=0.15;
    // Glitch
    bool   glitchOn=false;      double glitchWet=1.0;
    double glitchBits=0.5;      double glitchSR=0.3;      double glitchDensity=0.5;
    // VCS3 II (filter on base freq)
    bool   vcs3fOn=false;       double vcs3fVol=0.5;
    double vcs3fRate=0.05;      double vcs3fQ=8.0;
    // Slicer
    bool     slicerOn     = false;
    double   slicerBPM    = 120.0;
    int      slicerDiv    = 8;     // 1/4=4, 1/8=8, 1/16=16, 1/32=32
    int      slicerShape  = 2;     // 0=square 1=triangle 2=sine
    double   slicerDuty   = 0.5;
    double   slicerWet    = 1.0;
    double   slicerSwing  = 0.5;

    // ADSR envelope
    bool     stopAll     = false;
};

class GeomAudio {
public:
    GeomAudio();
    ~GeomAudio();
    bool init(int sampleRate = 44100);
    void shutdown();

    void pushSnapshot(const AudioSnapshot& s);
    void stopAll();

    bool  loadSample(const std::string& path);
    void  samplePlay();
    void  samplePause();
    void  sampleStop();
    void  setSampleLoop(bool b);
    void  setSampleVolume(float v);
    bool  isSampleLoaded()  const;
    bool  isSamplePlaying() const;
    bool  isSamplePaused()  const;
    float getSamplePosition() const;  // seconds elapsed
    float getSampleDuration() const;  // total seconds

    double currentFreq() const { return currentFreq_.load(); }
    double adsrLevel()   const { return adsrLevel_.load(); }

private:
    snd_pcm_t* alsa_ = nullptr;
    int sr_           = 44100;

    std::unique_ptr<std::thread> audioThread_;
    std::atomic<bool> running_{false};
    void audioLoop();

    mutable std::mutex snapMtx_;
    AudioSnapshot snap_, snapLocal_;

    std::vector<std::unique_ptr<Oscillator>> oscs_;
    std::unique_ptr<BiquadFilter>    mainFilter_;
    std::unique_ptr<DelayLine>       delay_;
    std::unique_ptr<AlgoReverb>      reverb_;
    std::unique_ptr<SamplePlayer>    samplePlayer_;
    std::unique_ptr<MicrocosmEffect>  microcosm_;
    std::unique_ptr<SlicerEffect>     slicer_;
    std::unique_ptr<BassChord>        bassChord_;
    std::unique_ptr<BassTremolo>      bassTremo_;
    std::unique_ptr<BassDrone>        bassDrone_;
    std::unique_ptr<GlitchEffect>     glitch_;
    std::unique_ptr<VCS3Filter>       vcs3f_;
    std::atomic<double> adsrLevel_{0.0};
    std::unique_ptr<VCS3Voice>       vcs3_;
    std::unique_ptr<ReflectionEngine>reflection_;

    Smoother masterSmooth_   {44100, 0.05};
    Smoother delayWetSmooth_ {44100, 0.0};
    Smoother reverbWetSmooth_{44100, 0.0};
    Smoother gainASmooth_    {44100, 1.0};
    Smoother gainBSmooth_    {44100, 0.0};
    // Smooth everything — 30ms target for all transitions
    Smoother filterFreqSmooth_{44100, 174.0};
    Smoother filterQSmooth_   {44100, 5.0};
    Smoother masterGainSmooth_{44100, 0.05};

    std::atomic<bool>   stopAllTrig_{false};
    std::atomic<double> currentFreq_{174.0};
    mutable std::mutex  sampleMtx_;
};
