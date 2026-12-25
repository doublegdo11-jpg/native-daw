// NativeDaw JUCE app layer (milestone 1 skeleton).
// - Opens the default audio device (WASAPI on Windows; ASIO selectable in
//   the audio settings dialog) and feeds daw::Engine from the callback.
// - Shows a minimal session grid: tracks x scenes, click a cell to launch.
// - Registers the VST3 plugin format with JUCE's format manager so the
//   next milestone can scan/instantiate plugins into track chains.
// NOTE: not compile-verified on this Linux VM (no JUCE checkout / GUI deps);
// build on Windows with Visual Studio or via GitHub Actions (see README).
#include <JuceHeader.h>
#include "core/Engine.h"
#include "core/Model.h"

namespace {

daw::Project makeDemoProject() {
    daw::Project p;
    p.name = "Demo";
    p.tempoBpm = 124.0;
    p.addScene("Intro");
    p.addScene("Main");
    const char* names[] = {"Bass", "Chords", "Lead"};
    const int roots[] = {36, 48, 60};
    for (int i = 0; i < 3; ++i) {
        daw::Track t;
        t.name = names[i];
        p.addTrack(t);
        for (int s = 0; s < 2; ++s) {
            daw::Clip c;
            c.name = juce::String(names[i]).toStdString() + " " + std::to_string(s + 1);
            c.lengthBeats = 4.0;
            for (int n = 0; n < 4; ++n)
                c.notes.push_back({roots[i] + (n % 2) * 7 + s * 2, (double)n, 0.9, 0.8f});
            p.tracks[i].clipSlots[s] = c;
        }
    }
    return p;
}

class MainComponent : public juce::Component,
                      public juce::AudioIODeviceCallback {
public:
    MainComponent() : project_(makeDemoProject()), engine_(project_) {
        // VST3 hosting registration (scan/instantiate comes in milestone 3).
        formatManager_.addDefaultFormats(); // includes VST3 when JUCE_PLUGINHOST_VST3=1

        playButton_.setButtonText("Play");
        playButton_.onClick = [this] {
            if (engine_.playing()) { engine_.stop(); playButton_.setButtonText("Play"); }
            else { engine_.play(); playButton_.setButtonText("Stop"); }
        };
        addAndMakeVisible(playButton_);

        for (int t = 0; t < (int)project_.tracks.size(); ++t)
            for (int s = 0; s < (int)project_.scenes.size(); ++s) {
                auto* b = clipButtons_.add(new juce::TextButton(
                    project_.tracks[t].clipSlots[s]->name));
                b->onClick = [this, t, s] { engine_.launchClip(t, s, 4.0); }; // 1-bar quantise
                addAndMakeVisible(b);
            }

        setSize(720, 420);
        deviceManager_.initialiseWithDefaultDevices(0, 2);
        deviceManager_.addAudioCallback(this);
    }

    ~MainComponent() override { deviceManager_.removeAudioCallback(this); }

    void resized() override {
        auto area = getLocalBounds().reduced(12);
        playButton_.setBounds(area.removeFromTop(36).removeFromLeft(120));
        area.removeFromTop(8);
        const int cols = (int)project_.tracks.size();
        const int rows = (int)project_.scenes.size();
        const int cw = area.getWidth() / juce::jmax(1, cols);
        const int ch = 64;
        int idx = 0;
        for (int t = 0; t < cols; ++t)
            for (int s = 0; s < rows; ++s)
                clipButtons_[idx++]->setBounds(area.getX() + t * cw + 4,
                                                area.getY() + s * (ch + 8), cw - 8, ch);
    }

    // AudioIODeviceCallback
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        engine_.setSampleRate(device->getCurrentSampleRate());
    }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int,
                                          float* const* output, int numOutputs,
                                          int numFrames,
                                          const juce::AudioIODeviceCallbackContext&) override {
        scratch_.assign((size_t)numFrames * 2, 0.0f);
        engine_.render(scratch_.data(), numFrames);
        for (int ch = 0; ch < numOutputs; ++ch)
            for (int i = 0; i < numFrames; ++i)
                output[ch][i] = scratch_[(size_t)i * 2 + (ch < 2 ? ch : 1)];
    }

private:
    daw::Project project_;
    daw::Engine engine_;
    juce::AudioDeviceManager deviceManager_;
    juce::AudioPluginFormatManager formatManager_;
    juce::TextButton playButton_;
    juce::OwnedArray<juce::TextButton> clipButtons_;
    std::vector<float> scratch_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

class NativeDawApplication : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "NativeDaw"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }
    void initialise(const juce::String&) override {
        mainWindow_.reset(new MainWindow(getApplicationName()));
    }
    void shutdown() override { mainWindow_ = nullptr; }

private:
    class MainWindow : public juce::DocumentWindow {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, juce::Colours::darkgrey, DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
            centreWithSize(getWidth(), getHeight());
            setVisible(true);
        }
        void closeButtonPressed() override {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };
    std::unique_ptr<MainWindow> mainWindow_;
};

} // namespace

START_JUCE_APPLICATION(NativeDawApplication)
