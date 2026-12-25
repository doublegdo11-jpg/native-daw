#include "Engine.h"
#include <algorithm>
#include <cmath>

namespace daw {
namespace {
constexpr double kPi = 3.14159265358979323846;
double midiToHz(int pitch) { return 440.0 * std::pow(2.0, (pitch - 69) / 12.0); }
} // namespace

void Engine::launchClip(int track, int scene, double quantiseBeats) {
    pending_.push_back({track, scene, nextLaunchBeat(positionBeats_, quantiseBeats)});
}

void Engine::launchScene(int scene, double quantiseBeats) {
    for (int t = 0; t < (int)project_.tracks.size(); ++t)
        launchClip(t, scene, quantiseBeats);
}

void Engine::stopAllClips(double quantiseBeats) {
    for (int t = 0; t < (int)project_.tracks.size(); ++t)
        launchClip(t, -1, quantiseBeats);
}

int Engine::playingScene(int track) const {
    if (track < 0 || track >= (int)playingClips_.size()) return -1;
    return playingClips_[track].scene;
}

bool Engine::hasPending(int track) const {
    for (auto& r : pending_)
        if (r.track == track) return true;
    return false;
}

int Engine::pendingScene(int track) const {
    int scene = -1;
    for (auto& r : pending_)
        if (r.track == track) scene = r.scene; // last request wins
    return scene;
}

double Engine::clipProgress(int track) const {
    int scene = playingScene(track);
    if (scene < 0 || track >= (int)project_.tracks.size()) return -1.0;
    const auto& slots = project_.tracks[track].clipSlots;
    if (scene >= (int)slots.size() || !slots[scene]) return -1.0;
    double len = slots[scene]->lengthBeats;
    if (len <= 0) return -1.0;
    double pos = std::fmod(positionBeats_ - playingClips_[track].startBeat, len);
    if (pos < 0) pos += len;
    return pos / len;
}

void Engine::applyLaunches(double beat) {
    playingClips_.resize(project_.tracks.size());
    std::vector<LaunchRequest> rest;
    for (auto& r : pending_) {
        if (r.track < 0 || r.track >= (int)project_.tracks.size())
            continue; // track deleted since the request: drop it
        if (r.atBeat <= beat + 1e-9) {
            playingClips_[r.track] = {r.scene, r.atBeat, 0.0};
            // Kill voices of a stopped/replaced clip on this track.
            voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                         [&](const Voice& v) { return v.track == r.track; }),
                          voices_.end());
        } else {
            rest.push_back(r);
        }
    }
    pending_.swap(rest);
}

void Engine::scheduleNotesForBlock(double blockStart, double blockEnd) {
    for (int t = 0; t < (int)project_.tracks.size(); ++t) {
        if (t >= (int)playingClips_.size()) break;
        auto& pc = playingClips_[t];
        if (pc.scene < 0) continue;
        const auto& track = project_.tracks[t];
        if (pc.scene >= (int)track.clipSlots.size()) continue;
        const auto& slot = track.clipSlots[pc.scene];
        if (!slot || slot->kind != ClipKind::Midi) continue;
        const Clip& clip = *slot;
        if (clip.lengthBeats <= 0) continue;

        // Walk loop iterations overlapping this block.
        double clipPosStart = blockStart - pc.startBeat;
        double firstLoop = std::floor(clipPosStart / clip.lengthBeats);
        for (double loop = firstLoop; ; ++loop) {
            double loopStartBeat = pc.startBeat + loop * clip.lengthBeats;
            if (loopStartBeat >= blockEnd) break;
            if (!clip.loop && loop > 0) break;
            for (const auto& n : clip.notes) {
                double noteBeat = loopStartBeat + n.startBeat;
                if (noteBeat >= blockStart && noteBeat < blockEnd) {
                    voices_.push_back({t, n.pitch, 0.0,
                                       2.0 * kPi * midiToHz(n.pitch) / sampleRate_,
                                       n.velocity, noteBeat + n.lengthBeat});
                }
            }
        }
    }
}

void Engine::render(float* out, int numFrames) {
    std::fill(out, out + numFrames * 2, 0.0f);
    if (!playing_ || sampleRate_ <= 0) return;

    const double beatsPerSample = project_.tempoBpm / 60.0 / sampleRate_;
    const double blockStart = positionBeats_;
    const double blockEnd = blockStart + beatsPerSample * numFrames;

    applyLaunches(blockStart);
    scheduleNotesForBlock(blockStart, blockEnd);

    const bool anySolo = std::any_of(project_.tracks.begin(), project_.tracks.end(),
                                     [](const Track& t) { return t.solo; });

    for (int i = 0; i < numFrames; ++i) {
        double beat = blockStart + beatsPerSample * i;
        float l = 0.0f, r = 0.0f;
        for (auto& v : voices_) {
            if (beat >= v.endBeat) continue;
            const auto& track = project_.tracks[v.track];
            if (track.mute || (anySolo && !track.solo)) continue;
            float s = (float)std::sin(v.phase) * v.velocity * 0.25f * track.volume;
            // Simple constant-power pan.
            double angle = (track.pan + 1.0) * kPi / 4.0;
            l += s * (float)std::cos(angle);
            r += s * (float)std::sin(angle);
            v.phase += v.phaseInc;
            if (v.phase > 2.0 * kPi) v.phase -= 2.0 * kPi;
        }
        out[i * 2] = std::clamp(l, -1.0f, 1.0f);
        out[i * 2 + 1] = std::clamp(r, -1.0f, 1.0f);
    }
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [&](const Voice& v) { return v.endBeat <= blockEnd; }),
                  voices_.end());
    positionBeats_ = blockEnd;
}

} // namespace daw
