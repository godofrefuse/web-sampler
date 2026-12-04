#include "MainShared.h"

// MainComponent: Refreshing the list, columns, and the page crop.

namespace
{
int cropForHost (const juce::String& host)
{
    if (host.isEmpty())
        return 0;

    const auto session = loadSession();
    const auto* root = session.getDynamicObject();

    if (root == nullptr)
        return 0;

    const auto* list = root->getProperty ("crops").getArray();

    if (list == nullptr)
        return 0;

    for (const auto& item : *list)
    {
        const auto* object = item.getDynamicObject();

        if (object == nullptr)
            continue;

        if (object->getProperty ("host").toString().equalsIgnoreCase (host))
            return juce::jlimit (0, 720, (int) object->getProperty ("px"));
    }

    return 0;
}

void storeCropForHost (const juce::String& host, int pixels)
{
    if (host.isEmpty())
        return;

    auto session = loadSession();
    auto* root = session.getDynamicObject();

    if (root == nullptr)
        return;

    juce::Array<juce::var> next;

    if (const auto* list = root->getProperty ("crops").getArray())
    {
        for (const auto& item : *list)
        {
            const auto* object = item.getDynamicObject();

            if (object == nullptr)
                continue;

            if (object->getProperty ("host").toString().equalsIgnoreCase (host))
                continue;

            next.add (item);
        }
    }

    if (pixels > 0)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("host", host);
        item->setProperty ("px", pixels);
        next.add (juce::var (item));
    }

    root->setProperty ("crops", next);
    storeSession (session);
}

juce::String pageCropScript (int pixels)
{
    const auto n = juce::jlimit (0, 720, pixels);
    return juce::String (pageCropInstall) + juce::String (R"JS(
(function () {
  if (window.top !== window) return;
  var n = )JS") + juce::String (n) + juce::String (R"JS(;
  var host = "";
  try { host = String(location.hostname || "").toLowerCase(); } catch (e) { host = ""; }
  try {
    var map = {};
    var raw = localStorage.getItem("m0th5TopCrop");
    if (raw) map = JSON.parse(raw) || {};
    if (host) {
      if (n > 0) map[host] = n;
      else delete map[host];
      localStorage.setItem("m0th5TopCrop", JSON.stringify(map));
    }
  } catch (e) {}
  if (window.__m0th5ApplyCrop) window.__m0th5ApplyCrop(n);
})();
)JS");
}

} // namespace

void MainComponent::noteFetchProgress (double fraction)
{
    if (fetchInFlight <= 0)
        return;

    fetchFraction = fraction >= 0.0 && fraction <= 1.0 ? fraction : -1.0;
    updateWorkBar();
}

