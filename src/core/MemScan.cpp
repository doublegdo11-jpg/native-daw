#include "MemScan.h"
#include <algorithm>
#include <cmath>

namespace daw {
namespace {
constexpr double kPi = 3.14159265358979323846;
double midiToHz(int pitch) { return 440.0 * std::pow(2.0, (pitch - 69) / 12.0); }
// Address -> frequency, exponential across the whole memory, no scale.
double addressToHz(int addr) {
    return 40.0 * std::pow(2.0, (double)addr / MemScanEngine::kMemorySize * 5.0);
}
} // namespace

MemScanEngine::MemScanEngine() {
    buildMemory();
    memory_ = original_;
}

void MemScanEngine::buildMemory() {
    // Structured 4096 bytes, like a tiny process image:
    // .text (instruction-like), .rodata (sine table), .data (records),
    // heap (sparse bursts + dead zone), stack (descending pointers).
    for (int i = 0; i < kMemorySize; ++i) {
        uint8_t b = 0;
        if (i < 1024) { // .text
            uint32_t h = (uint32_t)i * 2654435761u;
            b = (uint8_t)(h >> 24);
            if (i % 16 == 0) b = 0x55;       // push rbp-ish markers
            if (i % 16 == 15) b = 0xc3;      // ret
        } else if (i < 2048) { // .rodata sine table
            double s = std::sin(2.0 * kPi * (i - 1024) / 1024.0);
            b = (uint8_t)std::lround((s * 0.5 + 0.5) * 255.0);
        } else if (i < 3072) { // .data records of 16 bytes
            int rec = (i - 2048) / 16, off = (i - 2048) % 16;
            b = off == 0 ? (uint8_t)(rec * 7) : (uint8_t)(rec * 31 + off * 17);
        } else if (i < 3584) { // heap: sparse bursts, then a dead zone
            if (i >= 3328 && i < 3456) b = 0; // dead zone (silence)
            else b = ((i * 1103515245u) >> 16) % 5 == 0
                         ? (uint8_t)((i * 12345u) >> 8) : 0;
        } else { // stack: descending pointer-like values
            int depth = (i - 3584) / 8, off = (i - 3584) % 8;
            uint64_t ptr = 0x00007fff00000000ull - (uint64_t)depth * 0x40ull;
            b = (uint8_t)(ptr >> (off * 8));
        }
        original_[(size_t)i] = b;
    }
}

void MemScanEngine::restoreMemory() {
    memory_ = original_;
    mutated_ = false;
}

void MemScanEngine::prepare(double sampleRate) {
    sampleRate_ = sampleRate > 0 ? sampleRate : 48000.0;
    voices_.clear();
    samplesUntilStep_ = 0.0;
}

float MemScanEngine::nextRandom() {
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    return (float)((rngState_ >> 8) & 0xffffff) / 8388608.0f - 1.0f;
}

void MemScanEngine::triggerVoice(double freq, float amp, float pan,
                                 double decaySec, bool noise) {
    if (voices_.size() > 64) voices_.erase(voices_.begin());
    Voice v;
    v.freq = freq;
    v.startFreq = freq * (1.0 + 2.0 * params_.punch);
    v.decaySamples = std::max(64.0, decaySec * sampleRate_);
    v.amp = amp;
    v.pan = std::clamp(pan, -1.0f, 1.0f);
    v.noise = noise;
    voices_.push_back(v);
}

void MemScanEngine::scanStep(float velocityScale) {
    const int addr = pointer_;
    const uint8_t byte = memory_[(size_t)addr];

    // Erosion: mutate a few bytes per step, scaled by the amount.
    if (params_.erosion > 0.01f) {
        int mutations = 1 + (int)(params_.erosion * 8.0f);
        for (int m = 0; m < mutations; ++m) {
            int pos = (int)((nextRandom() * 0.5f + 0.5f) * (kMemorySize - 1));
            memory_[(size_t)pos] ^= (uint8_t)(nextRandom() * 127.0f);
        }
        mutated_ = true;
    } else if (mutated_) {
        restoreMemory(); // erosion back to zero = RESTORE
    }

    const bool gate = byte != 0 &&
        ((byte * 37 + addr) % 100) < (int)(params_.density * 100.0f);
    if (gate) {
        const float amp = (0.15f + 0.85f * (byte / 255.0f)) * velocityScale;
        const float pan = ((addr % 64) / 63.0f * 2.0f - 1.0f) * 0.7f;
        const double decay = 0.22 * (1.0 - 0.6 * params_.punch);
        triggerVoice(addressToHz(addr), amp * 0.5f, pan, decay, false);
        if ((byte & 0x03) == 0) // sub landing on some bytes
            triggerVoice(32.0 + (addr % 24), amp * 0.9f, 0.0f,
                         0.35 * (1.0 - 0.5 * params_.punch), false);
        if ((byte & 0x80) && params_.chirichiri > 0.01f) // crackle grain
            triggerVoice(6000.0, params_.chirichiri * amp * 0.35f, -pan,
                         0.03, true);
    }

    // Pointer advance decided by the byte itself (1..8), wrapping.
    pointer_ = (pointer_ + 1 + (byte >> 5)) % kMemorySize;
}

void MemScanEngine::process(float* left, float* right, int numFrames,
                            const std::vector<MemScanMidi>& midi,
                            bool hostPlaying) {
    const double stepInterval = sampleRate_ / std::clamp(params_.rateHz, 0.1, 64.0);
    size_t midiIndex = 0;

    for (int i = 0; i < numFrames; ++i) {
        while (midiIndex < midi.size() && midi[midiIndex].sampleOffset <= i) {
            const auto& m = midi[midiIndex++];
            if (m.on) {
                // A note strikes the memory: burst at the note pitch plus
                // one scan step, pointer jumps by the pitch.
                triggerVoice(midiToHz(m.pitch), m.velocity * 0.6f, 0.0f,
                             0.3 * (1.0 - 0.6 * params_.punch), false);
                pointer_ = (pointer_ + m.pitch) % kMemorySize;
                scanStep(m.velocity);
            }
        }

        if (params_.freeRun && hostPlaying) {
            if (samplesUntilStep_ <= 0.0) {
                scanStep(1.0f);
                samplesUntilStep_ += stepInterval;
            }
            samplesUntilStep_ -= 1.0;
        }

        float l = 0.0f, r = 0.0f;
        for (auto& v : voices_) {
            const double t = v.ageSamples / v.decaySamples;
            if (t >= 1.0) continue;
            const double env = (1.0 - t) * (1.0 - t);
            float s;
            if (v.noise) {
                float white = nextRandom();
                s = white - v.noiseState; // crude highpass = chirichiri
                v.noiseState = white * 0.7f;
            } else {
                // Pitch drops from startFreq to freq (punch), then holds.
                const double f = v.freq + (v.startFreq - v.freq) *
                                     std::exp(-v.ageSamples / (0.02 * sampleRate_));
                v.phase += 2.0 * kPi * f / sampleRate_;
                if (v.phase > 2.0 * kPi) v.phase -= 2.0 * kPi;
                s = (float)std::sin(v.phase);
                // Punch saturation: pseudo-compression / distortion.
                s = (float)std::tanh(s * (1.0 + 2.0 * params_.punch));
            }
            s *= v.amp * (float)env;
            const double angle = (v.pan + 1.0) * kPi / 4.0;
            l += s * (float)std::cos(angle);
            r += s * (float)std::sin(angle);
            v.ageSamples += 1.0;
        }
        voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                     [](const Voice& v) {
                                         return v.ageSamples >= v.decaySamples;
                                     }),
                      voices_.end());

        // Sparse continuous crackle between steps.
        if (params_.chirichiri > 0.01f && hostPlaying &&
            nextRandom() > 1.0f - 0.0006f * params_.chirichiri) {
            float g = nextRandom() * params_.chirichiri * 0.12f;
            l += g;
            r -= g;
        }

        const float g = params_.gain;
        left[i] += (float)std::tanh(l * g * 1.4f) * 0.9f;
        right[i] += (float)std::tanh(r * g * 1.4f) * 0.9f;
    }
}

} // namespace daw
