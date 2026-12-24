#pragma once
#include <QtWidgets>
#include "history.hpp"
#include "names.hpp"

extern "C" qint64 rs_duration(const char *);

namespace shell {
inline QStringList folderVideos(QString dir) {
    QStringList files;
    for(auto f:QDir(dir).entryList(patterns.split(' '),QDir::Files,QDir::Name))
        files<<QDir(dir).filePath(f);
    QCollator c; c.setNumericMode(true); c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(files.begin(),files.end(),c);
    return files;
}
inline QStringList cleanFiles(QStringList files,QStringList existing={}) {
    QSet<QString> seen;
    for(auto f:existing) seen.insert(f.toCaseFolded());
    QStringList out;
    for(auto f:files) {
        f=QDir::cleanPath(QFileInfo(f).absoluteFilePath());
        if(!seen.contains(f.toCaseFolded()) && QFileInfo(f).isFile()) {
            seen.insert(f.toCaseFolded()); out<<f;
        }
    }
    return out;
}
inline QStringList episodes(QString file) {
    auto wanted=parseEpisode(file);
    if(wanted.number<0) return {file};
    QMap<int,QString> ordered;
    for(auto f:folderVideos(QFileInfo(file).absolutePath())) {
        auto ep=parseEpisode(f);
        if(ep.number>=0 && ep.key==wanted.key && !ordered.contains(ep.number)) ordered[ep.number]=f;
    }
    ordered[wanted.number]=file;
    return ordered.values();
}

struct Playlist {
    QString id,name;
    QStringList files;
    qint64 modified;
};

class Library final : public QListWidget {
    // Python QueueDelegate and PlaylistCard, all sizes in logical pixels.
    static constexpr int Row=46, Pitch=52, Cover=160, Tile=170, TileHeight=222;
    History &history;
    QString store;
    QList<Playlist> lists;
    QString detail;
    bool grid=false, byDate=false, writable=true;
    QThreadPool worker;
    QHash<QString,qint64> durations;
    SelectionStrip *bar;
    QWidget *header,*empty;
    QLabel *art,*name,*countText;
    QPushButton *playAll,*addAll;
    QPushButton *create,*sort,*add,*arrow;
    QHBoxLayout *commands;
    std::function<void(QString,bool)> play;
    Playlist *findList(QString id) {
        for(auto &pl:lists) if(pl.id==id) return &pl;
        return nullptr;
    }
    static void drawCross(QPainter &p,QPointF c,double radius,int alpha) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(255,255,255,alpha),1.3,Qt::SolidLine,Qt::RoundCap));
        for(double y:{radius,-radius}) p.drawLine(c-QPointF(radius,y),c+QPointF(radius,y));
    }
    // One dismissible Toast for Home, queue and playlists.
    struct Toast final:QWidget {
        QTimer timer;
        QString text;
        explicit Toast(QWidget *page):QWidget(page) {
            hide();setObjectName("homeToast");
            setFont(shell::font(14));
            timer.setSingleShot(true);
            connect(&timer,&QTimer::timeout,this,&QWidget::hide);
            page->installEventFilter(this);
        }
        void place() {
            auto size=parentWidget()->size();
            setFixedSize(qBound(358,fontMetrics().horizontalAdvance(text)+90,qMax(358,size.width()-32)),62);
            move(qMax(0,size.width()-width()-16),qMax(0,size.height()-height()-17));
        }
        bool eventFilter(QObject *,QEvent *e) override {
            if(e->type()==QEvent::Resize&&isVisible()) place();
            return false;
        }
        QRectF closeRect() const {return {double(width()-52),0,44,double(height())};}
        void mouseReleaseEvent(QMouseEvent *e) override {
            if(e->button()==Qt::LeftButton&&closeRect().contains(e->position())) {timer.stop();hide();}
        }
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor(255,255,255,18));p.setBrush(QColor("#2c2a2c"));
            p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
            p.setPen(Qt::white);
            p.drawText(QRectF(16,0,width()-70,height()),Qt::AlignLeft|Qt::AlignVCenter,
                       fontMetrics().elidedText(text,Qt::ElideRight,width()-70));
            drawCross(p,closeRect().center(),4.5,220);
        }
    };
    Toast *toast;
    void notice(QString text) {
        toast->text=text;toast->place();toast->show();toast->raise();toast->update();
        toast->timer.start(5000);
    }
    void save() {
        QJsonArray data;
        for(auto &pl:lists) data.append(QJsonObject{{"id",pl.id},{"name",pl.name},
            {"files",QJsonArray::fromStringList(pl.files)},{"modified",pl.modified}});
        auto bytes=QJsonDocument(QJsonObject{{"lists",data},{"shuffle",shuffle},{"repeat",repeat},
                                           {"byDate",byDate},{"autoplay",autoplay}}).toJson();
        QSaveFile f(store);
        if(!writable || !QDir().mkpath(QFileInfo(store).absolutePath()) ||
            !f.open(QIODevice::WriteOnly) || f.write(bytes)!=bytes.size() || !f.commit())
            QMessageBox::warning(this,"Playlists","Could not save playlists. The previous file was kept.");
    }
    void load() {
        QFile f(store);
        if(!f.exists()) return;
        if(!f.open(QIODevice::ReadOnly)) { writable=false; return; }
        auto obj=QJsonDocument::fromJson(f.readAll()).object();
        writable=obj["lists"].isArray();
        shuffle=obj["shuffle"].toBool(); repeat=qBound(0,obj["repeat"].toInt(),2);
        byDate=obj["byDate"].toBool();autoplay=obj["autoplay"].toBool(true);
        for(auto v:obj["lists"].toArray()) {
            auto p=v.toObject();
            Playlist pl{p["id"].toString(),p["name"].toString(),{},p["modified"].toInteger()};
            if(pl.id.isEmpty()) pl.id=QUuid::createUuid().toString();
            if(findList(pl.id) || !p["files"].isArray()) {writable=false;continue;}
            for(auto x:p["files"].toArray()) {
                QString path=x.toString();
                if(!QDir::isAbsolutePath(path)) {writable=false;continue;}
                QFileInfo fi(path);
                if(fi.isFile() || !fi.dir().exists()) pl.files<<path;
            }
            lists<<pl;
        }
    }
    friend class Window;
    struct NameFlyout final:QDialog {
        QLineEdit edit{this};
        bool automatic=false;
        NameFlyout(QWidget *owner,QString name,QString label,QPoint point,bool media=false):
            QDialog(owner,Qt::Popup|Qt::FramelessWindowHint) {
            setAttribute(Qt::WA_TranslucentBackground);
            setFixedSize(312,112);
            edit.setGeometry(16,14,280,32);edit.setMaxLength(100);
            edit.setStyleSheet("QLineEdit{background:#1f1d1f;border:1px solid rgba(255,255,255,22);"
                "border-bottom:2px solid #f47b36;border-radius:4px;color:white;font-size:14px;"
                "padding:0 30px 0 9px;selection-background-color:#f47b36;selection-color:white}");
            edit.setText(name);edit.selectAll();edit.setFocus();
            struct ClearButton final:QPushButton {
                using QPushButton::QPushButton;
                void paintEvent(QPaintEvent *) override {
                    QPainter p(this);drawCross(p,rect().center(),4,underMouse()?210:150);
                }
            };
            QPushButton *clear=new ClearButton(this);
            clear->setAccessibleName("Clear");
            clear->setGeometry(266,15,28,28);clear->setAutoDefault(false);
            auto go=new QPushButton(label,this);
            int w=26+QFontMetrics(shell::font(14)).horizontalAdvance(label);
            go->setGeometry((width()-w)/2,64,w,32);go->setAutoDefault(false);
            go->setStyleSheet("QPushButton{background:#ff8232;color:#1b1b1b;font-size:14px;border:0;border-radius:4px;padding:0}"
                              "QPushButton:pressed{background:#de712b}");
            if(media) {
                auto reset=new QPushButton("Use automatic name",this);
                int rw=26+QFontMetrics(shell::font(14)).horizontalAdvance(reset->text());
                int x=(width()-w-8-rw)/2;
                go->move(x,64);reset->setGeometry(x+w+8,64,rw,32);
                reset->setAutoDefault(false);reset->setCursor(Qt::PointingHandCursor);
                reset->setStyleSheet("QPushButton{background:rgba(255,255,255,24);border:0;border-radius:4px;font-size:14px}"
                                     "QPushButton:hover{background:rgba(255,255,255,34)} QPushButton:pressed{background:rgba(222,222,222,34)}");
                connect(reset,&QPushButton::clicked,this,[this]{automatic=true;accept();});
            }
            for(auto b:{clear,go}) b->setCursor(Qt::PointingHandCursor);
            connect(clear,&QPushButton::clicked,this,[this]{edit.clear();edit.setFocus();});
            connect(go,&QPushButton::clicked,this,&QDialog::accept);
            connect(&edit,&QLineEdit::returnPressed,this,&QDialog::accept);
            auto screen=QGuiApplication::screenAt(point);
            auto g=(screen?screen:owner->screen())->availableGeometry();
            move(qBound(g.left(),point.x(),g.right()-width()),qBound(g.top(),point.y(),g.bottom()-height()));
        }
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QColor(255,255,255,26));p.setBrush(QColor("#2c292b"));
            p.drawRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
        }
    };
    void changeName(QString id={},QStringList files={},QWidget *anchor=nullptr) {
        auto pl=findList(id);
        QPoint point=QCursor::pos();
        if(anchor) point=anchor->mapToGlobal(QPoint{anchor->parentWidget()==empty?(anchor->width()-312)/2:0,anchor->height()+8});
        else if(pl && detail.isEmpty()) {
            for(int i=0;i<count();++i) if(item(i)->text()==id) {
                auto card=visualItemRect(item(i));
                point=viewport()->mapToGlobal(QPoint{card.left(),card.center().y()});
            }
        }
        NameFlyout flyout(window(),pl?pl->name:"Untitled playlist",pl?"Rename":"Create playlist",point);
        if(flyout.exec()!=QDialog::Accepted) return;
        QString base=flyout.edit.text();
        base=base.simplified();
        if(base.isEmpty()) base="Untitled playlist";
        QString value=base;
        for(int n=2;std::any_of(lists.begin(),lists.end(),[&](auto &l){
            return l.id!=id && !l.name.compare(value,Qt::CaseInsensitive);});++n)
            value=base+" ("+QString::number(n)+")";
        pl=findList(id);
        auto now=QDateTime::currentMSecsSinceEpoch();
        if(pl) {pl->name=value;pl->modified=now;}
        else lists.append({QUuid::createUuid().toString(),value,cleanFiles(files),now});
        save(); refresh();
    }
    struct ConfirmDialog final:QDialog {
        QString title,body;
        ConfirmDialog(QWidget *owner,QString heading,QString message,QString yes,QString no):
            QDialog(owner,Qt::Dialog|Qt::FramelessWindowHint),title(heading),body(message) {
            setAttribute(Qt::WA_TranslucentBackground);setFixedSize(696,206);
            auto remove=new QPushButton(yes,this);
            auto cancel=new QPushButton(no,this);
            remove->setGeometry(24,150,320,32);cancel->setGeometry(352,150,320,32);
            for(auto b:{remove,cancel}) {b->setCursor(Qt::PointingHandCursor);b->setAutoDefault(false);}
            setStyleSheet("QPushButton{border:0;border-radius:4px;background:#2d2d2d;color:white;font-size:14px;padding:0}"
                "QPushButton:hover{background:#3c3c3c} QPushButton:focus{border:1.5px solid rgba(255,255,255,140)}"
                "QPushButton#cancel{background:#f37936;color:#1b1b1b;border:0} QPushButton#cancel:hover{background:#ff9a40}");
            cancel->setObjectName("cancel");cancel->setFocus();
            connect(remove,&QPushButton::clicked,this,&QDialog::accept);
            connect(cancel,&QPushButton::clicked,this,&QDialog::reject);
            move(owner->mapToGlobal(QPoint{(owner->width()-width())/2,(owner->height()-height())/2}));
        }
        void keyPressEvent(QKeyEvent *e) override {
            if(e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter) {
                if(auto b=qobject_cast<QPushButton*>(focusWidget())) b->click();
                else reject();
            } else QDialog::keyPressEvent(e);
        }
        void paintEvent(QPaintEvent *) override {
            QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
            QPainterPath clip;clip.addRoundedRect(QRectF(rect()).adjusted(.5,.5,-.5,-.5),8,8);
            p.setClipPath(clip);p.fillRect(rect(),QColor("#2b2b2b"));p.fillRect(0,126,width(),80,QColor("#202020"));
            p.setClipping(false);p.setPen(QColor(255,255,255,30));p.drawPath(clip);
            p.setPen(Qt::white);p.setFont(shell::font(20,true));
            p.drawText(QRectF(25,22,width()-50,34),Qt::AlignVCenter|Qt::AlignLeft,title);
            p.setFont(shell::font(14));p.drawText(QRectF(25,62,width()-50,54),Qt::TextWordWrap|Qt::AlignLeft|Qt::AlignTop,body);
        }
    };
    bool confirm(QString title,QString body,QString yes,QString no) {
        QWidget shade(window());
        shade.setStyleSheet("background:rgba(0,0,0,110)");shade.setGeometry(window()->rect());shade.show();shade.raise();
        return ConfirmDialog(window(),title,body,yes,no).exec()==QDialog::Accepted;
    }
    void eraseLists(QStringList ids) {
        if(ids.isEmpty() || !findList(ids.first())) return;
        auto count=ids.size();
        auto body=count==1?QString("Are you sure you want to delete this playlist? If you delete '%1', you won't be able to recover it.").arg(findList(ids.first())->name):
            QString("Are you sure you want to delete these %1 playlists? If you delete them, you won't be able to recover them.").arg(count);
        if(!confirm(count==1?"Delete playlist permanently?":"Delete playlists permanently?",body,"Delete","Cancel")) return;
        lists.removeIf([&](auto &pl){return ids.contains(pl.id);});
        detail.clear();save();refresh();
    }
    QStringList selected() const {
        QStringList ids;
        for(int i=0;i<count();++i) if(item(i)->isSelected()) ids<<item(i)->text();
        return ids;
    }
    QStringList paths(QStringList ids) {
        if(!grid) return ids;
        QStringList files;
        for(auto id:ids) if(auto pl=findList(id)) files+=pl->files;
        return files;
    }
    void updateOrder(QStringList files) {
        if(auto pl=findList(detail)) {
            pl->files=files;pl->modified=QDateTime::currentMSecsSinceEpoch();save();
        } else queue=files;
        refresh();
    }
    void removeRows(QStringList ids) {
        if(grid) { eraseLists(ids);return; }
        auto pl=findList(detail);
        auto files=pl?pl->files:queue;
        for(auto f:ids) files.removeAll(f);
        updateOrder(files);
        notice(ids.contains(current)?"The current video keeps playing.":"Removed from list. Files kept.");
    }
