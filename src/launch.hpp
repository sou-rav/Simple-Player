#pragma once

// The profile lock selects the receiving process. WM_COPYDATA copies the paths
// synchronously, then Qt opens them outside the sender's message handler.
class LaunchInbox final : public QWidget {
    static constexpr auto marker=L"SimplePlayer.LaunchInbox.2";
    static constexpr ULONG_PTR request=0x53504c32;
    static constexpr int maxBytes=1024*1024;
    QLockFile lock;
    bool nativeEvent(const QByteArray &type,void *message,qintptr *result) override {
        auto msg=static_cast<MSG*>(message);
        if(msg->message!=WM_COPYDATA) return QWidget::nativeEvent(type,message,result);
        auto data=reinterpret_cast<const COPYDATASTRUCT*>(msg->lParam);
        if(!data || data->dwData!=request || data->cbData>maxBytes) return false;
        auto paths=QString::fromUtf8(static_cast<const char*>(data->lpData),data->cbData);
        QTimer::singleShot(0,this,[this,paths]{if(open) open(paths);});
        *result=1;
        return true;
    }
public:
    std::function<void(QString)> open;
    explicit LaunchInbox(const QDir &profile):lock(profile.filePath("player.lock")) {
        lock.setStaleLockTime(0);
        setAttribute(Qt::WA_QuitOnClose,false);
    }
    bool primary() {return lock.tryLock();}
    bool listen() {return SetPropW(reinterpret_cast<HWND>(winId()),marker,HANDLE(1));}
    bool forward(QString paths) {
        auto files=paths.split('\n',Qt::SkipEmptyParts);
        for(auto &file:files) file=QFileInfo(file).absoluteFilePath();
        auto bytes=files.join('\n').toUtf8();
        if(bytes.size()>maxBytes) return false;
        struct Receiver {qint64 pid=0; HWND hwnd=nullptr;} receiver;
        QDeadlineTimer deadline(5000);
        while(!deadline.hasExpired()) {
            if(lock.getLockInfo(&receiver.pid,nullptr,nullptr)) {
                EnumWindows([](HWND hwnd,LPARAM param)->BOOL {
                    auto &r=*reinterpret_cast<Receiver*>(param);
                    DWORD pid=0;
                    GetWindowThreadProcessId(hwnd,&pid);
                    if(pid!=r.pid || !GetPropW(hwnd,marker)) return TRUE;
                    r.hwnd=hwnd;
                    return FALSE;
                },reinterpret_cast<LPARAM>(&receiver));
                if(receiver.hwnd) break;
            }
            QThread::msleep(40);
        }
        if(!receiver.hwnd) return false;
        AllowSetForegroundWindow(DWORD(receiver.pid));
        COPYDATASTRUCT data{request,DWORD(bytes.size()),bytes.data()};
        DWORD_PTR accepted=0;
        return SendMessageTimeoutW(receiver.hwnd,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&data),
                                   SMTO_ABORTIFHUNG|SMTO_BLOCK,5000,&accepted) && accepted;
    }
};
