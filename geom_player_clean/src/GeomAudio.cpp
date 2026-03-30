#include "GeomAudio.h"
#include "AdsrWidget.h"
#include <iostream>
#include <cstring>
#include <algorithm>
#include <cmath>

#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"
#include <sndfile.h>

GeomAudio::GeomAudio()  {}
GeomAudio::~GeomAudio() { shutdown(); }

bool GeomAudio::init(int sr) {
    sr_ = sr;

    mainFilter_  = std::make_unique<BiquadFilter>(sr, 174.0, 5.0, FilterType::Lowpass);
    delay_       = std::make_unique<DelayLine>(sr, 2.0);
    reverb_      = std::make_unique<AlgoReverb>(sr);
    samplePlayer_= std::make_unique<SamplePlayer>(sr);
    microcosm_   = std::make_unique<MicrocosmEffect>(sr);
    slicer_      = std::make_unique<SlicerEffect>(sr);
    bassChord_   = std::make_unique<BassChord>(sr);
    bassTremo_   = std::make_unique<BassTremolo>(sr);
    bassDrone_   = std::make_unique<BassDrone>(sr);
    glitch_      = std::make_unique<GlitchEffect>(sr);
    vcs3f_       = std::make_unique<VCS3Filter>(sr);

    vcs3_        = std::make_unique<VCS3Voice>(sr);
    reflection_  = std::make_unique<ReflectionEngine>(sr);

    masterSmooth_    = Smoother(sr, 0.05);
    delayWetSmooth_  = Smoother(sr, 0.0);
    reverbWetSmooth_ = Smoother(sr, 0.0);
    gainASmooth_      = Smoother(sr, 1.0);
    gainBSmooth_      = Smoother(sr, 0.0);
    filterFreqSmooth_ = Smoother(sr, 174.0);
    filterQSmooth_    = Smoother(sr, 5.0);
    masterGainSmooth_ = Smoother(sr, 0.05);
    delay_->setDelay(0.35);
    delay_->setFeedback(0.4);

    // ALSA
    int err = snd_pcm_open(&alsa_, "default", SND_PCM_STREAM_PLAYBACK, 0);
    if (err < 0) { std::cerr << "ALSA: " << snd_strerror(err) << std::endl; return false; }

    snd_pcm_hw_params_t* params;
    snd_pcm_hw_params_malloc(&params);
    snd_pcm_hw_params_any(alsa_, params);
    snd_pcm_hw_params_set_access(alsa_, params, SND_PCM_ACCESS_RW_INTERLEAVED);
    snd_pcm_hw_params_set_format(alsa_, params, SND_PCM_FORMAT_FLOAT_LE);
    snd_pcm_hw_params_set_channels(alsa_, params, 2);
    unsigned int rate = (unsigned int)sr_;
    snd_pcm_hw_params_set_rate_near(alsa_, params, &rate, 0);
    snd_pcm_uframes_t buf=4096, per=1024;
    snd_pcm_hw_params_set_buffer_size_near(alsa_, params, &buf);
    snd_pcm_hw_params_set_period_size_near(alsa_, params, &per, 0);
    err = snd_pcm_hw_params(alsa_, params);
    snd_pcm_hw_params_free(params);
    if (err < 0) { std::cerr << "ALSA hw_params: " << snd_strerror(err) << std::endl; return false; }
    snd_pcm_prepare(alsa_);

    running_ = true;
    audioThread_ = std::make_unique<std::thread>(&GeomAudio::audioLoop, this);
    std::cout << "GeomAudio ready @ " << rate << "Hz" << std::endl;
    return true;
}

void GeomAudio::shutdown() {
    running_ = false;
    if (audioThread_ && audioThread_->joinable()) audioThread_->join();
    if (alsa_) { snd_pcm_drain(alsa_); snd_pcm_close(alsa_); alsa_=nullptr; }
}

void GeomAudio::pushSnapshot(const AudioSnapshot& s) {
    std::lock_guard<std::mutex> lk(snapMtx_);
    snap_ = s;
}
void GeomAudio::stopAll() { stopAllTrig_ = true; }

