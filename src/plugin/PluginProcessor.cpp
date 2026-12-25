#include "PluginProcessor.h"
#include "PluginEditor.h"

MemScanAudioProcessor::MemScanAudioProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "MemScanState", createLayout()) {}

juce::AudioProcessorValueTreeState::ParameterLayout
MemScanAudioProcessor::createLayout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"rate", 1}, "Scan Rate",
        NormalisableRange<float>(0.5f, 32.0f, 0.01f, 0.5f), 8.0f,
        AudioParameterFloatAttributes().withLabel("Hz")));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"density", 1}, "Density",
        NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.65f));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"erosion", 1}, "Erosion",
        NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.2f));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"chirichiri", 1}, "Chirichiri",
        NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.6f));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"punch", 1}, "Punch",
        NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.6f));
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{"gain", 1}, "Gain",
        NormalisableRange<float>(0.0f, 1.0f, 0.01f), 0.8f));
    layout.add(std::make_unique<AudioParameterBool>(
        ParameterID{"freerun", 1}, "Free Run", true));
    return layout;
}

void MemScanAudioProcessor::prepareToPlay(double sampleRate, int) {
    engine_.prepare(sampleRate);
}

bool MemScanAudioProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() ||
           out == juce::AudioChannelSet::mono();
}

void MemScanAudioProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                         juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals noDenormals;

    daw::MemScanParams p;
    p.rateHz = apvts.getRawParameterValue("rate")->load();
    p.density = apvts.getRawParameterValue("density")->load();
    p.erosion = apvts.getRawParameterValue("erosion")->load();
    p.chirichiri = apvts.getRawParameterValue("chirichiri")->load();
    p.punch = apvts.getRawParameterValue("punch")->load();
    p.gain = apvts.getRawParameterValue("gain")->load();
    p.freeRun = apvts.getRawParameterValue("freerun")->load() > 0.5f;
    engine_.setParams(p);

    // Free-run follows the host transport. No playhead (some hosts /
    // standalone) counts as playing so the scan is audible.
    bool hostPlaying = true;
    if (auto* playHead = getPlayHead())
        if (auto pos = playHead->getPosition())
            hostPlaying = pos->getIsPlaying();

    std::vector<daw::MemScanMidi> events;
    for (const auto meta : midi) {
        const auto msg = meta.getMessage();
        if (msg.isNoteOn())
            events.push_back({meta.samplePosition, msg.getNoteNumber(),
                              msg.getFloatVelocity(), true});
        else if (msg.isNoteOff())
            events.push_back({meta.samplePosition, msg.getNoteNumber(),
                              0.0f, false});
    }

    const int numFrames = buffer.getNumSamples();
    // Instrument: replace the input rather than processing it.
    buffer.clear();
    if (buffer.getNumChannels() >= 2) {
        engine_.process(buffer.getWritePointer(0), buffer.getWritePointer(1),
                        numFrames, events, hostPlaying);
    } else if (buffer.getNumChannels() == 1) {
        std::vector<float> right((size_t)numFrames, 0.0f);
        engine_.process(buffer.getWritePointer(0), right.data(), numFrames,
                        events, hostPlaying);
    }
}

juce::AudioProcessorEditor* MemScanAudioProcessor::createEditor() {
    return new MemScanAudioProcessorEditor(*this);
}

void MemScanAudioProcessor::getStateInformation(juce::MemoryBlock& destData) {
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary(*xml, destData);
}

void MemScanAudioProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (auto xml = getXmlFromBinary(data, sizeInBytes))
        if (xml->hasTagName(apvts.state.getType()))
            apvts.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new MemScanAudioProcessor();
}
