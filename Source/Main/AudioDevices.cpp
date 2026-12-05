#include "MainShared.h"

// MainComponent: Audio drivers, playback and input devices, and recording from them.

#if JUCE_WINDOWS
 #include <setupapi.h>
 #include <devguid.h>
#endif

namespace
{
void storeInputDevice (const juce::String& name)
{
    auto session = loadSession();
    auto* object = session.getDynamicObject();

    if (object == nullptr)
        return;

    if (object->getProperty ("inputDevice").toString() == name)
        return;

    object->setProperty ("inputDevice", name);
    storeSession (session);
}

juce::String channelPairLabel (const juce::String& first, const juce::String& second)
{
    const auto stemAndNumber = [] (const juce::String& text, int& number)
    {
        const auto trimmed = text.trim();
        auto end = trimmed.length();

        while (end > 0 && juce::CharacterFunctions::isDigit (trimmed[end - 1]))
            --end;

        if (end == trimmed.length() || end == 0)
        {
            number = -1;
            return trimmed;
        }

        const auto gap = trimmed[end - 1];

        if (gap != ' ' && gap != '-' && gap != '_')
        {
            number = -1;
            return trimmed;
        }

        number = trimmed.substring (end).getIntValue();
        return trimmed.substring (0, end - 1).trim();
    };

    int firstNumber = -1;
    int secondNumber = -1;
    const auto firstStem = stemAndNumber (first, firstNumber);
    const auto secondStem = stemAndNumber (second, secondNumber);

    if (firstStem.equalsIgnoreCase (secondStem) && firstNumber >= 0 && secondNumber == firstNumber + 1)
        return firstStem + " " + juce::String (firstNumber) + "-" + juce::String (secondNumber);

    return first.trim() + " + " + second.trim();
}

bool sameChannelBits (const juce::BigInteger& active, int start, int count)
{
    if (count <= 0 || active.countNumberOfSetBits() != count)
        return false;

    for (int channel = 0; channel < count; ++channel)
        if (! active[start + channel])
            return false;

    return true;
}

juce::StringArray connectedEndpointNames()
{
    juce::StringArray names;

   #if JUCE_WINDOWS
    IMMDeviceEnumerator* enumerator = nullptr;

    if (CoCreateInstance (__uuidof (MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                          __uuidof (IMMDeviceEnumerator), (void**) &enumerator) != S_OK
        || enumerator == nullptr)
        return names;

    IMMDeviceCollection* collection = nullptr;

    if (enumerator->EnumAudioEndpoints (eAll, DEVICE_STATE_ACTIVE, &collection) == S_OK && collection != nullptr)
    {
        UINT count = 0;
        collection->GetCount (&count);

        for (UINT i = 0; i < count; ++i)
        {
            IMMDevice* endpoint = nullptr;

            if (collection->Item (i, &endpoint) != S_OK || endpoint == nullptr)
                continue;

            IPropertyStore* store = nullptr;

            if (endpoint->OpenPropertyStore (STGM_READ, &store) == S_OK && store != nullptr)
            {
                PROPVARIANT value;
                PropVariantInit (&value);

                if (store->GetValue (PKEY_Device_FriendlyName, &value) == S_OK
                    && value.vt == VT_LPWSTR
                    && value.pwszVal != nullptr)
                    names.add (juce::String (value.pwszVal));

                PropVariantClear (&value);
                store->Release();
            }

            endpoint->Release();
        }

        collection->Release();
    }

    enumerator->Release();
   #endif

    return names;
}

// Who made the sound hardware plugged in now, as Windows lists it ("MOTU, Inc", "Realtek", ...).
juce::StringArray connectedAudioMakers()
{
    juce::StringArray makers;

   #if JUCE_WINDOWS
    const auto devices = SetupDiGetClassDevsW (&GUID_DEVCLASS_MEDIA, nullptr, nullptr, DIGCF_PRESENT);

    if (devices == INVALID_HANDLE_VALUE)
        return makers;

    SP_DEVINFO_DATA device {};
    device.cbSize = sizeof (device);

    for (DWORD i = 0; SetupDiEnumDeviceInfo (devices, i, &device); ++i)
    {
        wchar_t maker[256] {};

        if (SetupDiGetDeviceRegistryPropertyW (devices, &device, SPDRP_MFG, nullptr, (PBYTE) maker,
                                               (DWORD) (sizeof (maker) - sizeof (wchar_t)), nullptr))
            makers.addIfNotAlreadyThere (juce::String (maker).trim());
    }

    SetupDiDestroyDeviceInfoList (devices);
   #endif

    return makers;
}

// The first word of a name, letters and digits only: "MOTU" from "MOTU Gen 5" and from "MOTU, Inc".
juce::String brandOf (const juce::String& name)
{
    return name.trim().upToFirstOccurrenceOf (" ", false, false)
               .retainCharacters ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
}

// The hardware an ASIO driver needs is plugged in when a sound device carries the driver's name
// ("MOTU M Series" in "Out 1-2 (MOTU M Series)").
bool driverNamesDevice (const juce::String& driver, const juce::StringArray& endpoints)
{
    if (driver.isEmpty())
        return false;

    for (const auto& name : endpoints)
        if (name.containsIgnoreCase (driver))
            return true;

    return false;
}

// ... or when the driver is named for a brand whose hardware is plugged in: one driver can serve
// a range of interfaces under other names ("MOTU Gen 5" runs the OctaLite, made by "MOTU, Inc").
bool driverIsConnected (const juce::String& driver, const juce::StringArray& endpoints, const juce::StringArray& makers)
{
    if (driverNamesDevice (driver, endpoints))
        return true;

    const auto brand = brandOf (driver);

    if (brand.length() < 3)
        return false;

    for (const auto& maker : makers)
        if (brandOf (maker).equalsIgnoreCase (brand))
            return true;

    return false;
}

void raiseHeldPeak (std::atomic<float>& slot, float value)
{
    value = juce::jmax (0.0f, value);
    float previous = slot.load (std::memory_order_relaxed);

    while (value > previous
           && ! slot.compare_exchange_weak (previous, value, std::memory_order_relaxed))
    {
    }
}

float loudestSample (const float* const* data, int channels, int numSamples)
{
    float loud = 0.0f;
    const int used = juce::jmin (channels, 8);

    if (data == nullptr || used <= 0 || numSamples <= 0)
        return 0.0f;

    for (int channel = 0; channel < used; ++channel)
    {
        const float* samples = data[channel];

        if (samples == nullptr)
            continue;

        for (int index = 0; index < numSamples; ++index)
            loud = juce::jmax (loud, std::abs (samples[index]));
    }

    return loud;
}

} // namespace

bool MainComponent::asioActive() const
{
    return deviceManager.getCurrentAudioDeviceType() == "ASIO";
}

bool MainComponent::pairedOutputs() const
{
   #if JUCE_MAC
    return deviceManager.getCurrentAudioDeviceType() == "CoreAudio";
   #else
    return asioActive();
   #endif
}

void MainComponent::rebuildAsioChoices()
{
    outputChoices.clear();
    inputChoices.clear();

    if (! pairedOutputs())
        return;

    auto* device = deviceManager.getCurrentAudioDevice();
    auto* type = deviceManager.getCurrentDeviceTypeObject();
    const auto currentName = device != nullptr ? device->getName() : juce::String();

    if (device != nullptr)
    {
        const auto deviceName = currentName;
        const auto addPairs = [deviceName] (std::vector<AsioChoice>& dest, const juce::StringArray& names, const juce::String& fallback)
        {
            const auto withInterface = [deviceName] (juce::String label)
            {
                label = label.trim();

                if (label.isEmpty() || deviceName.isEmpty() || label.containsIgnoreCase (deviceName))
                    return label;

                return label + " (" + deviceName + ")";
            };

            for (int i = 0; i < names.size();)
            {
                AsioChoice choice;
                choice.start = i;

                if (i + 1 < names.size())
                {
                    choice.count = 2;
                    choice.label = channelPairLabel (names[i], names[i + 1]);
                    i += 2;
                }
                else
                {
                    choice.count = 1;
                    choice.label = names[i].trim();
                    ++i;
                }

                if (choice.label.isEmpty())
                    choice.label = fallback + " " + juce::String (choice.start + 1)
                                 + (choice.count > 1 ? "-" + juce::String (choice.start + choice.count) : juce::String());

                choice.label = withInterface (choice.label);
                dest.push_back (choice);
            }
        };

        addPairs (outputChoices, device->getOutputChannelNames(), "Output");
        addPairs (inputChoices, device->getInputChannelNames(), "Input");
    }

    if (type == nullptr)
        return;

    type->scanForDevices();
    const auto endpoints = connectedEndpointNames();
    const auto makers = connectedAudioMakers();

    for (const auto& name : type->getDeviceNames (false))
    {
        // ASIO lists installed drivers, so keep only the ones plugged in. Core Audio lists only present devices.
        if (name == currentName || (asioActive() && ! driverIsConnected (name, endpoints, makers)))
            continue;

        MainComponent::AsioChoice choice;
        choice.label = name;
        choice.device = name;
        outputChoices.push_back (choice);
    }
}

void MainComponent::ensureConnectedAsioDevice()
{
    if (! asioActive() || inputRecording || arrangeRecording)
        return;

    auto* type = deviceManager.getCurrentDeviceTypeObject();

    if (type == nullptr)
        return;

    type->scanForDevices();
    const auto names = type->getDeviceNames (false);
    const auto endpoints = connectedEndpointNames();
    const auto makers = connectedAudioMakers();
    auto* device = deviceManager.getCurrentAudioDevice();
    const auto current = device != nullptr ? device->getName() : juce::String();

    if (current.isNotEmpty() && driverIsConnected (current, endpoints, makers))
        return;

    // Drivers named for a plugged-in device first, then those named for its brand.
    juce::StringArray candidates;

    for (const auto& name : names)
        if (name != current && driverNamesDevice (name, endpoints))
            candidates.add (name);

    for (const auto& name : names)
        if (name != current && driverIsConnected (name, endpoints, makers))
            candidates.addIfNotAlreadyThere (name);

    // A brand's driver may be installed for an interface that is not plugged in: try the next one.
    for (const auto& chosen : candidates)
    {
        juce::AudioDeviceManager::AudioDeviceSetup setup;
        deviceManager.getAudioDeviceSetup (setup);
        setup.outputDeviceName = chosen;
        setup.inputDeviceName.clear();
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();

        if (deviceManager.setAudioDeviceSetup (setup, true).isEmpty() && deviceManager.getCurrentAudioDevice() != nullptr)
        {
            saveAudioDevice();
            keepVocoderInput();
            return;
        }
    }
}

int MainComponent::activeAsioOutputIndex() const
{
    if (outputChoices.empty())
        return -1;

    auto* device = deviceManager.getCurrentAudioDevice();

    if (device == nullptr)
        return 0;

    const auto active = device->getActiveOutputChannels();

    for (int i = 0; i < (int) outputChoices.size(); ++i)
    {
        const auto& choice = outputChoices[(size_t) i];

        if (choice.device.isEmpty() && sameChannelBits (active, choice.start, choice.count))
            return i;
    }

    return 0;
}

int MainComponent::matchingAsioInputIndex (const juce::String& name) const
{
    if (name.isEmpty() || name == "Choose an input" || name == "Web page")
        return -1;

    const auto pairName = [] (const juce::String& text)
    {
        const int cut = text.lastIndexOf (" (");
        return (cut > 0 ? text.substring (0, cut) : text).trim();
    };

    for (int i = 0; i < (int) inputChoices.size(); ++i)
    {
        const auto& label = inputChoices[(size_t) i].label;

        if (label == name || pairName (label).equalsIgnoreCase (pairName (name)))
            return i;
    }

    auto* device = deviceManager.getCurrentAudioDevice();

    if (device != nullptr && name == device->getName() && ! inputChoices.empty())
        return 0;

    return -1;
}

void MainComponent::applyAsioOutput (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) outputChoices.size()))
        return;

    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing the playback device.");
        refreshPlaybackDevices();
        return;
    }

    const auto choice = outputChoices[(size_t) index];
    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    if (choice.device.isNotEmpty())
    {
        setup.outputDeviceName = choice.device;
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();
    }
    else
    {
        setup.useDefaultOutputChannels = false;
        setup.outputChannels.clear();

        for (int channel = 0; channel < choice.count; ++channel)
            setup.outputChannels.setBit (choice.start + channel);
    }

    setup.inputDeviceName.clear();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();

    const auto error = deviceManager.setAudioDeviceSetup (setup, true);

    if (error.isNotEmpty())
    {
        setStatus (error);
        refreshPlaybackDevices();
        return;
    }

    saveAudioDevice();
    setStatus ("Playback: " + choice.label);
    refreshPlaybackDevices();
    refreshInputDevices();
    keepVocoderInput();

    if (getWidth() > 0)
        resized();
}

