// Video members. Coordinates are logical pixels measured in the Python mini player.
    enum class MiniHit { None, Picture, Prev, Play, Next, Expand, Caption, Close, Moving };
    QPoint miniOffset;
    MiniHit miniPress=MiniHit::None;
    double miniOpacity=0, captionOpacity=0;
    QElapsedTimer miniClock;
    double fadeStart=0, captionStart=1;
    bool miniHovered=true;
    bool miniCloseHovered=false;
    bool inMini() const {return host && host->mini();}
    void toggleMini() {
        if(!host) return;
        if(host->isFullScreen()) fullscreen();
        if(preview) setPreview(false);
        click.stop();
        miniPress=MiniHit::None;
        miniOpacity=fadeStart=0;
        captionOpacity=captionStart=1;
        miniHovered=false;
        miniClock.start();
        host->toggleMini();
        rs_move(session);
        update();
    }
    QPointF miniCentre(MiniHit hit) const {
        if(hit==MiniHit::Expand) return {width()-21.2,height()-32.5};
        double offset=hit==MiniHit::Prev ? -44 : hit==MiniHit::Next ? 44 : 0;
        return {width()/2.+.8+offset,height()/2.};
    }
    MiniHit miniHit(QPointF pos) const {
        if(captionOpacity>.5 && pos.y()<29)
            return pos.x()>=width()-46 ? MiniHit::Close : MiniHit::Caption;
        if(miniOpacity>=.5) {
            for(auto hit:{MiniHit::Prev,MiniHit::Play,MiniHit::Next,MiniHit::Expand}) {
                double radius=hit==MiniHit::Expand?17:20;
                QPointF d=pos-miniCentre(hit);
                if(qAbs(d.x())<=radius && qAbs(d.y())<=radius) return hit;
            }
        }
        return MiniHit::Picture;
    }
    void tickMini() {
        const auto pos=mapFromGlobal(QCursor::pos());
        bool inside=rect().contains(pos) || QApplication::activePopupWidget();
        const bool closeHovered=QRect(width()-46,0,46,29).contains(pos);
        if(!miniClock.isValid() || inside!=miniHovered) {
            miniHovered=inside;
            fadeStart=miniOpacity;
            captionStart=captionOpacity;
            miniClock.start();
        }
        auto fade=[&](double start,int duration,QEasingCurve::Type curve){
            double t=qMin(1.,double(miniClock.elapsed())/duration);
            return start+((inside?1.:0.)-start)*QEasingCurve(curve).valueForProgress(t);
        };
        auto opacity=fade(fadeStart,inside?160:220,QEasingCurve::OutCubic);
        auto caption=fade(captionStart,inside?280:650,QEasingCurve::InOutCubic);
        if(opacity!=miniOpacity || caption!=captionOpacity || closeHovered!=miniCloseHovered ||
           (inside && frame.state==Playing)) update();
        miniCloseHovered=closeHovered;
        miniOpacity=opacity;
        captionOpacity=caption;
    }
    void paintMini(QPainter &p) const {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(miniOpacity);
        p.fillRect(QRect(0,29,width(),height()-29),QColor(0,0,0,90));
        p.fillRect(QRect(0,0,width(),29),QColor(0,0,0,qRound(90*(1-captionOpacity))));
        auto prev=miniCentre(MiniHit::Prev), next=miniCentre(MiniHit::Next);
        controlIcon(p,Previous,prev.x(),prev.y(),0,.9);
        controlIcon(p,Next,next.x(),next.y(),host->library->canAdvance()?0:-1,.9);
        p.save();
        p.translate(miniCentre(MiniHit::Play));
        p.scale(16.8/Ring,16.8/Ring);
        playDisc(p,playingIcon(),false,true);
        p.restore();
        p.save();
        p.translate(miniCentre(MiniHit::Expand));
        p.scale(20./24,20./24);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(Qt::white,1.9*.9,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        QPainterPath outline;
        outline.moveTo(.9,8.2);outline.lineTo(5.8,8.2);outline.quadTo(8.2,8.2,8.2,5.8);
        outline.lineTo(8.2,-5.8);outline.quadTo(8.2,-8.2,5.8,-8.2);
        outline.lineTo(-5.8,-8.2);outline.quadTo(-8.2,-8.2,-8.2,-5.8);
        outline.lineTo(-8.2,8.2);outline.lineTo(-1.5,8.2);
        p.drawPath(outline);
        p.drawPolyline(QPolygonF{{.9,-8.2},{.9,-2.8},{8.2,-2.8}});
        p.drawLine(QPointF(-1.6,1.8),QPointF(-8.2,8.2));
        p.restore();
        p.fillRect(QRectF(2,height()-2.6,width()-4,1.6),QColor("#949494"));
        if(frame.length>0 && frame.time>0) {
            p.setPen(Qt::NoPen);
            p.setBrush(Accent);
            p.drawRoundedRect(QRectF(2,height()-4.2,qMax(3.,(width()-4)*qMin(1.,double(frame.time)/frame.length)),3.2),1,1);
        }
        p.setOpacity(captionOpacity);
        p.translate(0,-qRound(14*(1-captionOpacity)));
        // Shade the caption text without hiding the video behind it.
        QLinearGradient shade(0,0,0,29);
        shade.setColorAt(0,QColor(0,0,0,140));
        shade.setColorAt(1,Qt::transparent);
        p.fillRect(0,0,width(),29,shade);
        static const QIcon mark(QCoreApplication::applicationDirPath()+"/shell-icons/mark.png");
        mark.paint(&p,QRect(12,6,16,16));
        p.setPen(Qt::white);p.setFont(fontFor(12));
        p.drawText(QRect(41,0,width()-100,29),Qt::AlignVCenter,"Simple Player");
        QRect close(width()-46,0,46,29);
        if(close.contains(mapFromGlobal(QCursor::pos()))) p.fillRect(close,QColor("#c42b1c"));
        p.setPen(QPen(QColor(255,255,255,235),1));
        auto c=QRectF(close).center();
        p.drawLine(c+QPointF(-4.2,-4.2),c+QPointF(4.2,4.2));
        p.drawLine(c+QPointF(-4.2,4.2),c+QPointF(4.2,-4.2));
        p.restore();
    }
