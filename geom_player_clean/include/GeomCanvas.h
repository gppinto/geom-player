#pragma once
#include <QWidget>
#include <QTimer>
#include <QMouseEvent>
#include <QPixmap>
#include <vector>
#include <memory>
#include "GeomState.h"
#include "GeomAudio.h"
#include "Arpeggiator.h"

class GeomCanvas : public QWidget {
    Q_OBJECT
public:
    explicit GeomCanvas(GeomAudio* audio, QWidget* parent=nullptr);

    // Geometry
    void setGeomMode(GeomMode m)     { geomMode_=m; rebuild(); }
    void setSidesSmooth(int s);   // add/remove vertices without full restart
    void setSides(int s)             { setSidesSmooth(s); }
    // Sound
    void setOscType(OscType t)       { oscType_=t; }
    void setFilterType(FilterType t) { filterType_=t; }
    void setFilterFreqTarget(double f){ filterFreqTarget_=f; }
    void setFilterQ(double q)        { filterQ_=q; }
    void setFilterWet(double w)      { filterWet_=w; }
    void setMasterGain(double g)     { masterGain_=g; }
    void setDelayOn(bool b)          { delayOn_=b; }
    void setDelayMix(double v)       { delayMix_=v; }
    void setReverbOn(bool b)         { reverbOn_=b; }
    void setReverbMix(double v)      { reverbMix_=v; }
    // Behaviour
    void setMouseMode(MouseMode m)   { mouseMode_=m; }
    void setFreqMode(FreqMode m)     { freqMode_=m; }
    void setChaos(double c)          { chaos_=c; }
    void setRandomMode(bool b)       { randomMode_=b; }
    void setFrozen(bool b)           { frozen_=b; }
    void setEnergyMode(bool b)       { energyMode_=b; }
    void setSoftMode(bool b)         { softMode_=b; }
    void setScaleMode(ScaleMode m)   { scaleMode_=m; }
    void setBaseMode(BaseMode m)     { baseMode_=m; }
    void setSequenceFreqs(const std::vector<double>& f) { seqFreqs_=f; }
    // Arpeggiator
    void setArpEnabled(bool b)     { arp_.setEnabled(b); }
    void setArpBpm(double v)       { arp_.setBpm(v); }
    void setArpScale(ScaleMode m)  { arp_.setScaleMode(m); }
    void setFreqMvel(double v)       { freqMvel_=v; ntLimit_=60.0/v; }
    // Sample
    void setSampleVolume(double v)   { sampleVolume_=v; }
    // A/B fader  (0=full A … 100=full B)
    void setFaderPos(int pos)        { faderPos_=std::clamp(pos,0,100); updateFaderGains(); }
    bool isDetached() const          { return detached_; }
    // Eno
    void setMicrocosmOn(bool b)       { microcosmOn_=b; }
    void setMicrocosmWet(double v)    { microcosmWet_=v; }
    void setMicrocosmScatter(double v){ microcosmScatter_=v; }
    void setMicrocosmSpread(double v) { microcosmSpread_=v; }
    void setMicrocosmDensity(double v){ microcosmDensity_=v; }
    void setMicrocosmSizeVar(double v){ microcosmSizeVar_=v; }
    void setFxMasterWet(double v)     { fxMasterWet_=v; }
    // Bass voices
    void setBassChordOn(bool b)       { bassChordOn_=b; }
    void setBassChordVol(double v)    { bassChordVol_=v; }
    void setBassTremoOn(bool b)       { bassTremoOn_=b; }
    void setBassTremoVol(double v)    { bassTremoVol_=v; }
    void setBassTremoRate(double v)   { bassTremoRate_=v; }
    void setBassTremoDepth(double v)  { bassTremoDepth_=v; }
    void setBassDroneOn(bool b)       { bassDroneOn_=b; }
    void setBassDroneVol(double v)    { bassDroneVol_=v; }
    void setBassDroneBeat(double v)   { bassDroneBeat_=v; }
    // Glitch
    void setGlitchOn(bool b)          { glitchOn_=b; }
    void setGlitchWet(double v)       { glitchWet_=v; }
    void setGlitchBits(double v)      { glitchBits_=v; }
    void setGlitchSR(double v)        { glitchSR_=v; }
    void setGlitchDensity(double v)   { glitchDensity_=v; }
    // VCS3 II
    void setVCS3FOn(bool b)           { vcs3fOn_=b; }
    void setVCS3FVol(double v)        { vcs3fVol_=v; }
    void setVCS3FRate(double v)       { vcs3fRate_=v; }
    void setVCS3FQ(double v)          { vcs3fQ_=v; }
    // Freq step
    void stepFreq(int hz)             { filterFreqTarget_=std::max(1.0,filterFreqTarget_+hz); }
    // Slicer
    void setSlicerOn(bool b)          { slicerOn_=b; }
    void setSlicerBPM(double v)       { slicerBPM_=v; }
    void setSlicerDiv(int v)          { slicerDiv_=v; }
    void setSlicerShape(int v)        { slicerShape_=v; }
    void setSlicerDuty(double v)      { slicerDuty_=v; }
    void setSlicerWet(double v)       { slicerWet_=v; }
    void setSlicerSwing(double v)     { slicerSwing_=v; }
    // ADSR
    void setAdsr(double a,double d,double s,double r) { adsrA_=a;adsrD_=d;adsrS_=s;adsrR_=r; }
    void setVCS3On(bool b)           { vcs3On_=b; }
    void setVCS3Vol(double v)        { vcs3Vol_=v; }
    void setReflectionOn(bool b)     { reflectionOn_=b; }
    void setReflectionVol(double v)  { reflectionVol_=v; }
    void setEnoBaseFreq(double f)    { enoBaseFreq_=f; }

