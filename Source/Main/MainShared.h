#pragma once

// What the MainComponent files share: the includes, and the helpers and classes
// more than one of them uses. Each Source/Main/*.cpp file includes this first.
// Helpers are inline here so each file can have them; they sit in MainHelpers.

#include "../TempoClock.h"
#include "../MainComponent.h"
#include "../Accents.h"
#include "../ColorsPanel.h"
#include "../AppLog.h"
#include "../MixerLink.h"
#include "BugIcons.h"
#include "../CaptureScript.h"
#include "../Exporter.h"
#include "../FileTags.h"
#include "../HandCursors.h"
#include "../UpdateCheck.h"
#include "../PortableLayout.h"
#include "../third_party/dywapitchtrack/dywapitchtrack.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <string>
#include <thread>

namespace MainHelpers {}
using namespace MainHelpers;

namespace MainHelpers
{
// Goes up each time Stop beside the loading bar is pressed. A link download
// started before that is killed, and its result is dropped.
inline std::atomic<int> grabCancelCount { 0 };

} // namespace MainHelpers

#if JUCE_WINDOWS
 #include <windows.h>
 #include <mmdeviceapi.h>
 #include <audioclient.h>
 #include <mmreg.h>
 #include <functiondiscoverykeys_devpkey.h>
 #include <propsys.h>
 #include <audioclientactivationparams.h>
 #include <tlhelp32.h>
 #pragma comment (lib, "Mmdevapi.lib")
#else
 #include <sys/stat.h>
#endif

#if JUCE_WINDOWS
namespace MainHelpers
{
inline const int desktopAudioItemId = 1000;
inline const char* desktopAudioLabel = "Desktop Audio";
inline const int resampleItemId = 1002;
inline const char* resampleLabel = "Resample";
inline const int browserItemId = 1003;
inline const char* browserInputLabel = "Browser";

inline bool isBrowserInput (const juce::String& name)
{
    return name == browserInputLabel;
}

// Browser records like Desktop Audio, but only the built-in browser's sound.
inline bool isDesktopAudio (const juce::String& name)
{
    return name == desktopAudioLabel || isBrowserInput (name);
}

// The built-in browser's own process: msedgewebview2.exe started by this app.
// Its sound, and that of the processes it starts, is what Browser records.
inline DWORD browserProcessId()
{
    const DWORD self = GetCurrentProcessId();
    DWORD found = 0;
    const HANDLE snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;

    PROCESSENTRY32W entry {};
    entry.dwSize = sizeof (entry);

    for (BOOL more = Process32FirstW (snapshot, &entry); more && found == 0; more = Process32NextW (snapshot, &entry))
        if (entry.th32ParentProcessID == self && _wcsicmp (entry.szExeFile, L"msedgewebview2.exe") == 0)
            found = entry.th32ProcessID;

    CloseHandle (snapshot);
    return found;
}

// Waits for Windows to hand over the audio client for one program's sound.
class ProcessLoopbackActivation : public IActivateAudioInterfaceCompletionHandler,
                                  public IAgileObject
{
public:
    ProcessLoopbackActivation() : done (CreateEventW (nullptr, TRUE, FALSE, nullptr)) {}

    ~ProcessLoopbackActivation()
    {
        if (client != nullptr)
            client->Release();

        if (done != nullptr)
            CloseHandle (done);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface (REFIID id, void** out) override
    {
        if (out == nullptr)
            return E_POINTER;

        if (id == __uuidof (IUnknown) || id == __uuidof (IActivateAudioInterfaceCompletionHandler))
            *out = static_cast<IActivateAudioInterfaceCompletionHandler*> (this);
        else if (id == __uuidof (IAgileObject))
            *out = static_cast<IAgileObject*> (this);
        else
        {
            *out = nullptr;
            return E_NOINTERFACE;
        }

        AddRef();
        return S_OK;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return (ULONG) InterlockedIncrement (&refs); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const auto left = InterlockedDecrement (&refs);

        if (left == 0)
            delete this;

        return (ULONG) left;
    }

    HRESULT STDMETHODCALLTYPE ActivateCompleted (IActivateAudioInterfaceAsyncOperation* operation) override
    {
        HRESULT outcome = E_FAIL;
        IUnknown* made = nullptr;

        if (operation != nullptr && SUCCEEDED (operation->GetActivateResult (&outcome, &made)) && SUCCEEDED (outcome) && made != nullptr)
            made->QueryInterface (__uuidof (IAudioClient), (void**) &client);

        if (made != nullptr)
            made->Release();

        SetEvent (done);
        return S_OK;
    }

    // The client for the program's sound, or nullptr. The caller owns what it gets.
    IAudioClient* activate (DWORD processId)
    {
        AUDIOCLIENT_ACTIVATION_PARAMS params {};
        params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
        params.ProcessLoopbackParams.TargetProcessId = processId;
        params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
        PROPVARIANT value {};
        value.vt = VT_BLOB;
        value.blob.cbSize = sizeof (params);
        value.blob.pBlobData = reinterpret_cast<BYTE*> (&params);
        IActivateAudioInterfaceAsyncOperation* operation = nullptr;

        if (done == nullptr
            || FAILED (ActivateAudioInterfaceAsync (VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof (IAudioClient),
                                                    &value, this, &operation)))
            return nullptr;

        const bool finished = WaitForSingleObject (done, 3000) == WAIT_OBJECT_0;

        if (operation != nullptr)
            operation->Release();

        if (! finished)
            return nullptr;

        auto* taken = client;
        client = nullptr;
        return taken;
    }

private:
    volatile LONG refs = 1;
    HANDLE done = nullptr;
    IAudioClient* client = nullptr;
};

inline bool isResample (const juce::String& name)
{
    return name == resampleLabel;
}

inline bool isHardwareLoopback (const juce::String& name)
{
    return name.containsIgnoreCase ("loopback");
}

inline juce::String renderHintForInput (const juce::String& name)
{
    const int open = name.lastIndexOfChar ('(');
    const int close = name.lastIndexOfChar (')');

    if (open >= 0 && close > open + 1)
        return name.substring (open + 1, close).trim();

    return {};
}

inline const int desktopMixItemId = 1001;
inline const char* desktopMixLabel = "Desktop audio";
inline const char* desktopMixSuffix = " + Desktop";

inline juce::String inputDeviceName (const juce::String& text)
{
    const juce::String suffix (desktopMixSuffix);

    if (text.endsWith (suffix))
        return text.dropLastCharacters (suffix.length());

    return text;
}

inline bool canMixDesktop (const juce::String& name)
{
    return name.isNotEmpty()
        && ! isDesktopAudio (name)
        && ! isHardwareLoopback (name)
        && ! isResample (name);
}

// The metronome is added on the app's output. Endpoint loopback of that same
// Windows device hears it. This keeps a copy of the click and, once the delay
// is known, takes that copy back out of the captured mix.
struct MetronomeWriter
{
    bool active = false;
    int64_t pos = 0;
};

struct MetronomeFeed
{
    static constexpr int cap = 1 << 18;
    static constexpr int mask = cap - 1;

    std::atomic<bool> armed { false };
    std::atomic<bool> playing { false };
    std::atomic<int> epoch { 0 };
    std::atomic<int> epochStamp { -1 };
    std::atomic<int64_t> written { 0 };
    std::atomic<double> rate { 0.0 };
    std::atomic<uint32_t> clickSerial { 0 };
    std::atomic<int64_t> clickEnd { 0 };
    std::atomic<int> clickFrames { 0 };
    int seenEpoch = -1;
    int64_t pos = 0;
    float ring[cap] {};
};

inline MetronomeFeed metronomeFeed;

inline void metronomeFeedArm()
{
    metronomeFeed.armed.store (false);
    metronomeFeed.epoch.fetch_add (1);
    metronomeFeed.written.store (0);
    metronomeFeed.clickSerial.store (0);
    metronomeFeed.armed.store (true);
}

inline void metronomeFeedDisarm()
{
    metronomeFeed.armed.store (false);
}

inline MetronomeWriter metronomeFeedBegin (double rate, bool playing)
{
    metronomeFeed.playing.store (playing);

    MetronomeWriter writer;

    if (! metronomeFeed.armed.load())
        return writer;

    if (rate > 0.0)
        metronomeFeed.rate.store (rate);

    const int epoch = metronomeFeed.epoch.load();

    if (epoch != metronomeFeed.seenEpoch)
    {
        metronomeFeed.seenEpoch = epoch;
        metronomeFeed.pos = 0;
    }

    writer.active = true;
    writer.pos = metronomeFeed.pos;
    return writer;
}

inline void metronomeFeedStore (MetronomeWriter& writer, float sample)
{
    if (! writer.active)
        return;

    metronomeFeed.ring[(size_t) (writer.pos & MetronomeFeed::mask)] = sample;
    ++writer.pos;
}

inline void metronomeFeedFinish (MetronomeWriter& writer, int endedClickFrames)
{
    if (! writer.active)
        return;

    const int epoch = metronomeFeed.epoch.load();

    if (epoch != metronomeFeed.seenEpoch)
    {
        metronomeFeed.seenEpoch = epoch;
        metronomeFeed.pos = 0;
        metronomeFeed.epochStamp.store (epoch);
        metronomeFeed.written.store (0);
        return;
    }

    metronomeFeed.pos = writer.pos;
    metronomeFeed.epochStamp.store (epoch);
    metronomeFeed.written.store (writer.pos);

    if (endedClickFrames > 0)
    {
        metronomeFeed.clickFrames.store (endedClickFrames);
        metronomeFeed.clickEnd.store (writer.pos);
        metronomeFeed.clickSerial.fetch_add (1);
    }
}

inline float metronomeFeedRead (double index)
{
    if (index < 1.0)
        return 0.0f;

    const auto written = metronomeFeed.written.load();

    if (index + 1.0 >= (double) written || index < (double) written - MetronomeFeed::cap)
        return 0.0f;

    const auto i = (int64_t) index;
    const float frac = (float) (index - (double) i);
    const float a = metronomeFeed.ring[(size_t) (i & MetronomeFeed::mask)];
    const float b = metronomeFeed.ring[(size_t) ((i + 1) & MetronomeFeed::mask)];
    return a + (b - a) * frac;
}

struct MetronomeScore
{
    float corr = 0.0f;
    float gainL = 0.0f;
    float gainR = 0.0f;
    double delay = 0.0;
};

inline MetronomeScore metronomeSearch (int64_t clickStart, int frames, int delayMin, int delayMax, int step,
                                 const float* loopL, const float* loopR, int64_t loopPos)
{
    MetronomeScore best;
    constexpr int cap = MetronomeFeed::cap;
    constexpr int mask = MetronomeFeed::mask;
    const auto written = metronomeFeed.written.load();

    if (frames < 16 || clickStart < 0 || clickStart + frames > written || clickStart < written - cap)
        return best;

    for (int delay = delayMin; delay <= delayMax; delay += juce::jmax (1, step))
    {
        const int64_t loopAt = clickStart - (int64_t) delay;

        if (loopAt < 0 || loopAt + frames > loopPos || loopAt < loopPos - cap)
            continue;

        double tt = 0.0, tl = 0.0, tr = 0.0, ll = 0.0;

        for (int i = 0; i < frames; ++i)
        {
            const float t = metronomeFeed.ring[(size_t) ((clickStart + i) & mask)];
            const auto li = (size_t) ((loopAt + i) & mask);
            const float l = loopL[li];
            const float r = loopR[li];
            tt += (double) t * t;
            tl += (double) t * l;
            tr += (double) t * r;
            ll += (double) l * l;
        }

        if (tt < 1.0e-6 || ll < 1.0e-8)
            continue;

        const float corr = (float) (tl / std::sqrt (tt * ll));

        if (corr > best.corr)
        {
            best.corr = corr;
            best.gainL = (float) (tl / tt);
            best.gainR = (float) (tr / tt);
            best.delay = (double) delay;
        }
    }

    if (best.corr <= 0.0f)
        return best;

    const int center = (int) std::llround (best.delay);

    for (int delay = center - 1; delay <= center + 1; ++delay)
    {
        const int64_t loopAt = clickStart - (int64_t) delay;

        if (loopAt < 0 || loopAt + frames > loopPos || loopAt < loopPos - cap)
            continue;

        double tt = 0.0, tl = 0.0, tr = 0.0, ll = 0.0;

        for (int i = 0; i < frames; ++i)
        {
            const float t = metronomeFeed.ring[(size_t) ((clickStart + i) & mask)];
            const auto li = (size_t) ((loopAt + i) & mask);
            const float l = loopL[li];
            const float r = loopR[li];
            tt += (double) t * t;
            tl += (double) t * l;
            tr += (double) t * r;
            ll += (double) l * l;
        }

        if (tt < 1.0e-6 || ll < 1.0e-8)
            continue;

        const float corr = (float) (tl / std::sqrt (tt * ll));

        if (corr > best.corr)
        {
            best.corr = corr;
            best.gainL = (float) (tl / tt);
            best.gainR = (float) (tr / tt);
            best.delay = (double) delay;
        }
    }

    return best;
}

struct MetronomeCancel
{
    static constexpr int cap = MetronomeFeed::cap;
    static constexpr int mask = MetronomeFeed::mask;

    std::vector<float> loopL, loopR;
    int64_t loopPos = 0;
    int64_t pushed = 0;
    bool live = false;
    bool locked = false;
    bool gaveUp = false;
    int misses = 0;
    uint32_t seenClick = 0;
    double delay = 0.0;
    float gainL = 0.0f;
    float gainR = 0.0f;

    void prepare()
    {
        loopL.assign ((size_t) cap, 0.0f);
        loopR.assign ((size_t) cap, 0.0f);
        loopPos = 0;
        pushed = 0;
        live = false;
        locked = false;
        gaveUp = false;
        misses = 0;
        seenClick = 0;
        delay = 0.0;
        gainL = 0.0f;
        gainR = 0.0f;
    }

    void append (const float* inL, const float* inR, int frames)
    {
        for (int i = 0; i < frames; ++i)
        {
            loopL[(size_t) (loopPos & mask)] = inL[i];
            loopR[(size_t) (loopPos & mask)] = inR != nullptr ? inR[i] : inL[i];
            ++loopPos;
        }
    }

    void emit (int64_t until, std::vector<float>& readyL, std::vector<float>& readyR)
    {
        if (until < pushed)
            until = pushed;

        if (until > loopPos)
            until = loopPos;

        const auto count = (size_t) (until - pushed);

        if (count == 0)
            return;

        const auto baseL = readyL.size();
        readyL.resize (baseL + count);
        readyR.resize (baseL + count);

        for (int64_t i = pushed; i < until; ++i)
        {
            float l = loopL[(size_t) (i & mask)];
            float r = loopR[(size_t) (i & mask)];

            if (locked)
            {
                const float click = metronomeFeedRead ((double) i + delay);
                l -= gainL * click;
                r -= gainR * click;
            }

            const auto out = baseL + (size_t) (i - pushed);
            readyL[out] = l;
            readyR[out] = r;
        }

        pushed = until;
    }

    bool clickReady (int64_t start, int frames, double loopRate) const
    {
        const int delayMin = - (int) std::llround (loopRate * 0.20);
        return loopPos >= start - (int64_t) delayMin + frames;
    }

    void follow (double loopRate)
    {
        if (gaveUp || ! metronomeFeed.playing.load())
            return;

        const auto serial = metronomeFeed.clickSerial.load();

        if (serial == 0 || serial == seenClick)
            return;

        const int frames = metronomeFeed.clickFrames.load();
        const auto end = metronomeFeed.clickEnd.load();

        if (frames < 16 || end < frames || ! clickReady (end - frames, frames, loopRate))
            return;

        const auto start = end - frames;
        MetronomeScore found;

        if (! locked)
        {
            const int delayMin = - (int) std::llround (loopRate * 0.20);
            const int delayMax = (int) std::llround (loopRate * 0.70);
            found = metronomeSearch (start, frames, delayMin, delayMax, 2, loopL.data(), loopR.data(), loopPos);
            seenClick = serial;

            if (found.corr >= 0.45f && found.gainL > 0.03f)
            {
                locked = true;
                delay = found.delay;
                gainL = found.gainL;
                gainR = found.gainR > 0.0f ? found.gainR : found.gainL;
                misses = 0;
            }
            else if (++misses >= 2)
            {
                gaveUp = true;
            }

            return;
        }

        const int center = (int) std::llround (delay);
        found = metronomeSearch (start, frames, center - 8, center + 8, 1, loopL.data(), loopR.data(), loopPos);
        seenClick = serial;

        if (found.corr >= 0.40f && found.gainL > 0.03f)
        {
            delay = found.delay;
            gainL = found.gainL;
            gainR = found.gainR > 0.0f ? found.gainR : gainL;
            misses = 0;
        }
        else if (++misses >= 3)
        {
            locked = false;
            gaveUp = true;
        }
    }

    void take (const float* inL, const float* inR, int frames, double loopRate,
               std::vector<float>& readyL, std::vector<float>& readyR)
    {
        readyL.clear();
        readyR.clear();

        if (inL == nullptr || frames <= 0)
            return;

        const int epoch = metronomeFeed.epoch.load();
        const int stamp = metronomeFeed.epochStamp.load();
        const double outRate = metronomeFeed.rate.load();

        if (! live)
        {
            const bool rateKnown = outRate > 0.0;
            const bool rateMatches = rateKnown && std::abs (outRate - loopRate) <= 1.0;

            if (stamp == epoch && metronomeFeed.written.load() > 0 && rateMatches)
            {
                live = true;
            }
            else
            {
                if (rateKnown && ! rateMatches)
                    gaveUp = true;

                readyL.assign (inL, inL + frames);
                readyR.assign (inR != nullptr ? inR : inL, (inR != nullptr ? inR : inL) + frames);
                return;
            }
        }

        if (outRate > 0.0 && std::abs (outRate - loopRate) > 1.0)
            gaveUp = true;

        append (inL, inR, frames);

        if (! gaveUp)
            follow (loopRate);

        int64_t emitUntil = loopPos;

        if (! gaveUp && ! locked && metronomeFeed.playing.load())
        {
            const auto hold = (int64_t) std::llround (loopRate * 0.95);
            emitUntil = loopPos - hold;

            if (emitUntil < pushed)
                emitUntil = pushed;
        }
        else if (locked && ! gaveUp)
        {
            const auto written = metronomeFeed.written.load();
            const auto limit = (int64_t) std::floor ((double) written - 1.0 - delay);
            emitUntil = juce::jmin (loopPos, limit);

            if (emitUntil < pushed)
                emitUntil = pushed;
        }

        emit (emitUntil, readyL, readyR);
    }
};

}

class DesktopLoopback : private juce::Thread
{
public:
    DesktopLoopback() : juce::Thread ("Desktop Audio") {}

    ~DesktopLoopback() override
    {
        stopCapture();
    }

