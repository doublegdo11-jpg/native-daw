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
            // Kill voices of a stopped/replaced clip on this track, and
            // tell hosted instruments so their notes do not hang.
            for (auto& v : voices_)
                if (v.track == r.track)
                    blockMidi_.push_back({MidiNoteEvent::Kind::NoteOff,
                                          r.track, beatToOffset(r.atBeat),
                                          v.pitch, 0.0f});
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
                double noteEnd = noteBeat + n.lengthBeat;
                if (noteBeat >= blockStart && noteBeat < blockEnd) {
                    voices_.push_back({t, n.pitch, 0.0,
                                       2.0 * kPi * midiToHz(n.pitch) / sampleRate_,
                                       n.velocity, noteEnd});
                    blockMidi_.push_back({MidiNoteEvent::Kind::NoteOn, t,
                                          beatToOffset(noteBeat), n.pitch,
                                          n.velocity});
                }
                if (noteEnd >= blockStart && noteEnd < blockEnd &&
                    noteBeat < blockEnd)
                    blockMidi_.push_back({MidiNoteEvent::Kind::NoteOff, t,
                                          beatToOffset(noteEnd), n.pitch,
                                          0.0f});
            }
        }
    }
}

int Engine::beatToOffset(double beat) const {
    if (blockFrames_ <= 0 || blockEndBeat_ <= blockStartBeat_) return 0;
    double frac = (beat - blockStartBeat_) / (blockEndBeat_ - blockStartBeat_);
    return std::clamp((int)std::lround(frac * blockFrames_), 0, blockFrames_ - 1);
}

void Engine::beginBlock(int numFrames) {
    blockFrames_ = numFrames;
    blockMidi_.clear();
    blockStartBeat_ = positionBeats_;
    const double beatsPerSample =
        sampleRate_ > 0 ? project_.tempoBpm / 60.0 / sampleRate_ : 0.0;
    blockEndBeat_ = playing_ ? blockStartBeat_ + beatsPerSample * numFrames
                             : blockStartBeat_;
    if (allNotesOffPending_) {
        allNotesOffPending_ = false;
        for (int t = 0; t < (int)project_.tracks.size(); ++t)
            blockMidi_.push_back({MidiNoteEvent::Kind::AllNotesOff, t, 0, 0, 0.0f});
    }
    if (!playing_ || sampleRate_ <= 0) return;
    applyLaunches(blockStartBeat_);
    scheduleNotesForBlock(blockStartBeat_, blockEndBeat_);
    std::sort(blockMidi_.begin(), blockMidi_.end(),
              [](const MidiNoteEvent& a, const MidiNoteEvent& b) {
                  return a.sampleOffset < b.sampleOffset;
              });
}

void Engine::renderTrack(int track, float* out, int numFrames) {
    std::fill(out, out + numFrames * 2, 0.0f);
    if (!playing_ || sampleRate_ <= 0) return;
    if (track < 0 || track >= (int)project_.tracks.size()) return;
    const double beatsPerSample = project_.tempoBpm / 60.0 / sampleRate_;
    // Voices are shared across tracks; each voice advances its phase only
    // when its own track renders, exactly once per block.
    for (int i = 0; i < numFrames; ++i) {
        double beat = blockStartBeat_ + beatsPerSample * i;
        float s = 0.0f;
        for (auto& v : voices_) {
            if (v.track != track || beat >= v.endBeat) continue;
            s += (float)std::sin(v.phase) * v.velocity * 0.25f;
            v.phase += v.phaseInc;
            if (v.phase > 2.0 * kPi) v.phase -= 2.0 * kPi;
        }
        out[i * 2] = s;
        out[i * 2 + 1] = s;
    }
}

void Engine::endBlock() {
    if (!playing_) return;
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [&](const Voice& v) {
                                     return v.endBeat <= blockEndBeat_;
                                 }),
                  voices_.end());
    positionBeats_ = blockEndBeat_;
}

void Engine::render(float* out, int numFrames) {
    std::fill(out, out + numFrames * 2, 0.0f);
    beginBlock(numFrames);
    if (playing_ && sampleRate_ > 0) {
        const bool anySolo = std::any_of(project_.tracks.begin(),
                                         project_.tracks.end(),
                                         [](const Track& t) { return t.solo; });
        if ((int)trackScratch_.size() < numFrames * 2)
            trackScratch_.assign((size_t)numFrames * 2, 0.0f);
        for (int t = 0; t < (int)project_.tracks.size(); ++t) {
            renderTrack(t, trackScratch_.data(), numFrames);
            const auto& track = project_.tracks[t];
            if (track.mute || (anySolo && !track.solo)) continue;
            const double angle = (track.pan + 1.0) * kPi / 4.0;
            const float gl = track.volume * (float)std::cos(angle);
            const float gr = track.volume * (float)std::sin(angle);
            for (int i = 0; i < numFrames; ++i) {
                out[i * 2] += trackScratch_[(size_t)i * 2] * gl;
                out[i * 2 + 1] += trackScratch_[(size_t)i * 2 + 1] * gr;
            }
        }
        for (int i = 0; i < numFrames * 2; ++i)
            out[i] = std::clamp(out[i], -1.0f, 1.0f);
    }
    endBlock();
}

} // namespace daw
