#include "GeomCanvas.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <cmath>
#include <algorithm>
#include <random>

static std::mt19937 rng{std::random_device{}()};
static double rnd() { return std::uniform_real_distribution<double>(-1.0,1.0)(rng); }

GeomCanvas::GeomCanvas(GeomAudio* audio, QWidget* parent)
    : QWidget(parent), audio_(audio) {
    setMouseTracking(true);
    setMinimumSize(400,300);
    setAttribute(Qt::WA_OpaquePaintEvent);
    // Prevent Qt from intercepting right-click for context menus
    setContextMenuPolicy(Qt::PreventContextMenu);
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &GeomCanvas::tick);
    timer_->start(16);
    rebuild();
}

// ── Shape init (mirrors JS initShape) ────────────────────────
void GeomCanvas::initShape() {
    shape_.clear();
    double cx=width()/2.0, cy=height()/2.0;
    double maxR=std::min(width(),height())*0.35;

    if (geomMode_==GeomMode::Fractal) {
        int maxDepth = sides_>4?3:(sides_>2?4:5);
        std::function<void(double,double,double,double,int)> branch =
            [&](double x,double y,double angle,double len,int depth){
            if(depth<=0) return;
            double nx=x+std::cos(angle)*len, ny=y+std::sin(angle)*len;
            ShapePoint p; p.x=nx; p.y=ny; p.startX=x; p.startY=y;
            p.depth=depth; p.branchAngle=angle;
            shape_.push_back(p);
            double spread=1.5*(0.5+chaos_);
            for(int i=0;i<sides_;i++){
                double na=angle-(spread/2)+(i*spread/std::max(sides_-1,1));
                branch(nx,ny,na,len*0.6,depth-1);
            }
        };
        branch(cx,height()*0.7,-M_PI/2,120,maxDepth);
        return;
    }
    for(int i=0;i<sides_;i++){
        double r=maxR, a=i*M_PI*2/sides_;
        if(geomMode_==GeomMode::Spiral)  { r=(maxR*0.2)+(maxR*0.8*(i/(double)sides_)); a=i*(M_PI*4)/sides_; }
        if(geomMode_==GeomMode::Spiral2) { r=maxR*i/(double)sides_; a=i*(M_PI*4)/sides_; }
        if(geomMode_==GeomMode::Spiral3) { r=maxR*i/(double)sides_; a=-i*(M_PI*4)/sides_; }
        ShapePoint p;
        p.x=cx+std::cos(a)*r; p.y=cy+std::sin(a)*r;
        p.phase=rnd()*M_PI; p.originalR=r;
        shape_.push_back(p);
    }
}


// ── Smooth vertex add/remove (no restart) ────────────────────
void GeomCanvas::setSidesSmooth(int newSides) {
    newSides = std::max(1, std::min(newSides, 720));
    if (newSides == sides_) return;

    // For fractal mode, always full rebuild (topology changes)
    if (geomMode_ == GeomMode::Fractal) { sides_=newSides; rebuild(); return; }

    double cx=width()/2.0, cy=height()/2.0;
    double maxR=std::min(width(),height())*0.35;
    int oldSides = sides_;
    sides_ = newSides;

    if (newSides > oldSides) {
        // ADD vertices — insert new points between existing ones
        for (int i=oldSides; i<newSides; i++) {
            double r=maxR, a=i*M_PI*2/newSides;
            if(geomMode_==GeomMode::Spiral)  { r=(maxR*0.2)+(maxR*0.8*(i/(double)newSides)); a=i*(M_PI*4)/newSides; }
            if(geomMode_==GeomMode::Spiral2) { r=maxR*i/(double)newSides; a=i*(M_PI*4)/newSides; }
            if(geomMode_==GeomMode::Spiral3) { r=maxR*i/(double)newSides; a=-i*(M_PI*4)/newSides; }
            ShapePoint p;
            // Start near centroid and fly out to position
            p.x=cx; p.y=cy;
            p.vx=(cx+std::cos(a)*r-cx)*0.1; p.vy=(cy+std::sin(a)*r-cy)*0.1;
            p.phase=rnd()*M_PI; p.originalR=r;
            shape_.push_back(p);
        }
    } else {
        // REMOVE vertices — fade out then drop last N
        // Immediately shrink (they'll fly off because velocity decays)
        while ((int)shape_.size() > newSides) {
            // Give removed point outward velocity so it visually flies away
            if (!shape_.empty()) {
                auto& last=shape_.back();
                double rdx=last.x-cx, rdy=last.y-cy;
                double rlen=std::hypot(rdx,rdy)+0.001;
                last.vx+=rdx/rlen*8.0; last.vy+=rdy/rlen*8.0;
                shape_.pop_back();
            }
        }
    }
}

