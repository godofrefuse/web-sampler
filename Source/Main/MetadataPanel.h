#pragma once

// Included by MainShared.h, which brings in what this needs first.

class MetadataPanel : public juce::Component
{
public:
    MetadataPanel (juce::String clipIdIn, const juce::String& clipName, const std::vector<FileTag>& tags, bool editIn)
        : clipId (std::move (clipIdIn)), editing (editIn)
    {
        setOpaque (true);
        title.setText (clipName, juce::dontSendNotification);
        title.setFont (juce::FontOptions (14.5f));
        title.setColour (juce::Label::textColourId, juce::Colour (0xffe7e9ea));
        title.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        title.setJustificationType (juce::Justification::centredLeft);
        title.setMinimumHorizontalScale (1.0f);
        title.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (title);

        hint.setText (editing ? "Edits here are kept, including Type, BPM, Key, Rate, and Bit."
                              : "Reading only.",
                      juce::dontSendNotification);
        hint.setFont (juce::FontOptions (12.5f));
        hint.setColour (juce::Label::textColourId, juce::Colour (0xff9197a1));
        hint.setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        hint.setJustificationType (juce::Justification::centredLeft);
        hint.setMinimumHorizontalScale (1.0f);
        hint.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (hint);

        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&list, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setScrollBarThickness (8);
        auto& bar = viewport.getVerticalScrollBar();
        bar.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff6e7681));
        bar.setColour (juce::ScrollBar::trackColourId, juce::Colours::black);
        bar.setColour (juce::ScrollBar::backgroundColourId, juce::Colours::black);

        addButton.onClick = [this] { addRow ({}, {}, true); };
        list.addAndMakeVisible (addButton);
        addButton.setVisible (editing);

        if (editing)
        {
            if (tags.empty())
                addRow ({}, {}, false);
            else
                for (const auto& tag : tags)
                    addRow (tag.label, tag.value, false);
        }
        else
        {
            for (const auto& tag : tags)
            {
                const auto label = flattenTag (tag.label).substring (0, 48);
                const auto value = flattenTag (tag.value).substring (0, 2000);

                if (label.isEmpty() || value.isEmpty())
                    continue;

                shown.push_back ({ label, value });
                auto line = std::make_unique<ViewLine> (label, value);
                list.addAndMakeVisible (line.get());
                viewRows.push_back (std::move (line));
            }

            if (shown.empty())
                hint.setText ("No metadata on this sample.", juce::dontSendNotification);

            layoutRows (false);
        }

        setSize (520, 420);
    }

    bool isEditing() const { return editing; }

    juce::String clipId;
    std::function<void()> onClose;

    std::vector<FileTag> currentTags() const
    {
        if (! editing)
            return shown;

        std::vector<FileTag> out;

        for (const auto& row : rows)
        {
            const auto label = flattenTag (row->label.getText()).substring (0, 48);
            const auto value = flattenTag (row->value.getText()).substring (0, 2000);

            if (label.isEmpty() || value.isEmpty())
                continue;

            out.push_back ({ label, value });

            if ((int) out.size() >= 40)
                break;
        }

        return out;
    }

    bool hasPartialRow() const
    {
        if (! editing)
            return false;

        for (const auto& row : rows)
        {
            const auto label = flattenTag (row->label.getText());
            const auto value = flattenTag (row->value.getText());

            // The Description line is offered empty, so leaving it empty is fine.
            if (value.isEmpty() && label.equalsIgnoreCase ("Description"))
                continue;

            if (label.isEmpty() != value.isEmpty())
                return true;
        }

        return false;
    }

    void focusFirst()
    {
        if (! editing)
            return;

        if (! rows.empty())
            rows.front()->label.grabKeyboardFocus();
        else
            addButton.grabKeyboardFocus();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        title.setBounds (area.removeFromTop (22));
        area.removeFromTop (2);
        hint.setBounds (area.removeFromTop (18));
        area.removeFromTop (10);

        auto view = area;
        view.setRight (getWidth());
        viewport.setBounds (view);
        layoutRows (false);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
    }

