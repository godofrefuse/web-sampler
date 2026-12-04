#include "MainShared.h"
#include "FetchTools.h"

// MainComponent: The web page: home, bookmarks, about, updates, find, links, and navigation.

namespace
{
// Video from a link goes here: Downloads in the zip build, otherwise the save folder.
juce::File videoFolderFor (const juce::File& saveFolder)
{
    if (PortableLayout::active())
        return PortableLayout::downloads();

    return saveFolder;
}

juce::String bookmarkKey (juce::String url)
{
    url = url.trim();

    while (url.endsWithChar ('/'))
        url = url.dropLastCharacters (1);

    return url.toLowerCase();
}

bool sameFolder (const juce::String& a, const juce::String& b)
{
    return a.trim().equalsIgnoreCase (b.trim());
}

class BookmarkPanel : public juce::Component
{
public:
    struct Page
    {
        juce::String title;
        juce::String url;
        juce::String folder;
    };

    std::function<void (const juce::String&)> onOpen;
    std::function<void (const juce::String&)> onRemove;
    std::function<juce::String (const juce::String&)> onCreateFolder;
    std::function<juce::String (const juce::String&, const juce::String&)> onRenameFolder;
    std::function<void (const juce::String&)> onDeleteFolder;
    std::function<void (const juce::String&, const juce::String&)> onMove;
    std::function<void()> onReport;
    std::function<void (const juce::String&)> onViewChanged;
    std::function<void()> onChanged;

    juce::String viewingFolder;

    BookmarkPanel()
    {
        setOpaque (true);
        setRepaintsOnMouseActivity (true);
        addAndMakeVisible (viewport);
        viewport.setViewedComponent (&rowList, false);
        viewport.setScrollBarsShown (true, false);
        viewport.setOpaque (false);

        auto& bar = viewport.getVerticalScrollBar();
        bar.setColour (juce::ScrollBar::thumbColourId, juce::Colour (0xff6e7681));
        bar.setColour (juce::ScrollBar::trackColourId, juce::Colour (0xff000000));
        bar.setColour (juce::ScrollBar::backgroundColourId, juce::Colour (0xff000000));

        addChildComponent (nameEditor);
        nameEditor.setFont (juce::FontOptions (14.5f));
        nameEditor.setMultiLine (false);
        nameEditor.setReturnKeyStartsNewLine (false);
        nameEditor.setJustification (juce::Justification::centredLeft);
        nameEditor.setIndents (8, 0);
        nameEditor.setTextToShowWhenEmpty ("Folder name", juce::Colour (0xff9197a1));
        nameEditor.onReturnKey = [this] { commitName(); };
        nameEditor.onEscapeKey = [this] { cancelNaming(); };
    }

    void setLibrary (std::vector<Page> pages, std::vector<juce::String> folders)
    {
        library = std::move (pages);
        folderNames = std::move (folders);

        if (viewingFolder.isNotEmpty())
        {
            auto found = false;

            for (const auto& name : folderNames)
            {
                if (! sameFolder (name, viewingFolder))
                    continue;

                viewingFolder = name;
                found = true;
                break;
            }

            if (! found)
            {
                viewingFolder.clear();
                if (screen == Screen::folderMenu)
                    screen = Screen::browse;
            }
        }

        if (screen != Screen::naming)
            rebuild();
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff000000));

        auto header = getLocalBounds().removeFromTop (headerHeight);

        if (headerHover && screen != Screen::naming)
        {
            g.setColour (juce::Colour (0xff1a1a1a));
            g.fillRect (header);
        }

        if (screen != Screen::naming)
        {
            g.setColour (headerHover ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffd4d6dc));
            g.setFont (juce::FontOptions (14.5f));
            g.drawText (headerText(), header.reduced (12, 0), juce::Justification::centredLeft, true);
        }

        if (screen == Screen::browse && shown.empty())
        {
            auto message = getLocalBounds();
            message.removeFromTop (headerHeight);
            message.removeFromBottom (footerHeight);
            g.setColour (juce::Colour (0xff9197a1));
            g.setFont (juce::FontOptions (14.5f));
            g.drawFittedText ("Star a page to save it here", message.reduced (12, 0), juce::Justification::centred, 2);
        }

        if (screen != Screen::browse)
            return;

        auto footer = getLocalBounds().removeFromBottom (footerHeight);
        auto bug = footer.removeFromBottom (40);

        g.setColour (juce::Colour (0xff6e7681));
        g.fillRect (footer.getX() + 12, footer.getY(), getWidth() - 24, 1);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Right-click a page or a folder", footer.reduced (12, 0), juce::Justification::centredLeft, true);

        if (footerHover)
        {
            g.setColour (juce::Colour (0xff1a1a1a));
            g.fillRect (bug);
        }

        auto bugText = bug.reduced (12, 4);
        g.setColour (footerHover ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffd4d6dc));
        g.setFont (juce::FontOptions (14.5f));
        g.drawText ("Report a bug", bugText.removeFromTop (18), juce::Justification::centredLeft, true);
        g.setColour (juce::Colour (0xff9197a1));
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("coconut-preset39@bravealias.com", bugText, juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        nameEditor.setBounds (area.removeFromTop (headerHeight).reduced (8, 5));
        nameEditor.setVisible (screen == Screen::naming);

        if (screen == Screen::browse)
            area.removeFromBottom (footerHeight);

        const bool showList = screen != Screen::naming && ! shown.empty();
        viewport.setVisible (showList);

        if (! showList)
            return;

        viewport.setBounds (area);
        rowList.setSize (juce::jmax (1, viewport.getMaximumVisibleWidth()),
                         juce::jmax (1, (int) shown.size() * rowHeight));
    }

    void mouseMove (const juce::MouseEvent& event) override
    {
        const bool header = event.y < headerHeight && screen != Screen::naming;
        const bool bug = screen == Screen::browse && event.y >= getHeight() - 40;

        if (header == headerHover && bug == footerHover)
            return;

        headerHover = header;
        footerHover = bug;
        repaint();
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (! headerHover && ! footerHover)
            return;

        headerHover = false;
        footerHover = false;
        repaint();
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() || screen == Screen::naming)
            return;

        if (event.y < headerHeight)
        {
            if (screen == Screen::browse && viewingFolder.isEmpty())
                startNaming (false);
            else if (screen == Screen::browse)
            {
                viewingFolder.clear();
                notifyView();
                rebuild();
            }
            else
            {
                screen = Screen::browse;
                rebuild();
            }

            return;
        }

        if (screen == Screen::browse && event.y >= getHeight() - 40)
        {
            if (onReport)
                onReport();

            dismiss();
        }
    }

