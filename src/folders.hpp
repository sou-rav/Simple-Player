#pragma once
#include "library.hpp"

namespace shell {
struct FolderTree {
    QString root;
    QStringList loose;
    QMap<QString,QStringList> children;
    QSet<QString> files;
    QStringList directories;

    explicit FolderTree(QString path):root(path) {
        scan(root,0,loose);
    }
    void scan(QString dir,int depth,QStringList &out) {
        directories<<dir;
        for(auto file:folderVideos(dir)) {
            QFileInfo info(file);
            if(info.isSymLink()||info.isHidden()||info.fileName().startsWith('.')) continue;
            out<<file;
            files.insert(file.toCaseFolded());
        }
        constexpr int maxDepth=3;
        if(depth==maxDepth) return;
        for(auto info:QDir(dir).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot|QDir::NoSymLinks)) {
            auto name=info.fileName();
            if(name.startsWith('.')||name.startsWith('$')||info.isJunction()||
               !name.compare("System Volume Information",Qt::CaseInsensitive)) continue;
            auto sub=info.filePath();
            scan(sub,depth+1,depth?out:children[sub]);
        }
    }
    bool covered(const QList<FolderTree> &trees) const {
        for(auto &other:trees)
            if(!files.isEmpty()&&root.startsWith(other.root.endsWith('/')?other.root:other.root+"/",Qt::CaseInsensitive)
               &&root.size()>other.root.size()&&other.files.contains(files)) return true;
        return false;
    }
};

struct FolderItem {
    QString id,title,front;
    QStringList members;
    bool loose;
    qint64 modified=0;
};
struct FolderSection {
    QString root,title;
    QList<FolderItem> items;
    QStringList queue;

    FolderSection(const FolderTree &tree,const History &history,const QVariantMap &last,
                  const QStringList &hidden,bool date,bool reverse):root(tree.root),title(folderTitle(QDir(root).dirName())) {
        QCollator natural;
        natural.setNumericMode(true);natural.setCaseSensitivity(Qt::CaseInsensitive);
        auto add=[&](QString id,QString name,QStringList files,bool loose) {
            if(files.isEmpty()) return;
            QString front=files.first();
            auto previous=last.value(id).toString();
            if(!previous.isEmpty()) {
                if(files.contains(previous,Qt::CaseInsensitive)) front=previous;
            } else if(files.size()>1) {
                for(QJsonValue r:history.recent()) {
                    auto path=QDir::fromNativeSeparators(r["path"].toString());
                    if(r["position"].toInteger()>0&&files.contains(path,Qt::CaseInsensitive)
                       &&r["size"].toInteger()==QFileInfo(path).size()) {front=path;break;}
                }
            }
            FolderItem item{id,files.size()>1?name:displayName(front),front,files,loose};
            if(date) for(auto &f:files) item.modified=qMax(item.modified,QFileInfo(f).lastModified().toMSecsSinceEpoch());
            items<<item;
        };
        auto group=[&](QString dir,QStringList paths) {
            bool loose=dir==root;
            if(!loose&&hidden.contains(dir)) return;
            std::sort(paths.begin(),paths.end(),natural);
            QMap<QString,QMap<int,QString>> shows;
            QStringList singles,ordered;
            for(auto &file:paths) {
                if(hidden.contains(file)||history.watched(file)) continue;
                auto ep=parseEpisode(file);
                if(ep.number<0) {singles<<file;continue;}
                auto &slot=shows[ep.key][ep.number];
                if(slot.isEmpty()) slot=file;
                else if(loose) singles<<file;
                else if(natural.compare(QFileInfo(file).fileName(),QFileInfo(slot).fileName())<0) slot=file;
            }
            for(auto it=shows.cbegin();it!=shows.cend();++it) {
                QStringList files=it.value().values();
                if(!loose) {ordered+=files;continue;}
                auto show=parseEpisode(files.first()).show;
                add(root+"|"+it.key(),show.isEmpty()?cleanTitle(QDir(root).dirName()):names.shows.value(it.key().section('|',0,0),cleanTitle(show)).toString(),files,true);
            }
            if(loose) {
                for(auto &f:singles) add(f,{}, {f},true);
            } else add(dir,folderTitle(QDir(dir).dirName()),ordered+singles,false);
        };
        for(auto it=tree.children.cbegin();it!=tree.children.cend();++it) group(it.key(),it.value());
        group(root,tree.loose);
        std::stable_sort(items.begin(),items.end(),[&](const FolderItem &a,const FolderItem &b){
            if((a.members.size()>1)!=(b.members.size()>1)) return a.members.size()>1;
            int cmp=a.modified==b.modified?natural.compare(a.title,b.title):(a.modified<b.modified?-1:1);
            return reverse?cmp>0:cmp<0;
        });
        for(auto &item:items) if(item.loose) queue+=item.members;
    }
};
}