void GeomCanvas::rebuild() {
    initShape();
    AudioSnapshot s; s.oscFreqs.assign(shape_.size(),100.0);
    audio_->pushSnapshot(s);
}

// ── Main loop ────────────────────────────────────────────────
void GeomCanvas::tick() { animateShape(); updateSound(); update(); }

void GeomCanvas::animateShape() {
    time_+=0.01;
    for(auto& p:shape_){p.vx*=0.96;p.vy*=0.96;p.x+=p.vx;p.y+=p.vy;}

    // Smooth mouse velocity for excite sound
    double rawVel=std::hypot(mouseX_-lastMouseX_, mouseY_-lastMouseY_);
    mouseVelSmoothed_=mouseVelSmoothed_*0.85+rawVel*0.15;

    // Track nearest shape point distance for deform sound
    mouseDistNearest_=999.0;
    for(auto& p:shape_){
        double d=std::hypot(p.x-mouseX_, p.y-mouseY_);
        mouseDistNearest_=std::min(mouseDistNearest_,d);
    }

    // Detached: use frozen coords (right-click locks position)
    // anti-magnetic: when detached, shape is repelled from frozen point
    double mx = detached_ ? detachX_ : mouseX_;
    double my = detached_ ? detachY_ : mouseY_;

    if(!frozen_){
        for(size_t i=0;i<shape_.size();i++){
            auto& p=shape_[i];
            double dx=mx-p.x, dy=my-p.y, d=std::hypot(dx,dy);

            // ── HOVER always active — no click needed ──────────────────
            if(d<MOUSE_RADIUS){
                if(mouseMode_==MouseMode::Deform){
                    // Gentle magnetic pull toward cursor
                    double strength=0.003*(1.0-d/MOUSE_RADIUS);
                    p.vx+=dx*strength; p.vy+=dy*strength;
                }
                if(mouseMode_==MouseMode::Excite){
                    // Velocity-driven turbulence on hover
                    double vel=mouseVelSmoothed_*0.01;
                    p.vx+=rnd()*vel; p.vy+=rnd()*vel;
                }
                // Modulate: purely sonic, no shape deform
            }

            // ── DETACHED (right-click): anti-magnetic repulsion ────────
            // Shape is pushed AWAY from the frozen point — field effect
            if(detached_ && d < MOUSE_RADIUS*2.0){
                double repel = 0.004 * std::pow(1.0-d/(MOUSE_RADIUS*2.0), 2.0);
                p.vx -= dx*repel;   // away from frozen point
                p.vy -= dy*repel;
                p.energy = std::min(p.energy + repel*40.0, 3.0);
            }

            // ── LEFT CLICK: excite nearest point (one-shot radial kick) ─
            if(exciteTarget_==(int)i){
                double vel=mouseVelSmoothed_+5.0;
                p.vx+=(rnd()*2.0)*vel*0.05;
                p.vy+=(rnd()*2.0)*vel*0.05;
                double cx=centroidX(), cy=centroidY();
                double rdx=p.x-cx, rdy=p.y-cy, rlen=std::hypot(rdx,rdy)+0.001;
                p.vx+=rdx/rlen*vel*0.08; p.vy+=rdy/rlen*vel*0.08;
                p.energy=std::min(p.energy+1.0,4.0);
            }

            if(randomMode_){
                double a=time_*0.3+i*10;
                p.vx+=std::cos(a)*0.02*chaos_; p.vy+=std::sin(a*1.3)*0.02*chaos_;
            }
        }
    }
    exciteTarget_=-1;
}

