// Windows 10 (2004) and later: takes the sound of single programs and feeds each one to its own playback strip, without a driver.
// Uses the process loopback of WASAPI (ActivateAudioInterfaceAsync with AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK). The program keeps playing to
// its own output as well, so give it an output nobody hears (Windows, Volume mixer) when it should be heard through WhiskerMix only.
// One thread looks every 1.5 s which of the wanted programs make sound and starts or ends one capture thread for each.
// NOT yet run on a real Windows PC.
#pragma once
#ifdef _WIN32
#include "WasapiLoopback.h"
#include <audiopolicy.h>
#include <audioclientactivationparams.h>
#include <algorithm>
#include <map>
#include <memory>

class AppCapture {
public:
    explicit AppCapture(wm::engine::VirtualFeed& f) : feed(f) { watcher = std::thread([this] { watch(); }); }
    ~AppCapture() { quit = true; watcher.join(); caps.clear(); }
    // Virtual channel (the strip's playback channel) -> program, for example 4 -> "discord.exe".
    void setWanted(std::map<int, std::string> m) { std::lock_guard<std::mutex> g(mu); wanted = std::move(m); }
    std::vector<std::string> programs() { std::lock_guard<std::mutex> g(mu); return found; }
    void setTargetRate(double r) { rate = r; }
    // Virtual channel pairs that are being fed right now, as a bit mask of channels.
    uint64_t feeding() const { return mask.load(); }

private:
    struct Session { std::string exe; DWORD pid; bool active; };
    struct Cap {
        std::thread th; std::atomic<bool> run{true}, ok{false}, ended{false}; DWORD pid = 0;
        ~Cap() { run = false; if (th.joinable()) th.join(); }
    };
    // Completion object of ActivateAudioInterfaceAsync; must be usable from any thread (IAgileObject).
    struct Done : IActivateAudioInterfaceCompletionHandler, IAgileObject {
        std::atomic<ULONG> refs{1}; HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        virtual ~Done() { CloseHandle(ev); }
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
            if (!out) return E_POINTER;
            if (id == __uuidof(IUnknown) || id == __uuidof(IActivateAudioInterfaceCompletionHandler)) *out = static_cast<IActivateAudioInterfaceCompletionHandler*>(this);
            else if (id == __uuidof(IAgileObject)) *out = static_cast<IAgileObject*>(this);
            else { *out = nullptr; return E_NOINTERFACE; }
            AddRef(); return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override { const ULONG n = --refs; if (n == 0) delete this; return n; }
        HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override { SetEvent(ev); return S_OK; }
    };