void MainComponent::refreshPlaybackDevices()
{
    if (pairedOutputs())
    {
        rebuildAsioChoices();
        updatingPlayback = true;
        playbackBox.clear (juce::dontSendNotification);

        for (int i = 0; i < (int) outputChoices.size(); ++i)
            playbackBox.addItem (outputChoices[(size_t) i].label, i + 1);

        const int selected = activeAsioOutputIndex();

        if (selected >= 0)
            playbackBox.setSelectedId (selected + 1, juce::dontSendNotification);

        updatingPlayback = false;

        if (getWidth() > 0)
            resized();

        return;
    }

    juce::StringArray names;

    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        names = type->getDeviceNames (false);
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    updatingPlayback = true;
    playbackBox.clear (juce::dontSendNotification);
    playbackBox.addItem (juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "System default" : "Windows default", 1);

    for (int i = 0; i < names.size(); ++i)
        playbackBox.addItem (names[i], i + 2);

    int selected = 1;

    if (setup.outputDeviceName.isNotEmpty())
    {
        for (int i = 0; i < playbackBox.getNumItems(); ++i)
        {
            if (playbackBox.getItemText (i) == setup.outputDeviceName)
            {
                selected = playbackBox.getItemId (i);
                break;
            }
        }
    }

    playbackBox.setSelectedId (selected, juce::dontSendNotification);
    updatingPlayback = false;

    if (getWidth() > 0)
        resized();
}