void GeomCanvas::updateSound() {
    if(shape_.empty()) return;

    // Sequence cycling
    if(freqMode_==FreqMode::Sequence && !seqFreqs_.empty()){
        if(nt_>ntLimit_){
            filterFreqTarget_=seqFreqs_[std::uniform_int_distribution<int>(0,(int)seqFreqs_.size()-1)(rng)];
            nt_=0;
        }
        nt_++;
    }

    double cx=centroidX(), cy=centroidY();
    // Use detached coords when detached
    double mx = detached_ ? detachX_ : mouseX_;
    double my = detached_ ? detachY_ : mouseY_;

    // Filter freq driven by centroid Y
    double baseFreq=filterFreqTarget_*(0.5+(1.0-cy/height()));
    if(randomMode_) baseFreq*=1.0+std::sin(time_*0.2)*0.3*chaos_;

    // ── All mouse modes affect sound ─────────────────────────
    // MODULATE: mouse XY maps directly to filter freq and osc spread
    if(mouseMode_==MouseMode::Modulate) {
        baseFreq *= 0.5 + my/height();   // Y: pitch sweep 0.5x–1.5x
    }
    // DEFORM: proximity to shape warps the filter freq up (tension effect)
    if(mouseMode_==MouseMode::Deform) {
        double proximity=std::max(0.0, 1.0-mouseDistNearest_/MOUSE_RADIUS);
        baseFreq *= 1.0 + proximity*proximity*0.8*chaos_; // closer=brighter
    }
    // EXCITE: mouse velocity adds harmonic brightness (amplitude modulation)
    // captured as a freq excursion on the filter cutoff
    if(mouseMode_==MouseMode::Excite) {
        double velNorm=std::min(mouseVelSmoothed_/30.0, 1.0);
        baseFreq *= 1.0 + velNorm*1.2*chaos_;  // fast swipes push freq up
    }

    AudioSnapshot snap;
    snap.oscType     = oscType_;
    snap.filterFreq  = baseFreq;
    snap.filterQ     = filterQ_;
    snap.filterType  = filterType_;
    snap.filterWet   = filterWet_;
    snap.masterGain  = masterGain_;
    snap.delayOn     = delayOn_;   snap.delayMix  = delayMix_;
    snap.reverbOn    = reverbOn_;  snap.reverbMix = reverbMix_;
    snap.sampleVolume= sampleVolume_;
    // Arpeggiator tick — uses canvas centroid position
    // Arp overrides FX wet from position

    snap.microcosmOn      = microcosmOn_;
    snap.microcosmWet     = microcosmWet_;
    snap.microcosmScatter = microcosmScatter_;
    snap.microcosmSpread  = microcosmSpread_;
    snap.microcosmDensity = microcosmDensity_;
    snap.microcosmSizeVar = microcosmSizeVar_;
    snap.fxMasterWet      = fxMasterWet_;
    snap.bassChordOn=bassChordOn_; snap.bassChordVol=bassChordVol_;
    snap.bassTremoOn=bassTremoOn_; snap.bassTremoVol=bassTremoVol_;
    snap.bassTremoRate=bassTremoRate_; snap.bassTremoDepth=bassTremoDepth_;
    snap.bassDroneOn=bassDroneOn_; snap.bassDroneVol=bassDroneVol_;
    snap.bassDroneBeat=bassDroneBeat_;
    snap.glitchOn=glitchOn_; snap.glitchWet=glitchWet_;
    snap.glitchBits=glitchBits_; snap.glitchSR=glitchSR_; snap.glitchDensity=glitchDensity_;
    snap.vcs3fOn=vcs3fOn_; snap.vcs3fVol=vcs3fVol_;
    snap.vcs3fRate=vcs3fRate_; snap.vcs3fQ=vcs3fQ_;
    snap.slicerOn         = slicerOn_;
    snap.slicerBPM        = slicerBPM_;
    snap.slicerDiv        = slicerDiv_;
    snap.slicerShape      = slicerShape_;
    snap.slicerDuty       = slicerDuty_;
    snap.slicerWet        = slicerWet_;
    snap.slicerSwing      = slicerSwing_;
    snap.vcs3On      = vcs3On_;       snap.vcs3Vol      = vcs3Vol_;
    snap.reflectionOn= reflectionOn_; snap.reflectionVol= reflectionVol_;
    snap.enoBaseFreq = enoBaseFreq_;
    snap.gainA       = gainA_;
    snap.gainB       = gainB_;

    auto& scale = SCALES.count(resolvedScale()) ? SCALES.at(resolvedScale()) : SCALES.at(ScaleMode::PentatonicMajor);
    double bn = BASE_NOTES.count(resolvedBase()) ? BASE_NOTES.at(resolvedBase()) : 36.0;

    snap.oscFreqs.resize(shape_.size());
    for(size_t i=0;i<shape_.size();i++){
        auto& p=shape_[i];
        double fm=std::hypot(p.x-cx,p.y-cy)*0.04;
        if(randomMode_) fm*=(1.0+std::sin(time_+i)*chaos_);

        // Each mouse mode adds its own modulation depth to the vibrato FM
        double mouseContrib=1.0;
        if(mouseMode_==MouseMode::Modulate){
            // X axis: spread of harmonics (left=compressed, right=spread)
            mouseContrib = 0.3 + 1.4*(mx/width());
        } else if(mouseMode_==MouseMode::Deform){
            // proximity distorts individual osc frequencies
            double dx=mx-p.x, dy=my-p.y, d=std::hypot(dx,dy);
            double prox=std::max(0.0,1.0-d/MOUSE_RADIUS);
            mouseContrib = 1.0 + prox*0.5*(1.0+chaos_);
        } else if(mouseMode_==MouseMode::Excite){
            // velocity imparts per-oscillator pitch deviation
            double velN=std::min(mouseVelSmoothed_/20.0,1.0);
            mouseContrib = 1.0 + velN*0.3*std::sin(time_*3.0+i);
        }
        fm *= mouseContrib;

        // Base: harmonic of baseFreq — freq slider, sequence and scale ALL take effect
        double harmonic = baseFreq * (i + 1);
        double rawFreq  = harmonic + std::sin(time_ + i) * fm;

        // Geometry overrides
        if(geomMode_==GeomMode::Circle){
            double stretch=std::hypot(p.x-cx,p.y-cy)/(width()*0.35);
            rawFreq=baseFreq*std::max(0.1,stretch)*(i*0.5+1.0);
        }
        if(geomMode_==GeomMode::Fractal){
            rawFreq=baseFreq*std::pow(1.5,5.0-p.depth)+std::sin(time_+p.depth)*(10*chaos_);
        }
        if(geomMode_==GeomMode::Spiral2||geomMode_==GeomMode::Spiral3){
            rawFreq=baseFreq*(i*0.618+1.0)+std::cos(time_+p.originalR*0.01)*(5*(1+chaos_));
        }

        p.energy=std::hypot(p.x-cx,p.y-cy)*0.04*(1+chaos_);
        if(!std::isfinite(rawFreq)||rawFreq<=0) rawFreq=baseFreq;

        // Scale quantization: soft=on snaps hard, off=gentle chaos pull
        double qAmount = softMode_ ? (0.4 + chaos_*0.6) : (chaos_*0.3);
        if(qAmount > 0.01){
            double q=quantizeFreq(rawFreq, qAmount, scale, bn);
            snap.oscFreqs[i]=std::isfinite(q)&&q>0 ? q : rawFreq;
        } else {
            snap.oscFreqs[i]=rawFreq;
        }
    }
    audio_->pushSnapshot(snap);
}

