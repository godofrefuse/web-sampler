#include "MainShared.h"

// MainComponent: The waveform strip component.

void MainComponent::WaveformStrip::setSource (std::shared_ptr<juce::AudioBuffer<float>> audio)
{
    if (audio == source)
        return;

    columnCount = -1;
    source = std::move (audio);
    touchWave();
}

void MainComponent::WaveformStrip::clear()
{
    peaks.clear();
    source.reset();
    columnCount = -1;
    editor = false;
    numSamples = 0;
    viewStart = 0;
    viewSpan = 0;
    cropStart = 0;
    cropEnd = 0;
    caption.clear();
    slices.clear();
    playhead = -1.0f;
    playheadDeviceX = -1;
    playheadDevice = -1.0f;
    drag = 0;
    showIdleTicks();
    touchWave();
    repaint();
}

void MainComponent::WaveformStrip::showIdleTicks()
{
    loopShown = false;

    for (auto* tick : { &fadeButton, &monoButton, &trimButton })
    {
        tick->setVisible (true);
        tick->setEnabled (false);
    }
}

void MainComponent::WaveformStrip::setTrim (bool on)
{
    trimOn = on;
    trimButton.setToggleState (on, juce::dontSendNotification);

    if (on && fadeView)
    {
        fadeView = false;
        fadeButton.setToggleState (false, juce::dontSendNotification);
    }

    // The trim bars are part of the drawn wave, so it is drawn again with or without them.
    touchWave();
    repaint();
}

void MainComponent::WaveformStrip::setLive (std::vector<float> next)
{
    peaks = std::move (next);
    source.reset();
    columnCount = -1;
    editor = false;
    drag = 0;
    playhead = -1.0f;
    playheadDeviceX = -1;
    playheadDevice = -1.0f;
    showIdleTicks();
    touchWave();
    repaint();
    juce::Desktop::getInstance().getMainMouseSource().forceMouseCursorUpdate();
}

void MainComponent::WaveformStrip::setEditor (std::vector<float> next, int sampleCount, int start, int end,
                                              bool loop, const juce::String& text, bool keepView, bool showLoop)
{
    // Slice markers belong to what showed them: anything shown anew starts without them
    // (the Sampler's sample sets its own again).
    if (! slices.empty())
    {
        slices.clear();
        sliceDragged = -1;
        repaint();
    }

    const int nextCount = juce::jmax (1, sampleCount);

    // The list refreshes often while a clip plays. When nothing about the wave has
    // changed, the drawn wave is kept: redrawing it all made the playhead skip a frame.
    {
        const int sameStart = juce::jlimit (0, nextCount - 1, start);
        const int sameEnd = juce::jlimit (sameStart + 1, nextCount, end);

        if (editor && keepView && nextCount == numSamples && sameStart == cropStart && sameEnd == cropEnd
            && caption == text && loopShown == showLoop
            && (! showLoop || loopButton.getToggleState() == loop) && peaks == next)
            return;
    }

    if (! keepView || nextCount != numSamples)
    {
        viewStart = 0;
        viewSpan = 0;
    }
    else if (viewSpan > 0)
    {
        viewSpan = juce::jmin (viewSpan, nextCount);
        viewStart = juce::jlimit (0, juce::jmax (0, nextCount - viewSpan), viewStart);
    }

    peaks = std::move (next);
    columnCount = -1;
    editor = true;
    numSamples = nextCount;
    cropStart = juce::jlimit (0, numSamples - 1, start);
    cropEnd = juce::jlimit (cropStart + 1, numSamples, end);
    caption = text;
    for (auto* tick : { &fadeButton, &monoButton, &trimButton })
    {
        tick->setVisible (true);
        tick->setEnabled (true);
    }

    loopShown = showLoop;

    if (showLoop)
        loopButton.setToggleState (loop, juce::dontSendNotification);
    touchWave();
    repaint();
    juce::Desktop::getInstance().getMainMouseSource().forceMouseCursorUpdate();
}

bool MainComponent::WaveformStrip::loopChecked() const
{
    return loopShown && loopButton.getToggleState();
}

void MainComponent::WaveformStrip::setFades (int fadeInSamples, int fadeOutSamples)
{
    const int room = juce::jmax (0, cropEnd - cropStart);
    const int half = room / 2;
    const int nextIn = juce::jlimit (0, half, fadeInSamples);
    const int nextOut = juce::jlimit (0, half, fadeOutSamples);

    if (nextIn == fadeIn && nextOut == fadeOut)
        return;

    fadeIn = nextIn;
    fadeOut = nextOut;
    touchWave();
    repaint();
}

