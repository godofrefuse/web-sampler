#include "FileTags.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace
{
constexpr size_t headScan = 256 * 1024;
constexpr size_t tailScan = 64 * 1024;

juce::String fold (juce::String text)
{
    text = text.toLowerCase();
    juce::String out;

    for (auto c = text.getCharPointer(); ! c.isEmpty();)
    {
        const auto ch = c.getAndAdvance();

        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r')
        {
            if (out.isNotEmpty() && ! out.endsWithChar (' '))
                out += ' ';

            continue;
        }

        out += ch;
    }

    return out.trim();
}

bool readable (const juce::String& text)
{
    if (text.isEmpty())
        return false;

    auto bad = 0;
    auto count = 0;

    for (auto c = text.getCharPointer(); ! c.isEmpty();)
    {
        const auto ch = c.getAndAdvance();
        ++count;

        if (ch == '\n' || ch == '\r' || ch == '\t')
            continue;

        if (ch < 32)
            ++bad;
    }

    return count > 0 && bad * 20 <= count;
}

juce::String tidy (juce::String text)
{
    text = text.replace ("\r\n", "\n").replace ("\r", "\n");
    juce::String out;
    auto blank = 0;

    for (auto c = text.getCharPointer(); ! c.isEmpty();)
    {
        auto ch = c.getAndAdvance();

        if (ch == 0)
            break;

        if (ch == '\n')
        {
            ++blank;

            if (blank <= 2)
                out += '\n';

            continue;
        }

        blank = 0;

        if (ch == '\t')
            ch = ' ';

        if (ch < 32)
            continue;

        out += ch;
    }

    while (out.endsWithChar ('\n') || out.endsWithChar (' '))
        out = out.dropLastCharacters (1);

    while (out.startsWithChar ('\n') || out.startsWithChar (' '))
        out = out.substring (1);

    if (out.length() > 2000)
        out = out.substring (0, 2000).trimEnd() + "...";

    return out;
}

juce::String fromLatin1 (const juce::uint8* data, size_t len)
{
    juce::String out;

    for (size_t i = 0; i < len; ++i)
    {
        if (data[i] == 0)
            break;

        out += juce::juce_wchar (data[i]);
    }

    return out;
}

juce::String fromUtf16 (const juce::uint8* data, size_t len, bool bigEndian)
{
    juce::String out;

    for (size_t i = 0; i + 1 < len; i += 2)
    {
        const auto hi = bigEndian ? data[i] : data[i + 1];
        const auto lo = bigEndian ? data[i + 1] : data[i];
        const auto ch = (juce::juce_wchar) ((hi << 8) | lo);

        if (ch == 0)
            break;

        out += ch;
    }

    return out;
}

size_t terminator (const juce::uint8* data, size_t len, juce::uint8 encoding)
{
    if (encoding == 1 || encoding == 2)
    {
        for (size_t i = 0; i + 1 < len; i += 2)
            if (data[i] == 0 && data[i + 1] == 0)
                return i;

        return len;
    }

    for (size_t i = 0; i < len; ++i)
        if (data[i] == 0)
            return i;

    return len;
}

juce::String decodeText (const juce::uint8* data, size_t len, juce::uint8 encoding)
{
    if (data == nullptr || len == 0)
        return {};

    if (encoding == 0)
        return fromLatin1 (data, len);

    if (encoding == 1)
    {
        auto big = true;

        if (len >= 2 && data[0] == 0xff && data[1] == 0xfe)
        {
            big = false;
            data += 2;
            len -= 2;
        }
        else if (len >= 2 && data[0] == 0xfe && data[1] == 0xff)
        {
            data += 2;
            len -= 2;
        }

        return fromUtf16 (data, len, big);
    }

    if (encoding == 2)
        return fromUtf16 (data, len, true);

    auto text = juce::String::fromUTF8 (reinterpret_cast<const char*> (data), (int) len);

    if (text.containsChar ((juce::juce_wchar) 0xfffd))
        return fromLatin1 (data, len);

    return text;
}

struct Field
{
    juce::String text;
    size_t used = 0;
};

Field readField (const juce::uint8* data, size_t len, juce::uint8 encoding)
{
    Field field;

    if (data == nullptr || len == 0)
        return field;

    const auto end = terminator (data, len, encoding);
    field.text = decodeText (data, end, encoding);
    field.used = end;

    if (encoding == 1 || encoding == 2)
    {
        if (field.used + 2 <= len)
            field.used += 2;
    }
    else if (field.used < len)
    {
        ++field.used;
    }

    return field;
}

uint32 be32 (const juce::uint8* p)
{
    return ((uint32) p[0] << 24) | ((uint32) p[1] << 16) | ((uint32) p[2] << 8) | (uint32) p[3];
}

uint32 le32 (const juce::uint8* p)
{
    return (uint32) p[0] | ((uint32) p[1] << 8) | ((uint32) p[2] << 16) | ((uint32) p[3] << 24);
}

uint32 synchsafe (const juce::uint8* p)
{
    return ((uint32) (p[0] & 0x7f) << 21)
         | ((uint32) (p[1] & 0x7f) << 14)
         | ((uint32) (p[2] & 0x7f) << 7)
         | (uint32) (p[3] & 0x7f);
}

std::vector<juce::uint8> deunsync (const juce::uint8* data, size_t len)
{
    std::vector<juce::uint8> out;
    out.reserve (len);

    for (size_t i = 0; i < len; ++i)
    {
        out.push_back (data[i]);

        if (data[i] == 0xff && i + 1 < len && data[i + 1] == 0x00)
            ++i;
    }

    return out;
}

const char* genreName (int id)
{
    static const char* names[] = {
        "Blues", "Classic Rock", "Country", "Dance", "Disco", "Funk", "Grunge", "Hip-Hop",
        "Jazz", "Metal", "New Age", "Oldies", "Other", "Pop", "R&B", "Rap",
        "Reggae", "Rock", "Techno", "Industrial", "Alternative", "Ska", "Death Metal", "Pranks",
        "Soundtrack", "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk", "Fusion", "Trance",
        "Classical", "Instrumental", "Acid", "House", "Game", "Sound Clip", "Gospel", "Noise",
        "AlternRock", "Bass", "Soul", "Punk", "Space", "Meditative", "Instrumental Pop", "Instrumental Rock",
        "Ethnic", "Gothic", "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance", "Dream",
        "Southern Rock", "Comedy", "Cult", "Gangsta", "Top 40", "Christian Rap", "Pop/Funk", "Jungle",
        "Native American", "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes", "Trailer", "Lo-Fi",
        "Tribal", "Acid Punk", "Acid Jazz", "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock",
        "Folk", "Folk-Rock", "National Folk", "Swing", "Fast Fusion", "Bebop", "Latin", "Revival",
        "Celtic", "Bluegrass", "Avantgarde", "Gothic Rock", "Progressive Rock", "Psychedelic Rock", "Symphonic Rock", "Slow Rock",
        "Big Band", "Chorus", "Easy Listening", "Acoustic", "Humour", "Speech", "Chanson", "Opera",
        "Chamber Music", "Sonata", "Symphony", "Booty Bass", "Primus", "Porn Groove", "Satire", "Slow Jam",
        "Club", "Tango", "Samba", "Folklore", "Ballad", "Power Ballad", "Rhythmic Soul", "Freestyle",
        "Duet", "Punk Rock", "Drum Solo", "A Cappella", "Euro-House", "Dance Hall", "Goa", "Drum & Bass",
        "Club-House", "Hardcore", "Terror", "Indie", "BritPop", nullptr, "Polsk Punk", "Beat",
        "Christian Gangsta Rap", "Heavy Metal", "Black Metal", "Crossover", "Contemporary Christian", "Christian Rock",
        "Merengue", "Salsa", "Thrash Metal", "Anime", "J-Pop", "Synthpop"
    };

    if (id < 0 || id >= (int) (sizeof (names) / sizeof (names[0])))
        return nullptr;

    return names[id];
}

juce::String genreText (juce::String raw)
{
    raw = tidy (raw);

    if (raw.startsWithChar ('('))
    {
        const auto close = raw.indexOfChar (')');

        if (close > 1)
        {
            const auto number = raw.substring (1, close);
            const auto rest = raw.substring (close + 1).trim();

            if (rest.isNotEmpty())
                return rest;

            if (number.containsOnly ("0123456789"))
                if (const auto* name = genreName (number.getIntValue()))
                    return name;
        }
    }

    if (raw.containsOnly ("0123456789"))
        if (const auto* name = genreName (raw.getIntValue()))
            return name;

    return raw;
}

bool junkKey (const juce::String& key)
{
    const auto text = key.toLowerCase();
    return text.contains ("replaygain")
        || text.contains ("itunes")
        || text.contains ("itun")
        || text.contains ("musicbrainz")
        || text.contains ("compatible_brand")
        || text.contains ("major_brand")
        || text.contains ("minor_version")
        || text.contains ("accuraterip");
}

bool boringDescription (const juce::String& text)
{
    const auto key = text.trim().toLowerCase();
    return key.isEmpty() || key == "comment" || key == "description" || key == "eng"
        || key == "und" || key == "xxx";
}

struct Label
{
    const char* name = nullptr;
    bool weak = false;
    bool genre = false;
};

Label labelFor (const juce::String& key)
{
    const auto text = key.trim().toLowerCase();

    if (text.isEmpty() || junkKey (text) || text == "metadatasource" || text.startsWith ("cue")
        || text.startsWith ("numcue") || text.startsWith ("acid") || text == "bwav time reference"
        || text == "tracktion loop info" || text == "tlen" || text == "tsiz" || text == "tflt"
        || text == "length")
        return {};

    auto named = [&text] (std::initializer_list<const char*> keys)
    {
        for (const auto* keyName : keys)
            if (text == keyName)
                return true;

        return false;
    };

    if (named ({ "title", "id3title", "tit2", "tt2", "inam", "songtitle", "name" }))
        return { "Title", false, false };

    if (named ({ "artist", "id3artist", "tpe1", "tp1", "iart", "author", "albumartist", "album artist", "tpe2", "tp2" }))
        return text == "albumartist" || text == "album artist" || text == "tpe2" || text == "tp2"
                   ? Label { "Album artist", false, false }
                   : Label { "Artist", false, false };

    if (named ({ "album", "id3album", "talb", "tal", "iprd" }))
        return { "Album", false, false };

    if (named ({ "track", "tracknumber", "id3tracknumber", "trck", "trk", "iprt", "part" }))
        return { "Track", false, false };

    if (named ({ "disc", "discnumber", "tpos", "tpa" }))
        return { "Disc", false, false };

    if (named ({ "year", "date", "id3date", "tyer", "tye", "tdrc", "icrd", "idit", "year" }))
        return { "Year", false, false };

    if (named ({ "genre", "id3genre", "tcon", "tco", "genr", "ignr", "isgn" }))
        return { "Genre", false, true };

    if (named ({ "composer", "tcom", "tcm", "imus", "composor" }))
        return { "Composer", false, false };

    if (named ({ "comment", "comments", "id3comment", "comm", "com", "cmnt", "icmt", "description", "notes", "anno", "annotation" }))
        return { "Comment", false, false };

    if (named ({ "copyright", "tcop", "tcr", "icop" }))
        return { "Copyright", false, false };

    if (named ({ "publisher", "tpub", "tpb", "torg", "organization", "label" }))
        return { "Publisher", false, false };

    if (named ({ "lyricist", "txt", "text" }))
        return { "Lyricist", false, false };

    if (named ({ "conductor", "tpe3", "tp3" }))
        return { "Conductor", false, false };

    if (named ({ "remixer", "tpe4", "tp4" }))
        return { "Remixer", false, false };

    if (named ({ "subtitle", "tit3", "tt3" }))
        return { "Subtitle", false, false };

    if (named ({ "grouping", "tit1", "tt1", "contentgroup" }))
        return { "Grouping", false, false };

    if (named ({ "language", "tlan", "tla", "lang", "ilng" }))
        return { "Language", false, false };

    if (named ({ "tsrc", "isrcid", "international standard recording code" }))
        return { "ISRC", false, false };

    if (text == "isrc")
        return { "ISRC", false, false };

    if (named ({ "bpm", "tbpm", "tempo" }))
        return { "BPM", false, false };

    if (named ({ "key", "tkey", "inkey", "initialkey" }))
        return { "Key", false, false };

    if (named ({ "lyrics", "unsyncedlyrics", "uslt" }))
        return { "Lyrics", false, false };

    if (named ({ "catalog", "catalognumber", "barcode" }))
        return { "Catalog", false, false };

    if (named ({ "engineer", "ieng" }))
        return { "Engineer", false, false };

    if (named ({ "writer", "iwri" }))
        return { "Writer", false, false };

    if (named ({ "subject", "isbj" }))
        return { "Subject", false, false };

    if (named ({ "keywords", "ikey" }))
        return { "Keywords", false, false };

    if (named ({ "encoder", "encodedby", "encoded_by", "tenc", "ten", "isft", "code", "tsse", "tss", "software", "tool", "bwav coding history" }))
        return { "Encoder", true, false };

    if (named ({ "bwav description" }))
        return { "Description", false, false };

    if (named ({ "bwav originator", "originator" }))
        return { "Originator", false, false };

    if (named ({ "bwav origination date" }))
        return { "Date", false, false };

    if (named ({ "producer", "ipro" }))
        return { "Producer", false, false };

    if (named ({ "link", "url", "website", "woar", "wxxx" }))
        return { "Link", false, false };

    return {};
}

bool allowsMany (const juce::String& label)
{
    return label == "Comment" || label == "Lyrics" || label == "Link" || label == "Description";
}

void addTag (std::vector<FileTag>& tags, const juce::String& key, juce::String value, bool fillOnly)
{
    const auto label = labelFor (key);

    if (label.name == nullptr)
        return;

    if (label.genre)
        value = genreText (value);
    else
        value = tidy (value);

    if (! readable (value))
        return;

    const auto name = juce::String (label.name);

    for (const auto& tag : tags)
    {
        if (! tag.label.equalsIgnoreCase (name))
            continue;

        if (fillOnly || tag.value == value || ! allowsMany (name))
            return;
    }

    tags.push_back ({ name, value });
}

void addPlain (std::vector<FileTag>& tags, juce::String label, juce::String value)
{
    label = tidy (label);
    value = tidy (value);

    if (label.isEmpty() || label.length() > 48 || ! readable (label) || ! readable (value))
        return;

    if (junkKey (label))
        return;

    for (const auto& tag : tags)
        if (tag.label.equalsIgnoreCase (label) && (tag.value == value || ! allowsMany (label)))
            return;

    tags.push_back ({ label, value });
}

bool frameId (const juce::uint8* data, int count)
{
    for (int i = 0; i < count; ++i)
        if (! juce::CharacterFunctions::isDigit ((juce::juce_wchar) data[i])
            && (data[i] < 'A' || data[i] > 'Z'))
            return false;

    return true;
}

bool id3Header (const juce::uint8* data, size_t available)
{
    if (available < 10 || data[0] != 'I' || data[1] != 'D' || data[2] != '3')
        return false;

    const int major = data[3];
    const int minor = data[4];

    if ((major != 2 && major != 3 && major != 4) || minor > 15)
        return false;

    const auto flags = data[5];

    if (major == 4)
    {
        if ((flags & 0x0f) != 0)
            return false;
    }
    else if ((flags & 0x1f) != 0)
    {
        return false;
    }

    if ((data[6] | data[7] | data[8] | data[9]) & 0x80)
        return false;

    const auto tagSize = synchsafe (data + 6);
    return tagSize >= 6 && tagSize <= 16 * 1024 * 1024;
}

void parseFrames (std::vector<FileTag>& tags, const juce::uint8* body, size_t size, int major, bool unsync)
{
    const auto header = major == 2 ? 6 : 10;
    size_t i = 0;
    auto frames = 0;

    while (i + (size_t) header <= size && frames < 80)
    {
        if (body[i] == 0)
            break;

        const auto idBytes = major == 2 ? 3 : 4;

        if (! frameId (body + i, idBytes))
            break;

        uint32 frameSize = 0;

        if (major == 2)
            frameSize = ((uint32) body[i + 3] << 16) | ((uint32) body[i + 4] << 8) | (uint32) body[i + 5];
        else if (major == 4)
            frameSize = synchsafe (body + i + 4);
        else
            frameSize = be32 (body + i + 4);

        if (frameSize == 0 || i + header + (size_t) frameSize > size)
            break;

        const auto* data = body + i + header;
        auto len = (size_t) frameSize;
        auto compressed = false;
        auto encrypted = false;
        auto grouping = false;
        auto indicator = false;
        auto frameUnsync = unsync;

        if (major >= 3)
        {
            const auto format = body[i + 9];

            if (major == 4)
            {
                grouping = (format & 0x40) != 0;
                compressed = (format & 0x08) != 0;
                encrypted = (format & 0x04) != 0;
                frameUnsync = (format & 0x02) != 0;
                indicator = (format & 0x01) != 0;
            }
            else
            {
                compressed = (format & 0x80) != 0;
                encrypted = (format & 0x40) != 0;
                grouping = (format & 0x20) != 0;
            }
        }

        i += header + (size_t) frameSize;
        ++frames;

        if (compressed || encrypted)
            continue;

        std::vector<juce::uint8> owned;

        if (frameUnsync)
        {
            owned = deunsync (data, len);
            data = owned.data();
            len = owned.size();
        }

        if (grouping && len > 0)
        {
            ++data;
            --len;
        }

        if (indicator && len >= 4)
        {
            data += 4;
            len -= 4;
        }

        if (len == 0)
            continue;

        const auto id = juce::String::fromUTF8 (reinterpret_cast<const char*> (body + (i - header - frameSize)), idBytes);
        const auto kind = id.substring (0, 1);
        const bool text = kind == "T" && id != "TXXX" && id != "TXX";
        const bool userText = id == "TXXX" || id == "TXX";
        const bool comment = id == "COMM" || id == "COM";
        const bool lyrics = id == "USLT" || id == "ULT";
        const bool userUrl = id == "WXXX" || id == "WXX";
        const bool url = kind == "W" && ! userUrl;

        if (text)
        {
            if (len < 2)
                continue;

            auto value = readField (data + 1, len - 1, data[0]).text;

            if (id == "TCON" || id == "TCO")
                value = genreText (value);

            addTag (tags, id, value, false);
            continue;
        }

        if (userText || comment || lyrics || userUrl)
        {
            if (len < 2)
                continue;

            const auto encoding = data[0];
            size_t at = 1;

            if ((comment || lyrics) && at + 3 <= len)
                at += 3;

            const auto description = readField (data + at, len - at, encoding);
            at += description.used;

            juce::String value;

            if (at < len)
                value = userUrl ? fromLatin1 (data + at, len - at)
                                : readField (data + at, len - at, encoding).text;

            if (junkKey (description.text))
                continue;

            if (lyrics)
                addTag (tags, "lyrics", value, false);
            else if (userUrl)
                addTag (tags, "link", value, false);
            else if (comment || boringDescription (description.text))
                addTag (tags, "comment", value, false);
            else if (labelFor (description.text).name != nullptr)
                addTag (tags, description.text, value, false);
            else
                addPlain (tags, description.text, value);

            continue;
        }

        if (url)
            addTag (tags, "link", fromLatin1 (data, len), false);
    }
}

bool parseId3At (std::vector<FileTag>& tags, const juce::uint8* data, size_t available)
{
    if (! id3Header (data, available))
        return false;

    const int major = data[3];
    const auto flags = data[5];

    if (major == 2 && (flags & 0x40) != 0)
        return false;

    auto body = data + 10;
    auto bodySize = (size_t) synchsafe (data + 6);

    if (bodySize > available - 10)
        bodySize = available - 10;

    size_t skip = 0;

    if ((flags & 0x40) != 0 && bodySize >= 4)
    {
        uint32 extra = 0;

        if (major == 4)
            extra = synchsafe (body);
        else
            extra = 4u + be32 (body);

        if (extra > bodySize)
            return false;

        skip = extra;
    }

    const auto before = tags.size();
    parseFrames (tags, body + skip, bodySize - skip, major, major < 4 && (flags & 0x80) != 0);
    return tags.size() > before;
}

void parseId3v1 (std::vector<FileTag>& tags, const juce::uint8* data, size_t size)
{
    if (size < 128)
        return;

    const auto* tag = data + size - 128;

    if (tag[0] != 'T' || tag[1] != 'A' || tag[2] != 'G')
        return;

    addTag (tags, "title", fromLatin1 (tag + 3, 30), true);
    addTag (tags, "artist", fromLatin1 (tag + 33, 30), true);
    addTag (tags, "album", fromLatin1 (tag + 63, 30), true);
    addTag (tags, "year", fromLatin1 (tag + 93, 4), true);

    if (tag[125] == 0 && tag[126] != 0)
    {
        addTag (tags, "comment", fromLatin1 (tag + 97, 28), true);
        addTag (tags, "track", juce::String ((int) tag[126]), true);
    }
    else
    {
        addTag (tags, "comment", fromLatin1 (tag + 97, 30), true);
    }

    if (tag[127] != 255)
        if (const auto* name = genreName (tag[127]))
            addTag (tags, "genre", name, true);
}

void scanId3 (std::vector<FileTag>& tags, const juce::uint8* data, size_t size, bool tailToo)
{
    if (data == nullptr || size < 10)
        return;

    auto found = false;
    const auto headEnd = juce::jmin (size, headScan);

    for (size_t i = 0; i + 10 < headEnd; ++i)
    {
        if (data[i] != 'I')
            continue;

        if (parseId3At (tags, data + i, size - i))
        {
            found = true;
            break;
        }
    }

    if (! found && tailToo && size > tailScan)
    {
        const auto start = size - tailScan;

        for (size_t i = start; i + 10 < size; ++i)
            if (data[i] == 'I' && parseId3At (tags, data + i, size - i))
                break;
    }

    if (tailToo)
        parseId3v1 (tags, data, size);
}

void parseVorbisComments (std::vector<FileTag>& tags, const juce::uint8* data, size_t size)
{
    auto need = [&] (size_t at, size_t count) { return at + count <= size; };
    size_t at = 0;
    uint32 vendor = 0;

    if (! need (0, 4))
        return;

    vendor = le32 (data);
    at = 4;

    if (! need (at, vendor))
        return;

    at += vendor;

    if (! need (at, 4))
        return;

    const auto count = le32 (data + at);
    at += 4;

    if (count > 256)
        return;

    for (uint32 i = 0; i < count; ++i)
    {
        if (! need (at, 4))
            return;

        const auto len = le32 (data + at);
        at += 4;

        if (len > 1024 * 1024 || ! need (at, len))
            return;

        const auto line = juce::String::fromUTF8 (reinterpret_cast<const char*> (data + at), (int) len);
        at += len;
        const auto split = line.indexOfChar ('=');

        if (split <= 0)
            continue;

        addTag (tags, line.substring (0, split), line.substring (split + 1), true);
    }
}

void parseFlac (std::vector<FileTag>& tags, const juce::uint8* data, size_t size)
{
    auto start = (size_t) 0;

    for (size_t i = 0; i + 4 < juce::jmin (size, (size_t) 65536); ++i)
    {
        if (data[i] == 'f' && data[i + 1] == 'L' && data[i + 2] == 'a' && data[i + 3] == 'C')
        {
            start = i + 4;
            break;
        }
    }

    if (start == 0)
        return;

    for (auto blocks = 0; blocks < 16 && start + 4 <= size; ++blocks)
    {
        const auto header = data[start];
        const auto type = header & 0x7f;
        const auto len = ((size_t) data[start + 1] << 16) | ((size_t) data[start + 2] << 8) | (size_t) data[start + 3];
        start += 4;

        if (start + len > size)
            break;

        if (type == 4)
            parseVorbisComments (tags, data + start, len);

        if ((header & 0x80) != 0 || type == 127)
            break;

        start += len;
    }
}

void parseOgg (std::vector<FileTag>& tags, const juce::uint8* data, size_t size)
{
    size_t pos = 0;

    for (size_t i = 0; i + 4 < juce::jmin (size, (size_t) 65536); ++i)
    {
        if (std::memcmp (data + i, "OggS", 4) == 0)
        {
            pos = i;
            break;
        }
    }

    if (pos == 0 && (size < 4 || std::memcmp (data, "OggS", 4) != 0))
        return;

    std::vector<juce::uint8> packet;
    auto packets = 0;

    while (pos + 27 <= size && packets < 4)
    {
        if (std::memcmp (data + pos, "OggS", 4) != 0)
            break;

        const int segments = data[pos + 26];

        if (pos + 27 + (size_t) segments > size)
            break;

        const auto* table = data + pos + 27;
        auto body = pos + 27 + (size_t) segments;

        for (int s = 0; s < segments; ++s)
        {
            const auto len = (size_t) table[s];

            if (body + len > size || packet.size() > 512 * 1024)
                return;

            packet.insert (packet.end(), data + body, data + body + len);
            body += len;

            if (len < 255)
            {
                size_t commentAt = 0;

                if (packet.size() >= 7 && packet[0] == 3 && std::memcmp (packet.data() + 1, "vorbis", 6) == 0)
                    commentAt = 7;
                else if (packet.size() >= 8 && std::memcmp (packet.data(), "OpusTags", 8) == 0)
                    commentAt = 8;

                if (commentAt > 0)
                {
                    parseVorbisComments (tags, packet.data() + commentAt, packet.size() - commentAt);
                    return;
                }

                packet.clear();
                ++packets;
            }
        }

        pos = body;
    }
}

void parseInfoText (std::vector<FileTag>& tags, const juce::uint8* data, size_t size, const juce::String& key)
{
    auto end = size;

    while (end > 0 && (data[end - 1] == 0 || data[end - 1] == ' '))
        --end;

    if (end == 0)
        return;

    auto text = juce::String::fromUTF8 (reinterpret_cast<const char*> (data), (int) end);

    if (text.containsChar ((juce::juce_wchar) 0xfffd))
        text = fromLatin1 (data, end);

    addTag (tags, key, text, true);
}

void parseWavInfo (std::vector<FileTag>& tags, const juce::uint8* data, size_t size)
{
    if (size < 12)
        return;

    const auto riff = std::memcmp (data, "RIFF", 4) == 0 || std::memcmp (data, "RF64", 4) == 0;
    const auto form = std::memcmp (data, "FORM", 4) == 0;

    if (! riff && ! form)
        return;

    size_t pos = 12;

    while (pos + 8 <= size)
    {
        char id[5] = {};
        std::memcpy (id, data + pos, 4);
        const auto chunk = form ? (size_t) be32 (data + pos + 4) : (size_t) le32 (data + pos + 4);
        pos += 8;

        if (chunk > 64 * 1024 * 1024 || pos + chunk > size)
            break;

        if (riff && std::memcmp (id, "LIST", 4) == 0 && chunk >= 4 && std::memcmp (data + pos, "INFO", 4) == 0)
        {
            auto at = pos + 4;
            const auto end = pos + chunk;

            while (at + 8 <= end)
            {
                char sub[5] = {};
                std::memcpy (sub, data + at, 4);
                const auto subSize = (size_t) le32 (data + at + 4);
                at += 8;

                if (at + subSize > end)
                    break;

                parseInfoText (tags, data + at, subSize, sub);
                at += subSize + (subSize & 1);
            }
        }
        else if (form && (std::memcmp (id, "NAME", 4) == 0 || std::memcmp (id, "AUTH", 4) == 0
                          || std::memcmp (id, "(c) ", 4) == 0 || std::memcmp (id, "ANNO", 4) == 0))
        {
            const auto key = std::memcmp (id, "NAME", 4) == 0 ? "title"
                           : std::memcmp (id, "AUTH", 4) == 0 ? "artist"
                           : std::memcmp (id, "(c) ", 4) == 0 ? "copyright"
                                                              : "comment";
            parseInfoText (tags, data + pos, chunk, key);
        }

        pos += chunk + (form ? (chunk & 1) : (chunk & 1));
    }
}

void takeReader (std::vector<FileTag>& tags, const juce::StringPairArray* meta)
{
    if (meta == nullptr)
        return;

    const auto& keys = meta->getAllKeys();
    const auto& values = meta->getAllValues();

    for (int i = 0; i < keys.size(); ++i)
        addTag (tags, keys[i], values[i], true);
}

int tagRank (const juce::String& label)
{
    if (label == "Title") return 0;
    if (label == "Artist") return 1;
    if (label == "Album artist") return 2;
    if (label == "Album") return 3;
    if (label == "Track") return 4;
    if (label == "Disc") return 5;
    if (label == "Year" || label == "Date") return 6;
    if (label == "Genre") return 7;
    if (label == "Composer") return 8;
    if (label == "Comment" || label == "Description") return 9;
    if (label == "Lyrics") return 40;
    return 20;
}

bool weakLabel (const juce::String& label)
{
    return label == "Encoder";
}

std::vector<FileTag> finishTags (std::vector<FileTag> tags, const juce::String& displayName)
{
    const auto name = fold (displayName);
    std::vector<FileTag> kept;
    kept.reserve (tags.size());

    for (auto& tag : tags)
    {
        if (! readable (tag.value))
            continue;

        if (! name.isEmpty() && (tag.label == "Title" || tag.label == "Comment") && fold (tag.value) == name)
            continue;

        kept.push_back (std::move (tag));
    }

    auto strong = false;

    for (const auto& tag : kept)
        if (! weakLabel (tag.label))
            strong = true;

    if (! strong)
        return {};

    kept.erase (std::remove_if (kept.begin(), kept.end(), [] (const FileTag& tag)
    {
        return weakLabel (tag.label);
    }), kept.end());

    std::stable_sort (kept.begin(), kept.end(), [] (const FileTag& a, const FileTag& b)
    {
        return tagRank (a.label) < tagRank (b.label);
    });

    if (kept.size() > 40)
        kept.resize (40);

    return kept;
}

std::vector<FileTag> collect (const juce::uint8* data, size_t size, bool complete,
                              const juce::StringPairArray* readerMeta,
                              const juce::String& displayName)
{
    std::vector<FileTag> tags;

    if (data != nullptr && size > 0)
    {
        scanId3 (tags, data, size, complete);
        parseFlac (tags, data, size);
        parseOgg (tags, data, size);
        parseWavInfo (tags, data, size);
    }

    takeReader (tags, readerMeta);
    return finishTags (std::move (tags), displayName);
}
} // namespace