    // processIdIn other than 0 records that program and the ones it starts (the
    // browser) instead of everything a playback device plays.
    bool startCapture (MainComponent::InputTap& destination, double& rateOut, int& channelsOut,
                       juce::String& error, const juce::String& hint, const juce::String& metronomeDevice,
                       bool sideChainIn, DWORD processIdIn = 0)
    {
        stopCapture();
        tap = &destination;
        sideChain = sideChainIn;
        processId = processIdIn;
        endpointHint = hint;
        metronomeOutputName = metronomeDevice;
        fail.clear();
        opened.reset();
        state.store (0);
        startThread();

        if (! opened.wait (4000) || state.load() != 1)
        {
            error = fail.isNotEmpty() ? fail : (processId != 0 ? "Could not record the browser" : "Could not open Desktop Audio");
            stopCapture();
            return false;
        }

        rateOut = rate;
        channelsOut = channels;
        return true;
    }

    void stopCapture()
    {
        metronomeFeedDisarm();
        signalThreadShouldExit();
        stopThread (2000);
        tap = nullptr;
    }

    void run() override
    {
        const HRESULT com = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
        const bool uninit = SUCCEEDED (com);
        struct ComRelease
        {
            IUnknown* pointer = nullptr;
            ~ComRelease() { if (pointer != nullptr) pointer->Release(); }
        };

        ComRelease enumerator;
        ComRelease device;
        ComRelease clientHolder;
        ComRelease captureHolder;
        WAVEFORMATEX* format = nullptr;

        auto failWith = [&] (const juce::String& text)
        {
            fail = text;
            state.store (2);
            opened.signal();

            if (format != nullptr)
                CoTaskMemFree (format);

            if (uninit)
                CoUninitialize();
        };

        if (processId != 0)
        {
            runProcess (failWith, uninit);
            return;
        }

        if (FAILED (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof (IMMDeviceEnumerator), (void**) &enumerator.pointer))
            || enumerator.pointer == nullptr)
        {
            failWith ("Could not open Desktop Audio");
            return;
        }

        auto* devices = static_cast<IMMDeviceEnumerator*> (enumerator.pointer);

        if (endpointHint.isNotEmpty())
        {
            IMMDeviceCollection* collection = nullptr;

            if (SUCCEEDED (devices->EnumAudioEndpoints (eRender, DEVICE_STATE_ACTIVE, &collection))
                && collection != nullptr)
            {
                UINT count = 0;
                collection->GetCount (&count);

                for (UINT index = 0; index < count && device.pointer == nullptr; ++index)
                {
                    IMMDevice* item = nullptr;

                    if (FAILED (collection->Item (index, &item)) || item == nullptr)
                        continue;

                    IPropertyStore* store = nullptr;
                    juce::String friendly;

                    if (SUCCEEDED (item->OpenPropertyStore (STGM_READ, &store)) && store != nullptr)
                    {
                        PROPVARIANT value;
                        PropVariantInit (&value);

                        if (SUCCEEDED (store->GetValue (PKEY_Device_FriendlyName, &value))
                            && value.vt == VT_LPWSTR && value.pwszVal != nullptr)
                            friendly = juce::String (value.pwszVal);

                        PropVariantClear (&value);
                        store->Release();
                    }

                    if (friendly.containsIgnoreCase (endpointHint))
                        device.pointer = item;
                    else
                        item->Release();
                }

                collection->Release();
            }
        }

        if (device.pointer == nullptr
            && (FAILED (devices->GetDefaultAudioEndpoint (eRender, eConsole, (IMMDevice**) &device.pointer))
                || device.pointer == nullptr))
        {
            failWith ("Desktop Audio needs a Windows playback device");
            return;
        }

        auto* endpoint = static_cast<IMMDevice*> (device.pointer);

        if (FAILED (endpoint->Activate (__uuidof (IAudioClient), CLSCTX_ALL, nullptr, (void**) &clientHolder.pointer))
            || clientHolder.pointer == nullptr)
        {
            failWith ("Could not open Desktop Audio");
            return;
        }

        auto* client = static_cast<IAudioClient*> (clientHolder.pointer);

        if (FAILED (client->GetMixFormat (&format)) || format == nullptr)
        {
            failWith ("Could not read the Desktop Audio format");
            return;
        }

        auto bits = (int) format->wBitsPerSample;
        auto floating = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;

        if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
        {
            auto* extended = reinterpret_cast<WAVEFORMATEXTENSIBLE*> (format);
            bits = extended->Samples.wValidBitsPerSample > 0 ? (int) extended->Samples.wValidBitsPerSample : bits;
            floating = extended->SubFormat.Data1 == 3;
        }

        const int deviceChannels = juce::jlimit (1, 8, (int) format->nChannels);
        const int used = juce::jmin (2, deviceChannels);
        rate = (double) format->nSamplesPerSec;
        channels = used;

        if (rate <= 0.0 || (bits != 32 && bits != 16) || format->nBlockAlign <= 0)
        {
            failWith ("Desktop Audio is using a format " + appTitle() + " cannot read");
            return;
        }

        if (FAILED (client->Initialize (AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                        0, 0, format, nullptr)))
        {
            failWith ("Could not open Desktop Audio");
            return;
        }

        if (FAILED (client->GetService (__uuidof (IAudioCaptureClient), (void**) &captureHolder.pointer))
            || captureHolder.pointer == nullptr
            || FAILED (client->Start()))
        {
            failWith ("Could not open Desktop Audio");
            return;
        }

        auto* capture = static_cast<IAudioCaptureClient*> (captureHolder.pointer);

        if (tap != nullptr && ! sideChain)
            tap->channels.store (used);

        if (tap != nullptr)
            tap->desktopRate.store (rate);

        juce::String openedName;
        IPropertyStore* nameStore = nullptr;

        if (SUCCEEDED (endpoint->OpenPropertyStore (STGM_READ, &nameStore)) && nameStore != nullptr)
        {
            PROPVARIANT value;
            PropVariantInit (&value);

            if (SUCCEEDED (nameStore->GetValue (PKEY_Device_FriendlyName, &value))
                && value.vt == VT_LPWSTR && value.pwszVal != nullptr)
                openedName = juce::String (value.pwszVal);

            PropVariantClear (&value);
            nameStore->Release();
        }

        // Same Windows device the click is playing on. Loopback would record it.
        const bool cancelling = metronomeOutputName.isNotEmpty()
                             && openedName.isNotEmpty()
                             && openedName.equalsIgnoreCase (metronomeOutputName);
        MetronomeCancel cancel;
        std::vector<float> readyL, readyR;

        if (cancelling)
        {
            metronomeFeedArm();
            cancel.prepare();
        }

        struct DisarmClick
        {
            bool on = false;
            ~DisarmClick() { if (on) metronomeFeedDisarm(); }
        } disarm { cancelling };

        state.store (1);
        opened.signal();

        std::vector<float> left;
        std::vector<float> right;

        while (! threadShouldExit())
        {
            UINT32 packet = 0;

            if (FAILED (capture->GetNextPacketSize (&packet)) || packet == 0)
            {
                juce::Thread::sleep (4);
                continue;
            }

            BYTE* data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;

            if (FAILED (capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr)))
                continue;

            left.resize (frames);
            right.resize (used > 1 ? frames : 0);
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;

            for (UINT32 frame = 0; frame < frames; ++frame)
            {
                for (int channel = 0; channel < used; ++channel)
                {
                    float sample = 0.0f;

                    if (! silent)
                    {
                        const int index = (int) frame * deviceChannels + channel;

                        if (floating)
                            sample = reinterpret_cast<const float*> (data)[index];
                        else if (bits == 16)
                            sample = (float) reinterpret_cast<const int16_t*> (data)[index] / 32768.0f;
                        else
                            sample = (float) (reinterpret_cast<const int32_t*> (data)[index] / 2147483648.0);
                    }

                    (channel == 0 ? left : right)[(size_t) frame] = sample;
                }
            }

            capture->ReleaseBuffer (frames);

            if (tap != nullptr && frames > 0)
            {
                if (cancelling)
                {
                    cancel.take (left.data(), used > 1 ? right.data() : nullptr, (int) frames, rate,
                                 readyL, readyR);

                    if (! readyL.empty())
                    {
                        const float* pointers[2] = { readyL.data(), used > 1 ? readyR.data() : nullptr };
                        if (sideChain)
                            tap->pushDesktop (pointers, used, (int) readyL.size());
                        else
                            tap->pushDesktopInput (pointers, used, (int) readyL.size());
                    }
                }
                else
                {
                    const float* pointers[2] = { left.data(), used > 1 ? right.data() : nullptr };
                    if (sideChain)
                        tap->pushDesktop (pointers, used, (int) frames);
                    else
                        tap->pushDesktopInput (pointers, used, (int) frames);
                }
            }
        }

        client->Stop();
        CoTaskMemFree (format);

        if (uninit)
            CoUninitialize();
    }

private:
    // The Browser input: one program's sound at 48 kHz stereo float, read when
    // Windows signals a packet. The click is not in the browser, so nothing is cancelled.
    template <typename FailWith>
    void runProcess (FailWith& failWith, bool uninit)
    {
        auto* activation = new ProcessLoopbackActivation();
        IAudioClient* client = activation->activate (processId);
        activation->Release();

        if (client == nullptr)
        {
            failWith ("Browser recording needs Windows 10 version 2004 or later");
            return;
        }

        WAVEFORMATEX format {};
        format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
        format.nChannels = 2;
        format.nSamplesPerSec = 48000;
        format.wBitsPerSample = 32;
        format.nBlockAlign = (WORD) (format.nChannels * format.wBitsPerSample / 8);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        const HANDLE packets = CreateEventW (nullptr, FALSE, FALSE, nullptr);
        IAudioCaptureClient* capture = nullptr;

        const auto release = [&]
        {
            if (capture != nullptr)
                capture->Release();

            client->Release();

            if (packets != nullptr)
                CloseHandle (packets);
        };

        if (packets == nullptr
            || FAILED (client->Initialize (AUDCLNT_SHAREMODE_SHARED,
                                           AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
                                           200000, 0, &format, nullptr))
            || FAILED (client->SetEventHandle (packets))
            || FAILED (client->GetService (__uuidof (IAudioCaptureClient), (void**) &capture))
            || capture == nullptr
            || FAILED (client->Start()))
        {
            release();
            failWith ("Could not record the browser");
            return;
        }

        rate = 48000.0;
        channels = 2;

        if (tap != nullptr && ! sideChain)
            tap->channels.store (2);

        if (tap != nullptr)
            tap->desktopRate.store (rate);

        state.store (1);
        opened.signal();
        std::vector<float> left;
        std::vector<float> right;

        while (! threadShouldExit())
        {
            WaitForSingleObject (packets, 20);
            UINT32 packet = 0;

            while (! threadShouldExit() && SUCCEEDED (capture->GetNextPacketSize (&packet)) && packet > 0)
            {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;

                if (FAILED (capture->GetBuffer (&data, &frames, &flags, nullptr, nullptr)))
                    break;

                left.resize (frames);
                right.resize (frames);
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr;
                const auto* samples = reinterpret_cast<const float*> (data);

                for (UINT32 frame = 0; frame < frames; ++frame)
                {
                    left[(size_t) frame] = silent ? 0.0f : samples[frame * 2];
                    right[(size_t) frame] = silent ? 0.0f : samples[frame * 2 + 1];
                }

                capture->ReleaseBuffer (frames);

                if (tap != nullptr && frames > 0)
                {
                    const float* pointers[2] = { left.data(), right.data() };

                    if (sideChain)
                        tap->pushDesktop (pointers, 2, (int) frames);
                    else
                        tap->pushDesktopInput (pointers, 2, (int) frames);
                }
            }
        }

        client->Stop();
        release();

        if (uninit)
            CoUninitialize();
    }

    MainComponent::InputTap* tap = nullptr;
    bool sideChain = false;
    DWORD processId = 0;
    juce::String endpointHint;
    juce::String metronomeOutputName;
    double rate = 0.0;
    int channels = 0;
    juce::String fail;
    juce::WaitableEvent opened;
    std::atomic<int> state { 0 };
};
#else
namespace MainHelpers
{
inline const int desktopAudioItemId = 1000;
inline const char* desktopAudioLabel = "Desktop Audio";
inline const int resampleItemId = 1002;
inline const char* resampleLabel = "Resample";

inline bool isBrowserInput (const juce::String&)
{
    return false;
}

inline bool isDesktopAudio (const juce::String&)
{
    return false;
}

inline bool isResample (const juce::String& name)
{
    return name == resampleLabel;
}

inline bool isHardwareLoopback (const juce::String&)
{
    return false;
}

inline juce::String renderHintForInput (const juce::String&)
{
    return {};
}

inline const int desktopMixItemId = 1001;
inline const char* desktopMixLabel = "Desktop audio";
inline const char* desktopMixSuffix = " + Desktop";

inline juce::String inputDeviceName (const juce::String& text)
{
    const juce::String suffix (desktopMixSuffix);

    if (text.endsWith (suffix))
        return text.dropLastCharacters (suffix.length());

    return text;
}

inline bool canMixDesktop (const juce::String&)
{
    return false;
}

struct MetronomeWriter
{
    bool active = false;
    int64_t pos = 0;
};

inline MetronomeWriter metronomeFeedBegin (double, bool) { return {}; }
inline void metronomeFeedStore (MetronomeWriter&, float) {}
inline void metronomeFeedFinish (MetronomeWriter&, int) {}
inline void metronomeFeedArm() {}
inline void metronomeFeedDisarm() {}
}

// Desktop audio is WASAPI loopback, so other systems never start one.
class DesktopLoopback
{
public:
    void stopCapture() {}
};
#endif

namespace MainHelpers
{
// First launch, an empty address, and Home open this site.
inline const char* const defaultSiteUrl = "https://freesound.org";

inline juce::String shellPageUrl()
{
    return juce::WebBrowserComponent::getResourceProviderRoot();
}

inline juce::String flattenTag (juce::String text)
{
    return text.replaceCharacter ('\r', ' ').replaceCharacter ('\n', ' ').trim();
}

inline void styleMetaButton (juce::TextButton& button)
{
    button.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0c0c0c));
    button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
    button.setColour (juce::TextButton::textColourOffId, juce::Colour (0xffe7e9ea));
    button.setColour (juce::TextButton::textColourOnId, juce::Colour (0xffe7e9ea));
}

inline int nearestMeterUnit (int unit)
{
    const int choices[] = { 2, 4, 8, 16 };
    int best = 4;
    int distance = 99;

    for (int choice : choices)
    {
        const int gap = std::abs (choice - unit);

        if (gap < distance || (gap == distance && choice > best))
        {
            distance = gap;
            best = choice;
        }
    }

    return best;
}

inline bool isImportableAudio (const juce::File& file)
{
    const auto ext = file.getFileExtension().toLowerCase();
    return ext == ".wav" || ext == ".aiff" || ext == ".aif"
        || ext == ".flac" || ext == ".ogg" || ext == ".mp3" || ext == ".opus";
}

inline std::shared_ptr<juce::AudioBuffer<float>> renderBeat (const juce::AudioBuffer<float>& source, double fromRate, double toRate)
{
    if (source.getNumSamples() <= 0 || source.getNumChannels() <= 0 || fromRate < 1000.0 || toRate < 1000.0)
        return {};

    if (std::abs (fromRate - toRate) < 1.0)
        return std::make_shared<juce::AudioBuffer<float>> (source);

    // The windowed-sinc converter, not a straight line between samples, which
    // dulled the top end of every beat and every Rate change.
    return std::make_shared<juce::AudioBuffer<float>> (resampleHq (source, fromRate, toRate));
}

inline bool sameFileTags (const std::vector<FileTag>& left, const std::vector<FileTag>& right)
{
    if (left.size() != right.size())
        return false;

    for (size_t i = 0; i < left.size(); ++i)
        if (left[i].label != right[i].label || left[i].value != right[i].value)
            return false;

    return true;
}

inline bool isShellPage (const juce::String& url)
{
    if (url.startsWithIgnoreCase ("about:") || url.startsWithIgnoreCase ("data:text/html"))
        return true;

    const auto root = shellPageUrl();
    return url.startsWithIgnoreCase (root)
        || url.equalsIgnoreCase (root.trimCharactersAtEnd ("/"));
}

inline juce::File sharedLibraryFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Bug");
}

inline juce::String libraryOwnerText (const juce::File& ownerFile)
{
    auto text = ownerFile.loadFileAsString().trim();

    if (text.startsWithChar ((juce::juce_wchar) 0xfeff))
        text = text.substring (1).trim();

    return text;
}

// The app as it is named now (Web Sampler), and as it was (NOKK, Chame1e0n, Chameleon Studio),
// so an older install is still known.
inline bool isInstalledAppFile (const juce::File& app)
{
    const auto name = app.getFileNameWithoutExtension();

    for (const auto* each : { "Web Sampler", "NOKK", "Chameleon Studio", "Chame1e0n" })
        if (name.equalsIgnoreCase (each))
            return true;

    return false;
}

// A folder named after the app: Web Sampler if it is there (where most clips are), else one
// made under a later name (NOKK, for 1.1.16 and 1.1.17) or an earlier one, so clips and saves
// that point into it still open; otherwise a new one named Web Sampler.
inline juce::File appNamedFolder (const juce::File& parent)
{
    for (const auto* name : { "Web Sampler", "NOKK", "Chameleon Studio" })
    {
        const auto old = parent.getChildFile (name);

        if (old.isDirectory())
            return old;
    }

    auto folder = parent.getChildFile ("Web Sampler");
    folder.createDirectory();
    return folder;
}

inline bool sharedLibraryHasData (const juce::File& shared)
{
    return shared.getChildFile ("session.json").existsAsFile()
        || shared.getChildFile ("clip-list.json").existsAsFile()
        || shared.getChildFile ("bookmarks.json").existsAsFile()
        || shared.getChildFile ("audio-device.xml").existsAsFile();
}

inline juce::File portableDataFolder()
{
    const auto app = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    // Data from before the rename, beside the old exe name, is kept.
    for (const auto* name : { "Web Sampler Data", "NOKK Data", "Chameleon Studio Data" })
    {
        const auto old = app.getParentDirectory().getChildFile (name);

        if (old.isDirectory())
            return old;
    }

    auto folder = app.getParentDirectory().getChildFile (app.getFileNameWithoutExtension() + " Data");
    folder.createDirectory();
    return folder;
}

// Session files (autosave, the open mark) stay in this folder, next to whichever exe is running.
inline juce::File besideExecutableFolder()
{
    if (PortableLayout::active())
        return PortableLayout::data();

    const auto app = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    return appNamedFolder (app.getParentDirectory());
}

// Clips and projects save here unless a folder was chosen: Music\Web Sampler (or Music\NOKK or
// Music\Chameleon Studio, where it was made under an earlier name).
// It is not beside the exe, so a build or download folder does not fill with clips.
inline juce::File defaultClipFolder()
{
    // The zip build saves clips into its own Clips folder.
    if (PortableLayout::active())
        return PortableLayout::clips();

    auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    if (! music.isDirectory())
        music = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    return appNamedFolder (music);
}

