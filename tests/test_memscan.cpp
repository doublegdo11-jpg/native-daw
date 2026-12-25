// Asserts must stay live even in Release builds (CI): some have side effects.
#undef NDEBUG
// Offline tests for the MemScan engine (4096-byte memory-scan synth).
#include "../src/core/MemScan.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

static double renderRms(daw::MemScanEngine& e, int frames, bool playing,
                        const std::vector<daw::MemScanMidi>& midi = {}) {
    std::vector<float> l((size_t)frames, 0.0f), r((size_t)frames, 0.0f);
    e.process(l.data(), r.data(), frames, midi, playing);
    double sum = 0;
    for (int i = 0; i < frames; ++i)
        sum += (double)l[i] * l[i] + (double)r[i] * r[i];
    return std::sqrt(sum / (frames * 2));
}

int main() {
    // Free-run while host plays: sound comes out.
    {
        daw::MemScanEngine e;
        e.prepare(48000.0);
        double rms = renderRms(e, 48000, true);
        std::printf("memscan free-run RMS = %.4f\n", rms);
        assert(rms > 0.01);
        assert(e.pointer() != 0); // scan advanced
    }
    // Host stopped + no MIDI: silence (scan clock holds still).
    {
        daw::MemScanEngine e;
        e.prepare(48000.0);
        double rms = renderRms(e, 48000, false);
        std::printf("memscan stopped RMS = %.6f\n", rms);
        assert(rms < 1e-6);
        assert(e.pointer() == 0);
    }
    // MIDI note triggers even when stopped / free-run off.
    {
        daw::MemScanEngine e;
        e.prepare(48000.0);
        auto p = e.params();
        p.freeRun = false;
        e.setParams(p);
        std::vector<daw::MemScanMidi> midi = {{0, 36, 1.0f, true}};
        double rms = renderRms(e, 24000, false, midi);
        std::printf("memscan midi-trigger RMS = %.4f\n", rms);
        assert(rms > 0.01);
    }
    // Deterministic: same memory + params = same output.
    {
        daw::MemScanEngine a, b;
        a.prepare(48000.0);
        b.prepare(48000.0);
        std::vector<float> la(24000, 0.0f), ra(24000, 0.0f);
        std::vector<float> lb(24000, 0.0f), rb(24000, 0.0f);
        a.process(la.data(), ra.data(), 24000, {}, true);
        b.process(lb.data(), rb.data(), 24000, {}, true);
        for (int i = 0; i < 24000; ++i)
            assert(la[i] == lb[i] && ra[i] == rb[i]);
    }
    // Density 0 + chirichiri 0: scan steps make no sound.
    {
        daw::MemScanEngine e;
        e.prepare(48000.0);
        auto p = e.params();
        p.density = 0.0f;
        p.chirichiri = 0.0f;
        e.setParams(p);
        double rms = renderRms(e, 48000, true);
        std::printf("memscan density-0 RMS = %.6f\n", rms);
        assert(rms < 1e-6);
    }
    // Erosion mutates memory; erosion back to 0 restores it.
    {
        daw::MemScanEngine e;
        e.prepare(48000.0);
        auto before = e.memory();
        auto p = e.params();
        p.erosion = 1.0f;
        e.setParams(p);
        renderRms(e, 48000, true);
        assert(e.memory() != before);
        p.erosion = 0.0f;
        e.setParams(p);
        renderRms(e, 4800, true);
        assert(e.memory() == before);
    }
    std::printf("all memscan tests passed\n");
    return 0;
}
