#pragma once
namespace shell {
class VolumeTrack final:public QSlider {
    QVariantAnimation grow;
    static constexpr int Margin=11;
    void seek(double x) {setValue(int(qBound(0.,(x-Margin)/(width()-2*Margin),1.)*maximum()));}
public:
    explicit VolumeTrack(QWidget *parent):QSlider(Qt::Horizontal,parent) {
        setFixedSize(170,26);setFocusPolicy(Qt::NoFocus);setCursor(Qt::PointingHandCursor);
        setAccessibleName("Volume");
        connect(&grow,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
    void enterEvent(QEnterEvent *) override {tween(grow,1,130);}
    void leaveEvent(QEvent *) override {if(!isSliderDown()) tween(grow,0,130);}
    void wheelEvent(QWheelEvent *e) override {e->ignore();}
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton) {setSliderDown(true);tween(grow,1,130);seek(e->position().x());}
    }
    void mouseMoveEvent(QMouseEvent *e) override {if(isSliderDown()) seek(e->position().x());}
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()!=Qt::LeftButton||!isSliderDown()) return;
        setSliderDown(false);if(!underMouse()) tween(grow,0,130);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
        double g=grow.currentValue().toDouble(),h=3+2*g,y=height()/2.;
        double w=width()-2*Margin,x=w*value()/maximum();
        p.setBrush(QColor("#6b6b6b"));p.drawRoundedRect(QRectF(Margin,y-h/2,w,h),h/2,h/2);
        p.setBrush(QColor("#ff8a2a"));p.drawRoundedRect(QRectF(Margin,y-h/2,x,h),h/2,h/2);
        p.setBrush(QColor(86,86,86));p.drawEllipse(QPointF(Margin+x,y),9+1.5*g,9+1.5*g);
        p.setBrush(QColor("#ff8a2a"));p.drawEllipse(QPointF(Margin+x,y),5.5+.5*g,5.5+.5*g);
    }
};
class VolumeSpeaker final:public QPushButton {
    QVariantAnimation hover,press,alt;
    bool silent=false;
public:
    explicit VolumeSpeaker(QWidget *parent):QPushButton(parent) {
        setFixedSize(36,36);setCursor(Qt::PointingHandCursor);
        for(auto a:{&hover,&press,&alt}) connect(a,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(this,&QPushButton::pressed,this,[this]{tween(press,1,80);});
        connect(this,&QPushButton::released,this,[this]{tween(press,0,420,2.4);});
    }
    void setSilent(bool on) {
        if(on!=silent) {silent=on;tween(alt,on?1:0,260);}
    }
    void enterEvent(QEnterEvent *) override {tween(hover,1,180);}
    void leaveEvent(QEvent *) override {tween(hover,0,260);tween(press,0,260,1.1);}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        double h=hover.currentValue().toDouble(),d=press.currentValue().toDouble(),a=alt.currentValue().toDouble();
        double scale=1-.14*d+.03*h;
        p.translate(18,18);p.scale(scale,scale);
        p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,int(30*h+26*qMax(0.,d))));p.drawEllipse(QPointF(),16,16);
        p.setOpacity(1-a);p.drawPixmap(-12,-12,artworkIcon("volume",5));
        p.setOpacity(a);p.drawPixmap(-12,-12,artworkIcon("mute",5));
    }
};
class VolumeBox final:public QWidget {
    VolumeSpeaker *speaker;
    VolumeTrack *track;
    QLabel *number;
    QPropertyAnimation fade{this,"windowOpacity"};
public:
    std::function<void(int)> step,change;
    std::function<void()> mute;
    explicit VolumeBox(QWidget *parent):QWidget(parent,Qt::Popup|Qt::FramelessWindowHint) {
        setAttribute(Qt::WA_TranslucentBackground);
        auto row=new QHBoxLayout(this);row->setContentsMargins(10,8,20,8);row->setSpacing(6);
        speaker=new VolumeSpeaker(this);
        track=new VolumeTrack(this);number=new QLabel(this);number->setFixedWidth(34);
        number->setAlignment(Qt::AlignVCenter|Qt::AlignRight);number->setFont(shell::font(14));
        row->addWidget(speaker);row->addWidget(track);row->addWidget(number);
        connect(speaker,&QPushButton::clicked,this,[this]{mute();});
        connect(track,&QSlider::valueChanged,this,[this](int v){change(v);});
        fade.setDuration(130);fade.setStartValue(0.);fade.setEndValue(1.);
    }
    void sync(int value,bool muted,int limit) {
        QSignalBlocker block(track);
        track->setMaximum(limit);track->setValue(value);
        number->setText(QString::number(value));
        number->setStyleSheet(value>100?"color:#ff8a2a":"color:white");
        speaker->setSilent(muted||!value);
        speaker->setAccessibleName(muted?"Unmute":"Mute");
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(!rect().contains(e->pos())) {
            setAttribute(Qt::WA_NoMouseReplay);
            close();
            e->accept();
            return;
        }
        QWidget::mousePressEvent(e);
    }
    void openAt(QPoint buttonTop) {
        adjustSize();move(buttonTop-QPoint(width()/2,height()+10));
        fade.stop();setWindowOpacity(0);show();fade.start();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor("#3a3a3a"));p.setBrush(QColor("#2b2b2b"));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
    }
    void wheelEvent(QWheelEvent *e) override {if(int d=e->angleDelta().y()) step(d>0?1:-1);e->accept();}
    void keyPressEvent(QKeyEvent *e) override {
        if(e->key()==Qt::Key_Up||e->key()==Qt::Key_Down) step(e->key()==Qt::Key_Up?1:-1);
        else if(e->key()==Qt::Key_M) mute();
        else QWidget::keyPressEvent(e);
    }
};
}
