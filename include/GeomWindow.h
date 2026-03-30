#pragma once
#include <QMainWindow>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QComboBox>
#include <QLineEdit>
#include <QGroupBox>
#include <QScrollArea>
#include <QColor>
#include <vector>
#include <memory>
#include "GeomAudio.h"
#include "GeomCanvas.h"
#include "EnoAlgos.h"

// ─────────────────────────────────────────────
// Side tags for color-reactive controls
// ─────────────────────────────────────────────
enum class Side { A, B, AB };   // A=geom(green), B=mp3(red), AB=shared(blue)

struct Tagged {
    QWidget* w;
    Side     side;
    bool     isLabel = false;   // labels vs buttons/combos differ in stylesheet target
};

class GeomWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit GeomWindow(QWidget* parent=nullptr);
    ~GeomWindow();

private slots:
    void onGeomChanged(int);
    void onSidesChanged(int);
    void onFreqModeChanged(int);
    void onFreqChanged(int);
    void onSequenceChanged();
    void onFreqMvelChanged(int);
    void onOscChanged(int);
    void onFilterTypeChanged(int);
    void onScaleChanged(int);
    void onBaseModeChanged(int);
    void onMouseModeChanged(int);
    void onQChanged(int);
    void onGainChanged(int);
    void onChaosChanged(int);
    void onDelayToggle();
    void onReverbToggle();
    void onEnergyToggle();
    void onRandomToggle();
    void onFreezeToggle();
    void onSoftToggle();
    void onStopAll();
    void onFaderChanged(int pos);
    void onMicrocosmToggle();
    void onVCS3Toggle();
    void onReflectionToggle();
    void onObliqueDrawCard();
    void onBandBoundsChanged();
    void onSlicerBPMChanged(int v);
    void onRestart();
    void onScrollToTop();
    void onScrollToFilter();
    void onScrollToMp3();
    void onArpToggle();
    void onArpBpmChanged(double v);
    void onArpScaleChanged(int idx);
    void onAdsr(double a,double d,double s,double r);
    void onAddFile();
    void onSamplePlay();
    void onSamplePause();
    void onSampleStop();
    void onSampleTick();   // countdown timer

private:
    void     buildUI();
    QWidget* buildControlPanel();
    QPushButton* makeBtn(const QString& t, bool chk=true);
    QSlider*     makeSlider(int lo,int hi,int v,Qt::Orientation o=Qt::Horizontal);

    // Register a widget for color reactivity
    void tag(QWidget* w, Side s, bool isLabel=false) {
        tagged_.push_back({w, s, isLabel});
    }
    void updateColors(int faderPos);
    QString styleFor(Side s, int faderPos, bool isLabel, bool checked=false) const;
    static QColor colorA(int pos);   // green→yellow
    static QColor colorB(int pos);   // yellow→red
    static QColor colorAB()          { return QColor(0x44,0x99,0xff); }

    std::unique_ptr<GeomAudio> audio_;
    GeomCanvas* canvas_;
    std::vector<Tagged> tagged_;
    int faderPos_ = 0;

    // Fader display labels
    QLabel* faderLabelA_;
    QLabel* faderLabelB_;
    QLabel* faderRatioLabel_;
    QSlider* faderSlider_;

    // Geometry
    QComboBox* geomSelect_;  QSlider* sidesSlider_;
    // Frequency
    QComboBox* freqModeSelect_; QSlider* freqSlider_;
    QLineEdit* seqInput_;       QSlider* freqMvelSlider_;
    // Sound
    QComboBox* oscSelect_;
    QComboBox* filterTypeSelect_; QSlider* qSlider_;
    QComboBox* scaleSelect_;      QComboBox* baseModeSelect_;
    QComboBox* mouseModeSelect_;
    QSlider*   gainSlider_;       QSlider* chaosSlider_;
    // FX
    QPushButton* delayBtn_;   QSlider* delayMixSlider_;
    QPushButton* reverbBtn_;  QSlider* reverbMixSlider_;
    // View / behaviour
    QPushButton* energyBtn_, *randomBtn_, *freezeBtn_, *softBtn_;
    // Stop
    QPushButton* stopAllBtn_;
    // Eno
    QPushButton* microcosmBtn_;  QSlider* microcosmWetSlider_;
    QSlider*     fxMasterWetSlider_;
    QPushButton* vcs3Btn_;       QSlider* vcs3VolSlider_;
    QPushButton* reflectionBtn_; QSlider* reflectionVolSlider_;
    QPushButton* obliqueBtn_;    QLabel* obliqueCardLabel_;
    // Freq +/- buttons
    QPushButton* freqMinusBtn_, *freqPlusBtn_;
    QLabel*      freqHzLabel_;
    // Bass voices
    QPushButton* bassChordBtn_, *bassTremoBtn_, *bassDroneBtn_;
    QSlider*     bassChordVolSl_, *bassTremoVolSl_, *bassDroneVolSl_;
    QSlider*     bassTremoRateSl_, *bassTremoDepthSl_, *bassDroneBeatSl_;
    // Glitch
    QPushButton* glitchBtn_;
    QSlider*     glitchWetSl_, *glitchBitsSl_, *glitchSRSl_, *glitchDensSl_;
    // VCS3 II
    QPushButton* vcs3fBtn_;
    QSlider*     vcs3fVolSl_, *vcs3fRateSl_, *vcs3fQSl_;
    QLabel*      bandInfoLabel_;
    // Slicer widgets
    QPushButton* slicerBtn_;
    QSlider*     slicerBPMSlider_;
    QLabel*      slicerBPMLabel_;
    QComboBox*   slicerDivSelect_;
    QComboBox*   slicerShapeSelect_;
    QSlider*     slicerDutySlider_;
    QSlider*     slicerWetSlider_;
    QSlider*     slicerSwingSlider_;
    QLabel*      slicerPeriodLabel_;
    QSlider*     ultraBassTopSlider_, *bassTopSlider_, *midTopSlider_;
    // Sample
    QPushButton* addFileBtn_;
    QPushButton* samplePlayBtn_, *samplePauseBtn_, *sampleStopBtn_;
    QLabel*      sampleLabel_;   QSlider* sampleVolSlider_;
    QLabel*      countdownLabel_;
    QTimer*      sampleTimer_;   // 500ms ticker for countdown

    ObliqueStrategies oblique_;
    // Section anchors (widgets to scroll to)
    QWidget*     sectionFilter_=nullptr;
    QWidget*     sectionMp3_=nullptr;
    QScrollArea* scroll_=nullptr;
    // Arp
    QPushButton* arpBtn_=nullptr;
    QComboBox*   arpScaleSelect_=nullptr;
    // ADSR
    // Nav
    QPushButton* restartBtn_=nullptr;
};
