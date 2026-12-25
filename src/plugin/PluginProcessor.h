#pragma once
// MemScan VST3 instrument: generative synth scanning a 4096-byte virtual
// memory (daw::MemScanEngine in the core). Address decides frequency,
// byte values decide gating/pan/jumps; erosion mutates the memory.
// Free-run scanning follows the host transport; MIDI notes strike the
// memory directly. Built to load in NativeDaw and in Ableton Live.
#include <JuceHeader.h>
#include "core/MemScan.h"

class MemScanAudioProcessor : public juce::AudioProcessor {
public:
    MemScanAudioProcessor();
    ~MemScanAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "MemScan"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    daw::MemScanEngine& engine() { return engine_; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    daw::MemScanEngine engine_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MemScanAudioProcessor)
};