private:
    static constexpr int headerHeight = 40;
    static constexpr int footerHeight = 64;
    static constexpr int rowHeight = 46;

    enum class Screen { browse, move, folderMenu, naming };

    struct Row
    {
        enum class Kind { page, folder, command };
        Kind kind = Kind::page;
        juce::String title;
        juce::String url;
        juce::String folder;
        int count = 0;
        int command = 0;
    };

    class RowList : public juce::Component
    {
    public:
        explicit RowList (BookmarkPanel& ownerIn) : owner (ownerIn)
        {
            setRepaintsOnMouseActivity (true);
        }

        int hover = -1;

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff000000));

            for (int i = 0; i < (int) owner.shown.size(); ++i)
            {
                auto row = juce::Rectangle<int> (0, i * rowHeight, getWidth(), rowHeight);

                const bool hot = i == hover;

                if (hot)
                {
                    g.setColour (juce::Colour (0xff1a1a1a));
                    g.fillRect (row);
                }

                const auto& item = owner.shown[(size_t) i];
                const auto titleInk = hot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xffd4d6dc);
                auto text = row.reduced (12, 4);

                if (item.kind == Row::Kind::page && owner.screen == Screen::browse)
                    text.removeFromRight (28);
                else
                    text.removeFromRight (36);

                if (item.kind == Row::Kind::page)
                {
                    if (item.title.isEmpty())
                    {
                        g.setColour (titleInk);
                        g.setFont (juce::FontOptions (14.5f));
                        g.drawText (item.url, text, juce::Justification::centredLeft, true);
                    }
                    else
                    {
                        g.setColour (titleInk);
                        g.setFont (juce::FontOptions (14.5f));
                        g.drawText (item.title, text.removeFromTop (20), juce::Justification::centredLeft, true);
                        g.setColour (juce::Colour (0xff9197a1));
                        g.setFont (juce::FontOptions (12.0f));
                        g.drawText (item.url, text, juce::Justification::centredLeft, true);
                    }

                    if (owner.screen == Screen::browse)
                    {
                        g.setColour (hot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff6e7681));
                        g.setFont (juce::FontOptions (16.0f));
                        g.drawText (juce::String::charToString ((juce::juce_wchar) 0x00d7),
                                    row.removeFromRight (32), juce::Justification::centred);
                    }
                }
                else if (item.kind == Row::Kind::folder)
                {
                    g.setColour (titleInk);
                    g.setFont (juce::FontOptions (14.5f));
                    g.drawText (item.title, text.removeFromTop (20), juce::Justification::centredLeft, true);
                    g.setColour (juce::Colour (0xff9197a1));
                    g.setFont (juce::FontOptions (12.0f));
                    const auto detail = item.count == 0 ? juce::String ("Empty")
                                       : item.count == 1 ? juce::String ("1 page")
                                                         : juce::String (item.count) + " pages";
                    g.drawText (detail, text, juce::Justification::centredLeft, true);
                    g.setColour (hot ? juce::Colour (0xffe7e9ea) : juce::Colour (0xff9197a1));
                    g.setFont (juce::FontOptions (16.0f));
                    g.drawText (juce::String::charToString ((juce::juce_wchar) 0x203a),
                                row.removeFromRight (32), juce::Justification::centred);
                }
                else
                {
                    g.setColour (titleInk);
                    g.setFont (juce::FontOptions (14.5f));
                    g.drawText (item.title, row.reduced (12, 0), juce::Justification::centredLeft, true);
                }
            }
        }

        void mouseMove (const juce::MouseEvent& event) override
        {
            const int row = event.y / rowHeight;
            if (row == hover)
                return;

            hover = row;
            repaint();
        }

        void mouseExit (const juce::MouseEvent&) override
        {
            hover = -1;
            repaint();
        }

        void mouseDown (const juce::MouseEvent& event) override
        {
            if (! event.mods.isPopupMenu() || owner.screen != Screen::browse)
                return;

            const int index = event.y / rowHeight;
            if (index < 0 || index >= (int) owner.shown.size())
                return;

            if (event.x >= getWidth() - 32)
                return;

            const auto& item = owner.shown[(size_t) index];

            if (item.kind == Row::Kind::page)
            {
                owner.moveUrl = item.url;
                owner.screen = Screen::move;
                owner.rebuild();
            }
            else if (item.kind == Row::Kind::folder)
            {
                owner.actionFolder = item.folder;
                owner.screen = Screen::folderMenu;
                owner.rebuild();
            }
        }

        void mouseUp (const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu())
                return;

            const int index = event.y / rowHeight;
            if (index < 0 || index >= (int) owner.shown.size() || event.x < 0 || event.y < 0)
                return;

            const auto item = owner.shown[(size_t) index];

            if (owner.screen == Screen::browse && item.kind == Row::Kind::page && event.x >= getWidth() - 32)
            {
                if (owner.onRemove)
                    owner.onRemove (item.url);
                return;
            }

            owner.activate (index);
        }

    private:
        BookmarkPanel& owner;
    };

    void rebuild()
    {
        shown.clear();
        rowList.hover = -1;

        if (screen == Screen::browse)
        {
            if (viewingFolder.isEmpty())
            {
                for (const auto& name : folderNames)
                {
                    Row row;
                    row.kind = Row::Kind::folder;
                    row.title = name;
                    row.folder = name;

                    for (const auto& page : library)
                        if (sameFolder (page.folder, name))
                            ++row.count;

                    shown.push_back (row);
                }

                for (const auto& page : library)
                {
                    if (page.folder.isNotEmpty())
                        continue;

                    Row row;
                    row.kind = Row::Kind::page;
                    row.title = page.title;
                    row.url = page.url;
                    shown.push_back (row);
                }
            }
            else
            {
                for (const auto& page : library)
                {
                    if (! sameFolder (page.folder, viewingFolder))
                        continue;

                    Row row;
                    row.kind = Row::Kind::page;
                    row.title = page.title;
                    row.url = page.url;
                    row.folder = page.folder;
                    shown.push_back (row);
                }
            }
        }
        else if (screen == Screen::move)
        {
            juce::String current;

            for (const auto& page : library)
            {
                if (bookmarkKey (page.url) != bookmarkKey (moveUrl))
                    continue;

                current = page.folder;
                break;
            }

            if (current.isNotEmpty())
            {
                Row row;
                row.kind = Row::Kind::command;
                row.command = 1;
                row.title = "Main list";
                shown.push_back (row);
            }

            for (const auto& name : folderNames)
            {
                if (sameFolder (name, current))
                    continue;

                Row row;
                row.kind = Row::Kind::command;
                row.command = 5;
                row.title = name;
                row.folder = name;
                shown.push_back (row);
            }

            Row created;
            created.kind = Row::Kind::command;
            created.command = 2;
            created.title = "New folder";
            shown.push_back (created);
        }
        else if (screen == Screen::folderMenu)
        {
            Row rename;
            rename.kind = Row::Kind::command;
            rename.command = 3;
            rename.title = "Rename";
            shown.push_back (rename);

            Row remove;
            remove.kind = Row::Kind::command;
            remove.command = 4;
            remove.title = "Remove folder";
            shown.push_back (remove);
        }

        layout();
    }

    void layout()
    {
        int list = 0;

        if (screen == Screen::naming)
            list = 0;
        else if (shown.empty() && screen == Screen::browse)
            list = 72;
        else
            list = juce::jlimit (rowHeight, rowHeight * 7, juce::jmax (rowHeight, (int) shown.size() * rowHeight));

        const int footer = screen == Screen::browse ? footerHeight : 0;
        setSize (372, headerHeight + list + footer);
        resized();
        repaint();
    }

    void activate (int index)
    {
        if (index < 0 || index >= (int) shown.size())
            return;

        const auto item = shown[(size_t) index];

        if (screen == Screen::move)
        {
            if (item.command == 2)
            {
                startNaming (false);
                return;
            }

            const auto url = moveUrl;
            const auto folder = item.command == 1 ? juce::String() : item.folder;
            screen = Screen::browse;

            if (onMove)
                onMove (url, folder);

            if (onChanged)
                onChanged();
            else
                rebuild();

            return;
        }

        if (screen == Screen::folderMenu)
        {
            if (item.command == 3)
            {
                startNaming (true);
                return;
            }

            if (item.command == 4)
            {
                const auto name = actionFolder;
                screen = Screen::browse;

                if (sameFolder (viewingFolder, name))
                    viewingFolder.clear();

                notifyView();

                if (onDeleteFolder)
                    onDeleteFolder (name);

                if (onChanged)
                    onChanged();
                else
                    rebuild();
            }

            return;
        }

        if (item.kind == Row::Kind::folder)
        {
            viewingFolder = item.folder;
            notifyView();
            rebuild();
            return;
        }

        if (item.kind == Row::Kind::page)
        {
            if (onOpen)
                onOpen (item.url);

            dismiss();
        }
    }

    void startNaming (bool rename)
    {
        namingRename = rename;
        screen = Screen::naming;
        nameEditor.setText (rename ? actionFolder : juce::String(), false);
        layout();
        nameEditor.grabKeyboardFocus();

        if (rename)
            nameEditor.selectAll();
    }

    void cancelNaming()
    {
        screen = Screen::browse;
        nameEditor.setText ({}, false);
        rebuild();
    }

    void commitName()
    {
        const auto text = nameEditor.getText();
        const auto renaming = namingRename;
        const auto from = actionFolder;
        screen = Screen::browse;
        nameEditor.setText ({}, false);

        if (renaming)
        {
            juce::String renamed;

            if (onRenameFolder)
                renamed = onRenameFolder (from, text);

            if (renamed.isNotEmpty() && sameFolder (viewingFolder, from))
                viewingFolder = renamed;
        }
        else if (onCreateFolder)
        {
            const auto created = onCreateFolder (text);

            if (created.isNotEmpty())
                viewingFolder = created;
        }

        notifyView();

        if (onChanged)
            onChanged();
        else
            rebuild();
    }

    juce::String headerText() const
    {
        if (screen == Screen::move)
            return juce::String::charToString ((juce::juce_wchar) 0x2039) + "  Move into";

        if (screen == Screen::folderMenu)
            return juce::String::charToString ((juce::juce_wchar) 0x2039) + "  " + actionFolder;

        if (viewingFolder.isNotEmpty())
            return juce::String::charToString ((juce::juce_wchar) 0x2039) + "  " + viewingFolder;

        return "New folder";
    }

    void notifyView()
    {
        if (onViewChanged)
            onViewChanged (viewingFolder);
    }

    void dismiss()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    Screen screen = Screen::browse;
    bool namingRename = false;
    bool headerHover = false;
    bool footerHover = false;
    juce::String moveUrl;
    juce::String actionFolder;
    std::vector<Page> library;
    std::vector<juce::String> folderNames;
    std::vector<Row> shown;
    RowList rowList { *this };
    juce::Viewport viewport;
    juce::TextEditor nameEditor;
};

} // namespace