inline juce::File sessionOpenMark()
{
    return besideExecutableFolder().getChildFile (".session-open");
}

// The desktop install owns %APPDATA%\Bug. Any other exe, including a website
// download, keeps an empty folder beside itself and does not read that library.
inline juce::File appDataFolder()
{
    // The zip build keeps its library with it, apart from any installed copy.
    if (PortableLayout::active())
    {
        static const bool hidden = []
        {
            const auto folder = PortableLayout::data();

           #if JUCE_WINDOWS
            // Data beside the exe is hidden, so the folder shows only Clips, Downloads, Logs, and Saves.
            if (PortableLayout::dataIsBesideApp())
            {
                const auto path = folder.getFullPathName();
                const auto attributes = GetFileAttributesW (path.toWideCharPointer());

                if (attributes != INVALID_FILE_ATTRIBUTES)
                    SetFileAttributesW (path.toWideCharPointer(), attributes | FILE_ATTRIBUTE_HIDDEN);
            }
           #endif

            return true;
        }();

        juce::ignoreUnused (hidden);
        return PortableLayout::data();
    }

    const auto shared = sharedLibraryFolder();
    const auto app = juce::File::getSpecialLocation (juce::File::currentApplicationFile);
    const auto ownerFile = shared.getChildFile ("library-owner.txt");

    if (ownerFile.existsAsFile())
    {
        const auto owner = juce::File (libraryOwnerText (ownerFile));

        if (owner == app)
        {
            shared.createDirectory();
            return shared;
        }

        return portableDataFolder();
    }

    if (sharedLibraryHasData (shared) && isInstalledAppFile (app))
    {
        shared.createDirectory();
        ownerFile.replaceWithText (app.getFullPathName());
        return shared;
    }

    return portableDataFolder();
}

inline bool shouldRememberPage (const juce::String& url)
{
    if (isShellPage (url))
        return false;

    if (! url.startsWithIgnoreCase ("http://") && ! url.startsWithIgnoreCase ("https://"))
        return false;

    const auto parsed = juce::URL (url);
    const auto host = parsed.getDomain().toLowerCase();
    const auto path = parsed.getSubPath().toLowerCase();

    if (host.contains ("accounts.google.") || host.contains ("accounts.youtube.") || host.startsWith ("login."))
        return false;

    if (path.contains ("oauth") || path.contains ("signin") || path.contains ("login"))
        return false;

    return true;
}

inline juce::File sessionFile()
{
    return appDataFolder().getChildFile ("session.json");
}

inline juce::File clipListFile()
{
    return appDataFolder().getChildFile ("clip-list.json");
}

inline juce::var loadSession()
{
    const auto parsed = juce::JSON::parse (sessionFile());

    if (parsed.getDynamicObject() != nullptr)
        return parsed;

    return juce::var (new juce::DynamicObject());
}

inline void storeSession (const juce::var& session)
{
    sessionFile().replaceWithText (juce::JSON::toString (session));
}

inline juce::String loadRememberedPage()
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr)
        return {};

    const auto url = object->getProperty ("url").toString().trim();
    return shouldRememberPage (url) ? url : juce::String();
}

inline void rememberPage (const juce::String& url)
{
    if (! shouldRememberPage (url))
        return;

    auto session = loadSession();
    session.getDynamicObject()->setProperty ("url", url);
    storeSession (session);
}

inline void storeSaveFolder (const juce::File& folder)
{
    const auto path = folder.getFullPathName().trim();

    if (path.isEmpty())
        return;

    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->getProperty ("saveFolder").toString() == path)
        return;

    object->setProperty ("saveFolder", path);
    storeSession (session);
}

inline double loadUnitProperty (const char* name, double fallback)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return fallback;

    return juce::jlimit (0.0, 1.0, (double) object->getProperty (name));
}

inline bool loadFlagProperty (const char* name)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return false;

    const auto value = object->getProperty (name);

    if (value.isBool())
        return (bool) value;

    if (value.isDouble() || value.isInt() || value.isInt64())
        return (int) value != 0;

    return value.toString().equalsIgnoreCase ("true");
}

inline int loadIntProperty (const char* name, int fallback, int minValue, int maxValue)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return fallback;

    return juce::jlimit (minValue, maxValue, (int) object->getProperty (name));
}

inline void storeIntProperty (const char* name, int value)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->hasProperty (name) && (int) object->getProperty (name) == value)
        return;

    object->setProperty (name, value);
    storeSession (session);
}

inline void storeDoubleProperty (const char* name, double value)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    const bool has = object->hasProperty (name);
    const double old = has ? (double) object->getProperty (name) : 0.0;

    if (has && std::isfinite (old) && std::abs (old - value) < 0.001)
        return;

    object->setProperty (name, value);
    storeSession (session);
}

inline double clampTempo (double bpm)
{
    if (! std::isfinite (bpm) || bpm <= 0.0)
        bpm = 120.0;

    bpm = std::round (bpm * 10.0) / 10.0;
    return juce::jlimit (20.0, 300.0, bpm);
}

inline juce::String tempoLabel (double bpm)
{
    bpm = clampTempo (bpm);

    if (std::abs (bpm - std::round (bpm)) < 0.05)
        return juce::String (juce::roundToInt (bpm));

    return juce::String (bpm, 1);
}

inline float loadUnitProperty (const char* name, float fallback, float most = 1.0f)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return fallback;

    const auto value = (double) object->getProperty (name);

    if (! std::isfinite (value))
        return fallback;

    return juce::jlimit (0.0f, most, (float) value);
}

inline void storeUnitProperty (const char* name, float value, float most = 1.0f)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    value = juce::jlimit (0.0f, most, value);
    const bool has = object->hasProperty (name);
    const float old = has ? (float) (double) object->getProperty (name) : -1.0f;

    if (has && std::abs (old - value) < 0.0005f)
        return;

    object->setProperty (name, (double) value);
    storeSession (session);
}

inline void storeLevel (const char* volumeName, double volume, const char* mutedName, bool muted)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    volume = juce::jlimit (0.0, 1.0, volume);
    const bool hasVolume = object->hasProperty (volumeName);
    const bool hasMuted = object->hasProperty (mutedName);
    const double oldVolume = hasVolume ? (double) object->getProperty (volumeName) : -1.0;
    const bool oldMuted = hasMuted && loadFlagProperty (mutedName);

    if (hasVolume && hasMuted && std::abs (oldVolume - volume) < 0.0005 && oldMuted == muted)
        return;

    object->setProperty (volumeName, volume);
    object->setProperty (mutedName, muted);
    storeSession (session);
}

inline juce::String loadStringProperty (const char* name)
{
    const auto session = loadSession();
    const auto* object = session.getDynamicObject();

    if (object == nullptr || ! object->hasProperty (name))
        return {};

    return object->getProperty (name).toString();
}

inline void storeStringProperty (const char* name, const juce::String& value)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->getProperty (name).toString() == value)
        return;

    object->setProperty (name, value);
    storeSession (session);
}

inline void storeFlag (const char* name, bool value)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->hasProperty (name) && loadFlagProperty (name) == value)
        return;

    object->setProperty (name, value);
    storeSession (session);
}

inline juce::String volumeIconFile (double level, bool muted)
{
    if (muted || level <= 0.001)
        return "volume-mute.svg";

    if (level <= 0.33)
        return "volume-very-low.svg";

    if (level <= 0.66)
        return "volume-low.svg";

    return "volume-max.svg";
}

// Runs before the page paints. Transforming body makes it the containing block
// for position:fixed banners, so a top advert slides up and the view clips it.
// A bar pinned to the bottom would rise with that shift, so those bars are
// moved back down and stay flush with the view. Iframes are left alone. The
// root element is not transformed; that would shift body twice.
inline const char* const pageCropInstall = R"JS(
window.__m0th5ApplyCrop = function (n) {
  n = n | 0;
  if (n < 0) n = 0;
  if (n > 720) n = 720;
  var body = document.body;
  if (!body) return;
  window.__m0th5CropApplying = true;
  if (n > 0) {
    body.style.setProperty("transform", "translateY(-" + n + "px)", "important");
    body.style.setProperty("transform-origin", "0 0", "important");
  } else {
    body.style.removeProperty("transform");
    body.style.removeProperty("transform-origin");
  }
  var pins = window.__m0th5Pins || (window.__m0th5Pins = []);
  for (var i = 0; i < pins.length; i++) {
    var old = pins[i];
    if (!old || !old.style) continue;
    old.style.removeProperty("translate");
    if (old.removeAttribute) old.removeAttribute("data-m0th5-pin");
  }
  pins.length = 0;
  if (n > 0) {
    var vh = window.innerHeight || document.documentElement.clientHeight || 0;
    var consider = function (el) {
      if (!el || el === body || el.nodeType !== 1) return;
      var pinnedParent = false;
      var parent = el.parentNode;
      while (parent) {
        if (parent.nodeType === 1 && parent.getAttribute && parent.getAttribute("data-m0th5-pin") === "1") {
          pinnedParent = true;
          break;
        }
        parent = parent.host || parent.parentNode;
      }
      if (pinnedParent) return;
      var style;
      try { style = getComputedStyle(el); } catch (err) { return; }
      if (!style || (style.position !== "fixed" && style.position !== "sticky")) return;
      if (style.display === "none" || style.visibility === "hidden") return;
      var rect = el.getBoundingClientRect();
      if (rect.width < 64 || rect.height < 20 || rect.height > vh * 0.5) return;
      if (rect.bottom < 0 || rect.top > vh) return;
      var keep = style.bottom !== "auto" && style.top === "auto";
      if (!keep && style.bottom === "auto" && style.top !== "auto") {
        var topPx = parseFloat(style.top);
        if (isFinite(topPx) && topPx > vh * 0.55) keep = true;
      }
      if (!keep && style.position === "fixed") {
        var gap = vh - rect.bottom;
        var wide = rect.width >= (window.innerWidth || rect.width) * 0.45;
        keep = wide && gap >= n - 30 && gap <= n + 40 && rect.top > vh * 0.4;
      }
      if (!keep) return;
      el.style.setProperty("translate", "0 " + n + "px", "important");
      el.setAttribute("data-m0th5-pin", "1");
      pins.push(el);
    };
    var walk = function (root) {
      if (!root) return;
      for (var child = root.firstElementChild; child; child = child.nextElementSibling) {
        consider(child);
        if (child.shadowRoot) walk(child.shadowRoot);
        walk(child);
      }
    };
    walk(body);
  }
  window.__m0th5CropPx = n;
  if (n > 0 && !window.__m0th5CropWatch) {
    window.__m0th5CropWatch = true;
    var pending = false;
    var run = function () {
      pending = false;
      if (window.__m0th5ApplyCrop) window.__m0th5ApplyCrop(window.__m0th5CropPx | 0);
    };
    var schedule = function () {
      if (window.__m0th5CropApplying || pending) return;
      pending = true;
      setTimeout(run, 80);
    };
    try {
      var observer = new MutationObserver(schedule);
      observer.observe(body, { childList: true, subtree: true });
      window.__m0th5CropObs = observer;
    } catch (err) {}
    window.addEventListener("resize", schedule);
  }
  window.__m0th5CropApplying = false;
};
)JS";

class FnJob : public juce::ThreadPoolJob
{
public:
    explicit FnJob (std::function<void()> work)
        : ThreadPoolJob ("bug"), work (std::move (work)) {}

    JobStatus runJob() override
    {
        work();
        return jobHasFinished;
    }

private:
    std::function<void()> work;
};

// Samples in one MP3 frame. JUCE always multiplies the frame count by 1152.
// MPEG-1 Layer III is 1152, MPEG-2 and MPEG-2.5 Layer III are 576, Layer I is 384.
// Freesound's LQ previews are MPEG-2, so the reported length is twice the audio
// and the full read fails. The clip then keeps its name and never gets a type,
// length, rate, or playable samples.
inline int mp3FrameSamples (const void* data, size_t size)
{
    const auto* bytes = static_cast<const juce::uint8*> (data);

    if (bytes == nullptr || size < 4)
        return 1152;

    size_t offset = 0;

    if (size >= 10 && bytes[0] == 'I' && bytes[1] == 'D' && bytes[2] == '3' && bytes[3] != 0xff)
    {
        const size_t tag = (((size_t) (bytes[6] & 0x7f)) << 21)
                         | (((size_t) (bytes[7] & 0x7f)) << 14)
                         | (((size_t) (bytes[8] & 0x7f)) << 7)
                         |  (size_t) (bytes[9] & 0x7f);
        offset = juce::jmin (size, (size_t) 10 + tag);
    }

    const size_t last = juce::jmin (size, offset + (size_t) 65536);

    for (size_t i = offset; i + 3 < last; ++i)
    {
        if (bytes[i] != 0xff || (bytes[i + 1] & 0xe0) != 0xe0)
            continue;

        const int version = (bytes[i + 1] >> 3) & 3;
        const int layer = (bytes[i + 1] >> 1) & 3;
        const int bitrate = (bytes[i + 2] >> 4) & 15;
        const int rate = (bytes[i + 2] >> 2) & 3;

        if (version == 1 || layer == 0 || bitrate == 0 || bitrate == 15 || rate == 3)
            continue;

        if (layer == 1)
            return version == 3 ? 1152 : 576;

        if (layer == 3)
            return 384;

        return 1152;
    }

    return 1152;
}

inline int mp3FrameSamples (const juce::File& file)
{
    juce::MemoryBlock head;
    juce::FileInputStream in (file);

    if (! in.openedOk())
        return 1152;

    in.readIntoMemoryBlock (head, 65536);
    return mp3FrameSamples (head.getData(), head.getSize());
}

inline juce::int64 correctedMp3Length (const juce::AudioFormatReader& reader, int frameSamples)
{
    auto samples = reader.lengthInSamples;

    if (frameSamples != 1152 && samples >= 1152 && (samples % 1152) == 0)
        samples = samples / 1152 * (juce::int64) frameSamples;

    return samples;
}

// An MP3 starts with the encoder's priming samples plus the decoder's own delay,
// and ends with padding. That is about 46 ms of near-silence and codec noise
// before the sound on a Freesound LQ preview. The LAME/Info header says how
// much, so the decoded audio is trimmed back to the real sound.
inline bool mp3GapSamples (const void* data, size_t size, int& skipStart, int& dropEnd)
{
    skipStart = 0;
    dropEnd = 0;
    const auto* bytes = static_cast<const juce::uint8*> (data);

    if (bytes == nullptr || size < 64)
        return false;

    size_t offset = 0;

    if (bytes[0] == 'I' && bytes[1] == 'D' && bytes[2] == '3' && size >= 10)
    {
        const size_t tag = (((size_t) (bytes[6] & 0x7f)) << 21) | (((size_t) (bytes[7] & 0x7f)) << 14)
                         | (((size_t) (bytes[8] & 0x7f)) << 7) | (size_t) (bytes[9] & 0x7f);
        offset = juce::jmin (size, (size_t) 10 + tag + ((bytes[5] & 0x10) != 0 ? 10 : 0));
    }

    const size_t last = juce::jmin (size, offset + (size_t) 65536);

    for (size_t i = offset; i + 200 < last; ++i)
    {
        if (bytes[i] != 0xff || (bytes[i + 1] & 0xe0) != 0xe0)
            continue;

        const int version = (bytes[i + 1] >> 3) & 3;
        const int layer = (bytes[i + 1] >> 1) & 3;
        const int bitrate = (bytes[i + 2] >> 4) & 15;
        const int rate = (bytes[i + 2] >> 2) & 3;

        if (version == 1 || layer != 1 || bitrate == 0 || bitrate == 15 || rate == 3)
            continue;

        const bool mono = ((bytes[i + 3] >> 6) & 3) == 3;
        const bool mpeg1 = version == 3;
        const size_t side = mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
        const size_t tag = i + 4 + side;

        if (tag + 120 >= size)
            return false;

        const bool xing = std::memcmp (bytes + tag, "Xing", 4) == 0 || std::memcmp (bytes + tag, "Info", 4) == 0;

        if (! xing)
            return false;

        const juce::uint32 flags = ((juce::uint32) bytes[tag + 4] << 24) | ((juce::uint32) bytes[tag + 5] << 16)
                                 | ((juce::uint32) bytes[tag + 6] << 8) | (juce::uint32) bytes[tag + 7];
        size_t at = tag + 8;
        at += (flags & 1) ? 4 : 0;
        at += (flags & 2) ? 4 : 0;
        at += (flags & 4) ? 100 : 0;
        at += (flags & 8) ? 4 : 0;
        int delay = 0;
        int padding = 0;
        const bool lameTag = at + 24 < size
                          && (std::memcmp (bytes + at, "LAME", 4) == 0 || std::memcmp (bytes + at, "Lavf", 4) == 0
                              || std::memcmp (bytes + at, "Lavc", 4) == 0 || std::memcmp (bytes + at, "L3.9", 4) == 0);

        // Without the encoder's own note of its delay, nothing is trimmed.
        if (! lameTag)
            return false;

        {
            const int foundDelay = ((int) bytes[at + 21] << 4) | ((int) bytes[at + 22] >> 4);
            const int foundPadding = (((int) bytes[at + 22] & 0x0f) << 8) | (int) bytes[at + 23];

            if (foundDelay <= 0 || foundDelay > 4096 || foundPadding > 4096)
                return false;

            delay = foundDelay;
            padding = foundPadding;
        }

        // The decoder adds 529 samples of its own in front.
        constexpr int decoderDelay = 529;
        skipStart = delay + decoderDelay;
        dropEnd = juce::jmax (0, padding - decoderDelay);
        return true;
    }

    return false;
}

inline void trimMp3Gap (std::shared_ptr<juce::AudioBuffer<float>>& audio, const void* data, size_t size)
{
    if (audio == nullptr)
        return;

    int skipStart = 0;
    int dropEnd = 0;

    if (! mp3GapSamples (data, size, skipStart, dropEnd))
        return;

    const int total = audio->getNumSamples();
    const int keep = total - skipStart - dropEnd;

    if (skipStart <= 0 || keep < 64)
        return;

    auto trimmed = std::make_shared<juce::AudioBuffer<float>> (audio->getNumChannels(), keep);

    for (int channel = 0; channel < audio->getNumChannels(); ++channel)
        trimmed->copyFrom (channel, 0, *audio, channel, skipStart, keep);

    audio = std::move (trimmed);
}

inline void trimMp3Gap (std::shared_ptr<juce::AudioBuffer<float>>& audio, const juce::File& file)
{
    juce::MemoryBlock head;
    juce::FileInputStream in (file);

    if (in.openedOk())
    {
        in.readIntoMemoryBlock (head, 65536);
        trimMp3Gap (audio, head.getData(), head.getSize());
    }
}

