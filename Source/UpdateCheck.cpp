#include "UpdateCheck.h"
#include "AppName.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace
{
// The site is nokk.cc; j-n4.com, where it was, answers until it has moved. The first that
// answers is used, and a download is taken from either.
const char* const siteHosts[] = { "nokk.cc", "j-n4.com" };
// The exe as it is named now, and as it was; an update replaces any of them.
const char* const releaseAssets[] = { "Web Sampler.exe", "NOKK.exe", "Chameleon Studio.exe", "Chame1e0n.exe" };
// Downloads are named Web-Sampler-<version>; 1.1.16 and 1.1.17 were NOKK-<version>. Every name is taken.
const char* const downloadPrefixes[] = { "Web-Sampler-", "NOKK-", "Chameleon-Studio-" };

bool isReleaseAsset (const juce::String& name)
{
    for (const auto* each : releaseAssets)
        if (name.equalsIgnoreCase (each))
            return true;

    return false;
}

struct AppVersion
{
    int part[4] = {};
};

juce::String unquote (juce::String line)
{
    line = line.trim();

    if (line.length() >= 2 && line.startsWithChar ('"') && line.endsWithChar ('"'))
        line = line.substring (1, line.length() - 1).replace ("\\\"", "\"").replace ("\\\\", "\\");

    return line.trim();
}

bool safeReleaseTag (const juce::String& tag)
{
    if (tag.isEmpty() || tag.length() > 32)
        return false;

    auto body = tag;

    if (body[0] == 'v' || body[0] == 'V')
        body = body.substring (1);

    const auto pieces = juce::StringArray::fromTokens (body, ".", "");

    if (pieces.size() < 2 || pieces.size() > 4)
        return false;

    for (const auto& piece : pieces)
        if (piece.isEmpty() || ! piece.containsOnly ("0123456789"))
            return false;

    return true;
}

AppVersion parseAppVersion (juce::String text)
{
    text = unquote (text);

    if (text.startsWithChar ('v') || text.startsWithChar ('V'))
        text = text.substring (1);

    AppVersion version;
    const auto pieces = juce::StringArray::fromTokens (text, ".", "");

    if (pieces.isEmpty() || pieces.size() > 4)
        return {};

    for (int i = 0; i < pieces.size(); ++i)
    {
        const auto piece = pieces[i].trim();

        if (piece.isEmpty() || ! piece.containsOnly ("0123456789"))
            return {};

        version.part[i] = piece.getIntValue();
    }

    return version;
}

juce::String versionText (AppVersion version)
{
    return juce::String (version.part[0]) + "."
         + juce::String (version.part[1]) + "."
         + juce::String (version.part[2]) + "."
         + juce::String (version.part[3]);
}

bool isNewerVersion (AppVersion candidate, AppVersion current)
{
    for (int i = 0; i < 4; ++i)
        if (candidate.part[i] != current.part[i])
            return candidate.part[i] > current.part[i];

    return false;
}

juce::String absoluteDownloadUrl (juce::String path, const char* host)
{
    path = path.trim();

    if (path.startsWithIgnoreCase ("https://"))
        return path;

    if (path.startsWithChar ('/'))
        return "https://" + juce::String (host) + path;

    return {};
}

bool acceptedDownloadUrl (const juce::String& url, const juce::String& version, const juce::String& suffix)
{
    const auto parsed = juce::URL (url);

    if (! parsed.getScheme().equalsIgnoreCase ("https"))
        return false;

    const auto host = parsed.getDomain().toLowerCase();

    bool known = false;

    for (const auto* site : siteHosts)
        known = known || host == site || host == "www." + juce::String (site);

    if (! known)
        return false;

    if (parsed.getQueryString().isNotEmpty())
        return false;

    auto path = parsed.getSubPath();

    if (path.startsWithChar ('/'))
        path = path.substring (1);

    for (const auto* prefix : downloadPrefixes)
        if (path.equalsIgnoreCase ("downloads/" + juce::String (prefix) + version + suffix))
            return true;

    return false;
}

juce::String fileNameFromUrl (const juce::String& url)
{
    auto path = juce::URL (url).getSubPath();

    if (path.endsWithChar ('/'))
        path = path.dropLastCharacters (1);

    return path.fromLastOccurrenceOf ("/", false, false);
}

bool windowsDownloadUrl (const juce::String& fileUrl)
{
    const auto name = fileNameFromUrl (fileUrl);

    for (const auto* prefix : downloadPrefixes)
    {
        if (! name.startsWith (prefix) || ! name.endsWith ("-windows.exe"))
            continue;

        const auto version = name.fromFirstOccurrenceOf (prefix, false, false)
                                 .upToLastOccurrenceOf ("-windows.exe", false, false);
        return acceptedDownloadUrl (fileUrl, version, "-windows.exe");
    }

    return false;
}

bool looksLikeExe (const juce::File& file)
{
    if (! file.existsAsFile() || file.getSize() < 1000000)
        return false;

    juce::FileInputStream input (file);
    char magic[2] = {};
    return input.openedOk() && input.read (magic, 2) == 2 && magic[0] == 'M' && magic[1] == 'Z';
}
} // namespace

