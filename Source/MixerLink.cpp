#include "MixerLink.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <audiopolicy.h>
 #include <endpointvolume.h>
 #include <mmreg.h>
 #include <tlhelp32.h>
 #include <cstring>
 #include <cwctype>

namespace
{
// One stable session so this process keeps a single mixer entry.
const GUID anchorSessionGuid = { 0xC3A91E47, 0x5B20, 0x4D8E, { 0x9F, 0x16, 0x2A, 0x70, 0x8C, 0x4D, 0x11, 0xE5 } };

struct ProcRow
{
    DWORD pid = 0;
    DWORD parent = 0;
    bool webView = false;
};

template <typename T>
struct ComPtr
{
    T* pointer = nullptr;

    ComPtr() = default;
    ComPtr (const ComPtr& other) : pointer (other.pointer) { if (pointer != nullptr) pointer->AddRef(); }
    ComPtr (ComPtr&& other) noexcept : pointer (other.pointer) { other.pointer = nullptr; }
    ~ComPtr() { release(); }

    ComPtr& operator= (const ComPtr& other)
    {
        if (this != &other)
        {
            if (other.pointer != nullptr)
                other.pointer->AddRef();

            release();
            pointer = other.pointer;
        }

        return *this;
    }

    ComPtr& operator= (ComPtr&& other) noexcept
    {
        if (this != &other)
        {
            release();
            pointer = other.pointer;
            other.pointer = nullptr;
        }

        return *this;
    }

    void release()
    {
        if (pointer != nullptr)
            pointer->Release();

        pointer = nullptr;
    }

    T* operator->() const { return pointer; }
    T& operator*() const { return *pointer; }
    explicit operator bool() const { return pointer != nullptr; }
    T** put() { release(); return &pointer; }
    void** putVoid() { release(); return reinterpret_cast<void**> (&pointer); }
};

struct SessionRef
{
    ComPtr<IAudioSessionControl> control;
    ComPtr<IAudioSessionControl2> control2;
    ComPtr<ISimpleAudioVolume> volume;
    bool active = false;
    bool anchor = false;
    float level = 1.0f;
    bool mute = false;
};

struct ComInit
{
    bool balance = false;

    ComInit()
    {
        const auto hr = CoInitializeEx (nullptr, COINIT_APARTMENTTHREADED);
        balance = hr == S_OK || hr == S_FALSE;
    }

    ~ComInit()
    {
        if (balance)
            CoUninitialize();
    }
};

std::vector<ProcRow> processSnapshot()
{
    std::vector<ProcRow> rows;
    const HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snap == INVALID_HANDLE_VALUE)
        return rows;

    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof (entry);

    if (Process32FirstW (snap, &entry))
    {
        do
        {
            ProcRow row;
            row.pid = entry.th32ProcessID;
            row.parent = entry.th32ParentProcessID;
            row.webView = _wcsicmp (entry.szExeFile, L"msedgewebview2.exe") == 0;
            rows.push_back (row);
        }
        while (Process32NextW (snap, &entry));
    }

    CloseHandle (snap);
    return rows;
}

bool underProcess (DWORD pid, DWORD root, const std::vector<ProcRow>& rows)
{
    if (pid == 0 || pid == root)
        return pid == root;

    DWORD current = pid;

    for (int depth = 0; depth < 8; ++depth)
    {
        const ProcRow* found = nullptr;

        for (const auto& row : rows)
        {
            if (row.pid == current)
            {
                found = &row;
                break;
            }
        }

        if (found == nullptr || found->parent == 0 || found->parent == current)
            return false;

        if (found->parent == root)
            return true;

        current = found->parent;
    }

    return false;
}

bool isWebViewProcess (DWORD pid, const std::vector<ProcRow>& rows)
{
    for (const auto& row : rows)
        if (row.pid == pid)
            return row.webView;

    return false;
}