void MainComponent::choosePlaybackDevice()
{
    if (updatingPlayback)
        return;

    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing the playback device.");
        refreshPlaybackDevices();
        return;
    }

    if (pairedOutputs())
    {
        applyAsioOutput (playbackBox.getSelectedId() - 1);
        return;
    }

    const bool useDefault = playbackBox.getSelectedId() <= 1;
    restartPlayback (true, useDefault ? juce::String() : playbackBox.getText(), false, 0.0, false, 0);

    if (getWidth() > 0)
        resized();
}

void MainComponent::saveAudioDevice()
{
    if (auto xml = deviceManager.createStateXml())
        xml->writeTo (appDataFolder().getChildFile ("audio-device.xml"));
}

void MainComponent::DeviceOutput::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (owner != nullptr)
        owner->sourcePlayer.audioDeviceAboutToStart (device);
}

void MainComponent::DeviceOutput::audioDeviceStopped()
{
    if (owner != nullptr)
        owner->sourcePlayer.audioDeviceStopped();
}

void MainComponent::DeviceOutput::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                                    int numInputChannels,
                                                                    float* const* outputChannelData,
                                                                    int numOutputChannels,
                                                                    int numSamples,
                                                                    const juce::AudioIODeviceCallbackContext& context)
{
    if (owner == nullptr)
        return;

    // Copy the input before the player runs. The player would otherwise put
    // those samples on the outputs, and a MOTU loopback records that copy a
    // buffer late. The late copy is the click. The vocoder Mic replaces that copy
    // with the vocoded print so the take matches the monitor.
    const bool hardwareTake = owner->inputTap.active && ! owner->inputTap.resample.load();
    const bool vocoderTake = hardwareTake && owner->outputLevel.micCarrier();
    // With Auto-Tune on, a mic take prints the tuned voice, the same as the vocoder does.
    const bool tunedTake = hardwareTake && ! vocoderTake && owner->outputLevel.autoTuneOn();
    owner->outputLevel.captureInput (inputChannelData, numInputChannels, numSamples);

    float linePeak = 0.0f;

    if (inputChannelData != nullptr && numInputChannels > 0 && numSamples > 0)
    {
        const int heardChannels = juce::jmin (numInputChannels, 8);

        for (int channel = 0; channel < heardChannels; ++channel)
        {
            const float* data = inputChannelData[channel];

            if (data == nullptr)
                continue;

            for (int index = 0; index < numSamples; ++index)
                linePeak = juce::jmax (linePeak, std::abs (data[index]));
        }
    }

    owner->inputTap.raiseLine (linePeak);

    if (inputChannelData != nullptr && numInputChannels > 0 && inputChannelData[0] != nullptr)
        owner->inputTap.lineMeter.raise (inputChannelData, numInputChannels > 1 && inputChannelData[1] != nullptr ? 2 : 1, numSamples);

    if (hardwareTake && ! vocoderTake && ! tunedTake)
        owner->inputTap.push (inputChannelData, numInputChannels, numSamples);

    owner->sourcePlayer.audioDeviceIOCallbackWithContext (nullptr,
                                                          0,
                                                          outputChannelData,
                                                          numOutputChannels,
                                                          numSamples,
                                                          context);

    if (vocoderTake)
    {
        const float* printed[2] {};
        int printedSamples = 0;

        if (owner->outputLevel.takeVocoderPrint (printed, printedSamples))
        {
            const bool mixed = owner->inputTap.mixDesktop.exchange (false);
            const bool wasGain = owner->inputTap.ignoreGain.exchange (true);
            owner->inputTap.push (printed, 2, printedSamples);
            owner->inputTap.ignoreGain.store (wasGain);
            owner->inputTap.mixDesktop.store (mixed);
        }
        else
            owner->inputTap.push (inputChannelData, numInputChannels, numSamples);
    }

    if (tunedTake)
    {
        const float* printed[2] {};
        int printedSamples = 0;

        if (owner->outputLevel.takeAutoTunePrint (printed, printedSamples))
        {
            const bool mixed = owner->inputTap.mixDesktop.exchange (false);
            const bool wasGain = owner->inputTap.ignoreGain.exchange (true);
            owner->inputTap.push (printed, 2, printedSamples);
            owner->inputTap.ignoreGain.store (wasGain);
            owner->inputTap.mixDesktop.store (mixed);
        }
        else
            owner->inputTap.push (inputChannelData, numInputChannels, numSamples);
    }

    owner->outputLevel.captureInput (nullptr, 0, 0);
}