void MainComponent::updateWorkBar()
{
    auto grabbing = false;
    auto saving = saveInFlight > 0;
    auto knownGrab = false;
    auto grabbedSeconds = 0.0;
    juce::StringArray waitingOn;

    for (const auto& clip : clips)
    {
        if (clip.status == "saving")
            saving = true;

        if (clip.status == "downloading")
        {
            grabbing = true;
            waitingOn.add ("Downloading " + clip.name);
            continue;
        }

        // A microphone or Desktop Audio take already draws on the wave.
        if (clip.status != "capturing" || clip.id.startsWith ("in-"))
            continue;

        grabbing = true;
        waitingOn.add ("Recording " + clip.name + " from the page. Pause it there to finish");

        if (clip.seconds > 0.0 || clip.sampleRate > 0.0)
        {
            grabbedSeconds = juce::jmax (grabbedSeconds, clip.seconds);
            knownGrab = true;
        }
    }

    const auto fetching = fetchInFlight > 0;
    const auto analyzing = analysisWaiting > 0;
    const auto pageLoading = ! pageLoads.empty();
    const auto active = grabbing || saving || analyzing || fetching || pageLoading;

    for (const auto& [loadId, loadName] : pageLoads)
        waitingOn.insert (0, "Loading " + (loadName.isNotEmpty() ? loadName : juce::String ("a sound")) + " from the page");

    workStop.setVisible (grabbing || fetching || pageLoading);

    if (fetching)
        waitingOn.add ("Fetching audio from a link");

    if (! saving)
        exportingAll = false;

    if (saving)
    {
        // Export All names itself and counts what is done; other saves are exports of one or a few clips.
        if (exportingAll && saveBatchTotal > 1)
            waitingOn.add ("Exporting all clips (" + juce::String (juce::jmin (saveBatchTotal, saveBatchDone + 1))
                           + " of " + juce::String (saveBatchTotal) + ")");
        else if (exportingAll)
            waitingOn.add ("Exporting all clips");
        else
            waitingOn.add (saveInFlight > 1 ? "Exporting " + juce::String (saveInFlight) + " clips" : juce::String ("Exporting a clip"));
    }

    if (analyzing)
        waitingOn.add (analysisWaiting > 1 ? "Analyzing " + juce::String (analysisWaiting) + " clips" : juce::String ("Analyzing a clip"));

    workText = waitingOn.joinIntoString (". ");

    // The first thing it waits on, without the advice after it, and how many more.
    auto shortText = waitingOn.isEmpty() ? juce::String ("Working") : waitingOn[0].upToFirstOccurrenceOf (".", false, false);

    if (waitingOn.size() > 1)
        shortText += "  +" + juce::String (waitingOn.size() - 1) + " more";

    workLabel.setText (shortText, juce::dontSendNotification);

    if (active && workBar.isMouseOver())
        showHint (workText + ".");

    if (active)
    {
        if (analysisNote.isNotEmpty())
        {
            analysisNote.clear();
            ++analysisNoteTicket;
        }

        analysisNoteLabel.setVisible (false);
        analysisNoteLabel.setTooltip ({});

        ++workGeneration;
        workHidePending = false;

        auto fraction = -1.0;
        const auto colour = juce::Colour (0xffe7e9ea);

        // A Direct audio or video download fills from the tool's percent.
        // An unknown size, or the extract and remux after 100%, sweeps.
        if (fetching && fetchFraction >= 0.0 && fetchFraction <= 1.0)
            fraction = fetchFraction;
        else if (grabbing && clipLengthLimit > 0.0 && knownGrab)
            fraction = juce::jlimit (0.0, 1.0, grabbedSeconds / clipLengthLimit);
        else if (! fetching && saveBatchTotal > 1 && saveBatchDone > 0)
            fraction = juce::jlimit (0.0, 1.0, (double) saveBatchDone / (double) saveBatchTotal);
        else if (! fetching && analyzing)
        {
            const int done = juce::jmax (0, analysisBatchCount - analysisWaiting);

            // One clip has no count to fill, so the bar sweeps. A batch sweeps
            // until the first clip finishes, then fills by clips completed.
            if (analysisBatchCount > 1 && done > 0)
                fraction = juce::jlimit (0.0, 1.0, (double) done / (double) analysisBatchCount);
        }

        const bool layout = ! workShown;
        workShown = true;

        if (layout)
            workShownAt = juce::Time::getMillisecondCounter();

        workBar.setVisible (true);
        workLabel.setVisible (true);
        workBar.setWork (fraction, colour);

        if (layout)
            resized();

        return;
    }

    analysisNoteLabel.setVisible (false);
    analysisNoteLabel.setTooltip ({});

    if (! workShown)
    {
        revealAnalysisNote();
        return;
    }

    const auto elapsed = (int) (juce::Time::getMillisecondCounter() - workShownAt);

    if (elapsed < 450)
    {
        if (! workHidePending)
        {
            workHidePending = true;
            const int generation = workGeneration;
            juce::Timer::callAfterDelay (450 - elapsed, [safe = juce::Component::SafePointer<MainComponent> (this), generation]
            {
                if (safe == nullptr)
                    return;

                safe->workHidePending = false;

                if (safe->workGeneration == generation)
                    safe->updateWorkBar();
            });
        }

        return;
    }

    workShown = false;
    workHidePending = false;
    ++workGeneration;
    workBar.setVisible (false);
    workLabel.setVisible (false);
    workStop.setVisible (false);
    resized();
    revealAnalysisNote();
}

void MainComponent::revealAnalysisNote()
{
    if (analysisNote.isEmpty())
        return;

    const auto note = analysisNote;
    const int ticket = analysisNoteTicket;
    analysisNote.clear();
    setStatus (note);
    juce::Timer::callAfterDelay (8000, [safe = juce::Component::SafePointer<MainComponent> (this), ticket, note]
    {
        if (safe == nullptr || safe->analysisNoteTicket != ticket || safe->statusMessage != note)
            return;

        safe->setStatus ({});
    });
}

void MainComponent::refresh()
{
    table.updateContent();
    table.repaint();
    updateWaveform();
    updateWorkBar();
    refreshClipVolume();
}

int MainComponent::indexOf (const juce::String& id) const
{
    for (int i = 0; i < (int) clips.size(); ++i)
        if (clips[(size_t) i].id == id)
            return i;

    return -1;
}

ExportFormat MainComponent::currentFormat() const
{
    switch (formatBox.getSelectedId())
    {
        case 2: return ExportFormat::aiff;
        case 3: return ExportFormat::flac;
        case 4: return ExportFormat::ogg;
        case 5: return ExportFormat::mp3;
        case 6: return ExportFormat::opus;
        default: return ExportFormat::wav;
    }
}