// Words go to Google. A host, such as example.com or localhost, still opens as a site.
juce::String urlFromAddressText (juce::String text)
{
    text = text.trim();

    if (text.isEmpty() || text.contains ("://") || text.startsWithIgnoreCase ("about:"))
        return text;

    const bool host = text.containsChar ('.') || text.startsWithIgnoreCase ("localhost");

    if (text.containsChar (' ') || ! host)
        return juce::URL ("https://www.google.com/search").withParameter ("q", text).toString (true);

    return "https://" + text;
}

// The fetch tools are shared with taking a video's sound (FetchTools.h).
juce::File fetchToolDirectory()
{
    auto dir = appDataFolder().getChildFile ("fetch");
    dir.createDirectory();
    return dir;
}

juce::String fetchProgramName (bool ffmpegTool)
{
   #if JUCE_MAC
    return ffmpegTool ? "ffmpeg" : "yt-dlp_macos";
   #elif JUCE_LINUX
    return ffmpegTool ? "ffmpeg" : "yt-dlp_linux";
   #else
    return ffmpegTool ? "ffmpeg.exe" : "yt-dlp.exe";
   #endif
}

juce::String ensureFetchTools (const std::function<void (juce::String)>& report)
{
    const auto dir = fetchToolDirectory();
    const auto ytdlp = dir.getChildFile (fetchProgramName (false));
    const auto ffmpeg = dir.getChildFile (fetchProgramName (true));

    if (ytdlp.getSize() < 1000000)
    {
        report ("Downloading the fetch tool, first time only.");
        juce::String error;
        const char* ytdlpUrl =
           #if JUCE_MAC
            "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_macos";
           #elif JUCE_LINUX
            "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp_linux";
           #else
            "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe";
           #endif

        if (! downloadToFile (juce::URL (ytdlpUrl), ytdlp, error))
            return error;

        allowToolToRun (ytdlp);
    }

    if (ffmpeg.getSize() < 1000000)
    {
        report ("Downloading audio tools, first time only.");
       #if JUCE_WINDOWS
        const auto zipFile = dir.getChildFile ("ffmpeg.zip");
        juce::String error;

        if (! downloadToFile (juce::URL ("https://www.gyan.dev/ffmpeg/builds/ffmpeg-release-essentials.zip"), zipFile, error))
            return error;

        juce::ZipFile zip (zipFile);
        auto unpacked = false;

        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* entry = zip.getEntry (i);

            if (entry == nullptr || ! entry->filename.endsWithIgnoreCase ("ffmpeg.exe"))
                continue;

            if (zip.uncompressEntry (i, dir, true).wasOk())
                unpacked = true;

            break;
        }

        zipFile.deleteFile();
        const auto nested = dir.findChildFiles (juce::File::findFiles, true, "ffmpeg.exe");

        for (const auto& file : nested)
        {
            if (file != ffmpeg)
                file.copyFileTo (ffmpeg);
        }

        for (const auto& folder : dir.findChildFiles (juce::File::findDirectories, false))
            folder.deleteRecursively();

        if (! unpacked || ffmpeg.getSize() < 1000000)
            return "Could not unpack the audio tool";
       #elif JUCE_MAC
        const auto zipFile = dir.getChildFile ("ffmpeg.zip");
        juce::String error;

        if (! downloadToFile (juce::URL ("https://evermeet.cx/ffmpeg/getrelease/zip"), zipFile, error))
            return error;

        juce::ZipFile zip (zipFile);
        auto unpacked = false;

        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            const auto* entry = zip.getEntry (i);

            if (entry == nullptr || entry->filename.endsWithChar ('/'))
                continue;

            if (! entry->filename.equalsIgnoreCase ("ffmpeg")
                && ! entry->filename.endsWithIgnoreCase ("/ffmpeg"))
                continue;

            if (zip.uncompressEntry (i, dir, true).wasOk())
                unpacked = true;

            break;
        }

        zipFile.deleteFile();
        const auto nested = dir.findChildFiles (juce::File::findFiles, true, "ffmpeg");

        for (const auto& file : nested)
        {
            if (file != ffmpeg)
                file.copyFileTo (ffmpeg);
        }

        for (const auto& folder : dir.findChildFiles (juce::File::findDirectories, false))
            folder.deleteRecursively();

        allowToolToRun (ffmpeg);

        if (! unpacked || ffmpeg.getSize() < 1000000)
            return "Could not unpack the audio tool";
       #elif JUCE_LINUX
        // A static build runs on any distribution. The system's tar unpacks the .xz.
        const auto archive = dir.getChildFile ("ffmpeg.tar.xz");
        juce::String error;
       #if JUCE_ARM
        const char* ffmpegUrl = "https://johnvansickle.com/ffmpeg/releases/ffmpeg-release-arm64-static.tar.xz";
       #else
        const char* ffmpegUrl = "https://johnvansickle.com/ffmpeg/releases/ffmpeg-release-amd64-static.tar.xz";
       #endif

        if (downloadToFile (juce::URL (ffmpegUrl), archive, error))
        {
            juce::ChildProcess unpack;
            juce::String output;

            if (unpack.start (juce::StringArray { "tar", "-xJf", archive.getFullPathName(), "-C", dir.getFullPathName(),
                                                  "--strip-components=1", "--wildcards", "*/ffmpeg" }))
                pumpChild (unpack, 5 * 60 * 1000, nullptr, output);
        }

        archive.deleteFile();

        // No download or no xz support: an ffmpeg the system already has works too.
        if (ffmpeg.getSize() < 1000000)
        {
            for (const auto* path : { "/usr/bin/ffmpeg", "/usr/local/bin/ffmpeg", "/snap/bin/ffmpeg" })
            {
                if (juce::File (path).existsAsFile())
                {
                    ffmpeg.deleteFile();
                    juce::File (path).createSymbolicLink (ffmpeg, true);
                    break;
                }
            }
        }

        allowToolToRun (ffmpeg);

        if (ffmpeg.getSize() < 1000000)
            return error.isNotEmpty() ? error
                                      : juce::String ("Could not set up the audio tool. Install ffmpeg (sudo apt install ffmpeg) and try again");
       #else
        return "Audio tools are not set up for this system yet.";
       #endif
    }

    return {};
}

juce::String lastFetchDetail (const juce::String& output)
{
    juce::String detail;

    for (auto line : juce::StringArray::fromLines (output))
    {
        line = line.trim();

        if (line.isEmpty() || line.startsWithChar ('['))
            continue;

        detail = line;
    }

    if (detail.length() > 180)
        detail = detail.substring (0, 180);

    return detail;
}

// Percent is 0..100. A negative result means this line is not a download percent.
double fetchPercentFromLine (const juce::String& line, double& totalBytes)
{
    totalBytes = -1.0;

    if (! line.startsWith ("[download]"))
        return -1.0;

    const auto body = line.fromFirstOccurrenceOf ("]", false, false);
    const int mark = body.indexOfChar ('%');

    if (mark <= 0)
        return -1.0;

    int start = mark;

    while (start > 0)
    {
        const auto c = body[start - 1];

        if (c == ' ' || c == '.' || (c >= '0' && c <= '9'))
            --start;
        else
            break;
    }

    const auto number = body.substring (start, mark).trim();

    if (number.isEmpty() || ! number.containsAnyOf ("0123456789"))
        return -1.0;

    const auto percent = number.getDoubleValue();

    if (percent < 0.0 || percent > 100.0)
        return -1.0;

    auto rest = body.substring (mark + 1).trimStart();

    if (rest.startsWithIgnoreCase ("of"))
    {
        rest = rest.substring (2).trimStart();

        if (rest.startsWithChar ('~'))
            rest = rest.substring (1).trimStart();

        totalBytes = fetchByteCount (rest.upToFirstOccurrenceOf (" ", false, false).trim());
    }

    return percent;
}

