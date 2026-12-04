#include "McpServer.h"

namespace
{
const char* const supportedVersions[] = { "2025-06-18", "2025-03-26", "2024-11-05" };

juce::var object (std::initializer_list<std::pair<const char*, juce::var>> fields)
{
    auto* made = new juce::DynamicObject();

    for (const auto& [name, value] : fields)
        made->setProperty (name, value);

    return juce::var (made);
}

juce::var rpcError (const juce::var& id, int code, const juce::String& message)
{
    return object ({ { "jsonrpc", "2.0" }, { "id", id }, { "error", object ({ { "code", code }, { "message", message } }) } });
}

void reply (juce::StreamingSocket& client, int status, const juce::String& reason, const juce::String& body,
            const juce::String& extraHeaders = {})
{
    const auto bytes = body.toUTF8();
    const auto length = (int) std::strlen (bytes);
    juce::String head;
    head << "HTTP/1.1 " << status << " " << reason << "\r\n"
         << "Content-Type: application/json\r\n"
         << "Content-Length: " << length << "\r\n"
         << "Cache-Control: no-store\r\n"
         << extraHeaders
         << "Connection: close\r\n\r\n";
    const auto headBytes = head.toUTF8();
    client.write (headBytes, (int) std::strlen (headBytes));

    if (length > 0)
        client.write (bytes, length);
}

// Same length and characters, compared without stopping at the first difference.
bool sameKey (const juce::String& a, const juce::String& b)
{
    if (a.length() != b.length() || a.isEmpty())
        return false;

    int difference = 0;

    for (int i = 0; i < a.length(); ++i)
        difference |= (int) (a[i] ^ b[i]);

    return difference == 0;
}
} // namespace

McpServer::McpServer() : juce::Thread ("Web Sampler MCP") {}

McpServer::~McpServer()
{
    stop();
}

void McpServer::setTools (std::vector<Tool> next)
{
    const juce::ScopedLock hold (toolsLock);
    tools = std::move (next);
}

void McpServer::setServerInfo (const juce::String& titleIn, const juce::String& versionIn)
{
    title = titleIn;
    version = versionIn;
}

juce::String McpServer::makeKey()
{
    juce::Random random;
    random.setSeedRandomly();
    juce::String made;

    for (int i = 0; i < 4; ++i)
        made << juce::String::toHexString ((juce::int64) random.nextInt64()).paddedLeft ('0', 16).substring (0, 8);

    return made;
}

juce::String McpServer::start (int portIn, const juce::String& keyIn)
{
    stop();

    if (keyIn.length() < 16)
        return "The key is too short.";

    // Only this computer can reach it.
    if (! listener.createListener (portIn, "127.0.0.1"))
        return "Port " + juce::String (portIn) + " is in use or blocked. Try another.";

    port = portIn;
    key = keyIn;
    sessionId = makeKey();
    startThread();
    return {};
}

void McpServer::stop()
{
    signalThreadShouldExit();
    listener.close();
    stopThread (3000);
}

void McpServer::run()
{
    while (! threadShouldExit())
    {
        std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());

        if (client == nullptr)
        {
            if (! listener.isConnected())
                return;

            continue;
        }

        serve (*client);
        client->close();
    }
}