private:
    class List : public juce::Component
    {
    public:
        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colours::black);
        }
    };

    class ViewLine : public juce::Component
    {
    public:
        ViewLine (juce::String captionIn, juce::String bodyIn)
            : caption (std::move (captionIn)), body (std::move (bodyIn))
        {
        }

        int heightFor (int rowWidth) const
        {
            const int textWidth = juce::jmax (20, rowWidth - 118);
            juce::TextLayout layout;
            juce::AttributedString styled;
            styled.append (body.isEmpty() ? juce::String (" ") : body, juce::Font (juce::FontOptions (13.5f)));
            layout.createLayout (styled, (float) textWidth);
            return juce::jlimit (22, 640, (int) std::ceil (layout.getHeight()) + 8);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (13.5f));
            g.drawFittedText (caption, 0, 0, 110, juce::jmin (22, getHeight()), juce::Justification::centredLeft, 1);

            juce::TextLayout layout;
            juce::AttributedString styled;
            styled.setColour (juce::Colour (0xffe7e9ea));
            styled.append (body, juce::Font (juce::FontOptions (13.5f)));
            const int textX = 118;
            const int textW = juce::jmax (20, getWidth() - textX);
            layout.createLayout (styled, (float) textW);
            layout.draw (g, juce::Rectangle<float> ((float) textX, 0.0f, (float) textW, (float) getHeight()));
        }

    private:
        juce::String caption;
        juce::String body;
    };

    class Row : public juce::Component
    {
    public:
        Row (MetadataPanel& ownerIn, const juce::String& labelText, const juce::String& valueText)
            : owner (ownerIn)
        {
            prepare (label, labelText, 48);
            prepare (value, valueText, 2000);
            value.setMultiLine (true, true);
            value.setReturnKeyStartsNewLine (false);
            value.setScrollbarsShown (true);
            value.onTextChange = [this]
            {
                if (! owner.layingOut)
                    owner.layoutRows (false);
            };
            remove.onClick = [this]
            {
                auto* row = this;
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MetadataPanel> (&owner), row]
                {
                    if (safe != nullptr)
                        safe->removeRow (row);
                });
            };
            addAndMakeVisible (label);
            addAndMakeVisible (value);
            addAndMakeVisible (remove);
        }

        int heightFor (int rowWidth) const
        {
            const int textWidth = juce::jmax (20, rowWidth - 164);
            juce::TextLayout layout;
            juce::AttributedString styled;
            styled.append (value.getText().isEmpty() ? juce::String (" ") : value.getText(),
                           juce::Font (juce::FontOptions (13.5f)));
            layout.createLayout (styled, (float) textWidth);
            return juce::jlimit (30, 640, (int) std::ceil (layout.getHeight()) + 12);
        }

        void resized() override
        {
            auto area = getLocalBounds();
            auto name = area.removeFromLeft (110);
            label.setBounds (name.removeFromTop (juce::jmin (30, name.getHeight())));
            area.removeFromLeft (8);
            auto cross = area.removeFromRight (22);
            remove.setBounds (cross.removeFromTop (juce::jmin (30, cross.getHeight())).withSizeKeepingCentre (22, 22));
            area.removeFromRight (8);
            value.setBounds (area);
        }

        juce::TextEditor label;
        juce::TextEditor value;

    private:
        void prepare (juce::TextEditor& editor, const juce::String& text, int limit)
        {
            editor.setFont (juce::FontOptions (13.5f));
            editor.setIndents (6, 4);
            editor.setMultiLine (false);
            editor.setReturnKeyStartsNewLine (false);
            editor.setScrollbarsShown (false);
            editor.setInputRestrictions (limit);
            editor.setColour (juce::TextEditor::backgroundColourId, juce::Colours::black);
            editor.setColour (juce::TextEditor::textColourId, juce::Colour (0xffe7e9ea));
            editor.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff6e7681));
            editor.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff9197a1));
            editor.setColour (juce::TextEditor::highlightColourId, juce::Colour (0xff2e3438));
            editor.setColour (juce::CaretComponent::caretColourId, juce::Colour (0xffe7e9ea));
            editor.setText (flattenTag (text), juce::dontSendNotification);
            editor.onEscapeKey = [this]
            {
                if (owner.onClose != nullptr)
                    owner.onClose();
            };
        }

        class RemoveMark : public juce::Button
        {
        public:
            RemoveMark() : juce::Button ("x")
            {
                setMouseClickGrabsKeyboardFocus (false);
            }

            void paintButton (juce::Graphics& g, bool highlighted, bool down) override
            {
                g.setColour ((highlighted || down) ? juce::Colours::white : juce::Colour (0xffe7e9ea));
                auto mark = getLocalBounds().toFloat().reduced (6.0f, 6.0f);
                g.drawLine (mark.getX(), mark.getY(), mark.getRight(), mark.getBottom(), 1.4f);
                g.drawLine (mark.getRight(), mark.getY(), mark.getX(), mark.getBottom(), 1.4f);
            }
        };

        MetadataPanel& owner;
        RemoveMark remove;
    };

    void addRow (const juce::String& labelText, const juce::String& valueText, bool focus)
    {
        if ((int) rows.size() >= 40)
            return;

        auto row = std::make_unique<Row> (*this, labelText, valueText);
        auto* created = row.get();
        list.addAndMakeVisible (created);
        rows.push_back (std::move (row));
        addButton.setEnabled ((int) rows.size() < 40);
        layoutRows (focus);

        if (focus)
            created->label.grabKeyboardFocus();
    }

    void removeRow (Row* which)
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].get() == which)
            {
                rows.erase (rows.begin() + (std::ptrdiff_t) i);
                break;
            }
        }

        addButton.setEnabled ((int) rows.size() < 40);
        layoutRows (false);
    }

    void layoutRows (bool showLast)
    {
        constexpr int gap = 6;
        constexpr int besideBar = 12;
        const int bar = viewport.getScrollBarThickness();
        const int w = juce::jmax (280, viewport.getWidth() - bar - besideBar);

        if (! editing)
        {
            auto y = 0;

            for (auto& line : viewRows)
            {
                const int rowH = line->heightFor (w);
                line->setBounds (0, y, w, rowH);
                y += rowH + gap;
            }

            addButton.setBounds ({});
            list.setSize (w, juce::jmax (y, 1));
            return;
        }

        auto y = 0;
        const bool wasLaying = layingOut;
        layingOut = true;

        for (auto& row : rows)
        {
            const int rowH = row->heightFor (w);
            row->setBounds (0, y, w, rowH);
            y += rowH + gap;
        }

        layingOut = wasLaying;

        // The X sits in the right 22px of each row. Plus uses that same column,
        // directly under the last row, and moves down when a line is added.
        addButton.setBounds (w - 22, y, 22, 22);
        y += 22 + gap;

        list.setSize (w, juce::jmax (y, 1));

        if (showLast && ! rows.empty())
        {
            const int viewH = juce::jmax (1, viewport.getHeight());
            const int rowTop = juce::jmax (0, rows.back()->getY() - 4);
            const int plusShown = juce::jmax (0, addButton.getBottom() + 4 - viewH);
            const bool fits = rows.back()->getHeight() + 22 + gap <= viewH;
            viewport.setViewPosition (0, fits ? rowTop : plusShown);
        }
    }

    // Drawn like the row's X, so the two marks are the same size.
    class AddMark : public juce::Button
    {
    public:
        AddMark() : juce::Button ("Add")
        {
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto shade = ! isEnabled() ? juce::Colour (0xff6e7681)
                             : (highlighted || down) ? juce::Colours::white
                                                     : juce::Colour (0xffe7e9ea);
            g.setColour (shade);
            auto mark = getLocalBounds().toFloat().reduced (6.0f, 6.0f);
            g.drawLine (mark.getCentreX(), mark.getY(), mark.getCentreX(), mark.getBottom(), 1.4f);
            g.drawLine (mark.getX(), mark.getCentreY(), mark.getRight(), mark.getCentreY(), 1.4f);
        }
    };

    juce::Label title;
    juce::Label hint;
    bool editing = true;
    bool layingOut = false;
    std::vector<FileTag> shown;
    std::vector<std::unique_ptr<ViewLine>> viewRows;
    AddMark addButton;
    List list;
    juce::Viewport viewport;
    std::vector<std::unique_ptr<Row>> rows;
};