// A short description of a grabbed stream for the Quality column: the codec,
// the bitrate for a lossy file, the bit depth for a lossless one, and the rate.
inline juce::String streamQuality (const juce::String& formatName, size_t bytes, double seconds,
                            double rate, int bits, bool isFloat, const juce::String& sourceUrl)
{
    const auto name = formatName.toLowerCase();
    const auto rateText = shortSampleRate (rate);
    juce::String codec;
    bool lossy = false;

    if (name.contains ("mp3"))
        codec = "MP3", lossy = true;
    else if (name.contains ("ogg") || name.contains ("vorbis"))
        codec = "OGG", lossy = true;
    else if (name.contains ("opus"))
        codec = "Opus", lossy = true;
    else if (name.contains ("flac"))
        codec = "FLAC";
    else if (name.contains ("aiff"))
        codec = "AIFF";
    else if (name.contains ("wav"))
        codec = "WAV";
    else if (name.contains ("windows media") || name.contains ("aac") || name.contains ("m4a") || name.contains ("mp4"))
        codec = "AAC", lossy = true;
    else
        codec = formatName.upToFirstOccurrenceOf (" ", false, false);

    juce::String text = codec;

    if (lossy && seconds > 0.05 && bytes > 0)
        text << " " << juce::String (juce::roundToInt ((double) bytes * 8.0 / seconds / 1000.0)) << "k";
    else if (! lossy && bits > 0)
        text << " " << (isFloat ? juce::String (bits) + "f" : juce::String (bits) + "-bit");

    if (rateText.isNotEmpty())
        text << " " << rateText;

    const auto url = sourceUrl.toLowerCase();

    if (url.contains ("-lq."))
        text << " LQ preview";
    else if (url.contains ("-hq."))
        text << " HQ preview";

    return text.trim();
}

inline std::shared_ptr<juce::AudioBuffer<float>> readDecodedAudio (juce::AudioFormatReader& reader,
                                                            int frameSamples,
                                                            juce::int64 sampleCap)
{
    const int channels = (int) reader.numChannels;
    const auto samples = correctedMp3Length (reader, frameSamples);

    if (channels <= 0 || samples <= 0 || reader.sampleRate <= 0.0 || frameSamples <= 0
        || samples > sampleCap)
        return {};

    auto audio = std::make_shared<juce::AudioBuffer<float>> (channels, (int) samples);

    if (reader.read (audio.get(), 0, (int) samples, 0, true, true))
        return audio;

    // The reported length was still too long. Keep every frame the decoder produced.
    auto got = 0;

    while (got < (int) samples)
    {
        const int count = juce::jmin (frameSamples, (int) samples - got);

        if (! reader.read (audio.get(), got, count, got, true, true))
            break;

        got += count;
    }

    if (got <= 0)
        return {};

    if (got < audio->getNumSamples())
        audio->setSize (channels, got, true, true, true);

    return audio;
}

inline juce::String kindFor (bool loop, double seconds)
{
    if (loop)
        return "loop";

    if (seconds < 5.0)
        return "short";

    if (seconds < 30.0)
        return "medium";

    return "long";
}

inline int keptStart (const Clip& clip)
{
    const int total = clip.audio == nullptr ? 0 : clip.audio->getNumSamples();

    if (total <= 0)
        return 0;

    return juce::jlimit (0, total - 1, clip.cropStart);
}

inline int keptEnd (const Clip& clip)
{
    const int total = clip.audio == nullptr ? 0 : clip.audio->getNumSamples();

    if (total <= 0)
        return 0;

    const int end = clip.cropEnd < 0 ? total : clip.cropEnd;
    return juce::jlimit (keptStart (clip) + 1, total, end);
}

inline bool cropIsActive (const Clip& clip)
{
    const int total = clip.audio == nullptr ? 0 : clip.audio->getNumSamples();
    return total > 0 && (keptStart (clip) > 0 || keptEnd (clip) < total);
}

inline juce::AudioBuffer<float> croppedAudio (const Clip& clip)
{
    const int start = keptStart (clip);
    const int length = juce::jmax (1, keptEnd (clip) - start);
    juce::AudioBuffer<float> out (juce::jmax (1, clip.audio->getNumChannels()), length);

    for (int channel = 0; channel < out.getNumChannels() && channel < clip.audio->getNumChannels(); ++channel)
        out.copyFrom (channel, 0, *clip.audio, channel, start, length);

    return out;
}

inline std::vector<float> peaksFor (const juce::AudioBuffer<float>& audio, int bars)
{
    const int count = juce::jmax (1, bars);
    std::vector<float> peaks ((size_t) count, 0.0f);
    const int total = audio.getNumSamples();
    const int channels = audio.getNumChannels();

    if (total <= 0)
        return peaks;

    for (int i = 0; i < count; ++i)
    {
        const int first = (int) ((juce::int64) i * total / count);
        const int last = juce::jmin (total, juce::jmax (first + 1, (int) ((juce::int64) (i + 1) * total / count)));
        float peak = 0.0f;

        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* data = audio.getReadPointer (channel);

            for (int sample = first; sample < last; ++sample)
                peak = juce::jmax (peak, std::abs (data[sample]));
        }

        peaks[(size_t) i] = juce::jlimit (0.0f, 1.0f, peak);
    }

    return peaks;
}

// ============================================================================
// Tempo (BPM) and key detection.
//
// Tempo: multi-band log spectral flux (against a 3-frame max, with a dead zone)
// -> gated onset curve -> autocorrelation -> comb over beat / half-bar / bar
// lags plus binary-subdivision support, times a log-normal tempo prior ->
// refinement over all beat multiples -> whole-bar loop-length snap -> integer
// rounding. Returns 0 for fewer than 4 onsets, onsets covering < 40 % of the
// clip, or weak periodicity.
// Key: peak-picked, whitened spectra from frames spread over the region ->
// tuning estimated from the peaks (circular mean) -> pitch-class profile with
// overtones credited to their fundamentals -> correlation with diatonic
// templates for 24 keys, with a small bonus for the tonic triad heard in the
// opening. Returns "" for material off a common tuning grid, too sparse, or
// with a poor template fit.
// ============================================================================

// Radix-2 complex FFT with precomputed tables. Two real frames are transformed
// at once (one in the real part, one in the imaginary part) and separated.
struct TkFftPlan
{
    int size = 0;
    std::vector<int> reverse;
    std::vector<float> cosTable, sinTable;

    explicit TkFftPlan (int n) : size (n)
    {
        int bits = 0;

        while ((1 << bits) < n)
            ++bits;

        reverse.resize ((size_t) n);

        for (int i = 0; i < n; ++i)
        {
            int r = 0;

            for (int b = 0; b < bits; ++b)
                if ((i & (1 << b)) != 0)
                    r |= 1 << (bits - 1 - b);

            reverse[(size_t) i] = r;
        }

        cosTable.resize ((size_t) (n / 2));
        sinTable.resize ((size_t) (n / 2));

        for (int i = 0; i < n / 2; ++i)
        {
            const double angle = -2.0 * juce::MathConstants<double>::pi * (double) i / (double) n;
            cosTable[(size_t) i] = (float) std::cos (angle);
            sinTable[(size_t) i] = (float) std::sin (angle);
        }
    }

    void perform (float* re, float* im) const
    {
        for (int i = 0; i < size; ++i)
        {
            const int j = reverse[(size_t) i];

            if (i < j)
            {
                std::swap (re[i], re[j]);
                std::swap (im[i], im[j]);
            }
        }

        for (int len = 2; len <= size; len <<= 1)
        {
            const int half = len / 2;
            const int step = size / len;

            for (int i = 0; i < size; i += len)
            {
                for (int k = 0; k < half; ++k)
                {
                    const float wr = cosTable[(size_t) (k * step)];
                    const float wi = sinTable[(size_t) (k * step)];
                    const int a = i + k;
                    const int b = a + half;
                    const float vr = re[b] * wr - im[b] * wi;
                    const float vi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - vr;
                    im[b] = im[a] - vi;
                    re[a] += vr;
                    im[a] += vi;
                }
            }
        }
    }

    // Magnitude spectra (bins 0..size/2) of two real frames a and b.
    void magnitudesOfPair (std::vector<float>& re, std::vector<float>& im,
                           std::vector<float>& magA, std::vector<float>& magB) const
    {
        perform (re.data(), im.data());
        const int n = size;
        magA.resize ((size_t) (n / 2 + 1));
        magB.resize ((size_t) (n / 2 + 1));

        for (int k = 0; k <= n / 2; ++k)
        {
            const int m = (n - k) & (n - 1);
            const float zr = re[(size_t) k], zi = im[(size_t) k];
            const float cr = re[(size_t) m], ci = -im[(size_t) m];
            // A = (Z + conj Z[N-k]) / 2,  B = (Z - conj Z[N-k]) / 2i
            const float ar = 0.5f * (zr + cr), ai = 0.5f * (zi + ci);
            const float br = 0.5f * (zi - ci), bi = -0.5f * (zr - cr);
            magA[(size_t) k] = std::sqrt (ar * ar + ai * ai);
            magB[(size_t) k] = std::sqrt (br * br + bi * bi);
        }
    }
};

inline std::vector<float> tkHann (int n)
{
    std::vector<float> w ((size_t) n);

    for (int i = 0; i < n; ++i)
        w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) i / (double) n));

    return w;
}

// Mono mix of [start, start + count) of the buffer.
inline std::vector<float> tkMonoMix (const juce::AudioBuffer<float>& audio, int start, int count)
{
    std::vector<float> mono ((size_t) juce::jmax (0, count), 0.0f);
    const int channels = audio.getNumChannels();

    if (channels <= 0 || count <= 0)
        return mono;

    const float gain = 1.0f / (float) channels;

    for (int channel = 0; channel < channels; ++channel)
    {
        const float* data = audio.getReadPointer (channel, start);

        for (int i = 0; i < count; ++i)
            mono[(size_t) i] += data[i] * gain;
    }

    return mono;
}

// ---------------------------------------------------------------------------- tempo

inline double tkTempoPrior (double bpm)
{
    // Log-normal resonance prior centred near 125 BPM, about 0.9 octave wide.
    const double octaves = std::log2 (bpm / 125.0);
    return std::exp (-0.5 * octaves * octaves / (0.9 * 0.9));
}

inline double tkTempo (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd,
                       double maxSeconds)
{
    if (! (sampleRate >= 4000.0 && sampleRate <= 1.0e6) || audio.getNumChannels() <= 0 || audio.getNumSamples() <= 0)
        return 0.0;

    int start = juce::jlimit (0, audio.getNumSamples(), regionStart);
    const int end = juce::jlimit (start, audio.getNumSamples(), regionEnd);
    const int available = end - start;

    // Shorter than about a second there is no meaningful pulse to read.
    if (available < (int) std::llround (sampleRate * 1.0))
        return 0.0;

    const int window = juce::jmin (available, (int) std::llround (sampleRate * maxSeconds));
    start += (available - window) / 2;
    const bool wholeRegion = window == available;

    int fftSize = 256;

    while ((double) fftSize < sampleRate * 0.02)
        fftSize *= 2;

    const int hop = fftSize / 4;
    const double envRate = sampleRate / (double) hop;
    const auto mono = tkMonoMix (audio, start, window);
    const int frames = window / hop + 1;

    // Log-spaced bands, about three per octave, each holding at least one bin.
    const double binHz = sampleRate / (double) fftSize;
    const double topHz = juce::jmin (15000.0, sampleRate * 0.45);
    std::vector<int> bandOfBin ((size_t) (fftSize / 2 + 1), -1);
    int bands = 0;
    {
        double nextEdge = 30.0;
        int count = 0;

        for (int bin = 1; bin <= fftSize / 2; ++bin)
        {
            const double hz = binHz * (double) bin;

            if (hz < 30.0 || hz > topHz)
                continue;

            if (hz >= nextEdge && count > 0)
            {
                ++bands;
                count = 0;
            }

            while (hz >= nextEdge)
                nextEdge *= std::pow (2.0, 1.0 / 3.0);

            bandOfBin[(size_t) bin] = bands;
            ++count;
        }

        if (count > 0)
            ++bands;
    }

    if (bands < 4)
        return 0.0;

    const TkFftPlan plan (fftSize);
    const auto hann = tkHann (fftSize);
    std::vector<float> re ((size_t) fftSize), im ((size_t) fftSize), magA, magB;
    std::vector<float> bandEnergy ((size_t) frames * (size_t) bands, 0.0f);

    auto loadFrame = [&] (int frame, std::vector<float>& dest)
    {
        const int origin = frame * hop - fftSize / 2;

        for (int i = 0; i < fftSize; ++i)
        {
            const int index = origin + i;
            dest[(size_t) i] = (index >= 0 && index < window) ? mono[(size_t) index] * hann[(size_t) i] : 0.0f;
        }
    };

    auto accumulate = [&] (int frame, const std::vector<float>& mag)
    {
        float* row = bandEnergy.data() + (size_t) frame * (size_t) bands;

        for (int bin = 1; bin <= fftSize / 2; ++bin)
        {
            const int band = bandOfBin[(size_t) bin];

            if (band >= 0)
                row[band] += mag[(size_t) bin];
        }
    };

    for (int frame = 0; frame < frames; frame += 2)
    {
        loadFrame (frame, re);

        if (frame + 1 < frames)
            loadFrame (frame + 1, im);
        else
            std::fill (im.begin(), im.end(), 0.0f);

        plan.magnitudesOfPair (re, im, magA, magB);
        accumulate (frame, magA);

        if (frame + 1 < frames)
            accumulate (frame + 1, magB);
    }

    float peakEnergy = 0.0f;

    for (float value : bandEnergy)
        peakEnergy = juce::jmax (peakEnergy, value);

    if (peakEnergy <= 1.0e-9f)
        return 0.0;

    // Log-compressed band flux against the highest level of the last few frames,
    // so the frame-rate ripple of a steady tone does not read as onsets, plus a
    // small dead zone for slow beating.
    std::vector<float> envelope ((size_t) frames, 0.0f);
    {
        const float scale = 1000.0f / peakEnergy;
        constexpr int history = 3;
        std::vector<float> recent ((size_t) (bands * history), 0.0f);

        for (int frame = 0; frame < frames; ++frame)
        {
            const float* row = bandEnergy.data() + (size_t) frame * (size_t) bands;
            float* slot = recent.data() + (size_t) ((frame % history) * bands);
            float sum = 0.0f;

            for (int band = 0; band < bands; ++band)
            {
                const float level = std::log1p (scale * row[band]);
                float reference = 0.0f;

                for (int h = 0; h < history; ++h)
                    reference = juce::jmax (reference, recent[(size_t) (h * bands + band)]);

                sum += juce::jmax (0.0f, level - reference - 0.1f);
                slot[band] = level;
            }

            envelope[(size_t) frame] = sum;
        }
    }

    // Remove the slowly varying part, keep what rises above it.
    std::vector<double> onset ((size_t) frames, 0.0);
    {
        const int half = juce::jmax (2, (int) std::lround (envRate * 0.1));
        std::vector<double> prefix ((size_t) frames + 1, 0.0);

        for (int i = 0; i < frames; ++i)
            prefix[(size_t) i + 1] = prefix[(size_t) i] + envelope[(size_t) i];

        for (int i = 0; i < frames; ++i)
        {
            const int a = juce::jmax (0, i - half);
            const int b = juce::jmin (frames, i + half + 1);
            const double localMean = (prefix[(size_t) b] - prefix[(size_t) a]) / (double) (b - a);
            onset[(size_t) i] = juce::jmax (0.0, (double) envelope[(size_t) i] - localMean);
        }
    }

    // Gate out the small ripple left by sustained, beating or noisy sounds.
    // Everything starts at once in the first frame, which would dwarf every
    // later onset in the correlation, so it is held to the largest later onset.
    int onsets = 0;
    double onsetSpan = 0.0;
    {
        double overall = 0.0;

        for (double v : onset)
            overall = juce::jmax (overall, v);

        const double gate = overall * 0.04;

        for (double& v : onset)
            if (v < gate)
                v = 0.0;

        const int guard = juce::jmax (2, (int) std::lround (envRate * 0.06));
        double laterPeak = 0.0;

        for (int i = guard; i < frames; ++i)
            laterPeak = juce::jmax (laterPeak, onset[(size_t) i]);

        for (int i = 0; i < juce::jmin (guard, frames); ++i)
            onset[(size_t) i] = juce::jmin (onset[(size_t) i], laterPeak);

        const int spacing = juce::jmax (1, (int) std::lround (envRate * 0.05));
        int first = -1, last = -1;

        for (int i = 0; i < frames; ++i)
        {
            const double v = onset[(size_t) i];

            if (v <= 0.0)
                continue;

            bool isMax = true;

            // Earlier frames win ties, so a flat top counts once.
            for (int j = juce::jmax (0, i - spacing); j <= juce::jmin (frames - 1, i + spacing) && isMax; ++j)
                if (j < i ? onset[(size_t) j] >= v : onset[(size_t) j] > v)
                    isMax = false;

            if (isMax)
            {
                ++onsets;
                last = i;

                if (first < 0)
                    first = i;
            }
        }

        if (first >= 0)
            onsetSpan = (double) (last - first) / (double) frames;
    }

    if (onsets < 4 || onsetSpan < 0.4)
        return 0.0;

    double mean = 0.0;

    for (double v : onset)
        mean += v;

    mean /= (double) frames;

    for (double& v : onset)
        v -= mean;

    const int maxLag = juce::jmin ((int) (frames * 0.75), (int) std::lround (envRate * 12.0));

    if (maxLag < (int) (envRate * 60.0 / 220.0) * 2)
        return 0.0;

    std::vector<double> acf ((size_t) maxLag + 2, 0.0);

    for (int lag = 0; lag <= maxLag + 1 && lag < frames; ++lag)
    {
        double sum = 0.0;
        const int count = frames - lag;

        for (int i = 0; i < count; ++i)
            sum += onset[(size_t) i] * onset[(size_t) (i + lag)];

        acf[(size_t) lag] = sum / (double) count;
    }

    if (acf[0] <= 1.0e-12)
        return 0.0;

    const double zeroLag = acf[0];

    for (double& v : acf)
        v /= zeroLag;

    auto acfAt = [&] (double lag) -> double
    {
        if (lag < 0.0 || lag > (double) maxLag)
            return 0.0;

        const int i0 = (int) lag;
        const double frac = lag - (double) i0;
        return acf[(size_t) i0] * (1.0 - frac) + acf[(size_t) i0 + 1] * frac;
    };

    auto acfNear = [&] (double lag) -> double
    {
        return juce::jmax (acfAt (lag - 1.0), acfAt (lag), acfAt (lag + 1.0));
    };

    const double usable = juce::jmin ((double) maxLag - 1.0, (double) frames * 0.7);

    // Beat, half-bar and bar periodicity.
    auto comb = [&] (double bpm) -> double
    {
        const double lag = envRate * 60.0 / bpm;
        double sum = 0.0;
        int used = 0;

        for (int k : { 1, 2, 4 })
        {
            if (lag * k > usable)
                break;

            sum += acfNear (lag * k);
            ++used;
        }

        return used > 0 ? sum / (double) used : -1.0;
    };

    // Support for a binary (or swung) subdivision of the beat.
    auto subdivision = [&] (double bpm) -> double
    {
        const double lag = envRate * 60.0 / bpm;
        double best = 0.0;

        for (double x = lag * 0.375; x <= lag * 0.625; x += 0.5)
            best = juce::jmax (best, acfAt (x));

        return best;
    };

    double bestBpm = 0.0, bestScore = -1.0, bestComb = 0.0;

    for (double bpm = 50.0; bpm <= 220.0; bpm += 0.25)
    {
        const double c = comb (bpm);

        if (c <= 0.0)
            continue;

        const double score = (c + 0.4 * subdivision (bpm)) / 1.4 * tkTempoPrior (bpm);

        if (score > bestScore)
        {
            bestScore = score;
            bestBpm = bpm;
            bestComb = c;
        }
    }

    if (bestBpm <= 0.0 || bestComb < 0.2)
        return 0.0;

    // Refine with every beat multiple that fits, the far ones pinning the period.
    const int multiples = juce::jmax (1, (int) std::floor (usable / (envRate * 60.0 / (bestBpm * 0.985))));

    auto fine = [&] (double bpm) -> double
    {
        const double lag = envRate * 60.0 / bpm;
        double sum = 0.0;

        for (int k = 1; k <= multiples; ++k)
            sum += acfAt (lag * k);

        return sum;
    };

    double refined = bestBpm, refinedScore = -1.0e9;

    for (double bpm = bestBpm * 0.985; bpm <= bestBpm * 1.015; bpm += 0.01)
    {
        const double s = fine (bpm);

        if (s > refinedScore)
        {
            refinedScore = s;
            refined = bpm;
        }
    }

    // A loop that holds a whole number of bars implies its own tempo.
    if (wholeRegion)
    {
        const double seconds = (double) available / sampleRate;
        const double beats = seconds * refined / 60.0;
        const double bars = std::round (beats / 4.0);
        const double implied = bars * 4.0 * 60.0 / seconds;
        const double tolerance = juce::jmax (0.005, 3.0 / (double) frames);

        if (bars >= 1.0 && std::abs (implied - refined) / refined <= tolerance)
        {
            refined = implied;
        }
        else if (std::abs (beats - 2.0) <= 0.06 && refined * 2.0 <= 200.0)
        {
            // Loops are cut in whole bars, not half bars: half a bar at this
            // tempo is one bar at twice the tempo.
            refined = 4.0 * 60.0 / seconds;
        }
    }

    if (! std::isfinite (refined))
        return 0.0;

    // Loops are almost always made at a whole-number tempo.
    const double nearest = std::round (refined);

    if (std::abs (refined - nearest) <= 0.3)
        refined = nearest;

    return refined;
}

