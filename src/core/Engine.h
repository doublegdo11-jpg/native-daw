#pragma once
// Minimal offline-renderable engine: transport + session clip playback +
// a built-in sine synth voice per MIDI note + per-track gain/pan/mute/solo.
// This is the "sound comes out" milestone. The JUCE app layer will feed the
// same render() from the real audio callback (WASAPI/ASIO) and insert
// hosted VST3 plugins into each track chain before the mixer stage.
#include "Model.h"
#include <vector>

namespace daw {

struct LaunchRequest {
    int track = -1;
    int scene = -1;       // -1 = stop this track's clip
    double atBeat = 0.0;  // already quantised
};

class Engine {
public:
    explicit Engine(Project& project) : project_(project) {}

    void setSampleRate(double sr) { sampleRate_ = sr; }
    double sampleRate() const { return sampleRate_; }
    double positionBeats() const { return positionBeats_; }
    bool playing() const { return playing_; }
    void play() { playing_ = true; }
    void stop() { playing_ = false; positionBeats_ = 0.0; clearVoices(); }

    // Queue a clip launch/stop, quantised to quantiseBeats (0 = immediate).
    void launchClip(int track, int scene, double quantiseBeats);
    void launchScene(int scene, double quantiseBeats);

    // Render interleaved stereo float. Real-time safe-ish: no allocation
    // after warm-up except voice list growth (to be pooled in milestone 2).
    void render(float* interleavedStereo, int numFrames);

private:
    struct Voice {
        int track;
        int pitch;
        double phase;
        double phaseInc;
        float velocity;
        double endBeat; // absolute transport beat when note ends
    };
    struct PlayingClip {
        int scene = -1;
        double startBeat = 0.0; // transport beat the clip started
        double lastBeatInClip = 0.0;
    };

    void clearVoices() { voices_.clear(); }
    void applyLaunches(double beat);
    void scheduleNotesForBlock(double blockStartBeat, double blockEndBeat);

    Project& project_;
    double sampleRate_ = 48000.0;
    double positionBeats_ = 0.0;
    bool playing_ = false;
    std::vector<LaunchRequest> pending_;
    std::vector<PlayingClip> playingClips_; // per track, sized lazily
    std::vector<Voice> voices_;
};

} // namespace daw