SessionRef* preferred (std::vector<SessionRef>& list)
{
    SessionRef* fallback = nullptr;
    SessionRef* active = nullptr;

    for (auto& session : list)
    {
        if (session.anchor)
            return &session;

        if (fallback == nullptr)
            fallback = &session;

        if (session.active && active == nullptr)
            active = &session;
    }

    return active != nullptr ? active : fallback;
}

void readLevel (SessionRef& session)
{
    float level = 1.0f;
    BOOL mute = FALSE;

    if (session.volume && SUCCEEDED (session.volume->GetMasterVolume (&level)))
        session.level = juce::jlimit (0.0f, 1.0f, level);

    if (session.volume && SUCCEEDED (session.volume->GetMute (&mute)))
        session.mute = mute != FALSE;
}

void writeLevel (const std::vector<SessionRef>& list, float level, bool mute)
{
    const float clamped = juce::jlimit (0.0f, 1.0f, level);

    for (const auto& session : list)
    {
        if (! session.volume)
            continue;

        if (std::abs (session.level - clamped) > 0.008f)
            session.volume->SetMasterVolume (clamped, nullptr);

        if (session.mute != mute)
            session.volume->SetMute (mute ? TRUE : FALSE, nullptr);
    }
}

void nameOwn (IAudioSessionControl& control)
{
    LPWSTR name = nullptr;

    if (FAILED (control.GetDisplayName (&name)))
        return;

    const bool same = name != nullptr && wcscmp (name, L"Web Sampler") == 0;
    CoTaskMemFree (name);

    if (! same)
        control.SetDisplayName (L"Web Sampler", nullptr);
}

bool hasText (const wchar_t* haystack, const wchar_t* needle)
{
    if (haystack == nullptr || needle == nullptr || needle[0] == L'\0')
        return false;

    for (const wchar_t* at = haystack; *at != L'\0'; ++at)
    {
        const wchar_t* left = at;
        const wchar_t* right = needle;

        while (*right != L'\0' && *left != L'\0' && towupper (*left) == towupper (*right))
        {
            ++left;
            ++right;
        }

        if (*right == L'\0')
            return true;
    }

    return false;
}

bool sameSession (IAudioSessionControl2& control, const std::wstring& sessionText)
{
    LPWSTR id = nullptr;

    if (FAILED (control.GetSessionIdentifier (&id)) || id == nullptr)
        return false;

    std::wstring bare = sessionText;

    if (! bare.empty() && bare.front() == L'{')
        bare.erase (bare.begin());

    if (! bare.empty() && bare.back() == L'}')
        bare.pop_back();

    const bool match = hasText (id, sessionText.c_str()) || hasText (id, bare.c_str());
    CoTaskMemFree (id);
    return match;
}

std::wstring anchorSessionText()
{
    OLECHAR text[64] = {};
    StringFromGUID2 (anchorSessionGuid, text, 64);
    return text;
}
}

struct MixerLink::Anchor
{
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    WAVEFORMATEX* format = nullptr;
    UINT32 bufferFrames = 0;
    std::wstring deviceId;

    ~Anchor()
    {
        if (format != nullptr)
            CoTaskMemFree (format);
    }
};

MixerLink::MixerLink (std::function<bool()> outputBypassesMixerIn, std::function<void()> onFollowChangedIn)
    : juce::Thread ("Mixer link"),
      outputBypassesMixer (std::move (outputBypassesMixerIn)),
      onFollowChanged (std::move (onFollowChangedIn))
{
    bypassCached.store (outputBypassesMixer != nullptr && outputBypassesMixer());
    startTimer (100);
    startThread (juce::Thread::Priority::low);
}

MixerLink::~MixerLink()
{
    stopTimer();
    signalThreadShouldExit();
    notify();
    stopThread (3000);
}