// ---------------------------------------------------------------------------- key

inline const char* const tkKeyNames[24] = { "C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B",
                                            "Cm", "C#m", "Dm", "Ebm", "Em", "Fm", "F#m", "Gm", "G#m", "Am", "Bbm", "Bm" };

inline double tkCorrelation (const double* chroma, const double* profile, int shift)
{
    double meanChroma = 0.0, meanProfile = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        meanChroma += chroma[i];
        meanProfile += profile[i];
    }

    meanChroma /= 12.0;
    meanProfile /= 12.0;
    double num = 0.0, chromaEnergy = 0.0, profileEnergy = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        const double left = chroma[i] - meanChroma;
        const double right = profile[(i - shift + 12) % 12] - meanProfile;
        num += left * right;
        chromaEnergy += left * left;
        profileEnergy += right * right;
    }

    if (chromaEnergy < 1.0e-12 || profileEnergy < 1.0e-12)
        return 0.0;

    return num / std::sqrt (chromaEnergy * profileEnergy);
}

struct TkKeyEvidence
{
    double chroma[12] = {};   // all tonal peaks, overtones mostly credited to their fundamentals
    double opening[12] = {};  // the first stretch of the region, where a loop states its home chord
    double coherence = 0.0;   // how well the peaks sit on one semitone grid (0..1)
    double tuning = 0.0;      // semitones relative to the reference A
    int peaks = 0;            // spectral peaks in the frames that were not near silent
    int frames = 0;           // frames that were not near silent
    bool ok = false;
};

// Spectral peaks from frames spread over the region, tuning estimated from the
// peaks themselves, then a pitch-class profile of the whole region and of its opening.
inline TkKeyEvidence tkKeyEvidence (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd,
                                    double concertA, int maxFrames)
{
    TkKeyEvidence evidence;

    if (! (sampleRate >= 4000.0 && sampleRate <= 1.0e6) || audio.getNumChannels() <= 0 || audio.getNumSamples() <= 0)
        return evidence;

    if (! (concertA > 300.0 && concertA < 600.0))
        concertA = 440.0;

    const int start = juce::jlimit (0, audio.getNumSamples(), regionStart);
    const int end = juce::jlimit (start, audio.getNumSamples(), regionEnd);
    const int available = end - start;

    if (available < 2048)
        return evidence;

    int fftSize = 1024;

    while ((double) fftSize < sampleRate * 0.17)
        fftSize *= 2;

    while (fftSize > available && fftSize > 2048)
        fftSize /= 2;

    if (fftSize > available)
        return evidence;

    const int frames = juce::jmax (1, juce::jmin (maxFrames, 1 + (available - fftSize) / (fftSize / 4)));
    const double hop = frames > 1 ? (double) (available - fftSize) / (double) (frames - 1) : 0.0;

    const TkFftPlan plan (fftSize);
    const auto hann = tkHann (fftSize);
    const double binHz = sampleRate / (double) fftSize;
    const int maxBin = juce::jmin (fftSize / 2 - 2, (int) (5000.0 / binHz));
    const int minBin = juce::jmax (2, (int) (50.0 / binHz));

    if (maxBin <= minBin + 4)
        return evidence;

    struct Peak
    {
        float pitch;   // MIDI note number against the reference A
        float weight;
    };

    std::vector<Peak> peaks;
    peaks.reserve ((size_t) frames * 48);
    std::vector<size_t> frameStart;
    std::vector<float> frameLevel;
    std::vector<float> re ((size_t) fftSize), im ((size_t) fftSize), magA, magB;
    std::vector<double> prefix ((size_t) fftSize / 2 + 2);
    const int channels = audio.getNumChannels();

    auto loadFrame = [&] (int frame, std::vector<float>& dest)
    {
        const int origin = start + (int) std::llround (hop * frame);
        std::fill (dest.begin(), dest.end(), 0.0f);

        for (int channel = 0; channel < channels; ++channel)
        {
            const float* data = audio.getReadPointer (channel, origin);

            for (int i = 0; i < fftSize; ++i)
                dest[(size_t) i] += data[i];
        }

        const float gain = 1.0f / (float) channels;

        for (int i = 0; i < fftSize; ++i)
            dest[(size_t) i] *= hann[(size_t) i] * gain;
    };

    auto collect = [&] (const std::vector<float>& mag)
    {
        float frameMax = 0.0f;
        double energy = 0.0;

        for (int bin = minBin; bin <= maxBin; ++bin)
        {
            frameMax = juce::jmax (frameMax, mag[(size_t) bin]);
            energy += (double) mag[(size_t) bin] * mag[(size_t) bin];
        }

        frameStart.push_back (peaks.size());
        frameLevel.push_back ((float) std::sqrt (energy));

        if (frameMax <= 1.0e-7f)
            return;

        prefix[0] = 0.0;

        for (int bin = 0; bin <= fftSize / 2; ++bin)
            prefix[(size_t) bin + 1] = prefix[(size_t) bin] + mag[(size_t) bin];

        for (int bin = minBin; bin <= maxBin; ++bin)
        {
            const float m = mag[(size_t) bin];

            if (m < frameMax * 0.003f || m <= mag[(size_t) bin - 1] || m < mag[(size_t) bin + 1])
                continue;

            // Whitening: a peak must stand clear of the spectrum around it.
            const int half = juce::jmax (4, (int) (bin * 0.19));
            const int a = juce::jmax (0, bin - half);
            const int b = juce::jmin (fftSize / 2, bin + half);
            const double localMean = (prefix[(size_t) b + 1] - prefix[(size_t) a]) / (double) (b - a + 1);

            if ((double) m < 2.5 * localMean)
                continue;

            const double l = std::log ((double) mag[(size_t) bin - 1] + 1.0e-12);
            const double c = std::log ((double) m + 1.0e-12);
            const double r = std::log ((double) mag[(size_t) bin + 1] + 1.0e-12);
            const double denom = l - 2.0 * c + r;
            const double offset = denom < -1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (l - r) / denom) : 0.0;
            const double hz = binHz * ((double) bin + offset);
            peaks.push_back ({ (float) (69.0 + 12.0 * std::log2 (hz / concertA)), (float) std::sqrt ((double) m) });
        }
    };

    for (int frame = 0; frame < frames; frame += 2)
    {
        loadFrame (frame, re);

        if (frame + 1 < frames)
            loadFrame (frame + 1, im);
        else
            std::fill (im.begin(), im.end(), 0.0f);

        plan.magnitudesOfPair (re, im, magA, magB);
        collect (magA);

        if (frame + 1 < frames)
            collect (magB);
    }

    frameStart.push_back (peaks.size());

    if (peaks.size() < 4)
        return evidence;

    // Tuning: weighted circular mean of the peaks' offsets from the semitone grid.
    double tuneRe = 0.0, tuneIm = 0.0, tuneWeight = 0.0;

    for (const auto& p : peaks)
    {
        if (p.pitch < 40.0 || p.pitch > 100.0)
            continue;

        const double angle = 2.0 * juce::MathConstants<double>::pi * (double) p.pitch;
        tuneRe += p.weight * std::cos (angle);
        tuneIm += p.weight * std::sin (angle);
        tuneWeight += p.weight;
    }

    if (! (tuneWeight > 0.0) || ! std::isfinite (tuneRe) || ! std::isfinite (tuneIm) || ! std::isfinite (tuneWeight))
        return evidence;

    evidence.tuning = std::atan2 (tuneIm, tuneRe) / (2.0 * juce::MathConstants<double>::pi);
    evidence.coherence = std::sqrt (tuneRe * tuneRe + tuneIm * tuneIm) / tuneWeight;

    float loudest = 0.0f;

    for (float level : frameLevel)
        loudest = juce::jmax (loudest, level);

    std::vector<double> pitch;
    std::vector<int> fundamentalOf;
    const double openingSamples = juce::jmin ((double) available * 0.25, sampleRate * 2.5);

    for (size_t frame = 0; frame < frameLevel.size(); ++frame)
    {
        // Near-silent frames carry nothing but noise and tails.
        if (frameLevel[frame] < loudest * 0.03f)
            continue;

        const size_t first = frameStart[frame];
        const size_t last = frameStart[frame + 1];
        const int count = (int) (last - first);
        evidence.frames += 1;
        evidence.peaks += count;
        pitch.assign ((size_t) count, 0.0);
        fundamentalOf.assign ((size_t) count, -1);

        for (int j = 0; j < count; ++j)
            pitch[(size_t) j] = (double) peaks[first + (size_t) j].pitch - evidence.tuning;

        // A peak that sits on the 3rd, 5th, 6th or 7th harmonic of a lower peak
        // is mostly credited to that lower note, so overtones do not read as
        // extra fifths and thirds. Octave overtones keep their own pitch class.
        static const double harmonicInterval[7] = { 12.0, 19.02, 24.0, 27.86, 31.02, 33.69, 36.0 };

        for (int j = 0; j < count; ++j)
        {
            bool settled = false;

            for (int i = 0; i < j && ! settled; ++i)
            {
                const double interval = pitch[(size_t) j] - pitch[(size_t) i];

                if (interval < 11.6 || interval > 36.4)
                    continue;

                if (peaks[first + (size_t) i].weight < 0.25f * peaks[first + (size_t) j].weight)
                    continue;

                for (int h = 0; h < 7 && ! settled; ++h)
                {
                    if (std::abs (interval - harmonicInterval[h]) > 0.35)
                        continue;

                    settled = true;
                    const int harmonic = h + 2;

                    if (harmonic != 2 && harmonic != 4 && harmonic != 8)
                        fundamentalOf[(size_t) j] = i;
                }
            }
        }

        const bool inOpening = hop * (double) frame + (double) fftSize * 0.5 <= openingSamples;

        for (int j = 0; j < count; ++j)
        {
            const double q = pitch[(size_t) j];
            const double nearest = std::round (q);
            const double d = q - nearest;
            const double shape = std::cos (juce::MathConstants<double>::pi * d);
            const double weight = (double) peaks[first + (size_t) j].weight * shape * shape;
            const int pc = ((int) nearest % 12 + 12) % 12;
            const int fundamental = fundamentalOf[(size_t) j];

            if (fundamental >= 0)
            {
                const double fq = pitch[(size_t) fundamental];
                const int fpc = ((int) std::round (fq) % 12 + 12) % 12;
                evidence.chroma[pc] += 0.35 * weight;
                evidence.chroma[fpc] += 0.65 * weight;

                if (inOpening)
                {
                    evidence.opening[pc] += 0.35 * weight;
                    evidence.opening[fpc] += 0.65 * weight;
                }
            }
            else
            {
                evidence.chroma[pc] += weight;

                if (inOpening)
                    evidence.opening[pc] += weight;
            }
        }
    }

    evidence.ok = evidence.frames > 0;
    return evidence;
}

inline juce::String tkKey (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd,
                           double concertA, int maxFrames)
{
    const auto evidence = tkKeyEvidence (audio, sampleRate, regionStart, regionEnd, concertA, maxFrames);

    if (! evidence.ok || evidence.frames <= 0)
        return {};

    // Tonal material sits on one tuning grid and fills each frame with partials.
    // Drums, noise and clicks do neither.
    const double peaksPerFrame = (double) evidence.peaks / (double) evidence.frames;

    if (! (evidence.coherence >= 0.5) || peaksPerFrame < 8.0)
        return {};

    double chroma[12], opening[12];
    double chromaMax = 0.0, openingMax = 0.0;

    for (int i = 0; i < 12; ++i)
    {
        chromaMax = juce::jmax (chromaMax, evidence.chroma[i]);
        openingMax = juce::jmax (openingMax, evidence.opening[i]);
    }

    if (! (chromaMax > 0.0) || ! std::isfinite (chromaMax))
        return {};

    int strong = 0;

    for (int i = 0; i < 12; ++i)
    {
        // Square-root compression keeps one loud note from deciding alone.
        chroma[i] = std::sqrt (evidence.chroma[i] / chromaMax);
        opening[i] = openingMax > 0.0 ? std::sqrt (evidence.opening[i] / openingMax) : 0.0;

        if (chroma[i] >= 0.45)
            ++strong;
    }

    if (strong < 3)
        return {};

    // Diatonic key templates: tonic triad, other scale degrees, and for minor the
    // raised seventh at a lower weight (natural and harmonic minor both fit).
    static const double major[12] = { 1.15, 0.0, 0.7, 0.0, 1.0, 0.7, 0.0, 1.0, 0.0, 0.7, 0.0, 0.7 };
    static const double minor[12] = { 1.15, 0.0, 0.7, 1.0, 0.0, 0.7, 0.0, 1.0, 0.7, 0.0, 0.7, 0.3 };
    static const double majorTriad[12] = { 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0 };
    static const double minorTriad[12] = { 1, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0 };

    // A loop usually states its home chord first. That only tips the balance
    // between keys that share their notes (relative major and minor).
    const double openingWeight = openingMax > 0.0 ? 0.2 : 0.0;
    double fit[24], scores[24];

    for (int shift = 0; shift < 12; ++shift)
    {
        fit[shift] = tkCorrelation (chroma, major, shift);
        fit[12 + shift] = tkCorrelation (chroma, minor, shift);
        scores[shift] = fit[shift] + openingWeight * tkCorrelation (opening, majorTriad, shift);
        scores[12 + shift] = fit[12 + shift] + openingWeight * tkCorrelation (opening, minorTriad, shift);
    }

    int best = 0;

    for (int i = 1; i < 24; ++i)
        if (scores[i] > scores[best])
            best = i;

    if (fit[best] < 0.5)
        return {};

    return tkKeyNames[best];
}

// ---------------------------------------------------------------------------- entry points

// Quick tempo from the kept section, so the column fills immediately. A closer
// reading replaces it. A short or unpulsed clip stays at 0, which the BPM
// column leaves blank.
inline double detectBpm (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd)
{
    return tkTempo (audio, sampleRate, regionStart, regionEnd, 20.0);
}

// Closer tempo reading over a longer stretch of the kept section.
inline double detectBpmDetailed (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd)
{
    return tkTempo (audio, sampleRate, regionStart, regionEnd, 60.0);
}

// Key of the kept section. Noise, drums, and a clip with no clear pitch stay blank.
inline juce::String detectKey (const juce::AudioBuffer<float>& audio, double sampleRate, int regionStart, int regionEnd,
                        double concertA = 440.0)
{
    return tkKey (audio, sampleRate, regionStart, regionEnd, concertA, 96);
}

inline juce::String bpmText (double bpm)
{
    if (bpm < 40.0 || bpm > 240.0)
        return {};

    const double nearest = std::round (bpm);

    if (std::abs (bpm - nearest) <= 0.15)
        return juce::String ((int) nearest);

    return juce::String (bpm, 1);
}

inline juce::String lengthFieldText (const Clip& clip)
{
    if (clip.lengthText.isNotEmpty())
        return clip.lengthText;

    const double shown = clip.audio != nullptr && clip.sampleRate > 0.0
                             ? (double) (keptEnd (clip) - keptStart (clip)) / clip.sampleRate
                             : clip.seconds;

    if (shown <= 0.0)
        return {};

    return juce::String (shown, shown >= 10.0 ? 1 : 2) + " s";
}

inline juce::String rateFieldText (const Clip& clip)
{
    if (clip.rateText.isNotEmpty())
        return clip.rateText;

    return shortSampleRate (clip.sampleRate);
}

inline juce::String bitFieldText (const Clip& clip)
{
    if (clip.bitText.isNotEmpty())
        return clip.bitText;

    if (clip.bitDepth <= 0)
        return {};

    return juce::String (clip.bitDepth) + (clip.bitFloat ? "f" : "");
}

inline void upsertFieldTag (std::vector<FileTag>& tags, const juce::String& label, juce::String value)
{
    value = value.trim();

    for (size_t i = 0; i < tags.size(); ++i)
    {
        if (! tags[i].label.equalsIgnoreCase (label))
            continue;

        if (value.isEmpty())
            tags.erase (tags.begin() + (std::ptrdiff_t) i);
        else
        {
            tags[i].label = label;
            tags[i].value = value.substring (0, 2000);
        }

        return;
    }

    if (value.isEmpty() || (int) tags.size() >= 40)
        return;

    tags.push_back ({ label, value.substring (0, 2000) });
}

