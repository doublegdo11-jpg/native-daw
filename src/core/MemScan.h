#pragma once
// MemScan: generative synth driven by scanning a 4096-byte virtual memory.
// Address determines frequency (no scale assignment); byte values decide
// gating, amplitude, pan and pointer jumps. Erosion gradually mutates the
// working copy of the memory; turning erosion to zero restores it.
// JUCE-free so it can be unit-tested anywhere and wrapped by the VST3
// plugin (src/plugin/) or reused inside the DAW later.
#include <array>
#include <cstdint>
#include <vector>

namespace daw {

struct MemScanMidi {
    int sampleOffset = 0;
    int pitch = 60;
    float velocity = 0.8f; // 0..1
    bool on = true;
};

struct MemScanParams {
    double rateHz = 8.0;    // scan steps per second (free-run)
    float density = 0.65f;  // 0..1, fraction of steps that sound
    float erosion = 0.2f;   // 0..1, memory mutation rate; 0 = restore
    float chirichiri = 0.6f;// 0..1, crackle / noise grain amount
    float punch = 0.6f;     // 0..1, attack emphasis, shorter sustain
    float gain = 0.8f;      // 0..1
    bool freeRun = true;    // advance on the rate clock (vs MIDI-triggered)
};

class MemScanEngine {
public:
    static constexpr int kMemorySize = 4096;

    MemScanEngine();

    void prepare(double sampleRate);
    void setParams(const MemScanParams& p) { params_ = p; }
    const MemScanParams& params() const { return params_; }

    // Render planar stereo, adding into (not clearing) the buffers.
    // hostPlaying gates free-run scanning: when the host transport is
    // stopped the scan clock holds still, but MIDI notes still trigger.
    void process(float* left, float* right, int numFrames,
                 const std::vector<MemScanMidi>& midi, bool hostPlaying);

    // For the plugin editor's memory map.
    const std::array<uint8_t, kMemorySize>& memory() const { return memory_; }
    int pointer() const { return pointer_; }
    void restoreMemory();

private:
    struct Voice {
        double phase = 0.0;
        double freq = 440.0;      // target frequency
        double startFreq = 440.0; // pitch-drop start (punch)
        double ageSamples = 0.0;
        double decaySamples = 4800.0;
        float amp = 0.0f;
        float pan = 0.0f;         // -1..1
        bool noise = false;       // chirichiri grain instead of sine
        float noiseState = 0.0f;  // one-pole highpass state
    };

    void buildMemory();
    void scanStep(float velocityScale);
    void triggerVoice(double freq, float amp, float pan, double decaySec, bool noise);
    float nextRandom(); // deterministic xorshift, -1..1

    std::array<uint8_t, kMemorySize> original_{};
    std::array<uint8_t, kMemorySize> memory_{};
    bool mutated_ = false;
    int pointer_ = 0;
    double sampleRate_ = 48000.0;
    double samplesUntilStep_ = 0.0;
    MemScanParams params_;
    std::vector<Voice> voices_;
    uint32_t rngState_ = 0x9e3779b9u;
};

} // namespace daw