void MainComponent::WaveformStrip::setCrop (int start, int end, const juce::String& text)
{
    cropStart = juce::jlimit (0, juce::jmax (0, numSamples - 1), start);
    cropEnd = juce::jlimit (cropStart + 1, juce::jmax (cropStart + 1, numSamples), end);
    caption = text;
    touchWave();
    repaint();
}

void MainComponent::WaveformStrip::touchWave()
{
    waveImageDirty = true;
}

// The real screen scale, as the wave image was drawn. Windows display scaling
// (125%, 150%) is not in the desktop scale factor, and a line placed with that
// one straddles two screen pixels and shimmers as it moves.
float MainComponent::WaveformStrip::pixelScale() const
{
    return juce::jmax (1.0f, waveImageScale);
}

// Pixel grid starts at the window's corner, not the screen's.
juce::Point<float> MainComponent::WaveformStrip::pixelOrigin() const
{
    if (auto* top = getTopLevelComponent(); top != nullptr && top != this)
        return top->getLocalPoint (this, juce::Point<float>());

    return {};
}

void MainComponent::WaveformStrip::paintPlayhead (juce::Graphics& g, juce::Rectangle<float> area) const
{
    if (playheadDeviceX < 0)
        return;

    const float scale = pixelScale();
    const auto origin = pixelOrigin();
    const int top = (int) std::floor ((origin.y + area.getY()) * scale);
    const int bottom = (int) std::ceil ((origin.y + area.getBottom()) * scale);
    // The line sits at its exact place, spread over three screen pixels by a soft tent.
    // On whole pixels it stepped unevenly (1, 1, 2 pixels a frame) and looked like it
    // jumped. A plain two-pixel line between pixels changed width and pulsed. The tent's
    // weights change smoothly as it moves, so it glides with an even brightness.
    const float y = (float) top / scale - origin.y;
    const float height = (float) juce::jmax (1, bottom - top) / scale;
    const auto colour = Accents::get (Accents::playhead);
    const float centre = playheadDevice;
    const int first = (int) std::floor (centre - 1.5f);

    for (int column = first; column <= first + 3; ++column)
    {
        const float distance = std::abs ((float) column + 0.5f - centre);
        const float weight = juce::jlimit (0.0f, 1.0f, 1.25f * (1.0f - distance / 1.6f));

        if (weight <= 0.01f)
            continue;

        g.setColour (colour.withMultipliedAlpha (weight));
        g.fillRect (juce::Rectangle<float> ((float) column / scale - origin.x, y, 1.0f / scale, height));
    }
}

void MainComponent::WaveformStrip::setPlayhead (float normalised, bool force)
{
    const float shown = normalised < 0.0f || playheadHidden ? -1.0f : juce::jlimit (0.0f, 1.0f, normalised);
    const int previous = playheadDeviceX;
    const float previousDevice = playheadDevice;
    playhead = shown;
    float localX = 0.0f;
    const bool hasNew = playheadLocalX (localX);
    const float device = hasNew ? (pixelOrigin().x + localX) * pixelScale() : -1.0f;
    const int column = hasNew ? (int) std::floor (device) : -1;

    // Repaint only the strip around the line, and only once it has moved a
    // twentieth of a pixel. Repainting the whole wave every refresh misses frames.
    if (! force && column == previous && std::abs (device - previousDevice) < 0.05f)
        return;

    playheadDeviceX = column;
    playheadDevice = device;

    if (force || previous < 0 || column < 0 || waveImageDirty)
    {
        repaint();
        return;
    }

    auto dirty = playheadRepaint (previous);
    dirty = dirty.getUnion (playheadRepaint (column));
    repaint (dirty);
}

juce::Rectangle<float> MainComponent::WaveformStrip::waveArea() const
{
    auto area = getLocalBounds().toFloat().reduced (8.0f, 6.0f);

    if (editor)
        area.removeFromTop (26.0f);

    return area;
}

int MainComponent::WaveformStrip::shownStart() const
{
    if (numSamples <= 0)
        return 0;

    return juce::jlimit (0, numSamples - 1, viewStart);
}

int MainComponent::WaveformStrip::shownSpan() const
{
    if (numSamples <= 0)
        return 1;

    if (viewSpan <= 0 || viewSpan >= numSamples)
        return numSamples;

    return juce::jlimit (1, numSamples, viewSpan);
}

int MainComponent::WaveformStrip::sampleCount() const
{
    return numSamples;
}

bool MainComponent::WaveformStrip::isZoomed() const
{
    return numSamples > 0 && viewSpan > 0 && viewSpan < numSamples;
}

void MainComponent::WaveformStrip::setView (int start, int span)
{
    if (numSamples <= 0 || span >= numSamples)
    {
        viewStart = 0;
        viewSpan = 0;
    }
    else
    {
        viewSpan = juce::jlimit (1, numSamples - 1, span);
        viewStart = juce::jlimit (0, numSamples - viewSpan, start);
    }

    touchWave();
    repaint();
}