// Type, Length, BPM, Key, Rate, and Bit stay in Metadata whether the reading
// was automatic or typed into the list.
inline void syncFieldTags (Clip& clip)
{
    upsertFieldTag (clip.fileTags, "Type", clip.kind);
    upsertFieldTag (clip.fileTags, "Length", lengthFieldText (clip));
    upsertFieldTag (clip.fileTags, "BPM", bpmText (clip.bpm));
    upsertFieldTag (clip.fileTags, "Key", clip.key);
    upsertFieldTag (clip.fileTags, "Rate", rateFieldText (clip));
    upsertFieldTag (clip.fileTags, "Bit", bitFieldText (clip));
}

inline bool textHasDigit (const juce::String& text)
{
    return text.containsAnyOf ("0123456789");
}

inline bool parseBpmField (juce::String text, double& bpm)
{
    text = text.trim();

    if (text.endsWithIgnoreCase ("bpm"))
        text = text.dropLastCharacters (3).trim();

    if (! textHasDigit (text))
        return false;

    bpm = text.getDoubleValue();
    return bpm >= 40.0 && bpm <= 240.0;
}

inline bool parseRateField (juce::String text, double& hz)
{
    text = text.trim().toLowerCase().replace (" ", "");
    auto kilo = false;

    if (text.endsWith ("khz"))
    {
        kilo = true;
        text = text.dropLastCharacters (3);
    }
    else if (text.endsWith ("hz"))
    {
        text = text.dropLastCharacters (2);
    }
    else if (text.endsWithChar ('k'))
    {
        kilo = true;
        text = text.dropLastCharacters (1);
    }

    if (! textHasDigit (text))
        return false;

    hz = text.getDoubleValue();

    if (kilo)
        hz *= 1000.0;

    return hz >= 8000.0 && hz <= 192000.0;
}

inline bool parseLengthField (juce::String text, double& seconds)
{
    text = text.trim().toLowerCase();

    if (text.endsWith ("seconds"))
        text = text.dropLastCharacters (7).trim();
    else if (text.endsWith ("sec"))
        text = text.dropLastCharacters (3).trim();
    else if (text.endsWithChar ('s'))
        text = text.dropLastCharacters (1).trim();

    if (! textHasDigit (text))
        return false;

    seconds = text.getDoubleValue();
    return seconds >= 0.02 && seconds <= 3600.0;
}

inline bool parseBitField (juce::String text, int& depth, bool& isFloat)
{
    text = text.trim().toLowerCase().replace (" ", "").replace ("-bit", "").replace ("bit", "");
    isFloat = text.contains ("float") || text.containsChar ('f');
    text = text.replace ("float", "").replace ("f", "");

    if (text == "16")
    {
        depth = 16;
        isFloat = false;
        return true;
    }

    if (text == "24")
    {
        depth = 24;
        isFloat = false;
        return true;
    }

    if (text == "32")
    {
        depth = 32;
        return true;
    }

    return false;
}

inline juce::String clipDescription (const Clip& clip)
{
    for (const auto& tag : clip.fileTags)
        if (tag.label.equalsIgnoreCase ("Description"))
            return flattenTag (tag.value);

    return {};
}

inline juce::String frequencyText (double hz)
{
    if (hz <= 0.0)
        return "-";

    if (hz >= 1000.0)
    {
        const int decimals = hz >= 10000.0 ? 1 : 2;
        return juce::String (hz / 1000.0, decimals) + " kHz";
    }

    if (hz >= 100.0)
        return juce::String (juce::roundToInt (hz)) + " Hz";

    return juce::String (hz, 1) + " Hz";
}

inline juce::String cropCaption (const Clip& clip)
{
    if (clip.audio == nullptr || clip.sampleRate <= 0.0)
        return clip.name;

    const double start = (double) keptStart (clip) / clip.sampleRate;
    const double end = (double) keptEnd (clip) / clip.sampleRate;
    return juce::String (start, 2) + " s  -  " + juce::String (end, 2) + " s    " + clip.name;
}

inline juce::String iconSvgText (const juce::String& filename)
{
    for (int i = 0; i < BugIcons::namedResourceListSize; ++i)
    {
        if (filename != juce::String (BugIcons::originalFilenames[i]))
            continue;

        int size = 0;

        if (const auto* data = BugIcons::getNamedResource (BugIcons::namedResourceList[i], size))
            if (size > 0)
                return juce::String::fromUTF8 (data, size);
    }

    auto file = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile (filename);

    if (! file.existsAsFile())
        file = juce::File::getCurrentWorkingDirectory().getChildFile (filename);

    return file.loadFileAsString();
}

inline std::unique_ptr<juce::Drawable> loadIcon (const juce::String& filename, juce::Colour colour, bool solid)
{
    auto text = iconSvgText (filename);
    if (text.isEmpty())
        return {};

    const auto hex = "#" + colour.toDisplayString (false);
    text = text.replace ("currentColor", hex);

    // Closed shapes are stroked outlines in the SVG. Fill them so arrows, the house,
    // the folder, and a saved star read as solid icons. Open strokes (refresh, menu, unsaved star) stay strokes.
    if (solid)
    {
        text = text.replace ("fill=\"none\"", "fill=\"" + hex + "\"");
        text = text.replace ("stroke=\"" + hex + "\"", "stroke=\"none\"");
    }

    return juce::Drawable::createFromSVGString (text);
}

inline void applyIcon (juce::DrawableButton& button, const juce::String& filename, bool solid,
                juce::Colour colour = juce::Colour (0xffe7e9ea))
{
    const auto normal = loadIcon (filename, colour, solid);
    const auto over = loadIcon (filename, juce::Colour (0xffffffff), solid);
    if (normal != nullptr)
        button.setImages (normal.get(), over != nullptr ? over.get() : normal.get(), over.get());
}

inline juce::String exportMarkText (const Clip& clip)
{
    juce::String text;

    if (clip.normalize)
        text << "N";

    if (clip.mono)
    {
        if (text.isNotEmpty())
            text << " ";

        text << "M";
    }

    if (clip.spread)
    {
        if (text.isNotEmpty())
            text << " ";

        text << "S";
    }

    if (clip.dither != 0)
    {
        if (text.isNotEmpty())
            text << " ";

        text << "D";
    }

    return text;
}

inline juce::Font exportMarkFont()
{
    return juce::Font (juce::FontOptions (13.5f)).boldened();
}

// The name moves right of the bold N, M, and D letters, plus a 6px gap.
inline int exportMarkAdvance (const Clip& clip)
{
    const auto text = exportMarkText (clip);

    if (text.isEmpty())
        return 0;

    return juce::GlyphArrangement::getStringWidthInt (exportMarkFont(), text) + 6;
}

class NameEditor : public juce::TextEditor
{
public:
    std::function<void (juce::String)> onCommit;
    std::function<void()> onCancel;

    NameEditor()
    {
        setMultiLine (false);
        setReturnKeyStartsNewLine (false);
        setScrollbarsShown (false);
        setPopupMenuEnabled (false);
        setSelectAllWhenFocused (false);
        setOpaque (false);
        setJustification (juce::Justification::centredLeft);
        setFont (juce::FontOptions (13.5f));
        setBorder ({});
        setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::textColourId, juce::Colour (0xffe7e9ea));
        setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff6e7681));
        setColour (juce::TextEditor::highlightedTextColourId, juce::Colour (0xffe7e9ea));
        setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::CaretComponent::caretColourId, juce::Colour (0xffe7e9ea));
        onReturnKey = [this] { commit(); };
        onEscapeKey = [this] { cancel(); };
        onFocusLost = [this] { commit(); };
    }

    bool isFinished() const { return finished; }

    void markFinished()
    {
        finished = true;
        onCommit = nullptr;
        onCancel = nullptr;
    }

    void commit()
    {
        if (finished)
            return;

        finished = true;
        const auto text = getText();
        auto callback = std::move (onCommit);
        onCommit = nullptr;
        onCancel = nullptr;

        if (callback != nullptr)
            callback (text);
    }

    void cancel()
    {
        if (finished)
            return;

        finished = true;
        onCommit = nullptr;
        auto callback = std::move (onCancel);

        if (callback != nullptr)
            callback();
    }

    void setNameIndent (int indent)
    {
        nameIndent = juce::jmax (0, indent);

        if (getLeftIndent() != nameIndent || getTopIndent() != 0)
            setIndents (nameIndent, 0);
    }

    void resized() override
    {
        // centredLeft already centres the glyphs in the row, the same way the
        // painted name does. A top indent centres them a second time and drops
        // the line. nameIndent keeps the name to the right of the bold N, M, and D.
        if (getLeftIndent() != nameIndent || getTopIndent() != 0)
            setIndents (nameIndent, 0);
        else
            juce::TextEditor::resized();
    }

private:
    int nameIndent = 6;
    bool finished = false;
};

inline bool propertyBool (const juce::DynamicObject& object, const char* name)
{
    const auto value = object.getProperty (name);
    if (value.isBool())
        return (bool) value;
    if (value.isDouble() || value.isInt() || value.isInt64())
        return (int) value != 0;
    return value.toString().equalsIgnoreCase ("true");
}

inline float storedFxUnit (const juce::DynamicObject& stored, const char* key, float fallback)
{
    if (! stored.hasProperty (key))
        return fallback;

    return (float) juce::jlimit (0.0, 1.0, (double) stored.getProperty (key));
}

inline void readClipFx (Clip& clip, const juce::DynamicObject& stored)
{
    clip.fxType = juce::jlimit (0, 3, (int) stored.getProperty ("fxType"));

    if (stored.hasProperty ("fxReverbOn") || stored.hasProperty ("fxDelayOn") || stored.hasProperty ("fxChorusOn"))
    {
        clip.fxReverbOn = propertyBool (stored, "fxReverbOn");
        clip.fxReverbMix = storedFxUnit (stored, "fxReverbMix", 0.28f);
        clip.fxReverbA = storedFxUnit (stored, "fxReverbA", 0.55f);
        clip.fxReverbB = storedFxUnit (stored, "fxReverbB", 0.35f);
        clip.fxDelayOn = propertyBool (stored, "fxDelayOn");
        clip.fxDelayMix = storedFxUnit (stored, "fxDelayMix", 0.28f);
        clip.fxDelayA = storedFxUnit (stored, "fxDelayA", 0.55f);
        clip.fxDelayB = storedFxUnit (stored, "fxDelayB", 0.35f);
        clip.fxChorusOn = propertyBool (stored, "fxChorusOn");
        clip.fxChorusMix = storedFxUnit (stored, "fxChorusMix", 0.28f);
        clip.fxChorusA = storedFxUnit (stored, "fxChorusA", 0.55f);
        clip.fxChorusB = storedFxUnit (stored, "fxChorusB", 0.35f);
        const int shown = stored.hasProperty ("fxShown") ? (int) stored.getProperty ("fxShown") : 1;
        clip.fxShown = juce::jlimit (1, 3, shown);
    }
    else
    {
        const int kind = juce::jlimit (0, 3, (int) stored.getProperty ("fxKind"));
        const bool on = propertyBool (stored, "fxOn");
        const float mix = storedFxUnit (stored, "fxMix", 0.28f);
        const float a = storedFxUnit (stored, "fxA", 0.55f);
        const float b = storedFxUnit (stored, "fxB", 0.35f);
        clip.fxShown = kind >= 1 && kind <= 3 ? kind : 1;

        if (kind == 1)
        {
            clip.fxReverbOn = on;
            clip.fxReverbMix = mix;
            clip.fxReverbA = a;
            clip.fxReverbB = b;
        }
        else if (kind == 2)
        {
            clip.fxDelayOn = on;
            clip.fxDelayMix = mix;
            clip.fxDelayA = a;
            clip.fxDelayB = b;
        }
        else if (kind == 3)
        {
            clip.fxChorusOn = on;
            clip.fxChorusMix = mix;
            clip.fxChorusA = a;
            clip.fxChorusB = b;
        }
    }

    clip.fxExtra = stored.getProperty ("fxExtra").toString();
    clip.fxKind = clip.fxShown;
    clip.fxOn = clip.fxReverbOn || clip.fxDelayOn || clip.fxChorusOn;
    const bool delayShown = clip.fxShown == 2;
    const bool chorusShown = clip.fxShown == 3;
    clip.fxMix = chorusShown ? clip.fxChorusMix : (delayShown ? clip.fxDelayMix : clip.fxReverbMix);
    clip.fxA = chorusShown ? clip.fxChorusA : (delayShown ? clip.fxDelayA : clip.fxReverbA);
    clip.fxB = chorusShown ? clip.fxChorusB : (delayShown ? clip.fxDelayB : clip.fxReverbB);
}

inline void writeClipFx (juce::DynamicObject& item, const Clip& clip)
{
    item.setProperty ("fxKind", clip.fxShown);
    item.setProperty ("fxType", clip.fxType);
    item.setProperty ("fxMix", clip.fxMix);
    item.setProperty ("fxA", clip.fxA);
    item.setProperty ("fxB", clip.fxB);
    item.setProperty ("fxOn", clip.fxReverbOn || clip.fxDelayOn || clip.fxChorusOn);
    item.setProperty ("fxShown", clip.fxShown);
    item.setProperty ("fxReverbOn", clip.fxReverbOn);
    item.setProperty ("fxReverbMix", clip.fxReverbMix);
    item.setProperty ("fxReverbA", clip.fxReverbA);
    item.setProperty ("fxReverbB", clip.fxReverbB);
    item.setProperty ("fxDelayOn", clip.fxDelayOn);
    item.setProperty ("fxDelayMix", clip.fxDelayMix);
    item.setProperty ("fxDelayA", clip.fxDelayA);
    item.setProperty ("fxDelayB", clip.fxDelayB);
    item.setProperty ("fxChorusOn", clip.fxChorusOn);
    item.setProperty ("fxChorusMix", clip.fxChorusMix);
    item.setProperty ("fxChorusA", clip.fxChorusA);
    item.setProperty ("fxChorusB", clip.fxChorusB);
    item.setProperty ("fxExtra", clip.fxExtra);
}

inline FxSettings fxSettingsFromClip (const Clip& clip)
{
    FxSettings settings;
    settings.reverb.on = clip.fxReverbOn;
    settings.reverb.type = clip.fxType;
    settings.reverb.mix = clip.fxReverbMix;
    settings.reverb.a = clip.fxReverbA;
    settings.reverb.b = clip.fxReverbB;
    settings.delay.on = clip.fxDelayOn;
    settings.delay.mix = clip.fxDelayMix;
    settings.delay.a = clip.fxDelayA;
    settings.delay.b = clip.fxDelayB;
    settings.chorus.on = clip.fxChorusOn;
    settings.chorus.mix = clip.fxChorusMix;
    settings.chorus.a = clip.fxChorusA;
    settings.chorus.b = clip.fxChorusB;
    unpackFxExtra (clip.fxExtra, settings);
    settings.type = clip.fxType;
    settings.kind = clip.fxShown;
    settings.on = settings.layered();
    settings.mix = clip.fxMix;
    settings.a = clip.fxA;
    settings.b = clip.fxB;
    return settings;
}

inline void applyFxSettings (Clip& clip, const FxSettings& settings, int shownKind)
{
    clip.fxType = juce::jlimit (0, 3, settings.reverb.type);
    clip.fxReverbOn = settings.reverb.on;
    clip.fxReverbMix = settings.reverb.mix;
    clip.fxReverbA = settings.reverb.a;
    clip.fxReverbB = settings.reverb.b;
    clip.fxDelayOn = settings.delay.on;
    clip.fxDelayMix = settings.delay.mix;
    clip.fxDelayA = settings.delay.a;
    clip.fxDelayB = settings.delay.b;
    clip.fxChorusOn = settings.chorus.on;
    clip.fxChorusMix = settings.chorus.mix;
    clip.fxChorusA = settings.chorus.a;
    clip.fxChorusB = settings.chorus.b;
    const auto plainMore = FxLayer().packMore();
    clip.fxExtra = (settings.delay.type == 0 && settings.chorus.type == 0 && settings.harmony.isDefault()
                    && settings.reverb.packMore() == plainMore && settings.delay.packMore() == plainMore
                    && settings.chorus.packMore() == plainMore)
                       ? juce::String() : packFxExtra (settings);
    clip.fxShown = juce::jlimit (1, 3, shownKind);
    clip.fxKind = clip.fxShown;
    clip.fxOn = clip.fxReverbOn || clip.fxDelayOn || clip.fxChorusOn;
    const FxLayer& layer = clip.fxShown == 2 ? settings.delay : (clip.fxShown == 3 ? settings.chorus : settings.reverb);
    clip.fxMix = layer.mix;
    clip.fxA = layer.a;
    clip.fxB = layer.b;
}

inline void loadFieldEdits (Clip& clip, const juce::DynamicObject& stored)
{
    clip.kindEdited = propertyBool (stored, "kindEdited");
    clip.bpmEdited = propertyBool (stored, "bpmEdited");
    clip.keyEdited = propertyBool (stored, "keyEdited");
    clip.lengthText = stored.getProperty ("lengthText").toString();
    clip.rateText = stored.getProperty ("rateText").toString();
    clip.quality = stored.getProperty ("quality").toString();
    clip.bitText = stored.getProperty ("bitText").toString();
}

inline void saveFieldEdits (juce::DynamicObject& item, const Clip& clip)
{
    item.setProperty ("kindEdited", clip.kindEdited);
    item.setProperty ("bpmEdited", clip.bpmEdited);
    item.setProperty ("keyEdited", clip.keyEdited);
    item.setProperty ("lengthText", clip.lengthText);
    item.setProperty ("rateText", clip.rateText);
    item.setProperty ("quality", clip.quality);
    item.setProperty ("bitText", clip.bitText);
}

#if JUCE_MAC
inline juce::File chromiumProfileFolderImpl()
{
    auto folder = appDataFolder().getChildFile ("Chromium");
    folder.createDirectory();
    return folder;
}
#endif

} // namespace MainHelpers

namespace MainHelpers
{
inline void paintShadedFace (juce::Graphics& g, juce::Rectangle<int> bounds, bool over, bool down, juce::Colour border)
{
    auto top = down ? juce::Colour (0xff050505) : juce::Colour (0xff2a2e32);
    auto bottom = down ? juce::Colour (0xff141618) : juce::Colour (0xff060606);
    if (over && ! down)
        top = juce::Colour (0xff3a4046);

    // Face stays inside the 1px frame so a hover cannot cover it.
    auto face = bounds.reduced (1);

    if (! face.isEmpty())
    {
        g.setGradientFill (juce::ColourGradient (top, (float) face.getX(), (float) face.getY(),
                                                 bottom, (float) face.getX(), (float) face.getBottom(), false));
        g.fillRect (face);
    }

    g.setColour (border);
    g.drawRect (bounds);
}

inline void paintShadedFace (juce::Graphics& g, juce::Rectangle<int> bounds, bool over, bool down)
{
    const auto border = down ? juce::Colour (0xff545d63)
                              : (over ? juce::Colour (0xff9197a1) : juce::Colour (0xff6e7681));
    paintShadedFace (g, bounds, over, down, border);
}

} // namespace MainHelpers

