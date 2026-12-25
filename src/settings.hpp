#pragma once
namespace shell {
// Logical measurements from player.py SettingsCard and SettingsPage.
class Switch final : public QPushButton {
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        bool on=isChecked();
        p.setPen(Qt::white);
        p.setFont(shell::font(14));
        const QRectF track(width()-40,6,40,20);
        p.drawText(QRectF(0,0,track.left()-12,32),Qt::AlignRight|Qt::AlignVCenter,on?"On":"Off");
        if(on) {
            p.setBrush(QColor(underMouse()?"#ff9a40":"#ff8a2a"));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(track,10,10);
        } else {
            p.setPen(QPen(QColor(255,255,255,160),1));
            p.setBrush(QColor(255,255,255,underMouse()?16:0));
            p.drawRoundedRect(track.adjusted(.5,.5,-.5,-.5),9.5,9.5);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(on?QColor("#1b1b1b"):QColor(255,255,255,215));
        int radius=underMouse() || isDown()?7:6;
        p.drawEllipse(QPointF(on?track.right()-10:track.left()+10,16),radius,radius);
        if(hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
            p.setBrush(Qt::NoBrush);p.setPen(QPen(Qt::white,1.5));
            p.drawRoundedRect(track.adjusted(-2.5,-2.5,2.5,2.5),12,12);
        }
    }
};

class SettingsPage final : public QScrollArea {
    QString profile=qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE");
    QDir root{profile.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::AppDataLocation):profile};
    QSettings ini{root.filePath("playback.ini"),QSettings::IniFormat};
    QVBoxLayout *list;
    QLabel *folder=nullptr;
    void updatePath() {
        auto path=folder->fontMetrics().elidedText(QDir::toNativeSeparators(shots),Qt::ElideMiddle,
            qMax(30,folder->width()-folder->fontMetrics().horizontalAdvance("Change")-18));
        folder->setText("<span>"+path.toHtmlEscaped()+"</span> &nbsp; <a style='color:#8aa8c4;text-decoration:none' href='change'>Change</a>");
        folder->setToolTip(shots);
    }
    QHash<QString,QPushButton*> choices;
    void toast(QString text) {
        auto l=new QLabel(text,this);
        l->setStyleSheet("background:#222;color:white;padding:10px;border-radius:6px");
        l->adjustSize();l->move((width()-l->width())/2,height()-60);l->show();
        QTimer::singleShot(1800,l,&QObject::deleteLater);
    }
    void store(QString key,QVariant value) {
        ini.setValue(key,value);ini.sync();
        if(ini.status()!=QSettings::NoError) toast("Could not save settings");
    }
    void group(QString text) {
        list->addSpacing(text=="Player"?44:30);
        auto label=new QLabel(text);
        label->setFixedHeight(20);label->setFont(shell::font(14,true));
        list->addWidget(label);list->addSpacing(4);
    }
    QHBoxLayout *row(QString title,QString desc,int glyph,QVBoxLayout *sub=nullptr) {
        auto card=new QFrame;
        card->setFixedHeight(sub?56:69);
        card->setObjectName("setting");
        card->setStyleSheet(sub?"#setting{background:rgba(255,255,255,10);border:1px solid rgba(0,0,0,30)}":
            "#setting{background:rgba(255,255,255,15);border:1px solid rgba(0,0,0,30);border-radius:4px}");
        auto line=new QHBoxLayout(card);
        line->setContentsMargins(15,0,sub?45:19,0);line->setSpacing(0);
        auto icon=new QLabel;
        static const QHash<int,QString> icons{{0xe7a7,"back10"},{0xe7a6,"fwd30"},{0xe714,"video"},{0xe767,"volume"},
            {0xe7f0,"cc"},{0xe9e9,"eq"},{0xe893,"playnext"},{0xe90b,"queue"},{0xe722,"shot"},{0xe73e,"check"},
            {0xe8ac,"rename"},{0xe8b2,"film"},{0xe768,"play_o"},{0xe74d,"trash"},{0xe946,"info"}};
        if(glyph) icon->setPixmap(artworkIcon(icons.value(glyph),1));
        icon->setFixedWidth(24);icon->setAlignment(Qt::AlignCenter);
        line->addWidget(icon);line->addSpacing(20);
        auto block=new QVBoxLayout;block->setSpacing(0);
        // The reference starts the description 19 px into a 36 px text block.
        auto name=new QLabel(title);name->setFont(shell::font(14));name->setFixedHeight(desc.isEmpty()?20:19);
        name->setTextFormat(Qt::PlainText);
        block->addStretch();block->addWidget(name);
        if(!desc.isEmpty()) {
            auto detail=new QLabel(desc);detail->setFont(shell::font(12));detail->setFixedHeight(16);
            detail->setStyleSheet("color:#a0a0a0");detail->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            block->addWidget(detail);
            block->addSpacing(1);
            if(glyph==0xe722) folder=detail;
            if(glyph==0xe8ac) ruleSummary=detail;
        }
        block->addStretch();line->addLayout(block,1);line->addSpacing(16);
        auto layout=sub?sub:list;
        if(!sub) layout->addSpacing(2);
        layout->addWidget(card);
        return line;
    }
    QPushButton *button(QHBoxLayout *line,QString name,QString text) {
        auto b=new QPushButton(text);b->setAccessibleName(name);b->setFixedHeight(32);
        b->setMinimumWidth(70);b->setFont(shell::font(14));
        b->setStyleSheet("QPushButton{background:rgba(255,255,255,15);border:1px solid rgba(255,255,255,15);border-radius:4px;padding:0 11px}"
            "QPushButton:hover{background:rgba(255,255,255,23)} QPushButton:focus{border-color:#999}");
        line->addWidget(b);return b;
    }
    QVBoxLayout *expand(QString name,QString desc,int glyph) {
        auto line=row(name,desc,glyph);
        auto card=line->parentWidget();
        class Expander : public QPushButton {
        public:
            using QPushButton::QPushButton;
            void keyPressEvent(QKeyEvent *e) override {
                if(e->key()==Qt::Key_Return||e->key()==Qt::Key_Enter) click();
                else QPushButton::keyPressEvent(e);
            }
            void paintEvent(QPaintEvent *event) override {
                QPushButton::paintEvent(event);
                QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
                p.translate(width()-25,height()/2.);
                if(isChecked()) p.scale(1,-1);
                p.setPen(QPen(Qt::white,1.2,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
                p.drawPolyline(QPolygonF{{-4.4,-2.4},{0,2},{4.4,-2.4}});
            }
        };
        line->addSpacing(27);
        auto hit=new Expander(card);hit->setAccessibleName(name);hit->setCheckable(true);
        hit->setStyleSheet("QPushButton{background:transparent} QPushButton:hover{background:rgba(255,255,255,7)} QPushButton:focus{border:1px solid #aaa}");
        card->installEventFilter(this);
        auto box=new QWidget;box->setMaximumHeight(0);
        auto inner=new QVBoxLayout(box);inner->setContentsMargins(0,1,0,0);inner->setSpacing(0);
        inner->setSizeConstraint(QLayout::SetNoConstraint);
        list->addWidget(box);
        auto anim=new QPropertyAnimation(box,"maximumHeight",box);
        anim->setDuration(170);anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(hit,&QPushButton::toggled,this,[=](bool on){
            anim->stop();anim->setStartValue(box->height());anim->setEndValue(on?inner->sizeHint().height():0);
            anim->start();
        });
        hit->installEventFilter(this);
        return inner;
    }
    bool eventFilter(QObject *obj,QEvent *e) override {
        if(obj==folder && e->type()==QEvent::Resize) updatePath();
        if(e->type()==QEvent::Resize && obj->objectName()=="setting") {
            auto w=static_cast<QWidget*>(obj);
            w->findChild<QPushButton*>()->setGeometry(w->rect());
        }
        if(auto b=qobject_cast<QPushButton*>(obj); b && e->type()==QEvent::KeyPress) {
            int k=static_cast<QKeyEvent*>(e)->key();
            if(k==Qt::Key_Return||k==Qt::Key_Enter){b->click();return true;}
        }
        return QScrollArea::eventFilter(obj,e);
    }
    void toggle(QString key,QString name,QString desc,int glyph,bool &value,QVBoxLayout *sub=nullptr) {
        auto b=new Switch;b->setCheckable(true);b->setAccessibleName(name);b->setCursor(Qt::PointingHandCursor);
        QFontMetrics fm(shell::font(14));
        b->setFixedSize(qMax(fm.horizontalAdvance("On"),fm.horizontalAdvance("Off"))+52,32);
        if(key!="autoplay") value=ini.value(key,true).toBool();
        b->setChecked(value);
        row(name,desc,glyph,sub)->addWidget(b);
        connect(b,&QPushButton::toggled,this,[this,key,&value](bool on){
            value=on;
            if(key!="autoplay") store(key,on);
            changed(key);
        });
    }
    void choice(QString key,QString name,QString desc,int glyph,int &value,QList<int> values,
                QStringList labels={},QVBoxLayout *sub=nullptr) {
        int saved=ini.value(key,value).toInt();
        if(values.contains(saved)) value=saved;
        if(labels.isEmpty()) for(int n:values) labels<<QString::number(n)+(key=="boost"?"%":" seconds");
        auto b=new SettingChoice;b->setAccessibleName(name);b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(32);row(name,desc,glyph,sub)->addWidget(b);
        choices[key]=b;
        int width=84;
        for(auto text:labels) width=qMax(width,QFontMetrics(shell::font(14)).horizontalAdvance(text)+48);
        b->setFixedWidth(width);
        b->setText(labels.at(values.indexOf(value)));
        connect(b,&QPushButton::clicked,this,[=,this,&value]{
            DarkMenu menu(b);QActionGroup group(&menu);
            menu.ensurePolished();
            for(int i=0;i<values.size();++i) {
                auto a=menu.addAction(labels[i]);group.addAction(a);a->setCheckable(true);a->setChecked(value==values[i]);
            }
            auto screen=b->screen()->availableGeometry();
            auto size=menu.sizeHint();
            auto pos=b->mapToGlobal(QPoint(b->width()-size.width(),b->height()+4));
            pos.setX(qBound(screen.left(),pos.x(),screen.right()-size.width()));
            if(pos.y()+size.height()>screen.bottom()) pos.ry()-=b->height()+8+size.height();
            if(auto a=menu.exec(pos)) {
                int i=menu.actions().indexOf(a);
                if(value!=values[i]) {
                    value=values[i];store(key,value);b->setText(labels[i]);changed(key);
                }
            }
        });
    }
    const QList<int> sizes{20,18,16,12,6};
    const QStringList labels{"Smaller","Small","Normal","Large","Larger"};
    std::function<void(QString)> changed;
public:
    void registerPlayer() {
        // Test profiles record the proposed entries in a file only.
        bool test=!profile.isEmpty();
        QSettings reg(test?root.filePath("registration.ini"):"HKEY_CURRENT_USER\\Software",
                      test?QSettings::IniFormat:QSettings::NativeFormat);
        QString id="SimplePlayer.Video", base="Classes/"+id+"/", cap="SimplePlayer/Capabilities/";
        auto exe=QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
        reg.setValue(base+".","Video file (Simple Player)");
        reg.setValue(base+"DefaultIcon/.","\""+exe+"\",0");
        reg.setValue(base+"shell/open/command/.","\""+exe+"\" \"%1\"");
        reg.setValue(cap+"ApplicationName","Simple Player");
        reg.setValue(cap+"ApplicationDescription","Plays the formats that VLC plays");
        for(auto pattern:patterns.split(' ')) {
            auto ext=pattern.mid(1);
            reg.setValue("Classes/"+ext+"/OpenWithProgids/"+id,"");
            reg.setValue(cap+"FileAssociations/"+ext,id);
        }
        reg.setValue("RegisteredApplications/SimplePlayer","Software\\SimplePlayer\\Capabilities");
        reg.sync();
        if(reg.status()!=QSettings::NoError) return toast("Could not register the player");
        if(test) return;
        if(!QDesktopServices::openUrl(QUrl("ms-settings:defaultapps?registeredAppUser=SimplePlayer")))
            QDesktopServices::openUrl(QUrl("ms-settings:defaultapps"));
        QMessageBox::information(this,"Simple Player","Choose Simple Player in Windows Default apps for the video types you want.");
    }
    int rewind=10,forward=30,delay=3,boost=200,size=16,output=0,volume=100;
    bool recent=true,history=true,paused=true,muted=false,hardwareAcceleration=true;
    QString shots;
    std::function<void(QString)> apply;
    std::function<void()> cleared;
    void setSubtitle(int n) {
        size=n;store("subtitleSize",n);
        choices["subtitleSize"]->setText(labels.at(sizes.indexOf(n)));
        changed("subtitleSize");
    }
    void saveVolume(int v,bool m) {
        if(volume!=v) ini.setValue("volume",volume=v);
        if(muted!=m) ini.setValue("muted",muted=m);
    }
    QLabel *ruleSummary=nullptr;
    QVBoxLayout *ruleRows=nullptr;
    std::function<void()> rulesChanged;
    void updateRules() {
        auto box=ruleRows->parentWidget();
        while(auto item=ruleRows->takeAt(0)) {
            item->widget()->hide();item->widget()->deleteLater();delete item;
        }
        int count=names.rules.size();
        ruleSummary->setText(count?QString("%1 piece%2 hidden on every video").arg(count).arg(count==1?"":"s"):
                             "Pieces of names that are hidden on every video");
        if(!count) row("Nothing is hidden yet","When you rename a video you can choose to hide a piece on other videos too",0,ruleRows);
        for(int i=0;i<count;++i) {
            auto rule=names.rules[i].toMap();
            auto text=rule.value("text").toString();
            auto line=row(text,"Hidden at the "+rule.value("side").toString()+" of names",0,ruleRows);
            connect(button(line,"Remove "+text,"Remove"),&QPushButton::clicked,this,[this,i]{
                names.rules.removeAt(i);rulesChanged();
            });
        }
        if(box->maximumHeight()>0) {
            box->findChild<QPropertyAnimation*>()->stop();
            box->setMaximumHeight(ruleRows->sizeHint().height());
        }
    }
    SettingsPage(QWidget *parent,History &records,Library &library,std::function<void()> refresh):QScrollArea(parent) {
        setWidgetResizable(true);setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setStyleSheet("QScrollArea{background:transparent;border:none}QScrollBar:vertical{background:transparent;width:10px;margin:2px}"
          "QScrollBar::handle:vertical{background:#4a4448;border-radius:4px;min-height:30px}"
          "QScrollBar::handle:vertical:hover{background:#625b60}QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0}"
          "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:transparent}");
        auto body=new QWidget;setWidget(body);body->setAutoFillBackground(false);viewport()->setAutoFillBackground(false);
        list=new QVBoxLayout(body);list->setContentsMargins(Side,14,Side,40);list->setSpacing(0);
        auto head=new QLabel("Settings");head->setFixedHeight(46);head->setFont(shell::font(38,true));list->addWidget(head);
        changed=[this,&library,refresh](QString key){
            if(key=="recent") refresh();
            if(key=="autoplay") library.setAutoplay(library.autoplay);
            if(key=="boost") saveVolume(qMin(volume,boost),muted);
            if(apply) apply(key);
        };
        group("Player");
        QList<int> steps{5,10,15,20,30};
        choice("rewind","Rewind","The amount of time skipped backward when you rewind",0xe7a7,rewind,steps);
        choice("forward","Fast forward","The amount of time skipped forward when you fast forward",0xe7a6,forward,steps);
        auto sub=expand("On-screen controls","Choose when the controls and the title bar show on the video page",0xe714);
        toggle("paused","Show controls when paused","",0,paused,sub);
        choice("delay","Hide controls after this amount of time","",0,delay,{2,3,5,10},{},sub);
        choice("boost","Volume boost","Allow the maximum volume to go above 100%",0xe767,boost,{100,200});
        volume=qBound(0,ini.value("volume",100).toInt(),boost);muted=ini.value("muted",false).toBool();
        QString restart="Changing it restarts the video and resumes where you were";
        choice("subtitleSize","Subtitle size",restart,0xe7f0,size,sizes,labels);
        choice("output","Audio output",restart,0xe9e9,output,{0,1,2,3},{"Automatic","Windows Audio (WASAPI)","DirectSound","WaveOut"});
        toggle("autoplay","Play next automatically","When a video ends, play the next one in the play queue",0xe893,library.autoplay);
        toggle("hardwareAcceleration","Hardware acceleration",restart,0xe714,hardwareAcceleration);
        group("General");
        choice("folder","Add other files in the folder to the queue","What happens when you open a single video",0xe90b,
               library.folderPolicy,{0,1,2},{"Episodes only","All videos in the folder","Never"});
        auto pictures=profile.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::PicturesLocation):root.filePath("Pictures");
        shots=ini.value("shots",pictures+"/Simple Player").toString();
        auto capture=row("Frame captures will save to"," ",0xe722);
        folder->installEventFilter(this);
        updatePath();
        connect(folder,&QLabel::linkActivated,this,[this]{
            auto dir=QFileDialog::getExistingDirectory(this,"Choose where screenshots are saved",shots);
            if(!dir.isEmpty()){shots=dir;store("shots",dir);updatePath();}
        });
        connect(button(capture,"Open folder","Open folder"),&QPushButton::clicked,this,[this]{
            if(!QDir().mkpath(shots)||!QDesktopServices::openUrl(QUrl::fromLocalFile(shots))) toast("Can't open that folder");
        });
        connect(button(row("Default player","Make Simple Player the app Windows opens videos with",0xe73e),"Default player","Set as default"),
                &QPushButton::clicked,this,&SettingsPage::registerPlayer);
        ruleRows=expand("Hidden name pieces","Pieces of names that are hidden on every video",0xe8ac);
        updateRules();
        group("Privacy");
        toggle("recent","Show recent media","See recently played media on the home page",0xe8b2,recent);
        toggle("history","Playback position history","Remember where you stopped, so a video can carry on from there",0xe768,history);
        auto clear=button(row("Continue watching","Remove every video from Continue watching. Video files stay.",0xe74d),"Continue watching","Clear");
        connect(clear,&QPushButton::clicked,this,[this,&records,refresh]{
            int n=records.recent().size();
            if(!n) return toast("Continue watching is already empty");
            auto prompt=QString("Remove %1 video%2 from Continue watching?\n\nThe videos themselves are not deleted. Their saved positions are forgotten.").arg(n).arg(n==1?"":"s");
            if(QMessageBox::question(this,"Simple Player",prompt,QMessageBox::Yes|QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
            if(!records.clear()) return toast("Could not clear Continue watching");
            if(cleared) cleared();
            refresh();toast("Continue watching cleared");
        });
        group("About");
        auto version=new QLabel("Version 2.0.8");version->setFont(shell::font(14));
        row("Simple Player","Plays the formats that VLC plays",0xe946)->addWidget(version);
        list->addStretch();
    }
};
}
