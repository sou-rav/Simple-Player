#include "shell.hpp"
#include "volume.hpp"
#include <vlc/vlc.h>
#include "diagnostics.hpp"
#include "launch.hpp"
#include "video_surface.hpp"
#include "bluetooth.hpp"

extern "C" libvlc_media_t *qt_local_media(libvlc_instance_t *engine,const char *path) {
    auto local=QFileInfo(QString::fromUtf8(path)).absoluteFilePath();
    auto url=QUrl::fromLocalFile(local).toEncoded();
    if(auto media=libvlc_media_new_location(engine,url.constData())) return media;
    auto native=QDir::toNativeSeparators(local);
    if(native.startsWith("\\\\")) return nullptr;
    return libvlc_media_new_path(engine,(QStringLiteral("\\\\?\\")+native).toUtf8().constData());
}
#include <QApplication>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWindow>
#include <QScreen>
#include <QSlider>
#include <QHBoxLayout>
#include <QWidget>
#include <cmath>
#include <cstdio>

// src/main.rs owns the playback session. Qt reads its pinned frame only
// during paintEvent, never across another call to rs_update.
struct Session;
struct Frame {
    const uchar *pixels;
    quint64 count;
    unsigned width, height, pitch;
    double aspect;
    qint64 time, length;
    double opacity;
    int state;
    bool native;
    bool compare;
    quint32 changed;
    quintptr receiver;
};
extern "C" {
void rs_open(Session *, const char *, qint64,int,int,quintptr,int,bool);
libvlc_media_player_t *rs_player(const Session *);
void rs_tracks(Session *, int *, int *, bool);
const char *rs_update(Session *, Frame *, bool,unsigned,bool);
void rs_first_draw(Session *);
void rs_move(Session *);
void rs_toggle(Session *);
void rs_seek(Session *, qint64);
void rs_audio(Session *, int, bool);
void rs_stop(Session *);
}