// ── Helpers ──────────────────────────────────────────────────
double GeomCanvas::centroidX() const {
    if(shape_.empty()) return width()/2.0;
    double s=0; for(auto&p:shape_) s+=p.x; return s/shape_.size();
}
double GeomCanvas::centroidY() const {
    if(shape_.empty()) return height()/2.0;
    double s=0; for(auto&p:shape_) s+=p.y; return s/shape_.size();
}
ScaleMode GeomCanvas::resolvedScale() const {
    if(scaleMode_!=ScaleMode::Random) return scaleMode_;
    static const std::vector<ScaleMode> all={
        ScaleMode::PentatonicMajor,ScaleMode::PentatonicMinor,
        ScaleMode::Major,ScaleMode::Minor,ScaleMode::Dorian,
        ScaleMode::Phrygian,ScaleMode::Lydian,ScaleMode::Mixolydian,
        ScaleMode::HarmonicMinor,ScaleMode::MelodicMinor,
        ScaleMode::WholeTone,ScaleMode::Chromatic
    };
    return all[std::uniform_int_distribution<int>(0,(int)all.size()-1)(rng)];
}
BaseMode GeomCanvas::resolvedBase() const {
    if(baseMode_!=BaseMode::Random) return baseMode_;
    static const std::vector<BaseMode> all={
        BaseMode::SubBoom, BaseMode::SubRumble, BaseMode::UltraBass1, BaseMode::UltraBass2,
        BaseMode::Bass1, BaseMode::Bass2, BaseMode::Bass3, BaseMode::Bass4,
        BaseMode::Melodic, BaseMode::Presence, BaseMode::Bright, BaseMode::High
    };
    return all[std::uniform_int_distribution<int>(0,(int)all.size()-1)(rng)];
}
double GeomCanvas::quantize(double freq, double amount) const {
    auto& scale=SCALES.count(resolvedScale())?SCALES.at(resolvedScale()):SCALES.at(ScaleMode::PentatonicMajor);
    double bn=BASE_NOTES.count(resolvedBase())?BASE_NOTES.at(resolvedBase()):36.0;
    return quantizeFreq(freq,amount,scale,bn);
}

