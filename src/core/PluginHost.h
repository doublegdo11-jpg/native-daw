#pragma once
// Format-agnostic plugin hosting interface.
//
// Today the only real target is VST3 (Steinberg has no VST4 specification
// as of 2026-12; see design doc). The interface hides the format behind
// string ids ("vst3:<uid>") so a future "vst4:<uid>" or "clap:<id>"
// backend can be added without touching the model, engine, or UI.
//
// The JUCE app layer implements this with juce::AudioPluginFormatManager
// + VST3PluginFormat (juce_audio_processors). Out-of-process hosting
// (crash isolation, like Bitwig) is a later milestone; v1 is in-process.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace daw {

struct PluginDescription {
    std::string id;           // "vst3:<uid>"
    std::string name;
    std::string manufacturer;
    bool isInstrument = false;
    int numInputChannels = 2;
    int numOutputChannels = 2;
};

struct MidiEvent {
    int sampleOffset = 0;
    uint8_t status = 0x90, data1 = 60, data2 = 100;
};

class PluginInstance {
public:
    virtual ~PluginInstance() = default;
    virtual void prepare(double sampleRate, int maxBlockSize) = 0;
    // Process interleaved stereo in place. `midi` is for instruments.
    virtual void process(float* interleavedStereo, int numFrames,
                         const std::vector<MidiEvent>& midi) = 0;
    virtual std::vector<uint8_t> saveState() = 0;
    virtual void loadState(const std::vector<uint8_t>&) = 0;
    virtual int latencySamples() const { return 0; }
};

class PluginHost {
public:
    virtual ~PluginHost() = default;
    // Scan standard locations (e.g. C:\Program Files\Common Files\VST3).
    // Must run scanning out-of-process or accept that a bad plugin can
    // crash the scan (JUCE KnownPluginList + dead-man's-pedal file).
    virtual std::vector<PluginDescription> scan() = 0;
    virtual std::unique_ptr<PluginInstance> create(const std::string& id) = 0;
};

} // namespace daw
