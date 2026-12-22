#pragma once
#include <QtCore>

namespace shell {
const QString patterns="*.mkv *.mp4 *.m4v *.avi *.mov *.wmv *.flv *.webm *.mpg *.mpeg *.ts *.m2ts *.mts *.3gp *.ogv *.vob *.divx *.rmvb *.asf *.mxf";
const QString subtitlePatterns="*.ass *.smi *.srt *.ssa *.sub *.vtt";
using Rx=QRegularExpression;
struct Episode {
    QString show,key,code;
    int number=-1;
};
inline QRegularExpressionMatch episodeMatch(const QString &text) {
    static const Rx patterns[]={Rx(R"((?<![A-Za-z0-9])[Ss](\d{1,2}) ?[Ee](\d{1,3})(?!\d))"),
        Rx(R"((?i)(?<![A-Za-z0-9])season ?(\d{1,2})[ ,-]*episode ?(\d{1,3})(?!\d))"),
        Rx(R"((?<![A-Za-z0-9])(\d{1,2})x(\d{2,3})(?![A-Za-z0-9]))")};
    for(auto &pattern:patterns) {
        auto m=pattern.match(text);
        if(m.hasMatch()) return m;
    }
    return {};
}
inline QString episodeCode(const QRegularExpressionMatch &m) {
    return QString("S%1E%2").arg(m.captured(1).toInt(),2,10,QChar('0')).arg(m.captured(2).toInt(),2,10,QChar('0'));
}
inline Episode parseEpisode(const QString &path) {
    auto stem=QFileInfo(path).completeBaseName().replace(Rx("[._]+")," ");
    auto m=episodeMatch(stem);
    if(!m.hasMatch()) return {};
    auto show=stem.left(m.capturedStart()).remove(Rx(R"([\s\-\[(]+$)")).simplified()
        .remove(Rx(R"( (?:19|20)\d{2}$)"));
    auto code=episodeCode(m);
    return {show,show.toLower().remove(Rx("[^a-z0-9]"))+"|"+code.left(3),code,m.captured(2).toInt()};
}
inline bool releaseTag(QString token) {
    static const Rx tags(R"((?i)^(?:\d{3,4}[pi]|4k|8k|uhd|blu|bluray|bdrip|brrip|bdremux|webrip|webdl|hdrip|dvdrip|dvdscr|hdtv|pdtv|remux|x26[45]|h26[45]|hevc|avc|av1|xvid|divx|vp9|aac\d*|ac3|eac3|ddp\d*|dd\d+|dts|truehd|atmos|flac|opus|10bit|8bit|hdr\d*|hdr10plus|proper|repack|internal|readnfo)$)"),upper(R"(^(?:WEB|NF|AMZN|DSNP|HMAX|ATVP|HULU|PCOK|PMTP|STAN|CAM|HDCAM|HD|DV|TS|MA)$)");
    auto first=token.section('-',0,0);
    return first.contains(tags)||first.contains(upper)||token.remove('-').contains(tags);
}
inline QString cleanTitle(QString stem,QString showOverride={}) {
    static const Rx edges("^[ .-]+|[ .-]+$"),year(R"(\s*\((?:19|20)\d{2}\))"),site("^(cinecloud|cinefreak|yts|rarbg|eztv|tamilmv|tamilblasters|moviesmod|vegamovies|filmyzilla|bolly4u|hdhub4u|mkvcinemas|psarips|pahe|ettv|1337x)");
    auto text=QString(stem).remove(Rx(R"(^(?:www\.)?\S+\s+-\s+)"))
        .replace(Rx(R"([\[(]((?:19|20)\d{2})[\])])")," (\\1) ").replace(Rx(R"(\[[^\]]*\])")," ");
    auto parens=Rx(R"(\(([^)]*)\))").globalMatch(text);
    while(parens.hasNext()) {
        auto m=parens.next();
        for(auto word:m.captured(1).split(Rx(R"([\s._]+)"))) if(releaseTag(word)) {
            text.replace(m.capturedStart(),m.capturedLength(),QString(m.capturedLength(),' '));break;
        }
    }
    auto initials=Rx(R"((?<![A-Za-z0-9])(?:[A-Za-z]\.){2,}[A-Za-z]?)").globalMatch(text);
    while(initials.hasNext()) {
        auto m=initials.next();
        text.replace(m.capturedStart(),m.capturedLength(),m.captured().replace('.',QChar::Null));
    }
    text.replace('_',' ').replace(Rx(R"((?<=\S)\.(?=\S))")," ").replace(QChar::Null,'.')
        .replace(Rx(R"((?<![A-Za-z0-9])[Hh] ?26([45])(?!\d))"),"h26\\1");
    text=text.simplified().remove(edges);
    while(text.contains(" - ") && text.section(" - ",0,0).toLower().remove(Rx("[^a-z0-9]")).contains(site))
        text=text.section(" - ",1);
    if(text.isEmpty()) return stem;
    auto m=episodeMatch(text);
    auto words=(m.hasMatch()?text.left(m.capturedStart()):text).split(' ',Qt::SkipEmptyParts);
    int cut=1;
    while(cut<words.size()&&!releaseTag(words[cut])) ++cut;
    auto title=words.mid(0,cut).join(' ').remove(edges).remove(year).remove(edges);
    if(m.hasMatch()) {
        title.remove(Rx(R"( (?:19|20)\d{2}$)"));
        if(!showOverride.isEmpty()) title=showOverride;
        QStringList tail;
        for(auto word:text.mid(m.capturedEnd()).split(' ',Qt::SkipEmptyParts)) {
            if(releaseTag(word)) break;
            tail<<word;
        }
        return (title+" "+episodeCode(m)+" "+tail.join(' ').remove(edges)).trimmed();
    }
    static const Rx date(R"(^\(?(19|20)\d{2}\)?$)");
    for(int i=cut-1;i>0;--i) if(words[i].contains(date)&&(words[i].startsWith('(')||cut<words.size())) {
        title=words.mid(0,i).join(' ').remove(edges);break;
    }
    return title.isEmpty()?text:title;
}
inline QVariantMap removedPiece(QString old,QString name) {
    old=old.simplified();name=name.simplified();
    if(name.isEmpty()||name.size()>=old.size()) return {};
    const QString separators=" -._";
    auto n=name.size(),diff=old.size()-n;
    bool start=old.endsWith(name,Qt::CaseInsensitive)&&separators.contains(old[diff-1]);
    if(!start&&!(old.startsWith(name,Qt::CaseInsensitive)&&separators.contains(old[n]))) return {};
    auto piece=(start?old.left(diff):old.mid(n)).remove(Rx("^[ ._-]+|[ ._-]+$"));
    static const auto common=QString("a an the and of in on at to for with from by part movie film video videos full new hd uhd episode ep "
                                    "season series show final official trailer clip clips home vol volume copy file edit cut").split(' ');
    auto words=piece.toLower().split(Rx(R"([^\p{L}\p{N}]+)"),Qt::SkipEmptyParts);
    if(words.join("").size()<4||!piece.contains(Rx(R"(\p{L})"))||episodeMatch(piece).hasMatch()||
       std::all_of(words.begin(),words.end(),[](auto &word){return common.contains(word);})) return {};
    return {{"side",start?"start":"end"},{"text",piece}};
}

// One active profile. Only automatic labels share a basename cache.
struct NameOverrides {
    QVariantMap files,shows;
    QStringList order;
    QVariantList rules;
    QCache<QString,QString> cache{4000};
    void load(QSettings &settings) {
        files=settings.value("names").toMap();
        order=settings.value("nameOrder").toStringList();
        shows=settings.value("showNames").toMap();
        rules=settings.value("nameRules").toList();
        cache.clear();
    }
    void save(QSettings &settings) {
        settings.setValue("names",files);
        settings.setValue("nameOrder",order);
        settings.setValue("showNames",shows);
        settings.setValue("nameRules",rules);
        cache.clear();
    }
    static QString key(const QString &path) {
        auto k=QFileInfo(path).absoluteFilePath();
#ifdef Q_OS_WIN
        k=k.toCaseFolded();
#endif
        return k;
    }
    QString apply(QString name) const {
        for(auto &entry:rules) {
            auto rule=entry.toMap();
            auto piece=Rx::escape(rule.value("text").toString());
            auto pattern=rule.value("side")=="start"?"^"+piece+"[ ._-]+":"[ ._-]+"+piece+"$";
            auto result=QString(name).remove(Rx(pattern,Rx::CaseInsensitiveOption)).trimmed();
            if(!result.isEmpty()) name=result;
        }
        return name;
    }
    void setFile(const QString &file,QString name);
};
inline NameOverrides names;
inline QString automaticName(const QString &file) {
    static const auto types=(patterns+" "+subtitlePatterns).split(' ');
    auto &cache=names.cache;
    QFileInfo info(file);
    auto base=info.fileName();
    if(auto hit=cache.object(base)) return *hit;
    QString show;
    if(!names.shows.isEmpty()) show=names.shows.value(parseEpisode(base).key.section('|',0,0)).toString();
    auto name=names.apply(cleanTitle(types.contains("*."+info.suffix().toLower())?info.completeBaseName():base,show));
    cache.insert(base,new QString(name));
    return name;
}
inline void NameOverrides::setFile(const QString &file,QString name) {
    auto k=key(file);
    files.remove(k);order.removeAll(k);
    QFileInfo info(file);
    if(name.isEmpty()||!info.isFile()||name==automaticName(file)) return;
    files.insert(k,QVariantMap{{"name",name},{"size",info.size()}});
    order<<k;
    while(order.size()>500) files.remove(order.takeFirst());
}
inline QString displayName(const QString &file) {
    if(!names.files.isEmpty()) {
        auto entry=names.files.value(NameOverrides::key(file)).toMap();
        QFileInfo info(file);
        if(!entry.isEmpty()&&(!info.exists()||info.size()==entry.value("size").toLongLong()))
            return entry.value("name").toString();
    }
    return automaticName(file);
}
inline QString folderTitle(QString name) {
    auto title=cleanTitle(name);
    static const Rx season(R"((?i)(?<![a-z0-9])s(?:eason )?(\d{1,2})(?![a-z0-9]))");
    auto m=Rx(R"((?i)(?<![a-z0-9])s(\d{1,2})(?![a-z0-9]))").match(name.replace(Rx("[._]+")," "));
    if(!title.contains(season)&&m.hasMatch()) title+=QString(" S%1").arg(m.captured(1).toInt(),2,10,QChar('0'));
    return title;
}
}