// ── Drawing ──────────────────────────────────────────────────
void GeomCanvas::paintEvent(QPaintEvent*) {
    if(buffer_.size()!=size()){
        QPixmap nb(size()); nb.fill(Qt::black);
        if(!buffer_.isNull()){ QPainter s(&nb); s.drawPixmap(rect(),buffer_); }
        buffer_=nb;
    }
    {
        QPainter p(&buffer_);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(buffer_.rect(), QColor(0,0,0, energyMode_?50:38));
        drawShape(p);
        drawCursor(p);
    }
    QPainter screen(this); screen.drawPixmap(0,0,buffer_);
}

void GeomCanvas::drawShape(QPainter& p) {
    if(shape_.empty()) return;
    double cx=centroidX(), cy=centroidY();
    QColor base=frozen_?QColor(255,0,255):QColor(0,255,255);

    if(energyMode_){
        for(size_t i=0;i<shape_.size();i++){
            auto& pt=shape_[i];
            auto& nx=shape_[(i+1)%shape_.size()];
            int   alpha=std::clamp((int)(76+pt.energy*60),20,230);
            double lw  =std::clamp(0.5+pt.energy*0.4,0.5,5.0);
            p.setPen(QPen(QColor(base.red(),base.green(),base.blue(),alpha),lw));

            if(geomMode_==GeomMode::Fractal){
                p.setPen(QPen(QColor(base.red(),base.green(),base.blue(),80),pt.depth*0.8));
                p.drawLine(QPointF(pt.startX,pt.startY),QPointF(pt.x,pt.y));
            } else if(geomMode_==GeomMode::Spiral2||geomMode_==GeomMode::Spiral3){
                QPainterPath path; path.moveTo(cx,cy);
                path.quadTo((cx+mouseX_)/2,(cy+mouseY_)/2,pt.x,pt.y);
                p.drawPath(path);
            } else {
                p.drawLine(QPointF(pt.x,pt.y),QPointF(nx.x,nx.y));
                if(geomMode_==GeomMode::Circle){
                    p.setPen(QPen(QColor(base.red(),base.green(),base.blue(),
                                        std::clamp((int)(30+pt.energy*60),10,150)),
                                 std::clamp(0.3+pt.energy*0.4,0.3,3.0)));
                    p.drawLine(QPointF(cx,cy),QPointF(pt.x,pt.y));
                }
            }
        }
    } else {
        QPainterPath path;
        for(size_t i=0;i<shape_.size();i++){
            auto& pt=shape_[i];
            if(geomMode_==GeomMode::Fractal){
                p.setPen(QPen(base,pt.depth*0.8));
                p.drawLine(QPointF(pt.startX,pt.startY),QPointF(pt.x,pt.y));
            } else if(geomMode_==GeomMode::Spiral2||geomMode_==GeomMode::Spiral3){
                p.setPen(QPen(base,1));
                QPainterPath sp; sp.moveTo(cx,cy);
                sp.quadTo((cx+mouseX_)/2,(cy+mouseY_)/2,pt.x,pt.y);
                p.drawPath(sp);
            } else {
                if(i==0) path.moveTo(pt.x,pt.y); else path.lineTo(pt.x,pt.y);
            }
        }
        if(geomMode_!=GeomMode::Fractal&&geomMode_!=GeomMode::Spiral2&&geomMode_!=GeomMode::Spiral3){
            path.closeSubpath(); p.setPen(QPen(base,1)); p.drawPath(path);
        }
    }

    // Vertices
    p.setPen(Qt::NoPen); p.setBrush(Qt::white);
    for(auto& pt:shape_)
        p.drawEllipse(QPointF(pt.x,pt.y),2.0+pt.energy*0.4,2.0+pt.energy*0.4);
}