    static std::string exeName(DWORD pid) {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!h) return {};
        wchar_t w[1024]; DWORD n = 1024; std::string s;
        if (QueryFullProcessImageNameW(h, 0, w, &n)) {
            std::wstring p(w, n); const size_t k = p.find_last_of(L"\\/"); if (k != std::wstring::npos) p.erase(0, k + 1);
            const int len = WideCharToMultiByte(CP_UTF8, 0, p.c_str(), int(p.size()), nullptr, 0, nullptr, nullptr); s.resize(size_t(len > 0 ? len : 0));
            if (len > 0) WideCharToMultiByte(CP_UTF8, 0, p.c_str(), int(p.size()), &s[0], len, nullptr, nullptr);
        }
        CloseHandle(h); return s;
    }
    static std::vector<Session> sessions() {
        std::vector<Session> v; IMMDeviceEnumerator* en = nullptr; const DWORD self = GetCurrentProcessId();
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en)) || !en) return v;
        IMMDeviceCollection* col = nullptr;
        if (SUCCEEDED(en->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && col) {
            UINT nd = 0; col->GetCount(&nd);
            for (UINT i = 0; i < nd; ++i) {
                IMMDevice* d = nullptr; if (FAILED(col->Item(i, &d)) || !d) continue;
                IAudioSessionManager2* mgr = nullptr; IAudioSessionEnumerator* se = nullptr;
                if (SUCCEEDED(d->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)&mgr)) && mgr && SUCCEEDED(mgr->GetSessionEnumerator(&se)) && se) {
                    int ns = 0; se->GetCount(&ns);
                    for (int k = 0; k < ns; ++k) {
                        IAudioSessionControl* c = nullptr; IAudioSessionControl2* c2 = nullptr; if (FAILED(se->GetSession(k, &c)) || !c) continue;
                        DWORD pid = 0; AudioSessionState st = AudioSessionStateInactive;
                        if (SUCCEEDED(c->QueryInterface(__uuidof(IAudioSessionControl2), (void**)&c2)) && c2) {
                            if (c2->IsSystemSoundsSession() != S_OK && SUCCEEDED(c2->GetProcessId(&pid)) && pid && pid != self) { c->GetState(&st); const std::string e = exeName(pid); if (!e.empty()) v.push_back({e, pid, st == AudioSessionStateActive}); }
                            c2->Release();
                        }
                        c->Release();
                    }
                }
                if (se) se->Release();
                if (mgr) mgr->Release();
                d->Release();
            }
            col->Release();
        }
        en->Release(); return v;
    }

    void watch() {
        const bool inited = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        while (!quit) {
            const auto ss = sessions(); std::map<int, std::string> w;
            { std::lock_guard<std::mutex> g(mu); found.clear(); for (auto& s : ss) if (std::find(found.begin(), found.end(), s.exe) == found.end()) found.push_back(s.exe); w = wanted; }
            for (auto it = caps.begin(); it != caps.end();) { auto a = w.find(it->first); if (a == w.end() || a->second != it->second.first || it->second.second->ended) it = caps.erase(it); else ++it; }
            for (auto& a : w) {
                DWORD pid = 0; for (auto& s : ss) if (s.exe == a.second && (s.active || !pid)) { pid = s.pid; if (s.active) break; }
                auto it = caps.find(a.first); if (!pid || (it != caps.end() && it->second.second->pid == pid)) continue;
                if (it != caps.end()) { bool alive = false; for (auto& s : ss) alive = alive || s.pid == it->second.second->pid; if (alive) continue; caps.erase(it); }   // stay with the running one
                auto c = std::make_unique<Cap>(); c->pid = pid; Cap* p = c.get(); const int ch = a.first; p->th = std::thread([this, p, ch] { capture(*p, ch); }); caps[a.first] = {a.second, std::move(c)};
            }
            uint64_t m = 0; for (auto& c : caps) if (c.second.second->ok && c.first >= 0 && c.first < 63) m |= uint64_t(3) << c.first;
            mask = m;
            for (int i = 0; i < 15 && !quit; ++i) Sleep(100);
        }
        if (inited) CoUninitialize();
    }

    void capture(Cap& cap, int ch) {
        const bool inited = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        IAudioClient* ac = activate(cap.pid); IAudioCaptureClient* cc = nullptr; HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        WAVEFORMATEX f{}; bool open = false;
        for (int t = 0; t < 2 && ac && !open; ++t) {   // 32-bit float at 48 kHz, else the 16-bit format of Microsoft's own sample
            f.wFormatTag = WORD(t == 0 ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM); f.nChannels = 2; f.nSamplesPerSec = t == 0 ? 48000 : 44100; f.wBitsPerSample = WORD(t == 0 ? 32 : 16);
            f.nBlockAlign = WORD(f.nChannels * f.wBitsPerSample / 8); f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign; f.cbSize = 0;
            open = SUCCEEDED(ac->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 2000000, 0, &f, nullptr));
            if (!open) { ac->Release(); ac = t == 0 ? activate(cap.pid) : nullptr; }
        }
        if (open && SUCCEEDED(ac->SetEventHandle(ev)) && SUCCEEDED(ac->GetService(__uuidof(IAudioCaptureClient), (void**)&cc)) && cc && SUCCEEDED(ac->Start())) {
            cap.ok = true; std::vector<float> ol, orr; double pos = 0; float lastL = 0, lastR = 0; const bool flt = f.wBitsPerSample == 32;
            HANDLE proc = OpenProcess(SYNCHRONIZE, FALSE, cap.pid);
            while (cap.run) {
                if (proc && WaitForSingleObject(proc, 0) == WAIT_OBJECT_0) break;   // the program was closed
                WaitForSingleObject(ev, 200); UINT32 pk = 0; bool bad = false;
                while (cap.run && SUCCEEDED(cc->GetNextPacketSize(&pk)) && pk > 0) {
                    BYTE* d = nullptr; UINT32 n = 0; DWORD fl = 0; if (FAILED(cc->GetBuffer(&d, &n, &fl, nullptr, nullptr))) { bad = true; break; }
                    const bool quiet = (fl & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !d;
                    auto at = [&](UINT32 i, int k) { return quiet ? 0.0f : flt ? reinterpret_cast<const float*>(d)[i * 2 + UINT32(k)] : float(reinterpret_cast<const short*>(d)[i * 2 + UINT32(k)]) / 32768.0f; };
                    const double dst = rate.load() > 1000.0 ? rate.load() : double(f.nSamplesPerSec), step = double(f.nSamplesPerSec) / dst; ol.clear(); orr.clear();
                    while (pos < double(n)) { const UINT32 i0 = UINT32(pos); const float fr = float(pos - double(i0)); const float a0 = i0 ? at(i0 - 1, 0) : lastL, b0 = i0 ? at(i0 - 1, 1) : lastR; ol.push_back(a0 + (at(i0, 0) - a0) * fr); orr.push_back(b0 + (at(i0, 1) - b0) * fr); pos += step; }
                    pos -= double(n); if (n) { lastL = at(n - 1, 0); lastR = at(n - 1, 1); }
                    cc->ReleaseBuffer(n);
                    if (!ol.empty()) { feed.write(size_t(ch), ol.data(), int(ol.size())); feed.write(size_t(ch) + 1, orr.data(), int(orr.size())); }
                }
                if (bad) break;
            }
            if (proc) CloseHandle(proc);
            ac->Stop();
        }
        if (cc) cc->Release();
        if (ac) ac->Release();
        CloseHandle(ev); if (inited) CoUninitialize();
        cap.ok = false; cap.ended = true;
    }
    static IAudioClient* activate(DWORD pid) {
        AUDIOCLIENT_ACTIVATION_PARAMS p{}; p.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        p.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE; p.ProcessLoopbackParams.TargetProcessId = pid;
        PROPVARIANT v{}; v.vt = VT_BLOB; v.blob.cbSize = sizeof p; v.blob.pBlobData = reinterpret_cast<BYTE*>(&p);
        // loaded by name: Windows versions without it still start WhiskerMix
        using Fn = HRESULT(STDAPICALLTYPE*)(LPCWSTR, REFIID, PROPVARIANT*, IActivateAudioInterfaceCompletionHandler*, IActivateAudioInterfaceAsyncOperation**);
        HMODULE lib = LoadLibraryW(L"Mmdevapi.dll"); Fn fn = lib ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(lib, "ActivateAudioInterfaceAsync"))) : nullptr; if (!fn) return nullptr;
        Done* h = new Done(); IActivateAudioInterfaceAsyncOperation* op = nullptr; IAudioClient* ac = nullptr;
        if (SUCCEEDED(fn(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &v, h, &op)) && op && WaitForSingleObject(h->ev, 3000) == WAIT_OBJECT_0) {
            HRESULT r = E_FAIL; IUnknown* u = nullptr;
            if (SUCCEEDED(op->GetActivateResult(&r, &u)) && SUCCEEDED(r) && u) u->QueryInterface(__uuidof(IAudioClient), (void**)&ac);
            if (u) u->Release();
        }
        if (op) op->Release();
        h->Release(); return ac;
    }
    wm::engine::VirtualFeed& feed; std::thread watcher; std::atomic<bool> quit{false}; std::atomic<double> rate{0.0}; std::atomic<uint64_t> mask{0};
    std::mutex mu; std::map<int, std::string> wanted; std::vector<std::string> found; std::map<int, std::pair<std::string, std::unique_ptr<Cap>>> caps;
};
#endif
