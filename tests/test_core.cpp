// Asserts must stay live even in Release builds (CI): some have side effects.
#undef NDEBUG
// Offline tests for the core model + engine. No JUCE, no audio device.
#include "../src/core/Engine.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

static float rms(const std::vector<float>& v) {
    double s = 0;
    for (float x : v) s += (double)x * x;
    return (float)std::sqrt(s / (double)v.size());
}

int main() {
    // Quantisation
    assert(daw::nextLaunchBeat(0.0, 4.0) == 0.0);
    assert(daw::nextLaunchBeat(0.1, 4.0) == 4.0);
    assert(daw::nextLaunchBeat(3.9, 1.0) == 4.0);
    assert(daw::nextLaunchBeat(2.5, 0.0) == 2.5);

    daw::Project p;
    p.tempoBpm = 120.0; // 1 beat = 0.5 s
    p.addScene("Scene 1");
    daw::Track t;
    t.name = "Synth";
    p.addTrack(t);
    daw::Clip clip;
    clip.name = "C major arp";
    clip.lengthBeats = 4.0;
    clip.notes = {{60, 0.0, 1.0, 0.9f}, {64, 1.0, 1.0, 0.9f},
                  {67, 2.0, 1.0, 0.9f}, {72, 3.0, 1.0, 0.9f}};
    p.tracks[0].clipSlots[0] = clip;

    daw::Engine e(p);
    e.setSampleRate(48000.0);

    std::vector<float> buf(48000 * 2, 0.0f); // 1 second = 2 beats
    e.render(buf.data(), 48000);
    assert(rms(buf) == 0.0f); // not playing yet

    e.play();
    e.launchClip(0, 0, 0.0);
    e.render(buf.data(), 48000);
    float level = rms(buf);
    std::printf("playing RMS = %.4f, position = %.2f beats\n", level, e.positionBeats());
    assert(level > 0.01f);
    assert(std::abs(e.positionBeats() - 2.0) < 1e-6);

    // Mute silences the track.
    p.tracks[0].mute = true;
    std::fill(buf.begin(), buf.end(), 0.0f);
    e.render(buf.data(), 48000);
    assert(rms(buf) == 0.0f);

    // Stop resets position.
    e.stop();
    assert(e.positionBeats() == 0.0);

    std::printf("all core tests passed\n");
    return 0;
}
