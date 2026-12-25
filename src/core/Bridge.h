#pragma once
// Muse bridge: JSON command handling for external control (Muse).
// Transport-agnostic: the app layer owns the UDP socket (127.0.0.1 only)
// and hands each datagram to handle(); the returned string is the reply.
// Allowlist only -- unknown commands are rejected, there is no eval.
//
// Request : {"id": <any>, "cmd": "<name>", "args": {...}}
// Reply   : {"id": <echoed>, "ok": true,  "result": {...}}
//           {"id": <echoed>, "ok": false, "error": "<message>"}
//
// Commands: ping, get_state, play, stop, set_tempo, launch_clip,
// launch_scene, stop_clip, stop_all_clips, set_track, create_track,
// delete_track, create_scene, delete_scene, create_clip, add_notes,
// delete_clip, remove_plugin, set_plugin_bypass. See README for details.
//
// Plugin hosting commands (scan_plugins, list_plugins, load_plugin,
// get_plugin_params, set_plugin_param) are delegated to the app layer
// via PluginCommands, because only it can instantiate VST3 plugins.
#include "Engine.h"
#include "Json.h"
#include "Model.h"
#include <string>

namespace daw {

class PluginCommands {
public:
    virtual ~PluginCommands() = default;
    // Return true on success (fill result), false with an error message.
    virtual bool handle(const std::string& cmd, const json::Value& args,
                        json::Value& result, std::string& error) = 0;
};

class Bridge {
public:
    static constexpr int kDefaultPort = 11412; // Ableton MuseBridge uses 11411

    Bridge(Project& project, Engine& engine) : project_(project), engine_(engine) {}

    void setPluginCommands(PluginCommands* handler) { pluginCommands_ = handler; }

    // Handle one JSON request, return the JSON reply. Never throws.
    // Caller must serialise access against audio/UI threads (the app
    // layer holds a mutex around project/engine access).
    std::string handle(const std::string& requestJson);

private:
    Project& project_;
    Engine& engine_;
    PluginCommands* pluginCommands_ = nullptr;
};

} // namespace daw