void MainComponent::WaveformStrip::setPeaks (std::vector<float> next)
{
    peaks = std::move (next);
    columnCount = -1;
    touchWave();
    repaint();
}

float MainComponent::WaveformStrip::sampleToX (int sample) const
{
    const auto area = waveArea();

    if (numSamples <= 0)
        return area.getX();

    const float span = (float) juce::jmax (1, shownSpan());
    return area.getX() + area.getWidth() * ((float) sample - (float) shownStart()) / span;
}

int MainComponent::WaveformStrip::xToSample (float x) const
{
    const auto area = waveArea();
    const float amount = juce::jlimit (0.0f, 1.0f, (x - area.getX()) / juce::jmax (1.0f, area.getWidth()));
    const int sample = shownStart() + (int) std::llround ((double) amount * (double) shownSpan());
    return juce::jlimit (0, numSamples, sample);
}

int MainComponent::WaveformStrip::xToSampleRaw (float x) const
{
    const auto area = waveArea();
    const double width = (double) juce::jmax (1.0f, area.getWidth());
    const double amount = (double) (x - area.getX()) / width;
    const auto sample = (juce::int64) shownStart() + std::llround (amount * (double) shownSpan());
    return (int) juce::jlimit ((juce::int64) 0, (juce::int64) numSamples, sample);
}

float MainComponent::WaveformStrip::edgeX (int sample, bool start) const
{
    const auto area = waveArea();
    const float raw = sampleToX (sample);

    if (! isZoomed())
        return raw;

    // The real sample is outside this view. Keep that edge on its own side.
    const int viewBegin = shownStart();
    const int viewEnd = viewBegin + shownSpan();

    if (start && sample < viewBegin)
        return area.getX();

    if (! start && sample > viewEnd)
        return area.getRight() - 1.0f;

    return raw;
}

juce::Rectangle<int> MainComponent::WaveformStrip::playheadRepaint (int deviceX) const
{
    if (deviceX < 0)
        return {};

    const float scale = pixelScale();
    const auto origin = pixelOrigin();
    const auto area = waveArea();
    const int top = (int) std::floor ((origin.y + area.getY()) * scale) - 2;
    const int bottom = (int) std::ceil ((origin.y + area.getBottom()) * scale) + 2;
    const float x = (float) (deviceX - 2) / scale - origin.x;
    const float y = (float) top / scale - origin.y;

    return juce::Rectangle<float> (x, y, (6.0f + scale) / scale,
                                   (float) (bottom - top) / scale).getSmallestIntegerContainer();
}

bool MainComponent::WaveformStrip::playheadLocalX (float& x) const
{
    if (playhead < 0.0f || numSamples <= 0)
        return false;

    const auto area = waveArea();
    const float sample = playhead * (float) numSamples;
    const float frac = (sample - (float) shownStart()) / (float) juce::jmax (1, shownSpan());

    if (frac < -0.001f || frac > 1.001f)
        return false;

    x = area.getX() + area.getWidth() * juce::jlimit (0.0f, 1.0f, frac);
    return true;
}

int MainComponent::WaveformStrip::handleAt (float x) const
{
    if (! editor)
        return 0;

    if (fadeView)
    {
        const int room = juce::jmax (0, cropEnd - cropStart);
        const int inPoint = juce::jlimit (cropStart, cropEnd, cropStart + juce::jmin (fadeIn, room / 2));
        const int outPoint = juce::jlimit (cropStart, cropEnd, cropEnd - juce::jmin (fadeOut, room / 2));
        const float inX = sampleToX (inPoint);
        const float outX = sampleToX (outPoint);
        const float inDistance = std::abs (x - inX);
        const float outDistance = std::abs (x - outX);

        if (inDistance <= 10.0f && inDistance <= outDistance)
            return 5;

        if (outDistance <= 10.0f)
            return 6;

        return 0;
    }

    if (! trimOn)
        return 0;

    const float startX = edgeX (cropStart, true);
    const float endX = edgeX (cropEnd, false);
    const float startDistance = std::abs (x - startX);
    const float endDistance = std::abs (x - endX);

    if (startDistance <= 10.0f && startDistance <= endDistance)
        return 1;

    if (endDistance <= 10.0f)
        return 2;

    if (x < startX)
        return 1;

    if (x > endX)
        return 2;

    return 0;
}