    void rebuild();

protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
    void resizeEvent(QResizeEvent*) override;

private slots:
    void tick();

private:
    GeomAudio* audio_;
    QTimer*    timer_;
    QPixmap    buffer_;

    // Shape
    std::vector<ShapePoint> shape_;
    int      sides_     = 3;
    GeomMode geomMode_  = GeomMode::Polygon;

    // Time
    double time_ = 0;

    // Mouse
    double mouseX_=0, mouseY_=0, lastMouseX_=0, lastMouseY_=0;
    bool   detached_    = false;  // right-click: freeze shape interaction
    double detachX_     = 0, detachY_ = 0;  // frozen coords when detached
    int    exciteTarget_= -1;     // left-click excited point index
    static constexpr double MOUSE_RADIUS = 120.0;

    // State
    double      chaos_       = 0.3;
    bool        frozen_      = false;
    bool        randomMode_  = true;
    bool        energyMode_  = true;
    bool        softMode_    = false;
    bool        delayOn_     = false;
    bool        reverbOn_    = false;
    double      masterGain_  = 0.05;
    double      filterQ_     = 5.0;
    double      filterWet_   = 1.0;
    double      delayMix_    = 0.25;
    double      reverbMix_   = 0.35;
    double      sampleVolume_= 1.0;

    OscType    oscType_    = OscType::Sine;
    FilterType filterType_ = FilterType::Lowpass;
    MouseMode  mouseMode_  = MouseMode::Modulate;
    FreqMode   freqMode_   = FreqMode::Single;
    ScaleMode  scaleMode_  = ScaleMode::PentatonicMajor;
    BaseMode   baseMode_   = BaseMode::UltraBass1;

    double filterFreqTarget_ = 174.0;
    std::vector<double> seqFreqs_ = {36,180,270,369,963};
    double freqMvel_ = 10.0, ntLimit_ = 6.0, nt_ = 0;

    // Eno
    bool   microcosmOn_  = false, vcs3On_=false, reflectionOn_=false;
    double microcosmWet_     = 0.5;
    double microcosmScatter_ = 0.4;
    double microcosmSpread_  = 0.5;
    double microcosmDensity_ = 0.5;
    double microcosmSizeVar_ = 0.5;
    double vcs3Vol_=0.4, reflectionVol_=0.4;
    double fxMasterWet_ = 1.0;
    // Slicer state
    bool   slicerOn_    = false;
    double slicerBPM_   = 120.0;
    int    slicerDiv_   = 8;
    int    slicerShape_ = 2;
    double slicerDuty_  = 0.5;
    double slicerWet_   = 1.0;
    double slicerSwing_ = 0.5;
    double adsrA_=0.01,adsrD_=0.10,adsrS_=0.70,adsrR_=0.30;
    double enoBaseFreq_  = 174.0;
    Arpeggiator arp_;

    // A/B fader
    int    faderPos_ = 0;    // 0=full A, 50=center, 100=full B
    double gainA_    = 1.0;
    double gainB_    = 0.0;
    void updateFaderGains() {
        gainA_ = faderPos_ <= 50 ? 1.0 : (100 - faderPos_) / 50.0;
        gainB_ = faderPos_ >= 50 ? 1.0 : faderPos_ / 50.0;
    }

    // Internal
    void initShape();
    void animateShape();
    void updateSound();
    void drawShape(QPainter& p);
    void drawCursor(QPainter& p);
    double centroidX() const;
    double centroidY() const;
    ScaleMode resolvedScale() const;
    BaseMode  resolvedBase()  const;
    double    quantize(double freq, double amount) const;
    void      createBranch(double x,double y,double angle,double length,int depth);
    double mouseVelSmoothed_ = 0.0;   // smoothed mouse speed
    double mouseDistNearest_ = 999.0; // distance to nearest point
    bool   bassChordOn_=false; double bassChordVol_=0.5;
    bool   bassTremoOn_=false; double bassTremoVol_=0.5, bassTremoRate_=4.0, bassTremoDepth_=0.7;
    bool   bassDroneOn_=false; double bassDroneVol_=0.5, bassDroneBeat_=0.15;
    bool   glitchOn_=false; double glitchWet_=1.0, glitchBits_=0.5, glitchSR_=0.3, glitchDensity_=0.5;
    bool   vcs3fOn_=false; double vcs3fVol_=0.5, vcs3fRate_=0.05, vcs3fQ_=8.0;
};
