#pragma once
#include <QWidget>
#include <QPainter>
#include <QPainterPath>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QPushButton>
#include <functional>
#include <algorithm>
#include <cmath>
#include "Dsp.h"

// ─────────────────────────────────────────────
// AdsrDisplay — draws the ADSR curve
// ─────────────────────────────────────────────
class AdsrDisplay : public QWidget {
    Q_OBJECT
public:
    double A=0.01, D=0.1, S=0.7, R=0.3;
    double currentLevel=0.0;   // animated playhead (0–1)

    AdsrDisplay(QWidget* parent=nullptr) : QWidget(parent) {
        setMinimumHeight(70);
        setMinimumWidth(180);
    }

    void update(double a,double d,double s,double r, double lv=-1) {
        A=a; D=d; S=s; R=r;
        if(lv>=0) currentLevel=lv;
        repaint();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(8,8,8));

        int W=width()-4, H=height()-8;
        int ox=2, oy=4;

        // Proportional segment widths — cap each at 40% max
        double total = A+D+0.3+R;  // 0.3 = sustain display width
        double wa=(A/total)*W, wd=(D/total)*W, ws=(0.3/total)*W, wr=(R/total)*W;

        // Key x positions
        double x0=ox, x1=ox+wa, x2=x1+wd, x3=x2+ws, x4=x3+wr;
        double yTop=oy, yBot=oy+H, yS=oy+H*(1.0-S);

        // Grid lines
        p.setPen(QColor(30,30,30));
        for(int i=1;i<4;i++) {
            double y=oy+H*i/4.0;
            p.drawLine(QPointF(ox,y), QPointF(ox+W,y));
        }

        // ADSR shape
        QPainterPath path;
        path.moveTo(x0, yBot);
        path.lineTo(x1, yTop);   // Attack rise
        path.lineTo(x2, yS);     // Decay to sustain
        path.lineTo(x3, yS);     // Sustain hold
        path.lineTo(x4, yBot);   // Release fall

        // Gradient fill under curve
        QLinearGradient grad(ox, yTop, ox, yBot);
        grad.setColorAt(0.0, QColor(0,180,255,120));
        grad.setColorAt(1.0, QColor(0,60,100,20));
        QPainterPath filled=path;
        filled.lineTo(x0,yBot); filled.closeSubpath();
        p.fillPath(filled, grad);

        // Curve line
        p.setPen(QPen(QColor(0,220,255), 1.5));
        p.drawPath(path);

        // Stage labels
        p.setPen(QColor(0,100,130));
        p.setFont(QFont("monospace",7));
        p.drawText(QPointF(x0+2,   oy+H+2), "A");
        p.drawText(QPointF(x1+2,   oy+H+2), "D");
        p.drawText(QPointF(x2+2,   oy+H+2), "S");
        p.drawText(QPointF(x3+2,   oy+H+2), "R");

        // Values
        p.setPen(QColor(0,150,180));
        p.setFont(QFont("monospace",7));
        p.drawText(QPointF(x0+2, yTop+9), QString::number(A,'f',2)+"s");
        p.drawText(QPointF(x1+2, yS-2),   QString::number(D,'f',2)+"s");
        p.drawText(QPointF(x2+2, yS-2),   QString::number(S,'f',2));
        p.drawText(QPointF(x3+2, yBot-2), QString::number(R,'f',2)+"s");

        // Playhead level indicator
        if(currentLevel>0.001) {
            double yl=oy+H*(1.0-currentLevel);
            p.setPen(QPen(QColor(255,200,0,180), 1.5));
            p.drawLine(QPointF(ox,yl), QPointF(ox+W,yl));
        }
    }
};

// ─────────────────────────────────────────────
// AdsrKnob — +/- spinbox pair with label
// ─────────────────────────────────────────────
class AdsrKnob : public QWidget {
    Q_OBJECT
public:
    AdsrKnob(const QString& label, double min, double max, double val,
             double step, QWidget* parent=nullptr)
        : QWidget(parent) {
        auto* vb=new QVBoxLayout(this);
        vb->setSpacing(1); vb->setContentsMargins(2,2,2,2);

        auto* lbl=new QLabel(label);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setStyleSheet("color:#007799;font-size:9px;font-family:monospace;");
        vb->addWidget(lbl);

        spin_=new QDoubleSpinBox;
        spin_->setRange(min,max);
        spin_->setValue(val);
        spin_->setSingleStep(step);
        spin_->setDecimals(3);
        spin_->setAlignment(Qt::AlignCenter);
        spin_->setStyleSheet(
            "QDoubleSpinBox{background:#0a0a0a;color:#00ccff;border:1px solid #004455;"
            "font-family:monospace;font-size:10px;}"
            "QDoubleSpinBox::up-button,QDoubleSpinBox::down-button"
            "{width:14px;background:#001a22;border:0px;}");
        vb->addWidget(spin_);

        connect(spin_,QOverload<double>::of(&QDoubleSpinBox::valueChanged),
                this,[this](double v){ emit valueChanged(v); });
    }

    double value() const { return spin_->value(); }
    void   setValue(double v) { spin_->setValue(v); }

signals:
    void valueChanged(double v);

private:
    QDoubleSpinBox* spin_;
};

// ─────────────────────────────────────────────
// AdsrWidget — full ADSR panel
// ─────────────────────────────────────────────
class AdsrWidget : public QWidget {
    Q_OBJECT
public:
    AdsrDisplay* display_;
    AdsrKnob*    kA_, *kD_, *kS_, *kR_;

    AdsrWidget(QWidget* parent=nullptr) : QWidget(parent) {
        auto* vb=new QVBoxLayout(this);
        vb->setSpacing(3); vb->setContentsMargins(0,0,0,0);

        display_=new AdsrDisplay;
        vb->addWidget(display_);

        auto* row=new QHBoxLayout;
        kA_=new AdsrKnob("A",0.001, 4.0, 0.01, 0.005);
        kD_=new AdsrKnob("D",0.001, 4.0, 0.10, 0.010);
        kS_=new AdsrKnob("S",0.0,   1.0, 0.70, 0.01);
        kR_=new AdsrKnob("R",0.001, 8.0, 0.30, 0.010);
        row->addWidget(kA_); row->addWidget(kD_);
        row->addWidget(kS_); row->addWidget(kR_);
        vb->addLayout(row);

        // Connect all knobs → refresh display
        auto refresh=[this](double){
            display_->update(kA_->value(),kD_->value(),kS_->value(),kR_->value());
            emit changed(kA_->value(),kD_->value(),kS_->value(),kR_->value());
        };
        connect(kA_,&AdsrKnob::valueChanged,this,refresh);
        connect(kD_,&AdsrKnob::valueChanged,this,refresh);
        connect(kS_,&AdsrKnob::valueChanged,this,refresh);
        connect(kR_,&AdsrKnob::valueChanged,this,refresh);
        display_->update(0.01,0.10,0.70,0.30);
    }

    void setLevel(double lv) { display_->update(kA_->value(),kD_->value(),kS_->value(),kR_->value(),lv); }

signals:
    void changed(double a,double d,double s,double r);
};
