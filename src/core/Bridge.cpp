#include "Bridge.h"
#include "Json.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>

namespace daw {
namespace {

using json::Value;

struct CmdError {
    std::string message;
};
[[noreturn]] void fail(const std::string& msg) { throw CmdError{msg}; }

int requireIndex(const Value& args, const char* key, int count, const char* what) {
    const Value* v = args.find(key);
    if (!v || !v->isNumber()) fail(std::string("missing numeric arg: ") + key);
    int i = (int)std::lround(v->number);
    if (i < 0 || i >= count)
        fail(std::string(what) + " index out of range: " + std::to_string(i));
    return i;
}

double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }

std::string colorHex(uint32_t rgb) {
    if (rgb == 0) return "";
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%06x", rgb & 0xFFFFFFu);
    return buf;
}

uint32_t parseColor(const std::string& s) {
    // "#rrggbb" or "rrggbb"
    std::string h = (!s.empty() && s[0] == '#') ? s.substr(1) : s;
    if (h.size() != 6) fail("color must be #rrggbb");
    char* endp = nullptr;
    long v = std::strtol(h.c_str(), &endp, 16);
    if (!endp || *endp != '\0') fail("color must be #rrggbb");
    return (uint32_t)v;
}

Value noteJson(const Note& n) {
    Value v = Value::makeObject();
    v.set("pitch", Value(n.pitch));
    v.set("start", Value(n.startBeat));
    v.set("duration", Value(n.lengthBeat));
    v.set("velocity", Value((double)n.velocity));
    return v;
}

Value clipJson(const Clip& c) {
    Value v = Value::makeObject();
    v.set("name", Value(c.name));
    v.set("kind", Value(c.kind == ClipKind::Midi ? "midi" : "audio"));
    v.set("length_beats", Value(c.lengthBeats));
    v.set("loop", Value(c.loop));
    Value notes = Value::makeArray();
    for (auto& n : c.notes) notes.push(noteJson(n));
    v.set("notes", std::move(notes));
    return v;
}

} // namespace

