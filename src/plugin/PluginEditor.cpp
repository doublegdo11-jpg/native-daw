#include "PluginEditor.h"

namespace {
const juce::Colour kBg{0xff171a20};
const juce::Colour kPanel{0xff21262f};
const juce::Colour kText{0xffe9edf2};
const juce::Colour kMuted{0xff98a2b0};
const juce::Colour kAccent{0xff2dd4bf};
} // namespace

MemScanAudioProcessorEditor::MemScanAudioProcessorEditor(
    MemScanAudioProcessor& processor)
    : AudioProcessorEditor(processor), processor_(processor) {
    const struct {
        const char* id;
        const char* label;
    } params[] = {{"rate", "Scan Rate"}, {"density", "Density"},
                  {"erosion", "Erosion"}, {"chirichiri", "Chirichiri"},
                  {"punch", "Punch"},     {"gain", "Gain"}};
    for (auto& param : params) {
        auto control = std::make_unique<Control>();
        control->label.setText(param.label, juce::dontSendNotification);
        control->label.setColour(juce::Label::textColourId, kMuted);
        control->label.setFont(juce::Font(juce::FontOptions(12.0f)));
        addAndMakeVisible(control->label);
        control->slider.setSliderStyle(juce::Slider::LinearHorizontal);
        control->slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 56, 18);
        control->slider.setColour(juce::Slider::thumbColourId, kAccent);
        control->slider.setColour(juce::Slider::trackColourId,
                                  kAccent.withAlpha(0.45f));
        control->slider.setColour(juce::Slider::textBoxTextColourId, kText);
        control->slider.setColour(juce::Slider::textBoxOutlineColourId,
                                  juce::Colours::transparentBlack);
        addAndMakeVisible(control->slider);
        control->attachment =
            std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(
                processor_.apvts, param.id, control->slider);
        controls_.push_back(std::move(control));
    }
    freeRunButton_.setColour(juce::ToggleButton::textColourId, kText);
    freeRunButton_.setColour(juce::ToggleButton::tickColourId, kAccent);
    addAndMakeVisible(freeRunButton_);
    freeRunAttachment_ =
        std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor_.apvts, "freerun", freeRunButton_);

    setSize(560, 420);
    startTimerHz(15);
}

void MemScanAudioProcessorEditor::resized() {
    auto area = getLocalBounds().reduced(14);
    area.removeFromTop(34); // title, painted
    auto mapArea = area.removeFromLeft(300);
    juce::ignoreUnused(mapArea);
    area.removeFromLeft(14);
    for (auto& control : controls_) {
        control->label.setBounds(area.removeFromTop(16));
        control->slider.setBounds(area.removeFromTop(26));
        area.removeFromTop(6);
    }
    freeRunButton_.setBounds(area.removeFromTop(26));
}

void MemScanAudioProcessorEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kText);
    g.setFont(juce::Font(juce::FontOptions(18.0f).withStyle("Bold")));
    g.drawText("MemScan", 14, 8, 300, 24, juce::Justification::centredLeft);
    g.setColour(kMuted);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText("4096-byte memory scan synth", 120, 12, 260, 18,
               juce::Justification::centredLeft);

    // Memory map: 64x64 bytes, brightness = value, pointer highlighted.
    const auto map = juce::Rectangle<int>(14, 48, 300, 300);
    g.setColour(kPanel);
    g.fillRoundedRectangle(map.toFloat(), 6.0f);
    const auto& memory = processor_.engine().memory();
    const int pointer = processor_.engine().pointer();
    const float cell = map.getWidth() / 64.0f;
    for (int i = 0; i < daw::MemScanEngine::kMemorySize; ++i) {
        const int x = i % 64, y = i / 64;
        const uint8_t byte = memory[(size_t)i];
        if (byte == 0) continue;
        g.setColour(kAccent.withAlpha(0.12f + 0.88f * (byte / 255.0f)));
        g.fillRect(map.getX() + x * cell, map.getY() + y * cell, cell, cell);
    }
    g.setColour(juce::Colours::white);
    g.drawRect(map.getX() + (pointer % 64) * cell - 1.0f,
               map.getY() + (pointer / 64) * cell - 1.0f, cell + 2.0f,
               cell + 2.0f, 1.5f);
    g.setColour(kMuted);
    g.setFont(juce::Font(juce::FontOptions(11.0f)));
    g.drawText("addr 0x" + juce::String::toHexString(pointer).paddedLeft('0', 4),
               map.getX(), map.getBottom() + 6, 200, 16,
               juce::Justification::centredLeft);
}