struct FetchPart
{
    double totalBytes = -1.0;
    double fraction = 0.0;
};

double combinedFetchFraction (const std::vector<FetchPart>& parts)
{
    if (parts.empty())
        return -1.0;

    double known = 0.0;
    double got = 0.0;
    auto missing = false;

    for (const auto& part : parts)
    {
        if (part.totalBytes > 1.0)
        {
            known += part.totalBytes;
            got += part.totalBytes * juce::jlimit (0.0, 1.0, part.fraction);
        }
        else
        {
            missing = true;
        }
    }

    if (! missing && known > 1.0)
        return juce::jlimit (0.0, 1.0, got / known);

    return juce::jlimit (0.0, 1.0, parts.back().fraction);
}

// Reads stdout while the tool runs. Waiting first fills the pipe and hides the percent lines.
bool pumpChild (juce::ChildProcess& process, int timeoutMs,
                const std::function<void (const juce::String&)>& onLine,
                juce::String& output)
{
    std::string pending;
    std::atomic<bool> stopWatch { false };
    std::atomic<bool> timedOut { false };
    const auto startedAt = juce::Time::getMillisecondCounter();
    const int cancelAt = grabCancelCount.load();

    std::thread watch ([&process, &stopWatch, &timedOut, startedAt, timeoutMs, cancelAt]
    {
        while (! stopWatch.load())
        {
            if ((juce::uint32) (juce::Time::getMillisecondCounter() - startedAt) > (juce::uint32) juce::jmax (1, timeoutMs)
                || grabCancelCount.load() != cancelAt)
            {
                timedOut.store (true);
                process.kill();
                return;
            }

            juce::Thread::sleep (250);
        }
    });

    struct WatchGuard
    {
        std::thread& watch;
        std::atomic<bool>& stopWatch;

        ~WatchGuard()
        {
            stopWatch.store (true);

            if (watch.joinable())
                watch.join();
        }
    };

    WatchGuard guard { watch, stopWatch };
    juce::ignoreUnused (guard);

    auto takeLine = [&]()
    {
        if (pending.empty())
            return;

        auto line = stripFetchAnsi (juce::String::fromUTF8 (pending.data(), (int) pending.size())).trim();
        pending.clear();

        if (line.isEmpty())
            return;

        if (output.length() < 1500000)
            output += line + "\n";

        if (onLine != nullptr)
            onLine (line);
    };

    while (! timedOut.load())
    {
        char byte = 0;
        const int got = process.readProcessOutput (&byte, 1);

        if (got <= 0)
        {
            if (! process.isRunning() || timedOut.load())
                break;

            juce::Thread::sleep (20);
            continue;
        }

        if (byte == '\n' && pending.empty())
            continue;

        if (byte == '\r' || byte == '\n')
        {
            takeLine();
            continue;
        }

        if (pending.size() < 8000)
            pending.push_back (byte);
    }

    takeLine();
    return ! timedOut.load();
}

namespace
{
// Copies the streams into the container. When they do not fit it, such as
// H.264 into WebM, they are encoded again. Returns no file when both fail.
juce::File convertVideoContainer (const juce::File& source, const juce::String& container,
                                  const juce::File& work, juce::String& output)
{
    const auto ffmpeg = fetchToolDirectory().getChildFile (fetchProgramName (true)).getFullPathName();
    const auto dest = work.getChildFile ("converted." + container);
    const int cancelAt = grabCancelCount.load();

    const auto run = [&] (const juce::StringArray& codecs)
    {
        dest.deleteFile();
        juce::StringArray args { ffmpeg, "-hide_banner", "-nostdin", "-y", "-i", source.getFullPathName() };
        args.addArray (codecs);

        if (container == "mp4" || container == "mov")
            args.addArray ({ "-movflags", "+faststart" });

        args.add (dest.getFullPathName());
        juce::ChildProcess process;

        if (! process.start (args))
            return false;

        if (! pumpChild (process, 60 * 60 * 1000, nullptr, output))
            return false;

        return process.getExitCode() == 0 && dest.getSize() > 64;
    };

    if (run ({ "-map", "0:v:0", "-map", "0:a:0?", "-c", "copy" }))
        return dest;

    // Stop during the copy must not start an encode.
    if (grabCancelCount.load() != cancelAt)
        return {};

    const auto encoded = container == "webm"
        ? juce::StringArray { "-map", "0:v:0", "-map", "0:a:0?", "-c:v", "libvpx-vp9", "-b:v", "0", "-crf", "32",
                              "-row-mt", "1", "-deadline", "good", "-cpu-used", "4", "-c:a", "libopus", "-b:a", "160k" }
        : juce::StringArray { "-map", "0:v:0", "-map", "0:a:0?", "-c:v", "libx264", "-preset", "veryfast", "-crf", "18",
                              "-pix_fmt", "yuv420p", "-c:a", "aac", "-b:a", "192k" };

    if (run (encoded))
        return dest;

    dest.deleteFile();
    return {};
}

struct FetchOutput
{
    juce::String name;
    // The link's own description, when the site gives one.
    juce::String description;
    juce::MemoryBlock bytes;
    juce::String error;
    juce::File savedFile;
};

FetchOutput runLinkFetch (const juce::String& url, double maxSeconds, bool video,
                          const juce::String& container, const juce::File& saveDir, const std::function<void (juce::String)>& report,
                          const std::function<void (double)>& progress)
{
    FetchOutput result;
    const auto toolError = ensureFetchTools (report);

    if (toolError.isNotEmpty())
    {
        result.error = toolError;
        return result;
    }

    const auto dir = fetchToolDirectory();
    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("BugFetch")
                          .getChildFile (juce::Uuid().toString());
    work.createDirectory();

    const auto seconds = maxSeconds > 0.0 ? juce::jmin (maxSeconds, 30.0 * 60.0) : 30.0 * 60.0;
    juce::StringArray args;
    args.add (dir.getChildFile (fetchProgramName (false)).getFullPathName());
    args.add ("--no-playlist");
    args.add ("--newline");
    args.add ("--progress");
    args.add ("--no-warnings");
    args.add ("--restrict-filenames");
    args.add ("--ffmpeg-location");
    args.add (dir.getFullPathName());

    // Video asks for streams that already fit the chosen container, so most
    // links only need a copy into it afterwards. Original keeps the link's own.
    if (video && (container == "mp4" || container == "mov"))
    {
        args.add ("-f");
        args.add ("bv*[vcodec^=avc1]+ba[ext=m4a]/b[vcodec^=avc1]/bv*+ba/b");
    }
    else if (video && container == "webm")
    {
        args.add ("-f");
        args.add ("bv*[ext=webm]+ba[ext=webm]/b[ext=webm]/bv*+ba/b");
    }

    if (! video)
    {
        args.add ("-x");
        args.add ("--audio-format");
        args.add ("wav");
        args.add ("--ppa");
        args.add ("ExtractAudio:-t " + juce::String (seconds, 2));
    }

    args.add ("-o");
    args.add (work.getFullPathName() + juce::File::getSeparatorString() + "%(title).80s-%(id)s.%(ext)s");
    // Tagged, since a title such as "[MUSIC VIDEO] ..." looks like the tool's own lines.
    args.add ("--print");
    args.add ("title:%(title)s");
    args.add ("--print");
    args.add ("after_move:%(filepath)s");
    args.add ("--print");
    args.add ("desc:%(description)j");
    args.add (url);

    report (video ? "Downloading the video from that link." : "Fetching audio from that link.");

    std::vector<FetchPart> parts;
    double lastSent = -2.0;

    auto sendProgress = [&] (double fraction)
    {
        if (progress == nullptr)
            return;

        if (fraction >= 0.0)
            fraction = juce::jlimit (0.0, 1.0, fraction);

        const auto delta = fraction - lastSent;

        if (fraction >= 0.0 && lastSent >= 0.0 && delta < 0.001 && delta > -0.001)
            return;

        if (fraction < 0.0 && lastSent < 0.0)
            return;

        lastSent = fraction < 0.0 ? -1.0 : fraction;
        progress (lastSent);
    };

    juce::ChildProcess process;
    juce::String output;

    if (! process.start (args))
    {
        result.error = "Could not start the fetch tool";
    }
    else
    {
        const auto onLine = [&] (const juce::String& line)
        {
            if (line.startsWith ("[download]") && line.contains ("Destination:"))
            {
                if (! parts.empty() && parts.back().fraction > 0.01)
                    parts.push_back ({});

                return;
            }

            double totalBytes = -1.0;
            const auto percent = fetchPercentFromLine (line, totalBytes);

            if (percent >= 0.0)
            {
                if (! parts.empty())
                {
                    const auto previous = parts.back().fraction * 100.0;

                    if (previous > 15.0 && percent + 12.0 < previous)
                        parts.push_back ({});
                }

                if (parts.empty())
                    parts.push_back ({});

                auto& part = parts.back();
                part.fraction = percent / 100.0;

                if (totalBytes > 1.0)
                    part.totalBytes = totalBytes;

                sendProgress (combinedFetchFraction (parts));
                return;
            }

            // Extract, merge, and remux print no percent. Sweep until they finish.
            if (line.startsWithChar ('[')
                && ! line.startsWith ("[download]")
                && ! line.startsWith ("[info]")
                && ! line.startsWith ("[debug]")
                && ! parts.empty()
                && parts.back().fraction >= 0.99)
                sendProgress (-1.0);
        };

        if (! pumpChild (process, 15 * 60 * 1000, onLine, output) && result.error.isEmpty())
            result.error = "The download took too long";
    }

    juce::String title;
    juce::String filePath;

    for (auto line : juce::StringArray::fromLines (output))
    {
        line = line.trim();

        if (line.startsWith ("desc:"))
        {
            // JSON, so a description of many lines arrives on one; NA when there is none.
            const auto parsed = juce::JSON::parse (line.fromFirstOccurrenceOf (":", false, false));

            if (parsed.isString() && result.description.isEmpty())
                result.description = parsed.toString().trim();

            continue;
        }

        if (line.startsWith ("title:"))
        {
            if (title.isEmpty())
                title = line.fromFirstOccurrenceOf (":", false, false).trim();

            continue;
        }

        if (line.startsWith ("after_move:"))
            line = line.fromFirstOccurrenceOf (":", false, false).trim();

        if (line.isEmpty() || line.startsWithChar ('['))
            continue;

        if (juce::File::isAbsolutePath (line) && juce::File (line).existsAsFile())
            filePath = line;
    }

    if (filePath.isEmpty() && video)
    {
        juce::int64 bestSize = 0;

        for (const auto& file : work.findChildFiles (juce::File::findFiles, true, "*"))
        {
            const auto ext = file.getFileExtension().toLowerCase();

            if (ext.isEmpty() || ext == ".part" || ext == ".ytdl" || ext == ".temp"
                || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp"
                || ext == ".json" || ext == ".vtt" || ext == ".srt" || ext == ".ass")
                continue;

            if (file.getSize() > bestSize)
            {
                bestSize = file.getSize();
                filePath = file.getFullPathName();
            }
        }
    }
    else if (filePath.isEmpty())
    {
        juce::int64 bestSize = 0;

        for (const auto& file : work.findChildFiles (juce::File::findFiles, true, "*.wav"))
        {
            if (file.getSize() > bestSize)
            {
                bestSize = file.getSize();
                filePath = file.getFullPathName();
            }
        }
    }

    if (result.error.isEmpty() && video && container.isNotEmpty() && juce::File (filePath).existsAsFile()
        && juce::File (filePath).getFileExtension().toLowerCase() != "." + container)
    {
        // The sweep goes first, so its "Preparing" line does not cover this one.
        sendProgress (-1.0);
        report ("Converting the video to " + container.toUpperCase() + ".");
        const auto converted = convertVideoContainer (juce::File (filePath), container, work, output);

        if (converted.existsAsFile())
            filePath = converted.getFullPathName();
        else
            result.error = "Could not convert the video to " + container.toUpperCase();
    }

    if (result.error.isEmpty())
    {
        const auto fetched = juce::File (filePath);
        result.name = title.isNotEmpty() ? title : fetched.getFileNameWithoutExtension();

        if (video)
        {
            saveDir.createDirectory();
            auto stem = juce::File::createLegalFileName (result.name).trim();

            if (stem.isEmpty())
                stem = "video";

            const auto ext = fetched.getFileExtension().toLowerCase();
            auto dest = ext.isEmpty() ? saveDir.getChildFile (stem) : saveDir.getChildFile (stem + ext);
            auto spare = 2;

            while (dest.exists())
                dest = saveDir.getChildFile (stem + " " + juce::String (spare++) + ext);

            if (! fetched.existsAsFile() || fetched.getSize() < 64 || ! fetched.copyFileTo (dest))
                result.error = "Could not download the video from that link"
                             + (lastFetchDetail (output).isNotEmpty() ? ": " + lastFetchDetail (output) : juce::String());
            else
                result.savedFile = dest;
        }
        else if (! fetched.existsAsFile() || ! fetched.loadFileAsData (result.bytes) || result.bytes.getSize() < 64)
        {
            result.error = "Could not fetch audio from that link"
                         + (lastFetchDetail (output).isNotEmpty() ? ": " + lastFetchDetail (output) : juce::String());
        }
    }

    work.deleteRecursively();
    return result;
}

} // namespace

