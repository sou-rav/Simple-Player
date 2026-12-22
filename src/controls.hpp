#pragma once
#include <QtWidgets>
namespace shell {
// Python NameTip: one non-interactive popup for clipped card and playback names.
class NameTip final : public QWidget {
    static constexpr int Shadow=10,PadX=12,PadY=9,MaxWidth=320;
    QTimer timer;
    QPropertyAnimation fade{this,"windowOpacity"};
    QPointer<QWidget> source;
    QRect anchor;
    QString text;
    bool above=false;
    static NameTip *popup(QWidget *widget,bool create) {
        static QPointer<NameTip> tip;
        if(!tip && create) tip=new NameTip(widget->window());
        return tip;
    }
    QRect globalRect() const {return QRect(source->mapToGlobal(anchor.topLeft()),anchor.size());}
    explicit NameTip(QWidget *owner):QWidget(owner,Qt::ToolTip|Qt::FramelessWindowHint|
            Qt::WindowTransparentForInput|Qt::WindowDoesNotAcceptFocus|Qt::NoDropShadowWindowHint) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFont(shell::font(13));
        fade.setDuration(120);fade.setStartValue(0.);fade.setEndValue(1.);
        connect(&timer,&QTimer::timeout,this,[this]{
            if(!source || !source->isVisible() || !source->window()->isActiveWindow() ||
               QApplication::activePopupWidget() || !globalRect().contains(QCursor::pos())) {
                timer.stop();hide();source=nullptr;return;
            }
            if(isVisible()) return;
            const QRect r=globalRect();
            const QRect area=source->screen()->availableGeometry();
            auto size=fontMetrics().boundingRect(QRect(0,0,MaxWidth-2*PadX,4000),Qt::TextWordWrap,text).size();
            resize(size+QSize(2*(PadX+Shadow)+2,2*(PadY+Shadow)));
            int y=r.bottom()+6-Shadow;
            if(above || y+height()>area.bottom()) y=r.top()-6-height()+Shadow;
            move(qMax(area.left(),qMin(r.left()-Shadow,area.right()-width())),qMax(area.top(),y));
            setWindowOpacity(0);show();fade.start();timer.start(150);
        });
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
        QRectF card=QRectF(rect()).adjusted(Shadow,Shadow,-Shadow,-Shadow);
        for(int i=0;i<Shadow;++i) {
            p.setBrush(QColor(0,0,0,5+3*(Shadow-i)/Shadow));
            p.drawRoundedRect(card.adjusted(-i,4-i,i,4+i),8+i,8+i);
        }
        p.setBrush(QColor("#2f2b2d"));p.setPen(QColor(255,255,255,36));
        p.drawRoundedRect(card.adjusted(.5,.5,-.5,-.5),8,8);
        p.setPen(Qt::white);
        p.drawText(card.adjusted(PadX,PadY,-PadX,-PadY),Qt::AlignLeft|Qt::AlignTop|Qt::TextWordWrap,text);
    }
public:
    static void cancel(QWidget *owner) {
        auto tip=popup(owner,false);
        if(!tip || tip->source!=owner) return;
        tip->timer.stop();tip->hide();tip->source=nullptr;
    }
    static void request(QWidget *owner,QString name,QRect area,bool above=false) {
        auto tip=popup(owner,true);
        if(tip->source==owner && tip->anchor==area && tip->text==name) return;
        tip->hide();tip->source=owner;tip->text=name;tip->anchor=area;tip->above=above;
        tip->timer.start(400);
    }
};
inline QPixmap artworkIcon(QString name,int row=0) {
    static const QStringList names=QString("menu search home queue playlists settings folder play_o playnext add more remove info select rename trash video back10 fwd30 volume cc eq shot check film speed mute play film_sq mini photo refresh").split(' ');
    static const QPixmap atlas(QCoreApplication::applicationDirPath()+"/shell-icons/controls.png");
    int i=names.indexOf(name);
    if(i<0||atlas.isNull()) return {};
    auto pm=atlas.copy(i*72,row*72,72,72);pm.setDevicePixelRatio(3);return pm;
}
inline QIcon glyphIcon(QString name) {
    return QIcon(artworkIcon(name).copy(6,6,60,60));
}
inline void tween(QVariantAnimation &anim,double to,int ms,double spring=0) {
    double from=anim.currentValue().toDouble();
    anim.stop();anim.setStartValue(from);anim.setEndValue(to);anim.setDuration(ms);
    QEasingCurve curve(spring?QEasingCurve::OutBack:QEasingCurve::OutCubic);
    if(spring) curve.setOvershoot(spring);
    anim.setEasingCurve(curve);anim.start();
}
class DarkMenu final:public QMenu {
public:
    explicit DarkMenu(QWidget *owner):QMenu(owner) {
        setWindowFlags(windowFlags()|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setFont(shell::font(14));
        setStyleSheet(R"(
            QMenu{background:#2b2b2b;color:#f2f2f2;border:1px solid #3d3d3d;border-radius:10px;padding:2px;font-size:14px}
            QMenu::item{min-height:30px;padding:0px 30px 0px 12px;margin:1px 2px;border-radius:6px}
            QMenu::item:selected{background:#3a3a3a}
            QMenu::item:disabled{color:#777}
            QMenu::icon{padding-left:6px}
            QMenu::separator{height:1px;background:#3d3d3d;margin:1px 10px}
        )");
        connect(this,&QMenu::aboutToShow,this,[this]{
            static const QHash<QString,QString> icons{
                {"Play","play_o"},{"Play next","playnext"},{"Add to","add"},{"Play queue","queue"},
                {"New playlist","add"},{"Select","select"},{"Deselect","select"},{"Remove","remove"},
                {"Remove from Home","remove"},{"Remove folder from Home","remove"},{"Remove from playlist","remove"},
                {"Change picture","photo"},{"Use automatic picture","refresh"},{"Properties","info"},{"Delete","trash"},{"Rename","rename"},{"Open file(s)","folder"},
                {"Open folder","folder"},{"Add file(s)","folder"},{"Add folder","folder"}};
            for(auto a:actions()) {
                if(a->menu()) {
                    a->menu()->setWindowFlags(a->menu()->windowFlags()|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint);
                    a->menu()->setAttribute(Qt::WA_TranslucentBackground);
                }
                auto key=a->text().section('\t',0,0);
                if(a->icon().isNull()&&!a->isCheckable()&&icons.contains(key)) a->setIcon(glyphIcon(icons[key]));
            }
        });
    }
};

// Python SplitButton and DescRow use the same geometry for Home and queue.
class FileRow final:public QAbstractButton {
    QString description;
public:
    FileRow(QString title,QString detail):description(detail) {
        setText(title);setFixedSize(390,56);setCursor(Qt::PointingHandCursor);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        if(underMouse()) {
            p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,24));
            p.drawRoundedRect(QRectF(rect()).adjusted(2,1,-2,-1),6,6);
        }
        p.drawPixmap(18,16,artworkIcon("folder",2));
        p.setFont(shell::font(15));p.setPen(Qt::white);
        p.drawText(QRectF(56,8,width()-64,22),Qt::AlignVCenter|Qt::AlignLeft,text());
        p.setFont(shell::font(12));p.setPen(QColor("#a0a0a0"));
        p.drawText(QRectF(56,30,width()-64,18),Qt::AlignVCenter|Qt::AlignLeft,description);
    }
};
inline void fileMenu(QWidget *arrow,bool queue,std::function<void(bool)> choose) {
    DarkMenu menu(arrow->window());
    auto row=[&](QString label,QString desc,bool folder){
        auto action=new QWidgetAction(&menu);
        auto b=new FileRow(label,desc);
        action->setText(label);action->setDefaultWidget(b);
        QObject::connect(b,&QAbstractButton::clicked,action,&QAction::trigger);
        QObject::connect(action,&QAction::triggered,&menu,[&,folder]{menu.close();choose(folder);});
        menu.addAction(action);
    };
    row(queue?"Add file(s)":"Open file(s)",queue?"Browse for files to add to the play queue":"Browse for files to play",false);
    row(queue?"Add folder":"Open folder",queue?"Choose a folder, and add all the media in that folder":
        "Choose a folder, and play all the media in that folder",true);
    menu.ensurePolished();
    menu.exec(arrow->mapToGlobal(QPoint{arrow->width()-menu.sizeHint().width(),arrow->height()+6}));
}

// TrackMenu keeps the commands at the bottom while the languages scroll.
class TrackMenu final:public QMenu {
    static constexpr int Row=43,Width=168;
    class Delegate final:public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem &,const QModelIndex &) const override {return {Width,Row};}
        void paint(QPainter *p,const QStyleOptionViewItem &opt,const QModelIndex &index) const override {
            p->save();p->setRenderHint(QPainter::Antialiasing);
            auto r=QRectF(opt.rect).adjusted(5,4,-5,-4);
            bool chosen=index.data(Qt::UserRole).toBool(),over=opt.state&QStyle::State_MouseOver;
            p->setPen(Qt::NoPen);
            if(chosen || over) {
                p->setBrush(QColor(over?"#3a3a3a":"#333333"));p->drawRoundedRect(r,6,6);
            }
            if(chosen) {
                p->setBrush(QColor("#ff8232"));
                p->drawRoundedRect(QRectF(r.left()+1,r.center().y()-8,3,16),1.5,1.5);
            }
            if(index.data(Qt::UserRole+1).toBool()) {
                p->setPen(QColor("#3d3d3d"));p->drawLine(int(r.left()+5),opt.rect.top(),int(r.right()-5),opt.rect.top());
            }
            auto f=opt.font;f.setPixelSize(14);p->setFont(f);p->setPen(QColor("#f2f2f2"));
            p->drawText(r.adjusted(14,0,-4,0),Qt::AlignVCenter|Qt::AlignLeft,
                QFontMetrics(f).elidedText(index.data().toString(),Qt::ElideRight,int(r.width()-22)));
            p->restore();
        }
    };
    QMenu *parentMenu;
    QWidget *host,*panel;
    QListWidget *tracks,*footer;
    QList<std::function<void()>> picks;
    int cursor=0;
    int bottom() const {
        return parentMenu->mapToGlobal(parentMenu->actionGeometry(menuAction()).bottomLeft()).y();
    }
    void choose(int i) {
        if(i<0 || i>=picks.size()) return;
        auto fn=picks[i];
        for(auto menu=static_cast<QMenu*>(this);menu;) {
            auto parent=qobject_cast<QMenu*>(menu->parentWidget());
            menu->close();menu=parent;
        }
        fn();
    }
    void keyPressEvent(QKeyEvent *e) override {
        if(e->key()==Qt::Key_Enter || e->key()==Qt::Key_Return) {choose(cursor);return;}
        if((e->key()==Qt::Key_Down || e->key()==Qt::Key_Up) && !picks.isEmpty()) {
            int n=picks.size();cursor=(cursor+n+(e->key()==Qt::Key_Down?1:-1))%n;
            auto list=cursor<tracks->count()?tracks:footer;
            list->setCurrentRow(cursor-(list==footer?tracks->count():0));
            list->scrollToItem(list->currentItem());
            return;
        }
        QMenu::keyPressEvent(e);
    }
    void showEvent(QShowEvent *e) override {
        QMenu::showEvent(e);move(x(),bottom()-height());
    }
public:
    TrackMenu(QString title,QMenu *parent,QWidget *owner):QMenu(title,parent),parentMenu(parent),host(owner) {
        setWindowFlags(windowFlags()|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        panel=new QWidget;
        auto layout=new QVBoxLayout(panel);layout->setContentsMargins(0,0,0,0);layout->setSpacing(0);
        tracks=new QListWidget;footer=new QListWidget;
        for(auto box:{tracks,footer}) {
            layout->addWidget(box);box->setFixedWidth(Width);
            box->setItemDelegate(new Delegate(box));
            box->setFrameShape(QFrame::NoFrame);box->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            box->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
            box->setSelectionMode(QAbstractItemView::NoSelection);box->setFocusPolicy(Qt::NoFocus);
            box->setMouseTracking(true);
            box->setStyleSheet("QListWidget{background:transparent;border:0;outline:0}"
                "QScrollBar:vertical{width:8px;background:transparent;margin:6px 1px 6px 3px}"
                "QScrollBar::handle:vertical{background:#8c8c8c;border-radius:2px;min-height:30px}"
                "QScrollBar::handle:vertical:hover{background:#b0b0b0}"
                "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}"
                "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}");
            connect(box,&QListWidget::itemClicked,this,[this,box](QListWidgetItem *it){
                choose(box->row(it)+(box==footer?tracks->count():0));
            });
        }
        footer->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto action=new QWidgetAction(this);action->setDefaultWidget(panel);addAction(action);
        connect(this,&QMenu::aboutToShow,this,[this]{
            int top=qMax(host->mapToGlobal(QPoint()).y(),screen()->availableGeometry().top());
            int fixed=footer->count()?footer->count()*Row+2:0;
            int height=tracks->count()?qBound(Row,qMax(2*Row,bottom()-top-6)-fixed,tracks->count()*Row+2):0;
            tracks->setFixedHeight(height);footer->setFixedHeight(fixed);
            panel->setFixedSize(Width,height+fixed);
        });
    }
    void append(QString text,bool chosen,bool pinned,std::function<void()> fn) {
        auto box=pinned?footer:tracks;
        bool line=pinned && !footer->count() && tracks->count();
        auto item=new QListWidgetItem(text,box);
        item->setData(Qt::UserRole,chosen);item->setData(Qt::UserRole+1,line);
        picks.append(fn);
    }
};

class NavButton final:public QPushButton {
    QString glyph;
    bool wide;
    QVariantAnimation hover;
public:
    NavButton(QString label,QString key,bool panel,QWidget *parent):
        QPushButton(label,parent),glyph(key),wide(panel) {
        setCursor(Qt::PointingHandCursor);
        connect(&hover,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
    void enterEvent(QEnterEvent *) override {tween(hover,1,140);}
    void leaveEvent(QEvent *) override {tween(hover,0,200);}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255,255,255,isChecked()?18:int(15*hover.currentValue().toDouble())));
        p.drawRoundedRect(QRectF(rect()),6,6);
        if(isChecked()) {p.setBrush(QColor("#ff8a2a"));p.drawRoundedRect(QRectF(0,10,3,16),1.5,1.5);}
        // Windows navigation glyphs stay centred at x=24 in both rail widths.
        p.setPen(Qt::white);
        if(glyph=="queue") {
            p.setBrush(Qt::white);p.setPen(Qt::NoPen);
            p.drawPolygon(QPolygonF{{12,10},{18,13.5},{12,17}});
            for(int y:{15,18,21}) p.fillRect(y==15?18:12,y,y==15?10:16,1,Qt::white);
        } else if(glyph=="playlists") {
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(13.5,11.5,13,13),2,2);
            p.drawEllipse(QPointF(20,18),3.5,3.5);
            p.drawLine(QPointF(15,9.5),QPointF(25,9.5));
        } else {
            QFont icons("Segoe Fluent Icons");
            icons.setPixelSize(glyph=="search"?12:16);
            p.setFont(icons);
            int code=glyph=="menu"?0xe700:glyph=="search"?0xe721:glyph=="home"?0xe80f:0xe713;
            p.drawText(QRect(0,0,40,36),Qt::AlignCenter,QString(QChar(code)));
        }
        p.setPen(Qt::white);p.setFont(shell::font(14));
        if(wide) p.drawText(rect().adjusted(44,0,-8,0),Qt::AlignVCenter|Qt::AlignLeft,text());
    }
};