std::string Bridge::handle(const std::string& requestJson) {
    Value req;
    std::string parseError;
    Value id; // echoed back when present
    try {
        if (!json::parse(requestJson, req, &parseError))
            fail("bad JSON: " + parseError);
        if (!req.isObject()) fail("request must be a JSON object");
        if (const Value* v = req.find("id")) id = *v;
        std::string cmd = req.text("cmd", "");
        if (cmd.empty()) fail("missing cmd");
        Value args = Value::makeObject();
        if (const Value* a = req.find("args")) {
            if (!a->isObject()) fail("args must be an object");
            args = *a;
        }

        Value result = Value::makeObject();
        const int nTracks = (int)project_.tracks.size();
        const int nScenes = (int)project_.scenes.size();
        const double defaultQuantise = args.num("quantise_beats", project_.beatsPerBar);

        if (cmd == "ping") {
            result.set("pong", Value(true));
            result.set("app", Value("NativeDaw"));
            result.set("bridge", Value("muse-bridge/1"));
        } else if (cmd == "get_state") {
            result.set("name", Value(project_.name));
            result.set("tempo_bpm", Value(project_.tempoBpm));
            result.set("beats_per_bar", Value(project_.beatsPerBar));
            result.set("playing", Value(engine_.playing()));
            result.set("position_beats", Value(engine_.positionBeats()));
            Value scenes = Value::makeArray();
            for (int i = 0; i < nScenes; ++i) {
                Value s = Value::makeObject();
                s.set("index", Value(i));
                s.set("name", Value(project_.scenes[i].name));
                scenes.push(std::move(s));
            }
            result.set("scenes", std::move(scenes));
            Value tracks = Value::makeArray();
            for (int i = 0; i < nTracks; ++i) {
                const Track& t = project_.tracks[i];
                Value tv = Value::makeObject();
                tv.set("index", Value(i));
                tv.set("name", Value(t.name));
                tv.set("is_midi", Value(t.isMidi));
                tv.set("volume", Value((double)t.volume));
                tv.set("pan", Value((double)t.pan));
                tv.set("mute", Value(t.mute));
                tv.set("solo", Value(t.solo));
                tv.set("armed", Value(t.armed));
                tv.set("color", Value(colorHex(t.colorRgb)));
                tv.set("playing_scene", Value(engine_.playingScene(i)));
                tv.set("pending_scene",
                       Value(engine_.hasPending(i) ? engine_.pendingScene(i) : -2));
                Value clips = Value::makeArray();
                for (auto& slot : t.clipSlots)
                    clips.push(slot ? clipJson(*slot) : Value());
                tv.set("clips", std::move(clips));
                Value devices = Value::makeArray();
                for (int d = 0; d < (int)t.devices.size(); ++d) {
                    const auto& dev = t.devices[d];
                    Value dv = Value::makeObject();
                    dv.set("index", Value(d));
                    dv.set("plugin_id", Value(dev.pluginId));
                    dv.set("name", Value(dev.displayName));
                    dv.set("is_instrument", Value(dev.isInstrument));
                    dv.set("bypassed", Value(dev.bypassed));
                    devices.push(std::move(dv));
                }
                tv.set("devices", std::move(devices));
                tracks.push(std::move(tv));
            }
            result.set("tracks", std::move(tracks));
        } else if (cmd == "play") {
            engine_.play();
            result.set("playing", Value(true));
        } else if (cmd == "stop") {
            engine_.stop();
            result.set("playing", Value(false));
        } else if (cmd == "set_tempo") {
            const Value* v = args.find("bpm");
            if (!v || !v->isNumber()) fail("missing numeric arg: bpm");
            project_.tempoBpm = clampd(v->number, 20.0, 400.0);
            result.set("tempo_bpm", Value(project_.tempoBpm));
        } else if (cmd == "launch_clip") {
            int t = requireIndex(args, "track", nTracks, "track");
            int s = requireIndex(args, "scene", nScenes, "scene");
            engine_.launchClip(t, s, defaultQuantise);
            result.set("track", Value(t));
            result.set("scene", Value(s));
        } else if (cmd == "launch_scene") {
            int s = requireIndex(args, "scene", nScenes, "scene");
            engine_.launchScene(s, defaultQuantise);
            result.set("scene", Value(s));
        } else if (cmd == "stop_clip") {
            int t = requireIndex(args, "track", nTracks, "track");
            engine_.launchClip(t, -1, defaultQuantise);
            result.set("track", Value(t));
        } else if (cmd == "stop_all_clips") {
            engine_.stopAllClips(defaultQuantise);
        } else if (cmd == "set_track") {
            int t = requireIndex(args, "track", nTracks, "track");
            Track& track = project_.tracks[t];
            if (const Value* v = args.find("volume"); v && v->isNumber())
                track.volume = (float)clampd(v->number, 0.0, 1.25);
            if (const Value* v = args.find("pan"); v && v->isNumber())
                track.pan = (float)clampd(v->number, -1.0, 1.0);
            if (const Value* v = args.find("mute"); v && v->isBool())
                track.mute = v->boolean;
            if (const Value* v = args.find("solo"); v && v->isBool())
                track.solo = v->boolean;
            if (const Value* v = args.find("armed"); v && v->isBool())
                track.armed = v->boolean;
            if (const Value* v = args.find("name"); v && v->isString())
                track.name = v->str;
            if (const Value* v = args.find("color"); v && v->isString())
                track.colorRgb = v->str.empty() ? 0 : parseColor(v->str);
            result.set("track", Value(t));
            result.set("volume", Value((double)track.volume));
            result.set("pan", Value((double)track.pan));
            result.set("mute", Value(track.mute));
            result.set("solo", Value(track.solo));
        } else if (cmd == "create_track") {
            Track t;
            t.name = args.text("name", "Track " + std::to_string(nTracks + 1));
            t.isMidi = args.flag("is_midi", true);
            if (const Value* v = args.find("color"); v && v->isString() && !v->str.empty())
                t.colorRgb = parseColor(v->str);
            int index = args.find("index") ? (int)std::lround(args.num("index", nTracks))
                                           : nTracks;
            index = (int)clampd(index, 0, nTracks);
            t.clipSlots.resize(project_.scenes.size());
            project_.tracks.insert(project_.tracks.begin() + index, std::move(t));
            engine_.onStructureChanged();
            result.set("track", Value(index));
        } else if (cmd == "delete_track") {
            int t = requireIndex(args, "track", nTracks, "track");
            project_.tracks.erase(project_.tracks.begin() + t);
            engine_.onStructureChanged();
            result.set("deleted", Value(t));
            result.set("tracks", Value((int)project_.tracks.size()));
        } else if (cmd == "create_scene") {
            std::string name = args.text("name", "Scene " + std::to_string(nScenes + 1));
            int index = args.find("index") ? (int)std::lround(args.num("index", nScenes))
                                           : nScenes;
            index = (int)clampd(index, 0, nScenes);
            project_.scenes.insert(project_.scenes.begin() + index, Scene{name});
            for (auto& t : project_.tracks)
                t.clipSlots.insert(t.clipSlots.begin() + index, std::nullopt);
            engine_.onStructureChanged();
            result.set("scene", Value(index));
        } else if (cmd == "delete_scene") {
            int s = requireIndex(args, "scene", nScenes, "scene");
            project_.scenes.erase(project_.scenes.begin() + s);
            for (auto& t : project_.tracks)
                if (s < (int)t.clipSlots.size())
                    t.clipSlots.erase(t.clipSlots.begin() + s);
            engine_.onStructureChanged();
            result.set("deleted", Value(s));
            result.set("scenes", Value((int)project_.scenes.size()));
        } else if (cmd == "create_clip" || cmd == "add_notes") {
            int t = requireIndex(args, "track", nTracks, "track");
            int s = requireIndex(args, "scene", nScenes, "scene");
            Track& track = project_.tracks[t];
            track.clipSlots.resize(project_.scenes.size());
            bool replace = args.flag("replace", cmd == "create_clip");
            if (!track.clipSlots[s] || replace) {
                Clip c;
                c.name = args.text("name", track.name + " " + std::to_string(s + 1));
                c.kind = ClipKind::Midi;
                c.lengthBeats = clampd(args.num("length_beats", project_.beatsPerBar),
                                       0.25, 1024.0);
                c.loop = args.flag("loop", true);
                track.clipSlots[s] = std::move(c);
            } else {
                if (const Value* v = args.find("name"); v && v->isString())
                    track.clipSlots[s]->name = v->str;
                if (const Value* v = args.find("length_beats"); v && v->isNumber())
                    track.clipSlots[s]->lengthBeats = clampd(v->number, 0.25, 1024.0);
                if (const Value* v = args.find("loop"); v && v->isBool())
                    track.clipSlots[s]->loop = v->boolean;
            }
            Clip& clip = *track.clipSlots[s];
            int added = 0;
            if (const Value* notes = args.find("notes")) {
                if (!notes->isArray()) fail("notes must be an array");
                for (auto& nv : notes->array) {
                    if (!nv.isObject()) fail("each note must be an object");
                    Note n;
                    n.pitch = (int)clampd(std::lround(nv.num("pitch", 60)), 0, 127);
                    n.startBeat = std::max(0.0, nv.num("start", nv.num("start_beats", 0.0)));
                    n.lengthBeat = clampd(
                        nv.num("duration", nv.num("length_beats", 1.0)), 0.01, 1024.0);
                    double vel = nv.num("velocity", 0.8);
                    if (vel > 1.0) vel /= 127.0; // accept MIDI 0..127 too
                    n.velocity = (float)clampd(vel, 0.0, 1.0);
                    clip.notes.push_back(n);
                    ++added;
                }
            }
            result.set("track", Value(t));
            result.set("scene", Value(s));
            result.set("notes_added", Value(added));
            result.set("clip", clipJson(clip));
        } else if (cmd == "delete_clip") {
            int t = requireIndex(args, "track", nTracks, "track");
            int s = requireIndex(args, "scene", nScenes, "scene");
            auto& slots = project_.tracks[t].clipSlots;
            if (s < (int)slots.size()) slots[s] = std::nullopt;
            result.set("track", Value(t));
            result.set("scene", Value(s));
        } else if (cmd == "remove_plugin" || cmd == "set_plugin_bypass") {
            int t = requireIndex(args, "track", nTracks, "track");
            auto& devices = project_.tracks[t].devices;
            int d = requireIndex(args, "device", (int)devices.size(), "device");
            if (cmd == "remove_plugin") {
                result.set("removed", Value(devices[d].displayName));
                devices.erase(devices.begin() + d);
            } else {
                devices[d].bypassed = args.flag("bypassed", true);
                result.set("bypassed", Value(devices[d].bypassed));
            }
            result.set("track", Value(t));
            result.set("device", Value(d));
            result.set("devices", Value((int)devices.size()));
        } else if (cmd == "scan_plugins" || cmd == "list_plugins" ||
                   cmd == "load_plugin" || cmd == "get_plugin_params" ||
                   cmd == "set_plugin_param") {
            if (!pluginCommands_)
                fail("plugin hosting unavailable in this build");
            std::string error;
            if (!pluginCommands_->handle(cmd, args, result, error))
                fail(error.empty() ? "plugin command failed" : error);
        } else {
            fail("unknown cmd: " + cmd);
        }

        Value reply = Value::makeObject();
        reply.set("id", id);
        reply.set("ok", Value(true));
        reply.set("result", std::move(result));
        return json::stringify(reply);
    } catch (const CmdError& e) {
        Value reply = Value::makeObject();
        reply.set("id", id);
        reply.set("ok", Value(false));
        reply.set("error", Value(e.message));
        return json::stringify(reply);
    } catch (const std::exception& e) {
        Value reply = Value::makeObject();
        reply.set("id", id);
        reply.set("ok", Value(false));
        reply.set("error", Value(std::string("internal: ") + e.what()));
        return json::stringify(reply);
    }
}

} // namespace daw