class CaptionCloseButton : public juce::Button
{
public:
    CaptionCloseButton() : juce::Button ("close")
    {
        setMouseClickGrabsKeyboardFocus (false);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        if (highlighted || down)
        {
            g.setColour (juce::Colour (0xff1a1a1a));
            g.fillRect (getLocalBounds());
        }

        g.setColour (highlighted ? juce::Colours::white : juce::Colour (0xffe7e9ea));
        const float padX = (float) getWidth() * 0.36f;
        const float padY = (float) getHeight() * 0.34f;
        auto area = getLocalBounds().toFloat().reduced (padX, padY);
        g.drawLine (area.getX(), area.getY(), area.getRight(), area.getBottom(), 1.3f);
        g.drawLine (area.getRight(), area.getY(), area.getX(), area.getBottom(), 1.3f);
    }
};

class MainComponent::Theme : public juce::LookAndFeel_V4
{
public:
    // The text editor's caret: a code line is a whole line tall, so the caret is cut to a little
    // over the letters, centred on them, instead of running from line to line.
    struct ShortCaret : juce::CaretComponent
    {
        using juce::CaretComponent::CaretComponent;

        void setCaretPosition (const juce::Rectangle<int>& where) override
        {
            const int tall = juce::jmax (4, juce::roundToInt ((float) where.getHeight() * 0.78f));
            juce::CaretComponent::setCaretPosition (where.withSizeKeepingCentre (where.getWidth(), tall).translated (0, juce::roundToInt ((float) where.getHeight() * 0.04f)));
        }
    };

    juce::CaretComponent* createCaretComponent (juce::Component* keyFocusOwner) override
    {
        if (dynamic_cast<juce::CodeEditorComponent*> (keyFocusOwner) != nullptr)
            return new ShortCaret (keyFocusOwner);

        return juce::LookAndFeel_V4::createCaretComponent (keyFocusOwner);
    }

    Theme()
    {
        const auto text = juce::Colour (0xffe7e9ea);
        const auto title = juce::Colour (0xffd4d6dc);
        const auto sub = juce::Colour (0xff9197a1);
        const auto border = juce::Colour (0xff6e7681);
        const auto face = juce::Colour (0xff0c0c0c);
        const auto black = juce::Colour (0xff000000);

        setColour (juce::TextButton::buttonColourId, face);
        setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff22282a));
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, text);
        setColour (juce::ComboBox::backgroundColourId, face);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::arrowColourId, text);
        setColour (juce::TextEditor::backgroundColourId, black);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::outlineColourId, border);
        setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff9197a1));
        setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff2e3438));
        setColour (juce::CaretComponent::caretColourId, text);
        setColour (juce::Label::textColourId, sub);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, text);
        setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (0xff545d63));
        setColour (juce::ScrollBar::thumbColourId, border);
        setColour (juce::ScrollBar::trackColourId, black);
        setColour (juce::ScrollBar::backgroundColourId, black);
        setColour (juce::PopupMenu::backgroundColourId, face);
        setColour (juce::PopupMenu::textColourId, title);
        setColour (juce::PopupMenu::headerTextColourId, title);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff1a1a1a));
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::AlertWindow::backgroundColourId, face);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, border);
        setColour (juce::ListBox::backgroundColourId, face);
        setColour (juce::ListBox::outlineColourId, juce::Colour (0xff22282a));
        setColour (juce::TableHeaderComponent::backgroundColourId, black);
        setColour (juce::TableHeaderComponent::textColourId, title);
        setColour (juce::TableHeaderComponent::outlineColourId, juce::Colour (0xff22282a));
        setColour (juce::TableHeaderComponent::highlightColourId, juce::Colour (0xff22282a));
        setColour (juce::DrawableButton::backgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::DrawableButton::backgroundOnColourId, juce::Colours::transparentBlack);
    }

    juce::Button* createDocumentWindowButton (int buttonType) override
    {
        if (buttonType == juce::DocumentWindow::closeButton)
            return new CaptionCloseButton();

        return juce::LookAndFeel_V4::createDocumentWindowButton (buttonType);
    }

    void drawDocumentWindowTitleBar (juce::DocumentWindow& window, juce::Graphics& g,
                                     int width, int height, int titleSpaceX, int titleSpaceW,
                                     const juce::Image*, bool) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (juce::Colour (0xff22282a));
        g.fillRect (0, height - 1, width, 1);
        g.setColour (window.findColour (juce::DocumentWindow::textColourId));
        g.setFont (juce::Font (juce::FontOptions (14.5f)));
        g.drawFittedText (window.getName(), titleSpaceX + 14, 0, juce::jmax (0, titleSpaceW - 14), height,
                          juce::Justification::centredLeft, 1);
    }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar& scrollbar, int x, int y, int width, int height,
                        bool isScrollbarVertical, int thumbStartPosition, int thumbSize,
                        bool isMouseOver, bool isMouseDown) override
    {
        g.setColour (scrollbar.findColour (juce::ScrollBar::backgroundColourId));
        g.fillAll();
        juce::LookAndFeel_V4::drawScrollbar (g, scrollbar, x, y, width, height, isScrollbarVertical,
                                             thumbStartPosition, thumbSize, isMouseOver, isMouseDown);
    }

    void drawCornerResizer (juce::Graphics& g, int width, int height, bool isMouseOver, bool isMouseDragging) override
    {
        const float thickness = juce::jmin ((float) width, (float) height) * 0.08f;
        g.setColour (isMouseOver || isMouseDragging ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));

        for (float i = 0.35f; i < 1.0f; i += 0.28f)
            g.drawLine ((float) width * i, (float) height, (float) width, (float) height * i, thickness);
    }

    void drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header) override
    {
        g.fillAll (header.findColour (juce::TableHeaderComponent::backgroundColourId));
        g.setColour (header.findColour (juce::TableHeaderComponent::outlineColourId));
        auto bounds = header.getLocalBounds();
        g.fillRect (bounds.removeFromBottom (1));

        for (int i = header.getNumColumns (true); --i >= 0;)
            g.fillRect (header.getColumnPosition (i).removeFromRight (1));
    }

    void drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent& header,
                                const juce::String& columnName, int /*columnId*/,
                                int width, int height, bool isMouseOver, bool isMouseDown,
                                int columnFlags) override
    {
        const bool hot = isMouseOver || isMouseDown;

        if (hot)
        {
            // Leave the column rule and the header line. Slate, so a hovered header does
            // not look like a selected clip row.
            g.setColour (juce::Colour (0xff22282a));
            g.fillRect (0, 0, juce::jmax (0, width - 1), juce::jmax (0, height - 1));
        }

        auto area = juce::Rectangle<int> (width, height).reduced (4, 0);
        const auto headerFont = juce::Font (juce::FontOptions ((float) height * 0.5f).withStyle ("Bold"));
        g.setColour (hot ? juce::Colour (0xffe7e9ea)
                         : header.findColour (juce::TableHeaderComponent::textColourId));
        g.setFont (headerFont);
        g.drawFittedText (columnName, area, juce::Justification::centredLeft, 1);
        juce::ignoreUnused (columnFlags);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                               bool highlighted, bool down) override
    {
        const bool toolEdge = (bool) button.getProperties()["darkEdge"];
        const bool faceDown = down || button.getToggleState();
        // The audio tools keep the same dark rule as the work-area separators.
        // A real press still uses the pushed edge. Other buttons stay as they were.
        auto border = juce::Colour (0xff6e7681);

        if (down)
            border = juce::Colour (0xff545d63);
        else if (toolEdge)
            border = highlighted ? juce::Colour (0xff9197a1) : juce::Colour (0xff22282a);
        else if (faceDown)
            border = juce::Colour (0xff545d63);
        else if (highlighted)
            border = juce::Colour (0xff9197a1);

        paintShadedFace (g, button.getLocalBounds(), highlighted, faceDown, border);
    }

    // Button words at their full width, never squeezed narrower. A button too small for its
    // word shows what fits and ends in dots, so the place to fix is the button's size.
    void drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool) override
    {
        const auto font = getTextButtonFont (button, button.getHeight());
        g.setFont (font);
        g.setColour (button.findColour (button.getToggleState() ? juce::TextButton::textColourOnId
                                                                : juce::TextButton::textColourOffId)
                         .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
        const int side = juce::jmin (6, juce::jmax (2, button.getWidth() / 10));
        g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (side, 2),
                          juce::Justification::centred, 1, 1.0f);
    }

    void drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                       int, int, int, int, juce::ComboBox& box) override
    {
        if (box.isTextEditable())
        {
            // One to type in: a square, sunken field like a text box, with the arrow in its own
            // shaded end, so it reads as typed into or picked from.
            const auto field = juce::Rectangle<int> (width, height);
            const bool typing = box.hasKeyboardFocus (true);
            g.setColour (juce::Colour (0xff0b0d10));
            g.fillRect (field);
            paintShadedFace (g, field.withTrimmedLeft (width - 28), box.isMouseOver(), isButtonDown);
            g.setColour (juce::Colour (0xff3a3f47));
            g.fillRect (width - 28, 1, 1, height - 2);
            g.setColour (typing ? juce::Colour (0xffb8bec7) : box.isMouseOver (true) ? juce::Colour (0xff7a818c) : juce::Colour (0xff4f5560));
            g.drawRect (field, 1);
        }
        else
        {
            paintShadedFace (g, juce::Rectangle<int> (width, height), box.isMouseOver(), isButtonDown);
        }

        juce::Rectangle<float> arrowZone ((float) width - 24.0f, 0.0f, 16.0f, (float) height);
        const float mid = arrowZone.getCentreY();
        juce::Path path;
        path.startNewSubPath (arrowZone.getX() + 2.0f, mid - 2.5f);
        path.lineTo (arrowZone.getCentreX(), mid + 2.5f);
        path.lineTo (arrowZone.getRight() - 2.0f, mid - 2.5f);
        g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 0.9f : 0.35f));
        g.strokePath (path, juce::PathStrokeType (1.6f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (2, 1, box.getWidth() - 30, box.getHeight() - 2);
        label.setBorderSize (juce::BorderSize<int> (1, box.isTextEditable() ? 6 : 12, 1, 4));
        // A text cursor over a box you can type in.
        label.setMouseCursor (box.isTextEditable() ? juce::MouseCursor::IBeamCursor : juce::MouseCursor::NormalCursor);
        label.setJustificationType (juce::Justification::centredLeft);
        label.setFont (getComboBoxFont (box));
        // A long device name used to squash the letters. Keep them full width
        // and let the end ellipsize when the box cannot grow.
        label.setMinimumHorizontalScale (1.0f);
    }

    int getSliderThumbRadius (juce::Slider&) override
    {
        return 2;
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& slider) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            juce::LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
            return;
        }

        const float trackH = 4.0f;
        auto track = juce::Rectangle<float> ((float) x, (float) y + ((float) height - trackH) * 0.5f,
                                             (float) width, trackH);
        g.setColour (juce::Colour (0xff2e3438));
        g.fillRect (track);

        const float thumbW = 3.0f;
        const float pos = juce::jlimit (track.getX(), track.getRight(), sliderPos);
        const float proportion = (float) slider.valueToProportionOfLength (slider.getValue());
        float fillRight = pos + thumbW * 0.5f;

        if (proportion >= 0.999f)
            fillRight = track.getRight();

        // Same grey as the play and pause plates. The light bar is only while
        // the level is being moved.
        const bool moving = slider.isMouseButtonDown()
                         || static_cast<bool> (slider.getProperties()["levelHot"]);
        const bool over = slider.isMouseOver() && ! moving;
        const auto ink = moving ? juce::Colour (0xffe7e9ea)
                                 : (over ? juce::Colour (0xff9197a1) : juce::Colour (0xff6e7681));
        g.setColour (ink);
        g.fillRect (track.withRight (juce::jmin (track.getRight(), fillRight)));

        const float thumbX = proportion >= 0.999f ? track.getRight() - thumbW
                                                   : pos - thumbW * 0.5f;
        g.fillRect (juce::Rectangle<float> (thumbX, (float) y + ((float) height - 12.0f) * 0.5f, thumbW, 12.0f));
    }

    juce::Font getMenuBarFont (juce::MenuBarComponent&, int, const juce::String&) override
    {
        return juce::Font (juce::FontOptions (14.5f));
    }

    void drawMenuBarBackground (juce::Graphics& g, int, int, bool, juce::MenuBarComponent&) override
    {
        g.fillAll (juce::Colour (0xff000000));
    }

    int getMenuBarItemWidth (juce::MenuBarComponent& bar, int itemIndex, const juce::String& itemText) override
    {
        const int textW = juce::GlyphArrangement::getStringWidthInt (getMenuBarFont (bar, itemIndex, itemText), itemText);
        return textW + (itemIndex == 0 ? 12 : 14);
    }

    void drawMenuBarItem (juce::Graphics& g, int width, int height,
                          int itemIndex, const juce::String& itemText,
                          bool isMouseOverItem, bool isMenuOpen,
                          bool, juce::MenuBarComponent& menuBar) override
    {
        if (! menuBar.isEnabled())
        {
            g.setColour (menuBar.findColour (juce::PopupMenu::textColourId).withMultipliedAlpha (0.5f));
        }
        else if (isMenuOpen || isMouseOverItem)
        {
            g.fillAll (menuBar.findColour (juce::PopupMenu::highlightedBackgroundColourId));
            g.setColour (menuBar.findColour (juce::PopupMenu::highlightedTextColourId));
        }
        else
        {
            g.setColour (menuBar.findColour (juce::PopupMenu::textColourId));
        }

        const int left = itemIndex == 0 ? 4 : 8;
        g.setFont (getMenuBarFont (menuBar, itemIndex, itemText));
        g.drawFittedText (itemText, left, 0, juce::jmax (0, width - left), height, juce::Justification::centredLeft, 1);
    }

    // Open under the box every time. The default pins the ticked row onto the
    // control, which slides the whole menu up when a lower item is selected.
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox& box, juce::Label& label) override
    {
        juce::ignoreUnused (label);
        return juce::PopupMenu::Options().withTargetComponent (&box)
                                         .withInitiallySelectedItem (box.getSelectedId())
                                         .withMinimumWidth (box.getWidth())
                                         .withMaximumNumColumns (1)
                                         .withStandardItemHeight (box.getHeight())
                                         .withPreferredPopupDirection (juce::PopupMenu::Options::PopupDirection::downwards);
    }

    juce::Font getPopupMenuFont() override
    {
        return juce::Font (juce::FontOptions (14.5f));
    }

    int getPopupMenuBorderSize() override
    {
        return 1;
    }

    void drawPopupMenuBackground (juce::Graphics& g, int width, int height) override
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        g.setColour (juce::Colour (0xff6e7681));
        g.drawRect (0, 0, width, height);
    }

    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator,
                                    int standardMenuItemHeight, int& idealWidth, int& idealHeight) override
    {
        if (isSeparator)
        {
            idealWidth = 50;
            idealHeight = 9;
            return;
        }

        const auto font = getPopupMenuFont();
        idealHeight = standardMenuItemHeight > 0 ? standardMenuItemHeight : 32;
        idealWidth = juce::GlyphArrangement::getStringWidthInt (font, text) + idealHeight + 24;
    }

    void drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
                            bool hasSubMenu, const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColourToUse) override
    {
        if (isSeparator)
        {
            auto line = area.reduced (8, 0);
            g.setColour (juce::Colour (0xff22282a));
            g.fillRect (line.getX(), line.getCentreY(), line.getWidth(), 1);
            return;
        }

        const auto textColour = textColourToUse == nullptr ? findColour (juce::PopupMenu::textColourId)
                                                           : *textColourToUse;

        if (isHighlighted && isActive)
        {
            g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
            // The row is as wide as the menu. Leave the frame.
            const int frame = juce::jmax (0, getPopupMenuBorderSize());
            auto highlight = area;
            highlight.removeFromLeft (juce::jmin (frame, highlight.getWidth()));
            highlight.removeFromRight (juce::jmin (frame, highlight.getWidth()));
            g.fillRect (highlight);
            g.setColour (findColour (juce::PopupMenu::highlightedTextColourId));
        }
        else
        {
            g.setColour (textColour.withMultipliedAlpha (isActive ? 1.0f : 0.5f));
        }

        auto r = area.reduced (juce::jmin (6, area.getWidth() / 20), 0);
        const auto font = getPopupMenuFont();
        g.setFont (font);

        const int iconW = juce::jmin (r.getHeight(), 22);
        auto iconArea = r.removeFromLeft (iconW).toFloat();

        if (icon != nullptr)
        {
            icon->drawWithin (g, iconArea.reduced (2.0f),
                              juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize, 1.0f);
            r.removeFromLeft (4);
        }
        else if (text == "Desktop audio")
        {
            auto box = iconArea.reduced (iconArea.getWidth() * 0.28f, iconArea.getHeight() * 0.28f);
            g.drawRect (box, 1.2f);

            if (isTicked)
            {
                auto tick = getTickShape (1.0f);
                g.fillPath (tick, tick.getTransformToScaleToFit (box.reduced (2.0f), true));
            }

            r.removeFromLeft (4);
        }
        else if (isTicked)
        {
            auto tick = getTickShape (1.0f);
            g.fillPath (tick, tick.getTransformToScaleToFit (iconArea.reduced (iconArea.getWidth() * 0.22f,
                                                                              iconArea.getHeight() * 0.22f), true));
            r.removeFromLeft (4);
        }

        if (hasSubMenu)
        {
            const float arrowH = juce::jmin (10.0f, 0.45f * (float) area.getHeight());
            const float x = (float) r.removeFromRight ((int) arrowH + 6).getX();
            const float mid = (float) area.getCentreY();
            juce::Path path;
            path.startNewSubPath (x, mid - arrowH * 0.5f);
            path.lineTo (x + arrowH * 0.55f, mid);
            path.lineTo (x, mid + arrowH * 0.5f);
            g.strokePath (path, juce::PathStrokeType (1.4f));
        }

        g.drawFittedText (text, r, juce::Justification::centredLeft, 1);

        if (shortcutKeyText.isNotEmpty())
        {
            auto shortcutFont = font;
            shortcutFont.setHeight (shortcutFont.getHeight() * 0.85f);
            g.setFont (shortcutFont);
            g.drawText (shortcutKeyText, r, juce::Justification::centredRight, true);
        }
    }

    void fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor) override
    {
        const auto bg = editor.findColour (juce::TextEditor::backgroundColourId);

        if (bg.isTransparent())
            return;

        g.setColour (bg);
        g.fillRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, textEditorCorner (editor));
    }

    // Typing in a drop-down keeps the box square, as the drop-down is.
    static float textEditorCorner (juce::TextEditor& editor)
    {
        return editor.findParentComponentOfClass<juce::ComboBox>() != nullptr || editor.getProperties()["square"] ? 0.0f : 8.0f;
    }

    void drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor) override
    {
        if (! editor.isEnabled())
            return;

        const auto colour = editor.hasKeyboardFocus (true)
                                ? editor.findColour (juce::TextEditor::focusedOutlineColourId)
                                : editor.findColour (juce::TextEditor::outlineColourId);

        if (colour.isTransparent())
            return;

        g.setColour (colour);
        g.drawRoundedRectangle (0.5f, 0.5f, (float) width - 1.0f, (float) height - 1.0f, textEditorCorner (editor), 1.0f);
    }

    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&) override
    {
        g.setColour (juce::Colour (0xff000000));
        g.fillPath (path);
        g.setColour (juce::Colour (0xff6e7681));
        g.strokePath (path, juce::PathStrokeType (1.0f));
    }

    int getCallOutBoxBorderSize (const juce::CallOutBox&) override { return 10; }
    float getCallOutBoxCornerSize (const juce::CallOutBox&) override { return 8.0f; }
};