void MainComponent::updateExportControls()
{
    const auto format = currentFormat();
    const bool storesBits = format == ExportFormat::wav
                         || format == ExportFormat::aiff
                         || format == ExportFormat::flac;
    depthBox.setEnabled (storesBits);

   #if JUCE_WINDOWS
    if (format == ExportFormat::ogg || format == ExportFormat::mp3 || format == ExportFormat::opus)
        setStatus ("Ogg, MP3, and Opus do not store a bit depth.");
   #else
    if (format == ExportFormat::ogg || format == ExportFormat::opus)
        setStatus ("Ogg and Opus do not store a bit depth.");
   #endif
    else if (format == ExportFormat::aiff || format == ExportFormat::flac)
        setStatus ("16-bit or 24-bit. 32-bit float is written as 24-bit.");
}

void MainComponent::injectCapture()
{
    if (browser == nullptr)
        return;

    mediaOwnGain = 1.0f;
    mediaOwnLive = false;

    if (matchPageVolume)
        applyClipGain();

    browser->evaluateJavascript (getCaptureScript());
    pushTakeMode();
    pushMaxLength();
    pushPageVolume();
    requestPlayerVolume();
}

bool MainComponent::viewIsUsual()
{
    if (clipListWidth != defaultClipListWidth || waveformHeight != 152 || browserHidden || focusWidth != 0 || pageCrop != 0)
        return false;

    if (table.getHorizontalScrollBar().getCurrentRangeStart() >= 1.0)
        return false;

    auto& header = table.getHeader();
    const int order[] = { 7, 1, 11, 2, 3, 6, 5, 4, 8, 9, 10 };
    const int widths[] = { 44, 190, 132, 72, 68, 58, 54, 68, 52, 86, 200 };

    for (int index = 0; index < (int) std::size (order); ++index)
    {
        if (header.getIndexOfColumnId (order[index], false) != index || ! header.isColumnVisible (order[index]))
            return false;

        if (order[index] != 10 && header.getColumnWidth (order[index]) != widths[index])
            return false;
    }

    return true;
}

// Keeps # and Name first and shown, whatever a drag or a saved layout did.
bool MainComponent::pinClipColumns()
{
    auto& header = table.getHeader();
    bool changed = false;
    const int pinned[] = { 7, 1 };

    for (int index = 0; index < 2; ++index)
    {
        if (! header.isColumnVisible (pinned[index]))
        {
            header.setColumnVisible (pinned[index], true);
            changed = true;
        }

        if (header.getIndexOfColumnId (pinned[index], true) != index)
        {
            header.moveColumn (pinned[index], index);
            changed = true;
        }
    }

    return changed;
}

void MainComponent::clipColumnsChanged (bool moved)
{
    if (moved && pinClipColumns())
        return;

    const auto layout = table.getHeader().toString();

    if (layout != storedColumns)
    {
        storedColumns = layout;
        storeStringProperty ("clipColumns", layout);
    }

    // A hidden or moved column changes which one is last, and the last one fills the row.
    if (moved)
        resized();
}

// Every column shown, in the usual order and at the width it opens with.
void MainComponent::resetClipColumns()
{
    auto& header = table.getHeader();
    const int order[] = { 7, 1, 11, 2, 3, 6, 5, 4, 8, 9, 10 };
    const int widths[] = { 44, 190, 132, 72, 68, 58, 54, 68, 52, 86, 200 };

    for (int index = 0; index < (int) std::size (order); ++index)
    {
        if (header.getIndexOfColumnId (order[index], false) < 0)
            continue;

        header.setColumnVisible (order[index], true);
        header.moveColumn (order[index], index);
        header.setColumnWidth (order[index], widths[index]);
    }

    resized();
}