// One request: read it, check the key, answer it, and close.
void McpServer::serve (juce::StreamingSocket& client)
{
    juce::MemoryBlock data;
    char buffer[8192];
    int headerEnd = -1;
    juce::String headers;
    int contentLength = 0;

    while (! threadShouldExit())
    {
        if (client.waitUntilReady (true, 5000) != 1)
            return;

        const int got = client.read (buffer, (int) sizeof (buffer), false);

        if (got <= 0)
            return;

        data.append (buffer, (size_t) got);

        if (data.getSize() > 4 * 1024 * 1024)
            return reply (client, 413, "Payload Too Large", "{}");

        if (headerEnd < 0)
        {
            const auto text = juce::String::fromUTF8 ((const char*) data.getData(), (int) data.getSize());
            headerEnd = text.indexOf ("\r\n\r\n");

            if (headerEnd >= 0)
            {
                headers = text.substring (0, headerEnd);

                for (const auto& line : juce::StringArray::fromLines (headers))
                    if (line.startsWithIgnoreCase ("content-length:"))
                        contentLength = line.fromFirstOccurrenceOf (":", false, false).trim().getIntValue();

                headerEnd += 4;
            }
        }

        if (headerEnd >= 0 && (int) data.getSize() >= headerEnd + contentLength)
            break;
    }

    if (headerEnd < 0)
        return;

    const auto lines = juce::StringArray::fromLines (headers);
    const auto requestLine = lines[0];
    const auto method = requestLine.upToFirstOccurrenceOf (" ", false, false);
    const auto path = requestLine.fromFirstOccurrenceOf (" ", false, false).upToFirstOccurrenceOf (" ", false, false)
                                 .upToFirstOccurrenceOf ("?", false, false);
    juce::String authorization, origin;

    for (const auto& line : lines)
    {
        if (line.startsWithIgnoreCase ("authorization:"))
            authorization = line.fromFirstOccurrenceOf (":", false, false).trim();
        else if (line.startsWithIgnoreCase ("origin:"))
            origin = line.fromFirstOccurrenceOf (":", false, false).trim();
    }

    // A web page in a browser is never let in, even with the key (a page could try it on this
    // computer); only programs.
    if (origin.isNotEmpty() && ! origin.startsWith ("http://127.0.0.1") && ! origin.startsWith ("http://localhost"))
        return reply (client, 403, "Forbidden", R"({"error":"Web pages may not use Web Sampler's AI control."})");

    if (path != "/mcp")
        return reply (client, 404, "Not Found", R"({"error":"The MCP address is /mcp."})");

    if (! sameKey (authorization.fromFirstOccurrenceOf ("Bearer ", false, true).trim(), key))
        return reply (client, 401, "Unauthorized", R"({"error":"The key is missing or wrong."})",
                      "WWW-Authenticate: Bearer\r\n");

    if (method == "DELETE")
        return reply (client, 200, "OK", "{}");

    // No server-sent events: every answer comes back with its request.
    if (method != "POST")
        return reply (client, 405, "Method Not Allowed", "{}", "Allow: POST\r\n");

    const auto body = juce::String::fromUTF8 ((const char*) data.getData() + headerEnd, contentLength);
    const auto request = juce::JSON::parse (body);

    if (! request.isObject())
        return reply (client, 400, "Bad Request", juce::JSON::toString (rpcError ({}, -32700, "Not JSON-RPC."), true));

    bool isNotification = false;
    const auto response = answer (request, isNotification);

    if (isNotification)
        return reply (client, 202, "Accepted", {});

    reply (client, 200, "OK", juce::JSON::toString (response, true), "Mcp-Session-Id: " + sessionId + "\r\n");
}

juce::var McpServer::answer (const juce::var& request, bool& isNotification)
{
    const auto method = request.getProperty ("method", {}).toString();
    const auto id = request.getProperty ("id", {});
    const auto params = request.getProperty ("params", {});
    isNotification = ! request.hasProperty ("id");

    if (isNotification)
        return {};

    const auto ok = [&id] (const juce::var& result) { return object ({ { "jsonrpc", "2.0" }, { "id", id }, { "result", result } }); };

    if (method == "initialize")
    {
        const auto asked = params.getProperty ("protocolVersion", {}).toString();
        juce::String agreed = supportedVersions[0];

        for (const auto* each : supportedVersions)
            if (asked == each)
                agreed = each;

        return ok (object ({ { "protocolVersion", agreed },
                             { "capabilities", object ({ { "tools", object ({ { "listChanged", false } }) } }) },
                             { "serverInfo", object ({ { "name", "nokk" }, { "title", title }, { "version", version } }) },
                             { "instructions", "Controls the Web Sampler app on this computer: the clip list, playback, the shown "
                                               "areas, and the browser. Call get_state first to see what is open." } }));
    }

    if (method == "ping")
        return ok (object ({}));

    if (method == "tools/list")
    {
        juce::Array<juce::var> list;
        const juce::ScopedLock hold (toolsLock);

        for (const auto& tool : tools)
            list.add (object ({ { "name", tool.name }, { "description", tool.description }, { "inputSchema", tool.inputSchema } }));

        return ok (object ({ { "tools", list } }));
    }

    if (method == "tools/call")
    {
        const auto name = params.getProperty ("name", {}).toString();
        return ok (callTool (name, params.getProperty ("arguments", object ({}))));
    }

    return rpcError (id, -32601, "No method " + method + ".");
}

// A tool runs on the message thread, as a click would; this thread waits for its answer.
juce::var McpServer::callTool (const juce::String& name, const juce::var& arguments)
{
    std::function<juce::String (const juce::var&, bool&)> run;

    {
        const juce::ScopedLock hold (toolsLock);

        for (const auto& tool : tools)
            if (tool.name == name)
                run = tool.run;
    }

    const auto result = [] (const juce::String& text, bool failed)
    {
        juce::Array<juce::var> content;
        content.add (object ({ { "type", "text" }, { "text", text } }));
        return object ({ { "content", content }, { "isError", failed } });
    };

    if (run == nullptr)
        return result ("No tool named " + name + ".", true);

    struct Shared
    {
        juce::WaitableEvent done;
        juce::String text;
        bool failed = false;
    };

    auto shared = std::make_shared<Shared>();
    juce::MessageManager::callAsync ([shared, run, arguments]
    {
        shared->text = run (arguments, shared->failed);
        shared->done.signal();
    });

    // Waits a little at a time, so closing the app is never held up by a tool.
    for (int waited = 0; waited < 15000; waited += 100)
    {
        if (shared->done.wait (100))
            return result (shared->text, shared->failed);

        if (threadShouldExit())
            break;
    }

    return result ("Web Sampler did not answer in time.", true);
}