class SettingChoice final:public QPushButton {
    bool keyboard=false;
    void focusInEvent(QFocusEvent *e) override {
        keyboard=e->reason()==Qt::TabFocusReason||e->reason()==Qt::BacktabFocusReason||e->reason()==Qt::ShortcutFocusReason;
        QPushButton::focusInEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) click();
        else QPushButton::keyPressEvent(e);
    }
public:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        auto box=QRectF(rect()).adjusted(.5,.5,-.5,-.5);
        p.setPen(QColor(255,255,255,14));p.setBrush(QColor(255,255,255,isDown()?30:underMouse()?24:18));
        p.drawRoundedRect(box,4,4);
        if(hasFocus()&&keyboard) {
            p.setPen(QPen(Qt::white,1.5));p.setBrush(Qt::NoBrush);p.drawRoundedRect(box.adjusted(1,1,-1,-1),4,4);
        }
        p.setPen(QColor(255,255,255,isEnabled()?255:90));p.setFont(shell::font(14));
        p.drawText(rect().adjusted(12,0,-24,0),Qt::AlignLeft|Qt::AlignVCenter,text());
        p.translate(width()-17,height()/2);
        p.setPen(QPen(Qt::white,1.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPolyline(QPolygonF{{-4,-2.2},{0,1.8},{4,-2.2}});
    }
};

