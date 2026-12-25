#pragma once
// Minimal MemScan editor: 64x64 memory map with scan pointer, plus
// sliders for the seven parameters. Own dark palette, matching the DAW.
#include <JuceHeader.h>
#include "PluginProcessor.h"

class MemScanAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer {
public:
    explicit MemScanAudioProcessorEditor(MemScanAudioProcessor& processor);
    ~MemScanAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { repaint(); }
    struct Control {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>
            attachment;
    };

    MemScanAudioProcessor& processor_;
    std::vector<std::unique_ptr<Control>> controls_;
    juce::ToggleButton freeRunButton_{"Free Run"};
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        freeRunAttachment_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MemScanAudioProcessorEditor)
};
