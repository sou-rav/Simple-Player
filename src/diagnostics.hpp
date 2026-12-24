#pragma once
#include <condition_variable>
#include <mutex>
#include <thread>
#include <tlhelp32.h>

// Local logs only. Detailed VLC messages and per-frame traces are opt-in.
namespace diagnostics {
inline QDir root;
inline bool trace=false,debug=false;
inline QElapsedTimer elapsed;
inline std::atomic<qint64> playStart{0};
inline std::mutex logMutex;
inline std::atomic<int> state{-1};
inline std::atomic<quint64> frame{0};
inline std::atomic<int> lastEvent{0};
inline quint64 lineNumber=0;
inline QPointer<QWidget> marker;
inline void record(const QString &text);
inline void append(QString name,const QString &line) {
    QFile file(root.filePath(name+".log"));
    constexpr qint64 limit=200000;
    if(file.size()>limit) {
        auto old=root.filePath(name+".old");
        if(QFile::exists(old)) QFile::remove(old);
        file.rename(old);
        file.setFileName(root.filePath(name+".log"));
    }
    if(file.open(QIODevice::WriteOnly|QIODevice::Append))
        file.write((line+"\n").toUtf8());
}
inline void log(QString text) {
    append("player",QDateTime::currentDateTime().toString(Qt::ISODateWithMs)+" "+text);
    if(trace) record(text);
}
inline void record(const QString &text) {
    append("trace",QString("%1 %2 ms frame %3 ").arg(++lineNumber).arg(elapsed.elapsed()).arg(frame.load())+text);
    if(marker) marker->update();
}
// The original trace strip encodes the low byte of the line number in a recording.
class TraceMarker final:public QWidget {
    static constexpr int cell=10;
public:
    explicit TraceMarker(QWidget *parent):QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedSize(9*cell,cell);
        marker=this;
        show();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(0,0,cell,cell,Qt::magenta);
        for(int i=0;i<8;++i)
            p.fillRect((i+1)*cell,0,cell,cell,(lineNumber & (128>>i))?Qt::yellow:Qt::blue);
    }
};
inline void vlcMessage(void*,int level,const libvlc_log_t*,const char *fmt,va_list args) {
    std::lock_guard<std::mutex> guard(logMutex);
    auto line=QString::number(level)+" "+QString::vasprintf(fmt,args);
    append("vlc",line);
    append("vlc_timed",QString::number(elapsed.elapsed()-playStart.load())+" ms "+line);
}
// Windows x64 unwind metadata gives module-relative call sites without downloading
// symbols or saving a memory dump. Collect only threads of this player.
inline QString threadStacks() {
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD,0);
    if(snapshot==INVALID_HANDLE_VALUE) return "Thread list unavailable";
    THREADENTRY32 entry{};
    entry.dwSize=sizeof(entry);
    QString result;
    QTextStream text(&result);
    for(BOOL ok=Thread32First(snapshot,&entry);ok;ok=Thread32Next(snapshot,&entry)) {
        if(entry.th32OwnerProcessID!=GetCurrentProcessId()) continue;
        text<<"\nThread "<<entry.th32ThreadID;
        HANDLE thread=OpenThread(THREAD_GET_CONTEXT|THREAD_SUSPEND_RESUME|THREAD_QUERY_LIMITED_INFORMATION,
                                 FALSE,entry.th32ThreadID);
        if(!thread || GetProcessIdOfThread(thread)!=GetCurrentProcessId()) {
            if(thread) CloseHandle(thread);
            continue;
        }
        CONTEXT ctx{};
        ctx.ContextFlags=CONTEXT_FULL;
        const bool self=entry.th32ThreadID==GetCurrentThreadId();
        if(self) RtlCaptureContext(&ctx);
        else if(SuspendThread(thread)==DWORD(-1)) {CloseHandle(thread);continue;}
        // No Qt, logging or heap allocation while a thread is paused.
        DWORD64 addresses[128];
        int count=0;
        if(self || GetThreadContext(thread,&ctx)) {
            while(ctx.Rip && count<128) {
                addresses[count++]=ctx.Rip;
                DWORD64 base=0,stack=ctx.Rsp;
                auto function=RtlLookupFunctionEntry(ctx.Rip,&base,nullptr);
                if(function) {
                    void *handler=nullptr;
                    DWORD64 frameBase=0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER,base,ctx.Rip,function,&ctx,&handler,&frameBase,nullptr);
                } else {
                    if(!ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<void*>(stack),&ctx.Rip,sizeof(ctx.Rip),nullptr)) break;
                    ctx.Rsp+=sizeof(ctx.Rip);
                }
                if(ctx.Rsp<=stack) break;
            }
        }
        if(!self) ResumeThread(thread);
        CloseHandle(thread);
        for(int i=0;i<count;i++) {
            MEMORY_BASIC_INFORMATION region{};
            auto pc=reinterpret_cast<void*>(addresses[i]);
            if(!VirtualQuery(pc,&region,sizeof(region))) continue;
            wchar_t name[MAX_PATH]{};
            auto module=static_cast<HMODULE>(region.AllocationBase);
            auto length=GetModuleFileNameW(module,name,MAX_PATH);
            text<<"\n  "<<QFileInfo(QString::fromWCharArray(name,int(length))).fileName()
                <<"+0x"<<QString::number(addresses[i]-quintptr(module),16);
        }
    }
    CloseHandle(snapshot);
    return result;
}
class Monitor final:public QObject {
    QTimer heartbeat;
    std::mutex mutex;
    std::condition_variable changed;
    bool done=false;
    quint64 beats=0;
    std::thread worker;
    void watch() {
        std::unique_lock<std::mutex> guard(mutex);
        while(!done) {
            auto previous=beats;
            auto alive=[&]{return done || beats!=previous;};
            if(changed.wait_for(guard,std::chrono::seconds(4),alive)) continue;
            guard.unlock();
            auto event=QMetaEnum::fromType<QEvent::Type>().valueToKey(lastEvent.load());
            append("freeze",QDateTime::currentDateTime().toString(Qt::ISODateWithMs)+
                QString(" No UI heartbeat for 4 seconds. VLC state %1 frame %2 last Qt event %3")
                .arg(state.load()).arg(frame.load()).arg(QString::fromLatin1(event))+threadStacks());
            guard.lock();
            changed.wait(guard,alive);
        }
    }
    bool eventFilter(QObject *obj,QEvent *event) override {
        auto type=event->type();
        lastEvent.store(int(type),std::memory_order_relaxed);
        if(trace && obj!=marker && (type==QEvent::Show || type==QEvent::Hide || type==QEvent::Move ||
            type==QEvent::Resize || type==QEvent::ZOrderChange || type==QEvent::WindowStateChange)) {
            record(QString("%1 %2").arg(obj->metaObject()->className(),QMetaEnum::fromType<QEvent::Type>().valueToKey(type)));
            if(marker && obj->isWidgetType() && (type==QEvent::Show || type==QEvent::ZOrderChange)) marker->raise();
        }
        return false;
    }
public:
    explicit Monitor(const QDir &dir) {
        root=dir;
        elapsed.start();
        trace=root.exists("trace.txt");
        debug=root.exists("debug.txt");
        qApp->installEventFilter(this);
        log("Start "+QCoreApplication::applicationVersion());
        connect(&heartbeat,&QTimer::timeout,this,[this]{
            std::lock_guard<std::mutex> guard(mutex);
            ++beats;
            changed.notify_one();
        });
        heartbeat.start(300);
        worker=std::thread([this]{watch();});
    }
    ~Monitor() override {
        qApp->removeEventFilter(this);
        {
            std::lock_guard<std::mutex> guard(mutex);
            done=true;
            changed.notify_one();
        }
        worker.join();
        log("Exit");
    }
};
}
extern "C" void qt_playback_log(libvlc_instance_t *engine) {
    if(diagnostics::debug) libvlc_log_set(engine,diagnostics::vlcMessage,nullptr);
}