// ── Sample player ────────────────────────────────────────────
bool GeomAudio::loadSample(const std::string& path) {
    drmp3 mp3;
    if (drmp3_init_file(&mp3, path.c_str(), nullptr)) {
        uint64_t total = drmp3_get_pcm_frame_count(&mp3);
        int ch = mp3.channels; double psr = mp3.sampleRate;
        std::vector<float> raw(total * ch);
        drmp3_read_pcm_frames_f32(&mp3, total, raw.data());
        drmp3_uninit(&mp3);
        std::vector<float> mono(total);
        for (size_t i=0;i<total;i++){float s=0;for(int c=0;c<ch;c++)s+=raw[i*ch+c];mono[i]=s/ch;}
        std::lock_guard<std::mutex> lk(sampleMtx_);
        samplePlayer_->load(std::move(mono), psr);
        std::cout << "Loaded MP3: " << path << std::endl; return true;
    }
    SF_INFO info{}; SNDFILE* snd = sf_open(path.c_str(), SFM_READ, &info);
    if (snd) {
        std::vector<float> raw(info.frames * info.channels);
        sf_readf_float(snd, raw.data(), info.frames); sf_close(snd);
        std::vector<float> mono(info.frames);
        for(long i=0;i<info.frames;i++){float s=0;for(int c=0;c<info.channels;c++)s+=raw[i*info.channels+c];mono[i]=s/info.channels;}
        std::lock_guard<std::mutex> lk(sampleMtx_);
        samplePlayer_->load(std::move(mono), info.samplerate); return true;
    }
    std::cerr << "Failed to load: " << path << std::endl; return false;
}
void  GeomAudio::samplePlay()             { samplePlayer_->play();  }
void  GeomAudio::samplePause()            { samplePlayer_->pause(); }
void  GeomAudio::sampleStop()             { samplePlayer_->stop();  }
float GeomAudio::getSamplePosition() const {
    return samplePlayer_ ? samplePlayer_->getPosition() : 0.0f;
}
float GeomAudio::getSampleDuration() const {
    return samplePlayer_ ? samplePlayer_->getDuration() : 0.0f;
}
void  GeomAudio::setSampleLoop(bool b)    { samplePlayer_->setLoop(b); }
void  GeomAudio::setSampleVolume(float v) { samplePlayer_->setVolume(v); }
bool  GeomAudio::isSampleLoaded()  const  { return samplePlayer_->isLoaded();  }
bool  GeomAudio::isSamplePlaying() const  { return samplePlayer_->isPlaying(); }
bool  GeomAudio::isSamplePaused()  const  { return samplePlayer_->isPaused();  }