public:
    void addMenu(QMenu &menu,QStringList files,bool home=false) {
        if(home || grid || !detail.isEmpty()) menu.addAction("Play queue",[=]{append(files);});
        menu.addAction("New playlist",[=]{changeName({},files);});
        for(auto &pl:lists) if(pl.id!=detail)
            menu.addAction(glyphIcon("playlists"),QString(pl.name).replace("&","&&"),[this,id=pl.id,files]{
                auto dest=findList(id);
                auto more=cleanFiles(files,dest->files);
                if(more.isEmpty()) {notice("No new videos to add.");return;}
                dest->files+=more;dest->modified=QDateTime::currentMSecsSinceEpoch();save();refresh();
            });
    }
private:
    void addTo(QStringList files) {
        DarkMenu m(this);addMenu(m,files);m.exec(QCursor::pos());
    }
    void run(QStringList ids) {
        if(grid) { open(paths(ids),true);return; }
        if(ids.isEmpty() || !QFileInfo(ids.first()).isFile()) {notice("Video unavailable.");return;}
        if(!detail.isEmpty()) {
            queue=cleanFiles(findList(detail)->files);
        }
        launch(ids.first(),false);
    }
    void menuFor(QString id) {
        auto ids=selected();
        bool marked=ids.contains(id);
        if(!marked) ids={id};
        auto files=paths(ids);
        DarkMenu m(this);
        m.addAction("Play",[=]{run(ids);});
        m.addAction("Play next",[=]{nextUp(files);});
        addMenu(*m.addMenu("Add to"),files);
        if(grid && ids.size()==1) m.addAction("Rename",[=]{changeName(id);});
        m.addAction(grid?"Delete":detail.isEmpty()?"Remove":"Remove from playlist",[=]{removeRows(ids);});
        if(!grid && ids.size()==1) m.addAction("Properties",[=]{properties(id);});
        m.addAction(marked?"Deselect":"Select",[=]{
            for(auto it:findItems(id,Qt::MatchExactly)) it->setSelected(!marked);
        });
        m.exec(QCursor::pos());
    }
    QPushButton *button(QWidget *parent,QString text,std::function<void()> action) {
        auto b=new QPushButton(text,parent);
        b->setMinimumHeight(34);
        b->setStyleSheet("QPushButton{background:rgba(255,255,255,16);padding:0 13px} QPushButton:hover{background:#504c4c} QPushButton:disabled{color:#898589}");
        connect(b,&QPushButton::clicked,this,action);
        return b;
    }
    void actions() {
        while(commands->count()) {
            auto child=commands->takeAt(0);
            if(auto w=child->widget()) {w->hide();w->deleteLater();}
            delete child;
        }
        auto ids=selected();
        bar->count=ids.size();bar->all=bar->count&&bar->count==count();bar->playlists=grid;bar->update();
        auto command=[&](QString text,QString icon,std::function<void()> fn){
            auto b=new SelectionButton(text,icon,bar,true);
            b->setAccessibleName(text.isEmpty()?"More":text);
            connect(b,&QPushButton::clicked,this,fn);
            if(grid||ids.isEmpty()) b->setFixedHeight(35);
            commands->addWidget(b);return b;
        };
        commands->setSpacing(16);
        if(ids.isEmpty()) {
            commands->setContentsMargins(0,0,0,0);
            bar->setVisible(!grid&&detail.isEmpty()&&isVisibleTo(parentWidget()));
            command("Clear","trash",[this]{removeRows(queue);})->setEnabled(count());
            command("Add to","add",[this]{addTo(queue);})->setEnabled(count());
            commands->addStretch();
        } else {
            commands->setContentsMargins(0,0,15,0);commands->addStretch();bar->show();
            command("Play","play_o",[=]{run(ids);});
            command("Play next","playnext",[=]{nextUp(paths(ids));});
            command("Add to","add",[=]{addTo(paths(ids));});
            if(grid) {
                command("Rename","rename",[=]{changeName(ids.first());})->setEnabled(ids.size()==1);
                command("Delete","trash",[=]{removeRows(ids);});
            } else command("","more",[this,ids]{
                DarkMenu menu(this);
                menu.addAction(detail.isEmpty()?"Remove":"Remove from playlist",[this,ids]{removeRows(ids);});
                menu.addAction("Properties",[this,ids]{properties(ids.first());})->setEnabled(ids.size()==1);
                auto b=static_cast<QWidget*>(sender());
                menu.exec(b->mapToGlobal(QPoint(b->width(),b->height()-2)));
            });
        }
    }

    QPixmap glyph(bool colored) {
        QPixmap pic(262,300);pic.fill(Qt::transparent);pic.setDevicePixelRatio(2);
        QPainter p(&pic);p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient g(0,0,131,150);
        g.setColorAt(0,QColor("#f6862e"));g.setColorAt(.5,QColor("#cd3278"));g.setColorAt(1,QColor("#672a9e"));
        QBrush ink=colored?QBrush(g):QBrush(QColor("#cdcdcd"));
        p.setPen(QPen(ink,8.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawLine(QPointF(19,4.4),QPointF(111,4.4));
        p.drawRoundedRect(QRectF(4.4,22,122.2,122),22,22);
        p.drawEllipse(QPointF(65.6,83),41.6,41.6);
        p.setPen(Qt::NoPen);p.setBrush(ink);p.drawEllipse(QPointF(65.6,83),9.6,9.6);
        return pic;
    }
    QPixmap artwork(const QStringList &files,int size) {
        QPixmap result(size,size);result.fill(Qt::transparent);
        QPainter p(&result);p.setRenderHint(QPainter::SmoothPixmapTransform);p.setRenderHint(QPainter::Antialiasing);
        QPainterPath clip;clip.addRoundedRect(result.rect(),6,6);p.setClipPath(clip);
        p.fillRect(result.rect(),QColor("#1b1b1b"));
        if(files.isEmpty()) p.drawPixmap(QRect(size*.355,size*.335,size*.29,size*.33),glyph(false));
        int side=size/2;
        for(int i=0;i<qMin(4,int(files.size()));++i) {
            auto f=files[i];
            QPixmap image(history.thumbnail(f,QFileInfo(f).size()));
            QRect cell(i%2*side,i/2*side,side,side);
            p.fillRect(cell,Qt::black);
            int gap=qRound(side*.055);
            auto inner=cell.adjusted(0,gap,0,-gap);
            if(image.isNull()) {
                QLinearGradient g(inner.topLeft(),inner.bottomLeft());
                g.setColorAt(0,QColor("#34343a"));g.setColorAt(1,QColor("#1d1d21"));
                p.fillRect(inner,g);
            } else {
                QSize crop=inner.size().scaled(image.size(),Qt::KeepAspectRatio);
                QRect src({},crop);src.moveCenter(image.rect().center());p.drawPixmap(inner,image,src);
            }
        }
        p.setClipping(false);p.setPen(QColor(255,255,255,40));
        p.drawRoundedRect(result.rect().adjusted(0,0,-1,-1),6,6);
        return result;
    }
    static QString duration(qint64 ms) {
        if(ms<=0) return {};
        auto s=ms/1000;
        return (s>=3600?QString::number(s/3600)+":":"")+
            QString("%1:%2").arg(s/60%60,2,10,QChar('0')).arg(s%60,2,10,QChar('0'));
    }
    class Delegate : public QStyledItemDelegate {
        Library *lib;
    public:
        Delegate(Library *l):QStyledItemDelegate(l),lib(l){}
        void paint(QPainter *p,const QStyleOptionViewItem &o,const QModelIndex &i) const override {
            p->save(); p->translate(o.rect.topLeft()); p->setRenderHint(QPainter::Antialiasing);
            bool hover=o.state&QStyle::State_MouseOver, checked=o.state&QStyle::State_Selected;
            bool checks=hover || lib->selectionModel()->hasSelection();
            auto id=i.data().toString();
            QColor accent("#ff8232");
            int w=o.rect.width();
            if(lib->grid) {
                auto pl=lib->findList(id);
                if(!pl) {p->restore();return;}
                double h=lib->cardHover.value(i.row());
                checks=h>0||lib->selectionModel()->hasSelection();
                if(h>0) {p->setPen(Qt::NoPen);p->setBrush(QColor(255,255,255,int(26*h)));p->drawRoundedRect(QRectF(0,0,170,211),8,8);}
                p->drawPixmap(5,5,i.data(Qt::UserRole).value<QPixmap>());
                if(h>0) {
                    p->setOpacity(.85*h);
                    p->setPen(QPen(QColor(255,255,255,215),1.2));
                    p->setBrush(QColor(24,24,24,215));p->drawEllipse(QPointF(24,146),10.4,10.4);
                    p->setBrush(QColor(0,0,0,120));p->drawEllipse(QPointF(146,146),10.4,10.4);
                    p->setBrush(Qt::white);p->setPen(Qt::NoPen);
                    p->drawPolygon(QPolygonF{{21,141},{29,146},{21,151}});
                    for(double x:{143.2,146.,148.8}) p->drawEllipse(QPointF(x,146),1.1,1.1);
                    p->setOpacity(1);
                }
                p->setPen(Qt::white);p->setFont(shell::font(14,true));
                p->drawText(QRectF(6,172,158,18),Qt::AlignVCenter|Qt::AlignLeft,p->fontMetrics().elidedText(pl->name,Qt::ElideRight,158));
                p->setFont(shell::font(14));p->setPen(QColor("#a0a0a0"));
                p->drawText(QRectF(6,188,158,18),Qt::AlignVCenter|Qt::AlignLeft,QString::number(pl->files.size())+(pl->files.size()==1?" item":" items"));
            } else {
                bool active=lib->detail.isEmpty() && !id.compare(lib->current,Qt::CaseInsensitive);
                bool missing=i.data(Qt::UserRole).toBool();
                p->setPen(Qt::NoPen);
                p->setBrush(QColor(255,255,255,checked?20:hover?18:!lib->detail.isEmpty()&&i.row()%2?0:15));
                p->drawRoundedRect(QRect(0,0,w,Row),6,6);
                auto ink=active||checked?accent:missing?QColor("#7a7a7a"):QColor("white");
                auto paint=[&](QString key,int x,int size){
                    auto pm=artworkIcon(key,1);
                    QPainter color(&pm);color.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    color.fillRect(pm.rect(),ink);color.end();
                    p->setRenderHint(QPainter::SmoothPixmapTransform);
                    p->drawPixmap(QRectF(x-size*.6,23-size*.6,size*1.2,size*1.2),pm,QRectF(pm.rect()));
                };
                if(active&&!checks) paint("video",28,22);
                if(hover&&!lib->selectionModel()->hasSelection()) paint("play_o",51,24);
                else paint("film_sq",53,23);
                p->setFont(shell::font(12));
                auto time=lib->durations.value(id);
                auto text=time?duration(time):missing?QString("missing"):QString();
                int dw=p->fontMetrics().horizontalAdvance(text);
                p->setPen(missing&&!time?QColor("#d46a6a"):ink);
                p->drawText(QRectF(w-18-dw,0,dw+1,Row),Qt::AlignRight|Qt::AlignVCenter,text);
                int room=qMax(20,w-106-dw);
                p->setFont(shell::font(14));p->setPen(ink);
                p->drawText(QRectF(72,0,room,Row),Qt::AlignLeft|Qt::AlignVCenter,
                            p->fontMetrics().elidedText(displayName(id),Qt::ElideRight,room));
            }
            if(checks) {
                if(lib->grid&&!lib->selectionModel()->hasSelection()) p->setOpacity(.85*lib->cardHover.value(i.row()));
                if(checked) {
                    p->setPen(Qt::NoPen);p->setBrush(accent);p->drawRoundedRect(QRectF(14,13,20,20),4,4);
                    p->setPen(QPen(Qt::black,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                    p->drawPolyline(QPolygonF{{19,23.5},{22.5,27},{29.5,18.5}});
                } else {
                    p->setPen(QPen(QColor(255,255,255,170),1.4));p->setBrush(QColor(20,20,20,110));
                    p->drawRoundedRect(QRectF(14.7,13.7,18.6,18.6),4,4);
                }
            }
            p->restore();
        }
    };
    QHash<int,double> cardHover;
    QHash<int,QVariantAnimation*> transitions;
    int hotCard=-1;
    void hoverCard(int next) {
        if(next==hotCard) return;
        for(int index:{hotCard,next}) if(index>=0) {
            auto &anim=transitions[index];
            if(!anim) {
                anim=new QVariantAnimation(this);
                connect(anim,&QVariantAnimation::valueChanged,this,[this,index](QVariant v){
                    cardHover[index]=v.toDouble();
                    if(auto it=item(index)) viewport()->update(visualItemRect(it));
                });
            }
            tween(*anim,index==next?1:0,index==next?200:260);
        }
        hotCard=next;
    }
    bool viewportEvent(QEvent *e) override {
        if(grid&&e->type()==QEvent::Leave) hoverCard(-1);
        return QListWidget::viewportEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(grid) hoverCard(indexAt(e->pos()).row());
        QListWidget::mouseMoveEvent(e);
    }
    QPoint pressed;
    int pressedRow=-1;
    void mousePressEvent(QMouseEvent *e) override {
        pressedRow=-1;
        auto it=itemAt(e->pos());
        if(!it || e->button()!=Qt::LeftButton) return;
        auto pos=e->pos()-visualItemRect(it).topLeft();
        if(grid&&!e->modifiers()) {pressedRow=row(it);return;}
        if(!grid&&QRectF(8,8,32,36).contains(pos)) {
            it->setSelected(!it->isSelected());return;
        }
        if(selectionModel()->hasSelection() && !e->modifiers()) {
            it->setSelected(!it->isSelected());return;
        }
        if(!grid && !e->modifiers()) {
            pressedRow=row(it);pressed=e->pos();
            QSignalBlocker block(this);
            QListWidget::mousePressEvent(e);
        } else QListWidget::mousePressEvent(e);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(grid&&pressedRow>=0) {
            int index=pressedRow;pressedRow=-1;
            auto it=itemAt(e->pos());
            if(!it||row(it)!=index||e->button()!=Qt::LeftButton) return;
            auto pos=e->pos()-visualItemRect(it).topLeft();
            bool shown=cardHover.value(index)>.3;
            if(shown&&QRectF(135,135,22,22).contains(pos)) return menuFor(it->text());
            if(shown&&QRectF(13,135,22,22).contains(pos)) return run({it->text()});
            if(selectionModel()->hasSelection()||(shown&&QRectF(10,10,28,28).contains(pos))) {
                it->setSelected(!it->isSelected());return;
            }
            detail=it->text();grid=false;refresh();return;
        }
        QListWidget::mouseReleaseEvent(e);
        auto it=itemAt(e->pos());
        if(pressedRow>=0 && it && row(it)==pressedRow && (e->pos()-pressed).manhattanLength()<6) {
            QString file=it->text();clearSelection();run({file});
        }
        pressedRow=-1;
    }
    void dragEnterEvent(QDragEnterEvent *e) override {
        if(e->mimeData()->hasUrls()) e->acceptProposedAction();
        else QListWidget::dragEnterEvent(e);
    }
    void dragMoveEvent(QDragMoveEvent *e) override {
        if(e->mimeData()->hasUrls()) e->acceptProposedAction();
        else QListWidget::dragMoveEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override {
        auto ids=selected();
        if(e->key()==Qt::Key_Delete && !ids.isEmpty()) removeRows(ids);
        else if((e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter)&&currentItem()) run({currentItem()->text()});
        else if(!grid && e->modifiers()&Qt::AltModifier && (e->key()==Qt::Key_Up||e->key()==Qt::Key_Down)) {
            int i=currentRow(), j=i+(e->key()==Qt::Key_Up?-1:1);
            if(i<0 || j<0 || j>=count()) return;
            auto files=detail.isEmpty()?queue:findList(detail)->files;
            files.move(i,j); updateOrder(files);setCurrentRow(j);
        } else QListWidget::keyPressEvent(e);
    }
    void dropEvent(QDropEvent *e) override {
        pressedRow=-1;
        if(e->mimeData()->hasUrls()) {
            QStringList files;
            for(auto url:e->mimeData()->urls()) if(url.isLocalFile()) {
                auto path=url.toLocalFile();
                if(QFileInfo(path).isDir()) files+=folderVideos(path);
                else files<<path;
            }
            dropped(files);e->acceptProposedAction();return;
        }
        if(e->source()!=this) {e->ignore();return;}
        QListWidget::dropEvent(e);
        QStringList files;
        for(int i=0;i<count();++i) files<<item(i)->text();
        auto old=detail.isEmpty()?queue:findList(detail)->files;
        if(files.size()==old.size() && QSet<QString>(files.begin(),files.end())==QSet<QString>(old.begin(),old.end()))
            updateOrder(files);
        else refresh();
    }
    void layout() {
        int w=parentWidget()->width()-2*Side, h=parentWidget()->height();
        bool queuePage=!grid && detail.isEmpty(), blank=grid && lists.isEmpty();
        bool normal=grid&&!selectionModel()->hasSelection();
        create->setVisible(normal);sort->setVisible(normal&& !blank);
        heading->setVisible(detail.isEmpty());
        add->setVisible(queuePage);arrow->setVisible(queuePage);
        create->setGeometry(Side+2,82,125,32);sort->setGeometry(Side+w-169,82,152,32);
        add->setGeometry(Side+w-150,21,116,32);arrow->setGeometry(Side+w-34,21,34,32);
        empty->setVisible(blank);empty->setGeometry((parentWidget()->width()-empty->width())/2,int(h*.427),empty->width(),150);
        header->setVisible(!detail.isEmpty());header->setGeometry(Side,21,w,238);
        bar->setGeometry(Side,detail.isEmpty()?74:265,w,48);
        name->resize(w-254,54);
        if(auto pl=findList(detail)) name->setText(name->fontMetrics().elidedText(pl->name,Qt::ElideRight,w-254));
        int y=!detail.isEmpty()?318:141;
        setGeometry(grid?Side-4:Side,y,grid?w+8:w,qMax(0,h-y));
        bar->setVisible(queuePage||selectionModel()->hasSelection());
    }
public:
    QLabel *heading=nullptr;
    QStringList queue;
    QString current;
    void setAutoplay(bool on) { autoplay=on; save(); }
    int folderPolicy=0;
    bool shuffle=false, autoplay=true;
    QElapsedTimer navigationCheck;
    bool nextEnabled=false;
    bool canAdvance() {
        if(!navigationCheck.isValid() || navigationCheck.elapsed()>=1000) {
            nextEnabled=!adjacent(false,true).isEmpty();
            navigationCheck.start();
        }
        return nextEnabled;
    }
    int repeat=0,pageIndex=0;
    std::function<void(bool)> choose;
    Library(QWidget *parent,History &h,std::function<void(QString,bool)> onPlay)
        :QListWidget(parent),history(h),play(onPlay),toast(new Toast(parent)) {
        store=QDir(qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE",
            QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))).filePath("playlists.json");
        load();worker.setMaxThreadCount(1);
        setItemDelegate(new Delegate(this)); setMouseTracking(true);
        setSelectionMode(ExtendedSelection);setVerticalScrollMode(ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setResizeMode(Adjust);setFrameShape(QFrame::NoFrame);
        setStyleSheet("QListWidget{background:transparent;border:0}"
            "QDialog{background:#2b2b2b;color:white} QDialog QLabel{color:white}"
            "QDialog QPushButton{background:#414141;color:white;padding:7px 16px}"
            "QDialog QPushButton:hover{background:#555} QDialog QPushButton:default{background:#ff8a2a;color:black}");
        verticalScrollBar()->setStyleSheet("QScrollBar:vertical{background:transparent;width:10px;margin:2px} QScrollBar::handle:vertical{background:#4a4448;border-radius:4px;min-height:30px} QScrollBar::handle:vertical:hover{background:#625b60} QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0} QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}");
        setContextMenuPolicy(Qt::CustomContextMenu);
        connect(this,&QWidget::customContextMenuRequested,this,[this](QPoint p){if(auto it=itemAt(p)) menuFor(it->text());});
        bar=new SelectionStrip(parent);bar->compact=true;
        bar->toggle=[this](bool on){if(on) selectAll();else clearSelection();};
        bar->clear=[this]{clearSelection();};
        commands=new QHBoxLayout(bar);commands->setSpacing(16);commands->setContentsMargins(0,0,0,0);
        header=new QFrame(parent);header->setObjectName("detail");
        header->setStyleSheet("#detail{background:rgba(255,255,255,16);border:1px solid rgba(255,255,255,10);border-radius:8px}");
        art=new QLabel(header);art->setGeometry(16,16,208,208);
        name=new QLabel(header);name->setFont(shell::font(40,true));name->setTextFormat(Qt::PlainText);
        name->setGeometry(238,18,406,54);
        countText=new QLabel(header);countText->setGeometry(240,79,300,20);countText->setStyleSheet("color:#bdbaba");
        int x=241;
        auto control=[&](QString text,QString icon,std::function<void()> fn) {
            auto b=new SelectionButton(text,icon,header,true);connect(b,&QPushButton::clicked,this,fn);
            b->move(x,123);x+=b->width()+17;return b;
        };
        playAll=control("Play all","play_o",[this]{open(findList(detail)->files,true);});
        addAll=control("Add to","add",[this]{addTo(findList(detail)->files);});
        control("Rename","rename",[this]{changeName(detail,{},qobject_cast<QWidget*>(sender()));});
        control("Delete","trash",[this]{eraseLists({detail});});
        empty=new QWidget(parent);
        auto logo=new QLabel(empty);logo->setPixmap(glyph(true));logo->setGeometry(0,0,131,150);
        auto msg=new QLabel("You don't have any playlists",empty);msg->setFont(shell::font(28,true));
        msg->adjustSize();msg->move(172,54-msg->height()/2);empty->setFixedSize(174+msg->width(),150);
        auto make=[this]{changeName({},{},qobject_cast<QWidget*>(sender()));};
        auto makeButton=button(empty,"+   Create a new playlist",make);
        makeButton->setGeometry(172,81,205,32);
        create=button(parent,"+   New playlist",make);
        for(auto b:{create,makeButton}) b->setStyleSheet("background:#ff8a2a;color:black");
        auto split=[this,parent](QString label,int x,int w,bool dropdown) {
            auto b=new FaceButton(label,parent);
            b->setFace("add-files",QRect(x,0,w,32));b->setCursor(Qt::PointingHandCursor);
            connect(b,&QPushButton::clicked,this,[this,dropdown]{
                if(dropdown) fileMenu(arrow,true,[this](bool folder){choose(folder);});
                else choose(false);
            });
            return b;
        };
        add=split("Add file(s)",0,116,false);
        arrow=split("Add folder",116,34,true);
        sort=button(parent,"",[this]{
            DarkMenu m(this);
            for(bool date:{false,true}) m.addAction(date?"Date modified":"A - Z",[this,date]{byDate=date;save();refresh();});
            m.exec(sort->mapToGlobal(QPoint(0,34)));
        });
        sort->setStyleSheet("background:transparent");
        connect(this,&QListWidget::itemSelectionChanged,this,[this]{actions();layout();viewport()->update();});
        showPage(0);
    }
    ~Library() {worker.clear();worker.waitForDone();}
    bool inDetail() const {return !detail.isEmpty();}
    void showPage(int index) {
        bool changed=index!=pageIndex;
        pageIndex=index;
        if(index!=1 && index!=2) {
            detail.clear();grid=false;hide();
            bar->hide();header->hide();empty->hide();
            for(auto b:{create,sort,add,arrow}) b->hide();
            return;
        }
        show();
        if(changed) {detail.clear();grid=index==2;refresh();}
        else layout();
    }
    void toGrid() {detail.clear();grid=true;refresh();}
    void refresh() {
        navigationCheck.invalidate();
        if(pageIndex!=1 && pageIndex!=2) return;
        QSignalBlocker blocker(this);
        int scroll=verticalScrollBar()->value();clear();
        qDeleteAll(transitions);transitions.clear();cardHover.clear();hotCard=pressedRow=-1;
        setViewMode(grid?IconMode:ListMode);setMovement(Static);
        setGridSize(grid?QSize(Tile,TileHeight):QSize());
        setDragDropMode(grid?NoDragDrop:InternalMove);
        setDefaultDropAction(Qt::MoveAction);
        if(grid) {
            sort->setText(byDate?"Sort by: Modified  ⌄":"Sort by: A - Z   ⌄");
            std::stable_sort(lists.begin(),lists.end(),[this](auto &a,auto &b){
                return byDate?a.modified>b.modified:a.name.compare(b.name,Qt::CaseInsensitive)<0;
            });
            for(auto &pl:lists) {
                auto it=new QListWidgetItem(pl.id,this);it->setSizeHint({Tile,TileHeight});
                it->setData(Qt::UserRole,artwork(pl.files,Cover));
                it->setData(Qt::AccessibleTextRole,pl.name);
            }
        } else {
            auto pl=findList(detail);
            if(pl) {
                countText->setText(QString::number(pl->files.size())+(pl->files.size()==1?" item":" items"));
                playAll->setEnabled(!pl->files.isEmpty());addAll->setEnabled(!pl->files.isEmpty());
                art->setPixmap(artwork(pl->files,208));
            }
            for(auto f:pl?pl->files:queue) {
                auto it=new QListWidgetItem(f,this);it->setSizeHint({0,Pitch});
                bool exists=QFileInfo(f).isFile();
                it->setData(Qt::UserRole,!exists);
                it->setFlags(it->flags()&~Qt::ItemIsDropEnabled);
                if(!exists || durations.contains(f)) continue;
                durations[f]=0;
                worker.start([this,f]{
                    auto ms=rs_duration(QDir::toNativeSeparators(f).toUtf8().constData());
                    QMetaObject::invokeMethod(this,[this,f,ms]{durations[f]=ms;viewport()->update();},Qt::QueuedConnection);
                });
            }
        }
        actions();layout();verticalScrollBar()->setValue(scroll);
    }

    using Fields=QList<QPair<QString,QString>>;
    struct Properties {Fields video,audio,subs;qint64 length=0;};
    std::function<void(Properties&)> describe;
    void properties(QString file,QWidget *playback=nullptr) {
        if(file.isEmpty()) return;
        if(playback) {
            if(auto open=playback->findChild<QDialog*>("playbackProperties",Qt::FindDirectChildrenOnly)) {
                open->raise();open->activateWindow();return;
            }
        }
        QFileInfo info(file);
        Properties data;
        if(describe&&!file.compare(current,Qt::CaseInsensitive)) describe(data);
        if(data.length<=0) data.length=durations.value(file,history.find(file,info.size())["duration"].toInteger());
        QStringList units{"B","KB","MB","GB","TB"};
        double bytes=info.size();int unit=0;
        while(bytes>=1024&&unit<4) {bytes/=1024;++unit;}
        auto ms=data.length;
        QString length=ms<=0?"-":QString("%1:%2:%3").arg(ms/3600000,2,10,QChar('0'))
            .arg(ms/60000%60,2,10,QChar('0')).arg(ms/1000%60,2,10,QChar('0'));
        auto &dlg=*new QDialog(playback?playback:this);
        dlg.setAttribute(Qt::WA_DeleteOnClose);
        dlg.setWindowTitle("Properties");dlg.setMinimumWidth(520);
        dlg.setStyleSheet("QDialog{background:#2b2b2b;color:white} QLabel{font-size:13px} QPushButton{padding:7px 16px;background:#414141}");
        auto layout=new QVBoxLayout(&dlg);layout->setContentsMargins(26,22,26,22);layout->setSpacing(4);
        auto section=[&](QString title,const Fields &fields){
            if(fields.isEmpty()) return;
            auto head=new QLabel(title);head->setStyleSheet("color:#ff8a2a;font-weight:600;margin-top:10px");layout->addWidget(head);
            auto rows=new QGridLayout;rows->setHorizontalSpacing(18);rows->setVerticalSpacing(6);rows->setColumnStretch(1,1);
            int i=0;
            for(auto &field:fields) {
                auto key=new QLabel(field.first);key->setStyleSheet("color:#a0a0a0");
                auto value=new QLabel;value->setTextFormat(Qt::PlainText);value->setText(field.second);
                value->setTextInteractionFlags(Qt::TextSelectableByMouse);value->setWordWrap(true);
                rows->addWidget(key,i,0,Qt::AlignTop);rows->addWidget(value,i++,1);
            }
            layout->addLayout(rows);
        };
        section("File",{{"Name",info.fileName()},{"Folder",QDir::toNativeSeparators(info.absolutePath())},
            {"Size",info.exists()?QString::number(bytes,'f',unit?2:0)+" "+units[unit]:"-"},
            {"Modified",info.exists()?info.lastModified().toString("yyyy-MM-dd HH:mm"):"-"},{"Duration",length}});
        section("Video",data.video);section("Audio",data.audio);section("Subtitles",data.subs);
        layout->addSpacing(10);auto close=new QPushButton("Close");layout->addWidget(close,0,Qt::AlignRight);
        connect(close,&QPushButton::clicked,&dlg,&QDialog::accept);
        if(playback) {dlg.setObjectName("playbackProperties");dlg.show();}
        else dlg.exec();
    }
    void launch(QString file,bool stay) {
        current=file; refresh();play(file,stay);
    }
    void open(QStringList files,bool exact=false) {
        files=cleanFiles(files);
        if(files.isEmpty()) {notice("No available videos.");return;}
        QString file=files.first();
        if(exact || files.size()>1) queue=files;
        else if(!queue.contains(file,Qt::CaseInsensitive)) {
            queue=folderPolicy==1 ? folderVideos(QFileInfo(file).absolutePath()) :
                  folderPolicy==2 ? QStringList{file} : episodes(file);
            if(!queue.contains(file,Qt::CaseInsensitive)) queue.prepend(file);
        }
        else file=*std::find_if(queue.begin(),queue.end(),[&](auto f){return !file.compare(f,Qt::CaseInsensitive);});
        launch(file,false);
    }
    void openGroup(const QString &file,QStringList files) {
        files=cleanFiles(files);
        if(!files.contains(file,Qt::CaseInsensitive)) return open({file});
        auto keys=[](const QStringList &paths) {
            QSet<QString> result;
            for(auto &path:paths) result.insert(path.toCaseFolded());
            return result;
        };
        if(keys(files)!=keys(queue)) queue=files;
        open({file});
    }
    void append(QStringList files) {
        auto more=cleanFiles(files,queue);
        if(more.isEmpty()) {notice("Nothing new to add");return;}
        queue+=more;
        if(current.isEmpty()) launch(more.first(),true);
        else refresh();
        notice("Added "+QString::number(more.size())+(more.size()==1?" video":" videos"));
    }
    void dropped(QStringList files) {
        if(auto pl=findList(detail)) {
            auto more=cleanFiles(files,pl->files);
            if(more.isEmpty()) {notice("Nothing new to add");return;}
            updateOrder(pl->files+more);
        } else if(pageIndex==1) append(files);
        else open(files);
    }
    void nextUp(QStringList files) {
        files=cleanFiles(files,{current});
        if(files.isEmpty()) {notice("No available videos to add.");return;}
        if(current.isEmpty() || queue.isEmpty()) {
            if(pageIndex!=1) queue=files;
            launch(files.first(),pageIndex!=1);
            return;
        }
        queue.removeIf([&](auto f){return files.contains(f,Qt::CaseInsensitive);});
        int at=queue.indexOf(current)+1;
        for(auto f:files) queue.insert(at++,f);
        refresh();
    }
    QString adjacent(bool back=false,bool check=false) const {
        int at=queue.indexOf(current), n=queue.size();
        if(current.isEmpty() || !n || (back&&at<0)) return {};
        QStringList choices;
        for(int k=1;k<=n;++k) {
            int j=at+(back?-k:k);
            if(j<0 || j>=n) {
                if(repeat!=1 && (back||!shuffle)) break;
                j=(j+n)%n;
            }
            if(j==at || !QFileInfo(queue[j]).isFile()) continue;
            if(check || back || !shuffle) return queue[j];
            choices<<queue[j];
        }
        return choices.isEmpty()?QString():choices[QRandomGenerator::global()->bounded(int(choices.size()))];
    }
    void replay() {
        if(!current.isEmpty()&&!queue.contains(current)) {queue.prepend(current);refresh();}
    }
    void mode(bool random) {
        navigationCheck.invalidate();
        if(random) shuffle=!shuffle;
        else repeat=(repeat+1)%3;
        save();
    }
};
}
