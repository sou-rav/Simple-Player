// Video members. All VLC calls here run on the Qt thread. Never retain a player
// or frame pointer across a dialog, event loop or media change.
    libvlc_media_player_t *player() const { return rs_player(session); }
    QDir data{qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE",
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))};
    QSettings tools{data.filePath("playback.ini"),QSettings::IniFormat};
    int subSize=tools.value("subtitleSize",16).toInt();
    float rate=1;
    double aspect=0, zoom=1; // zero zoom means centred Fill
    int audioMs=0, subMs=0, trackAttempts=0;
    QString audioPref, subPref;
    QStringList external;
    bool pauseOnOpen=false;
    QPointer<QDialog> equalizer;
    QPointer<QMenu> menu;
    QString notice;
    QTimer clearNotice;

    bool noticeAccent=false;
    QVariantAnimation noticeFade;
    void fadeNotice(double target) {
        noticeFade.stop();noticeFade.setStartValue(noticeFade.currentValue().toDouble());
        noticeFade.setEndValue(target);noticeFade.setDuration(150);noticeFade.start();
    }
    void flash(QString text,bool accent=false) {
        notice=text;noticeAccent=accent;fadeNotice(1);
        clearNotice.start(1100);
        update();
    }
    double ratio() const { return aspect>0 ? aspect : frame.aspect; }
    QRectF picture() const {
        const double fit=qMin(double(width()),height()*ratio());
        const double w=zoom ? fit*zoom : qMax(double(width()),height()*ratio());
        const double h=w/ratio();
        return {(width()-w)/2,(height()-h)/2,w,h};
    }
    static QImage nativeSnapshot(libvlc_media_player_t *source,int targetWidth) {
        QTemporaryDir dir;
        if(!dir.isValid() || !source) return {};
        const auto file=dir.filePath("picture.png");
        if(libvlc_video_take_snapshot(source,0,QDir::toNativeSeparators(file).toUtf8(),targetWidth,0))
            return {};
        return QImage(file);
    }
    QImage currentImage(int targetWidth=0) const {
        if(!hasPicture()) return {};
        if(frame.native) return nativeSnapshot(player(),targetWidth);
        QImage image(frame.pixels,frame.width,frame.height,frame.pitch,QImage::Format_RGB32);
        return targetWidth?image.scaledToWidth(targetWidth,Qt::SmoothTransformation):image;
    }
    void screenshot() {
        if(preview || !hasPicture() || !player()) return;
        QDir folder(host?host->prefs->shots:data.filePath("Pictures/Simple Player"));
        if(!folder.mkpath(".")) return flash("Can't save screenshot");
        auto stamp=clockText(frame.time).replace(':','-');
        const auto base=folder.filePath(QFileInfo(path).completeBaseName().left(60)+" "+stamp);
        QFile out(base+".png");
        for(int n=2;out.exists();++n) out.setFileName(base+QString(" (%1).png").arg(n));
        if(!out.open(QIODevice::WriteOnly|QIODevice::NewOnly)) return flash("Can't save screenshot");
        QImage img=currentImage();
        if(aspect<=0 && qAbs(frame.width/ratio()-frame.height)<32 && qRound(frame.width/ratio())!=int(frame.height))
            img=img.scaled(frame.width,qMax(1,qRound(frame.width/ratio())),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        else if(qAbs(ratio()-double(frame.width)/frame.height)>=.002)
            img=img.scaled(qMax(1,qRound(frame.height*ratio())),frame.height,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
        bool ok=img.save(&out,"PNG") && out.flush();
        out.close();
        if(!ok) ok=!libvlc_video_take_snapshot(player(),0,QDir::toNativeSeparators(out.fileName()).toUtf8(),0,0);
        flash(ok ? "Screenshot saved" : "Screenshot failed");
    }
    void speed(float value) {
        if(!player()) return;
        value=qBound(.25f,value,4.f);
        if(libvlc_media_player_set_rate(player(),value)) return flash("Speed unavailable");
        rate=value;
        flash(QString("Speed %1×").arg(rate));
    }
    QString delayText(bool sound,bool menuLabel=false) const {
        int ms=sound?audioMs:subMs;
        return QString(menuLabel?"%1 (%2%3 ms)":"%1 %2%3 ms").arg(sound?"Audio sync":"Subtitle delay")
            .arg(ms>=0?"+":"").arg(ms);
    }
    void delay(bool sound,int delta) {
        if(!player()) return;
        int &ms=sound?audioMs:subMs;
        int next=delta?ms+delta:0;
        int result=sound ? libvlc_audio_set_delay(player(),next*1000LL)
                         : libvlc_video_set_spu_delay(player(),next*1000LL);
        if(result) return flash("Delay unavailable");
        ms=next;
        flash(delayText(sound));
    }
    struct Track { int id; QString label,key; };
    static Track trackInfo(int id,QString name) {
        // player.py full_lang uses a fixed list. Display translations must never change the matching key.
        static const QHash<QString,QString> languages{
            {"af","Afrikaans"},{"sq","Albanian"},{"am","Amharic"},{"ar","Arabic"},{"hy","Armenian"},
            {"az","Azerbaijani"},{"eu","Basque"},{"be","Belarusian"},{"bn","Bengali"},{"bs","Bosnian"},
            {"bg","Bulgarian"},{"my","Burmese"},{"ca","Catalan"},{"zh","Chinese"},{"hr","Croatian"},
            {"cs","Czech"},{"da","Danish"},{"nl","Dutch"},{"en","English"},{"et","Estonian"},
            {"fil","Filipino"},{"fi","Finnish"},{"fr","French"},{"gl","Galician"},{"ka","Georgian"},
            {"de","German"},{"el","Greek"},{"gu","Gujarati"},{"he","Hebrew"},{"hi","Hindi"},
            {"hu","Hungarian"},{"is","Icelandic"},{"id","Indonesian"},{"ga","Irish"},{"it","Italian"},
            {"ja","Japanese"},{"kn","Kannada"},{"kk","Kazakh"},{"km","Khmer"},{"ko","Korean"},
            {"lo","Lao"},{"lv","Latvian"},{"lt","Lithuanian"},{"mk","Macedonian"},{"ms","Malay"},
            {"ml","Malayalam"},{"mt","Maltese"},{"mr","Marathi"},{"mn","Mongolian"},{"ne","Nepali"},
            {"no","Norwegian"},{"nb","Norwegian Bokmal"},{"nn","Norwegian Nynorsk"},{"fa","Persian"},{"pl","Polish"},
            {"pt","Portuguese"},{"pa","Punjabi"},{"ro","Romanian"},{"ru","Russian"},{"sr","Serbian"},
            {"si","Sinhala"},{"sk","Slovak"},{"sl","Slovenian"},{"es","Spanish"},{"sw","Swahili"},
            {"sv","Swedish"},{"ta","Tamil"},{"te","Telugu"},{"th","Thai"},{"tr","Turkish"},
            {"uk","Ukrainian"},{"ur","Urdu"},{"uz","Uzbek"},{"vi","Vietnamese"},{"cy","Welsh"},
            {"yue","Cantonese"},{"eng","English"},{"fre","French"},{"fra","French"},{"ger","German"},
            {"deu","German"},{"spa","Spanish"},{"ita","Italian"},{"por","Portuguese"},{"rus","Russian"},
            {"jpn","Japanese"},{"kor","Korean"},{"chi","Chinese"},{"zho","Chinese"},{"ara","Arabic"},
            {"hin","Hindi"},{"ben","Bengali"},{"tur","Turkish"},{"dut","Dutch"},{"nld","Dutch"},
            {"swe","Swedish"},{"dan","Danish"},{"nor","Norwegian"},{"fin","Finnish"},{"pol","Polish"},
            {"cze","Czech"},{"ces","Czech"},{"gre","Greek"},{"ell","Greek"},{"heb","Hebrew"},
            {"hun","Hungarian"},{"rum","Romanian"},{"ron","Romanian"},{"ukr","Ukrainian"},{"vie","Vietnamese"},
            {"tha","Thai"},{"ind","Indonesian"},{"may","Malay"},{"msa","Malay"},{"per","Persian"},
            {"fas","Persian"},{"tam","Tamil"},{"tel","Telugu"},{"urd","Urdu"},{"bul","Bulgarian"},
            {"hrv","Croatian"},{"srp","Serbian"},{"slk","Slovak"},{"slo","Slovak"},{"slv","Slovenian"},
            {"lit","Lithuanian"},{"lav","Latvian"},{"est","Estonian"},
        };
        static const QRegularExpression bracket(R"(\[([^\]]+)\])");
        static const QRegularExpression prefix(R"(^track\s*\d+\s*-?\s*)");
        static const QRegularExpression code(R"(^([a-zA-Z]{2,3})(?:[-_]([a-zA-Z]{2,4}))?$)");
        static const QRegularExpression language(R"(^(.*?)\s+-\s+\[(.+)\]$)");
        static const QRegularExpression numbered(R"(^(track|audio|subtitle)\s*\d+$)");
        name=name.trimmed();
        QString key=name.toLower();
        auto match=bracket.match(key);
        if(key=="disable"||key=="none"||key=="off") key="off";
        else {
            key=match.hasMatch()?match.captured(1).trimmed():key.remove(prefix).trimmed();
            if(key=="track") key.clear();
        }
        auto plain=code.match(name);
        auto translated=languages.value(plain.captured(1).toLower());
        if(!translated.isEmpty()) {
            if(!plain.captured(2).isEmpty()) translated+=" ("+plain.captured(2).toUpper()+")";
            return {id,translated,key};
        }
        auto parts=language.match(name);
        if(!parts.hasMatch()) {
            if(match.hasMatch()&&languages.contains(match.captured(1)))
                name.replace(match.capturedStart(1),match.capturedLength(1),languages.value(match.captured(1)));
            return {id,name,key};
        }
        auto label=parts.captured(1).trimmed(),lang=parts.captured(2).trimmed();
        lang=languages.value(lang.toLower(),lang);
        auto shortName=lang.section(QRegularExpression("[;,](?![^()]*\\))"),0,0).trimmed();
        if(!shortName.isEmpty()) lang=shortName;
        if(!label.isEmpty()&&!numbered.match(label.toLower()).hasMatch()&&!lang.contains(label,Qt::CaseInsensitive))
            lang+=" ("+label+")";
        return {id,lang,key};
    }
    QList<Track> tracks(bool sound) const {
        QList<Track> rows;
        if(!player()) return rows;
        auto list=sound ? libvlc_audio_get_track_description(player()) : libvlc_video_get_spu_description(player());
        for(auto t=list;t;t=t->p_next) {
            rows.append(trackInfo(t->i_id,QString::fromUtf8(t->psz_name)));
        }
        if(list) libvlc_track_description_list_release(list);
        return rows;
    }
    void restoreTracks() {
        bool retry=false;
        for(bool sound:{true,false}) {
            int &id=sound?audio:spu;
            auto pref=sound?audioPref:subPref;
            if((sound&&id==-1)||(id==-2&&pref.isEmpty())) continue;
            bool found=false;
            for(auto row:tracks(sound)) {
                if(id==-2 ? row.key!=pref : row.id!=id) continue;
                int current=sound?libvlc_audio_get_track(player()):libvlc_video_get_spu(player());
                found=current==row.id||!(sound?libvlc_audio_set_track(player(),row.id):libvlc_video_set_spu(player(),row.id));
                break;
            }
            retry|=!found;
        }
        tracksPending=retry && ++trackAttempts<3;
    }
    void attachSubtitle(const QString &file) {
        if(libvlc_media_player_add_slave(player(),libvlc_media_slave_type_subtitle,QUrl::fromLocalFile(file).toEncoded(),true))
            return flash("Subtitle load failed");
        if(!external.contains(file,Qt::CaseInsensitive)) external.append(file);
        spu=-2;
        subPref.clear();
        flash("Subtitles loaded");
    }
    void resizeSubs(int size) {
        if(size==subSize || !player()) return;
        if(host) host->prefs->setSubtitle(size);
    }
    void reloadEngine() {
        rs_tracks(session,&audio,&spu,false);
        pauseOnOpen=frame.state==Paused;
        resume=qMax<qint64>(0,frame.time);
        sought=retried=fallback=false;
        start(resume);
    }
    void applyEq() {
        if(!player()) return;
        libvlc_equalizer_t *eq=nullptr;
        if(tools.value("enabled",false).toBool()) {
            eq=libvlc_audio_equalizer_new();
            if(!eq) return flash("Equalizer unavailable");
            for(int i=0;i<=10;++i) {
                float value=tools.value("gain"+QString::number(i)).toInt()/10.f;
                if(i) libvlc_audio_equalizer_set_amp_at_index(eq,value,i-1);
                else libvlc_audio_equalizer_set_preamp(eq,value);
            }
        }
        if(libvlc_media_player_set_equalizer(player(),eq)) flash("Equalizer unavailable");
        if(eq) libvlc_audio_equalizer_release(eq);
    }
    void showEq() {
        if(equalizer) {equalizer->showNormal();equalizer->raise();equalizer->activateWindow();return;}
        auto d=new QDialog(this);
        equalizer=d;
        d->setWindowTitle("Equalizer");
        d->setMinimumWidth(600);
        d->setStyleSheet(R"(
            QDialog{background:#202020;color:white}
            QLabel{color:white;font-size:12px}
            QCheckBox{color:white;spacing:8px;font-size:13px}
            QPushButton{background:#333;color:white;border:1px solid #444;border-radius:8px;padding:7px 18px;font-size:13px}
            QPushButton:hover{background:#3f3f3f}
            QPushButton:pressed{background:#2a2a2a}
            QComboBox{background:#2b2b2b;color:white;border:1px solid #444;border-radius:8px;padding:6px 10px;min-width:150px}
            QComboBox QAbstractItemView{background:#2b2b2b;color:white;selection-background-color:#3d3d3d;border:1px solid #444;outline:0}
            QSlider::groove:vertical{background:#4a4a4a;width:4px;border-radius:2px}
            QSlider::handle:vertical{background:#ff8a2a;border:3px solid #5a5a5a;height:10px;width:10px;margin:0 -8px;border-radius:8px}
        )");
        auto layout=new QVBoxLayout(d);
        layout->setContentsMargins(22,18,22,18);
        layout->setSpacing(12);
        auto top=new QHBoxLayout;
        layout->addLayout(top);
        auto enabled=new QCheckBox("Enable equalizer");
        enabled->setChecked(tools.value("enabled",false).toBool());
        auto combo=new QComboBox;
        combo->addItem("Custom");
        for(unsigned i=0;i<libvlc_audio_equalizer_get_preset_count();++i)
            combo->addItem(QString::fromUtf8(libvlc_audio_equalizer_get_preset_name(i)));
        combo->setCurrentIndex(tools.value("preset",0).toInt());
        auto reset=new QPushButton("Reset");reset->setCursor(Qt::PointingHandCursor);
        top->addWidget(enabled); top->addStretch(); top->addWidget(combo); top->addWidget(reset);
        auto row=new QHBoxLayout;
        row->setSpacing(10);
        layout->addLayout(row);
        QList<QSlider*> gains;
        QList<QLabel*> values;
        for(int i=0;i<=10;++i) {
            auto col=new QVBoxLayout;
            row->addLayout(col);
            col->setSpacing(4);
            auto val=new QLabel;
            val->setFont(fontFor(11));
            val->setStyleSheet("color:#a0a0a0;font-size:11px");
            values<<val;
            auto slider=new QSlider(Qt::Vertical);
            gains<<slider;
            slider->setRange(-200,200);
            slider->setValue(tools.value("gain"+QString::number(i)).toInt());
            slider->setFixedHeight(170);
            float hz=i?libvlc_audio_equalizer_get_band_frequency(i-1):0;
            auto name=new QLabel(!i?"Preamp":hz>=1000?QString::number(hz/1000)+"k":QString::number(hz));
            name->setFont(fontFor(12));
            slider->setAccessibleName(name->text());
            val->setAlignment(Qt::AlignCenter);col->addWidget(val);
            col->addWidget(slider,1,Qt::AlignHCenter);
            name->setAlignment(Qt::AlignCenter);col->addWidget(name);
            if(!i) row->addSpacing(14);
        }
        auto refresh=[=](bool store) {
            for(int i=0;i<gains.size();++i) {
                int v=gains[i]->value();
                values[i]->setText((v>=0?"+":"")+QString::number(v/10.,'f',1));
                if(store) tools.setValue("gain"+QString::number(i),v);
            }
            if(store) {
                tools.setValue("enabled",enabled->isChecked());
                tools.setValue("preset",combo->currentIndex());
                applyEq();
            }
        };
        refresh(false);
        connect(enabled,&QCheckBox::toggled,d,[=]{refresh(true);});
        for(auto slider:gains) connect(slider,&QSlider::valueChanged,d,[=]{
            combo->setCurrentIndex(0);
            enabled->setChecked(true);
            refresh(true);
        });
        auto preset=[=](int index) {
            auto eq=index>0?libvlc_audio_equalizer_new_from_preset(index-1):nullptr;
            if(index>0 && !eq) return;
            for(int i=0;i<gains.size();++i) {
                QSignalBlocker block(gains[i]);
                gains[i]->setValue(eq?qRound(10*(i?libvlc_audio_equalizer_get_amp_at_index(eq,i-1):
                    libvlc_audio_equalizer_get_preamp(eq))):0);
            }
            if(eq) {libvlc_audio_equalizer_release(eq);enabled->setChecked(true);}
            combo->setCurrentIndex(index);
            refresh(true);
        };
        connect(combo,&QComboBox::activated,d,[=](int i){if(i) preset(i);else refresh(true);});
        connect(reset,&QPushButton::clicked,d,[=]{preset(0);});
        d->show();
    }

    static QIcon menuIcon(int glyph) {
        static const QHash<int,QString> icons{{0xe8b7,"folder"},{0xe90b,"queue"},{0xe946,"info"},
            {0xe9e9,"eq"},{0xec4a,"speed"},{0xe714,"video"},{0xe7f0,"cc"},{0xe722,"shot"},{0xe767,"volume"}};
        return shell::glyphIcon(icons.value(glyph));
    }
    static QMenu *sub(QMenu *parent,QString name,int glyph=0) {
        auto m=parent->addMenu(name);
        if(glyph) m->setIcon(menuIcon(glyph));
        m->setWindowFlags(m->windowFlags()|Qt::FramelessWindowHint|Qt::NoDropShadowWindowHint);
        m->setAttribute(Qt::WA_TranslucentBackground);
        return m;
    }
    static QAction *choice(QMenu *m,QString name,bool checked,std::function<void()> fn) {
        auto a=m->addAction(name,fn);
        a->setCheckable(true);
        a->setChecked(checked);
        return a;
    }
    void avMenu(QMenu *m) {
        for(bool sound:{false,true}) {
            auto list=new shell::TrackMenu(sound?"Audio track":"Subtitles",m,window());
            list->setIcon(shell::glyphIcon(sound?"volume":"cc"));m->addMenu(list);
            auto rows=tracks(sound);
            list->setEnabled(!sound || !rows.isEmpty());
            int current=sound?libvlc_audio_get_track(player()):libvlc_video_get_spu(player());
            auto pick=[this,sound](Track row) {
                if(!player()) return;
                int result=sound?libvlc_audio_set_track(player(),row.id):libvlc_video_set_spu(player(),row.id);
                if(result) return flash("Track unavailable");
                (sound?audio:spu)=row.id;
                if(!row.key.isEmpty() && !(sound && row.key=="off")) (sound?audioPref:subPref)=row.key;
            };
            for(auto row:rows) if(row.id>=0)
                list->append(row.label,current==row.id,false,[=]{pick(row);});
            if(!sound) list->append("Load subtitle file…",false,true,[this]{
                QPointer<Video> owner(this);
                auto file=QFileDialog::getOpenFileName(this,"Open subtitle file",{},
                    "Subtitles ("+shell::subtitlePatterns+");;All files (*.*)");
                if(owner && isVisible() && !file.isEmpty()) addSubtitles({file});
            });
            for(auto row:rows) if(row.id==-1) list->append(row.label,current==-1,true,[=]{pick(row);});
        }
        m->addSeparator();
        for(bool sound:{true,false}) {
            auto delayMenu=sub(m,delayText(sound,true));
            delayMenu->addAction(sound?"Audio earlier (50 ms)\tJ":"Subtitles earlier (50 ms)\tG",[=]{delay(sound,-50);});
            delayMenu->addAction(sound?"Audio later (50 ms)\tK":"Subtitles later (50 ms)\tH",[=]{delay(sound,50);});
            delayMenu->addAction("Reset",[=]{delay(sound,0);});
        }
        auto sizes=sub(m,"Subtitle size");
        for(auto [name,size]:QList<QPair<QString,int>>{{"Smaller",20},{"Small",18},{"Normal",16},{"Large",12},{"Larger",6}})
            choice(sizes,name,size==subSize,[=]{resizeSubs(size);});
    }
    void showMenu(bool captions,QPoint at={}) {
        if(!player() || !host) return;
        auto m=new shell::DarkMenu(this);
        menu=m;
        m->setAttribute(Qt::WA_DeleteOnClose);
        if(captions) avMenu(m);
        else {
            auto folder=menuIcon(0xe8b7),queue=menuIcon(0xe90b);
            m->addAction(folder,"Open file(s)\tCtrl+O",[this]{host->choose(false);});
            m->addAction(folder,"Open folder…",[this]{host->choose(true);});
            m->addAction(queue,"Show play queue\tCtrl+Q",[this]{host->showQueue();});
            m->addAction(queue,"Add to play queue…",[this]{host->choose(false,true);});
            m->addSeparator();
            m->addAction(menuIcon(0xe946),"Properties\tCtrl+I",[this]{host->library->properties(path,this);});
            m->addSeparator();
            m->addAction(menuIcon(0xe9e9),"Equalizer\tCtrl+Shift+E",[this]{showEq();});
            auto speeds=sub(m,"Speed",0xec4a);
            for(float r:{.5f,.75f,1.f,1.25f,1.5f,2.f})
                choice(speeds,r==1?"Normal":QString::number(r)+"×",r==rate,[=]{speed(r);});
            auto video=sub(m,"Video settings",0xe714);
            auto ratios=sub(video,"Aspect ratio");
            for(QString name:{"Default","16:9","4:3","21:9","16:10","1:1"}) {
                double value=name=="Default"?0:name.section(':',0,0).toDouble()/name.section(':',1).toDouble();
                choice(ratios,name,value==aspect,[=]{aspect=value;flash("Aspect ratio "+name);});
            }
            auto zooms=sub(video,"Zoom");
            for(auto [name,value]:QList<QPair<QString,double>>{{"Fit",1},{"Fill screen (crop)",0},{"125%",1.25},{"150%",1.5},{"200%",2}})
                choice(zooms,name,value==zoom,[=]{zoom=value;flash("Zoom: "+name);});
            avMenu(sub(m,"Audio and subtitles",0xe7f0));
            m->addSeparator();
            m->addAction(menuIcon(0xe722),"Take screenshot\tS",[this]{screenshot();})->setEnabled(!preview);
            auto pin=m->addAction(shell::glyphIcon("mini"),"Always on top",[this]{host->topmost=!host->topmost;host->applyTopmost();});
            pin->setCheckable(true);pin->setChecked(host->topmost);
            m->addAction(folder,"Show in folder",[this]{
#ifdef Q_OS_WIN
                QProcess::startDetached("explorer.exe",{"/select,",QDir::toNativeSeparators(path)});
#else
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
            });
            m->addSeparator();
            m->addAction(shell::glyphIcon("check"),"Set as default player…",host->prefs,&shell::SettingsPage::registerPlayer);
        }
        m->ensurePolished();
        m->installEventFilter(this);
        for(auto child:m->findChildren<QMenu*>()) child->installEventFilter(this);
        auto size=m->sizeHint();
        if(at.isNull()) at=mapToGlobal(QPoint(width()-(captions?4*Pitch:0)-size.width(),rowY()-28-size.height()));
        m->popup(at);
    }
