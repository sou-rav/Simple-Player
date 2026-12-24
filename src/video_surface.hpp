#pragma once

// VLC owns the video swap chain. The disabled child windows leave mouse,
// keyboard and drag handling with the original Qt widgets. Only the Qt
// controls are uploaded as premultiplied pixels, never the video.
class VideoSurface {
    static HWND child(HWND parent, DWORD extra, DWORD style) {
        // SS_BLACKRECT uses a system colour, which can be grey. Match the
        // software player's Qt::black letterboxing regardless of theme.
        static const ATOM type=[] {
            WNDCLASSW cls{};
            cls.lpfnWndProc=DefWindowProcW;
            cls.hInstance=GetModuleHandleW(nullptr);
            cls.hbrBackground=static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
            cls.lpszClassName=L"SimplePlayer.VideoSurface";
            return RegisterClassW(&cls);
        }();
        if(!type) return nullptr;
        return CreateWindowExW(extra | WS_EX_NOPARENTNOTIFY,MAKEINTRESOURCEW(type),L"",
            WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS | style,
            0,0,320,180,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    }
    struct Layer {
        HWND window=nullptr;
        HDC dc=nullptr;
        HBITMAP bitmap=nullptr;
        HGDIOBJ original=nullptr;
        QImage image;
        ~Layer() {
            if(window) DestroyWindow(window);
            release();
        }
        void release() {
            image={};
            if(original) SelectObject(dc,original);
            if(bitmap) DeleteObject(bitmap);
            if(dc) DeleteDC(dc);
            original=nullptr; bitmap=nullptr; dc=nullptr;
        }
        void hide() {
            if(window && IsWindowVisible(window)) ShowWindow(window,SW_HIDE);
        }
        bool prepare(QSize size,double dpi) {
            if(size!=image.size()) {
                release();
                BITMAPINFO info{};
                auto &header=info.bmiHeader;
                header.biSize=sizeof(header);
                header.biWidth=size.width();
                header.biHeight=-size.height();
                header.biPlanes=1;
                header.biBitCount=32;
                void *bits=nullptr;
                dc=CreateCompatibleDC(nullptr);
                if(!dc) return false;
                bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
                if(!bitmap || !(original=SelectObject(dc,bitmap))) return false;
                image=QImage(static_cast<uchar*>(bits),size.width(),size.height(),
                             QImage::Format_ARGB32_Premultiplied);
                if(image.isNull()) return false;
            }
            image.setDevicePixelRatio(dpi);
            image.fill(Qt::transparent);
            return true;
        }
        bool show(QPoint at) {
            POINT dst{at.x(),at.y()},src{};
            SIZE size{image.width(),image.height()};
            BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
            if(!UpdateLayeredWindow(window,nullptr,&dst,&size,dc,&src,0,&blend,ULW_ALPHA)) return false;
            if(!IsWindowVisible(window)) ShowWindow(window,SW_SHOWNOACTIVATE);
            return true;
        }
    };
    HWND viewport=nullptr;
    QRect lastClip,lastPicture;
public:
    HWND target=nullptr;
    Layer top,bottom;
    bool failed=false;
    VideoSurface()=default;
    VideoSurface(const VideoSurface &)=delete;
    ~VideoSurface() {if(viewport) DestroyWindow(viewport);}
    bool create(HWND parent) {
        if(viewport) return target && top.window && bottom.window;
        viewport=child(parent,0,WS_CLIPCHILDREN);
        if(!viewport) return false;
        target=child(viewport,0,WS_VISIBLE | WS_CLIPCHILDREN);
        for(auto layer:{&top,&bottom})
            layer->window=child(parent,WS_EX_LAYERED | WS_EX_TRANSPARENT,0);
        return target && top.window && bottom.window;
    }
    void hide() {
        top.hide(); bottom.hide();
        if(viewport) ShowWindow(viewport,SW_HIDE);
        lastClip={}; lastPicture={};
    }
    void place(QRect clip,QRect picture) {
        if(clip.isEmpty()) {hide();return;}
        picture.translate(-clip.topLeft());
        if(lastPicture!=picture) {
            lastPicture=picture;
            failed |= !MoveWindow(target,picture.x(),picture.y(),picture.width(),picture.height(),TRUE);
        }
        if(lastClip!=clip) {
            lastClip=clip;
            failed |= !SetWindowPos(viewport,HWND_BOTTOM,clip.x(),clip.y(),clip.width(),clip.height(),
                                    SWP_SHOWWINDOW | SWP_NOACTIVATE);
        }
    }
};