// ── Audio thread ─────────────────────────────────────────────
void GeomAudio::audioLoop() {
    const size_t PERIOD = 1024;
    std::vector<float> buf(PERIOD * 2);

    while (running_) {
        // 1. Grab snapshot
        { std::lock_guard<std::mutex> lk(snapMtx_); snapLocal_ = snap_; }

        // 2. Stop all
        if (stopAllTrig_.exchange(false)) {
            oscs_.clear();
            samplePlayer_->stop();
            microcosm_->setEnabled(false);
            vcs3_->setEnabled(false);
            reflection_->setEnabled(false);
        }

        // 3. Sync oscillator count + type
        size_t nOsc = snapLocal_.oscFreqs.size();
        while (oscs_.size() < nOsc)
            oscs_.push_back(std::make_unique<Oscillator>(sr_, 100.0));
        while (oscs_.size() > nOsc && !oscs_.empty())
            oscs_.pop_back();
        for (auto& o : oscs_) o->setType(snapLocal_.oscType);
        // 4. Update parameters
        // 30ms smoothed filter freq and Q
        double smFreq = filterFreqSmooth_.tick(snapLocal_.filterFreq, 0.03);
        double smQ    = filterQSmooth_.tick(snapLocal_.filterQ, 0.03);
        mainFilter_->setFreq(smFreq);
        mainFilter_->setQ(smQ);
        mainFilter_->setType(snapLocal_.filterType);
        mainFilter_->setWet(snapLocal_.filterWet);

        // Bass voices
        bassChord_->setEnabled(snapLocal_.bassChordOn); bassChord_->setVolume(snapLocal_.bassChordVol);
        bassChord_->setFreq(snapLocal_.enoBaseFreq);
        bassTremo_->setEnabled(snapLocal_.bassTremoOn); bassTremo_->setVolume(snapLocal_.bassTremoVol);
        bassTremo_->setFreq(snapLocal_.enoBaseFreq); bassTremo_->setRate(snapLocal_.bassTremoRate);
        bassTremo_->setDepth(snapLocal_.bassTremoDepth);
        bassDrone_->setEnabled(snapLocal_.bassDroneOn); bassDrone_->setVolume(snapLocal_.bassDroneVol);
        bassDrone_->setFreq(snapLocal_.enoBaseFreq); bassDrone_->setBeatRate(snapLocal_.bassDroneBeat);
        glitch_->setEnabled(snapLocal_.glitchOn); glitch_->setWet(snapLocal_.glitchWet);
        glitch_->setBitCrush(snapLocal_.glitchBits); glitch_->setSRReduce(snapLocal_.glitchSR);
        glitch_->setDensity(snapLocal_.glitchDensity);
        vcs3f_->setEnabled(snapLocal_.vcs3fOn); vcs3f_->setVolume(snapLocal_.vcs3fVol);
        vcs3f_->setBaseFreq(snapLocal_.enoBaseFreq); vcs3f_->setLFORate(snapLocal_.vcs3fRate);
        vcs3f_->setResonance(snapLocal_.vcs3fQ);

        slicer_->setEnabled(snapLocal_.slicerOn);
        slicer_->setBPM(snapLocal_.slicerBPM);
        slicer_->setDivision(snapLocal_.slicerDiv);
        slicer_->setShape(static_cast<SlicerEffect::Shape>(snapLocal_.slicerShape));
        slicer_->setDuty(snapLocal_.slicerDuty);
        slicer_->setWet(snapLocal_.slicerWet);
        slicer_->setSwing(snapLocal_.slicerSwing);

        microcosm_->setEnabled(snapLocal_.microcosmOn);
        microcosm_->setWet(snapLocal_.microcosmWet);
        microcosm_->setScatter(snapLocal_.microcosmScatter);
        microcosm_->setPitchSpread(snapLocal_.microcosmSpread);
        microcosm_->setDensity(snapLocal_.microcosmDensity);
        microcosm_->setSizeVar(snapLocal_.microcosmSizeVar);

        vcs3_->setEnabled(snapLocal_.vcs3On);
        vcs3_->setVolume(snapLocal_.vcs3Vol);
        vcs3_->setBaseFreq(snapLocal_.enoBaseFreq);

        reflection_->setEnabled(snapLocal_.reflectionOn);
        reflection_->setVolume(snapLocal_.reflectionVol);
        reflection_->setBaseFreq(snapLocal_.enoBaseFreq);

        // 5. Render
        for (size_t f = 0; f < PERIOD; f++) {
            // ── A: Geometry oscillators + ADSR ───────────────
            float synth = 0.0f;
            for (size_t i = 0; i < oscs_.size(); i++) {
                if (i < snapLocal_.oscFreqs.size())
                    oscs_[i]->setFreq(snapLocal_.oscFreqs[i]);
                synth += oscs_[i]->next();
            }
            if (!oscs_.empty()) synth /= (float)oscs_.size();
            // ── B: Sample player ──────────────────────────────
            float samp = samplePlayer_->next() * (float)snapLocal_.sampleVolume;

            // ── A/B fader — smooth the gains ─────────────────
            // Both can be at full simultaneously (center = unity for both)
            float gA = (float)gainASmooth_.tick(snapLocal_.gainA, 0.05);
            float gB = (float)gainBSmooth_.tick(snapLocal_.gainB, 0.05);

            // Apply fader before mixing into shared filter
            float mixed = synth * gA + samp * gB;

            // ── Shared chain: filter → microcosm → delay → reverb ──
            float filtered  = mainFilter_->process(mixed);

            // Slicer — rhythmic gate on filtered signal
            float sliced = slicer_->process(filtered);

            // Microcosm granular INSERT (on the blended signal)
            float mcOut   = microcosm_->processMono(sliced);
            // fxMasterWet scales all FX depth simultaneously
            double fxW    = snapLocal_.fxMasterWet;
            float postMC  = filtered * (float)(1.0-fxW) + mcOut * (float)fxW;

            float delayed   = delay_->process(postMC);
            double dw       = delayWetSmooth_.tick(snapLocal_.delayOn  ? snapLocal_.delayMix*fxW  : 0.0, 0.3);
            float withDelay = postMC + delayed * (float)dw;
            float revOut    = reverb_->process(postMC);
            double rw       = reverbWetSmooth_.tick(snapLocal_.reverbOn ? snapLocal_.reverbMix*fxW : 0.0, 0.3);
            float withFX    = withDelay + revOut * (float)rw;

            // ── Eno generative (independent — bypass A/B fader) ────
            float enoOut = vcs3_->next() + reflection_->next();

            // ── Master ────────────────────────────────────────
            double mg  = masterSmooth_.tick(snapLocal_.masterGain, 0.2);
            float  out = (withFX + enoOut) * (float)mg;
            out = std::tanh(out * 0.8f);

            buf[f*2]   = out;
            buf[f*2+1] = out;

            if (!snapLocal_.oscFreqs.empty())
                currentFreq_.store(snapLocal_.oscFreqs[0]);
        }

        // 6. Write ALSA
        size_t written = 0;
        while (written < PERIOD && running_) {
            int r = snd_pcm_writei(alsa_, buf.data() + written*2, PERIOD - written);
            if (r < 0) snd_pcm_recover(alsa_, r, 0);
            else written += r;
        }
    }
}
