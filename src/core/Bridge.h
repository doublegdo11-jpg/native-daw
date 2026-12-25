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
// delete_clip. See README for argument details.
#include "Engine.h"
#include "Model.h"
#include <string>

namespace daw {

class Bridge {
public:
    static constexpr int kDefaultPort = 11412; // Ableton MuseBridge uses 11411

    Bridge(Project& project, Engine& engine) : project_(project), engine_(engine) {}

    // Handle one JSON request, return the JSON reply. Never throws.
    // Caller must serialise access against audio/UI threads (the app
    // layer holds a mutex around project/engine access).
    std::string handle(const std::string& requestJson);

private:
    Project& project_;
    Engine& engine_;
};

} // namespace daw
