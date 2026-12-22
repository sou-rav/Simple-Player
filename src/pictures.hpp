#pragma once
#include <QtWidgets>
#include <atomic>

extern "C" void rs_samples(const char*,bool,const void*,bool(*)(const void*),void*,bool(*)(void*,qint64,const uchar*,unsigned,unsigned,unsigned));

namespace shell {
// Python find_bars: only remove matching dark margins on opposite sides.
inline QRect contentRect(const QImage &image) {
    int w=image.width(),h=image.height();
    if(w<16 || h<16) return image.rect();
    auto gray=image.convertToFormat(QImage::Format_Grayscale8);
    auto edge=[&](bool vertical,bool reverse) {
        int depth=vertical?w:h,length=vertical?h:w;
        int n=0;
        for(;n<int(depth*.45);++n) {
            int line=reverse?depth-n-1:n,bright=0;
            for(int i=0;i<length;++i) {
                if(gray.constScanLine(vertical?i:line)[vertical?line:i]>22 && ++bright>length/100) break;
            }
            if(bright>length/100) break;
        }
        return n>=qMax(2,depth/100)?n+2:0;
    };
    int l=edge(true,false),r=edge(true,true),t=edge(false,false),b=edge(false,true);
    if(!l || !r) l=r=0;
    if(!t || !b) t=b=0;
    if(l+r>=w*.9 || t+b>=h*.9) return image.rect();
    return image.rect().adjusted(l,t,-r,-b);
}
inline QImage cardPicture(const QImage &image) {
    if(image.isNull()) return {};
    auto src=contentRect(image);
    QImage result(480,270,QImage::Format_RGB32);
    QRect dst=result.rect();
    double aspect=double(src.width())/src.height(),target=16./9;
    if(qMin(aspect/target,target/aspect)<.65) {
        auto avg=image.copy(src).scaled(1,1,Qt::IgnoreAspectRatio,Qt::SmoothTransformation).pixelColor(0,0);
        result.fill(QColor::fromHsl(qMax(0,avg.hslHue()),int(avg.hslSaturation()*.55),qBound(18,int(avg.lightness()*.35),52)));
        int w=aspect<target?qRound(270*aspect)/2*2:480;
        int h=aspect>target?qRound(480/aspect)/2*2:270;
        dst=QRect((480-w)/2,(270-h)/2,w,h);
    } else if(qAbs(aspect-target)>=.02) {
        int w=aspect>target?qRound(src.height()*target):src.width();
        int h=aspect<target?qRound(src.width()/target):src.height();
        src=QRect(src.x()+(src.width()-w)/2,src.y()+(src.height()-h)/2,w,h);
    }
    QPainter p(&result);p.setRenderHint(QPainter::SmoothPixmapTransform);p.drawImage(dst,image,src);
    p.end();return result;
}
inline bool storePicture(const QString &path,const QImage &image) {
    QSaveFile out(path);
    return !image.isNull() && QDir().mkpath(QFileInfo(path).absolutePath()) &&
           out.open(QIODevice::WriteOnly) && image.save(&out,"PNG") && out.commit();
}
inline QString pictureTime(qint64 ms) {
    qint64 s=ms/1000;
    return (s>=3600?QString::number(s/3600)+":":"")+
        QString("%1:%2").arg(s/60%60,s>=3600?2:1,10,QChar('0')).arg(s%60,2,10,QChar('0'));
}
// Same luminance, contrast, detail and colour thresholds as frame_score.
inline double pictureScore(const QImage &image) {
    auto small=image.copy(contentRect(image)).scaled(96,54,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    auto gray=small.convertToFormat(QImage::Format_Grayscale8);
    double sum=0,squares=0,detail=0;
    QSet<int> colors;
    for(int y=0;y<54;++y) {
        auto row=gray.constScanLine(y);
        for(int x=0;x<96;++x) {
            sum+=row[x];squares+=row[x]*row[x];
            if(x) detail+=qAbs(row[x]-row[x-1]);
            colors.insert(small.pixel(x,y)&0xf0f0f0);
        }
    }
    double mean=sum/(96*54),contrast=qSqrt(qMax(0.,squares/(96*54)-mean*mean));
    detail/=95*54;
    if(mean<28 || mean>225 || contrast<14 || detail<1.5) return -1;
    return .30*qMax(0.,1-qAbs(mean-120)/120)+.25*qMin(1.,contrast/60)+
        .25*qMin(1.,detail/8)+.20*qMin(1.,colors.size()/200.);
}
struct PictureSample {qint64 time;QImage image;double score;};
inline QList<PictureSample> samples(const QString &path,bool fallback=false,const std::atomic_bool *cancel=nullptr) {
    QList<PictureSample> frames;
    rs_samples(QDir::toNativeSeparators(path).toUtf8(),fallback,cancel,[](const void *flag){
        return flag && static_cast<const std::atomic_bool*>(flag)->load();
    },&frames,[](void *ctx,qint64 ms,const uchar *data,unsigned w,unsigned h,unsigned pitch){
        auto &frames=*static_cast<QList<PictureSample>*>(ctx);
        QImage raw(data,w,h,pitch,QImage::Format_RGB32);
        frames.append({ms,cardPicture(raw),pictureScore(raw)});
        return frames.size()<5;
    });
    return frames;
}
class PictureFlyout final:public QWidget {
    QString title,position;
    int hot=-1;
    static QRectF tile(int i) {return {16.+64*i,60,56,31.5};}
public:
    QList<PictureSample> frames;
    std::function<void(QImage)> pick;
    PictureFlyout(QWidget *owner,QString name,qint64 time,bool picked,QPoint point):
        QWidget(owner,Qt::Popup|Qt::FramelessWindowHint),title(name) {
        setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_DeleteOnClose);setMouseTracking(true);
        setFixedSize(344,picked?206:168);
        auto button=[this](QString label,int y) {
            auto b=new QPushButton(label,this);b->setCursor(Qt::PointingHandCursor);
            int w=26+QFontMetrics(shell::font(14)).horizontalAdvance(label);
            b->setGeometry(width()-16-w,y,w,30);
            b->setStyleSheet("QPushButton{font-size:14px;padding:0;border:0;border-radius:4px;background:rgba(255,255,255,24)}"
                "QPushButton:hover{background:rgba(255,255,255,34)} QPushButton:disabled{background:rgba(255,255,255,10);color:rgba(255,255,255,90)}");
            return b;
        };
        current=button("Use this frame",128);current->setEnabled(time>=0);
        if(time>=0) position="Paused at "+pictureTime(time);
        if(picked) automatic=button("Use automatic picture",166);
        auto screen=QGuiApplication::screenAt(point);
        auto g=(screen?screen:owner->screen())->availableGeometry();
        move(qBound(g.left(),point.x(),g.right()-width()),qBound(g.top(),point.y(),g.bottom()-height()));
    }
    QPushButton *current,*automatic=nullptr;
    void mouseMoveEvent(QMouseEvent *e) override {
        hot=-1;
        for(int i=0;i<frames.size();++i) if(tile(i).contains(e->position())) hot=i;
        setCursor(hot>=0?Qt::PointingHandCursor:Qt::ArrowCursor);update();
    }
    void leaveEvent(QEvent*) override {hot=-1;update();}
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()!=Qt::LeftButton) return;
        for(int i=0;i<frames.size();++i) if(tile(i).contains(e->position())) {
            pick(frames[i].image);close();return;
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor(255,255,255,26));p.setBrush(QColor("#2c292b"));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
        p.drawLine(16,118,328,118);
        p.setPen(Qt::white);p.setFont(shell::font(14,true));
        p.drawText(QRectF(16,12,312,22),Qt::AlignVCenter|Qt::AlignLeft,"Change picture");
        QColor muted("#a0a0a0");p.setPen(muted);p.setFont(shell::font(12));
        p.drawText(QRectF(16,34,312,18),Qt::AlignVCenter|Qt::AlignLeft,p.fontMetrics().elidedText(title,Qt::ElideRight,312));
        p.drawText(QRectF(16,128,150,30),Qt::AlignVCenter|Qt::AlignLeft,position);
        if(automatic) p.drawText(QRectF(16,166,120,30),Qt::AlignVCenter|Qt::AlignLeft,"Picked by you");
        p.setFont(shell::font(11));
        for(int i=0;i<5;++i) {
            QRectF r=tile(i);
            if(i>=frames.size()) {
                p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,16));p.drawRoundedRect(r,4,4);continue;
            }
            p.drawImage(r,frames[i].image);p.setPen(i==hot?QColor(Qt::white):muted);
            p.drawText(QRectF(r.left()-4,r.bottom()+3,64,16),Qt::AlignHCenter|Qt::AlignTop,pictureTime(frames[i].time));
            if(i==hot) {
                p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#ff8a2a"),2));p.drawRoundedRect(r.adjusted(-1,-1,1,1),4,4);
            }
        }
    }
};
}