void MainComponent::InputTap::audioDeviceAboutToStart (juce::AudioIODevice*)
{
    if (! active)
        fifo.reset();
}

void MainComponent::InputTap::audioDeviceStopped() {}

void MainComponent::InputTap::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                               int numInputChannels,
                                                               float* const* outputChannelData,
                                                               int numOutputChannels,
                                                               int numSamples,
                                                               const juce::AudioIODeviceCallbackContext&)
{
    // This tap is a second device callback. JUCE adds its output to the
    // speakers. Leave those channels silent or the outs play leftover samples.
    if (outputChannelData != nullptr)
        for (int channel = 0; channel < numOutputChannels; ++channel)
            if (outputChannelData[channel] != nullptr && numSamples > 0)
                juce::FloatVectorOperations::clear (outputChannelData[channel], numSamples);

    if (! active || paused || inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    push (inputChannelData, numInputChannels, numSamples);
}

void MainComponent::InputTap::raiseLine (float value)
{
    raiseHeldPeak (linePeak, value);
}

void MainComponent::InputTap::raiseDesk (float value)
{
    raiseHeldPeak (deskPeak, value);
}

float MainComponent::InputTap::takeLine()
{
    return linePeak.exchange (0.0f, std::memory_order_relaxed);
}

float MainComponent::InputTap::takeDesk()
{
    return deskPeak.exchange (0.0f, std::memory_order_relaxed);
}

void MainComponent::InputTap::writeRing (const float* const* inputChannelData, int numInputChannels, int numSamples, float forcedGain)
{
    if (inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    const int ch = juce::jmin (channels.load(), numInputChannels, ring.getNumChannels());

    if (ch <= 0)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    const auto write = [&] (int start, int size)
    {
        if (size <= 0)
            return;

        for (int c = 0; c < ch; ++c)
        {
            if (inputChannelData[c] != nullptr)
                ring.copyFrom (c, start, inputChannelData[c], size);
            else
                ring.clear (c, start, size);

            const float level = forcedGain >= 0.0f ? forcedGain
                                                    : (ignoreGain.load() ? 1.0f : gain.load());

            if (level <= 0.0005f)
                ring.clear (c, start, size);
            else if (level < 0.9995f)
                ring.applyGain (c, start, size, level);
        }
    };

    write (start1, size1);
    write (start2, size2);
    fifo.finishedWrite (size1 + size2);
}

void MainComponent::InputTap::push (const float* const* inputChannelData, int numInputChannels, int numSamples)
{
    if (inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    raiseLine (loudestSample (inputChannelData, numInputChannels, numSamples));

    if (mixDesktop.load())
    {
        pushMixed (inputChannelData, numInputChannels, numSamples);
        return;
    }

    writeRing (inputChannelData, numInputChannels, numSamples, -1.0f);
}

void MainComponent::InputTap::pushDesktopInput (const float* const* inputChannelData, int numInputChannels, int numSamples)
{
    if (inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    raiseDesk (loudestSample (inputChannelData, numInputChannels, numSamples));

    if (inputChannelData[0] != nullptr)
        deskMeter.raise (inputChannelData, numInputChannels > 1 && inputChannelData[1] != nullptr ? 2 : 1, numSamples);

    writeRing (inputChannelData, numInputChannels, numSamples, deskGain.load());
}

void MainComponent::InputTap::prepareDesktopMix (double micRate)
{
    desktopFifo.reset();
    desktopPhase = 0.0;
    deviceRate.store (micRate > 0.0 ? micRate : 48000.0);
    desktopRate.store (0.0);

    if (mixScratch.getNumSamples() < 8192)
        mixScratch.setSize (2, 8192, false, false, true);

    if (deskBlock.getNumSamples() < 48000)
        deskBlock.setSize (2, 48000, false, false, true);
}

void MainComponent::InputTap::clearDesktopMix()
{
    mixDesktop.store (false);
}

void MainComponent::InputTap::pushDesktop (const float* const* inputChannelData, int numInputChannels, int numSamples)
{
    if (! mixDesktop.load() || inputChannelData == nullptr || numInputChannels <= 0 || numSamples <= 0)
        return;

    raiseDesk (loudestSample (inputChannelData, numInputChannels, numSamples));

    if (inputChannelData[0] != nullptr)
        deskMeter.raise (inputChannelData, numInputChannels > 1 && inputChannelData[1] != nullptr ? 2 : 1, numSamples);

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    desktopFifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    if (size1 + size2 < numSamples)
        return;

    const auto write = [&] (int start, int size, int sourceStart)
    {
        for (int c = 0; c < desktopRing.getNumChannels(); ++c)
        {
            const float* source = inputChannelData[c < numInputChannels ? c : 0];

            if (source != nullptr)
                desktopRing.copyFrom (c, start, source + sourceStart, size);
            else
                desktopRing.clear (c, start, size);
        }
    };

    write (start1, size1, 0);
    write (start2, size2, size1);
    desktopFifo.finishedWrite (size1 + size2);
}

void MainComponent::InputTap::addDesktop (juce::AudioBuffer<float>& dest, int numSamples)
{
    const double micRate = deviceRate.load();
    const double deskRate = desktopRate.load();

    if (micRate < 1000.0 || deskRate < 1000.0 || numSamples <= 0 || dest.getNumChannels() <= 0)
        return;

    const int lag = juce::jmax (8, (int) std::llround (deskRate * 0.20));
    const int keep = juce::jmax (4, (int) std::llround (deskRate * 0.04));
    int ready = desktopFifo.getNumReady();

    if (ready > lag)
    {
        const int drop = ready - keep;
        int drop1 = 0, dropCount1 = 0, drop2 = 0, dropCount2 = 0;
        desktopFifo.prepareToRead (drop, drop1, dropCount1, drop2, dropCount2);
        desktopFifo.finishedRead (dropCount1 + dropCount2);
        desktopPhase = 0.0;
        ready = desktopFifo.getNumReady();
    }

    const double step = deskRate / micRate;
    const double next = desktopPhase + (double) numSamples * step;
    const int need = (int) std::floor (next) + 2;

    if (need < 2 || ready < need || deskBlock.getNumSamples() < need)
        return;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    desktopFifo.prepareToRead (need, start1, size1, start2, size2);
    const int got = size1 + size2;

    if (got < need)
    {
        desktopFifo.finishedRead (0);
        return;
    }

    if (size1 > 0)
    {
        deskBlock.copyFrom (0, 0, desktopRing, 0, start1, size1);
        deskBlock.copyFrom (1, 0, desktopRing, 1, start1, size1);
    }

    if (size2 > 0)
    {
        deskBlock.copyFrom (0, size1, desktopRing, 0, start2, size2);
        deskBlock.copyFrom (1, size1, desktopRing, 1, start2, size2);
    }

    const float* left = deskBlock.getReadPointer (0);
    const float* right = deskBlock.getReadPointer (1);

    const float desk = deskGain.load();

    for (int i = 0; i < numSamples; ++i)
    {
        const double pos = desktopPhase + (double) i * step;
        const int index = (int) pos;
        const float frac = (float) (pos - (double) index);

        if (index < 0 || index + 1 >= got)
            break;

        dest.addSample (0, i, (left[index] + frac * (left[index + 1] - left[index])) * desk);

        if (dest.getNumChannels() > 1)
            dest.addSample (1, i, (right[index] + frac * (right[index + 1] - right[index])) * desk);
    }

    const int consume = juce::jlimit (0, got - 1, (int) std::floor (next));
    desktopPhase = next - (double) consume;
    desktopFifo.finishedRead (consume);
}

void MainComponent::InputTap::pushMixed (const float* const* inputChannelData, int numInputChannels, int numSamples)
{
    const int cap = mixScratch.getNumSamples();

    if (cap < 8)
    {
        writeRing (inputChannelData, numInputChannels, numSamples, -1.0f);
        return;
    }

    const double micRate = deviceRate.load();
    const double deskRate = desktopRate.load();
    const double step = micRate >= 1000.0 && deskRate >= 1000.0 ? deskRate / micRate : 1.0;
    const int fit = juce::jlimit (1, cap, (int) ((double) (deskBlock.getNumSamples() - 4) / juce::jmax (0.25, step)));

    for (int done = 0; done < numSamples;)
    {
        const int count = juce::jmin (fit, numSamples - done);
        mixScratch.clear (0, count);
        const int micChannels = juce::jmin (numInputChannels, 2);

        for (int c = 0; c < 2; ++c)
        {
            const float* source = micChannels > 0 ? inputChannelData[c < micChannels ? c : 0] : nullptr;

            if (source != nullptr)
                mixScratch.copyFrom (c, 0, source + done, count);
        }

        const float mic = ignoreGain.load() ? 1.0f : gain.load();

        if (mic <= 0.0005f)
            mixScratch.clear (0, count);
        else if (mic < 0.9995f)
            mixScratch.applyGain (0, count, mic);

        addDesktop (mixScratch, count);
        const float* pointers[2] = { mixScratch.getReadPointer (0), mixScratch.getReadPointer (1) };
        writeRing (pointers, 2, count, 1.0f);
        done += count;
    }
}

void MainComponent::wireInputMenu (PlaybackCombo& box)
{
   #if JUCE_WINDOWS
    box.fillMenu = [this, &box] (juce::PopupMenu& menu) { fillInputPopup (box, menu); };
    box.handleResult = [this] (int result) { return handleInputPopupResult (result); };
   #else
    juce::ignoreUnused (box);
   #endif
}

juce::String MainComponent::inputMenuLabel (const juce::String& deviceName, bool selected) const
{
   #if JUCE_WINDOWS
    if (selected)
    {
        if (deviceName.isEmpty())
            return recordDesktopAudio ? juce::String (desktopMixLabel) : juce::String ("Choose an input");

        if (recordDesktopAudio && canMixDesktop (deviceName))
            return deviceName + desktopMixSuffix;
    }
   #else
    juce::ignoreUnused (selected);
   #endif

    return deviceName.isEmpty() ? juce::String ("Choose an input") : deviceName;
}

void MainComponent::fillInputBox (juce::ComboBox& box)
{
    auto selected = preferredInput;

    if (selected == "Choose an input" || selected == "Web page" || selected == desktopMixLabel)
        selected.clear();

    if (asioActive())
    {
        if (inputChoices.empty())
            rebuildAsioChoices();

        const int index = matchingAsioInputIndex (selected);
        box.clear (juce::dontSendNotification);
        box.addItem (inputMenuLabel ({}, index < 0 && ! isDesktopAudio (selected) && ! isResample (selected)), 1);

        for (int i = 0; i < (int) inputChoices.size(); ++i)
        {
            const auto& label = inputChoices[(size_t) i].label;
            box.addItem (inputMenuLabel (label, label == selected), i + 2);
        }

       #if JUCE_WINDOWS
        box.addItem (desktopAudioLabel, desktopAudioItemId);
        box.addItem (browserInputLabel, browserItemId);
       #endif
        box.addItem (resampleLabel, resampleItemId);
       #if JUCE_WINDOWS
        const int browserChoice = isBrowserInput (selected) ? browserItemId : 0;
       #else
        const int browserChoice = 0;
       #endif
        const int chosen = browserChoice != 0 ? browserChoice
                         : isDesktopAudio (selected) ? desktopAudioItemId
                         : isResample (selected) ? resampleItemId
                         : (index >= 0 ? index + 2 : 1);
        box.setSelectedId (chosen, juce::dontSendNotification);
        return;
    }

    juce::StringArray names;

    if (auto* type = deviceManager.getCurrentDeviceTypeObject())
    {
        type->scanForDevices();
        names = type->getDeviceNames (true);
    }

    box.clear (juce::dontSendNotification);
    box.addItem (inputMenuLabel ({}, selected.isEmpty()), 1);
    auto id = 2;
    auto chosen = selected.isEmpty() ? 1 : 0;

    for (const auto& name : names)
    {
        box.addItem (inputMenuLabel (name, name == selected), id);

        if (name == selected)
            chosen = id;

        ++id;
    }

    if (chosen == 0 && selected.isNotEmpty() && ! isDesktopAudio (selected) && ! isResample (selected))
    {
        box.addItem (inputMenuLabel (selected, true), id);
        chosen = id;
    }

   #if JUCE_WINDOWS
    box.addItem (desktopAudioLabel, desktopAudioItemId);
    box.addItem (browserInputLabel, browserItemId);

    if (isBrowserInput (selected))
        chosen = browserItemId;
    else if (isDesktopAudio (selected))
        chosen = desktopAudioItemId;
   #endif

    box.addItem (resampleLabel, resampleItemId);

    if (isResample (selected))
        chosen = resampleItemId;

    if (chosen <= 0)
        chosen = 1;

    box.setSelectedId (chosen, juce::dontSendNotification);
}

void MainComponent::fillInputPopup (juce::ComboBox& box, juce::PopupMenu& menu)
{
    const int selected = box.getSelectedId();

    for (int i = 0; i < box.getNumItems(); ++i)
    {
        const int id = box.getItemId (i);
        auto text = inputDeviceName (box.getItemText (i));

        if (id <= 1)
            text = "Choose an input";

        menu.addItem (id, text, true, id == selected);
    }

   #if JUCE_WINDOWS
    const bool loopback = isHardwareLoopback (preferredInput);
    const bool included = recordDesktopAudio || isDesktopAudio (preferredInput) || loopback;
    juce::ignoreUnused (loopback, included);
   #endif
}

void MainComponent::setDesktopMix (bool on)
{
   #if ! JUCE_WINDOWS
    juce::ignoreUnused (on);
   #else
    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing Desktop Audio.");

        if (mixerPanel != nullptr)
            mixerPanel->syncFromOwner();

        return;
    }

    if (isHardwareLoopback (preferredInput))
    {
        if (mixerPanel != nullptr)
            mixerPanel->syncFromOwner();

        return;
    }

    if (isDesktopAudio (preferredInput) || isResample (preferredInput))
    {
        recordDesktopAudio = false;
        storeFlag ("recordDesktopAudio", false);

        if (isDesktopAudio (preferredInput))
            setPreferredInput ({});

        setStatus (isResample (preferredInput)
                       ? "Resample records " + appTitle() + ". Desktop audio is not added."
                       : "Desktop Audio is not added to the input.");

        if (mixerPanel != nullptr)
            mixerPanel->syncFromOwner();

        return;
    }

    recordDesktopAudio = on;
    storeFlag ("recordDesktopAudio", recordDesktopAudio);

    if (recordDesktopAudio && preferredInput.isEmpty())
    {
        recordDesktopAudio = false;
        storeFlag ("recordDesktopAudio", false);
        setPreferredInput (desktopAudioLabel);

        if (mixerPanel != nullptr)
            mixerPanel->syncFromOwner();

        return;
    }

    refreshInputDevices();

    if (audioSettingsPanel != nullptr)
        audioSettingsPanel->refresh();

    setStatus (recordDesktopAudio ? "Desktop Audio will record with " + preferredInput + "."
                                  : "Desktop Audio is not added to the input.");
   #endif
}

bool MainComponent::handleInputPopupResult (int result)
{
   #if ! JUCE_WINDOWS
    juce::ignoreUnused (result);
    return false;
   #else
    if (result != desktopMixItemId)
        return false;

    setDesktopMix (! recordDesktopAudio);
    return true;
   #endif
}

void MainComponent::refreshInputDevices()
{
    updatingSource = true;
    fillInputBox (sourceBox);
    updatingSource = false;

    if (getWidth() > 0)
        resized();
}

void MainComponent::chooseInputSource()
{
    if (updatingSource)
        return;

    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing the source.");
        refreshInputDevices();
        return;
    }

    setPreferredInput (sourceBox.getSelectedId() <= 1 ? juce::String() : sourceBox.getText());

    if (getWidth() > 0)
        resized();
}

juce::String MainComponent::restartPlayback (bool changeOutput, const juce::String& outputName,
                                             bool changeRate, double sampleRate,
                                             bool changeBuffer, int bufferSize)
{
    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing audio settings.");
        refreshPlaybackDevices();
        return "Stop the recording before changing audio settings.";
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);

    if (changeOutput)
    {
        setup.outputDeviceName = outputName;
        setup.useDefaultOutputChannels = true;
        setup.outputChannels.clear();
    }

    if (changeRate)
        setup.sampleRate = sampleRate;

    if (changeBuffer)
        setup.bufferSize = bufferSize;

    setup.inputDeviceName.clear();
    setup.useDefaultInputChannels = false;
    setup.inputChannels.clear();

    auto error = deviceManager.setAudioDeviceSetup (setup, true);

    if (error.isNotEmpty() && (setup.sampleRate != 0.0 || setup.bufferSize != 0))
    {
        setup.sampleRate = 0.0;
        setup.bufferSize = 0;
        error = deviceManager.setAudioDeviceSetup (setup, true);
    }

    if (error.isNotEmpty())
    {
        setStatus (error);
        refreshPlaybackDevices();
        return error;
    }

    saveAudioDevice();
    deviceManager.getAudioDeviceSetup (setup);
    const auto shown = setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName
                                                           : juce::String ("Windows default");
    auto message = "Playback: " + shown;

    if (setup.sampleRate > 0.0)
        message += ", " + juce::String (juce::roundToInt (setup.sampleRate)) + " Hz";

    if (setup.bufferSize > 0)
        message += ", " + juce::String (setup.bufferSize) + " samples";

    setStatus (message);
    keepVocoderInput();
    return {};
}

juce::String MainComponent::applyAudioDriver (const juce::String& type)
{
    if (inputRecording)
    {
        setStatus ("Stop the recording before changing audio settings.");
        return "Stop the recording before changing audio settings.";
    }

    if (type.isEmpty() || type == deviceManager.getCurrentAudioDeviceType())
        return {};

    const bool wantsExclusive = type == "Windows Audio (Exclusive Mode)";

    if (mixerLink != nullptr)
        mixerLink->prepareForOutput (wantsExclusive);

    deviceManager.setCurrentAudioDeviceType (type, true);

    if (mixerLink != nullptr)
    {
        const auto now = deviceManager.getCurrentAudioDeviceType();
        mixerLink->prepareForOutput (now == "Windows Audio (Exclusive Mode)");
    }

    if (type == "ASIO")
        ensureConnectedAsioDevice();

    saveAudioDevice();

    if (deviceManager.getCurrentAudioDevice() == nullptr)
    {
        setStatus ("Could not open " + type);
        return "Could not open " + type;
    }

    juce::AudioDeviceManager::AudioDeviceSetup setup;
    deviceManager.getAudioDeviceSetup (setup);
    const auto shown = setup.outputDeviceName.isNotEmpty() ? setup.outputDeviceName : type;
    setStatus (type + ": " + shown);
    keepVocoderInput();
    return {};
}

void MainComponent::setPreferredInput (const juce::String& nameIn)
{
    if (inputRecording || arrangeRecording)
    {
        setStatus ("Stop the recording before changing the source.");
        refreshInputDevices();
        return;
    }

    auto name = inputDeviceName (nameIn);

    if (name == "Choose an input" || name == "Web page" || name == desktopMixLabel)
        name.clear();

    if (isResample (name) && recordDesktopAudio)
    {
        recordDesktopAudio = false;
        storeFlag ("recordDesktopAudio", false);

        if (mixerPanel != nullptr)
            mixerPanel->syncFromOwner();
    }

    preferredInput = name;
    storeInputDevice (name);
    updatingSource = true;
    refreshInputDevices();
    updatingSource = false;

    if (name.isEmpty())
        setStatus ("Play a sound on the page and it is captured. Record uses the input you pick here.");
    else if (isResample (name))
        setStatus ("Record will capture what " + appTitle() + " is playing.");
    else if (isBrowserInput (name))
        setStatus ("Record will capture only the browser, not other apps or " + appTitle() + "'s own sound.");
    else if (recordDesktopAudio && canMixDesktop (name))
        setStatus ("Record will capture " + name + " and Desktop Audio.");
    else
        setStatus ("Record will capture " + name + ".");

    if (audioSettingsPanel != nullptr)
        audioSettingsPanel->refresh();

    keepVocoderInput();
}

void MainComponent::showAudioSettings()
{
    if (inputRecording)
    {
        setStatus ("Stop the recording before changing audio settings.");
        return;
    }

    if (audioSettingsWindow != nullptr)
    {
        audioSettingsWindow->toFront (true);

        if (audioSettingsPanel != nullptr)
            audioSettingsPanel->refresh();

        return;
    }

    auto* panel = new AudioSettingsPanel (*this);
    audioSettingsWindow = std::make_unique<AudioSettingsWindow> (*this, panel, theme.get());
    audioSettingsWindow->setVisible (true);

    if (audioSettingsPanel != nullptr)
        audioSettingsPanel->grabKeyboardFocus();
}

void MainComponent::closeAudioSettings()
{
    if (audioSettingsWindow == nullptr)
        return;

    audioSettingsWindow->setLookAndFeel (nullptr);
    audioSettingsWindow.reset();
}

void MainComponent::updateRecordIcon()
{
    const bool on = (recording || inputRecording) && ! inputPaused;
    const auto colour = on ? juce::Colour (0xffef0101) : juce::Colour (0xff9197a1);
    const auto over = on ? juce::Colour (0xffff5a5a) : juce::Colour (0xffffffff);
    const auto normal = loadIcon ("circle.svg", colour, true);
    const auto hot = loadIcon ("circle.svg", over, true);

    if (normal != nullptr)
        recordButton.setImages (normal.get(), hot != nullptr ? hot.get() : normal.get());
}

void MainComponent::recordClicked()
{
    if (recording || inputRecording || arrangeRecording)
    {
        setStatus ("Already recording. Press Stop to finish.");
        return;
    }

    if (preferredInput.isEmpty() && ! recordDesktopAudio)
    {
        setStatus ("Play a sound on the page to capture it. Pick an input, then Record, for a microphone or other source.");
        return;
    }

    startInputRecording();
}
