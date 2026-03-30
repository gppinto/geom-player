#include "GeomWindow.h"
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSplitter>
#include <QFileDialog>
#include <QFileInfo>
#include <QDoubleSpinBox>
#include <QTimer>
#include <QScrollBar>
#include <QMessageBox>
#include <QPainter>
#include <algorithm>
#include <cmath>

// ─────────────────────────────────────────────
// Base stylesheet — colour is overlaid per-widget dynamically
// ─────────────────────────────────────────────
static const char* BASE_STYLE = R"(
QMainWindow,QWidget{background:#060606;color:#cccccc;font-family:monospace;font-size:11px;}
QComboBox,QLineEdit{background:#0d0d0d;color:#888;border:1px solid #222;padding:1px 3px;}
QComboBox:focus,QLineEdit:focus{border-color:#444;}
QSlider::groove:horizontal{background:#111;height:4px;border-radius:2px;}
QSlider::handle:horizontal{background:#555;width:10px;height:10px;margin:-3px 0;border-radius:5px;}
QPushButton{background:#0a0a0a;color:#666;border:1px solid #222;padding:3px 8px;min-width:38px;}
QPushButton:checked{border-width:1px;}
QPushButton#stopAll{background:#150000;color:#cc3333;border:1px solid #330000;font-weight:bold;}
QPushButton#stopAll:hover{background:#200000;}
QGroupBox{border:1px solid #1a1a1a;margin-top:8px;padding:4px;}
QGroupBox::title{subcontrol-origin:margin;left:6px;padding:0 3px;color:#333;}
QScrollBar:vertical{background:#050505;width:6px;}
QScrollBar::handle:vertical{background:#1a1a1a;border-radius:3px;}
)";

// ─────────────────────────────────────────────
// Color helpers (static)
// ─────────────────────────────────────────────
// A: full GREEN at 0 → YELLOW at 100
QColor GeomWindow::colorA(int pos) {
    int r = (int)(255.0 * pos / 100.0);
    r = std::clamp(r, 0, 255);
    return QColor(r, 255, 0);
}
// B: YELLOW at 0 → full RED at 100
QColor GeomWindow::colorB(int pos) {
    int g = (int)(255.0 * (1.0 - pos / 100.0));
    g = std::clamp(g, 0, 255);
    return QColor(255, g, 0);
}

QString GeomWindow::styleFor(Side s, int pos, bool isLabel, bool checked) const {
    QColor c;
    switch(s) {
        case Side::A:  c = colorA(pos); break;
        case Side::B:  c = colorB(pos); break;
        case Side::AB: c = colorAB();   break;
    }
    QString hex = c.name();

    if (isLabel) {
        return QString("color:%1; font-size:10px;").arg(hex);
    }
    // Button / combo: tint border and text
    QString bg = checked ? QString("background:%1;color:#000;").arg(hex)
                         : QString("background:#0a0a0a;color:%1;").arg(hex);
    return QString("%1 border:1px solid %2;").arg(bg, hex);
}

void GeomWindow::updateColors(int pos) {
    for (auto& t : tagged_) {
        bool chk = false;
        if (auto* btn = qobject_cast<QPushButton*>(t.w)) chk = btn->isChecked();
        t.w->setStyleSheet(styleFor(t.side, pos, t.isLabel, chk));
    }
    // Update fader labels
    faderLabelA_->setStyleSheet(QString("color:%1;font-weight:bold;font-size:13px;").arg(colorA(pos).name()));
    faderLabelB_->setStyleSheet(QString("color:%1;font-weight:bold;font-size:13px;").arg(colorB(pos).name()));

    // Ratio text
    double gA = pos <= 50 ? 100.0 : (100-pos)*2.0;
    double gB = pos >= 50 ? 100.0 : pos*2.0;
    faderRatioLabel_->setText(
        QString("<span style='color:%1'>A %2%</span>  ·  <span style='color:%3'>B %4%</span>")
        .arg(colorA(pos).name()).arg((int)gA)
        .arg(colorB(pos).name()).arg((int)gB)
    );

    // Fader slider handle gradient via stylesheet
    faderSlider_->setStyleSheet(
        QString("QSlider::groove:horizontal{background:qlineargradient("
                "x1:0,y1:0,x2:1,y2:0,stop:0 %1,stop:0.5 #ffff00,stop:1 %2);"
                "height:8px;border-radius:4px;}"
                "QSlider::handle:horizontal{background:#fff;width:14px;height:14px;"
                "margin:-3px 0;border-radius:7px;border:2px solid #333;}")
        .arg(colorA(0).name(), colorB(100).name())
    );
}

// ─────────────────────────────────────────────
// Constructor
// ─────────────────────────────────────────────
QPushButton* GeomWindow::makeBtn(const QString& t, bool chk){
    auto* b=new QPushButton(t); b->setCheckable(chk); return b;
}
QSlider* GeomWindow::makeSlider(int lo,int hi,int v,Qt::Orientation o){
    auto* s=new QSlider(o); s->setRange(lo,hi); s->setValue(v); return s;
}

GeomWindow::GeomWindow(QWidget* parent):QMainWindow(parent){
    setWindowTitle("G-OM  |  Geometry Sound Player");
    resize(1300,740);
    setStyleSheet(BASE_STYLE);
    audio_=std::make_unique<GeomAudio>();
    if(!audio_->init(44100))
        QMessageBox::critical(this,"ALSA","Cannot open audio device.");
    buildUI();
    updateColors(0);
}
GeomWindow::~GeomWindow(){ if(audio_) audio_->shutdown(); }

void GeomWindow::buildUI(){
    auto* spl=new QSplitter(Qt::Horizontal,this);
    spl->setHandleWidth(1);
    scroll_=new QScrollArea;
    scroll_->setWidget(buildControlPanel());
    scroll_->setWidgetResizable(true);
    scroll_->setMinimumWidth(380);
    scroll_->setMaximumWidth(500);
    scroll_->setFrameShape(QFrame::NoFrame);
    auto* scroll=scroll_;
    canvas_=new GeomCanvas(audio_.get(),this);
    spl->addWidget(scroll);
    spl->addWidget(canvas_);
    spl->setStretchFactor(1,1);
    setCentralWidget(spl);
}

// Tiny helper: label with tag
QLabel* taggedLabel(const QString& t) { return new QLabel(t); }

QWidget* GeomWindow::buildControlPanel(){
    auto* w=new QWidget;
    auto* vb=new QVBoxLayout(w);
    vb->setSpacing(4); vb->setContentsMargins(6,6,6,6);

    // Helper: add a labelled row and register side
    auto addLbl=[&](const QString& t, Side s) -> QLabel* {
        auto* l=new QLabel(t); vb->addWidget(l); tag(l,s,true); return l;
    };
    auto addRow=[&](QWidget* a,QWidget* b){
        auto* h=new QHBoxLayout; h->addWidget(a); if(b) h->addWidget(b);
        vb->addLayout(h);
    };
    auto addW=[&](QWidget* a, Side s){
        vb->addWidget(a); tag(a,s);
    };

    // ════════════════════════════════════════════════════
    // A / B  F A D E R
    // ════════════════════════════════════════════════════
    auto* fadeBox=new QGroupBox;
    auto* fadeL  =new QVBoxLayout(fadeBox); fadeL->setSpacing(3);

    // Top row: A label | slider | B label
    faderLabelA_=new QLabel("A"); faderLabelA_->setAlignment(Qt::AlignRight|Qt::AlignVCenter);
    faderLabelB_=new QLabel("B"); faderLabelB_->setAlignment(Qt::AlignLeft|Qt::AlignVCenter);
    faderSlider_=new QSlider(Qt::Horizontal);
    faderSlider_->setRange(0,100); faderSlider_->setValue(0);
    faderSlider_->setToolTip("A/B crossfader\nLeft = full generated oscillators (A)\n"
                              "Right = full MP3 sample player (B)\n"
                              "Centre = both at 100% simultaneously");

    auto* frow=new QHBoxLayout;
    frow->addWidget(faderLabelA_,1); frow->addWidget(faderSlider_,8); frow->addWidget(faderLabelB_,1);
    fadeL->addLayout(frow);

    faderRatioLabel_=new QLabel; faderRatioLabel_->setAlignment(Qt::AlignCenter);
    faderRatioLabel_->setTextFormat(Qt::RichText);
    fadeL->addWidget(faderRatioLabel_);

    // Legend row
    auto* legRow=new QHBoxLayout;
    auto* legA=new QLabel("OSCILLATORS"); legA->setAlignment(Qt::AlignCenter);
    auto* legB=new QLabel("MP3 PLAYER");  legB->setAlignment(Qt::AlignCenter);
    auto* legAB=new QLabel("FILTER/FX");  legAB->setAlignment(Qt::AlignCenter);
    legAB->setStyleSheet(QString("color:%1;font-size:9px;").arg(colorAB().name()));
    legRow->addWidget(legA); legRow->addWidget(legAB); legRow->addWidget(legB);
    fadeL->addLayout(legRow);
    tag(legA,Side::A,true); tag(legB,Side::B,true);

    vb->addWidget(fadeBox);

    // ════════════════════════════════════════════════════
    // A — GENERATED OSCILLATORS  (green group)
    // ════════════════════════════════════════════════════
    addLbl("── geometry ──", Side::A);
    geomSelect_=new QComboBox;
    geomSelect_->addItems({"polygon","spiral","spiral2","spiral3","fractal","circle"});
    addW(geomSelect_, Side::A);
    addLbl("sides", Side::A); sidesSlider_=makeSlider(1,64,3); addW(sidesSlider_,Side::A);

    addLbl("── frequency ──", Side::A);
    freqModeSelect_=new QComboBox; freqModeSelect_->addItems({"single","sequence"});
    addW(freqModeSelect_,Side::A);
    addLbl("── base frequency ──", Side::A);
    freqMinusBtn_=new QPushButton("−"); freqMinusBtn_->setFixedWidth(32); freqMinusBtn_->setCheckable(false);
    freqPlusBtn_ =new QPushButton("+"); freqPlusBtn_->setFixedWidth(32);  freqPlusBtn_->setCheckable(false);
    freqHzLabel_ =new QLabel("174 Hz"); freqHzLabel_->setAlignment(Qt::AlignCenter);
    freqHzLabel_->setStyleSheet("font-family:monospace;font-size:12px;font-weight:bold;");
    freqSlider_=makeSlider(10,8000,174);
    auto* freqBtnRow=new QHBoxLayout;
    freqBtnRow->addWidget(freqMinusBtn_); freqBtnRow->addWidget(freqHzLabel_,1); freqBtnRow->addWidget(freqPlusBtn_);
    tag(freqMinusBtn_,Side::A); tag(freqPlusBtn_,Side::A);
    tag(freqHzLabel_,Side::A,true); tag(freqSlider_,Side::A);
    vb->addLayout(freqBtnRow);
    vb->addWidget(freqSlider_);
    addLbl("sequence (Hz, comma-sep)", Side::A);
    seqInput_=new QLineEdit("36,180,270,432,528"); addW(seqInput_,Side::A);
    addLbl("sequence tempo (bpm)", Side::A); freqMvelSlider_=makeSlider(1,120,10); addW(freqMvelSlider_,Side::A);

    addLbl("── oscillator ──", Side::A);
    oscSelect_=new QComboBox; oscSelect_->addItems({"sine","triangle","sawtooth","square"});
    addW(oscSelect_,Side::A);

    addLbl("── base note ──", Side::A);
    baseModeSelect_=new QComboBox;
    baseModeSelect_->addItems({
        "SubBoom  20Hz (infrasound)",
        "SubRumble  28Hz",
        "UltraBass  36Hz",
        "UltraBass  40Hz",
        "Bass A1  55Hz",
        "Bass  80Hz",
        "Bass A2  110Hz",
        "Bass D3  146Hz",
        "Melodic A3  220Hz",
        "Presence  330Hz",
        "Bright A4  440Hz",
        "High  880Hz",
        "Random"
    });
    baseModeSelect_->setCurrentIndex(2);
    addW(baseModeSelect_,Side::A);

    addLbl("── behaviour ──", Side::A);
    addLbl("chaos", Side::A); chaosSlider_=makeSlider(0,100,30); addW(chaosSlider_,Side::A);
    addLbl("mouse mode (left-click to activate)", Side::A);
    mouseModeSelect_=new QComboBox;
    mouseModeSelect_->addItems({"deform  [hover: warps freq by proximity]",
        "modulate  [hover: Y=pitch sweep  X=harmonic spread]",
        "excite  [hover: velocity pushes brightness]"});
    mouseModeSelect_->setCurrentIndex(1);
    addW(mouseModeSelect_,Side::A);

    energyBtn_=makeBtn("energy viz"); energyBtn_->setChecked(true);
    randomBtn_=makeBtn("auto drift"); randomBtn_->setChecked(true);
    freezeBtn_=makeBtn("freeze");
    softBtn_  =makeBtn("snap scale");
    auto* brow=new QHBoxLayout;
    brow->addWidget(energyBtn_); brow->addWidget(randomBtn_);
    brow->addWidget(freezeBtn_); brow->addWidget(softBtn_);
    tag(energyBtn_,Side::A); tag(randomBtn_,Side::A);
    tag(freezeBtn_,Side::A); tag(softBtn_,Side::A);
    vb->addLayout(brow);

    // ════════════════════════════════════════════════════
    // AB — FILTER + FX  (blue group)
    // ════════════════════════════════════════════════════

    // anchor for scroll
    sectionFilter_=new QWidget; sectionFilter_->setFixedHeight(1);
    vb->addWidget(sectionFilter_);
    addLbl("── filter (affects A+B) ──", Side::AB);
    filterTypeSelect_=new QComboBox;
    filterTypeSelect_->addItems({"lowpass","bandpass","highpass","notch","clean (bypass)"});
    addW(filterTypeSelect_,Side::AB);
    addLbl("filter Q", Side::AB); qSlider_=makeSlider(1,200,50); addW(qSlider_,Side::AB);
    addLbl("filter dry/wet", Side::AB);
    auto* filterWetSlider=makeSlider(0,100,100);
    filterWetSlider->setToolTip("0 = fully bypassed (clean)  |  100 = full filter\n"
        "Smooth 30ms transition — no click when sweeping");
    addW(filterWetSlider,Side::AB);

    addLbl("── effects (affects A+B) ──", Side::AB);
    delayBtn_=makeBtn("delay"); delayBtn_->setChecked(false);
    delayMixSlider_=makeSlider(0,70,25);
    tag(delayBtn_,Side::AB); tag(delayMixSlider_,Side::AB);
    addRow(delayBtn_,delayMixSlider_);

    reverbBtn_=makeBtn("reverb"); reverbBtn_->setChecked(false);
    reverbMixSlider_=makeSlider(0,80,35);
    tag(reverbBtn_,Side::AB); tag(reverbMixSlider_,Side::AB);
    addRow(reverbBtn_,reverbMixSlider_);

    addLbl("── master volume ──", Side::AB);
    gainSlider_=makeSlider(0,200,5); addW(gainSlider_,Side::AB);

    // ════════════════════════════════════════════════════
    // STOP ALL
    // ════════════════════════════════════════════════════
    // ── NAVIGATION BUTTONS ──────────────────────────────
    auto* navBox=new QWidget;
    auto* navL=new QHBoxLayout(navBox); navL->setSpacing(2);
    auto* btnTop=new QPushButton("▲ Top");
    auto* btnFx =new QPushButton("◉ Filter/FX");
    auto* btnMp3=new QPushButton("◉ MP3");
    btnTop->setToolTip("Scroll to top");
    btnFx ->setToolTip("Scroll to Filter/FX section");
    btnMp3->setToolTip("Scroll to MP3 player");
    for(auto* b:{btnTop,btnFx,btnMp3}) {
        b->setStyleSheet("QPushButton{background:#050505;color:#444;border:1px solid #222;"
            "font-size:9px;padding:2px;font-family:monospace;}"
            "QPushButton:hover{color:#888;border-color:#444;}");
    }
    navL->addWidget(btnTop); navL->addWidget(btnFx); navL->addWidget(btnMp3);
    vb->addWidget(navBox);

    // ── RESTART + STOP ALL ───────────────────────────────
    restartBtn_=new QPushButton("↺  RESTART SOUND");
    restartBtn_->setStyleSheet(
        "QPushButton{background:#001a00;color:#00cc44;border:1px solid #003300;font-weight:bold;}"
        "QPushButton:hover{background:#002a00;}");
    restartBtn_->setToolTip("Re-initialise all oscillators and reset DSP state");
    vb->addWidget(restartBtn_);

    stopAllBtn_=new QPushButton("⏹  STOP ALL");
    stopAllBtn_->setObjectName("stopAll"); stopAllBtn_->setCheckable(false);
    vb->addWidget(stopAllBtn_);

    // ════════════════════════════════════════════════════
    // BRIAN ENO — independent (blue, bypass fader)
    // ════════════════════════════════════════════════════
    auto* enoBox=new QGroupBox("Brian Eno — Generative Systems");
    auto* enoL  =new QVBoxLayout(enoBox); enoL->setSpacing(4);

    auto addEnoRow=[&](const QString& nm, QPushButton*& btn, QSlider*& vol,
                        const QString& tip){
        btn=makeBtn(nm); btn->setToolTip(tip); vol=makeSlider(0,100,40);
        auto* h=new QHBoxLayout; h->addWidget(btn,3);
        h->addWidget(new QLabel("vol"),1); h->addWidget(vol,3);
        enoL->addLayout(h);
        tag(btn,Side::AB); tag(vol,Side::AB);
    };

    auto* mcLbl=new QLabel("◈  Microcosm  —  granular freeze / shimmer");
    mcLbl->setStyleSheet(QString("color:%1;font-size:10px;").arg(colorAB().name()));
    enoL->addWidget(mcLbl);
    microcosmBtn_=makeBtn("Microcosm"); microcosmBtn_->setToolTip(
        "Granular freeze: captures live audio into a buffer\n"
        "and plays back overlapping grains with Hann windowing.\n"
        "Grains are pitch-shifted ±1 semitone — shimmer texture.\n"
        "Insert effect on A+B blended signal, pre master.");
    microcosmWetSlider_=makeSlider(0,100,50);
    microcosmWetSlider_->setToolTip("Dry/wet — 0=dry, 100=full granular");
    auto* mcrow=new QHBoxLayout; mcrow->addWidget(microcosmBtn_,3);
    mcrow->addWidget(new QLabel("wet"),1); mcrow->addWidget(microcosmWetSlider_,3);
    enoL->addLayout(mcrow);
    tag(microcosmBtn_,Side::AB); tag(microcosmWetSlider_,Side::AB);
    // Microcosm detail controls
    struct McParam { const char* lbl; QSlider** sl; int def; const char* tip; };
    QSlider *mcScatter,*mcSpread,*mcDensity,*mcSizeVar;
    McParam mcParams[]={ {"scatter",&mcScatter,40,"How deep into history grains reach (0=recent, 100=3s back)"},
        {"pitch spread",&mcSpread,50,"0=unison granular pad  50=pentatonic shimmer  100=full 2-octave range"},
        {"density",&mcDensity,50,"Grain cloud density — number of simultaneous overlapping grains"},
        {"size var",&mcSizeVar,50,"Grain duration randomness (0=uniform 20ms, 100=random 20-200ms)"} };
    for(auto& mp:mcParams){
        auto* h=new QHBoxLayout;
        auto* l=new QLabel(mp.lbl); l->setFixedWidth(70);
        *mp.sl=makeSlider(0,100,mp.def); (*mp.sl)->setToolTip(mp.tip);
        tag(l,Side::AB,true); tag(*mp.sl,Side::AB);
        h->addWidget(l); h->addWidget(*mp.sl);
        enoL->addLayout(h);
    }
    connect(mcScatter, &QSlider::valueChanged,this,[this](int v){canvas_->setMicrocosmScatter(v/100.0);});
    connect(mcSpread,  &QSlider::valueChanged,this,[this](int v){canvas_->setMicrocosmSpread(v/100.0);});
    connect(mcDensity, &QSlider::valueChanged,this,[this](int v){canvas_->setMicrocosmDensity(v/100.0);});
    connect(mcSizeVar, &QSlider::valueChanged,this,[this](int v){canvas_->setMicrocosmSizeVar(v/100.0);});

    // ── Master FX dry/wet (scales ALL effects) ─────────
    auto* fxwLbl=new QLabel("↕  Master FX dry/wet  (delay + reverb + microcosm)");
    fxwLbl->setStyleSheet(QString("color:%1;font-size:10px;").arg(colorAB().name()));
    enoL->addWidget(fxwLbl);
    fxMasterWetSlider_=makeSlider(0,100,100);
    fxMasterWetSlider_->setToolTip("0 = everything dry  |  100 = full FX depth");
    tag(fxMasterWetSlider_,Side::AB);
    enoL->addWidget(fxMasterWetSlider_);

    auto* vl=new QLabel("≋  EMS VCS3  —  Another Green World (1975)");
    vl->setStyleSheet(mcLbl->styleSheet()); enoL->addWidget(vl);
    addEnoRow("VCS3",vcs3Btn_,vcs3VolSlider_,
        "Sawtooth harmonics through a slowly sweeping resonant\n"
        "bandpass filter — the core Eno ambient synth texture.");

    auto* rl=new QLabel("∿  Reflection  —  self-altering (2017)");
    rl->setStyleSheet(mcLbl->styleSheet()); enoL->addWidget(rl);
    addEnoRow("Reflection",reflectionBtn_,reflectionVolSlider_,
        "Stochastic engine that listens to itself.\n"
        "Note density feeds back to influence the next event.");

    enoL->addWidget(new QLabel("Eno base frequency (Hz)"));
    auto* enoFreqSlider=makeSlider(20,2000,174);
    tag(enoFreqSlider,Side::AB); enoL->addWidget(enoFreqSlider);

    auto* oblLbl=new QLabel("✦  Oblique Strategies  (Eno & Schmidt, 1975)");
    oblLbl->setStyleSheet(mcLbl->styleSheet()); enoL->addWidget(oblLbl);
    obliqueBtn_=new QPushButton("Draw Card"); obliqueBtn_->setCheckable(false);
    obliqueBtn_->setToolTip("Draw a card and apply its transformation.");
    tag(obliqueBtn_,Side::AB);
    enoL->addWidget(obliqueBtn_);
    obliqueCardLabel_=new QLabel("(no card drawn)");
    obliqueCardLabel_->setWordWrap(true);
    obliqueCardLabel_->setStyleSheet("color:#00cc66;font-style:italic;font-size:10px;"
                                     "padding:4px;border:1px solid #003300;");
    enoL->addWidget(obliqueCardLabel_);
    vb->addWidget(enoBox);

    // ════════════════════════════════════════════════════
    // BAND BOUNDARIES  (blue — affects analysis tools)
    // ════════════════════════════════════════════════════
    auto* bandBox=new QGroupBox("Frequency Band Boundaries");
    auto* bandL  =new QVBoxLayout(bandBox); bandL->setSpacing(3);
    auto addBandRow=[&](const QString& nm, QSlider*& sl, int lo,int hi,int v){
        auto* l=new QLabel(nm); l->setStyleSheet(QString("color:%1;font-size:10px;").arg(colorAB().name()));
        bandL->addWidget(l); sl=makeSlider(lo,hi,v); tag(sl,Side::AB); bandL->addWidget(sl);
    };
    addBandRow("ultrabass ceiling (Hz)",ultraBassTopSlider_,30,200,80);
    addBandRow("bass ceiling (Hz)",     bassTopSlider_,    80,1000,300);
    addBandRow("mid ceiling (Hz)",      midTopSlider_,    500,10000,3000);
    bandInfoLabel_=new QLabel("ultrabass 20–80  |  bass 80–300  |  mid 300–3000  |  high 3000+");
    bandInfoLabel_->setWordWrap(true);
    bandInfoLabel_->setStyleSheet(QString("color:%1;font-size:9px;").arg(colorAB().name()));
    bandL->addWidget(bandInfoLabel_);
    vb->addWidget(bandBox);

    // ════════════════════════════════════════════════════
    // B — SAMPLE PLAYER  (red group)
    // ════════════════════════════════════════════════════
    // anchor for scroll
    sectionMp3_=new QWidget; sectionMp3_->setFixedHeight(1);
    vb->addWidget(sectionMp3_);
    auto* sampBox=new QGroupBox("B  —  Sample Player (mp3 / wav)");
    auto* sampL  =new QVBoxLayout(sampBox); sampL->setSpacing(3);
    addFileBtn_=new QPushButton("+ Add File (mp3/wav/flac)");
    sampleLabel_=new QLabel("no file loaded"); sampleLabel_->setWordWrap(true);
    samplePlayBtn_ =makeBtn("▶ play",  false);
    samplePauseBtn_=makeBtn("⏸ pause", false);
    sampleStopBtn_ =makeBtn("⏹ stop",  false);
    sampleVolSlider_=makeSlider(0,150,100);
    auto* prow=new QHBoxLayout;
    prow->addWidget(samplePlayBtn_); prow->addWidget(samplePauseBtn_);
    prow->addWidget(sampleStopBtn_);
    tag(addFileBtn_,Side::B); tag(sampleLabel_,Side::B,true);
    tag(samplePlayBtn_,Side::B); tag(samplePauseBtn_,Side::B);
    tag(sampleStopBtn_,Side::B); tag(sampleVolSlider_,Side::B);
    countdownLabel_=new QLabel("--:-- / --:--");
    countdownLabel_->setAlignment(Qt::AlignCenter);
    countdownLabel_->setStyleSheet("font-family:monospace;font-size:12px;letter-spacing:1px;");
    tag(countdownLabel_,Side::B,true);
    sampL->addWidget(addFileBtn_); sampL->addWidget(sampleLabel_);
    sampL->addWidget(countdownLabel_);
    sampL->addLayout(prow);
    sampL->addWidget(new QLabel("file volume")); sampL->addWidget(sampleVolSlider_);
    auto* sampBLbl=new QLabel("B volume tracks fader position");
    sampBLbl->setStyleSheet("color:#333;font-size:9px;"); sampL->addWidget(sampBLbl);
    vb->addWidget(sampBox);

    vb->addStretch();

    // ── Connections ───────────────────────────────────────────
    connect(faderSlider_,   &QSlider::valueChanged,  this, &GeomWindow::onFaderChanged);
    connect(geomSelect_,    QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onGeomChanged);
    connect(sidesSlider_,   &QSlider::valueChanged,  this,&GeomWindow::onSidesChanged);
    connect(freqSlider_,    &QSlider::valueChanged,  this,[this](int v){
        freqHzLabel_->setText(QString("%1 Hz").arg(v));
        canvas_->setFilterFreqTarget(v); });
    connect(freqMinusBtn_, &QPushButton::clicked, this,[this](){
        int v=std::max(10,freqSlider_->value()-2); freqSlider_->setValue(v); });
    connect(freqPlusBtn_,  &QPushButton::clicked, this,[this](){
        int v=std::min(8000,freqSlider_->value()+2); freqSlider_->setValue(v); });
    connect(freqModeSelect_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onFreqModeChanged);
    connect(seqInput_,      &QLineEdit::textChanged, this,&GeomWindow::onSequenceChanged);
    connect(freqMvelSlider_,&QSlider::valueChanged,  this,&GeomWindow::onFreqMvelChanged);
    connect(oscSelect_,     QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onOscChanged);
    connect(filterTypeSelect_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onFilterTypeChanged);
    connect(baseModeSelect_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onBaseModeChanged);
    connect(mouseModeSelect_,QOverload<int>::of(&QComboBox::currentIndexChanged),this,&GeomWindow::onMouseModeChanged);
    connect(qSlider_,       &QSlider::valueChanged,  this,&GeomWindow::onQChanged);
    connect(filterWetSlider,&QSlider::valueChanged,  this,[this](int v){ canvas_->setFilterWet(v/100.0); });
    connect(gainSlider_,    &QSlider::valueChanged,  this,&GeomWindow::onGainChanged);
    connect(chaosSlider_,   &QSlider::valueChanged,  this,&GeomWindow::onChaosChanged);
    connect(delayBtn_,      &QPushButton::clicked,   this,&GeomWindow::onDelayToggle);
    connect(delayMixSlider_,&QSlider::valueChanged,  this,[this](int v){canvas_->setDelayMix(v/100.0);});
    connect(reverbBtn_,     &QPushButton::clicked,   this,&GeomWindow::onReverbToggle);
    connect(reverbMixSlider_,&QSlider::valueChanged, this,[this](int v){canvas_->setReverbMix(v/100.0);});
    connect(energyBtn_,     &QPushButton::clicked,   this,&GeomWindow::onEnergyToggle);
    connect(randomBtn_,     &QPushButton::clicked,   this,&GeomWindow::onRandomToggle);
    connect(freezeBtn_,     &QPushButton::clicked,   this,&GeomWindow::onFreezeToggle);
    connect(softBtn_,       &QPushButton::clicked,   this,&GeomWindow::onSoftToggle);
    connect(stopAllBtn_,    &QPushButton::clicked,   this,&GeomWindow::onStopAll);
    connect(microcosmBtn_,  &QPushButton::clicked,   this,&GeomWindow::onMicrocosmToggle);
    connect(microcosmWetSlider_,&QSlider::valueChanged,this,[this](int v){canvas_->setMicrocosmWet(v/100.0); updateColors(faderPos_);});
    connect(fxMasterWetSlider_,&QSlider::valueChanged,this,[this](int v){canvas_->setFxMasterWet(v/100.0);});
    connect(vcs3Btn_,       &QPushButton::clicked,   this,&GeomWindow::onVCS3Toggle);
    connect(reflectionBtn_, &QPushButton::clicked,   this,&GeomWindow::onReflectionToggle);
    connect(obliqueBtn_,    &QPushButton::clicked,   this,&GeomWindow::onObliqueDrawCard);
    connect(enoFreqSlider,  &QSlider::valueChanged,  this,[this](int v){canvas_->setEnoBaseFreq(v);});
    connect(vcs3VolSlider_,      &QSlider::valueChanged,this,[this](int v){canvas_->setVCS3Vol(v/100.0);});
    connect(reflectionVolSlider_,&QSlider::valueChanged,this,[this](int v){canvas_->setReflectionVol(v/100.0);});
    connect(ultraBassTopSlider_, &QSlider::valueChanged,this,&GeomWindow::onBandBoundsChanged);
    connect(bassTopSlider_,      &QSlider::valueChanged,this,&GeomWindow::onBandBoundsChanged);
    connect(midTopSlider_,       &QSlider::valueChanged,this,&GeomWindow::onBandBoundsChanged);
    connect(addFileBtn_,    &QPushButton::clicked,   this,&GeomWindow::onAddFile);
    connect(samplePlayBtn_, &QPushButton::clicked,   this,&GeomWindow::onSamplePlay);
    connect(samplePauseBtn_,&QPushButton::clicked,   this,&GeomWindow::onSamplePause);
    connect(sampleStopBtn_, &QPushButton::clicked,   this,&GeomWindow::onSampleStop);
    // Arp connections
    // ADSR
    // Navigation
    connect(btnTop, &QPushButton::clicked, this, &GeomWindow::onScrollToTop);
    connect(btnFx,  &QPushButton::clicked, this, &GeomWindow::onScrollToFilter);
    connect(btnMp3, &QPushButton::clicked, this, &GeomWindow::onScrollToMp3);
    connect(restartBtn_,&QPushButton::clicked, this, &GeomWindow::onRestart);

    // Sample countdown timer — updates every 500ms
    sampleTimer_=new QTimer(this);
    sampleTimer_->setInterval(500);
    connect(sampleTimer_,&QTimer::timeout,this,&GeomWindow::onSampleTick);
    sampleTimer_->start();

    connect(sampleVolSlider_,&QSlider::valueChanged, this,[this](int v){
        canvas_->setSampleVolume(v/100.0); audio_->setSampleVolume(v/100.0f);
    });

    return w;
}

// ── Fader slot ────────────────────────────────────────────────
void GeomWindow::onFaderChanged(int pos) {
    faderPos_ = pos;
    // Volume law: both at 100% at center (pos=50)
    canvas_->setFaderPos(pos);
    updateColors(pos);
    // Re-apply checked state colours for toggles
    // (updateColors already does this via styleFor)
}

// ── Geometry ─────────────────────────────────────────────────
void GeomWindow::onGeomChanged(int i){
    static const GeomMode m[]={GeomMode::Polygon,GeomMode::Spiral,GeomMode::Spiral2,
                                GeomMode::Spiral3,GeomMode::Fractal,GeomMode::Circle};
    canvas_->setGeomMode(m[i]);
}
void GeomWindow::onSidesChanged(int v)    { canvas_->setSides(v); }
void GeomWindow::onFreqModeChanged(int i) { canvas_->setFreqMode(i==0?FreqMode::Single:FreqMode::Sequence); }
void GeomWindow::onFreqChanged(int v)     { canvas_->setFilterFreqTarget(v); }
void GeomWindow::onSequenceChanged(){
    auto parts=seqInput_->text().split(",",Qt::SkipEmptyParts);
    std::vector<double> freqs;
    for(auto&s:parts){bool ok;double v=s.trimmed().toDouble(&ok);if(ok&&v>0)freqs.push_back(v);}
    canvas_->setSequenceFreqs(freqs);
}
void GeomWindow::onFreqMvelChanged(int v) { canvas_->setFreqMvel(v); }
void GeomWindow::onOscChanged(int i){
    static const OscType t[]={OscType::Sine,OscType::Triangle,OscType::Sawtooth,OscType::Square};
    canvas_->setOscType(t[i]);
}
void GeomWindow::onFilterTypeChanged(int i){
    static const FilterType t[]={FilterType::Lowpass,FilterType::Bandpass,
        FilterType::Highpass,FilterType::Notch,FilterType::Clean};
    canvas_->setFilterType(t[i]);
}
void GeomWindow::onScaleChanged(int i){
    static const ScaleMode m[]={ScaleMode::PentatonicMajor,ScaleMode::PentatonicMinor,
        ScaleMode::HarmonicMinor,ScaleMode::MelodicMinor,ScaleMode::Major,ScaleMode::Minor,
        ScaleMode::Dorian,ScaleMode::Phrygian,ScaleMode::Lydian,ScaleMode::Mixolydian,
        ScaleMode::WholeTone,ScaleMode::Chromatic,ScaleMode::Dodecaphonic,ScaleMode::Random};
    canvas_->setScaleMode(m[i]);
}
void GeomWindow::onBaseModeChanged(int i){
    static const BaseMode m[]={
        BaseMode::SubBoom, BaseMode::SubRumble,
        BaseMode::UltraBass1, BaseMode::UltraBass2,
        BaseMode::Bass1, BaseMode::Bass2, BaseMode::Bass3, BaseMode::Bass4,
        BaseMode::Melodic, BaseMode::Presence,
        BaseMode::Bright, BaseMode::High, BaseMode::Random
    };
    if(i>=0&&i<13) canvas_->setBaseMode(m[i]);
}
void GeomWindow::onMouseModeChanged(int i){
    static const MouseMode m[]={MouseMode::Deform,MouseMode::Modulate,MouseMode::Excite};
    canvas_->setMouseMode(m[i]);
}
void GeomWindow::onQChanged(int v)    { canvas_->setFilterQ(v/10.0); }
void GeomWindow::onGainChanged(int v) { canvas_->setMasterGain(v/1000.0); }
void GeomWindow::onChaosChanged(int v){ canvas_->setChaos(v/100.0); }
void GeomWindow::onDelayToggle()      { canvas_->setDelayOn(delayBtn_->isChecked());  updateColors(faderPos_); }
void GeomWindow::onReverbToggle()     { canvas_->setReverbOn(reverbBtn_->isChecked()); updateColors(faderPos_); }
void GeomWindow::onEnergyToggle()     { canvas_->setEnergyMode(energyBtn_->isChecked()); updateColors(faderPos_); }
void GeomWindow::onRandomToggle()     { canvas_->setRandomMode(randomBtn_->isChecked()); updateColors(faderPos_); }
void GeomWindow::onFreezeToggle()     { canvas_->setFrozen(freezeBtn_->isChecked());   updateColors(faderPos_); }
void GeomWindow::onSoftToggle()       { canvas_->setSoftMode(softBtn_->isChecked());   updateColors(faderPos_); }

void GeomWindow::onStopAll(){
    audio_->stopAll(); audio_->sampleStop();
    microcosmBtn_->setChecked(false);  canvas_->setMicrocosmOn(false);
    vcs3Btn_->setChecked(false);       canvas_->setVCS3On(false);
    reflectionBtn_->setChecked(false); canvas_->setReflectionOn(false);
    updateColors(faderPos_);
}
void GeomWindow::onMicrocosmToggle()  { canvas_->setMicrocosmOn(microcosmBtn_->isChecked()); updateColors(faderPos_); }
void GeomWindow::onVCS3Toggle()       { canvas_->setVCS3On(vcs3Btn_->isChecked());            updateColors(faderPos_); }
void GeomWindow::onReflectionToggle() { canvas_->setReflectionOn(reflectionBtn_->isChecked());updateColors(faderPos_); }

void GeomWindow::onBandBoundsChanged(){
    int ub=ultraBassTopSlider_->value();
    int b =std::max(bassTopSlider_->value(),ub+20);
    int m =std::max(midTopSlider_->value(), b+100);
    bassTopSlider_->blockSignals(true); bassTopSlider_->setValue(b); bassTopSlider_->blockSignals(false);
    midTopSlider_->blockSignals(true);  midTopSlider_->setValue(m);  midTopSlider_->blockSignals(false);
    bandInfoLabel_->setText(
        QString("ultrabass 20–%1 Hz  |  bass %1–%2 Hz  |  mid %2–%3 Hz  |  high %3+ Hz")
        .arg(ub).arg(b).arg(m));
}

void GeomWindow::onObliqueDrawCard(){
    const ObliqueCard& card=oblique_.draw();
    obliqueCardLabel_->setText("\""+QString::fromStdString(card.text)+"\"");
    using A=ObliqueCard::Action;
    switch(card.action){
        case A::Silence:         audio_->stopAll(); break;
        case A::MaxChaos:        chaosSlider_->setValue(95); onChaosChanged(95); break;
        case A::ZeroChaos:       chaosSlider_->setValue(0);  onChaosChanged(0);  break;
        case A::Simplify:        sidesSlider_->setValue(1);  onSidesChanged(1);  break;
        case A::AddHarmonic:     { int s=std::min(sidesSlider_->value()*2,32);
                                   sidesSlider_->setValue(s); onSidesChanged(s); break; }
        case A::ScaleChange:     scaleSelect_->setCurrentIndex(13); break;
        case A::SlowDown:        freqMvelSlider_->setValue(2);  onFreqMvelChanged(2);  break;
        case A::SpeedUp:         freqMvelSlider_->setValue(80); onFreqMvelChanged(80); break;
        case A::Freeze:          freezeBtn_->setChecked(!freezeBtn_->isChecked()); onFreezeToggle(); break;
        case A::RemoveAmbiguity: softBtn_->setChecked(true); onSoftToggle();
                                 scaleSelect_->setCurrentIndex(4); onScaleChanged(4); break;
        case A::OnlyOne:         sidesSlider_->setValue(1); onSidesChanged(1);
                                 chaosSlider_->setValue(0); onChaosChanged(0); break;
        case A::UseError:        chaosSlider_->setValue(80); onChaosChanged(80);
                                 filterTypeSelect_->setCurrentIndex(1); onFilterTypeChanged(1); break;
        case A::Transpose:       { int nv=std::clamp((int)(freqSlider_->value()*std::pow(2.0,card.param/12.0)),10,8000);
                                   freqSlider_->setValue(nv); onFreqChanged(nv); break; }
        case A::ScaleMinor:      scaleSelect_->setCurrentIndex(5); onScaleChanged(5); break; // minor
        case A::ScalePentatonic: scaleSelect_->setCurrentIndex(1); onScaleChanged(1); break; // pent minor
        default: break;
    }
}

void GeomWindow::onAddFile(){
    QString path=QFileDialog::getOpenFileName(this,"Open Audio","",
        "Audio (*.mp3 *.wav *.flac *.ogg *.aiff);;All (*)");
    if(path.isEmpty()) return;
    if(audio_->loadSample(path.toStdString())){
        sampleLabel_->setText(QFileInfo(path).fileName());
        // Move fader slightly toward B to give it some presence
        if(faderSlider_->value()==0) faderSlider_->setValue(20);
    } else {
        sampleLabel_->setText("load failed");
    }
    updateColors(faderPos_);
}
void GeomWindow::onSamplePlay()  { audio_->samplePlay();  updateColors(faderPos_); }
void GeomWindow::onSamplePause() { audio_->samplePause(); updateColors(faderPos_); }
void GeomWindow::onSampleStop()  { audio_->sampleStop();  updateColors(faderPos_); }

// ── New slots ──────────────────────────────────────────────────

void GeomWindow::onRestart() {
    // Reinit audio engine — clears all oscillators/ADSR state
    audio_->stopAll();
    audio_->sampleStop();
    // Re-push a fresh snapshot to start oscillators again
    canvas_->rebuild();
    // Re-enable things that might have been stopped
    microcosmBtn_->setChecked(false); canvas_->setMicrocosmOn(false);
    if (microcosmBtn_) { microcosmBtn_->setChecked(false); canvas_->setMicrocosmOn(false); }
    vcs3Btn_->setChecked(false);       canvas_->setVCS3On(false);
    reflectionBtn_->setChecked(false); canvas_->setReflectionOn(false);
    updateColors(faderPos_);
}

void GeomWindow::onScrollToTop() {
    if (scroll_) scroll_->verticalScrollBar()->setValue(0);
}

void GeomWindow::onScrollToFilter() {
    if (scroll_ && sectionFilter_)
        scroll_->ensureWidgetVisible(sectionFilter_, 0, 10);
}

void GeomWindow::onScrollToMp3() {
    if (scroll_ && sectionMp3_)
        scroll_->ensureWidgetVisible(sectionMp3_, 0, 10);
}


    static const ScaleMode m[]={ScaleMode::PentatonicMajor,ScaleMode::PentatonicMinor,
        ScaleMode::HarmonicMinor,ScaleMode::MelodicMinor,ScaleMode::Major,ScaleMode::Minor,
        ScaleMode::Dorian,ScaleMode::Phrygian,ScaleMode::Lydian,ScaleMode::Mixolydian,
        ScaleMode::WholeTone,ScaleMode::Chromatic,ScaleMode::Dodecaphonic,ScaleMode::Random};

void GeomWindow::onAdsr(double a, double d, double s, double r) {
    canvas_->setAdsr(a, d, s, r);
}

void GeomWindow::onSampleTick() {
    float pos = audio_->getSamplePosition();
    float dur = audio_->getSampleDuration();

    auto fmt = [](float s) -> QString {
        int total = (int)s;
        int h = total / 3600;
        int m = (total % 3600) / 60;
        int sec = total % 60;
        if (h > 0)
            return QString("%1:%2:%3")
                .arg(h).arg(m,2,10,QChar('0')).arg(sec,2,10,QChar('0'));
        return QString("%1:%2")
            .arg(m,2,10,QChar('0')).arg(sec,2,10,QChar('0'));
    };

    if (dur <= 0.f) {
        countdownLabel_->setText("--:-- / --:--");
        return;
    }

    float remaining = dur - pos;
    QString txt = fmt(pos) + "  /  -" + fmt(remaining);
    countdownLabel_->setText(txt);

    // Progress bar via colour: green early → amber → red near end
    float pct = pos / dur;
    int r = (int)(255 * std::min(pct * 2.f, 1.f));
    int g = (int)(255 * std::min((1.f - pct) * 2.f, 1.f));
    countdownLabel_->setStyleSheet(
        QString("font-family:monospace;font-size:12px;letter-spacing:1px;color:rgb(%1,%2,0);")
        .arg(r).arg(g));
}

void GeomWindow::onSlicerBPMChanged(int v) {
    canvas_->setSlicerBPM(v);
    slicerBPMLabel_->setText(QString("%1 BPM").arg(v));
    // Show period in ms for current division
    static const int divs[]={4,8,16,32};
    int di=slicerDivSelect_->currentIndex();
    int div=divs[di];
    double beatSec=60.0/v;
    double periodMs=(beatSec*4.0/div)*1000.0;
    slicerPeriodLabel_->setText(
        QString("slice every %1 ms  (%2 Hz)")
        .arg((int)periodMs)
        .arg(1000.0/periodMs, 0,'f',1)
    );
}