void GeomCanvas::drawCursor(QPainter& p) {
    QColor cc;
    if     (mouseMode_==MouseMode::Deform)   cc=QColor(0,255,255,51);
    else if(mouseMode_==MouseMode::Modulate) cc=QColor(255,255,0,51);
    else                                     cc=QColor(255,0,255,51);

    // Draw live mouse circle
    p.setPen(QPen(cc,2)); p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(mouseX_,mouseY_),MOUSE_RADIUS,MOUSE_RADIUS);

    // If detached: draw the frozen point with a distinct pulsing cross
    if (detached_) {
        double pulse = 0.5+0.5*std::sin(time_*8.0);
        QColor dc(255,128,0, (int)(120+100*pulse));  // orange
        p.setPen(QPen(dc, 2));
        p.setBrush(Qt::NoBrush);
        // Outer ring at frozen position
        p.drawEllipse(QPointF(detachX_,detachY_), MOUSE_RADIUS*2.0, MOUSE_RADIUS*2.0);
        // Cross hair
        int cs=20;
        p.drawLine(QPointF(detachX_-cs,detachY_), QPointF(detachX_+cs,detachY_));
        p.drawLine(QPointF(detachX_,detachY_-cs), QPointF(detachX_,detachY_+cs));
        // Label
        p.setPen(QColor(255,180,0,200));
        p.drawText(QPointF(detachX_+MOUSE_RADIUS*2+5, detachY_-5), "⊗ detached");
    }

    p.setPen(QColor(255,255,255,13));
    p.drawLine(QPointF(mouseX_,0),QPointF(mouseX_,height()));
    p.drawLine(QPointF(0,mouseY_),QPointF(width(),mouseY_));
}

void GeomCanvas::mouseMoveEvent(QMouseEvent* e){
    lastMouseX_=mouseX_; lastMouseY_=mouseY_;
    mouseX_=e->pos().x(); mouseY_=e->pos().y();
    update();
}

void GeomCanvas::mousePressEvent(QMouseEvent* e){
    if(e->button()==Qt::LeftButton){
        // Find the nearest shape point to the click and excite it
        double best=1e9; int bestIdx=-1;
        for(size_t i=0;i<shape_.size();i++){
            double d=std::hypot(shape_[i].x-mouseX_, shape_[i].y-mouseY_);
            if(d<best){ best=d; bestIdx=(int)i; }
        }
        exciteTarget_=bestIdx;   // picked up in next animateShape() tick
    }
    else if(e->button()==Qt::RightButton){
        // Toggle detach: freeze shape interaction at current mouse pos
        detached_=!detached_;
        if(detached_){
            detachX_=mouseX_;
            detachY_=mouseY_;
        }
        update();   // redraw cursor indicator immediately
    }
}

void GeomCanvas::mouseReleaseEvent(QMouseEvent*){
    // Nothing — left-click is a one-shot excite, no hold needed
}

void GeomCanvas::contextMenuEvent(QContextMenuEvent* e){
    // Suppress the OS context menu — right-click is ours
    e->accept();
}

void GeomCanvas::resizeEvent(QResizeEvent*){
    buffer_=QPixmap(size()); buffer_.fill(Qt::black); rebuild();
}
