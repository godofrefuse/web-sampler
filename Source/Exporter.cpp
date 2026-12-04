#include "Exporter.h"
#include "AppName.h"
#include "Rolloff.h"
#include "Eq.h"
#include "Drive.h"
#include "Limit.h"
#include "Fx.h"
#include "Glitch.h"
#include "Arp.h"
#include "Comp.h"
#include "HqResample.h"

#include <cmath>
#include <iterator>
#include <unordered_map>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
#endif

namespace
{
juce::File uniqueFile (const juce::File& directory, const juce::String& stem, const juce::String& extension)
{
    auto file = directory.getChildFile (stem + extension);
    int suffix = 2;

    while (file.exists())
        file = directory.getChildFile (stem + "_" + juce::String (suffix++) + extension);

    return file;
}

juce::AudioBuffer<float> mixToStereoOrMono (const juce::AudioBuffer<float>& input)
{
    if (input.getNumChannels() <= 2)
        return input;

    juce::AudioBuffer<float> mixed (2, input.getNumSamples());
    mixed.clear();

    for (int channel = 0; channel < input.getNumChannels(); ++channel)
        mixed.addFrom (channel % 2, 0, input, channel, 0, input.getNumSamples(), 0.5f);

    return mixed;
}

// Export rate changes use the windowed-sinc converter, so going down in rate
// does not fold the highs back as noise, and going up does not dull them.
juce::AudioBuffer<float> resampleLinear (const juce::AudioBuffer<float>& input, double inputRate, double outputRate)
{
    if (input.getNumSamples() <= 0 || outputRate <= 0.0 || std::abs (inputRate - outputRate) < 1.0)
        return input;

    return resampleHq (input, inputRate, outputRate);
}

#if JUCE_WINDOWS
juce::String hresultText (HRESULT hr)
{
    return "0x" + juce::String::toHexString ((int) hr);
}

bool encodeMp3 (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate, juce::String& error)
{
    const HRESULT comHr = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    const bool uninitCom = SUCCEEDED (comHr);

    struct Shutdown
    {
        bool com = false;
        bool mf = false;
        ~Shutdown()
        {
            if (mf)
                MFShutdown();
            if (com)
                CoUninitialize();
        }
    } shutdown { uninitCom, false };

    HRESULT hr = MFStartup (MF_VERSION, MFSTARTUP_NOSOCKET);
    if (FAILED (hr))
    {
        error = "MP3 encoder failed to start (" + hresultText (hr) + ")";
        return false;
    }

    shutdown.mf = true;

    IMFSinkWriter* writer = nullptr;
    hr = MFCreateSinkWriterFromURL (file.getFullPathName().toWideCharPointer(), nullptr, nullptr, &writer);
    if (FAILED (hr) || writer == nullptr)
    {
        error = "Could not create the MP3 file (" + hresultText (hr) + ")";
        return false;
    }

    const UINT32 channels = (UINT32) juce::jlimit (1, 2, audio.getNumChannels());
    const UINT32 rate = (UINT32) std::llround (sampleRate);
    DWORD streamIndex = 0;

    IMFMediaType* outType = nullptr;
    MFCreateMediaType (&outType);
    outType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    outType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_MP3);
    outType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, channels);
    outType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    outType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 40000);
    hr = writer->AddStream (outType, &streamIndex);
    outType->Release();

    if (FAILED (hr))
    {
        writer->Release();
        error = "This sample rate cannot be stored as MP3 (" + hresultText (hr) + ")";
        return false;
    }

    IMFMediaType* inType = nullptr;
    MFCreateMediaType (&inType);
    inType->SetGUID (MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    inType->SetGUID (MF_MT_SUBTYPE, MFAudioFormat_PCM);
    inType->SetUINT32 (MF_MT_AUDIO_NUM_CHANNELS, channels);
    inType->SetUINT32 (MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
    inType->SetUINT32 (MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    inType->SetUINT32 (MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 2);
    inType->SetUINT32 (MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * channels * 2);
    hr = writer->SetInputMediaType (streamIndex, inType, nullptr);
    inType->Release();

    if (FAILED (hr))
    {
        writer->Release();
        error = "Could not set the MP3 input format (" + hresultText (hr) + ")";
        return false;
    }

    hr = writer->BeginWriting();
    if (FAILED (hr))
    {
        writer->Release();
        error = "Could not start the MP3 encoder (" + hresultText (hr) + ")";
        return false;
    }

    constexpr int chunk = 4096;
    juce::int64 framesWritten = 0;
    bool ok = true;

    for (int offset = 0; offset < audio.getNumSamples(); offset += chunk)
    {
        const int frames = juce::jmin (chunk, audio.getNumSamples() - offset);
        const DWORD bytes = (DWORD) frames * channels * 2;

        IMFMediaBuffer* buffer = nullptr;
        hr = MFCreateMemoryBuffer (bytes, &buffer);
        if (FAILED (hr) || buffer == nullptr)
        {
            ok = false;
            error = "Could not allocate an MP3 buffer";
            break;
        }

        BYTE* dest = nullptr;
        buffer->Lock (&dest, nullptr, nullptr);
        auto* pcm = reinterpret_cast<int16_t*> (dest);

        for (int frame = 0; frame < frames; ++frame)
        {
            for (UINT32 channel = 0; channel < channels; ++channel)
            {
                const float sample = juce::jlimit (-1.0f, 1.0f, audio.getSample ((int) channel, offset + frame));
                pcm[frame * channels + channel] = (int16_t) std::lrintf (sample * 32767.0f);
            }
        }

        buffer->Unlock();
        buffer->SetCurrentLength (bytes);

        IMFSample* sample = nullptr;
        MFCreateSample (&sample);
        sample->AddBuffer (buffer);
        buffer->Release();

        const auto toTicks = [rate] (juce::int64 framesToConvert)
        {
            return (LONGLONG) std::llround (framesToConvert * 10000000.0 / (double) rate);
        };

        sample->SetSampleTime (toTicks (framesWritten));
        sample->SetSampleDuration (toTicks (frames));
        hr = writer->WriteSample (streamIndex, sample);
        sample->Release();
        framesWritten += frames;

        if (FAILED (hr))
        {
            ok = false;
            error = "Could not write MP3 samples (" + hresultText (hr) + ")";
            break;
        }
    }

    if (ok)
    {
        hr = writer->Finalize();
        if (FAILED (hr))
        {
            ok = false;
            error = "Could not finish the MP3 file (" + hresultText (hr) + ")";
        }
    }

    writer->Release();

    if (! ok)
        file.deleteFile();

    return ok;
}
#endif

bool isSupportedMp3Rate (double sampleRate)
{
    const int rate = (int) std::llround (sampleRate);
    const int supported[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };

    for (int candidate : supported)
        if (candidate == rate)
            return true;

    return false;
}

double nearestRate (double wanted, const int* rates, int count)
{
    int best = rates[0];
    double bestDiff = std::abs (wanted - (double) best);

    for (int i = 1; i < count; ++i)
    {
        const double diff = std::abs (wanted - (double) rates[i]);

        if (diff < bestDiff)
        {
            best = rates[i];
            bestDiff = diff;
        }
    }

    return (double) best;
}

double snapRate (double wanted, const int* rates, int count, bool& changed)
{
    const double snapped = nearestRate (wanted, rates, count);
    changed = std::abs (snapped - wanted) >= 1.0;
    return snapped;
}

void peakNormalize (juce::AudioBuffer<float>& audio)
{
    float peak = 0.0f;

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
        peak = juce::jmax (peak, audio.getMagnitude (channel, 0, audio.getNumSamples()));

    if (peak < 1.0e-8f)
        return;

    audio.applyGain (0.999f / peak);
}

juce::AudioBuffer<float> copyQuietChannel (const juce::AudioBuffer<float>& input)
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

juce::AudioBuffer<float> mixToMono (const juce::AudioBuffer<float>& input)
{
    if (input.getNumChannels() <= 1)
        return input;

    juce::AudioBuffer<float> mixed (1, input.getNumSamples());
    mixed.clear();
    const float gain = 1.0f / (float) input.getNumChannels();

    for (int channel = 0; channel < input.getNumChannels(); ++channel)
        mixed.addFrom (0, 0, input, channel, 0, input.getNumSamples(), gain);

    return mixed;
}

// Quantize to the integer grid the writer keeps. Rectangular is half an LSB,
// triangular is one LSB, and noise shaped feeds that error into the next sample.
void applyDither (juce::AudioBuffer<float>& audio, int bits, ExportDither kind)
{
    if (kind == ExportDither::none || bits >= 32 || bits <= 1)
        return;

    const double scale = (double) (1 << (bits - 1));
    const double step = 1.0 / scale;
    const double ceiling = 1.0 - step;
    juce::Random random;

    for (int channel = 0; channel < audio.getNumChannels(); ++channel)
    {
        auto* data = audio.getWritePointer (channel);
        auto error = 0.0;

        for (int sample = 0; sample < audio.getNumSamples(); ++sample)
        {
            const double noise = kind == ExportDither::rectangular
                                     ? (random.nextDouble() - 0.5) * step
                                     : (random.nextDouble() - random.nextDouble()) * step;
            auto value = (double) data[sample] + noise;

            if (kind == ExportDither::shaped)
                value -= error;

            value = juce::jlimit (-1.0, ceiling, value);
            const double quantized = std::round (value * scale) / scale;
            data[sample] = (float) quantized;

            if (kind == ExportDither::shaped)
                error = quantized - value;
        }
    }
}

const char* extensionFor (ExportFormat format)
{
    switch (format)
    {
        case ExportFormat::aiff: return ".aiff";
        case ExportFormat::flac: return ".flac";
        case ExportFormat::ogg:  return ".ogg";
        case ExportFormat::mp3:  return ".mp3";
        case ExportFormat::opus: return ".opus";
        case ExportFormat::wav:
        default:                 return ".wav";
    }
}

std::unordered_map<juce::String, juce::String> metadataMap (const juce::StringPairArray& pairs)
{
    std::unordered_map<juce::String, juce::String> values;
    const auto& keys = pairs.getAllKeys();

    for (int i = 0; i < keys.size(); ++i)
        values[keys[i]] = pairs.getValue (keys[i], {});

    return values;
}

bool writeAudioFile (juce::AudioFormat& format,
                     const juce::File& file,
                     const juce::AudioBuffer<float>& audio,
                     double sampleRate,
                     int bitsPerSample,
                     juce::AudioFormatWriterOptions::SampleFormat sampleFormat,
                     int qualityIndex,
                     const std::unordered_map<juce::String, juce::String>& metadata,
                     juce::String& error)
{
    file.deleteFile();
    auto fileStream = file.createOutputStream();

    if (fileStream == nullptr || fileStream->failedToOpen())
    {
        error = "Could not open " + file.getFullPathName();
        return false;
    }

    std::unique_ptr<juce::OutputStream> stream (fileStream.release());

    auto options = juce::AudioFormatWriterOptions{}
                       .withSampleRate (sampleRate)
                       .withNumChannels (audio.getNumChannels())
                       .withBitsPerSample (bitsPerSample)
                       .withSampleFormat (sampleFormat)
                       .withQualityOptionIndex (qualityIndex)
                       .withMetadataValues (metadata);

    auto writer = format.createWriterFor (stream, options);

    if (writer == nullptr)
    {
        error = "Could not write " + file.getFileName();
        file.deleteFile();
        return false;
    }

    if (! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
    {
        error = "Could not write the audio samples";
        writer.reset();
        file.deleteFile();
        return false;
    }

    return true;
}
} // namespace

juce::String makeClipFileStem (juce::String name)
{
    name = name.trim();
    juce::String stem;
    bool pendingSeparator = false;

    for (int i = 0; i < name.length(); ++i)
    {
        const juce::juce_wchar character = name[i];

        if (juce::CharacterFunctions::isLetterOrDigit (character))
        {
            if (pendingSeparator && stem.isNotEmpty())
                stem << "_";

            stem << juce::String::charToString (character).toLowerCase();
            pendingSeparator = false;
        }
        else
        {
            pendingSeparator = true;
        }
    }

    stem = stem.trimCharactersAtStart ("_").trimCharactersAtEnd ("_");

    if (stem.isEmpty())
        stem = "clip";

    if (stem.length() > 80)
        stem = stem.substring (0, 80);

    return stem;
}

juce::String shortSampleRate (double rate)
{
    const int hz = (int) std::llround (rate);

    if (hz <= 0)
        return {};

    if (hz % 1000 == 0)
        return juce::String (hz / 1000) + "kHz";

    auto text = juce::String (hz / 1000.0, 3);

    while (text.endsWithChar ('0'))
        text = text.dropLastCharacters (1);

    if (text.endsWithChar ('.'))
        text = text.dropLastCharacters (1);

    return text + "kHz";
}

juce::String savedClipStem (const juce::String& name, double rate)
{
    auto stem = makeClipFileStem (name);
    const auto label = shortSampleRate (rate);

    if (label.isEmpty())
        return stem;

    return stem + "_" + label;
}

bool writeWavFile (const juce::File& file,
                   const juce::AudioBuffer<float>& audio,
                   double sampleRate,
                   int bitsPerSample,
                   const juce::StringPairArray& metadata,
                   juce::String& error)
{
    if (audio.getNumSamples() <= 0 || audio.getNumChannels() <= 0 || sampleRate <= 0.0)
    {
        error = "Clip has no audio";
        return false;
    }

    juce::WavAudioFormat format;
    const auto sampleFormat = bitsPerSample == 32
                                  ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                  : juce::AudioFormatWriterOptions::SampleFormat::integral;

    return writeAudioFile (format,
                           file,
                           audio,
                           sampleRate,
                           bitsPerSample,
                           sampleFormat,
                           0,
                           metadataMap (metadata),
                           error);
}

juce::AudioBuffer<float> renderClipAudio (const ExportRequest& request)
{
    if (request.audio == nullptr || request.audio->getNumSamples() <= 0 || request.sampleRate <= 0.0)
        return {};

    juce::AudioBuffer<float> prepared (*request.audio);
    const bool reverseWhole = request.glitch && request.glitchKind == 2;

    if (reverseWhole)
        reverseMixBuffer (prepared, request.glitchB);

    if (request.spread)
        prepared = copyQuietChannel (prepared);

    if (request.mono)
        prepared = mixToMono (prepared);

    if (request.arp)
    {
        ArpSettings settings;
        settings.on = true;
        settings.sample = true;
        settings.pattern = request.arpPattern;
        settings.rate = request.arpRate;
        settings.octaves = request.arpOctaves;
        settings.gate = request.arpGate;
        applyArpSample (prepared, request.sampleRate, settings, request.bpm);
    }

    const int dryLength = prepared.getNumSamples();

    if (request.tailSeconds > 0.0)
        prepared.setSize (prepared.getNumChannels(),
                          dryLength + (int) std::llround (juce::jlimit (0.0, 10.0, request.tailSeconds) * request.sampleRate),
                          true, true, true);

    if (request.rolloffLow >= 20.0f || request.rolloffHigh >= 1000.0f)
        applyRolloffBuffer (prepared, request.sampleRate, request.rolloffLow, request.rolloffHigh, request.rolloffCurve);

    if (request.eqBands)
    {
        EqSettings settings;
        settings.on = true;

        for (int index = 0; index < eqPointCount; ++index)
        {
            settings.point[index].on = request.eqPointOn[index];
            settings.point[index].type = request.eqPointType[index];
            settings.point[index].hz = request.eqPointHz[index];
            settings.point[index].gainDb = request.eqPointDb[index];
            settings.point[index].q = request.eqPointQ[index];
            settings.point[index].slope = eqNormalizeSlope (request.eqPointSlope[index]);
        }

        applyEqBuffer (prepared, request.sampleRate, settings);
    }

    if (request.drive || request.color.active())
    {
        DriveSettings settings;
        settings.on = request.drive;
        settings.color = request.color;
        settings.drive = request.driveAmount;
        settings.filter = request.driveFilter;
        settings.mix = request.driveMix;
        settings.mode = request.driveMode;
        settings.wave = request.driveWave;
        applyDriveBuffer (prepared, request.sampleRate, settings);
    }

    if (request.comp || request.deEss)
    {
        CompSettings settings;
        settings.on = request.comp;
        settings.deEssOn = request.deEss;
        settings.deEssFreq = request.deEssFreq;
        settings.deEssThresholdDb = request.deEssThreshold;
        settings.deEssRangeDb = request.deEssRange;
        settings.thresholdDb = request.compThreshold;
        settings.ratio = request.compRatio;
        settings.attackMs = request.compAttack;
        settings.releaseMs = request.compRelease;
        settings.makeupDb = request.compMakeup;
        applyCompBuffer (prepared, request.sampleRate, settings);
    }

    if (request.fx)
    {
        FxSettings settings;
        settings.kind = request.fxKind;
        settings.type = request.fxType;
        settings.mix = request.fxMix;
        settings.a = request.fxA;
        settings.b = request.fxB;
        settings.on = true;
        settings.reverb.on = request.fxReverbOn;
        settings.reverb.type = request.fxType;
        settings.reverb.mix = request.fxReverbMix;
        settings.reverb.a = request.fxReverbA;
        settings.reverb.b = request.fxReverbB;
        settings.delay.on = request.fxDelayOn;
        settings.delay.mix = request.fxDelayMix;
        settings.delay.a = request.fxDelayA;
        settings.delay.b = request.fxDelayB;
        settings.chorus.on = request.fxChorusOn;
        settings.chorus.mix = request.fxChorusMix;
        settings.chorus.a = request.fxChorusA;
        settings.chorus.b = request.fxChorusB;
        unpackFxExtra (request.fxExtra, settings);
        // Clips keep reverb, delay, and chorus as layers. A clip with only the
        // Harmonizer on must not fall back to the single-effect mode.
        settings.on = settings.layered();
        applyFxBuffer (prepared, request.sampleRate, settings, request.bpm);
    }

    if (request.glitch && ! reverseWhole)
    {
        GlitchSettings settings;
        settings.kind = request.glitchKind;
        settings.a = request.glitchA;
        settings.b = request.glitchB;
        settings.c = request.glitchC;
        settings.style = request.glitchStyle;
        settings.filter = request.glitchFilter;
        settings.tone = request.glitchTone;
        settings.mix = request.glitchMix;
        settings.steps = request.glitchSteps;
        settings.on = true;
        applyGlitchBuffer (prepared, request.sampleRate, settings, request.bpm);
    }

    if (request.limit)
    {
        LimitSettings settings;
        settings.on = true;
        settings.thresholdDb = request.limitThreshold;
        settings.releaseMs = request.limitRelease;
        settings.ceilingDb = request.limitCeiling;
        settings.gainDb = request.limitGain;
        applyLimitBuffer (prepared, request.sampleRate, settings);
    }


    if (request.tailSeconds > 0.0)
    {
        // Keep the ring-out, then drop what is below -80 dB.
        int last = dryLength;

        for (int channel = 0; channel < prepared.getNumChannels(); ++channel)
        {
            const float* data = prepared.getReadPointer (channel);

            for (int index = prepared.getNumSamples() - 1; index >= last; --index)
            {
                if (std::abs (data[index]) > 1.0e-4f)
                {
                    last = index + 1;
                    break;
                }
            }
        }

        if (last < prepared.getNumSamples())
            prepared.setSize (prepared.getNumChannels(), last, true, true, true);
    }

    if (request.normalize)
        peakNormalize (prepared);

    applyMasterBuffer (prepared, request.sampleRate, request.master, request.bpm);
    return prepared;
}

ExportResult exportClip (const ExportRequest& request)
{
    ExportResult result;
    auto audio = request.audio;

    if (audio == nullptr || audio->getNumSamples() <= 0 || request.sampleRate <= 0.0)
    {
        result.error = "Clip has no audio";
        return result;
    }

    if (! request.directory.createDirectory())
    {
        result.error = "Could not create " + request.directory.getFullPathName();
        return result;
    }

    juce::AudioBuffer<float> prepared = renderClipAudio (request);

    double rate = request.outputSampleRate > 0.0 ? request.outputSampleRate : request.sampleRate;
    bool rateChanged = false;

    if (request.format == ExportFormat::mp3)
    {
        const int mp3Rates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
        rate = snapRate (rate, mp3Rates, (int) std::size (mp3Rates), rateChanged);
    }
    else if (request.format == ExportFormat::ogg)
    {
        const int oggRates[] = { 8000, 11025, 12000, 16000, 22050, 32000, 44100, 48000, 88200, 96000 };
        rate = snapRate (rate, oggRates, (int) std::size (oggRates), rateChanged);
    }
    else if (request.format == ExportFormat::opus)
    {
        const int opusRates[] = { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000, 96000 };
        rate = snapRate (rate, opusRates, (int) std::size (opusRates), rateChanged);
    }
    else if (request.format == ExportFormat::flac)
    {
        const int flacRates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 88200, 96000, 192000 };
        rate = snapRate (rate, flacRates, (int) std::size (flacRates), rateChanged);
    }

    if (std::abs (rate - request.sampleRate) >= 1.0)
        prepared = resampleLinear (prepared, request.sampleRate, rate);

    const auto stem = savedClipStem (request.name, rate);
    const bool rateUntouched = std::abs (rate - request.sampleRate) < 1.0;

    if (request.format == ExportFormat::mp3
        && ! request.normalize
        && ! request.master.on
        && ! request.mono
        && request.rolloffLow < 20.0f
        && request.rolloffHigh < 1000.0f
        && ! request.eqBands
        && ! request.drive
        && ! request.color.active()
        && ! request.limit
        && ! request.fx
        && ! request.glitch
        && ! request.comp
        && rateUntouched
        && request.originalMp3 != nullptr
        && request.originalMp3->getSize() > 0)
    {
        result.file = uniqueFile (request.directory, stem, ".mp3");
        auto stream = result.file.createOutputStream();

        if (stream == nullptr || ! stream->write (request.originalMp3->getData(), request.originalMp3->getSize()))
        {
            result.error = "Could not write the original MP3";
            result.file.deleteFile();
            return result;
        }

        result.ok = true;
        return result;
    }

    int bits = request.bitsPerSample == 16 || request.bitsPerSample == 32 ? request.bitsPerSample : 24;

    if ((request.format == ExportFormat::aiff || request.format == ExportFormat::flac) && bits == 32)
    {
        bits = 24;
        result.note = "Saved as 24-bit. This format does not store 32-bit float.";
    }
    else if (request.format == ExportFormat::ogg || request.format == ExportFormat::mp3 || request.format == ExportFormat::opus)
    {
        bits = 32;
    }

    if (rateChanged)
    {
        const auto rateNote = juce::String (extensionFor (request.format)).substring (1).toUpperCase()
                              + " was saved at " + juce::String ((int) std::llround (rate)) + " Hz.";
        result.note = result.note.isEmpty() ? rateNote : result.note + " " + rateNote;
    }

    if (request.format == ExportFormat::opus && std::abs (rate - 48000.0) >= 1.0)
    {
        const auto opusNote = "Opus plays back at 48000 Hz.";
        result.note = result.note.isEmpty() ? opusNote : result.note + " " + opusNote;
    }

    if (request.dither != ExportDither::none && bits < 32)
        applyDither (prepared, bits, request.dither);

    auto sampleFormat = bits == 32
                            ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                            : juce::AudioFormatWriterOptions::SampleFormat::integral;
    int quality = 0;
    std::unordered_map<juce::String, juce::String> metadata;

    if (request.format == ExportFormat::wav)
    {
        metadata = metadataMap (juce::WavAudioFormat::createBWAVMetadata (request.description,
                                                                           appTitle(),
                                                                           "",
                                                                           juce::Time::getCurrentTime(),
                                                                           0,
                                                                           request.pageUrl));
    }
    else if (request.format == ExportFormat::ogg)
    {
        quality = 8;
        metadata[juce::OggVorbisAudioFormat::encoderName] = appTitle();
        metadata[juce::OggVorbisAudioFormat::id3title] = request.name;
        metadata[juce::OggVorbisAudioFormat::id3comment] = request.description;
    }
    else if (request.format == ExportFormat::flac)
    {
        quality = 5;
    }
    else if (request.format == ExportFormat::opus)
    {
        quality = 10;
        metadata[juce::OpusAudioFormat::encoderName] = appTitle();
    }

    result.file = uniqueFile (request.directory, stem, extensionFor (request.format));

    if (request.format == ExportFormat::mp3)
    {
       #if JUCE_WINDOWS
        auto encoded = mixToStereoOrMono (prepared);

        if (encoded.getNumChannels() == 1)
        {
            juce::AudioBuffer<float> stereo (2, encoded.getNumSamples());
            stereo.copyFrom (0, 0, encoded, 0, 0, encoded.getNumSamples());
            stereo.copyFrom (1, 0, encoded, 0, 0, encoded.getNumSamples());
            encoded = std::move (stereo);
            const auto mp3Note = "MP3 was saved in stereo.";
            result.note = result.note.isEmpty() ? mp3Note : result.note + " " + mp3Note;
        }

        if (! encodeMp3 (result.file, encoded, rate, result.error))
            return result;

        result.ok = true;
        return result;
       #else
        result.error = "MP3 export is not built for this system yet";
        return result;
       #endif
    }

    std::unique_ptr<juce::AudioFormat> format;

    switch (request.format)
    {
        case ExportFormat::aiff: format = std::make_unique<juce::AiffAudioFormat>(); break;
        case ExportFormat::flac: format = std::make_unique<juce::FlacAudioFormat>(); break;
        case ExportFormat::ogg:  format = std::make_unique<juce::OggVorbisAudioFormat>(); break;
        case ExportFormat::opus: format = std::make_unique<juce::OpusAudioFormat>(); break;
        case ExportFormat::wav:
        default:                 format = std::make_unique<juce::WavAudioFormat>(); break;
    }

    if (! writeAudioFile (*format,
                          result.file,
                          prepared,
                          rate,
                          bits,
                          sampleFormat,
                          quality,
                          metadata,
                          result.error))
        return result;

    result.ok = true;
    return result;
}
