#pragma once
#include "folders.hpp"

namespace shell {
// Draw at logical size on the actual paint device to keep the 125% edges sharp.
inline void clapper(QPainter &p,QRectF area,QString file) {
    static const char *palette[][3]={
        {"#1f1a33","#4a3c7a","#8d7bd0"},{"#10232d","#2f6580","#6fb3d2"},
        {"#2a1812","#7d4f3a","#dd9a73"},{"#14261c","#3b6b4c","#8cc29a"},
        {"#2a1520","#7a3f5c","#d48fae"},{"#15191f","#3b4a5c","#8da0b8"}};
    auto ep=parseEpisode(file);
    auto key=ep.key.section('|',0,0);
    if(key.isEmpty()) key=QFileInfo(file).completeBaseName().toLower();
    auto tint=QCryptographicHash::hash(key.toUtf8(),QCryptographicHash::Sha1).toHex().left(8).toUInt(nullptr,16)%6;
    auto colors=palette[tint];
    QString tag=ep.code;
    if(tag.isEmpty()) for(auto c:displayName(file)) if(c.isLetterOrNumber()) {tag=c.toUpper();break;}
    p.save();p.translate(area.topLeft());p.scale(area.width()/192,area.width()/192);
    QRadialGradient bg(96,49,100);bg.setColorAt(0,QColor(colors[1]));bg.setColorAt(1,QColor(colors[0]));
    p.fillRect(QRectF(0,0,192,108),bg);
    p.translate(96,56);p.rotate(-4);p.translate(-96,-56);
    p.setPen(Qt::NoPen);
    for(int i=0;i<3;i++) {
        p.setBrush(QColor(0,0,0,i==0?60:i==1?36:18));
        p.drawRoundedRect(QRectF(34-i*2,58+i*2,124+i*4,48),6,6);
    }
    QRectF board(34,52,124,46);
    p.setBrush(QColor("#15151a"));p.setPen(QColor(255,255,255,46));p.drawRoundedRect(board,5,5);
    p.setPen(QColor(255,255,255,235));p.setFont(shell::font(tag.size()>2?24:28,true));
    p.drawText(board,Qt::AlignCenter,tag);
    p.translate(34,38);p.setPen(Qt::NoPen);
    for(int arm=0;arm<2;++arm) {
        if(arm) {p.rotate(-8);p.translate(0,-14);}
        p.setBrush(QColor("#15151a"));p.drawRoundedRect(QRectF(0,0,124,14),3,3);
        p.save();p.setClipRect(QRectF(0,0,124,14));
        for(int i=0;i<7;++i) {
            p.setBrush(QColor(colors[i%2!=arm?2:0]));
            p.drawPolygon(QPolygonF{{8,0},{18,0},{10,14},{0,14}});p.translate(17,0);
        }
        p.restore();
    }
    p.restore();
}

class BoardHeading final:public QPushButton {
    bool caption;
    QRectF control;
    QString shown;
    bool hot=false;
public:
    BoardHeading(QWidget *parent,QString title,bool collapse):QPushButton(title,parent),caption(collapse) {
        setFont(shell::font(caption?14:20,true));
        setStyleSheet(caption?"font-size:14px;font-weight:600":"font-size:20px;font-weight:600");
        setAccessibleName(caption?"Collapse "+title:title);
        setMouseTracking(true);
        setFixedHeight(caption?32:28);
    }
    void fit(int width) {
        setFixedWidth(width);
        shown=fontMetrics().elidedText(text(),Qt::ElideRight,width-height()-12);
        control=QRectF((caption?12:11)+fontMetrics().horizontalAdvance(shown),0,height(),height());
    }
    bool hitButton(const QPoint &pos) const override {return control.contains(pos);}
    void mouseMoveEvent(QMouseEvent *e) override {
        hot=control.contains(e->position());setCursor(hot?Qt::PointingHandCursor:Qt::ArrowCursor);update();
    }
    void leaveEvent(QEvent *) override {hot=false;update();}
    void contextMenuEvent(QContextMenuEvent *) override {if(!caption) click();}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::white);p.setFont(font());
        p.drawText(QRectF(caption?6:5,0,width(),height()),Qt::AlignVCenter|Qt::AlignLeft,shown);
        p.setPen(Qt::NoPen);
        if(hot) {
            p.setBrush(QColor(255,255,255,caption?26:24));
            if(caption) p.drawRoundedRect(control,4,4);
            else p.drawRoundedRect(control.adjusted(2,2,-2,-2),6,6);
        }
        p.translate(control.center());
        if(caption) {
            p.setPen(QPen(Qt::white,2.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.scale(.75,.75);
            for(int i=0;i<2;++i){p.drawPolyline(QPolygonF{{2,-8},{2,-2},{8,-2}});p.rotate(180);}
        } else {
            p.setBrush(QColor(255,255,255,hot?255:150));
            for(double x:{-5.,0.,5.}) p.drawEllipse(QPointF(x,0),1.5,1.5);
        }
    }
};

class MediaTile final:public QPushButton {
    QPixmapCache::Key restingCard;
    const History &history;
    QString file,title;
    QStringList layers;
    QRectF front() const {
        double h=ThumbH-4*layers.size(),w=h*16/9;
        return {5+ThumbW-w,5+ThumbH-h,w,h};
    }
    QRectF control(int n) const {
        auto r=front();
        return {n==1?r.right()-30:r.left()+8,n==0?r.top()+8:r.bottom()-30,22,22};
    }
    int hit(QPointF pt) const {
        const bool shown=hoverAmount()>.3;
        if((shown||selecting)&&control(0).adjusted(-3,-3,3,3).contains(pt)) return 0;
        if(!shown) return -1;
        if(control(1).contains(pt)) return 1;
        if(layers.isEmpty()&&control(2).contains(pt)) return 2;
        return -1;
    }
    int over=-1;
    QVariantAnimation hover,press,heat[3];
    bool menuOpen=false;
    void setOver(int part) {
        if(over==part) return;
        if(over>=0) tween(heat[over],0,160);
        over=part;
        if(over>=0) tween(heat[over],1,160);
    }
    void enterEvent(QEnterEvent *) override {tween(hover,1,200);}
    void leaveEvent(QEvent *) override {
        NameTip::cancel(this);
        if(menuOpen) return;
        setOver(-1);tween(hover,0,260);tween(press,0,260,1.1);
    }
    void mousePressEvent(QMouseEvent *e) override {
        NameTip::cancel(this);
        if(e->button()==Qt::LeftButton) tween(press,1,90);
        QPushButton::mousePressEvent(e);
    }
    void openMenu(QPoint pos) {
        QPointer<MediaTile> alive(this);
        menuOpen=true;tween(hover,1,120);
        menu(pos);
        if(alive) {menuOpen=false;if(!underMouse()) leaveEvent(nullptr);}
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        setOver(hit(e->position()));
        const QRect caption(5,ThumbH+13,ThumbW,20);
        if(caption.contains(e->pos()) && QFontMetrics(shell::font(14,true)).horizontalAdvance(title)>ThumbW-2)
            NameTip::request(this,title,caption);
        else NameTip::cancel(this);
        QPushButton::mouseMoveEvent(e);
    }
    void contextMenuEvent(QContextMenuEvent *e) override {openMenu(e->globalPos());}
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton&&rect().contains(e->pos())) {
            tween(press,0,420,2.4);
            int part=hit(e->position());
            setDown(false);
            if(part==1) return openMenu(mapToGlobal(control(1).bottomRight().toPoint()));
            if(part==0||(selecting&&part!=2)) return select();
            click();return;
        }
        QPushButton::mouseReleaseEvent(e);
    }
    void overlay(QPainter &p,double opacity) {
        for(int n=0;n<(layers.isEmpty()?3:2);++n) {
            if(opacity==0&&!(selecting&&n==0)) continue;
            p.save();
            auto r=control(n);
            double c=heat[n].currentValue().toDouble();
            p.setOpacity(!n&&selecting?1:opacity*(.85+.15*c));
            p.translate(r.center());p.scale(1+.05*c,1+.05*c);
            p.setPen(QPen(QColor(255,255,255,int(215+40*c)),1.2));
            auto blend=[c](int a,int b){return qRound(a+(b-a)*c);};
            int base=n==0?20:n==1?0:24;
            p.setBrush(QColor(blend(base,74),blend(base,74),blend(base,78),blend(n==0?190:n==1?120:215,242)));
            if(!n) {
                if(selected) {
                    p.setPen(Qt::NoPen);p.setBrush(QColor("#ff8a2a"));p.drawRoundedRect(QRectF(-11,-11,22,22),4,4);
                    p.setPen(QPen(QColor("#1b1b1b"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                    p.drawPolyline(QPolygonF{{-5.5,.5},{-1.5,4.2},{6,-5}});
                } else p.drawRoundedRect(QRectF(-10.4,-10.4,20.8,20.8),4,4);
            } else {
                p.drawEllipse(QPointF(),10.4,10.4);
                p.setPen(Qt::NoPen);p.setBrush(Qt::white);
                if(n==1) for(double x:{-2.8,0.,2.8}) p.drawEllipse(QPointF(x,0),1.1,1.1);
                else p.drawPolygon(QPolygonF{{-3,-5},{5,0},{-3,5}});
            }
            p.restore();
        }
    }
public:
    bool selecting=false,selected=false;
    QStringList paths,hide,queue;
    QString root;
    std::function<void()> select;
    std::function<void(QPoint)> menu;
    double appearance=1;
    double hoverAmount() const {return hover.currentValue().toDouble();}
    QPointer<QSequentialAnimationGroup> entrance;
    void appearIn(int index) {
        appearance=0;
        entrance=new QSequentialAnimationGroup(this);
        entrance->addPause(60+index*60);
        auto fade=new QVariantAnimation;
        fade->setStartValue(0.);fade->setEndValue(1.);
        fade->setDuration(480);fade->setEasingCurve(QEasingCurve::OutCubic);
        connect(fade,&QVariantAnimation::valueChanged,this,[this](QVariant v){
            appearance=v.toDouble();update();
        });
        entrance->addAnimation(fade);
        entrance->start(QAbstractAnimation::DeleteWhenStopped);
    }
    QString path() const {return file;}
    MediaTile(QWidget *parent,const History &records,QString path,QString name,QStringList members={}):
        QPushButton(parent),history(records),file(path),title(name) {
        setObjectName("tile");setAccessibleName(name);
        setFixedSize(CardPitch,RowPitch-9);setMouseTracking(true);
        for(auto anim:{&hover,&press,&heat[0],&heat[1],&heat[2]})
            connect(anim,&QVariantAnimation::valueChanged,this,[this]{update();});
        paths=members.isEmpty()?QStringList{path}:members;
        members.removeAll(path);
        QStringList rest;
        for(auto &member:members) {
            auto thumb=records.thumbnail(member,QFileInfo(member).size());
            if(QFileInfo::exists(thumb)) layers<<thumb;
            else rest<<thumb;
            if(layers.size()==3) break;
        }
        layers=(layers+rest).mid(0,3);
    }
    void refreshPicture() {
        QPixmapCache::remove(restingCard);
        update();
    }
    ~MediaTile() override {QPixmapCache::remove(restingCard);}
private:
    QPixmap renderCard() {
        const double dpr=devicePixelRatioF(),a=hoverAmount();
        QPixmap pm(int(width()*dpr),int(height()*dpr));
        pm.setDevicePixelRatio(dpr);pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        double scale=1-.025*press.currentValue().toDouble();
        auto centre=QRectF(rect()).center();
        p.translate(centre);p.scale(scale,scale);p.translate(-centre);
        p.setPen(Qt::NoPen);
        if(a>0) {p.setBrush(QColor(255,255,255,int(26*a)));p.drawRoundedRect(rect(),8,8);}
        constexpr int step=4;
        auto front=this->front();
        double w=front.width();
        auto size=QFileInfo(file).size();
        for(int i=layers.size();i>=0;--i) {
            auto r=front.translated(-step*i,-step*i);
            QPainterPath clip;clip.addRoundedRect(r,6,6);p.setClipPath(clip);
            QPixmap img(i?layers[i-1]:history.thumbnail(file,size));
            if(!img.isNull()) {
                p.fillRect(r,Qt::black);
                QRectF fit(QPointF(),QSizeF(img.size()).scaled(r.size(),Qt::KeepAspectRatio));
                fit.moveCenter(r.center());p.drawPixmap(fit,img,QRectF(img.rect()));
            } else if(i) {
                QLinearGradient g(0,r.top(),0,r.bottom());g.setColorAt(0,QColor("#34343a"));g.setColorAt(1,QColor("#1d1d21"));
                p.fillRect(r,g);
            } else clapper(p,r,file);
            if(i) {
                p.fillRect(r,QColor(0,0,0,45+28*(i-1)));p.setClipping(false);
                p.setBrush(Qt::NoBrush);p.setPen(QColor(255,255,255,46));p.drawRoundedRect(r.adjusted(.5,.5,-.5,-.5),6,6);
            }
        }
        auto row=history.find(file,size);
        if(!row["finished"].toBool()&&row["duration"].toDouble()>0&&row["position"].toDouble()>0) {
            QRectF bar(front.left(),front.bottom()-4,w,4);
            p.fillRect(bar,QColor(255,255,255,64));
            bar.setWidth(w*qMin(1.,row["position"].toDouble()/row["duration"].toDouble()));p.fillRect(bar,QColor("#ff8a2a"));
        }
        p.setClipping(false);
        overlay(p,a);
        p.setPen(Qt::white);p.setFont(shell::font(14,true));
        p.drawText(QRectF(6,ThumbH+13,ThumbW,19),Qt::AlignVCenter|Qt::AlignLeft,
                   p.fontMetrics().elidedText(title,Qt::ElideRight,ThumbW-2));
        p.end();
        return pm;
    }
    void paintEvent(QPaintEvent *) override {
        // Position and fade change every frame, but resting artwork stays the same.
        const bool resting=!selecting && hoverAmount()==0 && press.currentValue().toDouble()==0;
        QPixmap pm;
        if(!resting || !QPixmapCache::find(restingCard,&pm) || pm.devicePixelRatio()!=devicePixelRatioF()) {
            pm=renderCard();
            if(resting) {
                QPixmapCache::remove(restingCard);
                restingCard=QPixmapCache::insert(pm);
            }
        }
        QPainter out(this);
        out.setOpacity(appearance);
        out.drawPixmap(QPointF(0,(1-appearance)*14),pm);
    }
};
}
