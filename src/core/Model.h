#pragma once
// Core data model for the native DAW skeleton.
// Deliberately free of JUCE / OS dependencies so it can be unit-tested
// on any platform (including this Linux VM) and reused by the JUCE app layer.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace daw {

enum class ClipKind { Midi, Audio };

struct Note {
    int pitch = 60;          // MIDI note number 0..127
    double startBeat = 0.0;  // beats from clip start
    double lengthBeat = 1.0;
    float velocity = 0.8f;   // 0..1
};

struct Clip {
    std::string name;
    ClipKind kind = ClipKind::Midi;
    double lengthBeats = 4.0;
    bool loop = true;
    std::vector<Note> notes;      // Midi clips
    std::string audioFilePath;    // Audio clips (path only; decoding is app layer)
};

struct DeviceSlot {
    // A slot in a track's device chain. `pluginId` empty => empty slot.
    // pluginId is format-agnostic on purpose: "vst3:<uid>", later "vst4:<uid>"
    // or "clap:<id>" can be added without changing the model.
    std::string pluginId;
    std::string displayName;
    bool bypassed = false;
    bool isInstrument = false;
    // Stable identity assigned by the app layer when the plugin is loaded,
    // so hosted instances stay attached to their slot when tracks move.
    uint64_t slotId = 0;
    std::vector<uint8_t> stateBlob; // opaque plugin state, saved with project
};

struct Track {
    std::string name;
    bool isMidi = true;
    uint32_t colorRgb = 0; // 0xRRGGBB, 0 = auto (palette by index in UI)
    float volume = 0.8f;  // linear 0..1.25
    float pan = 0.0f;     // -1..1
    bool mute = false;
    bool solo = false;
    bool armed = false;
    std::vector<std::optional<Clip>> clipSlots; // one per scene, session view
    std::vector<DeviceSlot> devices;
};

struct Scene {
    std::string name;
};

struct Project {
    std::string name = "Untitled";
    double tempoBpm = 120.0;
    int beatsPerBar = 4;
    std::vector<Track> tracks;
    std::vector<Scene> scenes;

    // Keep clipSlots sized to scenes for every track.
    void normalise();
    void addTrack(Track t);
    void addScene(std::string name);
};

// Quantise a launch request to the next boundary.
// launchBeat: transport position (beats) when the user pressed launch.
// quantiseBeats: 0 = immediate, 1 = beat, 4 = bar (at 4/4), etc.
double nextLaunchBeat(double launchBeat, double quantiseBeats);

} // namespace daw
