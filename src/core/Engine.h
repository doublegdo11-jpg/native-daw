#pragma once
// Minimal offline-renderable engine: transport + session clip playback +
// a built-in sine synth voice per MIDI note + per-track gain/pan/mute/solo.
// This is the "sound comes out" milestone. The JUCE app layer will feed the
// same render() from the real audio callback (WASAPI/ASIO) and insert
// hosted VST3 plugins into each track chain before the mixer stage.
#include "Model.h"
#include <vector>

namespace daw {

struct MidiNoteEvent {
    enum class Kind { NoteOn, NoteOff, AllNotesOff };
    Kind kind = Kind::NoteOn;
    int track = -1;
    int sampleOffset = 0;
    int pitch = 60;
    float velocity = 0.8f; // 0..1
};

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
    void stop() {
        playing_ = false; positionBeats_ = 0.0; clearVoices();
        allNotesOffPending_ = true; // hosted instruments must not hang
    }

    // Queue a clip launch/stop, quantised to quantiseBeats (0 = immediate).
    void launchClip(int track, int scene, double quantiseBeats);
    void launchScene(int scene, double quantiseBeats);
    void stopAllClips(double quantiseBeats);

    // Introspection for UI / bridge. -1 = nothing playing/pending.
    int playingScene(int track) const;
    int pendingScene(int track) const; // scene queued, -1 = stop queued/none
    bool hasPending(int track) const;
    // 0..1 progress inside the playing clip's loop, -1 if none.
    double clipProgress(int track) const;
    const Project& project() const { return project_; }
    // Call after tracks/scenes are added or removed so per-track
    // playback state cannot point at the wrong track.
    void onStructureChanged() {
        pending_.clear();
        playingClips_.clear();
        clearVoices();
    }

    // Render interleaved stereo float (all tracks mixed, volume/pan/
    // mute/solo applied). Real-time safe-ish: no allocation after warm-up
    // except voice list growth (to be pooled in a later milestone).
    void render(float* interleavedStereo, int numFrames);

    // Per-track rendering for the app layer, which inserts hosted VST3
    // plugins into each track chain before the mixer stage:
    //   beginBlock(frames);
    //   for each track: renderTrack(t, buf, frames); run plugins with
    //                   blockMidiEvents() filtered to t; apply mixer;
    //   endBlock();
    // renderTrack output is raw (no volume/pan/mute/solo applied).
    void beginBlock(int numFrames);
    void renderTrack(int track, float* interleavedStereo, int numFrames);
    void endBlock();
    const std::vector<MidiNoteEvent>& blockMidiEvents() const {
        return blockMidi_;
    }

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
    int beatToOffset(double beat) const;

    Project& project_;
    double sampleRate_ = 48000.0;
    double positionBeats_ = 0.0;
    bool playing_ = false;
    std::vector<LaunchRequest> pending_;
    std::vector<PlayingClip> playingClips_; // per track, sized lazily
    std::vector<Voice> voices_;
    // Current block (between beginBlock and endBlock).
    int blockFrames_ = 0;
    double blockStartBeat_ = 0.0;
    double blockEndBeat_ = 0.0;
    std::vector<MidiNoteEvent> blockMidi_;
    std::vector<float> trackScratch_;
    bool allNotesOffPending_ = false;
};

} // namespace daw
