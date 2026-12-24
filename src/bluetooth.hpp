#pragma once
#ifdef _WIN32
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <propsys.h>
#include <wrl/client.h>
#include <QScopeGuard>

// The first WASAPI Start on an idle A2DP endpoint can block long enough
// for VLC to discard the opening audio. Wake it before starting VLC's clock.
extern "C" void qt_prime_bluetooth(void *context, void (*ready)(void *)) {
    using Microsoft::WRL::ComPtr;
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return;
    auto apartment=qScopeGuard([]{CoUninitialize();});
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IPropertyStore> properties;
    if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&devices))) ||
       FAILED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) ||
       FAILED(device->OpenPropertyStore(STGM_READ,&properties))) return;

    // DEVPKEY_Device_DriverInfSection identifies the Windows A2DP stereo driver.
    constexpr PROPERTYKEY section={{0xa8b865dd,0x2e3d,0x4094,{0xad,0x97,0xe5,0x93,0xa7,0x0c,0x75,0xd6}},6};
    PROPVARIANT driver{};
    auto clear=qScopeGuard([&]{PropVariantClear(&driver);});
    if(FAILED(properties->GetValue(section,&driver)) || driver.vt!=VT_LPWSTR ||
       !driver.pwszVal || _wcsicmp(driver.pwszVal,L"BthA2dpSrc")!=0) return;

    ComPtr<IAudioClient> client;
    WAVEFORMATEX *format=nullptr;
    if(FAILED(device->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,
                               reinterpret_cast<void**>(client.GetAddressOf()))) ||
       FAILED(client->GetMixFormat(&format))) return;
    auto release=qScopeGuard([&]{CoTaskMemFree(format);});
    ComPtr<IAudioRenderClient> render;
    UINT32 frames=0;
    BYTE *buffer=nullptr;
    // Fast software video can start before the Bluetooth mixer is running.
    // Prime with 150 ms of silence and wait for it to drain, not a fixed sleep.
    constexpr REFERENCE_TIME lead=150 * 10000; // 100 ns units
    if(FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,AUDCLNT_STREAMFLAGS_NOPERSIST,
                                 lead,0,format,nullptr)) ||
       FAILED(client->GetBufferSize(&frames)) || !frames ||
       FAILED(client->GetService(IID_PPV_ARGS(&render))) ||
       FAILED(render->GetBuffer(frames,&buffer)) ||
       FAILED(render->ReleaseBuffer(frames,AUDCLNT_BUFFERFLAGS_SILENT)) ||
       FAILED(client->Start())) return;
    QElapsedTimer drain;
    drain.start();
    UINT32 pending=0;
    while(drain.elapsed()<200 && SUCCEEDED(client->GetCurrentPadding(&pending)) && pending)
        Sleep(5);
    ready(context);
    client->Stop();
}
#endif