juce::String MainComponent::startPageUrl() const
{
    const auto saved = loadStringProperty ("startPage").trim();

    if (saved.startsWithIgnoreCase ("http://") || saved.startsWithIgnoreCase ("https://"))
        return saved;

    return defaultSiteUrl;
}

void MainComponent::setStartPage (const juce::String& url)
{
    const auto page = url.trim();
    const bool reset = page.isEmpty() || page == juce::String (defaultSiteUrl);
    storeStringProperty ("startPage", reset ? juce::String() : page);
    setStatus (reset ? "The browser opens on Freesound at startup."
                     : "The browser opens on " + page + " at startup.");
}

void MainComponent::returnHome()
{
    const auto home = startPageUrl();

    if (! homeOpen && address.getText().trim() == home)
        return;

    if (findOpen)
        hideFind();

    address.setText (home, juce::dontSendNotification);
    address.showFromStart();
    updateStar();
    hideHome();

    if (browser != nullptr)
        browser->goToURL (home);
}

juce::File MainComponent::bookmarkFile() const
{
    return appDataFolder().getChildFile ("bookmarks.json");
}

void MainComponent::noteLiveLocation (const juce::String& raw)
{
    const auto url = raw.trim();

    if (! pageLoads.empty())
    {
        pageLoads.clear();
        updateWorkBar();
    }

    if (url.isEmpty()
        || url.startsWithIgnoreCase ("about:")
        || url.startsWithIgnoreCase ("https://juce.backend"))
        return;

    pendingLiveUrl = url;

    if (address.hasKeyboardFocus (true))
        return;

    applyLiveLocation();
}

void MainComponent::applyLiveLocation()
{
    const auto url = pendingLiveUrl.trim();

    if (url.isEmpty() || address.hasKeyboardFocus (true))
        return;

    if (isShellPage (url))
    {
        if (address.getText().trim().isEmpty())
        {
            address.setText (defaultSiteUrl, juce::dontSendNotification);
            address.showFromStart();
            hideHome();
            updateStar();

            if (browser != nullptr)
                browser->goToURL (defaultSiteUrl);
        }

        return;
    }

    if (address.getText() == url)
        return;

    address.setText (url, juce::dontSendNotification);
    address.showFromStart();
    rememberPage (url);
    hideHome();
    updateStar();
}

juce::String MainComponent::currentPageUrl() const
{
    auto text = address.getText().trim();

    if (text.isEmpty() || isShellPage (text))
        return {};

    text = urlFromAddressText (text);

    return text;
}

bool MainComponent::pageIsSaved (const juce::String& url) const
{
    if (url.isEmpty())
        return false;

    const auto key = bookmarkKey (url);

    for (const auto& page : bookmarks)
        if (bookmarkKey (page.url) == key)
            return true;

    return false;
}

