#pragma once
#include <QtCore>

// Import into missing destinations only. Leave the Python profile usable.
static bool importLegacyProfile(const QDir &target) {
    QFile source(target.filePath("../SimplePlayer/state.json"));
    if (!source.exists() || QFileInfo::exists(target.filePath("legacy-imported"))) return true;
    if (!target.mkpath(".")) return false;
    QLockFile lock(target.filePath("legacy-import.lock"));
    if (!lock.tryLock(5000)) return false;
    if (QFileInfo::exists(target.filePath("legacy-imported"))) return true;
    if (!source.open(QIODevice::ReadOnly)) return false;
    auto doc = QJsonDocument::fromJson(source.readAll());
    if (!doc.isObject()) return false;
    const auto old = doc.object();
    auto save = [&](QString name, QJsonObject value, bool replace=false) {
        if (!replace && QFileInfo::exists(target.filePath(name))) return true;
        QSaveFile file(target.filePath(name));
        auto bytes = QJsonDocument(value).toJson();
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    };
    QJsonObject watched;
    for (QJsonValue item : old["watched"].toArray()) {
        auto path = QDir::fromNativeSeparators(item["path"].toString()).toCaseFolded();
        watched.insert(path,item["size"]);
    }
    QJsonArray recent;
    for (QJsonValue item : old["recent"].toArray()) {
        auto row = item.toObject();
        row["updated"] = qint64(row["updated"].toDouble()*1000);
        recent.append(row);
    }
    QFile current(target.filePath("state.json"));
    if (current.exists()) {
        if (!current.open(QIODevice::ReadOnly)) return false;
        auto existing=QJsonDocument::fromJson(current.readAll());
        if (!existing.isObject() || !existing["recent"].isArray()) return false;
        current.close();
        auto rows=existing["recent"].toArray();
        auto marks=existing["watched"].toObject();
        QSet<QString> seen;
        auto key=[](QJsonValue row) {
            return QDir::fromNativeSeparators(row["path"].toString()).toCaseFolded();
        };
        for (QJsonValue row : rows) seen.insert(key(row));
        for (auto it=marks.begin();it!=marks.end();++it) watched.insert(it.key(),it.value());
        for (QJsonValue row : recent)
            if (!seen.contains(key(row)) && !marks.contains(key(row))) rows.append(row);
        recent=rows;
    }
    if (!save("state.json",{{"recent",recent},{"watched",watched}},true)) return false;
    QJsonArray lists;
    for (QJsonValue item : old["playlists"].toArray()) {
        auto row = item.toObject();
        row["files"] = row.take("items");
        row["modified"] = qint64(row["modified"].toDouble()*1000);
        lists.append(row);
    }
    if (!save("playlists.json",{{"lists",lists},{"repeat",old["repeat"]},{"shuffle",old["shuffle"]},
            {"autoplay",old["autoplay_next"].toBool(true)},{"byDate",old["playlist_sort"]=="date"}})) return false;
    QSettings ini(target.filePath("playback.ini"),QSettings::IniFormat);
    auto put = [](QSettings &settings, QString key, QVariant value) {
        if (!settings.contains(key) && value.isValid()) settings.setValue(key,value);
    };
    const QMap<QString,QString> prefs{{"volume","volume"},{"muted","muted"},{"sub_size","subtitleSize"},
        {"ff_s","forward"},{"rewind_s","rewind"},{"show_paused","paused"},{"hide_s","delay"},
        {"max_volume","boost"},{"show_recent","recent"},{"keep_history","history"},{"shot_dir","shots"}};
    for (auto it=prefs.begin(); it!=prefs.end(); ++it)
        if (old.contains(it.key()) && !old[it.key()].toVariant().toString().isEmpty())
            put(ini,it.value(),old[it.key()].toVariant());
    auto eq=old["eq"].toObject();
    if (!eq.isEmpty()) {
        put(ini,"enabled",eq["enabled"].toBool());
        put(ini,"preset",eq["preset"].toInt(-1)+1);
        put(ini,"gain0",qRound(10*eq["preamp"].toDouble()));
        auto bands=eq["bands"].toArray();
        for(int i=0;i<bands.size() && i<10;++i)
            put(ini,"gain"+QString::number(i+1),qRound(10*bands.at(i).toDouble()));
    }
    const QStringList outputs{"","mmdevice","directsound","waveout"}, folders{"episodes","all","never"};
    put(ini,"output",qMax(0,outputs.indexOf(old["aout"].toString())));
    put(ini,"folder",qMax(0,folders.indexOf(old["folder_queue"].toString())));
    QSettings shell(QSettings::IniFormat,QSettings::UserScope,"SimplePlayerRust","Shell");
    QStringList roots, order;
    QVariantMap hidden,names;
    for (QJsonValue item : old["folders"].toArray()) {
        auto path=QDir::fromNativeSeparators(item["path"].toString());
        roots << path;
        hidden[path]=item["hidden"].toVariant().toStringList();
    }
    for (QJsonValue item : old["names"].toArray()) {
        auto path=QDir::fromNativeSeparators(item["path"].toString()).toCaseFolded();
        order << path;
        names[path]=item.toVariant();
    }
    put(shell,"folders",roots);
    put(shell,"hidden",hidden);
    put(shell,"names",names);
    put(shell,"nameOrder",order);
    put(shell,"showNames",old["show_names"].toVariant());
    put(shell,"nameRules",old["name_rules"].toVariant());
    put(shell,"sortKey",old["home_sort"]["key"].toVariant());
    put(shell,"sortDirection",old["home_sort"]["dir"].toVariant());
    put(shell,"lastDir",old["last_dir"].toVariant());
    put(shell,"lastMember",old["lastplayed"].toVariant());
    if (!old["geometry"].toString().isEmpty())
        put(shell,"window",QByteArray::fromBase64(old["geometry"].toString().toLatin1()));
    ini.sync();
    shell.sync();
    return ini.status()==QSettings::NoError && shell.status()==QSettings::NoError && save("legacy-imported",{});
}
