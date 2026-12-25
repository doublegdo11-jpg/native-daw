// Asserts must stay live even in Release builds (CI): some have side effects.
#undef NDEBUG
// Offline tests for the Muse bridge command handling + JSON layer.
// No JUCE, no socket: Bridge::handle() is transport-agnostic.
#include "../src/core/Bridge.h"
#include "../src/core/Json.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using daw::json::Value;

static Value call(daw::Bridge& b, const std::string& req) {
    std::string reply = b.handle(req);
    Value v;
    std::string err;
    if (!daw::json::parse(reply, v, &err)) {
        std::printf("reply is not JSON: %s (%s)\n", reply.c_str(), err.c_str());
        assert(false);
    }
    return v;
}
static bool ok(const Value& v) { return v.flag("ok", false); }
static const Value& result(const Value& v) {
    const Value* r = v.find("result");
    assert(r != nullptr);
    return *r;
}

int main() {
    // JSON round-trip incl. unicode escape + surrogate pair.
    {
        Value v;
        assert(daw::json::parse(
            "{\"a\":[1,2.5,true,null,\"x\\u3042\\ud83d\\ude00\"],\"b\":{\"c\":-3}}", v));
        std::string s = daw::json::stringify(v);
        Value v2;
        assert(daw::json::parse(s, v2));
        assert(v2.find("a")->array.size() == 5);
        assert(v2.find("a")->array[4].str == "x\xe3\x81\x82\xf0\x9f\x98\x80");
        assert(v2.find("b")->num("c", 0) == -3.0);
        Value bad;
        assert(!daw::json::parse("{not json", bad));
    }

    daw::Project p;
    p.name = "BridgeTest";
    p.tempoBpm = 120.0;
    p.addScene("Intro");
    p.addScene("Main");
    daw::Track t;
    t.name = "Bass";
    p.addTrack(t);

    daw::Engine e(p);
    e.setSampleRate(48000.0);
    daw::Bridge b(p, e);

    // ping + id echo
    Value r = call(b, "{\"id\":42,\"cmd\":\"ping\"}");
    assert(ok(r) && r.num("id", 0) == 42);
    assert(result(r).flag("pong", false));

    // unknown command / malformed JSON are errors, not crashes
    assert(!ok(call(b, "{\"cmd\":\"rm_rf\"}")));
    assert(!ok(call(b, "not json at all")));
    assert(!ok(call(b, "{\"cmd\":\"launch_clip\",\"args\":{\"track\":9,\"scene\":0}}")));

    // tempo
    r = call(b, "{\"cmd\":\"set_tempo\",\"args\":{\"bpm\":128}}");
    assert(ok(r) && p.tempoBpm == 128.0);
    call(b, "{\"cmd\":\"set_tempo\",\"args\":{\"bpm\":120}}");

    // create track + scene
    r = call(b, "{\"cmd\":\"create_track\",\"args\":{\"name\":\"Lead\",\"color\":\"#3fa7d6\"}}");
    assert(ok(r) && result(r).num("track", -1) == 1);
    assert(p.tracks.size() == 2 && p.tracks[1].colorRgb == 0x3fa7d6u);
    assert(p.tracks[1].clipSlots.size() == 2);
    r = call(b, "{\"cmd\":\"create_scene\",\"args\":{\"name\":\"Outro\"}}");
    assert(ok(r) && p.scenes.size() == 3 && p.tracks[0].clipSlots.size() == 3);

    // add_notes creates the clip; velocity 100 (MIDI) normalises to ~0.79
    r = call(b, "{\"cmd\":\"add_notes\",\"args\":{\"track\":0,\"scene\":0,"
                "\"name\":\"Bassline\",\"length_beats\":4,\"notes\":["
                "{\"pitch\":36,\"start\":0,\"duration\":0.5,\"velocity\":100},"
                "{\"pitch\":43,\"start\":1,\"duration\":0.5,\"velocity\":0.9}]}}");
    assert(ok(r) && result(r).num("notes_added", 0) == 2);
    assert(p.tracks[0].clipSlots[0].has_value());
    assert(p.tracks[0].clipSlots[0]->notes.size() == 2);
    assert(std::abs(p.tracks[0].clipSlots[0]->notes[0].velocity - 100.0f / 127.0f) < 1e-6f);

    // add_notes appends to an existing clip
    r = call(b, "{\"cmd\":\"add_notes\",\"args\":{\"track\":0,\"scene\":0,\"notes\":["
                "{\"pitch\":48,\"start\":2,\"duration\":1}]}}");
    assert(ok(r) && p.tracks[0].clipSlots[0]->notes.size() == 3);

    // set_track clamps and applies
    r = call(b, "{\"cmd\":\"set_track\",\"args\":{\"track\":0,\"volume\":2.0,"
                "\"pan\":-0.5,\"mute\":false,\"solo\":true}}");
    assert(ok(r));
    assert(p.tracks[0].volume == 1.25f && p.tracks[0].pan == -0.5f && p.tracks[0].solo);
    call(b, "{\"cmd\":\"set_track\",\"args\":{\"track\":0,\"volume\":0.8,\"solo\":false}}");

    // play + launch (immediate) + render makes sound
    assert(ok(call(b, "{\"cmd\":\"play\"}")));
    assert(ok(call(b, "{\"cmd\":\"launch_clip\",\"args\":{\"track\":0,\"scene\":0,"
                      "\"quantise_beats\":0}}")));
    std::vector<float> buf(48000 * 2, 0.0f);
    e.render(buf.data(), 48000);
    double sum = 0;
    for (float x : buf) sum += (double)x * x;
    double rms = std::sqrt(sum / (double)buf.size());
    std::printf("bridge-launched clip RMS = %.4f\n", rms);
    assert(rms > 0.01);
    assert(e.playingScene(0) == 0);

    // get_state reflects everything
    r = call(b, "{\"cmd\":\"get_state\"}");
    assert(ok(r));
    const Value& st = result(r);
    assert(st.flag("playing", false));
    assert(st.find("tracks")->array.size() == 2);
    assert(st.find("scenes")->array.size() == 3);
    const Value& tr0 = st.find("tracks")->array[0];
    assert(tr0.num("playing_scene", -9) == 0);
    assert(tr0.find("clips")->array[0].text("name", "") == "Bassline");
    assert(tr0.find("clips")->array[1].isNull());

    // launch_scene queues pending, stop_all_clips queues stops
    assert(ok(call(b, "{\"cmd\":\"launch_scene\",\"args\":{\"scene\":1}}")));
    assert(e.hasPending(0) && e.pendingScene(0) == 1);
    assert(ok(call(b, "{\"cmd\":\"stop_all_clips\",\"args\":{\"quantise_beats\":0}}")));
    e.render(buf.data(), 1024);
    assert(e.playingScene(0) == -1);

    // stop resets transport
    assert(ok(call(b, "{\"cmd\":\"stop\"}")));
    assert(!e.playing() && e.positionBeats() == 0.0);

    // delete clip / track / scene
    assert(ok(call(b, "{\"cmd\":\"delete_clip\",\"args\":{\"track\":0,\"scene\":0}}")));
    assert(!p.tracks[0].clipSlots[0].has_value());
    assert(ok(call(b, "{\"cmd\":\"delete_track\",\"args\":{\"track\":1}}")));
    assert(p.tracks.size() == 1);
    assert(ok(call(b, "{\"cmd\":\"delete_scene\",\"args\":{\"scene\":2}}")));
    assert(p.scenes.size() == 2 && p.tracks[0].clipSlots.size() == 2);
    assert(!ok(call(b, "{\"cmd\":\"delete_track\",\"args\":{\"track\":5}}")));

    // plugin commands delegate to the app-layer handler
    {
        struct FakePlugins : daw::PluginCommands {
            daw::Project& proj;
            explicit FakePlugins(daw::Project& p) : proj(p) {}
            bool handle(const std::string& cmd, const Value& args,
                        Value& result, std::string& error) override {
                if (cmd == "list_plugins") {
                    Value arr = Value::makeArray();
                    Value one = Value::makeObject();
                    one.set("name", Value("MemScan"));
                    arr.push(std::move(one));
                    result.set("plugins", std::move(arr));
                    return true;
                }
                if (cmd == "load_plugin") {
                    int t = (int)args.num("track", -1);
                    if (t < 0 || t >= (int)proj.tracks.size()) {
                        error = "track index out of range";
                        return false;
                    }
                    daw::DeviceSlot slot;
                    slot.pluginId = "vst3:fake";
                    slot.displayName = "MemScan";
                    slot.isInstrument = true;
                    slot.slotId = 1;
                    proj.tracks[t].devices.push_back(slot);
                    result.set("device", Value(0));
                    result.set("name", Value("MemScan"));
                    return true;
                }
                error = "not implemented in fake";
                return false;
            }
        };
        // without a handler, plugin commands are a clean error
        assert(!ok(call(b, "{\"cmd\":\"list_plugins\"}")));
        FakePlugins fake(p);
        b.setPluginCommands(&fake);
        r = call(b, "{\"cmd\":\"list_plugins\"}");
        assert(ok(r) && result(r).find("plugins")->array.size() == 1);
        r = call(b, "{\"cmd\":\"load_plugin\",\"args\":{\"track\":0,\"name\":\"MemScan\"}}");
        assert(ok(r) && p.tracks[0].devices.size() == 1);
        assert(!ok(call(b, "{\"cmd\":\"load_plugin\",\"args\":{\"track\":9}}")));
        // get_state shows devices; bypass + remove are core commands
        r = call(b, "{\"cmd\":\"get_state\"}");
        const Value& devs = *result(r).find("tracks")->array[0].find("devices");
        assert(devs.array.size() == 1);
        assert(devs.array[0].text("name", "") == "MemScan");
        assert(devs.array[0].flag("is_instrument", false));
        assert(ok(call(b, "{\"cmd\":\"set_plugin_bypass\",\"args\":{\"track\":0,\"device\":0,\"bypassed\":true}}")));
        assert(p.tracks[0].devices[0].bypassed);
        assert(ok(call(b, "{\"cmd\":\"remove_plugin\",\"args\":{\"track\":0,\"device\":0}}")));
        assert(p.tracks[0].devices.empty());
        assert(!ok(call(b, "{\"cmd\":\"remove_plugin\",\"args\":{\"track\":0,\"device\":0}}")));
        b.setPluginCommands(nullptr);
    }

    std::printf("all bridge tests passed\n");
    return 0;
}