void MainComponent::loadBookmarks()
{
    bookmarks.clear();
    bookmarkFolders.clear();
    const auto parsed = juce::JSON::parse (bookmarkFile());

    auto addFolder = [this] (juce::String name)
    {
        name = cleanFolderName (name);

        if (name.isNotEmpty() && ! bookmarkFolderExists (name))
            bookmarkFolders.push_back (name);
    };

    auto addPage = [this, &addFolder] (const juce::var& entry)
    {
        auto* object = entry.getDynamicObject();
        if (object == nullptr)
            return;

        const auto url = object->getProperty ("url").toString().trim();
        if (url.isEmpty())
            return;

        const auto title = object->getProperty ("title").toString().trim().substring (0, 200);
        const auto folder = cleanFolderName (object->getProperty ("folder").toString());
        bookmarks.push_back ({ url.substring (0, 2000), title, folder });

        if (folder.isNotEmpty())
            addFolder (folder);
    };

    if (auto* list = parsed.getArray())
    {
        for (const auto& entry : *list)
            addPage (entry);
        return;
    }

    if (auto* object = parsed.getDynamicObject())
    {
        if (auto* folders = object->getProperty ("folders").getArray())
            for (const auto& entry : *folders)
                addFolder (entry.toString());

        if (auto* pages = object->getProperty ("pages").getArray())
            for (const auto& entry : *pages)
                addPage (entry);
    }
}

void MainComponent::storeBookmarks()
{
    juce::Array<juce::var> folders;

    for (const auto& name : bookmarkFolders)
        folders.add (name);

    juce::Array<juce::var> pages;

    for (const auto& page : bookmarks)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("url", page.url);
        object->setProperty ("title", page.title);

        if (page.folder.isNotEmpty())
            object->setProperty ("folder", page.folder);

        pages.add (juce::var (object));
    }

    auto* root = new juce::DynamicObject();
    root->setProperty ("folders", juce::var (folders));
    root->setProperty ("pages", juce::var (pages));

    const auto file = bookmarkFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithText (juce::JSON::toString (juce::var (root)));
}

void MainComponent::publishBookmarks()
{
    if (bookmarkPop == nullptr)
        return;

    for (int i = bookmarkPop->getNumChildComponents(); --i >= 0;)
    {
        auto* panel = dynamic_cast<BookmarkPanel*> (bookmarkPop->getChildComponent (i));
        if (panel == nullptr)
            continue;

        std::vector<BookmarkPanel::Page> pages;
        pages.reserve (bookmarks.size());

        for (const auto& page : bookmarks)
            pages.push_back ({ page.title, page.url, page.folder });

        panel->setLibrary (std::move (pages), bookmarkFolders);
        return;
    }
}

void MainComponent::showAbout()
{
    if (aboutWindow != nullptr)
    {
        aboutWindow->toFront (true);
        return;
    }

    auto* panel = new AboutPanel();
    aboutWindow = std::make_unique<AboutWindow> (*this, panel, theme.get());
    aboutWindow->setVisible (true);

    if (auto* content = aboutWindow->getContentComponent())
        content->grabKeyboardFocus();
}

void MainComponent::closeAbout()
{
    if (aboutWindow == nullptr)
        return;

    aboutWindow->setLookAndFeel (nullptr);
    aboutWindow.reset();
}

void MainComponent::reportBug()
{
    const auto bugAddress = juce::String ("coconut-preset39@bravealias.com");
    juce::SystemClipboard::copyTextToClipboard (bugAddress);
    setStatus ("Copied email address: " + bugAddress);
}

void MainComponent::openLogs()
{
    const auto log = AppLog::file();

    if (! log.existsAsFile())
    {
        AppLog::folder().createDirectory();
        log.create();
    }

    log.revealToUser();
    setStatus ("Opened the Logs folder. Attach Web Sampler.log to a bug report.");
}

void MainComponent::checkForUpdate (bool announce)
{
    if (announce && updateBusy)
    {
        setStatus ("Downloading " + updateVersion + "...");
        return;
    }

    if (announce && updateChecking)
    {
        setStatus ("Checking for updates...");
        return;
    }

    if (announce)
    {
        updateChecking = true;
        setStatus ("Checking for updates...");
    }

    const auto current = juce::JUCEApplication::getInstance() != nullptr
                             ? juce::JUCEApplication::getInstance()->getApplicationVersion()
                             : juce::String (JUCE_APPLICATION_VERSION_STRING);
    auto life = updateLife;

    juce::Thread::launch ([life, current, announce, self = this]
    {
        const auto offer = findNewerRelease (current);
        auto* messages = juce::MessageManager::getInstanceWithoutCreating();

        if (messages == nullptr || messages->hasStopMessageBeenSent())
            return;

        juce::MessageManager::callAsync ([life, self, offer, announce]
        {
            if (life == nullptr || ! life->load() || self == nullptr)
                return;

            if (announce)
                self->updateChecking = false;

            if (offer.valid())
                self->offerUpdate (offer.version, offer.url);

            if (! announce)
                return;

            self->setStatus (offer.valid() ? "Update " + offer.version + " is ready"
                                           : "No newer build was found.");
        });
    });
}

void MainComponent::offerUpdate (const juce::String& version, const juce::String& fileUrl)
{
    if (! alive || updateBusy || version.isEmpty() || fileUrl.isEmpty())
        return;

    updateVersion = version;
    updateUrl = fileUrl;
    updateShown = true;
    updateLabel.setText ("Update " + version + " is ready", juce::dontSendNotification);
    updateLabel.setVisible (true);
    updateButton.setVisible (true);
    updateButton.setEnabled (true);
    resized();
}

void MainComponent::installUpdate()
{
    if (updateBusy || updateUrl.isEmpty())
        return;

   #if ! JUCE_WINDOWS
    juce::URL ("https://nokk.cc/software/web-sampler#download").launchInDefaultBrowser();
    setStatus ("The new build is on nokk.cc.");
    return;
   #endif

    updateBusy = true;
    updateButton.setEnabled (false);
    updateLabel.setText ("Downloading " + updateVersion + "...", juce::dontSendNotification);

    const auto fileUrl = updateUrl;
    const auto version = updateVersion;
    const auto destination = appDataFolder().getChildFile ("updates").getChildFile ("Web Sampler.exe");
    auto life = updateLife;

    juce::Thread::launch ([life, self = this, fileUrl, version, destination]
    {
        juce::String error;
        const auto ready = downloadReleaseExe (fileUrl, destination, error)
                        && stageWindowsUpdate (destination, error);
        auto* messages = juce::MessageManager::getInstanceWithoutCreating();

        if (messages == nullptr || messages->hasStopMessageBeenSent())
            return;

        juce::MessageManager::callAsync ([life, self, ready, error, version]
        {
            if (life == nullptr || ! life->load() || self == nullptr)
                return;

            if (! ready)
            {
                self->updateBusy = false;
                self->updateButton.setEnabled (true);
                self->updateLabel.setText ("Update " + version + " is ready", juce::dontSendNotification);
                self->setStatus (error.isNotEmpty() ? error : juce::String ("Could not download the update."));
                return;
            }

            self->setStatus ("Installing " + version + ". " + appTitle() + " will restart.");

            if (auto* app = juce::JUCEApplication::getInstance())
                app->systemRequestedQuit();
        });
    });
}

juce::String MainComponent::cleanFolderName (const juce::String& raw) const
{
    auto name = raw.trim()
                    .replaceCharacter ('\r', ' ')
                    .replaceCharacter ('\n', ' ')
                    .replaceCharacter ('\t', ' ');

    while (name.contains ("  "))
        name = name.replace ("  ", " ");

    return name.trim().substring (0, 60);
}

bool MainComponent::bookmarkFolderExists (const juce::String& name) const
{
    for (const auto& folder : bookmarkFolders)
        if (sameFolder (folder, name))
            return true;

    return false;
}

juce::String MainComponent::createBookmarkFolder (const juce::String& raw)
{
    const auto name = cleanFolderName (raw);

    if (name.isEmpty())
    {
        setStatus ("Type a folder name");
        return {};
    }

    if (bookmarkFolderExists (name))
    {
        setStatus ("That folder is already there");
        return {};
    }

    bookmarkFolders.insert (bookmarkFolders.begin(), name);
    storeBookmarks();
    setStatus ("Folder " + name);
    return name;
}

juce::String MainComponent::renameBookmarkFolder (const juce::String& from, const juce::String& raw)
{
    const auto name = cleanFolderName (raw);

    if (name.isEmpty())
    {
        setStatus ("Type a folder name");
        return {};
    }

    if (sameFolder (from, name))
        return name;

    if (bookmarkFolderExists (name))
    {
        setStatus ("That folder is already there");
        return {};
    }

    for (auto& folder : bookmarkFolders)
        if (sameFolder (folder, from))
            folder = name;

    for (auto& page : bookmarks)
        if (sameFolder (page.folder, from))
            page.folder = name;

    if (sameFolder (openBookmarkFolder, from))
        openBookmarkFolder = name;

    storeBookmarks();
    setStatus ("Renamed folder to " + name);
    return name;
}