#include "AudioSettingsPanel.h"

#include "HotkeysPanel.h"

#include "MidiPanel.h"

#include "MetadataPanel.h"

#include "AboutPanel.h"

namespace MainHelpers
{
inline int gridThatFits (int beats, int unit, int preferred)
{
    static_assert (DrumRack::noGrid == KeyboardSynth::noGrid, "One value means No Grid for both editors.");

    // No Grid picks its own step size for any time signature.
    if (preferred == DrumRack::noGrid)
        return preferred;

    const int choices[] = { 1, 4, 8, 16, 32 };

    auto fits = [beats, unit] (int grid)
    {
        if (grid == 1)
            return unit > 0 && beats % unit == 0 && beats / unit >= 1
                && beats / unit <= DrumRack::gridSteps;

        return (grid == 4 || grid == 8 || grid == 16 || grid == 32)
            && grid >= unit && grid % unit == 0
            && beats * juce::jmax (1, grid / unit) <= DrumRack::gridSteps;
    };

    if (preferred != 1 && preferred != 4 && preferred != 8 && preferred != 16 && preferred != 32)
        preferred = 16;

    if (fits (preferred))
        return preferred;

    for (const int choice : choices)
        if (choice >= preferred && fits (choice))
            return choice;

    for (int index = 4; index >= 0; --index)
        if (fits (choices[index]))
            return choices[index];

    return 0;
}

// The mixer's faders and meters run from -60 dB (off) to +6 dB. 0 dB sits below the top,
// so a channel can be pushed louder and a meter shows going past 0.
inline constexpr double mixerTopDb = 6.0;
inline constexpr float mixerMaxGain = 1.9953f;

inline double mixerDbFromGain (double gain)
{
    if (gain <= 0.0000001)
        return -60.0;

    return juce::jlimit (-60.0, mixerTopDb, 20.0 * std::log10 (gain));
}

inline double mixerGainFromDb (double db)
{
    db = juce::jlimit (-60.0, mixerTopDb, db);

    if (db <= -60.0)
        return 0.0;

    return std::pow (10.0, db / 20.0);
}

inline double mixerQuantizeDb (double db)
{
    return juce::jlimit (-60.0, mixerTopDb, std::round (db * 10.0) / 10.0);
}

} // namespace MainHelpers

#include "MixerPanel.h"

namespace MainHelpers
{
inline float trackHzFromNorm (float norm);

inline float trackNormFromHz (float hz);

} // namespace MainHelpers

#include "ArrangeView.h"

inline EqSettings eqSettingsFromClip (const Clip& clip)
{
    EqSettings settings;
    settings.on = false;

    for (int index = 0; index < eqPointCount; ++index)
    {
        settings.point[index].on = clip.eqPointOn[index];
        settings.on = settings.on || settings.point[index].on;
        settings.point[index].type = clip.eqPointType[index];
        settings.point[index].hz = clip.eqPointHz[index];
        settings.point[index].gainDb = clip.eqPointDb[index];
        settings.point[index].q = clip.eqPointQ[index];
        settings.point[index].slope = eqNormalizeSlope (clip.eqPointSlope[index]);
    }

    return settings;
}

inline void writeToneTools (juce::DynamicObject& item, const Clip& clip)
{
    item.setProperty ("eqPointShown", clip.eqPointShown);

    for (int index = 0; index < eqPointCount; ++index)
    {
        const auto n = juce::String (index);
        const auto onKey = "eqP" + n + "on";
        const auto typeKey = "eqP" + n + "type";
        const auto hzKey = "eqP" + n + "hz";
        const auto dbKey = "eqP" + n + "db";
        const auto qKey = "eqP" + n + "q";
        item.setProperty (onKey, clip.eqPointOn[index]);
        item.setProperty (typeKey, clip.eqPointType[index]);
        item.setProperty (hzKey, clip.eqPointHz[index]);
        item.setProperty (dbKey, clip.eqPointDb[index]);
        item.setProperty (qKey, clip.eqPointQ[index]);
        item.setProperty ("eqP" + n + "slope", clip.eqPointSlope[index]);
    }

    item.setProperty ("limitOn", clip.limitOn);
    item.setProperty ("limitThreshold", clip.limitThreshold);
    item.setProperty ("limitRelease", clip.limitRelease);
    item.setProperty ("limitCeiling", clip.limitCeiling);
    item.setProperty ("limitGain", clip.limitGain);
    item.setProperty ("driveOn", clip.driveOn);
    item.setProperty ("driveAmount", clip.driveAmount);
    item.setProperty ("driveFilter", clip.driveFilter);
    item.setProperty ("driveMix", clip.driveMix);
    item.setProperty ("driveMode", clip.driveMode);
    item.setProperty ("driveWave", clip.driveWave);
    item.setProperty ("color", clip.color.pack());
}

inline void readToneTools (Clip& clip, const juce::DynamicObject& stored)
{
    if (! stored.hasProperty ("eqP0on") && ! stored.hasProperty ("limitOn") && ! stored.hasProperty ("driveOn"))
        return;

    if (stored.hasProperty ("eqPointShown"))
        clip.eqPointShown = juce::jlimit (0, eqPointCount - 1, (int) stored.getProperty ("eqPointShown"));

    if (stored.hasProperty ("eqP0on"))
    {
        for (int index = 0; index < eqPointCount; ++index)
        {
            const auto n = juce::String (index);
            const auto onKey = "eqP" + n + "on";
            const auto typeKey = "eqP" + n + "type";
            const auto hzKey = "eqP" + n + "hz";
            const auto dbKey = "eqP" + n + "db";
            const auto qKey = "eqP" + n + "q";
            clip.eqPointOn[index] = propertyBool (stored, onKey.toRawUTF8());
            clip.eqPointType[index] = juce::jlimit (0, 5, (int) stored.getProperty (typeKey));
            clip.eqPointHz[index] = (float) juce::jlimit (20.0, 20000.0, (double) stored.getProperty (hzKey));
            clip.eqPointDb[index] = juce::jlimit (-eqMaxGainDb, eqMaxGainDb, (float) (double) stored.getProperty (dbKey));
            clip.eqPointQ[index] = (float) juce::jlimit (0.2, 12.0, (double) stored.getProperty (qKey));
            const auto slopeKey = "eqP" + n + "slope";
            clip.eqPointSlope[index] = stored.hasProperty (slopeKey) ? eqNormalizeSlope ((int) stored.getProperty (slopeKey)) : 12;
        }
    }

    if (stored.hasProperty ("limitOn"))
    {
        clip.limitOn = propertyBool (stored, "limitOn");
        clip.limitThreshold = (float) juce::jlimit (-24.0, 0.0, (double) stored.getProperty ("limitThreshold"));
        clip.limitRelease = (float) juce::jlimit (10.0, 500.0, (double) stored.getProperty ("limitRelease"));
        clip.limitCeiling = (float) juce::jlimit (-12.0, 0.0, (double) stored.getProperty ("limitCeiling"));
        clip.limitGain = stored.hasProperty ("limitGain")
                             ? (float) juce::jlimit (0.0, 24.0, (double) stored.getProperty ("limitGain"))
                             : 0.0f;
    }

    if (stored.hasProperty ("driveOn"))
    {
        clip.driveOn = propertyBool (stored, "driveOn");
        clip.driveAmount = (float) juce::jlimit (0.0, 1.0, (double) stored.getProperty ("driveAmount"));
        clip.driveFilter = (float) juce::jlimit (0.0, 1.0, (double) stored.getProperty ("driveFilter"));
        clip.driveMode = juce::jlimit (0, driveFilterCount - 1, (int) stored.getProperty ("driveMode"));
        clip.driveWave = stored.hasProperty ("driveWave") ? juce::jlimit (0, driveWaveCount - 1, (int) stored.getProperty ("driveWave")) : 0;
        clip.driveMix = (float) juce::jlimit (0.0, 1.0, (double) stored.getProperty ("driveMix"));
    }

    if (stored.hasProperty ("color"))
        clip.color = ColorSettings::unpack (stored.getProperty ("color").toString());
}

namespace MainHelpers
{
inline float trackHzFromNorm (float norm)
{
    const double span = std::log (20000.0 / 20.0);
    return (float) (20.0 * std::exp (span * (double) juce::jlimit (0.0f, 1.0f, norm)));
}

inline float trackNormFromHz (float hz)
{
    const double span = std::log (20000.0 / 20.0);
    const double limited = std::log ((double) juce::jlimit (20.0f, 20000.0f, hz) / 20.0);
    return (float) juce::jlimit (0.0, 1.0, limited / span);
}

} // namespace MainHelpers

inline juce::AudioBuffer<float> widenClipChannels (const juce::AudioBuffer<float>& input);

inline juce::AudioBuffer<float> widenClipChannels (const juce::AudioBuffer<float>& input)
{
    if (input.getNumSamples() <= 0 || input.getNumChannels() <= 0)
        return input;

    juce::AudioBuffer<float> widened (juce::jmax (2, input.getNumChannels()), input.getNumSamples());

    for (int channel = 0; channel < input.getNumChannels(); ++channel)
        widened.copyFrom (channel, 0, input, channel, 0, input.getNumSamples());

    if (input.getNumChannels() == 1)
        widened.copyFrom (1, 0, input, 0, 0, input.getNumSamples());

    float loud = 0.0f;
    auto hot = 0;

    for (int channel = 0; channel < widened.getNumChannels(); ++channel)
    {
        const float peak = widened.getMagnitude (channel, 0, widened.getNumSamples());

        if (peak > loud)
        {
            loud = peak;
            hot = channel;
        }
    }

    if (loud < 0.002f)
        return widened;

    for (int channel = 0; channel < widened.getNumChannels(); ++channel)
        if (channel != hot && widened.getMagnitude (channel, 0, widened.getNumSamples()) < loud * 0.02f)
            widened.copyFrom (channel, 0, widened, hot, 0, widened.getNumSamples());

    return widened;
}

namespace MainHelpers
{
inline bool readPlainNumber (juce::String text, double& value)
{
    text = text.trim();

    if (text.isEmpty())
        return false;

    int index = 0;

    if (text[0] == '+')
        ++index;

    auto sawDigit = false;
    auto sawDot = false;

    for (; index < text.length(); ++index)
    {
        const auto character = text[index];

        if (character >= '0' && character <= '9')
            sawDigit = true;
        else if (character == '.' && ! sawDot)
            sawDot = true;
        else
            return false;
    }

    if (! sawDigit)
        return false;

    value = text.getDoubleValue();
    return value >= 0.0;
}

inline bool parseClipSeconds (juce::String text, double& seconds)
{
    text = text.trim().toLowerCase();

    if (text.isEmpty())
        return false;

    if (text.containsChar (':'))
    {
        const auto colon = text.indexOfChar (':');
        double minutes = 0.0;
        double part = 0.0;

        if (! readPlainNumber (text.substring (0, colon), minutes)
            || ! readPlainNumber (text.substring (colon + 1), part)
            || part >= 60.0)
            return false;

        seconds = minutes * 60.0 + part;
        return seconds >= 0.0;
    }

    auto minutes = false;

    if (text.endsWith ("minutes"))      { minutes = true; text = text.dropLastCharacters (7).trim(); }
    else if (text.endsWith ("minute"))  { minutes = true; text = text.dropLastCharacters (6).trim(); }
    else if (text.endsWith ("mins"))    { minutes = true; text = text.dropLastCharacters (4).trim(); }
    else if (text.endsWith ("min"))     { minutes = true; text = text.dropLastCharacters (3).trim(); }
    else if (text.endsWithChar ('m'))   { minutes = true; text = text.dropLastCharacters (1).trim(); }
    else if (text.endsWith ("seconds")) { text = text.dropLastCharacters (7).trim(); }
    else if (text.endsWith ("second"))  { text = text.dropLastCharacters (6).trim(); }
    else if (text.endsWith ("secs"))    { text = text.dropLastCharacters (4).trim(); }
    else if (text.endsWith ("sec"))     { text = text.dropLastCharacters (3).trim(); }
    else if (text.endsWithChar ('s'))   { text = text.dropLastCharacters (1).trim(); }

    if (! readPlainNumber (text, seconds))
        return false;

    if (minutes)
        seconds *= 60.0;

    return seconds >= 0.0;
}

inline bool downloadToFile (const juce::URL& url, const juce::File& dest, juce::String& error)
{
    int status = 0;
    auto stream = url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                              .withConnectionTimeoutMs (30000)
                                              .withNumRedirectsToFollow (8)
                                              .withStatusCode (&status)
                                              .withExtraHeaders ("User-Agent: Web-Sampler/0.1\r\n"));

    if (stream == nullptr || status >= 400)
    {
        error = "Could not download " + dest.getFileName();
        return false;
    }

    juce::TemporaryFile temp (dest);
    {
        juce::FileOutputStream out (temp.getFile());

        if (! out.openedOk() || out.writeFromInputStream (*stream, 200 * 1024 * 1024) < 100000)
        {
            error = "Could not save " + dest.getFileName();
            return false;
        }
    }

    if (! temp.overwriteTargetFileWithTemporary())
    {
        error = "Could not store " + dest.getFileName();
        return false;
    }

    return true;
}

inline void allowToolToRun (const juce::File& file)
{
   #if JUCE_WINDOWS
    juce::ignoreUnused (file);
   #else
    if (file.existsAsFile())
        ::chmod (file.getFullPathName().toRawUTF8(), 0755);
   #endif
}

inline juce::String stripFetchAnsi (juce::String line)
{
    for (;;)
    {
        const int esc = line.indexOfChar ((juce::juce_wchar) 0x1b);

        if (esc < 0)
            break;

        const int end = line.indexOfChar (esc, (juce::juce_wchar) 'm');

        if (end < 0)
            return line.substring (0, esc);

        line = line.substring (0, esc) + line.substring (end + 1);
    }

    return line;
}

inline double fetchByteCount (const juce::String& token)
{
    if (token.isEmpty())
        return -1.0;

    int end = 0;
    auto sawDigit = false;

    while (end < token.length())
    {
        const auto c = token[end];

        if (c >= '0' && c <= '9')
        {
            sawDigit = true;
            ++end;
            continue;
        }

        if (c == '.' && end > 0)
        {
            ++end;
            continue;
        }

        break;
    }

    if (! sawDigit)
        return -1.0;

    const auto value = token.substring (0, end).getDoubleValue();

    if (value <= 0.0)
        return -1.0;

    const auto unit = token.substring (end).trim().toLowerCase();
    double scale = 1.0;

    if (unit == "b" || unit.isEmpty())
        scale = 1.0;
    else if (unit == "kib" || unit == "kb" || unit == "k")
        scale = 1024.0;
    else if (unit == "mib" || unit == "mb" || unit == "m")
        scale = 1024.0 * 1024.0;
    else if (unit == "gib" || unit == "gb" || unit == "g")
        scale = 1024.0 * 1024.0 * 1024.0;
    else if (unit == "tib" || unit == "tb")
        scale = 1024.0 * 1024.0 * 1024.0 * 1024.0;
    else
        return -1.0;

    return value * scale;
}

// Video downloads save in one of these. Original keeps the link's own container;
// the others are file extensions once lowered.
inline constexpr const char* videoFormatNames[] = { "Original", "MP4", "WebM", "MKV", "MOV" };

inline bool hostIs (const juce::String& host, const char* root)
{
    const auto name = juce::String (root);
    return host == name || host.endsWith ("." + name);
}

inline bool isFetchableLink (const juce::String& urlText)
{
    if (! urlText.startsWithIgnoreCase ("http://") && ! urlText.startsWithIgnoreCase ("https://"))
        return false;

    const auto url = juce::URL (urlText);
    auto host = url.getDomain().trim().toLowerCase();

    if (host.startsWith ("www."))
        host = host.substring (4);

    auto path = url.getSubPath().trim();

    while (path.startsWithChar ('/'))
        path = path.substring (1);

    const auto leaf = path.fromLastOccurrenceOf ("/", false, false).toLowerCase();
    const char* extensions[] = { ".mp3", ".wav", ".flac", ".ogg", ".opus", ".m4a", ".aac",
                                 ".aiff", ".aif", ".mp4", ".webm", ".mov" };

    for (const auto* extension : extensions)
        if (leaf.endsWith (extension))
            return true;

    if (path.isEmpty())
        return false;

    if (hostIs (host, "youtu.be"))
        return true;

    if (hostIs (host, "youtube.com"))
    {
        const auto lowered = "/" + path.toLowerCase();
        const auto query = url.getQueryString().toLowerCase();
        return lowered.contains ("/watch")
            || lowered.contains ("/shorts/")
            || lowered.contains ("/live/")
            || lowered.contains ("/embed/")
            || lowered.contains ("/playlist")
            || lowered.contains ("/clip/")
            || query.contains ("v=");
    }

    const char* hosts[] = { "soundcloud.com", "tiktok.com", "instagram.com", "twitter.com", "x.com",
                            "vimeo.com", "facebook.com", "fb.watch", "twitch.tv", "bandcamp.com",
                            "dailymotion.com", "dai.ly", "mixcloud.com", "audiomack.com",
                            "reddit.com", "v.redd.it", "streamable.com", "freesound.org" };

    for (const auto* name : hosts)
        if (hostIs (host, name))
            return true;

    return false;
}

} // namespace MainHelpers

inline int keyPitchClass (const juce::String& key, bool& minor)
{
    minor = false;
    auto text = key.trim();

    if (text.isEmpty())
        return -1;

    if (text.endsWithChar ('m') && text.length() > 1)
    {
        minor = true;
        text = text.dropLastCharacters (1);
    }

    const char* names[] = { "C", "C#", "Db", "D", "D#", "Eb", "E", "F", "F#", "Gb",
                            "G", "G#", "Ab", "A", "A#", "Bb", "B" };
    const int pcs[] = { 0, 1, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 8, 9, 10, 10, 11 };

    for (int i = 0; i < 17; ++i)
        if (text == names[i])
            return pcs[i];

    return -1;
}