class MetadataWindow : public juce::DocumentWindow
{
public:
    MetadataWindow (MainComponent& ownerIn, MetadataPanel* panel, juce::LookAndFeel* feel)
        : juce::DocumentWindow ("Metadata", juce::Colours::black, juce::DocumentWindow::closeButton),
          owner (ownerIn)
    {
        setUsingNativeTitleBar (false);
        setTitleBarHeight (32);
        setResizable (true, true);
        setLookAndFeel (feel);
        setColour (juce::DocumentWindow::backgroundColourId, juce::Colours::black);
        setColour (juce::DocumentWindow::textColourId, juce::Colour (0xffe7e9ea));

        if (panel != nullptr)
            panel->onClose = [this] { closeButtonPressed(); };

        setContentOwned (panel, true);
        const int width = loadIntProperty ("metadataWidth", getWidth(), 440, 2400);
        const int height = loadIntProperty ("metadataHeight", getHeight(), 300, 1600);
        centreAroundComponent (&owner, width, height);
        setResizeLimits (440, 300, 2400, 1600);
    }

    void closeButtonPressed() override
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (&owner)]
        {
            if (safe != nullptr)
                safe->closeMetadata (true);
        });
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            closeButtonPressed();
            return true;
        }

        return juce::DocumentWindow::keyPressed (key);
    }

private:
    MainComponent& owner;
};