void MixerLink::prepareForOutput (bool bypassesMixer)
{
    anchorSuppressed.store (bypassesMixer);
    bypassCached.store (outputBypassesMixer != nullptr && outputBypassesMixer());

    if (! bypassesMixer || ! isThreadRunning())
        return;

    // The session has to be gone before the driver changes, so wait for a pass to drop it.
    std::unique_lock<std::mutex> lock (passLock);
    const auto wanted = ++passWanted;
    lock.unlock();
    notify();
    lock.lock();
    passDone.wait_for (lock, std::chrono::seconds (2), [this, wanted] { return passFinished >= wanted; });
}

void MixerLink::timerCallback()
{
    bypassCached.store (outputBypassesMixer != nullptr && outputBypassesMixer());

    if (followDirty.exchange (false) && onFollowChanged != nullptr)
        onFollowChanged();
}

void MixerLink::run()
{
    // The anchor's COM objects are made, used, and released on this thread only.
    const ComInit com;

    while (! threadShouldExit())
    {
        juce::uint64 wanted = 0;

        {
            const std::lock_guard<std::mutex> lock (passLock);
            wanted = passWanted;
        }

        link();

        {
            const std::lock_guard<std::mutex> lock (passLock);
            passFinished = juce::jmax (passFinished, wanted);
        }

        passDone.notify_all();
        wait (300);
    }

    releaseAnchor();
}

void MixerLink::releaseAnchor()
{
    if (anchor == nullptr)
        return;

    const ComInit com;

    if (anchor->client)
        anchor->client->Stop();

    anchor.reset();
}

void MixerLink::ensureAnchor()
{
    ComPtr<IMMDeviceEnumerator> enumerator;

    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof (IMMDeviceEnumerator), enumerator.putVoid())))
        return;

    ComPtr<IMMDevice> device;

    if (FAILED (enumerator->GetDefaultAudioEndpoint (eRender, eConsole, device.put())))
        return;

    LPWSTR id = nullptr;

    if (FAILED (device->GetId (&id)) || id == nullptr)
        return;

    const std::wstring deviceId (id);
    CoTaskMemFree (id);

    if (anchor != nullptr && anchor->client && anchor->deviceId == deviceId)
    {
        UINT32 padding = 0;

        if (SUCCEEDED (anchor->client->GetCurrentPadding (&padding)))
        {
            if (! fillAnchor())
                releaseAnchor();

            return;
        }
    }

    releaseAnchor();

    auto created = std::make_unique<Anchor>();
    created->deviceId = deviceId;

    if (FAILED (device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, created->client.putVoid()))
        || ! created->client)
        return;

    if (FAILED (created->client->GetMixFormat (&created->format)) || created->format == nullptr)
        return;

    HRESULT opened = created->client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                                                  0,
                                                  10000000,
                                                  0,
                                                  created->format,
                                                  &anchorSessionGuid);

    if (FAILED (opened))
    {
        created->client.release();

        if (FAILED (device->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, created->client.putVoid()))
            || ! created->client)
            return;

        opened = created->client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                                              0,
                                              0,
                                              0,
                                              created->format,
                                              &anchorSessionGuid);
    }

    if (FAILED (opened))
        return;

    if (FAILED (created->client->GetBufferSize (&created->bufferFrames)) || created->bufferFrames == 0)
        return;

    if (FAILED (created->client->GetService (__uuidof (IAudioRenderClient), created->render.putVoid()))
        || ! created->render)
        return;

    ComPtr<IAudioSessionControl> control;

    if (SUCCEEDED (created->client->GetService (__uuidof (IAudioSessionControl), control.putVoid())) && control)
        control->SetDisplayName (L"Web Sampler", nullptr);

    anchor = std::move (created);

    if (anchor == nullptr || ! anchor->client || FAILED (anchor->client->Start()))
    {
        releaseAnchor();
        return;
    }

    if (! fillAnchor())
        releaseAnchor();
}