void MainComponent::deleteBookmarkFolder (const juce::String& name)
{
    bookmarkFolders.erase (std::remove_if (bookmarkFolders.begin(), bookmarkFolders.end(),
                                           [&] (const juce::String& folder) { return sameFolder (folder, name); }),
                           bookmarkFolders.end());

    for (auto& page : bookmarks)
        if (sameFolder (page.folder, name))
            page.folder.clear();

    if (sameFolder (openBookmarkFolder, name))
        openBookmarkFolder.clear();

    storeBookmarks();
    setStatus ("Removed folder. Those pages are in the main list.");
}

void MainComponent::moveBookmark (const juce::String& url, const juce::String& folder)
{
    if (folder.isNotEmpty() && ! bookmarkFolderExists (folder))
        return;

    const auto key = bookmarkKey (url);

    for (auto& page : bookmarks)
    {
        if (bookmarkKey (page.url) != key)
            continue;

        page.folder = folder;
        storeBookmarks();
        setStatus (folder.isEmpty() ? "Moved to the main list" : "Moved to " + folder);
        return;
    }
}

void MainComponent::updateStar()
{
    const bool saved = pageIsSaved (currentPageUrl());
    const auto normal = loadIcon ("star.svg", juce::Colour (0xff9197a1), saved);
    const auto over = loadIcon ("star.svg", juce::Colour (0xffffffff), saved);

    if (normal != nullptr)
        starButton.setImages (normal.get(), over != nullptr ? over.get() : normal.get(), over.get());
}

void MainComponent::addBookmark (const juce::String& url, const juce::String& title)
{
    const auto key = bookmarkKey (url);
    const auto cleanTitle = title.trim().substring (0, 200);

    for (auto& page : bookmarks)
    {
        if (bookmarkKey (page.url) != key)
            continue;

        if (cleanTitle.isNotEmpty())
            page.title = cleanTitle;

        storeBookmarks();
        updateStar();
        publishBookmarks();
        setStatus ("Page already saved");
        return;
    }

    juce::String folder;

    if (bookmarkPop != nullptr && openBookmarkFolder.isNotEmpty() && bookmarkFolderExists (openBookmarkFolder))
        folder = openBookmarkFolder;

    bookmarks.insert (bookmarks.begin(), { url.substring (0, 2000), cleanTitle, folder });
    storeBookmarks();
    updateStar();
    publishBookmarks();
    setStatus (folder.isEmpty() ? "Saved page" : "Saved page in " + folder);
}

void MainComponent::removeBookmark (const juce::String& url)
{
    const auto key = bookmarkKey (url);
    bookmarks.erase (std::remove_if (bookmarks.begin(), bookmarks.end(),
                                     [&] (const PageLink& page) { return bookmarkKey (page.url) == key; }),
                     bookmarks.end());
    storeBookmarks();
    updateStar();
    publishBookmarks();
}

void MainComponent::saveOrForgetPage()
{
    const auto url = currentPageUrl();

    if (url.isEmpty())
    {
        setStatus ("Open a page to save it");
        return;
    }

    if (pageIsSaved (url))
    {
        removeBookmark (url);
        setStatus ("Removed saved page");
        return;
    }

    if (browser == nullptr)
    {
        addBookmark (url, {});
        return;
    }

    browser->evaluateJavascript ("JSON.stringify({u: location.href, t: document.title || ''})",
                                 [safe = juce::Component::SafePointer<MainComponent> (this), url] (const juce::WebBrowserComponent::EvaluationResult& result)
                                 {
                                     if (safe == nullptr || ! safe->alive)
                                         return;

                                     juce::String title;

                                     if (const auto* value = result.getResult())
                                     {
                                         const auto parsed = juce::JSON::parse (value->toString());

                                         if (auto* object = parsed.getDynamicObject())
                                             if (bookmarkKey (object->getProperty ("u").toString()) == bookmarkKey (url))
                                                 title = object->getProperty ("t").toString();
                                     }

                                     safe->addBookmark (url, title);
                                 });
}

void MainComponent::showBookmarks()
{
    openBookmarkFolder.clear();
    auto panel = std::make_unique<BookmarkPanel>();
    auto* listed = panel.get();
    listed->setLookAndFeel (theme.get());
    listed->onOpen = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& url)
    {
        if (safe == nullptr)
            return;

        safe->address.setText (url, juce::dontSendNotification);
        safe->address.showFromStart();
        safe->updateStar();
        safe->goToAddress();
    };
    listed->onRemove = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& url)
    {
        if (safe == nullptr)
            return;

        safe->removeBookmark (url);
        safe->setStatus ("Removed saved page");
    };
    listed->onCreateFolder = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& name)
    {
        return safe != nullptr ? safe->createBookmarkFolder (name) : juce::String();
    };
    listed->onRenameFolder = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& from, const juce::String& to)
    {
        return safe != nullptr ? safe->renameBookmarkFolder (from, to) : juce::String();
    };
    listed->onDeleteFolder = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& name)
    {
        if (safe != nullptr)
            safe->deleteBookmarkFolder (name);
    };
    listed->onMove = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& url, const juce::String& folder)
    {
        if (safe != nullptr)
            safe->moveBookmark (url, folder);
    };
    listed->onReport = [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->reportBug();
    };
    listed->onViewChanged = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& folder)
    {
        if (safe != nullptr)
            safe->openBookmarkFolder = folder;
    };
    listed->onChanged = [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        if (safe != nullptr)
            safe->publishBookmarks();
    };

    std::vector<BookmarkPanel::Page> pages;
    pages.reserve (bookmarks.size());

    for (const auto& page : bookmarks)
        pages.push_back ({ page.title, page.url, page.folder });

    listed->setLibrary (std::move (pages), bookmarkFolders);

    auto& box = juce::CallOutBox::launchAsynchronously (std::move (panel), menuButton.getScreenBounds(), nullptr);
    box.setLookAndFeel (theme.get());
    box.setArrowSize (8.0f);
    box.setDismissalMouseClicksAreAlwaysConsumed (true);
    bookmarkPop = &box;
}

void MainComponent::showFind()
{
    if (homeOpen)
        return;

    findOpen = true;
    findBox.setVisible (true);
    findPrev.setVisible (true);
    findNext.setVisible (true);
    findClose.setVisible (true);
    resized();
    findBox.grabKeyboardFocus();
    findBox.selectAll();
}

void MainComponent::hideFind()
{
    if (! findOpen)
        return;

    findOpen = false;
    findBox.setVisible (false);
    findPrev.setVisible (false);
    findNext.setVisible (false);
    findClose.setVisible (false);

    if (browser != nullptr)
        browser->evaluateJavascript ("try{var s=window.getSelection();if(s)s.removeAllRanges();}catch(e){}");

    resized();
}

void MainComponent::findOnPage (bool backwards)
{
    if (browser == nullptr)
        return;

    const auto text = findBox.getText();

    if (text.isEmpty())
    {
        setStatus ("Type something to find on the page.");
        return;
    }

    const auto script = "(function(){try{return !!window.find("
                      + juce::JSON::toString (juce::var (text), true)
                      + ",false,"
                      + juce::String (backwards ? "true" : "false")
                      + ",true,false,false,false);}catch(e){return false;}})()";

    browser->evaluateJavascript (script, [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::WebBrowserComponent::EvaluationResult& result)
    {
        if (safe == nullptr || ! safe->alive)
            return;

        auto found = false;

        if (const auto* value = result.getResult())
            found = value->isBool() ? static_cast<bool> (*value) : value->toString() == "true";

        safe->setStatus (found ? "Found on the page." : "No matches on this page.");
    });
}

void MainComponent::goToAddress (bool fetchMedia)
{
    auto text = address.getText().trim();

    if (text.isEmpty())
    {
        returnHome();
        return;
    }

    text = urlFromAddressText (text);

    hideHome();

    if (browser != nullptr)
        browser->goToURL (text);

    juce::ignoreUnused (fetchMedia);

    // Web samples whatever is playing. Direct downloads this address when it
    // is a video or audio link, instead of sampling it.
    if (directTake() && isFetchableLink (text))
        fetchLink (text);
}