class SelectionButton final:public QPushButton {
    QPixmap art;
    bool accent,compact;
public:
    SelectionButton(QString label,QString key,QWidget *parent,bool small=false):
        QPushButton(label,parent),art(artworkIcon(key,key=="play_o"?4:3)),accent(key=="play_o"),compact(small) {
        setCursor(Qt::PointingHandCursor);setFont(shell::font(14,true));
        int tw=QFontMetrics(shell::font(14)).horizontalAdvance(label);
        setFixedSize(label.isEmpty()?40:tw+(small?50:52),small?34:44);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.setRenderHints(QPainter::Antialiasing|QPainter::SmoothPixmapTransform);
        auto r=QRectF(rect());if(!compact) r.adjust(0,3,0,-3);
        auto bg=accent?QColor(underMouse()?"#ff9a40":"#ff8a2a"):QColor(255,255,255,underMouse()?40:24);
        p.setPen(Qt::NoPen);p.setBrush(isDown()?bg.darker(115):bg);p.drawRoundedRect(r,4,4);
        if(!isEnabled()) p.setOpacity(.35);
        p.drawPixmap(text().isEmpty()?8:compact?8:9,(height()-24)/2,art);
        p.setPen(accent?QColor("#1b1b1b"):QColor(Qt::white));p.setFont(shell::font(14));
        p.drawText(rect().adjusted(compact?37:40,0,0,0),Qt::AlignLeft|Qt::AlignVCenter,text());
    }
};
class SelectionStrip final:public QWidget {
public:
    int count=0;
    bool all=false,compact=false,playlists=false;
    std::function<void(bool)> toggle;
    std::function<void()> clear;
    int clearX() const {return (compact?66:86)+QFontMetrics(shell::font(compact?14:15)).horizontalAdvance(summary());}
    QString summary() const {return QString::number(count)+(playlists?" playlist":" item")+(count==1?"":"s")+" selected";}
    using QWidget::QWidget;
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()!=Qt::LeftButton) return;
        if(QRect(14,12,32,32).contains(e->pos())) toggle(!all);
        else if(QRect(clearX()-4,10,42,36).contains(e->pos())) clear();
    }
    void paintEvent(QPaintEvent *) override {
        if(compact&&!count) return;
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QColor(255,255,255,22));p.setBrush(QColor(compact?"#343137":"#323034"));
        p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
        p.save();
        if(compact) {p.translate(1,2./3);p.scale(20./24,20./24);}
        if(all) {
            p.setPen(Qt::NoPen);p.setBrush(QColor("#ff8a2a"));p.drawRoundedRect(QRectF(18,16,24,24),4,4);
            p.setPen(QPen(QColor("#1b1b1b"),2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p.drawPolyline(QPolygonF{{24,28.5},{28.5,32.5},{36.5,22.5}});
        } else {
            p.setPen(QPen(QColor(255,255,255,170),1.4));p.setBrush(QColor(20,20,20,120));
            p.drawRoundedRect(QRectF(18.7,16.7,22.6,22.6),4,4);
        }
        p.restore();p.setFont(shell::font(compact?14:15));
        auto draw=[&](int x,QColor color,QString text){
            p.setPen(color);p.drawText(QRect(x,0,width()-x,height()),Qt::AlignLeft|Qt::AlignVCenter,text);
        };
        draw(compact?44:54,Qt::white,summary());draw(clearX()-(compact?14:20),QColor("#a0a0a0"),"\u2022");draw(clearX(),QColor("#ff8a2a"),"Clear");
    }
};
}