bool MixerLink::fillAnchor()
{
    if (anchor == nullptr || ! anchor->client || ! anchor->render || anchor->format == nullptr)
        return false;

    if (anchor->format->nBlockAlign <= 0 || anchor->bufferFrames == 0)
        return false;

    UINT32 padding = 0;

    if (FAILED (anchor->client->GetCurrentPadding (&padding)))
        return false;

    if (padding >= anchor->bufferFrames)
        return true;

    const UINT32 frames = anchor->bufferFrames - padding;
    BYTE* data = nullptr;

    if (FAILED (anchor->render->GetBuffer (frames, &data)) || data == nullptr)
        return false;

    std::memset (data, 0, (size_t) frames * (size_t) anchor->format->nBlockAlign);
    return SUCCEEDED (anchor->render->ReleaseBuffer (frames, 0));
}

void MixerLink::link()
{
    const ComInit com;

    // Exclusive is the only clip mode that needs this session gone. ASIO is a
    // different device, and the mixer entry has to stay on the Windows output.
    if (anchorSuppressed)
        releaseAnchor();
    else
    {
        ensureAnchor();
    }

    const DWORD self = GetCurrentProcessId();
    const auto processes = processSnapshot();
    const auto sessionText = anchorSessionText();

    ComPtr<IMMDeviceEnumerator> enumerator;

    if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  __uuidof (IMMDeviceEnumerator), enumerator.putVoid())))
        return;

    {
        // The slider position is tapered, so read the level in dB and convert it to gain.
        float outputGain = 1.0f;

        if (bypassCached.load())
        {
            ComPtr<IMMDevice> pageDevice;
            ComPtr<IAudioEndpointVolume> volume;
            float db = 0.0f;
            BOOL mute = FALSE;

            if (SUCCEEDED (enumerator->GetDefaultAudioEndpoint (eRender, eConsole, pageDevice.put()))
                && SUCCEEDED (pageDevice->Activate (__uuidof (IAudioEndpointVolume), CLSCTX_ALL, nullptr, volume.putVoid()))
                && SUCCEEDED (volume->GetMasterVolumeLevel (&db)))
            {
                volume->GetMute (&mute);
                outputGain = mute ? 0.0f : juce::jlimit (0.0f, 1.0f, juce::Decibels::decibelsToGain (db, -96.0f));
            }
        }

        if (std::abs (endpoint.load() - outputGain) > 0.002f)
        {
            endpoint.store (outputGain);

            followDirty.store (true);
        }
    }

    ComPtr<IMMDeviceCollection> devices;

    if (FAILED (enumerator->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, devices.put())))
        return;

    UINT count = 0;
    devices->GetCount (&count);

    std::vector<SessionRef> ours;
    std::vector<SessionRef> web;

    for (UINT deviceIndex = 0; deviceIndex < count; ++deviceIndex)
    {
        ComPtr<IMMDevice> device;

        if (FAILED (devices->Item (deviceIndex, device.put())))
            continue;

        ComPtr<IAudioSessionManager2> manager;

        if (FAILED (device->Activate (__uuidof (IAudioSessionManager2), CLSCTX_ALL, nullptr, manager.putVoid())))
            continue;

        ComPtr<IAudioSessionEnumerator> sessions;

        if (FAILED (manager->GetSessionEnumerator (sessions.put())))
            continue;

        int sessionCount = 0;
        sessions->GetCount (&sessionCount);

        for (int sessionIndex = 0; sessionIndex < sessionCount; ++sessionIndex)
        {
            SessionRef session;

            if (FAILED (sessions->GetSession (sessionIndex, session.control.put())) || ! session.control)
                continue;

            if (FAILED (session.control->QueryInterface (__uuidof (IAudioSessionControl2), session.control2.putVoid()))
                || ! session.control2)
                continue;

            if (session.control2->IsSystemSoundsSession() == S_OK)
                continue;

            DWORD pid = 0;

            if (FAILED (session.control2->GetProcessId (&pid)) || pid == 0)
                continue;

            const bool own = pid == self;
            const bool page = ! own && isWebViewProcess (pid, processes) && underProcess (pid, self, processes);

            if (! own && ! page)
                continue;

            AudioSessionState state = AudioSessionStateInactive;

            if (FAILED (session.control->GetState (&state)) || state == AudioSessionStateExpired)
                continue;

            session.active = state == AudioSessionStateActive;
            session.anchor = own && sameSession (*session.control2, sessionText);
            session.control->QueryInterface (__uuidof (ISimpleAudioVolume), session.volume.putVoid());
            readLevel (session);

            // Name only this process. Renaming or grouping the page session
            // takes Microsoft Edge WebView2 off the Windows 11 mixer, and this
            // process then has nothing to show until a clip is playing.
            if (own)
                nameOwn (*session.control);

            if (own)
                ours.push_back (std::move (session));
            else
                web.push_back (std::move (session));
        }
    }

    auto* webSession = preferred (web);
    auto* ourSession = preferred (ours);
    const bool clipBypass = bypassCached.load();

    if (webSession == nullptr || ourSession == nullptr)
    {
        haveBaseline = false;
        float target = 1.0f;

        if (clipBypass && ourSession != nullptr)
            target = ourSession->mute ? 0.0f : ourSession->level;
        else if (clipBypass && webSession != nullptr)
            target = webSession->mute ? 0.0f : webSession->level;

        if (std::abs (scale.load() - target) > 0.005f)
        {
            scale.store (target);

            followDirty.store (true);
        }

        return;
    }

    const float webLevel = webSession->level;
    const bool webMute = webSession->mute;
    const float ourLevel = ourSession->level;
    const bool ourMute = ourSession->mute;
    float target = ourLevel;
    bool targetMute = ourMute;

    if (! haveBaseline)
    {
        // A fresh app session is full scale. Keep a page level the user already set.
        const bool oursDefault = std::abs (ourLevel - 1.0f) <= 0.008f && ! ourMute;
        const bool differs = std::abs (webLevel - ourLevel) > 0.008f || webMute != ourMute;

        if (oursDefault && differs)
        {
            target = webLevel;
            targetMute = webMute;
        }
    }
    else
    {
        const bool webMoved = std::abs (webLevel - lastWeb) > 0.008f || webMute != lastWebMute;
        const bool oursMoved = std::abs (ourLevel - lastOurs) > 0.008f || ourMute != lastOursMute;

        if (webMoved && ! oursMoved)
        {
            target = webLevel;
            targetMute = webMute;
        }
        else if (webMoved && oursMoved
                 && std::abs (webLevel - lastWeb) >= std::abs (ourLevel - lastOurs))
        {
            target = webLevel;
            targetMute = webMute;
        }
    }

    writeLevel (ours, target, targetMute);
    writeLevel (web, target, targetMute);

    if (auto* again = preferred (ours))
        readLevel (*again);

    if (auto* again = preferred (web))
        readLevel (*again);

    if (auto* again = preferred (ours))
    {
        lastOurs = again->level;
        lastOursMute = again->mute;
    }

    if (auto* again = preferred (web))
    {
        lastWeb = again->level;
        lastWebMute = again->mute;
    }

    haveBaseline = true;
    const float heard = targetMute ? 0.0f : target;
    const float scaleTarget = clipBypass ? heard : 1.0f;

    if (std::abs (scale.load() - scaleTarget) > 0.005f)
    {
        scale.store (scaleTarget);

        followDirty.store (true);
    }
}
#else
struct MixerLink::Anchor {};

MixerLink::MixerLink (std::function<bool()>, std::function<void()>) : juce::Thread ("Mixer link") {}
MixerLink::~MixerLink() = default;
void MixerLink::prepareForOutput (bool) {}
void MixerLink::timerCallback() {}
void MixerLink::run() {}
void MixerLink::link() {}
void MixerLink::releaseAnchor() {}
void MixerLink::ensureAnchor() {}
bool MixerLink::fillAnchor() { return false; }
#endif
