#pragma once

#include <JuceHeader.h>
#include <functional>
#include <vector>

// AI control (McpServer.cpp): a Model Context Protocol server, so an AI app (Claude Code, Claude
// Desktop, and others that speak MCP) can see and drive Web Sampler. It is off until turned on in
// Options. It listens only on this computer (127.0.0.1), over MCP's Streamable HTTP, and every
// request must carry the secret key (Authorization: Bearer <key>), so other programs and web
// pages cannot use it. Each tool runs on the message thread, as a click would.
class McpServer : private juce::Thread
{
public:
    struct Tool
    {
        juce::String name, description;
        // The JSON Schema of its arguments.
        juce::var inputSchema;
        // Runs on the message thread; returns what to tell the AI. failed marks an error.
        std::function<juce::String (const juce::var& arguments, bool& failed)> run;
    };

    McpServer();
    ~McpServer() override;

    void setTools (std::vector<Tool> next);
    void setServerInfo (const juce::String& title, const juce::String& version);
    // Starts listening; returns an error, or nothing.
    juce::String start (int port, const juce::String& key);
    void stop();
    bool isListening() const { return isThreadRunning(); }
    int getPort() const { return port; }

    // A new secret key: 32 random hex characters.
    static juce::String makeKey();

private:
    void run() override;
    void serve (juce::StreamingSocket& client);
    juce::var answer (const juce::var& request, bool& isNotification);
    juce::var callTool (const juce::String& name, const juce::var& arguments);

    juce::StreamingSocket listener;
    std::vector<Tool> tools;
    juce::CriticalSection toolsLock;
    juce::String key, title, version, sessionId;
    int port = 0;
};