std::vector<FileTag> readFileTags (const void* data, size_t size,
                                   const juce::StringPairArray* readerMeta,
                                   const juce::String& displayName)
{
    return collect (static_cast<const juce::uint8*> (data), size, true, readerMeta, displayName);
}

std::vector<FileTag> readFileTags (const juce::File& file,
                                   const juce::StringPairArray& readerMeta,
                                   const juce::String& displayName)
{
    const auto size = file.getSize();

    if (size <= 0)
        return finishTags ({}, displayName);

    if (size <= (juce::int64) (1024 * 1024))
    {
        juce::MemoryBlock bytes;

        if (! file.loadFileAsData (bytes))
            return collect (nullptr, 0, false, &readerMeta, displayName);

        return readFileTags (bytes.getData(), bytes.getSize(), &readerMeta, displayName);
    }

    juce::FileInputStream in (file);

    if (! in.openedOk())
        return collect (nullptr, 0, false, &readerMeta, displayName);

    juce::MemoryBlock head (headScan);
    const auto headRead = (size_t) in.read (head.getData(), (int) headScan);
    auto tags = collect (static_cast<const juce::uint8*> (head.getData()), headRead, false, &readerMeta, displayName);

    if (size > (juce::int64) tailScan)
    {
        juce::MemoryBlock tail (tailScan);
        in.setPosition (size - (juce::int64) tailScan);
        const auto tailRead = (size_t) in.read (tail.getData(), (int) tailScan);
        std::vector<FileTag> extra;
        scanId3 (extra, static_cast<const juce::uint8*> (tail.getData()), tailRead, true);

        for (const auto& tag : extra)
        {
            if (labelFor (tag.label).name != nullptr)
                addTag (tags, tag.label, tag.value, true);
            else
                addPlain (tags, tag.label, tag.value);
        }

        tags = finishTags (std::move (tags), displayName);
    }

    return tags;
}

juce::var fileTagsToVar (const std::vector<FileTag>& tags)
{
    juce::Array<juce::var> items;

    for (const auto& tag : tags)
    {
        if (tag.label.isEmpty() || tag.value.isEmpty())
            continue;

        auto* item = new juce::DynamicObject();
        item->setProperty ("label", tag.label);
        item->setProperty ("value", tag.value);
        items.add (juce::var (item));
    }

    return juce::var (items);
}

std::vector<FileTag> fileTagsFromVar (const juce::var& stored)
{
    std::vector<FileTag> tags;

    if (! stored.isArray())
        return tags;

    for (const auto& item : *stored.getArray())
    {
        auto* object = item.getDynamicObject();

        if (object == nullptr)
            continue;

        FileTag tag;
        tag.label = object->getProperty ("label").toString().trim();
        tag.value = object->getProperty ("value").toString().trim();

        if (tag.label.isNotEmpty() && tag.value.isNotEmpty())
            tags.push_back (std::move (tag));
    }

    return tags;
}
