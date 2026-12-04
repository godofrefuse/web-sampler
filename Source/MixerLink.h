#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>

// Holds a quiet shared-mode session on the Windows default output so the volume
// mixer lists Web Sampler, and keeps that level locked to the page session.
// The page still plays in msedgewebview2.exe. That session is left alone, because
// renaming or grouping it removes the row from the Windows 11 mixer.
// ASIO keeps this session, because clips use another device. Exclusive releases
// it so that mode can take the card. Both follow the mixer as playback gain only.
// The Windows calls (a process list and every audio session) run on a thread of
// their own: on the message thread they took about 60 ms, three times a second,
// and the playhead skipped each time.
class MixerLink : private juce::Timer,
                  private juce::Thread
{
public:
    MixerLink (std::function<bool()> outputBypassesMixer, std::function<void()> onFollowChanged);
    ~MixerLink() override;

    // 1 while the clip device has its own Windows session. Otherwise the page
    // mixer level, so ASIO and exclusive playback follow that slider too.
    float playbackScale() const noexcept { return scale.load(); }

    // The Windows output volume the page is heard through, as a linear gain.
    // 1 while the clip device shares that output, since Windows already applies it.
    float outputScale() const noexcept { return endpoint.load(); }

    // Call on the message thread before the clip driver changes. Passing true
    // drops the mixer session first, so ASIO or exclusive can take the card.
    void prepareForOutput (bool bypassesMixer);

private:
    struct Anchor;

    void timerCallback() override;
    void run() override;
    void link();
    void releaseAnchor();
    void ensureAnchor();
    bool fillAnchor();

    std::function<bool()> outputBypassesMixer;
    std::function<void()> onFollowChanged;
    std::unique_ptr<Anchor> anchor;
    std::atomic<bool> anchorSuppressed { false };
    // Read on the message thread for the link thread, which cannot ask the device manager.
    std::atomic<bool> bypassCached { false };
    // Set by the link thread; the message thread then calls onFollowChanged.
    std::atomic<bool> followDirty { false };
    // prepareForOutput waits for the link thread to finish a pass that saw its request.
    std::mutex passLock;
    std::condition_variable passDone;
    juce::uint64 passWanted = 0;
    juce::uint64 passFinished = 0;
    float lastWeb = -1.0f;
    float lastOurs = -1.0f;
    bool lastWebMute = false;
    bool lastOursMute = false;
    bool haveBaseline = false;
    std::atomic<float> scale { 1.0f };
    std::atomic<float> endpoint { 1.0f };
};