UpdateOffer findNewerRelease (const juce::String& currentVersion)
{
    juce::var parsed;
    const char* host = nullptr;

    for (const auto* site : siteHosts)
    {
        int status = 0;
        auto stream = juce::URL ("https://" + juce::String (site) + "/downloads/latest.json")
                          .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                  .withConnectionTimeoutMs (8000)
                                                  .withNumRedirectsToFollow (4)
                                                  .withStatusCode (&status)
                                                  .withExtraHeaders ("User-Agent: Web-Sampler\r\n"
                                                                      "Accept: application/json\r\n"));

        if (stream == nullptr || status != 200)
            continue;

        parsed = juce::JSON::parse (stream->readEntireStreamAsString());

        if (parsed.getDynamicObject() != nullptr)
        {
            host = site;
            break;
        }
    }

    auto* object = parsed.getDynamicObject();

    if (object == nullptr)
        return {};

    const auto version = object->getProperty ("version").toString().trim();

    if (! safeReleaseTag (version))
        return {};

    const auto remote = parseAppVersion (version);
    const auto local = parseAppVersion (currentVersion);

    if (! isNewerVersion (remote, local))
        return {};

   #if JUCE_WINDOWS
    const auto suffix = juce::String ("-windows.exe");
    const auto relative = object->getProperty ("windows").toString();
   #elif JUCE_MAC
    const auto suffix = juce::String ("-macos.zip");
    const auto relative = object->getProperty ("mac").toString();
   #else
    const auto suffix = juce::String ("-linux.tar.gz");
    const auto relative = object->getProperty ("linux").toString();
   #endif

    const auto url = absoluteDownloadUrl (relative, host);

    if (! acceptedDownloadUrl (url, version, suffix))
        return {};

    UpdateOffer offer;
    offer.version = versionText (remote);
    offer.url = url;
    return offer;
}

bool downloadReleaseExe (const juce::String& fileUrl, const juce::File& destination, juce::String& error)
{
    error = {};

    if (! isReleaseAsset (destination.getFileName()) || ! windowsDownloadUrl (fileUrl))
    {
        error = "Could not download the update.";
        return false;
    }

    destination.getParentDirectory().createDirectory();

    int status = 0;
    auto stream = juce::URL (fileUrl)
                      .createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                              .withConnectionTimeoutMs (30000)
                                              .withNumRedirectsToFollow (4)
                                              .withStatusCode (&status)
                                              .withExtraHeaders ("User-Agent: Web-Sampler\r\n"));

    if (stream == nullptr || status != 200)
    {
        error = "Could not download the update.";
        return false;
    }

    juce::TemporaryFile temp (destination);
    {
        juce::FileOutputStream out (temp.getFile());

        if (! out.openedOk() || out.writeFromInputStream (*stream, 80 * 1024 * 1024) < 1000000 || ! out.getStatus().wasOk())
        {
            error = "Could not download the update.";
            return false;
        }
    }

    if (! temp.overwriteTargetFileWithTemporary() || ! looksLikeExe (destination))
    {
        destination.deleteFile();
        error = "Could not download the update.";
        return false;
    }

    return true;
}

bool stageWindowsUpdate (const juce::File& downloaded, juce::String& error)
{
    error = {};

   #if ! JUCE_WINDOWS
    juce::ignoreUnused (downloaded);
    error = "Installing the update from inside the app is set up on Windows.";
    return false;
   #else
    if (! looksLikeExe (downloaded))
    {
        error = "Could not download the update.";
        return false;
    }

    const auto running = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

    if (! isReleaseAsset (running.getFileName()))
    {
        error = "Could not replace this copy of " + appTitle() + ".";
        return false;
    }

    if (running.getFullPathName().equalsIgnoreCase (downloaded.getFullPathName()))
    {
        error = "Could not replace this copy of " + appTitle() + ".";
        return false;
    }

    const auto script = downloaded.getSiblingFile ("apply-update.ps1");
    const auto scriptText = juce::String (R"PS(param(
    [Parameter(Mandatory = $true)][int]$ProcessId,
    [Parameter(Mandatory = $true)][string]$Source,
    [Parameter(Mandatory = $true)][string]$Destination,
    [Parameter(Mandatory = $true)][string]$WorkDir
)
$ErrorActionPreference = 'Stop'
$deadline = (Get-Date).AddSeconds(40)
while (Get-Process -Id $ProcessId -ErrorAction SilentlyContinue) {
    if ((Get-Date) -gt $deadline) { break }
    Start-Sleep -Milliseconds 200
}
Start-Sleep -Milliseconds 400
$copied = $false
for ($attempt = 0; $attempt -lt 40; $attempt++) {
    try {
        Copy-Item -LiteralPath $Source -Destination $Destination -Force -ErrorAction Stop
        $copied = $true
        break
    } catch {
        Start-Sleep -Milliseconds 250
    }
}
if (-not $copied) { exit 1 }
Remove-Item -LiteralPath $Source -Force -ErrorAction SilentlyContinue
Start-Process -FilePath $Destination -WorkingDirectory $WorkDir | Out-Null
)PS");

    if (! script.replaceWithText (scriptText))
    {
        error = "Could not prepare the update.";
        return false;
    }

    auto powershell = juce::File::getSpecialLocation (juce::File::windowsSystemDirectory)
                          .getChildFile ("WindowsPowerShell\\v1.0\\powershell.exe");

    if (! powershell.existsAsFile())
        powershell = juce::File ("powershell.exe");

    juce::StringArray args;
    args.add (powershell.getFullPathName());
    args.add ("-NoProfile");
    args.add ("-ExecutionPolicy");
    args.add ("Bypass");
    args.add ("-WindowStyle");
    args.add ("Hidden");
    args.add ("-File");
    args.add (script.getFullPathName());
    args.add ("-ProcessId");
    args.add (juce::String ((juce::int64) GetCurrentProcessId()));
    args.add ("-Source");
    args.add (downloaded.getFullPathName());
    args.add ("-Destination");
    args.add (running.getFullPathName());
    args.add ("-WorkDir");
    args.add (running.getParentDirectory().getFullPathName());

    juce::ChildProcess helper;

    if (! helper.start (args, 0))
    {
        error = "Could not start the update.";
        return false;
    }

    return true;
   #endif
}