void MainComponent::WaveformStrip::paint (juce::Graphics& g)
{
    const float scale = juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int imageW = juce::jmax (1, (int) std::ceil ((float) getWidth() * scale));
    const int imageH = juce::jmax (1, (int) std::ceil ((float) getHeight() * scale));

    if (waveImageDirty || ! waveImage.isValid()
        || waveImage.getWidth() != imageW || waveImage.getHeight() != imageH
        || std::abs (waveImageScale - scale) > 0.01f)
    {
        waveImage = juce::Image (juce::Image::ARGB, imageW, imageH, true, juce::SoftwareImageType());
        waveImageScale = scale;
        {
            juce::Graphics imageGraphics (waveImage);
            imageGraphics.addTransform (juce::AffineTransform::scale (scale));
            paintWave (imageGraphics);
        }

        waveImageDirty = false;

        if (! g.getClipBounds().contains (getLocalBounds()))
            repaint();
    }

    // One image pixel is one screen pixel, so moving the line does not
    // redraw the wave and leave a soft edge behind.
    g.setImageResamplingQuality (juce::Graphics::lowResamplingQuality);
    g.drawImageTransformed (waveImage, juce::AffineTransform::scale (1.0f / waveImageScale), false);
    paintSlices (g);
    paintPlayhead (g, waveArea());
}

void MainComponent::WaveformStrip::setSlices (std::vector<int> next)
{
    if (next == slices)
        return;

    slices = std::move (next);
    sliceDragged = -1;
    repaint();
}

int MainComponent::WaveformStrip::sliceAt (float x) const
{
    if (! editor || slices.size() < 2)
        return -1;

    int best = -1;
    float nearest = 6.0f;

    for (size_t index = 1; index < slices.size(); ++index)
    {
        const float distance = std::abs (sampleToX (slices[index]) - x);

        if (distance <= nearest)
        {
            nearest = distance;
            best = (int) index;
        }
    }

    return best;
}

void MainComponent::WaveformStrip::paintSlices (juce::Graphics& g) const
{
    if (! editor || slices.empty())
        return;

    const auto area = waveArea();
    const auto colour = Accents::get (Accents::playhead);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));

    for (size_t index = 0; index < slices.size(); ++index)
    {
        const float x = sampleToX (slices[index]);

        if (x < area.getX() - 1.0f || x > area.getRight() + 1.0f)
            continue;

        const bool picked = (int) index == sliceDragged;
        g.setColour (colour.withAlpha (picked ? 1.0f : 0.8f));
        g.fillRect (juce::Rectangle<float> (x - 0.75f, area.getY(), 1.5f, area.getHeight()));

        // A numbered tab at the top to grab it by.
        const auto tab = juce::Rectangle<float> (x, area.getY(), 18.0f, 14.0f);
        g.fillRect (tab);
        g.setColour (juce::Colours::black);
        g.drawText (juce::String ((int) index + 1), tab, juce::Justification::centred, false);
    }
}

void MainComponent::WaveformStrip::mouseDoubleClick (const juce::MouseEvent& event)
{
    // Slicing: a double-click adds a cut there.
    if (! editor || slices.empty() || ! waveArea().contains (event.position) || event.mods.isPopupMenu())
        return;

    const int sample = xToSample (event.position.x);

    if (sample <= slices.front() || sliceAt (event.position.x) >= 0)
        return;

    auto next = slices;
    next.insert (std::upper_bound (next.begin(), next.end(), sample), sample);
    setSlices (next);

    if (onSlices)
        onSlices (slices);
}