void MainComponent::showClipPage (const juce::String& id)
{
    const int index = indexOf (id);

    if (index < 0)
        return;

    const auto url = clips[(size_t) index].pageUrl.trim();

    if (! url.startsWithIgnoreCase ("http://") && ! url.startsWithIgnoreCase ("https://"))
    {
        setStatus ("That clip has no page to show.");
        return;
    }

    if (browserHidden)
        setBrowserHidden (false);

    hideHome();
    address.setText (url, juce::dontSendNotification);

    // Only the page opens; Direct does not download it again.
    if (browser != nullptr)
        browser->goToURL (url);

    setStatus ("Showing the page for " + clips[(size_t) index].name + ".");
}

void MainComponent::showClipFile (const juce::String& id)
{
    const int index = indexOf (id);

    if (index < 0)
        return;

    const auto file = clips[(size_t) index].savedFile;

    if (! file.existsAsFile())
    {
        setStatus ("Save the clip first with Export > Single clip.");
        return;
    }

    file.revealToUser();
}

void MainComponent::downloadCurrentPage()
{
    if (! directTake())
    {
        setStatus ("Switch to Direct to download this page.");
        return;
    }

    const auto text = currentPageUrl();

    if (text.isEmpty())
    {
        setStatus ("Open a page to download.");
        return;
    }

    if (! isFetchableLink (text))
    {
        setStatus ("That page is not a link this can download.");
        return;
    }

    if (browser == nullptr)
    {
        fetchLink (text);
        return;
    }

    // The page knows its sound's description; ask before the fetch starts.
    browser->evaluateJavascript ("window.__bugDescription ? window.__bugDescription() : ''",
                                 [safe = juce::Component::SafePointer<MainComponent> (this), text] (juce::WebBrowserComponent::EvaluationResult result)
    {
        if (safe == nullptr)
            return;

        juce::String description;

        if (const auto* value = result.getResult(); value != nullptr && value->isString())
            description = value->toString();

        safe->fetchLink (text, description);
    });
}

bool MainComponent::directTake() const
{
    return takeModeBox.getSelectedId() == 2;
}

bool MainComponent::videoTake() const
{
    return takeKindBox.getSelectedId() == 2;
}

// A video download is saved in the format Export shows beside Video; Original (blank) keeps the link's.
juce::String MainComponent::videoFormat() const
{
    return videoFormatBox.getSelectedId() > 1 ? videoFormatBox.getText().toLowerCase() : juce::String();
}

void MainComponent::pushTakeMode()
{
    if (browser == nullptr)
        return;

    browser->evaluateJavascript (directTake()
                                     ? "window.__bugTakeMode='direct'; window.__bugDirectKey='';"
                                     : "window.__bugTakeMode='web';");
}

void MainComponent::fetchLink (const juce::String& text, const juce::String& pageDescription)
{
    if (! text.startsWithIgnoreCase ("http://") && ! text.startsWithIgnoreCase ("https://"))
        return;

    if (directPendingUrl == text)
        return;

    for (const auto& existing : clips)
        if (existing.id.startsWith ("fetch-") && existing.pageUrl == text && existing.status == "downloading")
            return;

    const bool video = videoTake();
    const auto container = video ? videoFormat() : juce::String();
    const auto id = "fetch-" + juce::Uuid().toString();
    directPendingUrl = text;

    if (! video)
    {
        Clip clip;
        clip.id = id;
        clip.name = "fetch";
        clip.pageUrl = text;
        clip.kind = "LINK";
        clip.status = "downloading";
        insertClip (0, std::move (clip));
        refresh();
        table.selectRow (0);
    }

    if (fetchInFlight == 0)
    {
        fetchFraction = -1.0;
        fetchShownPercent = -1;
    }

    ++fetchInFlight;
    setStatus (video ? "Downloading the video from that link." : "Fetching audio from that link.");
    updateWorkBar();

    const double limit = clipLengthLimit;
    const auto folder = video ? videoFolderFor (outputFolder) : outputFolder;
    const int cancelAt = grabCancelCount.load();
    downloads.addJob (new FnJob ([safe = juce::Component::SafePointer<MainComponent> (this), text, id, limit, video, container, folder, pageDescription, cancelAt]
    {
        const auto report = [safe] (juce::String message)
        {
            juce::MessageManager::callAsync ([safe, message]
            {
                if (safe != nullptr)
                    safe->setStatus (message);
            });
        };

        const auto progress = [safe, video] (double fraction)
        {
            juce::MessageManager::callAsync ([safe, video, fraction]
            {
                if (safe == nullptr || ! safe->alive || safe->fetchInFlight <= 0)
                    return;

                safe->noteFetchProgress (fraction);

                if (fraction < 0.0 || fraction > 1.0)
                {
                    if (safe->fetchShownPercent != -2)
                    {
                        safe->fetchShownPercent = -2;
                        safe->setStatus (video ? "Preparing the video." : "Preparing the audio.");
                    }

                    return;
                }

                const int points = juce::jlimit (0, 100, (int) (fraction * 100.0 + 0.0001));

                if (points == safe->fetchShownPercent)
                    return;

                safe->fetchShownPercent = points;
                safe->setStatus ((video ? "Downloading the video, " : "Fetching audio, ") + juce::String (points) + "%.");
            });
        };

        FetchOutput result;

        try
        {
            result = runLinkFetch (text, limit, video, container, folder, report, progress);
        }
        catch (...)
        {
            result.error = video ? "Could not download the video from that link"
                                 : "Could not fetch audio from that link";
        }

        juce::MessageManager::callAsync ([safe, id, text, result, video, pageDescription, cancelAt]
        {
            if (safe == nullptr)
                return;

            // Stop was pressed while it ran: the count was reset then, so nothing is undone here.
            if (grabCancelCount.load() != cancelAt)
            {
                safe->updateWorkBar();
                return;
            }

            if (safe->fetchInFlight > 0)
                --safe->fetchInFlight;

            safe->fetchFraction = -1.0;
            safe->fetchShownPercent = -1;

            if (! safe->alive)
            {
                safe->updateWorkBar();
                return;
            }

            if (safe->directPendingUrl == text)
                safe->directPendingUrl.clear();

            if (video)
            {
                safe->setStatus (result.error.isEmpty() && result.savedFile.existsAsFile()
                                     ? "Saved the video into " + result.savedFile.getParentDirectory().getFileName() + ": " + result.savedFile.getFileName()
                                     : (result.error.isNotEmpty() ? result.error : juce::String ("Could not download the video from that link")));
                safe->updateWorkBar();

                if (result.error.isEmpty() && result.savedFile.existsAsFile())
                    safe->importVideoFiles ({ result.savedFile });

                return;
            }

            if (result.error.isNotEmpty() || result.bytes.getSize() == 0)
            {
                if (const int index = safe->indexOf (id); index >= 0)
                {
                    safe->clips[(size_t) index].status = "fetch failed";
                    safe->refresh();
                }

                safe->setStatus (result.error.isNotEmpty() ? result.error : "Could not fetch audio from that link");
                safe->updateWorkBar();
                return;
            }

            Incoming meta;
            meta.id = id;
            meta.name = result.name;
            meta.pageUrl = text;
            meta.pageTitle = "Fetch";
            meta.format = "file";
            meta.description = result.description.isNotEmpty() ? result.description : pageDescription.trim();
            safe->finishDownload (meta, result.bytes, {});
        });
    }), true);
}

void MainComponent::goBack()
{
    if (browser != nullptr)
        browser->goBack();
}

void MainComponent::goForward()
{
    if (browser != nullptr)
        browser->goForward();
}

void MainComponent::reloadPage()
{
    if (homeOpen)
        return;

    if (browser != nullptr)
        browser->refresh();
}

void MainComponent::openSaveFolder()
{
    outputFolder.createDirectory();

    if (! outputFolder.startAsProcess())
        setStatus ("Could not open the save folder");
}

void MainComponent::chooseFolder()
{
    if (choosingFolder || choosingImport || choosingWork)
        return;

    choosingFolder = true;
    chooser = std::make_shared<juce::FileChooser> ("Choose a folder for clips", outputFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& dialog)
                          {
                              if (safe == nullptr)
                                  return;

                              safe->choosingFolder = false;
                              const auto chosen = dialog.getResult();
                              if (chosen == juce::File())
                                  return;

                              safe->outputFolder = chosen;
                              safe->outputFolder.createDirectory();
                              safe->savePath.setText (safe->outputFolder.getFullPathName(), juce::dontSendNotification);
                              storeSaveFolder (safe->outputFolder);
                              safe->setStatus ("Exporting clips to " + safe->outputFolder.getFullPathName());
                          });
}
