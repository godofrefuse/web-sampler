#include "MainShared.h"

// MainComponent: The status line, hints, and tips.

void MainComponent::setStatus (const juce::String& text)
{
    if (text != "Saving work")
        showingAutosaveStatus = false;

    if (text != statusMessage && AppLog::looksLikeError (text))
        AppLog::error (text);

    statusMessage = text;

    if (statusHint)
        return;

    status.setText (text, juce::dontSendNotification);
    refreshStatusLayout();
    noteInfoRow();
}

bool MainComponent::statusUsesMark() const
{
    if (statusHint)
        return status.getText().isNotEmpty();

    return statusMessage.isNotEmpty();
}

void MainComponent::showHint (const juce::String& text)
{
    if (! tooltipsOn)
        return;

    statusHint = true;
    status.setText (text, juce::dontSendNotification);
    refreshStatusLayout();
    noteInfoRow();
}

void MainComponent::clearHint()
{
    if (! statusHint)
        return;

    statusHint = false;
    status.setText (statusMessage, juce::dontSendNotification);
    refreshStatusLayout();
    noteInfoRow();
}

void MainComponent::refreshStatusLayout()
{
    if (statusLine.getWidth() <= 0)
        return;

    placeStatusLine();
}

void MainComponent::placeStatusLine()
{
    auto row = statusLine;

    if (row.getWidth() < 8 || row.getHeight() < 8)
    {
        status.setBounds ({});
        statusMark.setVisible (false);
        statusMark.setBounds ({});
        return;
    }

    constexpr int markPad = 8;
    constexpr int mark = 16;
    constexpr int gap = 6;
    constexpr int topPad = 4;
    const int lineH = juce::jmax (12, (int) std::ceil (status.getFont().getHeight()));

    if (statusUsesMark() && row.getWidth() > markPad + mark + gap)
    {
        row.removeFromLeft (markPad);
        const int markY = row.getY() + topPad + juce::jmax (0, (lineH - mark) / 2);
        statusMark.setVisible (true);
        statusMark.setBounds (row.getX(), markY, mark, mark);
        row.removeFromLeft (mark + gap);
    }
    else
    {
        statusMark.setVisible (false);
        statusMark.setBounds ({});
        row.removeFromLeft (juce::jmin (markPad, row.getWidth()));
    }

    if (row.getWidth() > 8)
        row.removeFromRight (8);

    row.removeFromTop (juce::jmin (topPad, row.getHeight()));
    row.removeFromBottom (juce::jmin (2, row.getHeight()));
    status.setBounds (row);
}

void MainComponent::hintOnHover (juce::Component& component, juce::String text)
{
    struct Hover : juce::MouseListener
    {
        juce::Component::SafePointer<MainComponent> owner;
        juce::Component* watched = nullptr;
        juce::String text;

        ~Hover() override
        {
            if (watched != nullptr)
                watched->removeMouseListener (this);
        }

        void mouseEnter (const juce::MouseEvent&) override
        {
            if (owner != nullptr)
                owner->showHint (text);
        }

        void mouseExit (const juce::MouseEvent&) override
        {
            if (owner == nullptr || watched == nullptr)
                return;

            if (watched->isMouseOver (true))
                return;

            owner->clearHint();
        }
    };

    auto hover = std::make_unique<Hover>();
    hover->owner = this;
    hover->watched = &component;
    hover->text = std::move (text);
    component.addMouseListener (hover.get(), true);
    hintListeners.push_back (std::move (hover));
    hintTargets.push_back (&component);
}

void MainComponent::TipBar::timerCallback()
{
    if (! owner.tooltipsOn)
    {
        if (posted.isNotEmpty() || owner.statusHint)
        {
            posted.clear();

            if (owner.statusHint)
                owner.clearHint();
        }

        return;
    }

    auto& desktop = juce::Desktop::getInstance();
    const auto mouse = desktop.getMainMouseSource();
    auto* comp = mouse.isTouch() ? nullptr : mouse.getComponentUnderMouse();

    if (comp != nullptr)
    {
        if (comp->getTopLevelComponent() != owner.getTopLevelComponent()
            || comp->isCurrentlyBlockedByAnotherModalComponent())
            comp = nullptr;
    }

    bool underHint = false;

    if (comp != nullptr)
    {
        for (auto target : owner.hintTargets)
        {
            if (target == nullptr)
                continue;

            if (target == comp || target->isParentOf (comp))
            {
                underHint = true;
                break;
            }
        }
    }

    juce::String tip;

    if (comp != nullptr && ! underHint)
    {
        for (auto* item = comp; item != nullptr && item != &owner; item = item->getParentComponent())
        {
            if (auto* client = dynamic_cast<juce::TooltipClient*> (item))
            {
                tip = client->getTooltip();
                break;
            }
        }
    }

    if (tip.isNotEmpty())
    {
        if (tip != posted)
        {
            owner.showHint (tip);
            posted = tip;
        }

        return;
    }

    if (posted.isNotEmpty())
    {
        if (owner.statusHint && owner.status.getText() == posted)
            owner.clearHint();

        posted.clear();
    }
}
