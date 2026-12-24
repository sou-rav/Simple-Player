#pragma once
#include <QtCore>

namespace shell {
// Store in last-played order. Only the Rust application owns this directory.
class History {
    QDir root{qEnvironmentVariable("SIMPLE_PLAYER_TEST_PROFILE",
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))};
    QJsonArray entries;
    QJsonObject finished;
    QStringList watchedOrder;
    static constexpr int WatchedLimit=3000;
    QString state() const { return root.filePath("state.json"); }
    static QString key(const QString &path) {
        return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).toCaseFolded();
    }
    int index(const QString &path) const {
        auto wanted=key(path);
        for(int i=0;i<entries.size();++i)
            if(key(entries.at(i)["path"].toString())==wanted) return i;
        return -1;
    }
    bool write() {
        watchedOrder.removeIf([this](const QString &path){return !finished.contains(path);});
        if(watchedOrder.size()!=finished.size()) {
            QSet<QString> known(watchedOrder.begin(),watchedOrder.end());
            for(auto k:finished.keys()) if(!known.contains(k)) watchedOrder.prepend(k);
        }
        while(watchedOrder.size()>WatchedLimit) finished.remove(watchedOrder.takeFirst());
        QSaveFile out(state());
        auto bytes=QJsonDocument(QJsonObject{{"recent",entries},{"watched",finished},
            {"watchedOrder",QJsonArray::fromStringList(watchedOrder)}}).toJson(QJsonDocument::Compact);
        if(!root.mkpath(".") || !out.open(QIODevice::WriteOnly)
            || out.write(bytes)!=bytes.size() || !out.commit()) {
            qWarning("Unable to save Rust playback history");
            return false;
        }
        return true;
    }
public:
    static constexpr double Finished=.95;
    History() {
        QFile file(state());
        if(!file.open(QIODevice::ReadOnly)) return;
        auto data=QJsonDocument::fromJson(file.readAll()).object();
        auto rows=data["recent"].toArray();
        finished=data["watched"].toObject();
        watchedOrder=data["watchedOrder"].toVariant().toStringList();
        watchedOrder.removeDuplicates();
        file.close();
        QSet<QString> seen;
        for(QJsonValue row:rows) {
            QString path=row["path"].toString();
            if(!QDir::isAbsolutePath(path) || path.contains(QChar::Null)) continue;
            QFileInfo info(path);
            auto pos=row["position"].toInteger(-1), length=row["duration"].toInteger();
            if(pos<0 || pos>=length*Finished || row["finished"].toBool()
                || !info.isFile() || info.size()!=row["size"].toInteger(-1)
                || seen.contains(key(path))) continue;
            seen.insert(key(path));
            entries.append(row);
        }
        if(entries.size()!=rows.size() || finished.size()>WatchedLimit) write();
    }
    struct Removal {
        QJsonArray rows;
        QJsonObject watched;
    };
    bool forget(const QStringList &files,QString folder,Removal &removed) {
        auto before=entries;
        auto oldWatched=finished;
        QSet<QString> keys;
        for(auto &file:files) keys.insert(key(file));
        for(int i=entries.size()-1;i>=0;--i) {
            auto row=entries.at(i).toObject();
            if(!keys.contains(key(row["path"].toString()))) continue;
            row["_index"]=i;
            removed.rows.prepend(row);
            entries.removeAt(i);
        }
        if(!folder.isEmpty()) {
            auto prefix=key(folder);
            if(!prefix.endsWith('/')) prefix+='/';
            for(auto &path:finished.keys()) if(path.startsWith(prefix))
                removed.watched.insert(path,finished.take(path));
        }
        if(write()) return true;
        entries=before;finished=oldWatched;return false;
    }
    bool restore(const Removal &removed) {
        auto before=entries;
        auto oldWatched=finished;
        for(QJsonValue item:removed.rows) {
            auto row=item.toObject();
            auto path=row["path"].toString();
            auto size=row["size"].toInteger();
            QFileInfo info(path);
            if(index(path)>=0||watched(path)||!info.isFile()||info.size()!=size) continue;
            int pos=row.take("_index").toInt();
            auto when=row["updated"].toInteger();
            if(when) {
                pos=0;
                while(pos<entries.size()&&entries.at(pos)["updated"].toInteger()>when) ++pos;
            }
            entries.insert(qMin(pos,int(entries.size())),row);
        }
        for(auto &path:removed.watched.keys())
            if(index(path)<0&&!finished.contains(path)) finished.insert(path,removed.watched.value(path));
        if(write()) return true;
        entries=before;finished=oldWatched;return false;
    }
    bool watched(const QString &path) const {
        auto size=finished.value(key(path));
        return !size.isUndefined() && size.toInteger()==QFileInfo(path).size();
    }
    bool clear() {
        QJsonArray old;
        entries.swap(old);
        if(!write()) { entries.swap(old); return false; }
        // Shared thumbnails may still belong to a folder, queue or playlist.
        return true;
    }
    const QJsonArray &recent() const { return entries; }
    QJsonObject find(const QString &path,qint64 size) const {
        auto row=entries.at(index(path)).toObject();
        return row["size"].toInteger(-1)==size ? row : QJsonObject{};
    }
    QString thumbnail(const QString &path,qint64 size) const {
        auto picked=pictureFile(path,size,true);
        return QFileInfo::exists(picked)?picked:pictureFile(path,size,false);
    }
    QString pictureFile(const QString &path,qint64 size,bool picked) const {
        return pictureFileIn(root,path,size,picked);
    }
    static QString pictureFileIn(const QDir &root,const QString &path,qint64 size,bool picked) {
        auto id=QCryptographicHash::hash(key(path).toUtf8(),QCryptographicHash::Sha256).toHex();
        return root.filePath("thumbs/"+id+"-"+QString::number(size)+(picked?"-picked.png":".png"));
    }
    void update(const QString &path,qint64 size,QJsonObject row,bool inFolder=false) {
        int i=index(path);
        if(i>=0) entries.removeAt(i);
        if(row.isEmpty()) {
            if(inFolder) {
                auto id=key(path);
                finished.insert(id,size);
                watchedOrder.removeAll(id);
                watchedOrder.append(id);
            }
        }
        else {
            finished.remove(key(path));
            row["path"]=path;
            row["size"]=size;
            row["updated"]=QDateTime::currentMSecsSinceEpoch();
            entries.prepend(row);
        }
        write();
    }
};
}