bool MainComponent::WaveformStrip::paintDetail (juce::Graphics& g, juce::Rectangle<float> area)
{
    if (! editor || source == nullptr || numSamples <= 1 || source->getNumSamples() != numSamples
        || source->getNumChannels() <= 0 || area.getWidth() < 2.0f || area.getHeight() < 2.0f)
        return false;

    const auto& audio = *source;
    const int channels = audio.getNumChannels();
    const float scale = pixelScale();
    const float px = 1.0f / scale;
    const int cols = juce::jmax (1, (int) std::floor (area.getWidth() * scale));
    const int start = shownStart();
    const int span = juce::jmax (1, juce::jmin (shownSpan(), numSamples - start));
    const float mid = area.getCentreY();
    const float half = area.getHeight() * 0.5f * 0.94f;
    const auto monoAt = [&audio, channels] (int sample)
    {
        float sum = 0.0f;

        for (int channel = 0; channel < channels; ++channel)
            sum += audio.getSample (channel, sample);

        return sum / (float) channels;
    };

    g.setColour (juce::Colour (0xff2a2e32));
    g.fillRect (area.getX(), mid - px * 0.5f, area.getWidth(), px);

    const auto ink = juce::Colour (0xffc9ced3);

    // Only a couple of samples per pixel: the samples themselves, joined.
    if (span <= cols * 2)
    {
        juce::Path line;
        const float step = area.getWidth() / (float) span;

        for (int index = 0; index <= span && start + index < numSamples; ++index)
        {
            const float x = area.getX() + step * (float) index;
            const float y = mid - juce::jlimit (-1.0f, 1.0f, monoAt (start + index)) * half;

            if (index == 0)
                line.startNewSubPath (x, y);
            else
                line.lineTo (x, y);
        }

        g.setColour (ink);
        g.strokePath (line, juce::PathStrokeType (1.25f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (step >= 6.0f)
            for (int index = 0; index <= span && start + index < numSamples; ++index)
            {
                const float x = area.getX() + step * (float) index;
                const float y = mid - juce::jlimit (-1.0f, 1.0f, monoAt (start + index)) * half;
                g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
            }

        return true;
    }

    if (columnAudio != &audio || columnStart != start || columnSpan != span || columnCount != cols)
    {
        columnLow.assign ((size_t) cols, 0.0f);
        columnHigh.assign ((size_t) cols, 0.0f);
        for (int column = 0; column < cols; ++column)
        {
            const int first = start + (int) ((juce::int64) column * span / cols);
            const int last = juce::jmin (numSamples, juce::jmax (first + 1, start + (int) ((juce::int64) (column + 1) * span / cols)));
            // Reaching one sample into the next column keeps neighbouring columns joined
            // when only a few samples fall in each.
            const int reachEnd = juce::jmin (numSamples, last + 1);
            float low = 1.0f;
            float high = -1.0f;

            for (int sample = first; sample < reachEnd; ++sample)
            {
                const float value = monoAt (sample);
                low = juce::jmin (low, value);
                high = juce::jmax (high, value);
            }

            columnLow[(size_t) column] = juce::jlimit (-1.0f, 1.0f, low);
            columnHigh[(size_t) column] = juce::jlimit (-1.0f, 1.0f, high);
        }

        columnAudio = &audio;
        columnStart = start;
        columnSpan = span;
        columnCount = cols;
    }

    // Softening only applies when many samples share a pixel, where the raw peaks jump about
    // from column to column. It fades out as the view zooms in, so the outline settles
    // gradually into the sample line drawn above instead of switching style in one step.
    const float perColumn = (float) span / (float) cols;
    const float soften = 0.5f * juce::jlimit (0.0f, 1.0f, (std::log2 (perColumn) - 1.0f) / 5.0f);
    const auto softened = [&] (const std::vector<float>& values)
    {
        std::vector<float> result (values.size());

        for (int column = 0; column < cols; ++column)
        {
            const float here = values[(size_t) column];
            const float before = values[(size_t) juce::jmax (0, column - 1)];
            const float after = values[(size_t) juce::jmin (cols - 1, column + 1)];
            const float smooth = (before + here * 2.0f + after) * 0.25f;
            result[(size_t) column] = here + (smooth - here) * soften;
        }

        return result;
    };

    const auto high = softened (columnHigh);
    const auto low = softened (columnLow);
    const float thinnest = px * 0.5f;
    const auto xAt = [&] (int column) { return area.getX() + ((float) column + 0.5f) * px; };
    const auto topAt = [&] (int column)
    {
        const float top = mid - high[(size_t) column] * half;
        const float bottom = mid - low[(size_t) column] * half;
        return juce::jmin (top, (top + bottom) * 0.5f - thinnest);
    };
    const auto bottomAt = [&] (int column)
    {
        const float top = mid - high[(size_t) column] * half;
        const float bottom = mid - low[(size_t) column] * half;
        return juce::jmax (bottom, (top + bottom) * 0.5f + thinnest);
    };
    const auto band = [&] (auto&& upper, auto&& lower)
    {
        juce::Path path;
        path.startNewSubPath (area.getX(), upper (0));

        for (int column = 0; column < cols; ++column)
            path.lineTo (xAt (column), upper (column));

        path.lineTo (area.getX() + (float) cols * px, upper (cols - 1));
        path.lineTo (area.getX() + (float) cols * px, lower (cols - 1));

        for (int column = cols - 1; column >= 0; --column)
            path.lineTo (xAt (column), lower (column));

        path.lineTo (area.getX(), lower (0));
        path.closeSubPath();
        return path;
    };
    const auto edge = [&] (auto&& at)
    {
        juce::Path path;
        path.startNewSubPath (area.getX(), at (0));

        for (int column = 0; column < cols; ++column)
            path.lineTo (xAt (column), at (column));

        path.lineTo (area.getX() + (float) cols * px, at (cols - 1));
        return path;
    };

    // A thin stroke in the same colour keeps narrow peaks and quiet stretches from fading out.
    const juce::PathStrokeType outline (px, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (ink);
    g.fillPath (band (topAt, bottomAt));
    g.strokePath (edge (topAt), outline);
    g.strokePath (edge (bottomAt), outline);
    return true;
}

void MainComponent::WaveformStrip::paintWave (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff000000));
    g.setColour (juce::Colour (0xff22282a));
    g.drawRect (getLocalBounds());

    if (editor)
    {
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (13.0f));
        auto title = getLocalBounds().reduced (8, 4).removeFromTop (22);
        title.setRight (juce::jmin (title.getRight(), monoButton.getX() - 8));
        g.drawText (caption, title, juce::Justification::centredLeft, true);
    }

    const bool detailed = paintDetail (g, waveArea());

    if (! detailed && peaks.empty())
    {
        const auto area = waveArea();
        g.setColour (juce::Colour (0xff2a2e32));
        g.fillRect (area.getX(), std::floor (area.getCentreY()), area.getWidth(), 1.0f);
        return;
    }

    const auto area = waveArea();
    const float mid = area.getCentreY();
    const int left = (int) std::floor (area.getX());
    const int right = (int) std::ceil (area.getRight());
    const int width = juce::jmax (1, right - left);
    const int count = (int) peaks.size();
    g.setColour (juce::Colour (0xffe7e9ea));
    const auto columnTop = [&] (int index)
    {
        const float bar = juce::jmax (1.0f, peaks[(size_t) index] * area.getHeight() * 0.92f);
        return mid - bar * 0.5f;
    };

    // Zoomed out is one filled shape. Separate bars leave a dark seam on a
    // narrow column, and that seam reads as a black line through the wave.
    if (! detailed && ! isZoomed())
    {
        juce::Path shape;

        for (int index = 0; index < count; ++index)
        {
            const float x0 = (float) left + (float) index * (float) width / (float) count;
            const float x1 = (float) left + (float) (index + 1) * (float) width / (float) count;
            const float top = columnTop (index);

            if (index == 0)
                shape.startNewSubPath (x0, top);

            shape.lineTo (x0, top);
            shape.lineTo (x1, top);
        }

        for (int index = count - 1; index >= 0; --index)
        {
            const float x0 = (float) left + (float) index * (float) width / (float) count;
            const float x1 = (float) left + (float) (index + 1) * (float) width / (float) count;
            const float bottom = mid + (mid - columnTop (index));
            shape.lineTo (x1, bottom);
            shape.lineTo (x0, bottom);
        }

        shape.closeSubPath();
        g.fillPath (shape);
    }
    else if (! detailed)
    {
        for (int index = 0; index < count; ++index)
        {
            const int x0 = left + index * width / count;
            const int x1 = left + (index + 1) * width / count;
            const float top = columnTop (index);
            const int y = (int) std::floor (top);
            const int h = juce::jmax (1, (int) std::ceil ((mid - top) * 2.0f));
            const int slotW = juce::jmax (1, x1 - x0);
            const int gap = slotW > 2 ? 1 : 0;
            g.fillRect (x0, y, slotW - gap, h);
        }
    }

    if (! editor || numSamples <= 0)
        return;

    g.setColour (juce::Colour (0xaa000000));
    const float startShade = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropStart));
    const float endShade = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropEnd));
    g.fillRect (area.withRight (startShade));
    g.fillRect (area.withLeft (endShade).withRight (area.getRight()));

    // Hairline crop edges with a small top bracket, in the same family as a clip edge.
    const auto edge = juce::Colour (0x73e7e9ea);
    auto markEdge = [&] (float sampleX, bool start)
    {
        if (sampleX < area.getX() - 0.5f || sampleX > area.getRight() + 0.5f)
            return;

        const float x = std::floor (sampleX);
        const float top = area.getY();
        g.setColour (edge);
        g.fillRect (x, top, 1.0f, area.getHeight());

        juce::Path cap;
        if (start)
            cap.addTriangle (x, top, x + 6.0f, top, x, top + 6.0f);
        else
            cap.addTriangle (x + 1.0f, top, x - 5.0f, top, x + 1.0f, top + 6.0f);
        g.fillPath (cap);
    };

    if (! fadeView)
    {
        // With Trim off the edges cannot be dragged, so their bars are not drawn either.
        if (trimOn)
        {
            markEdge (edgeX (cropStart, true), true);
            markEdge (edgeX (cropEnd, false), false);
        }
    }
    else
    {
        const int room = juce::jmax (0, cropEnd - cropStart);
        const int inSamples = juce::jmin (fadeIn, room / 2);
        const int outSamples = juce::jmin (fadeOut, room / 2);
        const float inX = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropStart + inSamples));
        const float outX = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropEnd - outSamples));
        const float startX = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropStart));
        const float endX = juce::jlimit (area.getX(), area.getRight(), sampleToX (cropEnd));
        const auto shade = juce::Colour (0x59e7e9ea);
        const auto curve = juce::Colour (0xffe7e9ea);
        const float top = area.getY();
        const float bottom = area.getBottom();

        auto paintRamp = [&] (float quietX, float fullX)
        {
            if (std::abs (fullX - quietX) < 1.0f)
                return;

            juce::Path ramp;
            ramp.startNewSubPath (quietX, bottom);
            ramp.lineTo (quietX, top);
            ramp.lineTo (fullX, top);
            ramp.closeSubPath();
            g.setColour (shade);
            g.fillPath (ramp);
            g.setColour (curve);
            g.drawLine (quietX, bottom, fullX, top, 1.5f);
        };

        paintRamp (startX, inX);
        paintRamp (endX, outX);

        g.setColour (curve);
        g.fillRect (inX, top, 1.0f, area.getHeight());
        g.fillRect (outX, top, 1.0f, area.getHeight());
    }
}