void MainComponent::resetView()
{
    // The clip column fits both tool rows, the wave is its usual height, and the list columns
    // are the widths they open with. The page is shown from the top. Every device goes back to
    // its usual size in the middle column, unfolded, and Modular mode is turned off.
    clipListWidth = defaultClipListWidth;
    waveformHeight = 152;

    for (int section = 0; section < sectionCount; ++section)
    {
        sectionHeight[section] = 0;
        storeIntProperty (sectionKey (section), 0);
        sectionZone[section] = zoneMiddle;
        storeIntProperty (("moduleZone" + juce::String (section)).toRawUTF8(), zoneMiddle);
        sectionFolded[section] = false;
        storeFlag (("moduleFold" + juce::String (section)).toRawUTF8(), false);
    }

    for (int which = 0; which < 4; ++which)
    {
        zoneSize[which] = which < 2 ? 420 : 300;
        storeIntProperty (("zoneSize" + juce::String (which)).toRawUTF8(), zoneSize[which]);
    }

    for (int which = 0; which < 2; ++which)
    {
        zoneWidth[which] = 0;
        storeIntProperty (("zoneWidth" + juce::String (which)).toRawUTF8(), 0);
    }

    modularMode = false;
    modularScrollY = 0;
    storeFlag ("modularMode", false);
    syncModeTicks();
    splitterHeld = false;
    applyBrowserGrowth = true;
    browserHidden = false;
    waveHidden = false;
    devicesHidden = false;
    clipsHidden = false;
    ioHidden = false;
    exportHidden = false;
    transportHidden = false;
    ticksHidden = false;
    playheadHidden = false;
    waveform.setPlayheadHidden (false);
    focusWidth = 0;
    storeFlag ("browserHidden", false);
    storeFlag ("waveHidden", false);
    storeFlag ("devicesHidden", false);
    storeFlag ("clipsHidden", false);
    storeFlag ("ioHidden", false);
    storeFlag ("exportHidden", false);
    storeFlag ("transportHidden", false);
    storeFlag ("ticksHidden", false);
    storeFlag ("playheadHidden", false);
    storeFlag ("listCentered", false);
    storeIntProperty ("focusWidth", 0);

    resetClipColumns();

    pageCrop = 0;
    ++pageCropGeneration;
    pageCropper.repaint();
    applyPageCrop();

    const auto host = pageHost();

    if (host.isNotEmpty())
        storeCropForHost (host, 0);

    resized();
    table.getHorizontalScrollBar().setCurrentRangeStart (0.0);
    setStatus ("Back to the usual layout: the browser, the clip list, and every device at its usual size.");
}

void MainComponent::refreshList()
{
    refresh();

    if (browser == nullptr)
    {
        setStatus ("Open a page, then play the sound again.");
        return;
    }

    browser->evaluateJavascript (
        "(function(){ if (typeof window.__bugRefreshList !== 'function') return 'missing'; return window.__bugRefreshList(); })()",
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::WebBrowserComponent::EvaluationResult& result)
        {
            if (safe == nullptr || ! safe->alive)
                return;

            const auto* value = result.getResult();

            if (value != nullptr && value->toString() == "missing")
                safe->setStatus ("Reload the page, then play the sound again.");
        });
}

juce::String MainComponent::pageHost() const
{
    const auto url = currentPageUrl();

    if (url.isEmpty() || isShellPage (url))
        return {};

    if (! url.startsWithIgnoreCase ("http://") && ! url.startsWithIgnoreCase ("https://"))
        return {};

    return juce::URL (url).getDomain().toLowerCase();
}

int MainComponent::maxPageCrop() const
{
    const int height = browser != nullptr ? browser->getHeight() : 480;
    return juce::jlimit (120, 720, juce::jmax (120, height - 80));
}

void MainComponent::setPageCropFromDrag (int pixels)
{
    const int capped = juce::jlimit (0, maxPageCrop(), pixels);

    if (capped == pageCrop)
        return;

    const int previous = pageCrop;
    pageCrop = capped;
    pageCropper.repaint();
    showHint (pageCrop <= 0
                  ? "Drag down to hide the top of the page. Double-click to show it again."
                  : "Hiding " + juce::String (pageCrop) + "px. Drag to adjust, or double-click to show the page.");

    if (capped == 0 || std::abs (capped - previous) >= 3)
        applyPageCrop();
}

void MainComponent::applyPageCrop()
{
    if (browser == nullptr || pageHost().isEmpty())
        return;

    browser->evaluateJavascript (pageCropScript (pageCrop));
}

void MainComponent::restorePageCrop()
{
    const auto host = pageHost();
    pageCrop = host.isEmpty() ? 0 : cropForHost (host);
    pageCropper.repaint();

    if (host.isEmpty())
        return;

    applyPageCrop();

    if (pageCrop <= 0)
        return;

    const int generation = ++pageCropGeneration;

    for (const int delay : { 500, 1400 })
    {
        juce::Timer::callAfterDelay (delay, [safe = juce::Component::SafePointer<MainComponent> (this), generation]
        {
            if (safe != nullptr && safe->pageCropGeneration == generation)
                safe->applyPageCrop();
        });
    }
}

void MainComponent::commitPageCrop()
{
    const auto host = pageHost();

    if (host.isEmpty())
    {
        setStatus ("Open a page, then drag the bar above it to hide the top.");
        return;
    }

    storeCropForHost (host, pageCrop);

    if (pageCrop <= 0)
        setStatus ("The top of this site is visible.");
    else
        setStatus ("Hiding " + juce::String (pageCrop) + "px at the top of this site. Double-click the bar to show it again.");
}