namespace {
// Approved player.py ControlsBar measurements, in logical pixels.
constexpr int BarHeight = 117, RowBottom = 42;
constexpr int SeekY = 16, SeekLeft = 78, SeekRight = 80; // Symmetric time labels around the track.
constexpr int SkipPitch = 51, Pitch = 44, LastIcon = 23;
constexpr int PreviewLeft=8, PreviewWidth=128, PreviewGap=7; // Media Player Home slot and title.
constexpr int PlaySize = 54, PlayRadius = PlaySize / 2;
constexpr int Playing = 3, Paused = 4, Ended = 6;
constexpr double Ring = 23.2, Stroke = 1.9 * .78;
const QColor Accent("#ff8232"), Disabled("#6a6a6a");

QFont fontFor(int px, bool bold = false) {
    QString family = px <= 12 ? "Segoe UI Variable Small" : "Segoe UI Variable Text";
    QStringList families{family, "Segoe UI Variable Text", "Segoe UI"};
    if (bold) families.prepend(family + " Semibold");
    QFont f(families);
    f.setPixelSize(px);
    f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
    return f;
}

QString clockText(qint64 ms) {
    qint64 t = qMax<qint64>(0, ms) / 1000;
    return QString("%1:%2:%3").arg(t / 3600, 2, 10, QChar('0'))
        .arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

void playDisc(QPainter &p, bool playing, double hover, bool mini=false,double pause=1) {
    // The gradient axis goes from -0.5r to +r, 35 degrees below horizontal.
    const QPointF axis = QPointF(.819152, .573576) * Ring;
    QLinearGradient ring(-axis / 2, axis);
    ring.setStops({{0,0xffed7525},{.16,0xffe15a60},{.273,0xffd84e70},
                   {.507,0xffbf3886},{.713,0xffa22e8c},{.88,0xff852d89},{1,0xff6f2e84}});
    p.setPen(QPen(QBrush(ring), mini?2.4*Ring/16.8:4));
    int shade=int(34+12*hover);p.setBrush(QColor(shade,shade,shade));
    if(mini) p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(), Ring, Ring);
    p.setBrush(Qt::white);
    if (playing) {
        double scale=mini?18./24*Ring/16.8:27./24;
        p.scale(scale,scale);
        p.setPen(QPen(Qt::white, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        // IconButton interpolates the two halves of the play triangle into pause bars.
        auto morph=[&](QPolygonF from,QPolygonF to) {
            for(int i=0;i<from.size();++i) from[i]+=(to[i]-from[i])*pause;
            p.drawPolygon(from);
        };
        morph({{-5.7,-7.2},{-.8,-4.3},{-.8,4.3},{-5.7,7.2}},
              {{-5.6,-7.2},{-1.9,-7.2},{-1.9,7.2},{-5.6,7.2}});
        morph({{-.8,-4.3},{6.4,0},{6.4,0},{-.8,4.3}},
              {{1.9,-7.2},{5.6,-7.2},{5.6,7.2},{1.9,7.2}});
    } else {
        p.setPen(QPen(Qt::white, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if(mini) p.scale(.68*Ring/16.8,.68*Ring/16.8);
        p.drawPolygon(QPolygonF{{-6.1,-7.43}, {-6.1,8.63}, {8.15,.6}});
    }
}

void skipIcon(QPainter &p, int seconds) {
    p.save();
    if (seconds > 0) p.scale(-1, 1);
    p.setPen(QPen(Qt::white, Stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawArc(QRectF(-6.44, -7.68, 14.08, 14.08), 17*16, 142*16);
    p.setPen(QPen(Qt::white, Stroke, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.drawPolyline(QPolygonF{{-1.97,-3.16},{-5.97,-3.16},{-5.97,-7.16}});
    p.restore();
    p.setPen(Qt::white);
    p.setFont(fontFor(10, true));
    p.drawText(QRectF(-8,-1.4,16,10), Qt::AlignCenter, QString::number(std::abs(seconds)));
}

// Reserve the reference positions for controls belonging to later phases.
// Grey glyphs have no active hit targets in the playback test.
enum Icon { Shuffle, Previous, Next, Repeat, Captions, Speaker, Full, Mini, More, Rewind, Forward, PlayToggle, NoIcon };
void controlIcon(QPainter &p, Icon icon, double x, double y, int mode,double weight,double alt=0,double active=0,int volume=100,bool preview=false) {
    const QColor ink = mode<0 ? Disabled : QColor(255,int(255-117*active),int(255-213*active));
    p.save();
    p.translate(x,y);
    p.scale(20./24, 20./24);
    p.setPen(QPen(ink, Stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    QPainterPath path;
    switch (icon) {
    case Rewind: case Forward: case PlayToggle: case NoIcon: break;
    case Previous: case Next:
        if (icon == Next) p.scale(-1,1);
        p.setPen(QPen(ink,2.2*weight,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(ink);
        p.drawPolygon(QPolygonF{{8.2,-7.4},{-1.4,0},{8.2,7.4}});
        p.drawLine(QPointF(-7.6,-7.7),QPointF(-7.6,7.7));
        break;
    case Shuffle:
        path.moveTo(-9,-5); path.lineTo(-5.5,-5); path.cubicTo(0,-5,0,5,5.5,5); path.lineTo(8,5);
        path.moveTo(-9,5); path.lineTo(-5.5,5); path.cubicTo(-3.8,5,-2.8,4.1,-2,3.1);
        path.moveTo(2,-3.1); path.cubicTo(2.8,-4.1,3.8,-5,5.5,-5); path.lineTo(8,-5);
        p.drawPath(path);
        for (int a : {-5,5}) p.drawPolyline(QPolygonF{{5.8,a-2.6},{8.4,double(a)},{5.8,a+2.6}});
        break;
    case Repeat:
        for (int i=0; i<2; ++i) {
            p.drawArc(QRectF(-7.2,-7.2,14.4,14.4),165*16,-135*16);
            p.drawPolyline(QPolygonF{{2.054,-3.842},{6.835,-2.561},{8.116,-7.342}});
            p.rotate(180);
        }
        break;
    case Captions:
        p.drawRoundedRect(QRectF(-9,-7.1,18,14.2),3.6,3.6);
        p.setPen(QPen(ink,1.5*weight*1.05,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(-6.4,.9),QPointF(1.6,.9)); p.drawLine(QPointF(3.8,.9),QPointF(6.4,.9));
        p.drawLine(QPointF(-6.4,3.7),QPointF(-2.2,3.7)); p.drawLine(QPointF(0,3.7),QPointF(6.4,3.7));
        break;
    case Speaker:
        p.scale(.96,.96); p.translate(-4,0);
        p.drawPolygon(QPolygonF{{-5.95,-3},{-1.95,-3},{1.45,-6.4},{1.45,6.4},{-1.95,3},{-5.95,3}});
        p.setOpacity(1-alt);
        path.moveTo(4,-3.4); path.quadTo(7.6,0,4,3.4);
        if(volume>50) { path.moveTo(6.4,-6.2); path.quadTo(11.4,0,6.4,6.2); }
        p.drawPath(path);
        p.setOpacity(alt);
        p.drawLine(QPointF(3.6,-3.4),QPointF(9,3.4));p.drawLine(QPointF(3.6,3.4),QPointF(9,-3.4));
        break;
    case Full:
        p.drawLine(-7,7,7,-7);
        for (int i=0; i<2; ++i) {
            p.drawPolyline(QPolygonF{{.6+1.2*alt,-7.8+1.2*alt},{7.8-6*alt,-7.8+6*alt},{7.8-1.2*alt,-.6-1.2*alt}});
            p.rotate(180);
        }
        break;
    case Mini:
        p.scale(.96,.96);
        path.moveTo(-8,-1.5); path.lineTo(-8,-5.6); path.quadTo(-8,-8,-5.6,-8);
        path.lineTo(5.6,-8); path.quadTo(8,-8,8,-5.6); path.lineTo(8,5.6);
        path.quadTo(8,8,5.6,8); path.lineTo(2,8); p.drawPath(path);
        p.drawPolyline(QPolygonF{{.7,-8},{.7,-.8},{8,-.8}});
        p.drawPolyline(QPolygonF{{-8,1.8},{.5,1.8},{.5,8}});
        p.drawLine(QPointF(.5,1.8),QPointF(-8,8));
        break;
    case More:
        p.setPen(Qt::NoPen); p.setBrush(ink);
        for (double dx : {-6.5,0.,6.5}) p.drawEllipse(QPointF(dx,0),1.65,1.65);
    }
    if (icon==Repeat && alt>.01) {
        p.setOpacity(alt);
        auto font=fontFor(9);font.setWeight(QFont::Bold);p.setFont(font);
        p.drawText(QRectF(-5,-5,10,10),Qt::AlignCenter,"1");
        p.setOpacity(1);
    }
    if (mode<=0 && (icon == Shuffle || icon == Repeat)) {
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.setPen(QPen(preview?QColor("#242731"):QColor(28,28,28,178),3.8+.8*weight,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(-9,-9,9,9);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(QPen(ink,Stroke,Qt::SolidLine,Qt::RoundCap));p.drawLine(-9,-9,9,9);
    }
    p.restore();
}

// Python's AppStyle uses 20 logical pixels for menu icons.
class PlayerStyle final : public QProxyStyle {
public:
    PlayerStyle():QProxyStyle("Fusion") {}
    int pixelMetric(PixelMetric metric,const QStyleOption *option,const QWidget *widget) const override {
        if(metric==PM_SmallIconSize && qobject_cast<const QMenu*>(widget)) return 20;
        return QProxyStyle::pixelMetric(metric,option,widget);
    }
};

class Video final : public QWidget {
    Session *session;
    QString title;
    const bool probe;
    shell::Window *host;
    bool preview = false, muted = false, wasMaximized = false;
    bool picturePressed=false;
    enum class Gesture { Click, Seek, Volume, Ignore };
    Gesture gesture=Gesture::Click;
    QPoint origin;
    qint64 startTime = 0;
    int volume = 100, startVolume = 100;
    QTimer click;
    QElapsedTimer wheelTime,positionAge;
    qint64 wheelTarget=0,heldTime=0,glideFrom=0;
    QImage barLayer;
    shell::VolumeBox *popup=nullptr;
    Frame frame{};
    QString path;
    qint64 fileSize=0, resume=0;
    int audio=-2, spu=-1; // Each new video starts with subtitles off.
    bool completed=false, fallback=false, sought=false, retried=false, tracksPending=false;
    QElapsedTimer opening, saved;
    VideoSurface surface;
    bool software=qEnvironmentVariableIntValue("SIMPLE_PLAYER_SOFTWARE")==1;
    bool nativeRequested=false;
    double appliedAspect=0;
    QElapsedTimer statsAge,nativeWait,controlsAge,lostOutput;
    bool hasPicture() const {return frame.native ? frame.count>0 : frame.pixels!=nullptr;}
#include "playback.hpp"
#include "mini.hpp"

    void start(qint64 position) {
        wakeTimer();
        finishCaptures();
        previewContent={0,0,1,1};
        surface.hide();
        statsAge.invalidate();
        nativeWait.invalidate();
        lostOutput.invalidate();
        appliedAspect=0;
        snapshotFrame=0;
        previewScan.invalidate();
        resumeFrame=0;
        waitingForResumeFrame=false;
        if(host) {
            diagnostics::playStart=diagnostics::elapsed.elapsed();
            diagnostics::frame=0;
            diagnostics::log("Opening media");
        }
        if(host) host->setPlaybackBusy(true);
        frame={};
        wheelTime.invalidate();positionAge.invalidate();
        drawn=false;
        opening.start();
        trackAttempts=0;
        tracksPending=audio>=-1 || spu>=-1 || !audioPref.isEmpty() || !subPref.isEmpty();
        nativeRequested=host && host->prefs->hardwareAcceleration && !software &&
            surface.create(reinterpret_cast<HWND>(host->winId()));
        rs_open(session,QDir::toNativeSeparators(path).toUtf8().constData(),position,subSize,host?host->prefs->output:0,
                nativeRequested?reinterpret_cast<quintptr>(surface.target):0,volume,muted);
    }
    int skip(bool back) const {
        return back ? -(host?host->prefs->rewind:10) : (host?host->prefs->forward:30);
    }
    void toggle() {
        wakeTimer();
        if(frame.state==Ended) restart();
        else rs_toggle(session);
    }
    void advance(bool back=false) {
        if(!host) return;
        auto file=host->library->adjacent(back);
        if(back && (frame.time>3000 || file.isEmpty())) {restart();return;}
        if(!file.isEmpty()) QTimer::singleShot(0,this,[this,file]{host->library->launch(file,preview);});
    }
    void seekTo(qint64 time) {
        wakeTimer();
        wheelTime.invalidate();
        rs_seek(session,time);
    }
    void restart() {
        if(host) host->library->replay();
        completed=false;
        resume=0;
        saved.invalidate();
        if(frame.state==Ended) start(0); // discard the original VLC start-time option
        else seekTo(0);
    }
    QElapsedTimer lastSnapshot;
    quint64 snapshotFrame=0;
    void save(bool periodic=false) {
        if(!host || !host->prefs->history || completed || resume || !drawn) return;
        if(frame.state==Ended || (frame.length>0 && frame.time>=frame.length*shell::History::Finished)) {
            completed=true;
            host->rememberMember(path);
            host->history.update(path,fileSize,{},host->inFolder(path));
            host->refreshHistory();
            return;
        }
        if((frame.state!=Playing && frame.state!=Paused) || frame.length<=0) return;
        if(!tracksPending) rs_tracks(session,&audio,&spu,false);
        const bool snapshotDue=hasPicture() && sinceDraw.elapsed()>=1500 &&
            (!periodic || !lastSnapshot.isValid() || lastSnapshot.elapsed()>=30000);
        // VLC can deliver a final frame after the pause event. Refresh that
        // thumbnail on schedule without rewriting unchanged history in between.
        bool unchanged=false;
        if(periodic && frame.state==Paused) {
            const auto row=host->history.find(path,fileSize);
            unchanged=!row.isEmpty() && row["position"].toInteger()==frame.time &&
               row["duration"].toInteger()==frame.length && row["audio"].toInt()==audio &&
               row["spu"].toInt()==spu;
            if(unchanged && (!snapshotDue || snapshotFrame==frame.count)) {
                saved.restart();
                return;
            }
        }
        if(snapshotDue) {
            auto thumb=host->history.pictureFile(path,fileSize,false);
            lastSnapshot.start();
            if(frame.native && periodic) {
                queueCapture(thumb);
            } else {
                finishCaptures();
                const auto image=currentImage(480);
                if(frame.native && preview) measureContent(image);
                if(!image.isNull() && shell::storePicture(thumb,shell::cardPicture(image)))
                    snapshotFrame=frame.count;
            }
        }
        if(!unchanged) {
            host->rememberMember(path);
            host->history.update(path,fileSize,{{"position",frame.time},{"duration",frame.length},
                                                {"audio",audio},{"spu",spu}});
        }
        host->refreshHistory();
        saved.start();
    }
    bool waitingForResumeFrame=false;
    quint64 resumeFrame=0;
    QElapsedTimer readyAt;
    void progress(int previous) {
        if((!drawn && !resume) || completed) return;
        if(resume) {
            if(frame.state!=Playing && frame.state!=Paused) return;
            if(frame.time<resume-1000) {
                if(!sought || (!retried && opening.elapsed()>=4000)) {
                    seekTo(resume);
                    retried=sought;
                    sought=true;
                } else if(fallback && opening.elapsed()>=8000) {
                    resume=0;
                }
                return;
            }
            if(!drawn && !waitingForResumeFrame) {
                waitingForResumeFrame=true;
                resumeFrame=frame.count;
                readyAt.start();
            }
            resume=0;
        }
        if(!drawn) return;
        if(tracksPending && sinceDraw.elapsed()>=700+1000*trackAttempts) restoreTracks();
        if(!saved.isValid()) saved.start();
        if(frame.state==Ended || (frame.length>0 && frame.time>=frame.length*shell::History::Finished)
           || (frame.state==Paused && previous!=Paused) ) save();
        else if(saved.elapsed()>=5000) save(true);
    }

    void changeVolume(int value, bool mute) {
        volume = qBound(0,value,host?host->prefs->boost:200);
        muted = mute;
        if(host) host->prefs->saveVolume(volume,muted);
        rs_audio(session,volume,muted);
        if(popup) popup->sync(volume,muted,host?host->prefs->boost:200);
        update();
    }
    void setVolume(int v,bool osd=true) {
        changeVolume(v,v<=0&&muted);
        if(osd) flash(QString("Volume %1%").arg(volume),volume>100);
    }
    void stepVolume(int direction) {
        int v=volume+direction*5;
        setVolume(volume<100&&v>100?100:v);
    }
    void toggleMute() {
        changeVolume(volume,!muted);
        flash(muted?"Muted":QString("Volume %1%").arg(volume));
    }
    void volumePopup() {
        if(!popup) {
            popup=new shell::VolumeBox(this);
            popup->step=[this](int d){stepVolume(d);};
            popup->change=[this](int v){setVolume(v,false);};
            popup->mute=[this]{toggleMute();};
        }
        popup->sync(volume,muted,host?host->prefs->boost:200);
        popup->openAt(mapToGlobal(QPoint(iconX(Speaker),rowY()-20)));
    }
    void fullscreen() {
        if (inMini()) toggleMini();
        if (preview) setPreview(false);
        if (window()->isFullScreen()) {
            if (wasMaximized) window()->showMaximized(); else window()->showNormal();
        } else {
            wasMaximized=window()->isMaximized();
            if(host) host->beforeFullscreen=host->saveGeometry();
            window()->showFullScreen();
        }
        if(host) host->layoutMovie();
        rs_move(session);
        unsetCursor();
        setFocus();
    }
    void setPreview(bool small) {
        if (!host) return;
        if (small && inMini()) toggleMini();
        if (small && host->isFullScreen()) fullscreen();
        if(preview!=small) {
            titleFade.stop();
            titleFade.start();
        }
        preview=small;
        syncClose({},false);
        if(small) save();
        host->present(this,small,small&&hasPicture()?picture().toAlignedRect():QRect());
        rs_move(session);
        update();
    }

    // Keep the original cadence for playback, seeking and fades.
    static constexpr int ActiveMs=16, PausedMs=48;
    QTimer timer;
    void wakeTimer() {
        if(timer.isActive() && timer.interval()!=ActiveMs) timer.setInterval(ActiveMs);
    }
    QElapsedTimer sinceDraw, lastLive;
    bool drawn = false, dragging = false, overBar = false;
    qint64 dragTime = 0;
    int step = 0;

    int barTop() const { return height() - BarHeight; }
    int rowY() const { return height() - RowBottom; }
    int trackWidth() const { return width() - SeekLeft - SeekRight; }

    // Python IconButton, FlatSlider and TimeBubble. All positions are logical.
    QVariantAnimation highlight[NoIcon],press[NoIcon],seekGrow,titleFade,blockHover;
    QVariantAnimation pauseShape,muteShape,fullShape,repeatShape,shuffleColor,repeatColor;
    bool playingIcon() const {return frame.state>=1&&frame.state<=Playing;} // VLC opening, buffering, playing
    void syncIcons() {
        auto sync=[](QVariantAnimation &anim,bool on,int ms=260){
            if(anim.endValue().toBool()!=on) shell::tween(anim,on?1:0,ms);
        };
        sync(pauseShape,playingIcon());
        sync(muteShape,muted||!volume);
        sync(fullShape,window()->isFullScreen());
        if(host) {
            sync(repeatShape,host->library->repeat==2);
            sync(repeatColor,host->library->repeat>0,220);
            sync(shuffleColor,host->library->shuffle,220);
        }
    }
    bool blockPressed=false,closePressed=false;
    Icon hot=NoIcon,down=NoIcon;
    bool onSeek=false;
    int wheelRemainder=0;
    struct TimeBubble final:QWidget {
        QString text;
        explicit TimeBubble(QWidget *parent):QWidget(parent,Qt::ToolTip|Qt::FramelessWindowHint|
                Qt::WindowTransparentForInput|Qt::NoDropShadowWindowHint) {
            setAttribute(Qt::WA_TranslucentBackground);setAttribute(Qt::WA_ShowWithoutActivating);
            setFont(fontFor(12,true));
        }
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor(255,255,255,28));p.setBrush(QColor(40,40,40,238));
            p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),6,6);
            p.setPen(Qt::white);p.drawText(rect(),Qt::AlignCenter,text);
        }
    } bubble{this};
    bool visibleButton(Icon icon) const {
        return !preview || (icon!=Rewind && icon!=Forward);
    }
    int iconX(Icon icon) const {
        if(icon>=Captions && icon<=More) return width()-LastIcon-(More-icon)*Pitch;
        int side=(icon==Shuffle || icon==Previous || icon==Rewind)?-1:1;
        int gap=(icon==Shuffle || icon==Repeat)?2:(icon==Previous || icon==Next)?1:0;
        return (width()-1)/2+(icon==PlayToggle?0:side*(SkipPitch+(gap-int(preview))*Pitch));
    }
    Icon buttonAt(QPoint pos) const {
        for(int i=0;i<NoIcon;++i) {
            auto icon=Icon(i);
            if(!visibleButton(icon)) continue;
            int radius=icon==PlayToggle?PlayRadius:20;
            if(QRect(iconX(icon)-radius,rowY()-radius,2*radius,2*radius).contains(pos)) {
                if(icon==Next && host && !host->library->canAdvance()) return NoIcon;
                return icon;
            }
        }
        return NoIcon;
    }
    bool seekAt(QPoint pos) const {
        return QRect(SeekLeft-11,barTop()+SeekY-13,trackWidth()+22,26).contains(pos);
    }
    void setHot(Icon icon) {
        if(icon==hot) return;
        if(hot!=NoIcon) {
            shell::tween(highlight[hot],0,260);
            if(hot==down) shell::tween(press[hot],0,260,1.1);
        }
        hot=icon;
        if(hot!=NoIcon) shell::tween(highlight[hot],1,180);
    }
    void setSeekHover(bool on) {
        if(on!=onSeek) {onSeek=on;shell::tween(seekGrow,on?1:0,130);}
        if(!on) bubble.hide();
    }
    void paintButton(QPainter &p,Icon icon) const {
        double h=highlight[icon].currentValue().toDouble(),d=press[icon].currentValue().toDouble();
        double scale=1-.14*d+.03*h;
        p.save();p.translate(iconX(icon),rowY());p.scale(scale,scale);
        if(icon==PlayToggle) playDisc(p,playingIcon(),h,false,pauseShape.currentValue().toDouble());
        else {
            if(h>.01 || d>.01) {
                p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,int(30*h+26*qMax(0.,d))));
                p.drawEllipse(QPointF(),18,18);
            }
            if(icon==Rewind || icon==Forward) skipIcon(p,skip(icon==Rewind));
            else {
                int mode=icon==Next?-1:0;
                if(host && icon==Shuffle) mode=int(host->library->shuffle);
                if(host && icon==Repeat) mode=host->library->repeat;
                if(host && (icon==Mini || (icon==Next && host->library->canAdvance()))) mode=0;
                double alt=icon==Full?fullShape.currentValue().toDouble():icon==Speaker?muteShape.currentValue().toDouble():
                           icon==Repeat?repeatShape.currentValue().toDouble():0;
                double active=icon==Shuffle?shuffleColor.currentValue().toDouble():icon==Repeat?repeatColor.currentValue().toDouble():0;
                controlIcon(p,icon,0,0,mode,.78,alt,active,volume,preview);
            }
        }
        p.restore();
    }
    QRect titleRect() const {
        const int x=preview?PreviewLeft+PreviewWidth+PreviewGap:16;
        const int w=iconX(Shuffle)-20-16-x;
        return QRect(x,rowY()-20,qMax(0,w),40);
    }
    QRect blockRect() const {
        const QRect label=titleRect();
        return QRect(6,label.center().y()-40,label.right()+9-6,80);
    }
    // Python ThumbPreview and SlotX. Keep the click target fixed during the spring.
    QVariantAnimation closeAppear,closeHover,closePress;
    QRect previewRect() const {return QRect(PreviewLeft,rowY()-36,PreviewWidth,72);}
    QRect closeRect() const {
        constexpr int size=28,inset=6;
        auto slot=previewRect();
        return QRect(slot.right()+1-inset-size,slot.top()+inset,size,size);
    }
    bool onClose(QPoint pos) const {
        return preview && closeAppear.endValue().toBool() && closeAppear.currentValue().toDouble()>.5
            && closeRect().contains(pos);
    }
    void syncClose(QPoint pos,bool pressed) {
        const bool show=preview && previewRect().contains(pos);
        const bool over=show && closeRect().contains(pos);
        if(closeAppear.endValue().toBool()!=show)
            shell::tween(closeAppear,show?1:0,show?220:140,show?2.4:0);
        if(closeHover.endValue().toBool()!=over) shell::tween(closeHover,over?1:0,140);
        if(closePress.endValue().toBool()!=(over&&pressed)) shell::tween(closePress,over&&pressed?1:0,90);
    }
    void paintClose(QPainter &p) const {
        const double a=closeAppear.currentValue().toDouble();
        if(a<=.01) return;
        const double h=closeHover.currentValue().toDouble(),pr=closePress.currentValue().toDouble();
        const double scale=(.6+.4*a)*(1-.1*pr);
        p.save();
        p.setOpacity(qMin(1.,a*1.6));
        p.translate(QRectF(closeRect()).center());
        p.scale(scale,scale);
        const QColor dark("#1b1617");
        auto blend=[h](QColor from,QColor to){
            auto channel=[h](int a,int b){return int(a+(b-a)*h);};
            return QColor(channel(from.red(),to.red()),channel(from.green(),to.green()),channel(from.blue(),to.blue()));
        };
        const QColor disc=blend(dark,QColor("#ff8a2a"));
        p.setPen(QPen(QColor(255,255,255,int(40*(1-h))),1));
        p.setBrush(disc.darker(100+int(35*pr)));
        p.drawEllipse(QPointF(),13.5,13.5);
        const QColor glyph=blend(Qt::white,dark);
        p.setPen(QPen(glyph,1.9,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(QPointF(-4.2,-4.2),QPointF(4.2,4.2));
        p.drawLine(QPointF(4.2,-4.2),QPointF(-4.2,4.2));
        p.restore();
    }
    void setBlockHover(bool on) {
        if(blockHover.endValue().toBool()!=on) shell::tween(blockHover,on?1:0,on?160:220);
    }
    qint64 displayTime() const {
        if(dragging) return dragTime;
        const bool playing=frame.state==Playing;
        qint64 ms=frame.time;
        if(playing && positionAge.isValid()) ms+=qMin<qint64>(250,positionAge.elapsed())*rate;
        if(wheelTime.isValid()) {
            const auto age=wheelTime.elapsed();
            const qint64 target=wheelTarget+(playing?age*rate:0);
            if(age<600 || (age<2000 && qAbs(frame.time-target)>1500)) ms=target;
            else if(playing && age<3000) ms=qMax(ms,heldTime);
        }
        return qBound<qint64>(0,ms,qMax<qint64>(0,frame.length));
    }
    QRectF previewSource;
    QElapsedTimer previewScan;
    QRectF previewContent{0,0,1,1};
    QThreadPool captures;
    quint64 captureGeneration=0;
    void measureContent(const QImage &image) {
        if(image.isNull()) return;
        auto area=shell::contentRect(image);
        const double w=image.width(),h=image.height();
        previewContent={area.x()/w,area.y()/h,area.width()/w,area.height()/h};
        previewScan.start();
    }
    void finishCaptures() {
        ++captureGeneration;
        captures.waitForDone();
    }
    // Do the occasional GPU readback off the GUI thread. Drain this worker
    // before releasing the player and discard queued results from older files.
    void queueCapture(QString thumb={}) {
        if(thumb.isEmpty() && captures.activeThreadCount()) return;
        auto source=player();
        auto generation=captureGeneration,count=frame.count;
        captures.start([this,source,generation,count,thumb]{
            auto image=nativeSnapshot(source,thumb.isEmpty()?320:480);
            QMetaObject::invokeMethod(this,[this,generation,count,thumb,image]{
                if(generation!=captureGeneration || image.isNull()) return;
                if(preview) measureContent(image);
                if(!thumb.isEmpty() && !completed && host->prefs->history &&
                   shell::storePicture(thumb,shell::cardPicture(image))) {
                    snapshotFrame=count;
                    host->refreshHistory();
                }
            },Qt::QueuedConnection);
        });
    }
    void paintBar(QPainter &screen) {
        // Composite once so a fading icon never reveals the bar underneath it.
        const double dpi=devicePixelRatioF();
        const QSize pixels(int(std::nearbyint(width()*dpi)),int(std::nearbyint(BarHeight*dpi)));
        if(barLayer.size()!=pixels) barLayer=QImage(pixels,QImage::Format_ARGB32_Premultiplied);
        barLayer.setDevicePixelRatio(dpi);
        barLayer.fill(preview?QColor("#242731"):QColor(28,28,28,178));
        QPainter p(&barLayer);
        p.translate(0,-barTop());
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        const double hover=blockHover.currentValue().toDouble();
        if(hover>.003) {
            p.setPen(Qt::NoPen);
            p.setBrush(preview?QColor(55,50,52,int(255*hover)):QColor(255,255,255,int(26*hover)));
            p.drawRoundedRect(blockRect(),6,6);
        }
        if(preview && hasPicture()) {
            p.fillRect(QRectF(0,0,width(),1/devicePixelRatioF()),QColor("#241A18"));
            QRectF slot(previewRect());
            QPainterPath clip; clip.addRoundedRect(slot,4,4);
            p.save(); p.setClipPath(clip);
            if(frame.native) {
                p.setCompositionMode(QPainter::CompositionMode_Clear);
                p.fillRect(slot,Qt::transparent);
            } else {
                QImage image=currentImage();
                if(!previewScan.isValid() || previewScan.elapsed()>2000) {
                    auto small=image.scaledToWidth(320);
                    auto area=shell::contentRect(small);
                    previewSource=QRectF(area.x()*image.width()/double(small.width()),area.y()*image.height()/double(small.height()),
                        area.width()*image.width()/double(small.width()),area.height()*image.height()/double(small.height()));
                    previewScan.start();
                }
                QSizeF crop(previewSource.width()*ratio()*image.height()/image.width(),previewSource.height());
                crop.scale(slot.size(),Qt::KeepAspectRatioByExpanding);
                p.drawImage(QRectF(slot.center()-QPointF(crop.width()/2,crop.height()/2),crop),image,previewSource);
            }
            p.restore();
            paintClose(p);
        }
        const qint64 ms=displayTime();
        double marker=ms;
        if(!dragging && wheelTime.isValid() && wheelTime.elapsed()<150)
            marker=wheelTarget+(glideFrom-wheelTarget)*std::pow(1-wheelTime.elapsed()/150.,3);
        const double fraction = frame.length > 0 ? qBound(0., marker / frame.length, 1.) : 0.;
        const double x = SeekLeft + fraction * trackWidth(), sy = barTop() + SeekY;
        p.setPen(Qt::NoPen);
        const double g=seekGrow.currentValue().toDouble(),r=2+g;
        p.setBrush(QColor("#949494"));
        p.drawRoundedRect(QRectF(SeekLeft,sy-r,trackWidth(),2*r),r,r);
        p.setBrush(Accent);
        p.drawRoundedRect(QRectF(SeekLeft,sy-r,x-SeekLeft,2*r),r,r);
        p.setBrush(QColor("#454545"));p.drawEllipse(QPointF(x,sy),10.4+1.5*g,10.4+1.5*g);
        p.setBrush(Accent);p.drawEllipse(QPointF(x,sy),5.2+.5*g,5.2+.5*g);
        p.setPen(Qt::white);
        p.setFont(fontFor(12));
        p.drawText(QRectF(16,sy-13,50,26),Qt::AlignLeft|Qt::AlignVCenter,clockText(ms));
        p.drawText(QRectF(width()-66,sy-13,50,26),Qt::AlignRight|Qt::AlignVCenter,clockText(preview?frame.length:frame.length-ms));
        p.setFont(fontFor(20,true));
        p.save();
        if(titleFade.state()==QAbstractAnimation::Running)
            p.setOpacity(p.opacity()*titleFade.currentValue().toDouble());
        p.drawText(titleRect(), Qt::AlignLeft|Qt::AlignVCenter,
                   p.fontMetrics().elidedText(title,Qt::ElideRight,titleRect().width()));
        p.restore();
        for(int i=0;i<NoIcon;++i) if(visibleButton(Icon(i))) paintButton(p,Icon(i));
        p.restore();
        p.end();
        screen.save();
        const auto amount=preview?1.:frame.opacity;
        screen.setOpacity(amount);
        screen.drawImage(QPointF(0,barTop()+std::nearbyint(shell::BarDrift*(1-amount))),barLayer);
        screen.restore();
    }

    // Python LoadingCover, driven by the existing 16 ms playback timer.
    static constexpr int LoadDelay=250, LoadTurn=1500;
    void paintLoader(QPainter &p) const {
        auto elapsed=opening.elapsed()-LoadDelay;
        if(elapsed<0) return;
        double d=qBound(72.,qMin(width(),height())*.22,160.);
        double stroke=d/14, r=(d-stroke)/2, tri=.15*d;
        p.setRenderHint(QPainter::Antialiasing);
        p.translate(width()/2.,height()/2.);
        p.setPen(QPen(QColor("#454545"),stroke));
        p.drawEllipse(QPointF(),r,r);
        QColor white(255,255,255,245);
        p.setPen(QPen(white,2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(white);
        p.drawPolygon(QPolygonF{{-.7*tri,-tri},{-.7*tri,tri},{1.1*tri,0}});
        p.setBrush(Qt::NoBrush);
        p.rotate((elapsed%LoadTurn)*360./LoadTurn);
        constexpr int span=95;
        double angle=qDegreesToRadians(double(span));
        QLinearGradient arc(QPointF(0,-r),QPointF(r*std::sin(angle),-r*std::cos(angle)));
        arc.setStops({{0,0xffed7525},{.25,0xffe15a60},{.55,0xffbf3886},{1,0xff6f2e84}});
        p.setPen(QPen(QBrush(arc),stroke,Qt::SolidLine,Qt::RoundCap));
        p.drawArc(QRectF(-r,-r,2*r,2*r),90*16,-span*16);
    }
    void paintNotice(QPainter &p) {
        if(!preview && !notice.isEmpty()) {
            p.save();p.setOpacity(noticeFade.currentValue().toDouble());
            p.setRenderHint(QPainter::Antialiasing);p.setFont(shell::font(16,true));
            int w=qMax(100,p.fontMetrics().horizontalAdvance(notice)+40);
            QRect box(width()/2-w/2,24,w,40);
            p.setPen(Qt::NoPen);p.setBrush(QColor(28,28,28,230));p.drawRoundedRect(box,9,9);
            p.setPen(noticeAccent?QColor("#ff8a2a"):QColor(Qt::white));p.drawText(box,Qt::AlignCenter,notice);p.restore();
        }
    }
    QRect physical(QRectF r) const {
        const auto dpi=devicePixelRatioF();
        return QRectF(r.topLeft()*dpi,r.size()*dpi).toRect();
    }
    void nativeLayout() {
        if(!frame.native || !drawn || !isVisible() || window()->isMinimized()) return;
        const auto origin=mapTo(host,QPoint());
        auto clip=mask().isEmpty()?rect():mask().boundingRect();
        QRectF dest=picture();
        if(preview && height()<=BarHeight) {
            const QRectF slot=previewRect();
            clip=slot.toRect();
            if(!previewScan.isValid() || (frame.state==Playing && previewScan.elapsed()>2000)) {
                previewScan.start();
                queueCapture();
            }
            const double scale=qMax(slot.width()/(ratio()*previewContent.width()),
                                    slot.height()/previewContent.height());
            auto centre=previewContent.center();
            dest=QRectF(slot.center()-QPointF(centre.x()*ratio()*scale,centre.y()*scale),
                        QSizeF(ratio()*scale,scale));
        }
        if(appliedAspect!=aspect) {
            appliedAspect=aspect;
            const auto value=QByteArray::number(qRound(aspect*10000))+":10000";
            libvlc_video_set_aspect_ratio(player(),aspect>0?value.constData():nullptr);
        }
        surface.place(physical(clip.translated(origin)),physical(dest.translated(origin)));
    }
    // The normal Qt caption keeps all its hit targets. Mirror its paint above
    // VLC only while visible, outside the widget's own paint event.
    void nativeCaption() {
        auto &layer=surface.top;
        auto caption=host->playbackCaption();
        bool visible=!preview && !inMini() && caption->isVisible();
        if(!visible && (preview || notice.isEmpty())) {layer.hide();return;}
        const auto area=physical(QRect(0,0,width(),notice.isEmpty()?shell::Caption:64));
        if(!layer.prepare(area.size(),devicePixelRatioF())) {surface.failed=true;return;}
        QPainter p(&layer.image);
        paintNotice(p);
        if(visible) caption->render(&p,caption->pos(),QRegion(),QWidget::DrawChildren);
        p.end();
        if(!layer.show(area.topLeft())) surface.failed=true;
    }
    void nativeControls() {
        auto &layer=surface.bottom;
        if(!inMini() && !preview && frame.opacity==0) {layer.hide();return;}
        const auto area=inMini()?rect():QRect(0,barTop(),width(),BarHeight);
        const auto pixels=physical(area.translated(mapTo(host,QPoint())));
        if(!layer.prepare(pixels.size(),devicePixelRatioF())) {surface.failed=true;return;}
        QPainter p(&layer.image);
        p.translate(0,-area.y());
        if(inMini()) paintMini(p);
        else paintBar(p);
        p.end();
        if(!layer.show(pixels.topLeft())) surface.failed=true;
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (!hasPicture() || (resume && opening.elapsed()<8000) ||
            (waitingForResumeFrame && frame.count==resumeFrame && readyAt.elapsed()<1000)) {
            p.fillRect(rect(),Qt::black);
            paintLoader(p);
            return;
        }
        waitingForResumeFrame=false;
        if(frame.native) {
            p.fillRect(rect(),Qt::black);
            nativeControls();
        } else {
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            const auto dest=picture();
            const auto image=(!preview || height()>BarHeight) ? currentImage() : QImage();
            // RGB32 covers the picture. Clear only the bars, overlapping a
            // logical pixel at fractional edges to avoid seams at 125% DPI.
            if(image.isNull()) p.fillRect(rect(),Qt::black);
            else {
                const auto inside=dest.adjusted(1,1,-1,-1).toRect();
                for(const auto &bar : QRegion(rect()).subtracted(inside))
                    p.fillRect(bar,Qt::black);
                p.drawImage(dest,image);
            }
            if(inMini()) paintMini(p);
            else if (preview || frame.opacity > 0) paintBar(p);
            paintNotice(p);
        }
        p.end();
        if (!drawn) {
            drawn = true;
            sinceDraw.start();
            rs_first_draw(session);
            rs_audio(session,volume,muted);
            if(host && player()) {
                if(rate!=1) libvlc_media_player_set_rate(player(),rate);
                if(audioMs) libvlc_audio_set_delay(player(),audioMs*1000LL);
                if(subMs) libvlc_video_set_spu_delay(player(),subMs*1000LL);
                for(const auto &file:std::as_const(external)) attachSubtitle(file);
                applyEq();
                if(pauseOnOpen) {libvlc_media_player_set_pause(player(),1);pauseOnOpen=false;}
            }
        }
    }

    void drag(double x) {
        dragTime = qBound(0., (x-SeekLeft)/trackWidth(), 1.) * frame.length;
        if (frame.state == Paused && (!lastLive.isValid() || lastLive.elapsed() >= 100)) {
            seekTo(dragTime);
            lastLive.start();
        }
        update();
    }

    void showTarget(QMouseEvent *e) {
        qint64 ms=qBound(0.,(e->position().x()-SeekLeft)/trackWidth(),1.)*frame.length;
        bubble.text=clockText(ms);
        bubble.resize(bubble.fontMetrics().horizontalAdvance(bubble.text)+18,24);
        bubble.move(mapToGlobal(QPoint(int(e->position().x())-bubble.width()/2,barTop()+SeekY-13-30)));
        bubble.show();bubble.update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (probe) return;
        rs_move(session);
        if(inMini()) {
            auto global=e->globalPosition().toPoint();
            if(!(e->buttons()&Qt::LeftButton)) miniPress=MiniHit::None;
            if(miniPress==MiniHit::Picture && (global-origin).manhattanLength()>6) {
                miniPress=MiniHit::Moving;
                if(window()->windowHandle()->startSystemMove()) miniPress=MiniHit::None;
            }
            if(miniPress==MiniHit::Moving) window()->move(global-miniOffset);
            return;
        }
        overBar=(preview || frame.opacity>0) && e->pos().y()>=barTop();
        if(preview) syncClose(e->pos(),e->buttons()&Qt::LeftButton);
        setBlockHover(overBar && blockRect().contains(e->pos()));
        setHot(overBar?buttonAt(e->pos()):NoIcon);
        setSeekHover(dragging || (overBar && seekAt(e->pos())));
        if (picturePressed) {
            QPoint delta=e->pos()-origin;
            // Python locks the gesture once either axis travels 12 logical pixels.
            if(gesture==Gesture::Click && qMax(qAbs(delta.x()),qAbs(delta.y()))>=12) {
                click.stop();
                if(qAbs(delta.x())>1.2*qAbs(delta.y()))
                    gesture=frame.length>0 && startTime>=0 ? Gesture::Seek : Gesture::Ignore;
                else gesture=origin.x()>width()/2 ? Gesture::Volume : Gesture::Ignore;
            }
            if(gesture==Gesture::Seek) {
                const auto offset=delta.x()*qMin<qint64>(120000,frame.length)/width();
                dragTime=qBound<qint64>(0,startTime+offset,qMax<qint64>(0,frame.length-500));
                const auto seconds=(dragTime-startTime)/1000;
                flash(QString("%1   %2%3s").arg(clockText(dragTime),seconds<0?"−":"+").arg(qAbs(seconds)));
                if(frame.state==Paused && (!lastLive.isValid() || lastLive.elapsed()>=100)) { seekTo(dragTime); lastLive.start(); }
            }
            if(gesture==Gesture::Volume) setVolume(int(std::nearbyint(startVolume-delta.y()*100./(.7*height()))));
        }
        if (dragging) drag(e->position().x());
        if(overBar && titleRect().contains(e->pos()) && QFontMetrics(fontFor(20,true)).horizontalAdvance(title)>titleRect().width())
            shell::NameTip::request(this,title,titleRect(),true);
        else shell::NameTip::cancel(this);
        if(onSeek)
            showTarget(e);
        update();
    }
    void leaveEvent(QEvent *) override {
        shell::NameTip::cancel(this);
        overBar=false;syncClose({},false);setBlockHover(false);setHot(NoIcon);if(!dragging) setSeekHover(false);
    }
    bool emptyVideo(QPoint pos) const {
        if(preview || !rect().contains(pos)) return false;
        if(inMini()) return miniHit(pos)==MiniHit::Picture;
        return pos.y()<barTop() || frame.opacity==0;
    }
    bool eventFilter(QObject *obj,QEvent *event) override {
        // Qt normally replays an outside menu press to the underlying widget.
        // Suppress that press only on the picture, keeping control clicks intact.
        if(menu && event->type()==QEvent::MouseButtonPress) {
            auto mouse=static_cast<QMouseEvent*>(event);
            auto global=mouse->globalPosition().toPoint();
            if(mouse->button()==Qt::LeftButton && emptyVideo(mapFromGlobal(global)) &&
               !menu->geometry().contains(global)) {
                const auto children=menu->findChildren<QMenu*>();
                for(auto child:children)
                    if(child->isVisible() && child->geometry().contains(global)) return false;
                menu->setAttribute(Qt::WA_NoMouseReplay);
                for(auto child:children) child->setAttribute(Qt::WA_NoMouseReplay);
                menu->close();
                mouse->accept();
                return true;
            }
        }
        return QWidget::eventFilter(obj,event);
    }
    void mousePressEvent(QMouseEvent *e) override {
        shell::NameTip::cancel(this);
        if(e->button()==Qt::LeftButton && emptyVideo(e->pos())) {
            bool dismissed=false;
            for(auto dialog:findChildren<QDialog*>(QString(),Qt::FindDirectChildrenOnly)) {
                if(dialog->isVisible() && (dialog==equalizer || dialog->objectName()=="playbackProperties"))
                    dismissed |= dialog->close();
            }
            if(dismissed) {e->accept();return;}
        }
        if(!probe && drawn && e->button()==Qt::RightButton) {showMenu(false,e->globalPosition().toPoint());return;}
        if (probe || e->button() != Qt::LeftButton || !drawn) return;
        rs_move(session);
        if(inMini()) {
            miniPress=miniHit(e->position());
            origin=e->globalPosition().toPoint();
            miniOffset=origin-window()->frameGeometry().topLeft();
            if(miniPress==MiniHit::Caption && !window()->windowHandle()->startSystemMove())
                miniPress=MiniHit::Moving;
            return;
        }
        const int y = e->pos().y();
        if (!preview && (y < barTop() || frame.opacity == 0)) {
            picturePressed=true; gesture=Gesture::Click;
            origin=e->pos(); startTime=frame.time; startVolume=volume; return;
        }
        if(host && blockRect().contains(e->pos())) {
            closePressed=onClose(e->pos());
            if(preview) syncClose(e->pos(),true);
            blockPressed=!closePressed;
            return;
        }
        if(seekAt(e->pos())) {
            dragging=true;setSeekHover(true);drag(e->position().x());showTarget(e);
        } else {
            down=buttonAt(e->pos());
            if(down!=NoIcon) shell::tween(press[down],1,80);
        }
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if((blockPressed || closePressed) && e->button()==Qt::LeftButton) {
            bool close=closePressed && onClose(e->pos());
            bool open=blockPressed && blockRect().contains(e->pos()) && !onClose(e->pos());
            syncClose(e->pos(),false);
            blockPressed=closePressed=false;
            if(close) {
                save();
                host->stopRemoved();
            } else if(open) setPreview(!preview);
            return;
        }
        if(down!=NoIcon && e->button()==Qt::LeftButton) {
            Icon action=down;down=NoIcon;
            shell::tween(press[action],0,420,2.4);
            if(action!=buttonAt(e->pos())) return;
            switch(action) {
            case Previous:case Next: advance(action==Previous);break;
            case Shuffle:case Repeat: if(host) host->library->mode(action==Shuffle);update();break;
            case Mini:toggleMini();break;
            case Full:fullscreen();break;
            case Speaker:volumePopup();break;
            case Captions:case More:showMenu(action==Captions);break;
            case PlayToggle:toggle();break;
            case Rewind:case Forward:seekTo(frame.time+skip(action==Rewind)*1000);break;
            case NoIcon:break;
            }
            return;
        }
        if(inMini() && e->button()==Qt::LeftButton) {
            auto hit=miniHit(e->position());
            if(miniPress==MiniHit::Picture&&rect().contains(e->pos())&&hit!=MiniHit::Close&&hit!=MiniHit::Caption)
                hit=MiniHit::Picture;
            if(hit==miniPress&&rect().contains(e->pos())) {
                switch(hit) {
                case MiniHit::Play: case MiniHit::Picture: toggle(); break;
                case MiniHit::Prev: advance(true); break;
                case MiniHit::Next: if(host->library->canAdvance()) advance(); break;
                case MiniHit::Expand: toggleMini(); break;
                case MiniHit::Close: host->close(); break;
                default: break;
                }
            }
            miniPress=MiniHit::None;
            return;
        }
        if(picturePressed && e->button()==Qt::LeftButton) {
            picturePressed=false;
            if(gesture==Gesture::Seek) seekTo(dragTime);
            else if(gesture==Gesture::Click) click.start(230);
        }
        if (dragging && e->button() == Qt::LeftButton) {
            dragging = false;setSeekHover(seekAt(e->pos()));
            seekTo(dragTime);
        }
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        if(inMini()) {mousePressEvent(e);return;}
        if(!preview && e->button()==Qt::LeftButton && e->pos().y()<barTop()) {
            click.stop(); picturePressed=false; fullscreen();
        } else QWidget::mouseDoubleClickEvent(e);
    }
    void wheelEvent(QWheelEvent *e) override {
        auto d=e->angleDelta();
        bool horizontal=qAbs(d.x())>qAbs(d.y());
        if(horizontal || (!inMini() && seekAt(e->position().toPoint()))) {
            if(horizontal && wheelTime.isValid() && wheelTime.elapsed()<80) return;
            if(dragging || frame.length<=0) return;
            int steps=d.x()>0?1:-1;
            if(!horizontal) {
                if(wheelRemainder*d.y()<0) wheelRemainder=0;
                wheelRemainder+=d.y();steps=wheelRemainder/120;wheelRemainder%=120;
                if(!steps) return;
            }
            glideFrom=displayTime();
            if(!wheelTime.isValid() || wheelTime.elapsed()>=500) {
                if(frame.time<0) return;
                wheelTarget=frame.time;
            }
            wheelTarget=qBound<qint64>(0,wheelTarget+steps*5000,qMax<qint64>(0,frame.length-500));
            wakeTimer();
            rs_seek(session,wheelTarget); wheelTime.restart();
        } else if(d.y()) stepVolume(d.y()>0?1:-1);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if (probe) return;
        // Qt marks the numeric keypad Enter and navigation keys with KeypadModifier.
        if(e->modifiers() & ~Qt::KeypadModifier) return QWidget::keyPressEvent(e);
        switch (e->key()) {
        case Qt::Key_S: screenshot();break;
        case Qt::Key_J: delay(true,-50);break;
        case Qt::Key_K: delay(true,50);break;
        case Qt::Key_G: delay(false,-50);break;
        case Qt::Key_H: delay(false,50);break;
        case Qt::Key_BracketLeft: speed(rate-.25f);break;
        case Qt::Key_BracketRight: speed(rate+.25f);break;
        case Qt::Key_N: advance(); break;
        case Qt::Key_P: advance(true); break;
        case Qt::Key_M: toggleMute(); break;
        case Qt::Key_Up: stepVolume(1); break;
        case Qt::Key_Down: stepVolume(-1); break;
        case Qt::Key_F: case Qt::Key_Enter: case Qt::Key_Return: fullscreen(); break;
        case Qt::Key_Space: if (!e->isAutoRepeat()) toggle(); break;
        case Qt::Key_Left: seekTo(frame.time+skip(true)*1000); break;
        case Qt::Key_Right: seekTo(frame.time+skip(false)*1000); break;
        default: QWidget::keyPressEvent(e);
        }
    }

    // The probe captures this widget only, using a fresh working directory
    // supplied by the test runner. No display capture or global input hooks.
    void measure() {
        const auto ms = sinceDraw.elapsed();
        if (ms > 15000) { QApplication::exit(3); return; }
        auto snapshot = [&](const char *name) {
            QFile file(QString::fromLatin1(name)+".png");
            if (!file.open(QIODevice::WriteOnly|QIODevice::NewOnly) || !grab().save(&file,"PNG")) {
                QApplication::exit(4);
            }
            std::fprintf(stderr, "%s %lld %llu %lld %.3f %d %d %d\n",
                name,ms,frame.count,frame.time,frame.opacity,frame.state,width(),height());
        };
        if (step == 0 && ms >= 500) { snapshot("shown"); ++step; }
        if (step == 1 && frame.opacity < .75 && frame.opacity > .25) { snapshot("fading"); ++step; }
        if (step == 2 && frame.opacity == 0) { snapshot("hidden"); ++step; }
        if (step == 3 && ms >= 8000) { snapshot("playing"); rs_toggle(session); ++step; }
        if (step == 4 && frame.state == Paused && frame.opacity == 1) {
            snapshot("paused");
            frame.opacity=0;
            snapshot("paused-clean");
            frame.opacity=1;
            resize(1010,628); ++step;
        }
        if (step == 5 && ms >= 9300) { snapshot("resized"); rs_toggle(session); ++step; }
        if (step == 6 && ms >= 10700 && frame.state == Playing) {
            snapshot("resumed"); rs_seek(session, 22000); ++step;
        }
        if (step == 7 && frame.time >= 21500 && frame.time < 24000 && frame.state == Playing) {
            snapshot("seeked"); ++step; QApplication::quit();
        }
    }
    void nativeProgress() {
        // Confirm a displayed picture before releasing the loader. Playback
        // state alone can also mean a working audio track with no picture.
        if(!nativeWait.isValid() && frame.state==Playing) nativeWait.start();
        if(statsAge.isValid() && statsAge.elapsed()<(drawn?200:32)) return;
        statsAge.start();
        if(drawn && frame.state==Playing && !libvlc_media_player_has_vout(player())) {
            if(!lostOutput.isValid()) lostOutput.start();
            if(lostOutput.elapsed()>=3000) surface.failed=true;
        } else lostOutput.invalidate();
        auto media=libvlc_media_player_get_media(player());
        if(!media) return;
        libvlc_media_stats_t stats{};
        if(libvlc_media_get_stats(media,&stats) && stats.i_displayed_pictures>0) {
            frame.count=stats.i_displayed_pictures;
            unsigned w=0,h=0;
            if(!libvlc_video_get_size(player(),0,&w,&h) && w && h &&
               (w!=frame.width || qAbs(int(h)-int(frame.height))>=32)) {
                frame.width=w;frame.height=h;frame.aspect=double(w)/h;
            }
        }
        libvlc_media_release(media);
    }
    bool canClipPicture() const {
        // At 4K the comparison cost outweighed the saved painting. For large
        // reductions or offset pictures Qt can sample differently when clipped.
        if (!frame.receiver || !drawn || !frame.pixels || frame.width*frame.height>1920*1080 ||
            frame.opacity!=0 || preview || inMini() || !notice.isEmpty() || waitingForResumeFrame ||
            !isVisible() || window()->isMinimized()) return false;
        const auto dest=picture();
        const double dpr=devicePixelRatioF();
        return dest.left()==0 && dest.width()*dpr>frame.width*0.5 && dest.height()*dpr>frame.height*0.5;
    }

    void updatePicture() {
        if (!frame.compare || frame.changed>=frame.width) {
            update();
            return;
        }
        if (!frame.changed) return;
        // Include a source pixel for bilinear filtering, then round outward
        // at fractional DPI. Clipping the left edge changes Qt's rounding.
        const int right=qCeil((frame.changed+1)*double(width())/frame.width)+1;
        update(0,0,right,height());
    }

    void tick() {
        const auto oldTime=frame.time;
        const auto oldCount = frame.count;
        const auto oldOpacity = frame.opacity;
        const int oldState = frame.state;
        frame.receiver=host && !frame.native && oldState==Playing ? reinterpret_cast<quintptr>(this) : 0;
        frame.compare=canClipPicture();
        const char *error = rs_update(session,&frame,!probe && (preview||(host&&host->overCaption())||overBar||dragging||picturePressed||(menu && menu->isVisible())||(popup && popup->isVisible())),
            host?host->prefs->delay*1000:3000,!host||host->prefs->paused);
        if(!error && frame.native && player()) nativeProgress();
        // Allow slow media parsing and driver initialization before timing the
        // first displayed picture. Session::update also bounds startup overall.
        const bool missingPicture=!frame.count && (frame.state==Ended ||
            (nativeWait.isValid() && nativeWait.elapsed()>=6000));
        if(nativeRequested && (error || (frame.native && (surface.failed || missingPicture)))) {
            diagnostics::log(QString("Native video unavailable (%1), retrying with software output")
                .arg(error?QString::fromUtf8(error):surface.failed?"surface":"no displayed picture"));
            software=true;
            if(drawn && player()) reloadEngine();
            else start(resume);
            return;
        }
        if(resume && !fallback && (error || opening.elapsed()>=8000)) {
            fallback=true;
            sought=retried=false;
            start(0);
            return;
        }
        if(error) {
            if(host) diagnostics::log(QString::fromUtf8(error));
            if(host) host->keepAwake(false);
            timer.stop();
            std::fprintf(stderr,"error %s\n",error);
            if (probe) QApplication::exit(1);
            else {
                QMessageBox::critical(this,"Simple Player",QString::fromUtf8(error));
                if(inMini()) toggleMini();
                if(host->isFullScreen()) fullscreen();
                finishCaptures(); surface.hide();
                frame={}; rs_stop(session); host->library->current.clear(); host->library->refresh(); host->present(nullptr,false); hide();
            }
            return;
        }
        if(oldTime!=frame.time || oldState!=frame.state) positionAge.start();
        if(wheelTime.isValid() && wheelTime.elapsed()<2000) heldTime=displayTime();
        if(host && oldCount!=frame.count) {
            diagnostics::frame=frame.count;
            if(diagnostics::trace) diagnostics::record("Video");
        }
        if(host && oldState!=frame.state) {
            diagnostics::state=frame.state;
            host->keepAwake(frame.state==libvlc_Opening || frame.state==libvlc_Buffering || frame.state==Playing);
            diagnostics::log(QString("VLC state %1, keep awake %2").arg(frame.state).arg(host->awake));
            host->setPlaybackBusy(frame.state!=Paused && frame.state!=Ended);
        }
        if(host) progress(oldState);
        if(host && oldState!=Ended && frame.state==Ended) {
            if(host->library->repeat==2) {restart();return;}
            if(host->library->autoplay) advance();
        }
        // VLC presents every native frame. Only refresh the progress strip
        // here, leaving input and animation updates at their original cadence.
        const bool refreshProgress=frame.native && frame.state==Playing &&
            (preview || frame.opacity>0 || inMini()) && (!controlsAge.isValid() || controlsAge.elapsed()>=32);
        if(refreshProgress) controlsAge.start();
        const bool videoChanged=frame.native ? (!drawn && frame.count) || refreshProgress : oldCount!=frame.count;
        if (waitingForResumeFrame || (!hasPicture() && opening.elapsed()>=LoadDelay) || oldOpacity != frame.opacity || oldState != frame.state ||
            (frame.state==Paused && oldTime!=frame.time) ||
            (wheelTime.isValid() && wheelTime.elapsed()<200))
            update();
        else if (videoChanged) updatePicture();
        if (probe && drawn) measure();
        syncIcons();
        if(inMini()) tickMini();
        else if(host && !preview) host->showPlaybackCaption(frame.opacity);
        if(frame.native && drawn && isVisible() && !window()->isMinimized()) {
            nativeLayout();
            nativeCaption();
        }
        if (!probe) {
            const auto shape=!inMini() && !preview && frame.opacity==0 ? Qt::BlankCursor :
                !inMini() && (onSeek || hot!=NoIcon || closeAppear.endValue().toBool())?Qt::PointingHandCursor:Qt::ArrowCursor;
            if(cursor().shape()!=shape) setCursor(shape);
            const bool resting=drawn && frame.state==Paused && frame.opacity==1 && host && host->prefs->paused &&
                !inMini() && !dragging && !picturePressed && !waitingForResumeFrame &&
                positionAge.isValid() && positionAge.elapsed()>500 && (!wheelTime.isValid() || wheelTime.elapsed()>2000);
            const int interval=resting?PausedMs:ActiveMs;
            if(timer.isActive() && timer.interval()!=interval) timer.setInterval(interval);
        }
        if (probe && frame.state == Ended) QApplication::quit();
    }

public:
    void minimizeVideo() {setPreview(true);}
    bool alreadyPlaying(const QString &file) {
        if(!isVisible() || frame.state!=Playing || QFileInfo(file)!=QFileInfo(path)) return false;
        if(preview) setPreview(false);
        return true;
    }
    void setDisplayName(QString name) {title=name;update();}
    void addSubtitles(const QStringList &files) {
        if(!drawn || !player()) {
            external+=shell::cleanFiles(files,external);
            return;
        }
        for(const auto &file:files) attachSubtitle(file);
    }
    QPair<qint64,QImage> picture(QString file) const {
        if(path.compare(file,Qt::CaseInsensitive) || !hasPicture() || (frame.state!=Playing && frame.state!=Paused))
            return {-1,QImage()};
        return {frame.time,currentImage(480).copy()};
    }
    void frameReady() {
        if (timer.isActive() && !frame.native && frame.state==Playing) tick();
    }
    void finish(bool remember=true) {
        finishCaptures();
        if(host) host->keepAwake(false);
        timer.stop(); click.stop();
        if(menu) menu->close();
        tools.sync();
        if(remember) save();
        surface.hide();
    }
    void setting(QString key) {
        if(key=="boost") changeVolume(volume,muted);
        if(key=="hardwareAcceleration") {
            if(player()) reloadEngine();
            else start(resume);
        } else if(key=="subtitleSize" || key=="output") {
            subSize=host->prefs->size;
            if(player()) reloadEngine();
            else start(resume);
            flash(key=="output"?"Audio output changed":"Subtitle size changed");
        }
        update();
    }
    void inheritControls(const Video &previous) {
        rate=previous.rate;
        audioPref=previous.audioPref;
        tracksPending|=!audioPref.isEmpty();
        if(previous.equalizer && previous.equalizer->isVisible()) showEq();
        volume=qMin(previous.volume,host->prefs->boost);
        muted=previous.muted;
        wasMaximized=previous.wasMaximized;
    }
    void back() { if(inMini()) toggleMini(); else if(window()->isFullScreen()) fullscreen(); else setPreview(!preview); }
    Video(Session *s, const QString &file, bool test, shell::Window *parent=nullptr)
        : QWidget(parent), session(s), title(shell::displayName(file)), probe(test), host(parent) {
        captures.setMaxThreadCount(1);
        for(auto &anim:highlight) connect(&anim,&QVariantAnimation::valueChanged,this,[this]{update();});
        for(auto &anim:press) connect(&anim,&QVariantAnimation::valueChanged,this,[this]{update();});
        titleFade.setDuration(240); // Reference fade when the Home preview slot moves the title.
        titleFade.setStartValue(0.0);titleFade.setEndValue(1.0);
        titleFade.setEasingCurve(QEasingCurve::InOutCubic);
        for(auto anim:{&blockHover,&closeAppear,&closeHover,&closePress,&pauseShape,&muteShape,&fullShape,&repeatShape,&shuffleColor,&repeatColor})
            connect(anim,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(&titleFade,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(&seekGrow,&QVariantAnimation::valueChanged,this,[this]{update();});
        click.setSingleShot(true);
        clearNotice.setSingleShot(true);
        connect(&noticeFade,&QVariantAnimation::valueChanged,this,[this]{update();});
        connect(&clearNotice,&QTimer::timeout,this,[this]{fadeNotice(0);});
        connect(&noticeFade,&QVariantAnimation::finished,this,[this]{if(noticeFade.endValue().toDouble()==0) notice.clear();});
        connect(new QShortcut(QKeySequence("Ctrl+Shift+E"),this),&QShortcut::activated,this,[this]{showEq();});
        connect(&click,&QTimer::timeout,this,[this]{toggle();});
        setFocusPolicy(Qt::StrongFocus);
        setWindowTitle("Simple Player | Rust Phase 0");
        setAttribute(Qt::WA_ShowWithoutActivating,probe);
        setAttribute(Qt::WA_OpaquePaintEvent);
        setMouseTracking(true);
        if (!host) setMinimumSize(820,520);
        resize(1100,780);
        std::fprintf(stderr,"scale %.3f\n",devicePixelRatioF());
        path=QDir::cleanPath(QFileInfo(file).absoluteFilePath());
        fileSize=QFileInfo(path).size();
        if(host) {
            volume=host->prefs->volume;
            muted=host->prefs->muted;
            subSize=host->prefs->size;
        }
        if(host && host->prefs->history) {
            auto row=host->history.find(path,fileSize);
            auto position=row["position"].toInteger();
            if(position>5000) resume=position;
            audio=row["audio"].toInt(-2);
        }
        start(resume);
        timer.setTimerType(Qt::PreciseTimer);
        connect(&timer,&QTimer::timeout,this,&Video::tick);
        timer.start(ActiveMs);
    }
};
}

// Post to the owning GUI thread as soon as VLC publishes a software frame.
// The regular timer continues to drive input, transitions and stalled playback.
extern "C" void qt_frame_ready(quintptr receiver) {
    auto video=reinterpret_cast<Video *>(receiver);
    QMetaObject::invokeMethod(video,&Video::frameReady,Qt::QueuedConnection);
}

#include "legacy_profile.hpp"

extern "C" int qt_run(Session *session, const char *path, bool probe) {
    int argc = 1;
    char name[] = "SimplePlayerRust";
    char *argv[] = {name,nullptr};
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    QApplication app(argc,argv);
    // Keep the visible grid and decoded stack thumbnails together during folder transitions.
    constexpr int gridCacheKiB=64*1024;
    QPixmapCache::setCacheLimit(gridCacheKiB);
    app.setApplicationName("SimplePlayerRust");
    app.setApplicationVersion("2.0.8");
    app.setStyle(new PlayerStyle);
    app.setFont(fontFor(13));
    QString file = QString::fromUtf8(path);
    auto paths=file.split('\n',Qt::SkipEmptyParts);
    for(auto &local:paths) {
        if(local.startsWith("file:",Qt::CaseInsensitive)) local=QUrl(local).toLocalFile();
    }
    file=paths.join('\n');
    if (!probe) {
        const auto profile=qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE");
        if(!profile.isEmpty()) QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile);
        QDir target(profile.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::AppDataLocation):profile);
        target.mkpath(".");
        LaunchInbox inbox(target);
        if(!inbox.primary()) {
            if(inbox.forward(file)) return 0;
            QMessageBox::warning(nullptr,"Simple Player","Cannot reach the running player or lock your profile. Check the player and try again.");
            return 1;
        }
        diagnostics::Monitor monitor(target);
        {
            if((profile.isEmpty() || qEnvironmentVariableIsSet("SIMPLE_PLAYER_TEST_IMPORT")) && !importLegacyProfile(target)) {
                QMessageBox::warning(nullptr,"Simple Player","Could not import your previous profile. Your original settings and history are safe. Check available disk space and file permissions, then reopen Simple Player.");
                return 1;
            }
        }
        Video *playback=nullptr;
        bool openingVideo=QFileInfo(file.section('\n',0,0)).isFile();
        shell::Window home([&](QString selected,bool stay) {
            if(playback) playback->finish();
            if(playback) home.present(nullptr,false);
            auto previous=playback;
            if(previous) previous->hide();
            playback=new Video(session,selected,false,&home);
            if(previous) {
                playback->inheritControls(*previous);
                previous->deleteLater();
            }
            if(stay) playback->minimizeVideo(); else home.present(playback,false);
        },openingVideo);
        if(diagnostics::trace) new diagnostics::TraceMarker(&home);
        home.currentFrame=[&](QString file){
            return playback?playback->picture(file):QPair<qint64,QImage>{-1,QImage()};
        };
        home.prefs->apply=[&](QString key){
            if(playback && playback->isVisible()) playback->setting(key);
        };
        home.library->describe=[&](shell::Library::Properties &data){
            auto player=rs_player(session);
            if(!player||!playback) return;
            data.length=libvlc_media_player_get_length(player);
            auto media=libvlc_media_player_get_media(player);
            if(media) {
                libvlc_media_track_t **tracks=nullptr;
                unsigned n=libvlc_media_tracks_get(media,&tracks);
                for(unsigned i=0;i<n;++i) {
                    auto t=tracks[i];
                    auto codec=QString::fromUtf8(libvlc_media_get_codec_description(t->i_type,t->i_codec));
                    if(t->i_type==libvlc_track_video&&t->video) {
                        auto v=t->video;
                        if(!codec.isEmpty()) data.video.append({"Codec",codec});
                        if(v->i_width&&v->i_height) data.video.append({"Resolution",QString("%1 × %2").arg(v->i_width).arg(v->i_height)});
                        if(v->i_frame_rate_den&&v->i_frame_rate_num)
                            data.video.append({"Frame rate",QString::number(double(v->i_frame_rate_num)/v->i_frame_rate_den,'f',2)+" fps"});
                    }
                    if(t->i_type==libvlc_track_audio&&t->audio&&!codec.isEmpty()) {
                        if(t->audio->i_channels&&t->audio->i_rate)
                            codec+=QString(", %1 ch, %2 Hz").arg(t->audio->i_channels).arg(t->audio->i_rate);
                        data.audio.append({"Format",codec});
                    }
                }
                if(n) libvlc_media_tracks_release(tracks,n);
                libvlc_media_release(media);
            }
            auto names=[](shell::Library::Fields &fields,libvlc_track_description_t *items){
                for(auto it=items;it;it=it->p_next) if(it->i_id!=-1) fields.append({"Track",QString::fromUtf8(it->psz_name)});
                if(items) libvlc_track_description_list_release(items);
            };
            names(data.audio,libvlc_audio_get_track_description(player));
            names(data.subs,libvlc_video_get_spu_description(player));
        };
        home.stopRemoved=[&]{
            if(!playback) return;
            if(home.isFullScreen()) playback->back();
            playback->finish(false);
            playback->hide();playback->deleteLater();playback=nullptr;
            rs_stop(session);
            home.library->current.clear();home.library->queue.clear();home.library->refresh();
            home.present(nullptr,false);
        };
        home.playbackPreview=[&]{if(playback) playback->minimizeVideo();};
        home.titleChanged=[&](QString name){if(playback) playback->setDisplayName(name);};
        home.addSubtitles=[&](const QStringList &files){if(playback) playback->addSubtitles(files);};
        home.playbackBack=[&]{if(playback && playback->isVisible()) playback->back();};
        inbox.open=[&](QString request){
            if(home.isMinimized()) home.setWindowState(home.windowState() & ~Qt::WindowMinimized);
            if(!request.isEmpty() && !(playback && playback->alreadyPlaying(request))) {
                if(QFileInfo(request).isDir()) home.saveFolder(request);
                else home.library->open(request.split('\n',Qt::SkipEmptyParts));
            }
            home.show();
            home.raise();
            home.activateWindow();
        };
        if(!inbox.listen()) diagnostics::log("Launch listener unavailable");
        if(!file.isEmpty()) inbox.open(file);
        home.show();
        int result=app.exec();
        if(playback) playback->finish();
        rs_stop(session); // Release VLC before Qt destroys its child HWND.
        return result;
    }
    Video video(session,file,probe);
    video.show();
    return app.exec();
}