void MainComponent::WaveformStrip::resized()
{
    touchWave();
    const float fontSize = juce::jmin (15.0f, 22.0f * 0.75f);
    const int textLeft = juce::roundToInt (fontSize * 1.1f) + 10;
    const auto font = juce::Font (juce::FontOptions (fontSize));
    const int fadeW = textLeft + juce::GlyphArrangement::getStringWidthInt (font, fadeButton.getButtonText()) + 2;
    // Trim stands where Loop stood; Loop is on the transport, next to Record.
    const int trimW = textLeft + juce::GlyphArrangement::getStringWidthInt (font, trimButton.getButtonText()) + 2;
    trimButton.setBounds (getWidth() - 8 - trimW, 4, trimW, 22);
    fadeButton.setBounds (trimButton.getX() - 2 - fadeW, 4, fadeW, 22);
    const int monoW = textLeft + juce::GlyphArrangement::getStringWidthInt (font, monoButton.getButtonText()) + 2;
    monoButton.setBounds (fadeButton.getX() - 2 - monoW, 4, monoW, 22);
}

juce::MouseCursor MainComponent::WaveformStrip::getMouseCursor()
{
    if (! editor)
        return juce::Component::getMouseCursor();

    if (drag == 4)
        return closedHandCursor();

    if (onZoomHeld && onZoomHeld() && waveArea().contains (getMouseXYRelative().toFloat()))
        return juce::MouseCursor::CrosshairCursor;

    const bool plain = ! juce::ModifierKeys::getCurrentModifiers().isCommandDown()
                    && ! juce::ModifierKeys::getCurrentModifiers().isShiftDown()
                    && ! juce::ModifierKeys::getCurrentModifiers().isAltDown();

    if (plain && (drag == 7 || (drag == 0 && sliceAt ((float) getMouseXYRelative().getX()) >= 0)))
        return juce::MouseCursor::LeftRightResizeCursor;

    const int hover = drag == 0 ? handleAt ((float) getMouseXYRelative().getX()) : drag;

    if (plain && (hover == 1 || hover == 2 || hover == 5 || hover == 6))
        return juce::MouseCursor::LeftRightResizeCursor;

    if (drag == 3 || waveArea().contains (getMouseXYRelative().toFloat()))
        return juce::MouseCursor::PointingHandCursor;

    return juce::Component::getMouseCursor();
}

