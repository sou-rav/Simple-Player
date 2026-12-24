#include <QPointer>
// Windows shell. Measurements are Qt logical pixels from player.py, not device pixels.
#pragma once
#include <QScreen>
#include <QtWidgets>
#include "history.hpp"

#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <functional>
#include <cmath>

namespace shell {
constexpr int Caption=32, Rail=48, Side=56, Panel=320, ThumbW=192, ThumbH=108;
constexpr int BrandLeft=60, BrandSize=18, BrandGap=10, HomeCaption=48; // Same logo x on both pages.
constexpr int MenuY=65, NavPitch=40, SearchY=MenuY+NavPitch, HomeY=SearchY+48;
constexpr int HomeHeadingTop=6; // Align Home and Open file without moving Recent media.
constexpr int BarDrift=14; // Playback caption slide in logical pixels.
constexpr int CardPitch=202, RowPitch=159, Picture=262, PictureGap=34;
const QStringList pages{"Home","Play queue","Playlists","Settings"};
const QStringList keys{"home","queue","playlists","settings"};

QFont font(int size, bool bold=false) {
    QString face = "Segoe UI Variable " + QString(size>=28?"Display":size<=12?"Small":"Text");
    QFont f(QStringList{bold ? face+" Semibold" : face, face, "Segoe UI"});
    f.setPixelSize(size);
    f.setWeight(bold?QFont::DemiBold:QFont::Normal);
    return f;
}

// Fixed-size artwork rendered from the original Qt controls. Buttons retain
// native keyboard, focus and accessibility handling at every display scale.
class FaceButton final : public QPushButton {
    QPixmap face;
    QString asset;
    QVariantAnimation splitHover;
    bool split() const {return asset=="accent" || asset=="split" || asset=="add-files";}
    void fadeSplit(int to,int duration) {
        if(!split()) return;
        splitHover.stop();splitHover.setStartValue(splitHover.currentValue().toDouble());
        splitHover.setEndValue(double(to));splitHover.setDuration(duration);
        splitHover.setEasingCurve(QEasingCurve::OutCubic);splitHover.start();
    }
    void enterEvent(QEnterEvent *e) override {QPushButton::enterEvent(e);fadeSplit(1,140);}
    void leaveEvent(QEvent *e) override {QPushButton::leaveEvent(e);fadeSplit(0,200);}
public:
    using QPushButton::QPushButton;
    void setFace(QString key, QRect logicalPart={}) {
        if(asset==key) return;
        if(asset.isEmpty()) connect(&splitHover,&QVariantAnimation::valueChanged,this,[this]{update();});
        asset=key;
        face=QPixmap(QCoreApplication::applicationDirPath()+"/shell-icons/"+key+".png");
        if(!logicalPart.isNull()) face=face.copy(logicalPart.x()*3,logicalPart.y()*3,
                                                 logicalPart.width()*3,logicalPart.height()*3);
        update();
    }
    void paintEvent(QPaintEvent *event) override {
        if(face.isNull()) {QPushButton::paintEvent(event);return;}
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        if(underMouse()&&objectName()=="Close") p.fillRect(rect(),QColor("#c42b1c"));
        p.drawPixmap(rect(),face);
        if(split()) {
            bool accent=asset=="accent";
            QPainterPath path;
            path.addRoundedRect(QRectF(width()==34?-116:0,0,150,32).adjusted(.5,.5,-.5,-.5),6,6);
            p.setRenderHint(QPainter::Antialiasing);
            QColor tint(accent?Qt::black:Qt::white);
            tint.setAlpha(int((accent?26:22)*splitHover.currentValue().toDouble()));
            p.fillPath(path,tint);
        } else if(underMouse()&&objectName()!="Close") p.fillRect(rect(),QColor(255,255,255,18));
        if(hasFocus()&&testAttribute(Qt::WA_KeyboardFocusChange)) {
            p.setPen(Qt::white);p.drawRect(rect().adjusted(1,1,-2,-2));
        }
    }
};
}
#include "controls.hpp"
#include "library.hpp"
#include "settings.hpp"
#include "board.hpp"
#include "pictures.hpp"
namespace shell {
class CaptionButton final : public QPushButton {
    QVariantAnimation hover,press;
    bool nav() const {return !property("caption").isValid();}
    void enterEvent(QEnterEvent *e) override {
        QPushButton::enterEvent(e);tween(hover,1,nav()?180:120);
    }
    void leaveEvent(QEvent *e) override {
        QPushButton::leaveEvent(e);tween(hover,0,nav()?260:160);
        if(nav()) tween(press,0,260);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const double h=isEnabled()?hover.currentValue().toDouble():0;
        p.translate(width()/2.,height()/2.);
        if(nav()) {
            const double d=press.currentValue().toDouble(),s=1-.14*d+.03*h;
            p.setRenderHint(QPainter::Antialiasing);
            p.scale(s,s);
            p.setPen(Qt::NoPen);p.setBrush(QColor(255,255,255,int(30*h+26*qMax(0.,d))));
            p.drawRoundedRect(QRectF(-18,-12,36,24),5,5);
            if(accessibleName()=="Home") {
                p.setPen(Qt::white);
                QFont icons("Segoe Fluent Icons");icons.setPixelSize(16);p.setFont(icons);
                p.drawText(QRectF(-20,-14,40,28),Qt::AlignCenter,QString(QChar(0xe80f)));
                return;
            }
            p.setBrush(Qt::NoBrush);p.scale(20./24,20./24);
            p.setPen(QPen(isEnabled()?QColor(Qt::white):QColor("#5a5a5a"),1.55,Qt::SolidLine,Qt::FlatCap,Qt::MiterJoin));
            p.drawLine(QPointF(8.4,0),QPointF(-8.4,0));
            p.drawPolyline(QPolygonF{{-2.3,-6.1},{-8.4,0},{-2.3,6.1}});
            return;
        }
        const int pos=property("caption").toInt();
        p.fillRect(-23,-16,46,32,pos==1?QColor(196,43,28,int(255*h)):QColor(255,255,255,int(22*h)));
        // Windows caption symbols: ChromeMinimize, ChromeClose, ChromeRestore and ChromeMaximize.
        const ushort symbol=pos==3?0xe921:pos==1?0xe8bb:window()->isMaximized()?0xe923:0xe922;
        QFont icons("Segoe Fluent Icons");
        icons.setPixelSize(10);
        p.setFont(icons);
        p.setPen(Qt::white);
        p.drawText(QRectF(-23,-16,46,32),Qt::AlignCenter,QString(QChar(symbol)));
    }
public:
    CaptionButton(QWidget *parent,QString name,int pos=0):QPushButton(parent) {
        setAccessibleName(name);setFocusPolicy(Qt::NoFocus);
        if(pos) setProperty("caption",pos);
        else {
            setCursor(Qt::PointingHandCursor);
            connect(this,&QPushButton::pressed,this,[this]{tween(press,1,80);});
            connect(this,&QPushButton::released,this,[this]{tween(press,0,420,2.4);});
        }
        for(auto anim:{&hover,&press}) connect(anim,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
};

class Window final : public QWidget {
    QWidget *movie = nullptr;
    bool preview = false;
    QWidget *caption;
    QLabel *mark;
    QGraphicsOpacityEffect *captionFade;
    QPointer<QVariantAnimation> movieSlide;
    using Action=std::function<void()>;
    QWidget *panel=nullptr, *rail, *page, *scrim=nullptr;
    QLineEdit *search;
    CaptionButton *back,*maximize=nullptr;
    FaceButton *open,*arrow,*sort;
    QLabel *heading,*message,*body,*illustration,*section,*hint;
    QScrollArea *scroll;
    QWidget *grid;
    QList<QPushButton*> nav, panelNav;
    QPropertyAnimation *slide;
    QString profile, sortKey="name", sortDirection="asc";
    struct Card {QString title; QWidget *tile;};
    QList<Card> cards;
    int active=0;
    bool expanded=false;
    QSettings settings;
    bool fromVideo=false;

    QIcon icon(QString key) const {
        return QIcon(QCoreApplication::applicationDirPath()+"/shell-icons/"+key+".png");
    }
    FaceButton *button(QWidget *parent,QString name,QString label,Action action) {
        auto *b=new FaceButton(label,parent);
        b->setAccessibleName(name);
        b->setObjectName(name);
        connect(b,&QPushButton::clicked,this,std::move(action));
        return b;
    }
    QLabel *label(QWidget *parent,QString value,int size,bool bold=false) {
        auto *l=new QLabel(value,parent); l->setFont(shell::font(size,bold)); return l;
    }
public:
    void showQueue() {
        if(active==1 && (!movie || preview)) {
            const bool resumeVideo=fromVideo && movie;
            navigate(0);
            if(resumeVideo) playbackBack();
            return;
        }
        fromVideo=movie&&!preview;
        if(fromVideo) playbackPreview();
        navigate(1);
    }
    void choose(bool folder,bool append=false) {
        QStringList files;
        if(folder) {
            auto dir=QFileDialog::getExistingDirectory(this,"Open folder",settings.value("lastDir").toString());
            if(dir.isEmpty()) return;
            if(!append) return saveFolder(dir);
            files=folderVideos(dir);
            if(files.isEmpty()) {QMessageBox::information(this,"Simple Player","No videos in this folder.");return;}
        } else {
            files=QFileDialog::getOpenFileNames(this,append?"Add videos to the queue":"Open video",
                settings.value("lastDir").toString(),"Video files ("+patterns+");;All files (*.*)");
            if(!files.isEmpty()) settings.setValue("lastDir",QFileInfo(files.first()).absolutePath());
        }
        if(files.isEmpty()) return;
        if(append) library->append(files);
        else library->open(files,folder);
    }
private:
    void dragEnterEvent(QDragEnterEvent *e) override {
        if(e->mimeData()->hasUrls()) e->acceptProposedAction();
    }
    void dropEvent(QDropEvent *e) override {
        QStringList files,subtitles;
        QString folder;
        for(auto url:e->mimeData()->urls()) if(url.isLocalFile()) {
            auto f=url.toLocalFile();
            if(QFileInfo(f).isDir()) {
                if(active==1||library->inDetail()) files+=folderVideos(f);
                else if(folder.isEmpty()) folder=f;
            }
            else if(QDir::match(subtitlePatterns.split(' '),QFileInfo(f).fileName())) subtitles<<f;
            else files<<f;
        }
        if(!files.isEmpty()) {
            if(movie&&!preview) library->open(files);
            else library->dropped(files);
        } else if(!folder.isEmpty()) saveFolder(folder);
        else if(!movie || subtitles.isEmpty()) return;
        if(movie && !subtitles.isEmpty()) addSubtitles(subtitles);
        e->acceptProposedAction();
    }
    void goBack() {
        if(movie&&!preview) playbackBack();
        else if(library->inDetail()) {library->toGrid();layoutPage();}
        else if(active) navigate(0);
        else if(movie) playbackBack();
    }
    void togglePanel(bool show) {
        slide->stop(); expanded=show;
        if(show) {scrim->show();scrim->raise();panel->show();panel->raise();caption->raise();}
        if(!show) search->clearFocus();
        slide->setStartValue(panel->size());
        slide->setEndValue(QSize(show?Panel:Rail,panel->height()));
        slide->setDuration(show?240:200);
        slide->start();
    }
    void navigate(int index) {
        bool changed=active!=index;
        if(index!=0) selectedPaths.clear();
        if(index!=1) fromVideo=false;
        if(index==2 && library->inDetail()) library->toGrid();
        active=index; heading->setText(pages[index]); back->setEnabled(movie || index!=0);
        for(int i=0;i<4;++i) for(auto b:{nav[i+2],panelNav[i+2]}) b->setChecked(i==index);
        if(expanded) togglePanel(false);
        layoutPage();
        if(changed) {
            auto *effect=new QGraphicsOpacityEffect(page);
            page->setGraphicsEffect(effect);
            auto *fade=new QPropertyAnimation(effect,"opacity",effect);
            fade->setDuration(170); fade->setStartValue(0.);fade->setEndValue(1.);
            fade->setEasingCurve(QEasingCurve::OutCubic);
            connect(fade,&QPropertyAnimation::finished,effect,[this]{page->setGraphicsEffect(nullptr);},Qt::QueuedConnection);
            fade->start(QAbstractAnimation::DeleteWhenStopped);
        }
    }
    void addRail(QWidget *parent,QList<QPushButton*> &list,bool wide) {
        QStringList names{"Menu","Search"}; names+=pages;
        QStringList icons{"menu","search"}; icons+=keys;
        for(int i=0;i<names.size();++i) {
            auto b=new NavButton(wide&&i>=2?names[i]:"",icons[i],wide,parent);
            b->setAccessibleName(names[i]);
            if(!wide) {
                b->setToolTip(i==0?QStringLiteral("Open menu"):names[i]);
                b->setStyleSheet("QToolTip{background:#2b2b2b;color:white;border:1px solid #484848;"
                                 "border-radius:5px;padding:4px 8px;font-size:13px}");
            }
            connect(b,&QPushButton::clicked,this,[this,i] {
                if(i>=2) navigate(i-2);
                else {togglePanel(i==1||!expanded); if(i==1) search->setFocus();}
            });
            b->setCheckable(i>=2);list<<b;
            if(wide && i==1) b->hide();
        }
    }
    SelectionStrip *selectionBar=nullptr;
    QSet<QString> selectedPaths;
    QList<MediaTile*> media;
    QStringList selectedFiles() const {
        QStringList files;
        for(auto tile:media) if(tile->selected) files+=tile->paths;
        files.removeDuplicates();return files;
    }
    void syncSelection() {
        int count=0;
        for(auto tile:media) {
            tile->selected=std::all_of(tile->paths.begin(),tile->paths.end(),[this](auto &file){return selectedPaths.contains(file);});
            tile->selecting=!selectedPaths.isEmpty();
            count+=tile->selected;tile->update();
        }
        selectionBar->all=count&&count==media.size();
        selectionBar->count=count;
        selectionBar->update();
    }
    void resetSelection() {selectedPaths.clear();layoutPage();}
    void playTile(MediaTile *tile) {
        auto file=tile->path();auto queue=tile->queue;
        resetSelection();
        if(queue.isEmpty()) library->open({file});
        else library->openGroup(file,queue);
    }
    struct Removal {
        QString label,folder;
        int index=-1;
        QVariantMap hidden,last;
        History::Removal records;
    };
    QList<Removal> removals;
    void notifyHome(QString message) {
        library->notice(message);
    }
    void removeHome(QStringList files,QString folder={}) {
        Removal rec;
        auto hidden=settings.value("hidden").toMap(),last=settings.value("lastMember").toMap();
        auto list=roots();
        if(folder.isEmpty()) {
            int count=0;
            for(auto b:media) if(files.contains(b->path())) {
                ++count;rec.label=b->accessibleName();
                if(b->root.isEmpty()) continue;
                auto keys=hidden.value(b->root).toStringList();
                auto delta=rec.hidden.value(b->root).toStringList();
                for(auto &key:b->hide) if(!keys.contains(key)) {keys<<key;delta<<key;}
                rec.hidden[b->root]=delta;hidden[b->root]=keys;
            }
            if(count>1) rec.label=QString::number(count)+" items";
        } else {
            rec.folder=folder;rec.label=QDir(folder).dirName();rec.index=list.indexOf(folder);
            if(rec.index<0) return;
            list.removeAt(rec.index);
            rec.hidden[folder]=hidden.take(folder);
            for(auto dir:last.keys()) if(QFileInfo(dir).absolutePath()==folder) rec.last[dir]=last.take(dir);
            for(auto &sec:sections) if(sec.root==folder)
                for(auto &item:sec.items) files+=item.members;
        }
        if(!history.forget(files,folder,rec.records)) return notifyHome("Could not save history");
        settings.setValue("hidden",hidden);settings.setValue("lastMember",last);settings.setValue("folders",list);
        removals.append(rec);
        if(removals.size()>10) removals.removeFirst();
        if(stopRemoved&&files.contains(library->current,Qt::CaseInsensitive)) stopRemoved();
        selectedPaths.clear();reloadFolders();
        notifyHome(folder.isEmpty()?"Removed "+rec.label+". Press Ctrl+Z to undo.":
            "Folder removed from Home. Your files were not touched. Press Ctrl+Z to undo.");
    }
    void undoHome() {
        if(active||!page->isVisible()||(movie&&!preview)||qobject_cast<QLineEdit*>(QApplication::focusWidget())||removals.isEmpty()) return;
        auto rec=removals.last();
        if(!history.restore(rec.records)) return notifyHome("Could not restore history");
        removals.removeLast();
        auto hidden=settings.value("hidden").toMap(),last=settings.value("lastMember").toMap();
        if(rec.folder.isEmpty()) {
            for(auto &dir:rec.hidden.keys()) {
                auto keys=hidden.value(dir).toStringList();
                for(auto &key:rec.hidden.value(dir).toStringList()) keys.removeAll(key);
                hidden[dir]=keys;
            }
        } else {
            auto list=roots();
            if(!list.contains(rec.folder,Qt::CaseInsensitive)) {
                list.insert(qMin(rec.index,int(list.size())),rec.folder);
                settings.setValue("folders",list.mid(0,30));
                hidden.insert(rec.hidden);
                for(auto &dir:rec.last.keys()) if(!last.contains(dir)) last[dir]=rec.last.value(dir);
                settings.setValue("lastMember",last);
            }
        }
        settings.setValue("hidden",hidden);reloadFolders();notifyHome("Restored "+rec.label+".");
    }
    QThreadPool pictureWorker;
    QTimer autoPicture;
    QSet<QString> attempted;
    bool sampling=false;
    bool playbackBusy=false;
    std::atomic_bool cancelPicture=false;
    int pictureFailures=0;
    void nextPicture() {
        if(sampling || pictureFailures>=3 || active!=0 || playbackBusy || !isVisible()) return;
        QString file,target;
        qint64 size=0;
        QSet<QString> missing;
        bool visibleJob=false;
        for(auto tile:media) {
            const bool visible=!tile->visibleRegion().isEmpty();
            for(const auto &path:tile->paths.mid(0,4)) {
                QFileInfo info(path);
                if(!info.isFile() || info.size()<=0) continue;
                auto dest=history.pictureFile(path,info.size(),false);
                if(attempted.contains(dest) || settings.contains("noPicture/"+QFileInfo(dest).fileName()) ||
                   QFileInfo::exists(history.thumbnail(path,info.size()))) continue;
                missing.insert(dest);
                if(file.isEmpty() || visible) {file=path;size=info.size();target=dest;}
                if(visible) {visibleJob=true;break;}
            }
            if(visibleJob) break;
        }
        if(file.isEmpty() || (!visibleJob && missing.size()>100)) return;
        attempted.insert(target);
        sampling=true;
        cancelPicture=false;
        pictureWorker.start([this,file,size,target]{
            auto frames=samples(file,false,&cancelPicture);
            QImage best;
            double score=-1;
            for(auto &f:frames) if(f.score>score) {score=f.score;best=f.image;}
            if(best.isNull() && !frames.isEmpty() && !cancelPicture) {
                auto fallback=samples(file,true,&cancelPicture);
                best=fallback.isEmpty()?frames.first().image:fallback.first().image;
            }
            QMetaObject::invokeMethod(this,[this,file,size,target,best]{
                sampling=false;
                if(cancelPicture) {attempted.remove(target);autoPicture.start();return;}
                if(QFileInfo(file).size()!=size) {autoPicture.start();return;}
                if(best.isNull()) {
                    ++pictureFailures;
                    settings.setValue("noPicture/"+QFileInfo(target).fileName(),QDateTime::currentMSecsSinceEpoch());
                } else pictureFailures=0;
                if(!best.isNull() && !QFileInfo::exists(history.thumbnail(file,size)) &&
                   storePicture(target,best)) {
                    for(auto tile:media) if(tile->paths.contains(file)) tile->refreshPicture();
                    library->viewport()->update();
                }
                autoPicture.start();
            },Qt::QueuedConnection);
        });
    }
    void resetPicture(QString file,qint64 size) {
        auto picked=history.pictureFile(file,size,true);
        auto target=history.pictureFile(file,size,false);
        attempted.remove(target);
        settings.remove("noPicture/"+QFileInfo(target).fileName());
        if(QFileInfo::exists(picked) && !QFile::remove(picked)) {notifyHome("Could not reset picture");return;}
        loadCards();layoutPage();library->viewport()->update();
    }
    void changePicture(QString file,QPoint point) {
        auto size=QFileInfo(file).size();
        auto picked=history.pictureFile(file,size,true);
        auto time=currentFrame?currentFrame(file).first:-1;
        auto box=new PictureFlyout(this,displayName(file),time,QFileInfo::exists(picked),point);
        box->pick=[this,picked,file,size](QImage image){
            if(QFileInfo(file).size()!=size || !storePicture(picked,image)) {notifyHome("Could not save picture");return;}
            loadCards();layoutPage();library->viewport()->update();
        };
        connect(box->current,&QPushButton::clicked,box,[this,box,file]{
            if(currentFrame) box->pick(cardPicture(currentFrame(file).second));
            box->close();
        });
        if(box->automatic) connect(box->automatic,&QPushButton::clicked,box,[this,box,file,size]{
            resetPicture(file,size);box->close();
        });
        box->show();
        pictureWorker.start([this,file,guard=QPointer<PictureFlyout>(box)]{
            auto frames=samples(file);
            QMetaObject::invokeMethod(this,[guard,frames]{
                if(guard) {guard->frames=frames;guard->update();}
            },Qt::QueuedConnection);
        },1);
    }
    void namesChanged() {
        names.save(settings);
        loadCards();layoutPage();library->viewport()->update();prefs->updateRules();
        if(movie&&!library->current.isEmpty()) {
            auto name=displayName(library->current);
            setWindowTitle(name+" - Simple Player");
            if(titleChanged) titleChanged(name);
        }
    }
    static QString showKey(MediaTile *tile) {
        // Only loose episode stacks hide their members individually. Directory stacks keep their folder name.
        if(tile->paths.size()<2||tile->hide!=tile->paths) return {};
        return parseEpisode(tile->path()).key.section('|',0,0);
    }
    void renameCard(MediaTile *tile) {
        auto file=tile->path(),key=showKey(tile);
        if(tile->paths.size()>1&&key.isEmpty()) return;
        auto old=key.isEmpty()?displayName(file):tile->accessibleName();
        auto point=tile->mapToGlobal(QPoint(0,tile->height()/2));
        Library::NameFlyout dialog(this,old,"Rename",point,true);
        if(dialog.exec()!=QDialog::Accepted) return;
        auto text=dialog.automatic?QString():dialog.edit.text().simplified();
        if(!key.isEmpty()) {
            if(text.isEmpty()) names.shows.remove(key);
            else names.shows.insert(key,text);
            namesChanged();
            notifyHome(text.isEmpty()?"Automatic show name restored.":"Show name changed.");
            return;
        }
        if(!dialog.automatic&&(text.isEmpty()||text==old)) return;
        names.setFile(file,text);
        namesChanged();
        if(dialog.automatic) {notifyHome("Automatic name restored.");return;}
        notifyHome("Renamed to '"+text+"'.");
        auto rule=removedPiece(old,text);
        if(rule.isEmpty()||names.rules.contains(rule)) return;
        auto quoted="\u201c"+rule.value("text").toString()+"\u201d";
        if(library->confirm("Also hide this piece on other videos?",
            "Hide "+quoted+" at the "+rule.value("side").toString()+" of the name on every video that has it.",
            "Yes, hide it","No, only this video")) {
            names.rules.append(rule);namesChanged();
            notifyHome(quoted+" is hidden. You can undo it in Settings.");
        }
    }
    MediaTile *selectedCard() const {
        MediaTile *one=nullptr;
        for(auto tile:media) if(tile->selected) {
            if(one) return nullptr;
            one=tile;
        }
        return one;
    }
    void tileMenu(MediaTile *tile,QPoint pos) {
        QStringList files=tile&&!tile->selected?tile->paths:selectedFiles();
        if(files.isEmpty()) return;
        DarkMenu m(this);
        if(tile) {
        m.addAction("Play",[this,files]{
            for(auto b:media) if(b->paths==files) return playTile(b);
            resetSelection();library->open(files,true);
        });
        m.addAction("Play next",[this,files]{resetSelection();library->nextUp(files);});
        m.addSeparator();
        library->addMenu(*m.addMenu("Add to"),files,true);
        }
        bool folder=false;
        int count=0;
        for(auto b:media) if(files.contains(b->path())) {folder|=!b->root.isEmpty();++count;}
        auto remove=[this,files]{removeHome(files);};
        if(!folder||!tile) m.addAction(folder?"Remove from Home":"Remove",remove);
        auto target=tile&&!tile->selected?tile:selectedCard();
        auto rename=m.addAction("Rename\tF2");
        rename->setEnabled(target&&(target->paths.size()==1||!showKey(target).isEmpty()));
        if(target) connect(rename,&QAction::triggered,target,[this,target]{renameCard(target);});
        if(tile) {
            auto file=tile->path();
            auto size=QFileInfo(file).size();
            auto point=tile->mapToGlobal(QPoint(0,tile->height()/2));
            bool single=tile->paths.size()==1 && files.size()==1;
            m.addAction("Change picture",[this,file,point]{changePicture(file,point);})->setEnabled(single);
            if(single && QFileInfo::exists(history.pictureFile(file,size,true)))
                m.addAction("Use automatic picture",[this,file,size]{resetPicture(file,size);});
        }
        m.addAction("Properties",[this,file=tile?tile->path():files.first()]{library->properties(file);})->setEnabled(count==1);
        if(folder&&tile) {m.addSeparator();m.addAction("Remove from Home",remove);}
        if(tile) m.addAction(tile->selected?"Deselect":"Select",tile,tile->select);
        m.exec(pos);
    }
    void wireTile(MediaTile *b) {
        b->select=[this,b]{
            for(auto &file:b->paths) {
                if(b->selected) selectedPaths.remove(file);
                else selectedPaths.insert(file);
            }
            layoutPage();
        };
        b->menu=[this,b](QPoint pos){tileMenu(b,pos);};
    }
    void makeSelectionBar() {
        selectionBar=new SelectionStrip(page);
        auto row=new QHBoxLayout(selectionBar);
        row->setContentsMargins(12,6,12,6);row->setSpacing(8);row->addStretch();
        selectionBar->clear=[this]{resetSelection();};
        selectionBar->toggle=[this](bool checked){
            selectedPaths.clear();
            if(checked) for(auto b:media) for(auto &path:b->paths) selectedPaths.insert(path);
            layoutPage();
        };
        auto add=[&](QString text,Action fn){
            QString icon=text=="Play"?"play_o":text=="Play next"?"playnext":text=="Add to"?"add":"more";
            auto b=new SelectionButton(text,icon,selectionBar);
            b->setAccessibleName(text.isEmpty()?"More":text);
            connect(b,&QPushButton::clicked,this,fn);row->addWidget(b);
        };
        add("Play",[this]{
            auto files=selectedFiles();
            for(auto b:media) if(b->paths==files) return playTile(b);
            resetSelection();library->open(files,true);
        });
        add("Play next",[this]{auto files=selectedFiles();resetSelection();library->nextUp(files);});
        add("Add to",[this]{DarkMenu m(this);library->addMenu(m,selectedFiles(),true);m.exec(QCursor::pos());});
        add("",[this]{auto b=static_cast<QWidget*>(sender());tileMenu(nullptr,b->mapToGlobal(QPoint(b->width(),b->height()-2)));});
    }
    QString lastRefresh;
    int lastCount=-1;
    QList<FolderTree> trees;
    QList<FolderSection> sections;
    QSet<QString> opened;
    QFileSystemWatcher watcher;
    QTimer rescan;
    bool activated=false;
    QHash<QString,QWidget*> widgets;
    QPointer<QParallelAnimationGroup> motion;
    QPoint anchor;
    bool animateBoard=false;
    QStringList roots() const {return settings.value("folders").toStringList();}
    void scanFolders() {
        trees.clear();
        QStringList dirs;
        for(auto &dir:roots()) {
            trees.append(FolderTree(dir));
            dirs+=trees.last().directories;
        }
        dirs.removeDuplicates();
        auto old=watcher.directories();
        for(auto &path:old) if(!dirs.contains(path)) watcher.removePath(path);
        for(auto &path:dirs) if(!old.contains(path)) watcher.addPath(path);
    }
    void reloadFolders() {
        scanFolders();loadCards();layoutPage();
    }
public:
    void saveFolder(QString dir) {
        dir=QDir::cleanPath(QFileInfo(dir).absoluteFilePath());
        if(FolderTree(dir).files.isEmpty()) {
            QMessageBox::information(this,"Simple Player","No videos found in that folder");return;
        }
        auto list=roots();
        list.removeIf([&](QString path){return !path.compare(dir,Qt::CaseInsensitive);});
        auto hidden=settings.value("hidden").toMap();hidden.remove(dir);settings.setValue("hidden",hidden);
        list.prepend(dir);settings.setValue("folders",list.mid(0,30));
        settings.setValue("lastDir",dir);
        if(movie&&!preview) playbackPreview();
        search->clear();reloadFolders();navigate(0);scroll->verticalScrollBar()->setValue(0);
        revealHome();
    }
    bool inFolder(const QString &file) const {
        for(auto &tree:trees) if(tree.files.contains(file.toCaseFolded())) return true;
        return false;
    }
    void rememberMember(QString path) {
        for(auto &sec:sections) for(auto &item:sec.items)
            if(!item.loose&&item.members.size()>1&&item.members.contains(path,Qt::CaseInsensitive)) {
                auto last=settings.value("lastMember").toMap();
                if(last.value(item.id)!=path) {last[item.id]=path;settings.setValue("lastMember",last);}
                return;
            }
    }
private:
    void toggleStack(QString id,QPoint start) {
        // Retiring the focused button makes QScrollArea jump to the next button.
        if(auto focus=QApplication::focusWidget();focus && grid->isAncestorOf(focus))
            focus->clearFocus();
        if(!opened.remove(id)) opened.insert(id);
        animateBoard=true;anchor=start;layoutPage();animateBoard=false;
    }
    void finishMotion() {
        if(!motion) return;
        if(motion->state()==QAbstractAnimation::Running) motion->setCurrentTime(motion->duration());
        motion->deleteLater();motion=nullptr;
    }
    void slideCard(QWidget *widget,QPoint from,QPoint to,int fade=0) {
        // Offscreen episodes would otherwise all pass through the visible stack,
        // forcing thumbnail decoding for the entire folder during the transition.
        const int top=scroll->verticalScrollBar()->value()-grid->y();
        const int bottom=top+scroll->viewport()->height();
        int first=fade>0?to.y():from.y(),last=fade<0?from.y():to.y();
        if(qMin(first,last)>=bottom || qMax(first,last)+widget->height()<=top) {
            if(fade<0) {widget->hide();widget->deleteLater();}
            else widget->move(to);
            return;
        }
        auto tween=new QVariantAnimation;
        tween->setStartValue(0.);tween->setEndValue(1.);
        tween->setEasingCurve(QEasingCurve::OutCubic);tween->setDuration(360);
        QGraphicsOpacityEffect *effect=nullptr;
        auto tile=fade?dynamic_cast<MediaTile*>(widget):nullptr;
        if(tile) {
            if(tile->entrance) tile->entrance->stop();
            tile->appearance=fade>0?0:1;
        }
        else if(fade) {
            effect=new QGraphicsOpacityEffect(widget);
            widget->setGraphicsEffect(effect);
            effect->setOpacity(fade>0?0:1);
        }
        if(fade) {
            connect(tween,&QVariantAnimation::finished,widget,[widget,fade]{
                widget->setGraphicsEffect(nullptr);
                if(fade<0) {widget->hide();widget->deleteLater();}
            });
        }
        widget->move(from);
        connect(tween,&QVariantAnimation::valueChanged,widget,[=](QVariant value){
            double t=value.toDouble();
            widget->move(from+(to-from)*t);
            if(tile) {tile->appearance=fade<0?1-t:t;tile->update();}
            else if(effect) effect->setOpacity(fade<0?1-t:t);
        });
        motion->addAnimation(tween);
    }
    void clearBoard() {
        finishMotion();
        for(auto *widget:widgets) {widget->hide();widget->deleteLater();}
        widgets.clear();
    }
    int layoutFolders(QString query,int cols) {
        finishMotion();
        if(animateBoard) motion=new QParallelAnimationGroup(this);
        constexpr int head=28,headGap=12,sectionGap=28,caption=32,gap=9;
        int y=0,col=0;
        auto previous=widgets;
        widgets.clear();
        auto place=[&](QString key,QPoint pos,auto create) {
            auto widget=previous.take(key);
            bool fresh=!widget;
            if(fresh) widget=create();
            widgets[key]=widget;
            widget->show();
            if(animateBoard&&(fresh||widget->pos()!=pos)) {
                if(fresh&&key.startsWith("stack")) anchor=pos;
                slideCard(widget,fresh?anchor:widget->pos(),pos,fresh?1:0);
            } else widget->move(pos);
        };
        auto finishRow=[&]{if(col){y+=RowPitch;col=0;}};
        for(auto &sec:sections) {
            const auto root=sec.root;
            bool started=false;
            for(auto &item:sec.items) {
                if(!item.title.contains(query,Qt::CaseInsensitive)&&
                    std::none_of(item.members.cbegin(),item.members.cend(),[&](auto &file){
                        return QFileInfo(file).fileName().contains(query,Qt::CaseInsensitive)||
                               displayName(file).contains(query,Qt::CaseInsensitive);
                    })) continue;
                if(!started) {
                    started=true;
                    place("head"+root,{0,y},[&]{
                        auto b=new BoardHeading(grid,sec.title,false);
                        connect(b,&QPushButton::clicked,this,[this,root]{
                            DarkMenu menu(this);
                            menu.addAction("Remove folder from Home",[this,root]{
                                removeHome({},root);
                            });
                            menu.exec(QCursor::pos());
                        });
                        return b;
                    });
                    static_cast<BoardHeading*>(widgets["head"+root])->fit(cols*CardPitch);
                    y+=head+headGap;
                }
                auto id=root+"|"+item.id;
                bool stack=item.members.size()>1,expanded=stack&&opened.contains(id);
                if(expanded) {
                    finishRow();
                    place("caption"+id,{0,y},[&]{
                        auto b=new BoardHeading(grid,item.title,true);
                        connect(b,&QPushButton::clicked,this,[this,id,b]{toggleStack(id,b->pos());});
                        return b;
                    });
                    static_cast<BoardHeading*>(widgets["caption"+id])->fit(cols*CardPitch);
                    y+=caption+gap;
                }
                for(auto file:expanded?item.members:QStringList{item.front}) {
                    bool closed=stack&&!expanded;
                    QString key=closed?"stack"+id:"card"+root+"|"+file;
                    place(key,{col*CardPitch,y},[&]{
                        auto b=new MediaTile(grid,history,file,closed?item.title:displayName(file),
                                             closed?item.members:QStringList{});
                        auto queue=item.loose?sec.queue:item.members;
                        wireTile(b);b->queue=queue;b->root=root;
                        b->hide=!item.loose&&(closed||item.members.size()==1)?QStringList{item.id}:b->paths;
                        connect(b,&QPushButton::clicked,this,[this,b,id,closed]{
                            if(closed) toggleStack(id,b->pos());
                            else playTile(b);
                        });
                        return b;
                    });
                    media<<static_cast<MediaTile*>(widgets[key]);
                    if(++col==cols) finishRow();
                }
                if(expanded) finishRow();
            }
            if(started) {finishRow();y+=sectionGap-gap;}
        }
        for(auto *old:previous) {
            if(animateBoard) {
                old->setAttribute(Qt::WA_TransparentForMouseEvents);
                slideCard(old,old->pos(),anchor,-1);
            } else {old->hide();old->deleteLater();}
        }
        return y;
    }
    void revealHome() {
        // FolderBoard limits the stagger to 24 tiles. Recent media starts independently.
        int folder=0,recent=0;
        for(auto tile:media) {
            if(tile->root.isEmpty()) tile->appearIn(recent++);
            else if(folder<24) tile->appearIn(folder++);
        }
    }
    bool cardsPending=false;
    void loadCards() {
        cardsPending=false;
        clearBoard();
        sections.clear();
        QSet<QString> shown;
        QSet<QString> live;
        for(auto &tree:trees) if(!tree.covered(trees)) {
            FolderSection sec(tree,history,settings.value("lastMember").toMap(),settings.value("hidden").toMap().value(tree.root).toStringList(),sortKey=="date",sortDirection=="desc");
            if(sec.items.isEmpty()) continue;
            for(auto &item:sec.items) for(auto &path:item.members) shown.insert(path.toCaseFolded());
            for(auto &item:sec.items) if(item.members.size()>1) live.insert(sec.root+"|"+item.id);
            sections<<sec;
        }
        opened.intersect(live);
        QJsonArray rows;
        for(QJsonValue row:history.recent())
            if(!shown.contains(QDir::fromNativeSeparators(row["path"].toString()).toCaseFolded())) rows.append(row);
        QFile file(QDir(profile).filePath("cards.json"));
        bool fixture=!profile.isEmpty() && file.open(QIODevice::ReadOnly);
        if(fixture) rows=QJsonDocument::fromJson(file.readAll()).array();
        if(prefs && !prefs->recent) rows={};
        for(auto &c:cards) {c.tile->hide();c.tile->deleteLater();}
        cards.clear();
        for(auto entry:rows) {
            auto data=entry.toObject();
            QString path=data["path"].toString();
            QString title=fixture ? data["title"].toString() : displayName(path);
            if(!fixture) {
                auto tile=new MediaTile(grid,history,path,title);
                wireTile(tile);
                connect(tile,&QPushButton::clicked,this,[this,tile]{playTile(tile);});
                cards.append({title+"\n"+QFileInfo(path).fileName(),tile});
                continue;
            }
            QPixmap picture(QDir(profile).filePath(data["image"].toString()));
            picture=picture.scaled(ThumbW,ThumbH,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
            auto tile=new QPushButton(grid);tile->setObjectName("tile");
            auto image=new QLabel(tile);image->setGeometry(5,5,ThumbW,ThumbH);
            image->setPixmap(picture);
            auto name=label(tile,"",14,true);
            for(auto child:{image,name}) child->setAttribute(Qt::WA_TransparentForMouseEvents);
            name->setGeometry(5,ThumbH+13,ThumbW,19);
            name->setText(name->fontMetrics().elidedText(title,Qt::ElideRight,ThumbW));
            tile->setToolTip(title); cards.append({title,tile});
        }
    }
    void layoutPage() {
        library->showPage(active);
        heading->setVisible(active!=3 && !library->inDetail());
        if(prefs) {
            prefs->setGeometry(page->rect());
            prefs->setVisible(active==3);
            body->setText(prefs->recent ? "Use this app to play your video files." :
                "Recent media is turned off. You can turn it on in Settings.");
        }
        const int w=page->width(), h=page->height();
        const QString query=search->text().trimmed();
        bool off=prefs&&!prefs->recent&&query.isEmpty();
        bool home=active==0, empty=home&&!off&&sections.isEmpty()&&cards.isEmpty()&&query.isEmpty();
        heading->setGeometry(Side,active?14:HomeHeadingTop,w-2*Side,heading->sizeHint().height());
        int top=14+heading->height()+20;
        bool hasCards=home&&!empty;
        int count=0, cols=qMax(1,(w-2*Side-12)/CardPitch);
        media.clear();
        bool selecting=home&&!selectedPaths.isEmpty();
        selectionBar->setVisible(selecting);
        selectionBar->setGeometry(Side,top,w-2*Side,56);
        selectionBar->raise();
        if(selecting) top+=64;
        int boardHeight=home?layoutFolders(query,cols):0;
        const int recentY=boardHeight+(selecting&&!boardHeight?0:section->sizeHint().height())+18;
        auto place=[&](QWidget *widget,QRect target){
            auto from=widget->pos();
            widget->setGeometry(target);
            if(animateBoard&&from!=target.topLeft()) slideCard(widget,from,target.topLeft());
        };
        for(auto &c:cards) {
            bool visible=hasCards&&c.title.contains(query,Qt::CaseInsensitive);
            c.tile->setVisible(visible);
            if(visible) if(auto b=dynamic_cast<MediaTile*>(c.tile)) media<<b;
            if(visible){place(c.tile,{(count%cols)*CardPitch,recentY+(count/cols)*RowPitch,CardPitch,RowPitch-9});++count;}
        }
        syncSelection();
        section->setText(count||off?"Recent media":"No matches");
        hint->setText(off?"Recent media is turned off. You can turn it on in Settings.":"Try a different search.");
        section->setVisible(hasCards&&(count||off||!boardHeight)&&(!selecting||boardHeight));
        place(section,{5,boardHeight,w-Side,section->sizeHint().height()});
        hint->setVisible(hasCards&&!count&&(off||!boardHeight));hint->setGeometry(5,boardHeight+34,w-Side,24);
        scroll->setGeometry(page->rect());
        int contentHeight=qMax(64,(count||off?recentY:boardHeight)+(count+cols-1)/cols*RowPitch-(count?9:0)+40);
        auto setHeight=[this,w,top](int height){
            grid->setGeometry(Side-5,top,w-2*Side+10,height);
            scroll->widget()->resize(w-12,top+height);
        };
        if(animateBoard) {
            // FolderBoard animates the scroll extent alongside the moving cards.
            auto height=new QVariantAnimation;
            height->setStartValue(grid->height());height->setEndValue(contentHeight);
            height->setDuration(360);height->setEasingCurve(QEasingCurve::OutCubic);
            connect(height,&QVariantAnimation::valueChanged,this,[setHeight](QVariant v){setHeight(v.toInt());});
            motion->addAnimation(height);
            motion->start();
        } else setHeight(contentHeight);
        scroll->setVisible(hasCards);
        if(hasCards) autoPicture.start();
        for(auto l:{message,body,illustration})l->setVisible(empty);
        int cy=(h+qMax(84,top)-20)/2;
        int tw=qMax(message->sizeHint().width(),body->sizeHint().width());
        int x=(w-Picture-PictureGap-tw)/2;
        illustration->setGeometry(x,cy-Picture/2,Picture,Picture);
        x+=Picture+PictureGap;
        int y=cy-(message->sizeHint().height()+body->sizeHint().height()+48)/2;
        message->setGeometry(x,y,tw,message->sizeHint().height());
        body->setGeometry(x,message->geometry().bottom()+5,tw,body->sizeHint().height());
        int bx=empty?x:w-Side-150, by=empty?body->geometry().bottom()+13:HomeHeadingTop+(heading->height()-32)/2;
        open->setGeometry(bx,by,116,32);arrow->setGeometry(bx+116,by,34,32);
        open->setVisible(home);arrow->setVisible(home);sort->setVisible(hasCards);
        sort->setGeometry(bx-190,by,182,32);
        sort->setFace("sort-"+sortKey+"-"+sortDirection);
        QString key=empty?"accent":"split";
        open->setFace(key,QRect(0,0,116,32));
        arrow->setFace(key,QRect(116,0,34,32));
        positionHeader();
    }
    void positionHeader() {
        if(active!=0) return;
        int dy=scroll->isVisibleTo(page)?scroll->verticalScrollBar()->value():0;
        heading->move(Side,(active?14:HomeHeadingTop)-dy);
        if(!sort->isHidden()) {
            int x=page->width()-Side-150-(scroll->verticalScrollBar()->maximum()>0?10:0);
            int y=HomeHeadingTop+(heading->height()-32)/2-dy;
            open->move(x,y);arrow->move(x+116,y);sort->move(x-190,y);
        }
        selectionBar->setGeometry(Side,qMax(58,14+heading->height()+20-dy),page->width()-2*Side-(scroll->verticalScrollBar()->maximum()>0?10:0),56);
    }
    void resizeEvent(QResizeEvent*) override {
        layoutMovie();
        for(auto b:caption->findChildren<QPushButton*>()) {
            if(b->property("caption").isValid()) b->move(width()-46*b->property("caption").toInt(),0);
        }
        layoutPage();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        QLinearGradient g(0,Caption,0,height());g.setColorAt(0,QColor("#29262c"));g.setColorAt(1,QColor("#2e2524"));
        p.fillRect(0,Caption,width(),height()-Caption,g);
    }
    void updateFrameEdges() {
        const HWND handle=reinterpret_cast<HWND>(winId());
        constexpr DWORD cornerPreference=33, borderColor=34;
        const DWORD corners=isFullScreen()?1:2; // DONOTROUND / ROUND
        const DWORD border=isFullScreen()?0xfffffffeu:0xffffffffu; // NONE / DEFAULT
        DwmSetWindowAttribute(handle,cornerPreference,&corners,sizeof(corners));
        DwmSetWindowAttribute(handle,borderColor,&border,sizeof(border));
    }
    void showEvent(QShowEvent *event) override {
        QWidget::showEvent(event);
        // The custom frame supplies resize hit targets; Windows needs a sizing frame to drag them.
        const HWND handle=reinterpret_cast<HWND>(winId());
        // Windows 11 constants absent from the bundled MinGW headers.
        updateFrameEdges();
        const auto style=GetWindowLongPtr(handle,GWL_STYLE);
        if(!isFullScreen() && !(style & WS_THICKFRAME)) {
            SetWindowLongPtr(handle,GWL_STYLE,style | WS_THICKFRAME);
            SetWindowPos(handle,nullptr,0,0,0,0,SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE |
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    bool nativeEvent(const QByteArray &type,void *msg,qintptr *result) override {
        auto m=static_cast<MSG*>(msg);
        if(m->message==WM_NCCALCSIZE && m->wParam && !IsZoomed(m->hwnd)) {
            *result=0; // Keep the restored window's custom border and caption.
            return true;
        }
        if(m->message==WM_EXITSIZEMOVE) QTimer::singleShot(0,this,[this]{keepTitleVisible();});
        // Native moves and restores can change the z-order after the Qt resize.
        if(m->message==WM_WINDOWPOSCHANGED && (mini() || topmost) &&
           !(GetWindowLongPtr(m->hwnd,GWL_EXSTYLE)&WS_EX_TOPMOST)) {
            QTimer::singleShot(0,this,[this]{
                if((mini() || topmost) && isVisible() &&
                   !(GetWindowLongPtr(reinterpret_cast<HWND>(winId()),GWL_EXSTYLE)&WS_EX_TOPMOST))
                    applyTopmost();
            });
        }
        if(m->message==WM_NCHITTEST && !isFullScreen()) {
            RECT r; GetWindowRect(m->hwnd,&r);
            int x=GET_X_LPARAM(m->lParam)-r.left,y=GET_Y_LPARAM(m->lParam)-r.top;
            int edge=qRound(6*devicePixelRatioF());
            bool l=x<edge, t=y<edge, right=x>=r.right-r.left-edge,b=y>=r.bottom-r.top-edge;
            if(!isMaximized()&&(l||t||right||b)){
                *result=t?(l?HTTOPLEFT:right?HTTOPRIGHT:HTTOP):b?(l?HTBOTTOMLEFT:right?HTBOTTOMRIGHT:HTBOTTOM):l?HTLEFT:HTRIGHT;
                return true;
            }
            if(caption->isVisible() && y<(caption->y()+caption->height())*devicePixelRatioF()&&x>=48*devicePixelRatioF()&&x<(width()-138)*devicePixelRatioF()){
                *result=HTCAPTION;return true;
            }
        }
        return QWidget::nativeEvent(type,msg,result);
    }
    void keyPressEvent(QKeyEvent *e) override {
        if(!movie && active==0 && e->key()==Qt::Key_Space && !e->modifiers()) {
            if(!e->isAutoRepeat()) choose(false);
            return;
        }
        QWidget::keyPressEvent(e);
    }
    void maintainPictures() {
        constexpr int failureLimit=1000,pickedLimit=3000;
        settings.beginGroup("noPicture");
        auto failures=settings.childKeys();
        if(failures.size()>failureLimit) {
            std::sort(failures.begin(),failures.end(),[this](const QString &a,const QString &b){
                return settings.value(a).toLongLong()>settings.value(b).toLongLong();
            });
            for(auto name:failures.mid(failureLimit)) settings.remove(name);
        }
        settings.endGroup();
        QDir thumbs=QFileInfo(history.pictureFile("unused",0,false)).dir();
        if(!thumbs.exists() || !library->writable || sampling) return;
        QSet<QString> keep;
        auto protect=[&](const QString &path){
            keep.insert(QFileInfo(history.pictureFile(path,0,false)).fileName().left(64));
        };
        for(auto &tree:trees) {
            if(!QFileInfo(tree.root).isReadable()) return;
            for(auto &path:tree.files) protect(path);
        }
        for(auto &pl:library->lists) for(auto &path:pl.files) protect(path);
        for(auto &path:library->queue) protect(path);
        if(!library->current.isEmpty()) protect(library->current);
        for(QJsonValue row:history.recent()) protect(row["path"].toString());
        for(auto &undo:removals) for(QJsonValue row:undo.records.rows) protect(row["path"].toString());
        // Only generated cache files. Keep manual choices recoverable outside the active cache.
        QRegularExpression generated("^[a-f0-9]{64}-[0-9]+(-picked)?\\.png$");
        int picks=0;
        for(auto info:thumbs.entryInfoList({"*.png"},QDir::Files|QDir::NoSymLinks,QDir::Time)) {
            auto name=info.fileName();
            if(!generated.match(name).hasMatch()) continue;
            if(name.endsWith("-picked.png")) {
                if(++picks>pickedLimit && thumbs.mkpath("archived"))
                    thumbs.rename(name,"archived/"+name);
            } else if(!keep.contains(name.left(64))) thumbs.remove(name);
        }
    }
    void closeEvent(QCloseEvent *event) override {
        settings.setValue("window",mini()?beforeMini:isFullScreen()?beforeFullscreen:saveGeometry());
        QWidget::closeEvent(event);
    }
public:
    // Keep the normal placement (including maximized state) through mini and close.
    QByteArray beforeMini,beforeFullscreen;
    QRect beforeMiniRect;
    bool topmost=false;
    bool mini() const {return !beforeMini.isEmpty();}
    void applyTopmost() {
        SetWindowPos(reinterpret_cast<HWND>(winId()),mini() || topmost ? HWND_TOPMOST : HWND_NOTOPMOST,
                     0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    }
    void toggleMini() {
        finishMovieSlide();
        if(mini()) {
            auto placement=beforeMini;
            beforeMini.clear();
            setMinimumSize(820,520);
            restoreGeometry(placement);
            if(beforeMiniRect.isValid()&&geometry()!=beforeMiniRect&&screen()->availableGeometry().intersects(beforeMiniRect))
                setGeometry(beforeMiniRect);
        } else {
            beforeMini=saveGeometry();
            beforeMiniRect=isMaximized()?QRect():geometry();
            auto area=screen()->availableGeometry();
            showNormal();
            setMinimumSize(320,180);
            resize(384,216);
            move(area.right()-frameGeometry().width()-24,area.bottom()-frameGeometry().height()-24);
        }
        applyTopmost();
        layoutMovie();
        if(movie) movie->setFocus();
    }
    std::function<QPair<qint64,QImage>(QString)> currentFrame;
    History history;
    Library *library;
    SettingsPage *prefs=nullptr;
    void refreshHistory() {
        if(cardsPending) return;
        // Avoid rebuilding all folder widgets for periodic progress-only saves.
        auto first=history.recent().at(0)["path"].toString();
        if(history.recent().size()==lastCount&&!first.isEmpty()&&first==lastRefresh) {
            for(auto b:media) if(b->paths.contains(first)) b->refreshPicture();
            return;
        }
        lastCount=history.recent().size();lastRefresh=first;loadCards();layoutPage();
    }
    void finishMovieSlide() {
        if(!movieSlide) return;
        movieSlide->stop();
        movieSlide=nullptr;
        if(movie) movie->clearMask();
    }
    void keepTitleVisible() {
        if(!isMaximized()&&!isFullScreen()&&!mini()) {
            auto display=QGuiApplication::screenAt(frameGeometry().center());
            if(display&&y()<display->availableGeometry().top()) move(x(),display->availableGeometry().top());
        }
    }
    void layoutMovie() {
        finishMovieSlide();
        int reserved = movie && preview ? 117 : 0;
        page->setGeometry(Rail,Caption,width()-Rail,height()-Caption-reserved);
        // Expand over the page without moving the icon column or covering the player.
        int bottom=height()-reserved;
        rail->setGeometry(0,0,Rail,bottom);
        scrim->setGeometry(0,0,width(),bottom);
        slide->stop();
        panel->setGeometry(0,0,expanded?Panel:Rail,bottom);
        if(!expanded) {panel->hide();scrim->hide();}
        int centres[]={MenuY,SearchY,HomeY,HomeY+NavPitch,HomeY+2*NavPitch,bottom-22};
        for(bool wide:{false,true}) {
            auto &list=wide?panelNav:nav;
            for(int i=0;i<list.size();++i)
                list[i]->setGeometry(4,centres[i]-18,wide&&i>=2?Panel-8:Rail-8,36);
        }
        int h=movie&&!preview?Caption:HomeCaption;
        caption->resize(width(),h);
        mark->move(BrandLeft,(h-BrandSize)/2);
        back->move(4,(h-back->height())/2);
        if (!movie) return;
        if(mini() || isFullScreen()) caption->hide();
        int top = preview ? height()-reserved : 0;
        movie->setGeometry(0,top,width(),height()-top);
    }
    bool overCaption() const {return caption->isVisible() && caption->underMouse();}
    QWidget *playbackCaption() const {return caption;}
    void showPlaybackCaption(double amount) {
        caption->setVisible(!mini() && !isFullScreen() && amount>.01);
        caption->move(0,-int(std::nearbyint(BarDrift*(1-amount))));
        captionFade->setOpacity(amount);
    }
    void setPlaybackBusy(bool busy) {
        if(playbackBusy==busy) return;
        playbackBusy=busy;
        if(busy) cancelPicture=true;
        else autoPicture.start();
    }
    bool awake=false;
    void keepAwake(bool playing) {
        if(awake==playing) return;
        // The Windows request belongs to this GUI thread, including in mini and preview.
        if(SetThreadExecutionState(ES_CONTINUOUS | (playing ? ES_DISPLAY_REQUIRED|ES_SYSTEM_REQUIRED : 0)))
            awake=playing;
        else qWarning("Windows playback power request failed");
    }
    void present(QWidget *widget, bool small,QRect picture={}) {
        if(!widget) setPlaybackBusy(false);
        setWindowTitle(widget ? displayName(library->current)+" - Simple Player" : "Simple Player");
        bool animate = movie && movie == widget && preview != small;
        finishMovieSlide();
        movie=widget;
        preview=small;
        if(cardsPending && (!movie || preview)) {loadCards();layoutPage();revealHome();}
        layoutMovie();
        if (movie) { movie->show(); movie->raise(); movie->setFocus(); }
        const bool playing=movie && !preview;
        back->setAccessibleName(playing?"Home":"Back");
        back->update();
        captionFade->setEnabled(playing);
        showPlaybackCaption(1);
        caption->raise();
        caption->update();
        if (animate) {
            // Stage._move_mask reveals a full-size frame, keeping the bar fixed at the bottom.
            movie->setGeometry(rect());
            movieSlide=new QVariantAnimation(movie);
            movieSlide->setDuration(250);
            movieSlide->setEasingCurve(QEasingCurve::OutCubic);
            movieSlide->setStartValue(small?0.:1.);
            movieSlide->setEndValue(small?1.:0.);
            auto clip=[this,small,picture](QVariant value){
                int edge=int(std::nearbyint((height()-117)*value.toDouble()));
                QRegion area(0,edge,width(),height()-edge);
                if(small&&picture.isValid())
                    area=area.intersected(picture).united(QRect(0,height()-117,width(),117));
                movie->setMask(area);
            };
            connect(movieSlide,&QVariantAnimation::valueChanged,this,clip);
            connect(movieSlide,&QVariantAnimation::finished,this,[this]{
                movieSlide=nullptr;
                movie->clearMask();
                layoutMovie();
            });
            clip(movieSlide->startValue());
            movieSlide->start(QAbstractAnimation::DeleteWhenStopped);
        }
        layoutPage();
        back->setEnabled(movie || active);
    }
    std::function<void()> playbackBack, playbackPreview, stopRemoved;
    std::function<void(QString)> titleChanged;
    std::function<void(const QStringList&)> addSubtitles;
    ~Window() {keepAwake(false);cancelPicture=true;pictureWorker.clear();pictureWorker.waitForDone();maintainPictures();}
    Window(std::function<void(QString,bool)> onOpen, bool openingVideo=false):profile(qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE")),
        settings(QSettings::IniFormat,QSettings::UserScope,"SimplePlayerRust","Shell") {
        names.load(settings);
        pictureWorker.setMaxThreadCount(1);
        autoPicture.setSingleShot(true);autoPicture.setInterval(300);
        connect(&autoPicture,&QTimer::timeout,this,[this]{nextPicture();});
        setWindowFlags(Qt::Window|Qt::FramelessWindowHint|Qt::WindowMinMaxButtonsHint);
        setAttribute(Qt::WA_AlwaysShowToolTips);
        setWindowTitle("Simple Player");setWindowIcon(icon("mark"));setMinimumSize(820,520);
        setStyleSheet("QWidget{color:white} QPushButton{background:transparent;border:0;border-radius:6px;font-size:14px} QPushButton:hover,QPushButton:checked,#tile:hover{background:#2d2d2d}  QPushButton#Close:hover{background:#c42b1c} QPushButton:focus-visible{border:1px solid white} QLineEdit{background:#363636;border:1px solid #484848;border-bottom:2px solid #ff8a2a;border-radius:5px;padding:6px} QMenu{background:#2b2b2b;color:white;padding:4px} QMenu::item:selected{background:#454545}");
        rail=new QFrame(this);rail->setStyleSheet("QFrame{background:#221e22}");
        page=new QWidget(this);
        setAcceptDrops(true);
        library=new Library(page,history,std::move(onOpen));
        library->choose=[this](bool folder){choose(folder,true);};
        auto shortcut=[this](QKeySequence key,Action fn){
            connect(new QShortcut(key,this),&QShortcut::activated,this,fn);
        };
        shortcut(QKeySequence(Qt::Key_F2),[this]{
            if(!active&&page->isVisible()&&(!movie||preview))
                if(auto tile=selectedCard()) renameCard(tile);
        });
        shortcut(QKeySequence::Undo,[this]{undoHome();});
        shortcut(QKeySequence("Alt+Left"),[this]{goBack();});
        shortcut(QKeySequence("Ctrl+I"),[this]{library->properties(library->current,movie);});
        shortcut(QKeySequence("Ctrl+Q"),[this]{showQueue();});
        scrim=new QFrame(this);scrim->setStyleSheet("background:transparent");scrim->installEventFilter(this);scrim->hide();
        panel=new QFrame(this);panel->setObjectName("panel");panel->setStyleSheet("#panel{background:#202020;border:1px solid #303030;border-radius:8px}");panel->hide();
        slide=new QPropertyAnimation(panel,"size",this);connect(slide,&QPropertyAnimation::valueChanged,this,[this]{caption->update();});slide->setEasingCurve(QEasingCurve::OutCubic);
        connect(slide,&QPropertyAnimation::finished,this,[this]{if(!expanded){panel->hide();scrim->hide();}});
        addRail(rail,nav,false); addRail(panel,panelNav,true);
        search=new QLineEdit(panel);search->setPlaceholderText("Search");search->setGeometry(16,SearchY-17,288,33);
        search->setStyleSheet("QLineEdit{background:#2d2d2d;color:#fff;border:1px solid #484848;border-bottom:1px solid #999;border-radius:5px;padding:4px 10px;font-size:12px;selection-background-color:#ff8a2a}QLineEdit:focus{border-bottom:2px solid #ff8a2a}");
        search->addAction(glyphIcon("search"),QLineEdit::TrailingPosition);
        connect(search,&QLineEdit::textChanged,this,[this]{selectedPaths.clear();if(active){active=0;heading->setText(pages[0]);back->setEnabled(movie!=nullptr);for(int i=0;i<4;++i){nav[i+2]->setChecked(i==0);panelNav[i+2]->setChecked(i==0);}}layoutPage();});
        auto openShortcut=new QShortcut(QKeySequence::Open,this);
        connect(openShortcut,&QShortcut::activated,this,[this]{choose(false);});
        auto esc=new QShortcut(QKeySequence(Qt::Key_Escape),this);
        connect(esc,&QShortcut::activated,this,[this]{
            if(expanded) togglePanel(false);
            else if((!movie || preview) && !selectedPaths.isEmpty()) resetSelection();
            else if(!movie || preview || mini() || isFullScreen()) goBack();
        });
        class TitleBar : public QWidget {
            Window *host;
        public:
            explicit TitleBar(Window *w):QWidget(w),host(w) {}
            void paintEvent(QPaintEvent*) override {
                QPainter p(this);
                if(host->movie && !host->preview) {
                    QLinearGradient shade(0,0,0,height());
                    shade.setColorAt(0,QColor(0,0,0,110));
                    shade.setColorAt(1,QColor(0,0,0,0));
                    p.fillRect(rect(),shade);
                }
                else {
                    p.fillRect(0,0,width(),Caption,QColor("#27262e"));
                    p.fillRect(0,0,Rail,height(),QColor("#221e22"));
                    if(host->panel->isVisible()) p.fillRect(0,0,host->panel->width(),height(),QColor("#202020"));
                }
                p.setFont(shell::font(12));p.setPen(Qt::white);
                p.drawText(QRect(BrandLeft+BrandSize+BrandGap,0,150,height()),Qt::AlignVCenter,"Simple Player");
            }
        };
        caption=new TitleBar(this);
        mark=new QLabel(caption);
        QPixmap logo(QCoreApplication::applicationDirPath()+"/shell-icons/title-mark.png");
        logo.setDevicePixelRatio(2);
        mark->setPixmap(logo);mark->setFixedSize(BrandSize,BrandSize);
        captionFade=new QGraphicsOpacityEffect(caption);
        captionFade->setEnabled(false);
        caption->setGraphicsEffect(captionFade);
        back=new CaptionButton(caption,"Back");back->setGeometry(4,2,40,28);
        connect(back,&QPushButton::clicked,this,[this]{goBack();});
        int pos=3;
        for(auto name:{QString("Minimize"),QString("Maximize"),QString("Close")}) {
            auto b=new CaptionButton(caption,name,pos--);
            b->setFixedSize(46,Caption);
            connect(b,&QPushButton::clicked,this,[this,name]{if(name=="Close")close();else if(name=="Minimize")showMinimized();else if(isMaximized())showNormal();else showMaximized();});
            if(name=="Maximize")maximize=b;
        }
        heading=label(page,"Home",38,true);message=label(page,"Meet Simple Player",28,true);
        library->heading=heading;
        body=label(page,"Use this app to play your video files.",14);body->setStyleSheet("color:#aba8a9");
        illustration=new QLabel(page);
        QPixmap art(Picture*2,Picture*2);art.fill(Qt::transparent);
        QPainter p(&art);p.scale(2,2);p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient g(0,0,Picture,0);g.setStops({{0,0xff7f2c87},{.35,0xffb3318b},{.6,0xffd84e70},{.85,0xffe86a3b},{1,0xfff08228}});
        p.setBrush(g);p.setPen(QPen(QColor("#393538"),1.5));p.drawEllipse(QRectF(0,0,Picture,Picture));
        p.translate(Picture/2,Picture/2);p.setBrush(Qt::white);p.setPen(QPen(Qt::white,10,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawPolygon(QPolygonF{{-20,-34},{-20,34},{40,0}});p.end();art.setDevicePixelRatio(2);illustration->setPixmap(art);
        section=label(page,"Recent media",20,true);hint=label(page,"Try a different search.",14);
        open=button(page,"OpenFile","Open file(s)",[this]{choose(false);});open->setIcon(icon("folder"));
        arrow=button(page,"OpenMenu",QString(QChar(0x2304)),[this]{fileMenu(arrow,false,[this](bool folder){choose(folder);});});
        sort=button(page,"Sort","",[this]{
            DarkMenu menu(this);
            for(QString key:{"name","date"}) {
                QString title=key=="name"?"Name":"Date modified";
                if(key==sortKey) title+=QStringLiteral("\t")+QChar(sortDirection=="asc" ? 0x2191 : 0x2193);
                menu.addAction(title,[this,key]{
                    sortDirection=key==sortKey?(sortDirection=="asc"?"desc":"asc"):(key=="name"?"asc":"desc");
                    sortKey=key;
                    settings.setValue("sortKey",key);settings.setValue("sortDirection",sortDirection);
                    loadCards();
                    layoutPage();
                });
            }
            menu.exec(sort->mapToGlobal(QPoint(sort->width()-menu.sizeHint().width(),34)));
        });
        scroll=new QScrollArea(page);scroll->setFrameShape(QFrame::NoFrame);scroll->setStyleSheet("QScrollArea,QScrollArea>QWidget>QWidget{background:transparent}");
        scroll->setStyleSheet(scroll->styleSheet()+" QScrollBar:vertical{background:transparent;width:10px;margin:2px} QScrollBar::handle:vertical{background:#4a4448;border-radius:4px;min-height:30px} QScrollBar::handle:vertical:hover{background:#625b60} QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0} QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}");
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);auto canvas=new QWidget;scroll->setWidget(canvas);
        canvas->setAutoFillBackground(false);grid=new QWidget(canvas);
        connect(scroll->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{autoPicture.start();});
        scroll->lower();grid->setAutoFillBackground(false);scroll->viewport()->setAutoFillBackground(false);
        prefs=new SettingsPage(page,history,*library,[this]{loadCards();layoutPage();});
        prefs->rulesChanged=[this]{namesChanged();};
        prefs->cleared=[this]{removals.clear();};
        makeSelectionBar();
        connect(scroll->verticalScrollBar(),&QScrollBar::rangeChanged,this,[this]{positionHeader();});
        connect(scroll->verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{positionHeader();});
        section->setParent(grid);hint->setParent(grid);
        sortKey=settings.value("sortKey","name").toString();
        sortDirection=settings.value("sortDirection","asc").toString();
        rescan.setSingleShot(true);
        connect(&watcher,&QFileSystemWatcher::directoryChanged,this,[this]{rescan.start(200);});
        connect(&rescan,&QTimer::timeout,this,[this]{reloadFolders();});
        scanFolders();
        cardsPending=openingVideo;
        if(!cardsPending) loadCards();
        resize(1100,780);
        if(!profile.isEmpty()) resize(1010,628);
        if(settings.contains("window")) restoreGeometry(settings.value("window").toByteArray());
        // Recover placement saved by older builds closed during fullscreen playback.
        if(isFullScreen()) setWindowState(windowState() & ~Qt::WindowFullScreen);
        keepTitleVisible();
        navigate(0);
        setFocus(Qt::OtherFocusReason); // Route Space to Home until a control is selected.
        revealHome();
    }
    void changeEvent(QEvent *e) override {
        if(e->type()==QEvent::WindowStateChange && maximize) {
            updateFrameEdges();
            maximize->update();
        }
        if(e->type()==QEvent::ActivationChange&&isActiveWindow()) {
            // The initial scan just ran. Rebuilding now would interrupt the entrance.
            if(activated&&!trees.isEmpty()&&!QApplication::activePopupWidget()) {
                // The watcher handles changes on accessible drives. Reconnect missing roots.
                for(const auto &tree:trees)
                    if(watcher.directories().contains(tree.root)!=QDir(tree.root).exists()) {rescan.start(200);break;}
            }
            activated=true;
        }
        QWidget::changeEvent(e);
    }
    bool eventFilter(QObject *o,QEvent *e) override {
        if(o==scrim&&e->type()==QEvent::MouseButtonPress){togglePanel(false);return true;}
        return QWidget::eventFilter(o,e);
    }
};
}