void MainComponent::WaveformStrip::mouseDown (const juce::MouseEvent& event)
{
    // A slice marker: drag it along, or right-click it away.
    if (event.eventComponent == this && ! event.mods.isCommandDown() && ! event.mods.isShiftDown() && ! event.mods.isAltDown())
    {
        if (const int marker = sliceAt (event.position.x); marker >= 0 && waveArea().contains (event.position))
        {
            if (event.mods.isPopupMenu())
            {
                auto next = slices;
                next.erase (next.begin() + marker);
                setSlices (next);

                if (onSlices)
                    onSlices (slices);

                return;
            }

            if (event.mods.isLeftButtonDown())
            {
                drag = 7;
                sliceDragged = marker;
                repaint();
                return;
            }
        }
    }

    // A plain right-click opens the hide menu, unless it is a zoom or move gesture.
    if (event.mods.isPopupMenu() && event.eventComponent == this && onMenu
        && ! event.mods.isCommandDown() && ! event.mods.isShiftDown() && ! event.mods.isAltDown()
        && (! onGesture || onGesture (event) == 0))
    {
        onMenu();
        return;
    }

    if (! editor || numSamples <= 0 || event.eventComponent != this)
        return;

    if (! waveArea().contains (event.position))
        return;

    const int gesture = onGesture ? onGesture (event) : 0;

    if (gesture == 1 || gesture == 2)
    {
        drag = 0;

        if (onZoom)
            onZoom (xToSample (event.position.x), gesture == 1);

        return;
    }

    if (gesture == 3)
    {
        if (! isZoomed())
            return;

        drag = 4;
        panX = event.position.x;
        return;
    }

    // Zoom and move use a modifier or another button. A modified click must
    // not also move the play head or the trim edges.
    if (! event.mods.isLeftButtonDown()
        || event.mods.isCommandDown()
        || event.mods.isShiftDown()
        || event.mods.isAltDown())
        return;

    drag = handleAt (event.position.x);
    cropDragged = false;

    if (drag != 0)
    {
        const int viewBegin = shownStart();
        const int viewEnd = viewBegin + shownSpan();
        const bool parked = (drag == 1 && cropStart < viewBegin)
                         || (drag == 2 && cropEnd > viewEnd);

        // The parked grip is drawn on the wave edge, but the sample is still
        // outside the view. Placing it from this click would jump the crop.
        if (! parked)
            mouseDrag (event);

        return;
    }

    drag = 3;

    if (onSeek)
        onSeek (xToSample (event.position.x));
}

void MainComponent::WaveformStrip::mouseDrag (const juce::MouseEvent& event)
{
    if (drag == 0 || numSamples <= 0)
        return;

    if (drag == 7 && juce::isPositiveAndBelow (sliceDragged, (int) slices.size()))
    {
        // Between its neighbours, never onto them.
        const int low = slices[(size_t) sliceDragged - 1] + 64;
        const int high = (size_t) sliceDragged + 1 < slices.size() ? slices[(size_t) sliceDragged + 1] - 64 : numSamples - 64;
        slices[(size_t) sliceDragged] = juce::jlimit (low, juce::jmax (low, high), xToSample (event.position.x));
        repaint();
        return;
    }

    if (drag == 4)
    {
        const float dx = event.position.x - panX;
        panX = event.position.x;
        const double samplesPerPixel = (double) shownSpan() / (double) juce::jmax (1.0f, waveArea().getWidth());
        const int delta = (int) std::llround ((double) -dx * samplesPerPixel);

        if (delta != 0 && onPan)
            onPan (delta);

        return;
    }

    const int sample = drag == 1 || drag == 2 ? xToSampleRaw (event.position.x)
                                              : xToSample (event.position.x);

    if (drag == 3)
    {
        if (onSeek)
            onSeek (sample);

        return;
    }

    if (drag == 5 || drag == 6)
    {
        const int room = juce::jmax (0, cropEnd - cropStart);
        const int half = room / 2;

        if (drag == 5)
            fadeIn = juce::jlimit (0, half, sample - cropStart);
        else
            fadeOut = juce::jlimit (0, half, cropEnd - sample);

        cropDragged = true;
        touchWave();
        repaint();

        if (onFades)
            onFades (fadeIn, fadeOut);

        return;
    }

    if (drag == 1)
        cropStart = juce::jlimit (0, cropEnd - 1, sample);
    else if (drag == 2)
        cropEnd = juce::jlimit (cropStart + 1, numSamples, sample);

    cropDragged = true;
    touchWave();
    repaint();

    if (onCrop)
        onCrop (cropStart, cropEnd);
}

void MainComponent::WaveformStrip::mouseUp (const juce::MouseEvent&)
{
    if (drag == 0)
        return;

    const bool cropped = (drag == 1 || drag == 2) && cropDragged;
    const bool faded = (drag == 5 || drag == 6) && cropDragged;

    if (drag == 7)
    {
        drag = 0;
        sliceDragged = -1;
        repaint();

        if (onSlices)
            onSlices (slices);

        return;
    }

    drag = 0;
    cropDragged = false;

    if (cropped && onCropFinished)
        onCropFinished();

    if (faded && onFadeFinished)
        onFadeFinished();
}

void MainComponent::WaveformStrip::mouseWheelMove (const juce::MouseEvent& event,
                                                   const juce::MouseWheelDetails& wheel)
{
    if (! editor || numSamples <= 0 || wheel.isInertial)
        return;

    if (! waveArea().contains (event.position))
        return;

    const float up = wheel.isReversed ? -wheel.deltaY : wheel.deltaY;

    if (std::abs (up) < 0.01f)
        return;

    const int direction = onWheel ? onWheel (event.mods, up) : 0;

    if (direction == 0)
    {
        wheelCarry = 0.0f;
        return;
    }

    // A Windows mouse notch arrives as 120/256 of a unit. One notch is one zoom step;
    // touchpads send smaller amounts that add up to a step.
    constexpr float notch = 120.0f / 256.0f;
    wheelCarry += up;
    int steps = (int) std::trunc (wheelCarry / (notch * 0.9f));
    steps = juce::jlimit (-3, 3, steps);

    if (steps == 0)
        return;

    wheelCarry -= (float) steps * notch;

    if (std::abs (wheelCarry) < notch * 0.5f)
        wheelCarry = 0.0f;
    const int sample = xToSample (event.position.x);
    const bool inward = steps > 0;
    const int count = std::abs (steps);

    for (int i = 0; i < count; ++i)
        if (onZoom)
            onZoom (sample, inward);
}
