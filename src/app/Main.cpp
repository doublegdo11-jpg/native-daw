// NativeDaw JUCE app layer.
// - Opens the default audio device (WASAPI on Windows; ASIO selectable in
//   the audio settings dialog) and feeds daw::Engine from the callback.
// - Session view UI: track headers (name/colour/volume/pan/mute/solo),
//   clip slots (empty / has clip / playing / launch pending), scene
//   launch buttons, transport (play/stop, tempo, position, quantise).
//   Dark theme with its own palette; layout is functional, not a copy of
//   any existing DAW's artwork.
// - Muse bridge: UDP server on 127.0.0.1:11412, JSON commands handled by
//   daw::Bridge in the core (allowlist). See tools/muse_daw.py.
// - Registers the VST3 plugin format for the next milestone.
//
// Threading: one recursive mutex serialises project/engine access between
// the audio callback, the message thread (UI) and the bridge thread.
// That is fine at skeleton scale; lock-free handoff is a later milestone.
#include <JuceHeader.h>
#include "core/Bridge.h"
#include "core/Engine.h"
#include "core/Model.h"
#include <mutex>

namespace {

// ---- palette (own colours, not copied from any existing DAW) ----
const juce::Colour kBg        { 0xff171a20 };
const juce::Colour kPanel     { 0xff21262f };
const juce::Colour kPanelEdge { 0xff39414e };
const juce::Colour kCellEmpty { 0xff1b1f26 };
const juce::Colour kText      { 0xffe9edf2 };
const juce::Colour kMuted     { 0xff98a2b0 };
const juce::Colour kAccent    { 0xff2dd4bf };

juce::Colour trackColour(const daw::Track& t, int index) {
    if (t.colorRgb != 0)
        return juce::Colour(0xff000000u | t.colorRgb);
    static const uint32_t palette[] = {
        0xff2dd4bf, 0xfff0735c, 0xfff2b544, 0xff9b7ede,
        0xff4fa8e0, 0xff8fce4f, 0xffe06aa8, 0xff5c7df0,
    };
    return juce::Colour(palette[index % 8]);
}

daw::Project makeDemoProject() {
    daw::Project p;
    p.name = "Demo";
    p.tempoBpm = 124.0;
    p.addScene("Intro");
    p.addScene("Main");
    p.addScene("Break");
    const char* names[] = {"Bass", "Chords", "Lead", "Arp"};
    const int roots[] = {36, 48, 60, 72};
    for (int i = 0; i < 4; ++i) {
        daw::Track t;
        t.name = names[i];
        p.addTrack(t);
        for (int s = 0; s < 3; ++s) {
            if (i == 3 && s == 0) continue; // one empty slot in the demo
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

// UDP server thread for the Muse bridge. Localhost only: binds to
// 127.0.0.1 and additionally drops datagrams from any other sender.
class BridgeServer : public juce::Thread {
public:
    explicit BridgeServer(std::function<std::string(const std::string&)> handler)
        : juce::Thread("MuseBridge"), handler_(std::move(handler)) {}

    ~BridgeServer() override { stop(); }

    bool start(int port) {
        port_ = port;
        listening_ = socket_.bindToPort(port, "127.0.0.1");
        if (listening_)
            startThread();
        return listening_;
    }
    void stop() {
        socket_.shutdown();
        stopThread(1000);
    }
    bool listening() const { return listening_; }
    int port() const { return port_; }

    void run() override {
        std::vector<char> buffer(65536);
        while (!threadShouldExit()) {
            if (socket_.waitUntilReady(true, 200) <= 0)
                continue;
            juce::String senderIp;
            int senderPort = 0;
            int bytes = socket_.read(buffer.data(), (int)buffer.size(), false,
                                     senderIp, senderPort);
            if (bytes <= 0)
                continue;
            if (senderIp != "127.0.0.1")
                continue; // localhost only
            std::string request(buffer.data(), (size_t)bytes);
            std::string reply = handler_(request);
            socket_.write(senderIp, senderPort, reply.data(), (int)reply.size());
        }
    }

private:
    std::function<std::string(const std::string&)> handler_;
    juce::DatagramSocket socket_;
    bool listening_ = false;
    int port_ = 0;
};

class MainComponent : public juce::Component,
                      public juce::AudioIODeviceCallback,
                      private juce::Timer {
public:
    MainComponent()
        : project_(makeDemoProject()), engine_(project_), bridge_(project_, engine_),
          bridgeServer_([this](const std::string& req) {
              std::lock_guard<std::recursive_mutex> lock(mutex_);
              return bridge_.handle(req);
          }) {
        // VST3 hosting registration (scan/instantiate comes in milestone 3).
        formatManager_.addDefaultFormats(); // includes VST3 when JUCE_PLUGINHOST_VST3=1

        auto styleButton = [](juce::TextButton& b) {
            b.setColour(juce::TextButton::buttonColourId, kPanel);
            b.setColour(juce::TextButton::buttonOnColourId, kAccent.darker(0.35f));
            b.setColour(juce::TextButton::textColourOffId, kText);
            b.setColour(juce::TextButton::textColourOnId, juce::Colours::black);
        };

        playButton_.setButtonText("Play");
        styleButton(playButton_);
        playButton_.onClick = [this] {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            if (engine_.playing()) engine_.stop(); else engine_.play();
        };
        addAndMakeVisible(playButton_);

        tempoSlider_.setSliderStyle(juce::Slider::LinearHorizontal);
        tempoSlider_.setRange(40.0, 240.0, 0.5);
        tempoSlider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        tempoSlider_.setColour(juce::Slider::thumbColourId, kAccent);
        tempoSlider_.setColour(juce::Slider::trackColourId, kAccent.withAlpha(0.45f));
        tempoSlider_.setColour(juce::Slider::backgroundColourId, kPanelEdge);
        tempoSlider_.onValueChange = [this] {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            project_.tempoBpm = tempoSlider_.getValue();
        };
        addAndMakeVisible(tempoSlider_);

        tempoLabel_.setColour(juce::Label::textColourId, kText);
        tempoLabel_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(tempoLabel_);

        positionLabel_.setColour(juce::Label::textColourId, kMuted);
        positionLabel_.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(positionLabel_);

        quantiseBox_.addItem("Quantise: 1 bar", 1);
        quantiseBox_.addItem("Quantise: 1 beat", 2);
        quantiseBox_.addItem("Quantise: none", 3);
        quantiseBox_.setSelectedId(1, juce::dontSendNotification);
        quantiseBox_.setColour(juce::ComboBox::backgroundColourId, kPanel);
        quantiseBox_.setColour(juce::ComboBox::textColourId, kText);
        quantiseBox_.setColour(juce::ComboBox::outlineColourId, kPanelEdge);
        addAndMakeVisible(quantiseBox_);

        addTrackButton_.setButtonText("+ Track");
        styleButton(addTrackButton_);
        addTrackButton_.onClick = [this] {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            daw::Track t;
            t.name = "Track " + std::to_string(project_.tracks.size() + 1);
            project_.addTrack(t);
            engine_.onStructureChanged();
            structureDirty_ = true;
        };
        addAndMakeVisible(addTrackButton_);

        addSceneButton_.setButtonText("+ Scene");
        styleButton(addSceneButton_);
        addSceneButton_.onClick = [this] {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            project_.addScene("Scene " + std::to_string(project_.scenes.size() + 1));
            engine_.onStructureChanged();
            structureDirty_ = true;
        };
        addAndMakeVisible(addSceneButton_);

        bridgeLabel_.setColour(juce::Label::textColourId, kMuted);
        bridgeLabel_.setFont(juce::Font(juce::FontOptions(12.0f)));
        addAndMakeVisible(bridgeLabel_);

        bridgeServer_.start(daw::Bridge::kDefaultPort);
        bridgeLabel_.setText(
            bridgeServer_.listening()
                ? "Muse bridge: UDP 127.0.0.1:" + juce::String(bridgeServer_.port()) +
                      "   |   click clip = launch, empty slot / stop row = stop, "
                      "right-click clip = delete"
                : "Muse bridge: FAILED to bind UDP 127.0.0.1:" +
                      juce::String(bridgeServer_.port()),
            juce::dontSendNotification);

        rebuildHeaders();
        setSize(1020, 640);
        deviceManager_.initialiseWithDefaultDevices(0, 2);
        deviceManager_.addAudioCallback(this);
        startTimerHz(30);
    }

    ~MainComponent() override {
        stopTimer();
        bridgeServer_.stop();
        deviceManager_.removeAudioCallback(this);
    }

    // ---- layout geometry ----
    static constexpr int kMargin = 10;
    static constexpr int kTransportH = 48;
    static constexpr int kHeaderH = 108;
    static constexpr int kSceneColW = 140;
    static constexpr int kCellH = 56;
    static constexpr int kStopRowH = 28;
    static constexpr int kStatusH = 24;
    static constexpr int kGap = 6;

    int trackColWidth(int nTracks) const {
        int avail = getWidth() - kMargin * 2 - kSceneColW - kGap;
        return juce::jmax(96, avail / juce::jmax(1, nTracks));
    }
    juce::Rectangle<int> headerRect(int t, int nTracks) const {
        int w = trackColWidth(nTracks);
        return {kMargin + t * w, kMargin + kTransportH + kGap, w - kGap, kHeaderH};
    }
    juce::Rectangle<int> cellRect(int t, int s, int nTracks) const {
        int w = trackColWidth(nTracks);
        int y = kMargin + kTransportH + kGap + kHeaderH + kGap + s * (kCellH + kGap);
        return {kMargin + t * w, y, w - kGap, kCellH};
    }
    juce::Rectangle<int> sceneRect(int s, int nTracks) const {
        int x = kMargin + nTracks * trackColWidth(nTracks) + kGap - kGap;
        int y = kMargin + kTransportH + kGap + kHeaderH + kGap + s * (kCellH + kGap);
        return {x, y, kSceneColW, kCellH};
    }
    juce::Rectangle<int> stopRect(int t, int nTracks, int nScenes) const {
        int w = trackColWidth(nTracks);
        int y = kMargin + kTransportH + kGap + kHeaderH + kGap +
                nScenes * (kCellH + kGap);
        return {kMargin + t * w, y, w - kGap, kStopRowH};
    }

    void resized() override {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        auto area = getLocalBounds().reduced(kMargin);
        auto transport = area.removeFromTop(kTransportH);
        playButton_.setBounds(transport.removeFromLeft(110).reduced(0, 6));
        transport.removeFromLeft(14);
        tempoSlider_.setBounds(transport.removeFromLeft(190).reduced(0, 12));
        tempoLabel_.setBounds(transport.removeFromLeft(96));
        positionLabel_.setBounds(transport.removeFromLeft(190));
        quantiseBox_.setBounds(transport.removeFromLeft(150).reduced(0, 8));
        transport.removeFromLeft(10);
        addTrackButton_.setBounds(transport.removeFromLeft(84).reduced(0, 6));
        transport.removeFromLeft(6);
        addSceneButton_.setBounds(transport.removeFromLeft(84).reduced(0, 6));

        bridgeLabel_.setBounds(kMargin, getHeight() - kStatusH - 4,
                               getWidth() - kMargin * 2, kStatusH);

        const int nTracks = (int)project_.tracks.size();
        for (int t = 0; t < nTracks && t < (int)headers_.size(); ++t) {
            auto h = headerRect(t, nTracks);
            auto& hdr = headers_[(size_t)t];
            // name is painted; controls sit under it
            hdr.volume->setBounds(h.getX() + 34, h.getY() + 44, h.getWidth() - 42, 18);
            hdr.pan->setBounds(h.getX() + 34, h.getY() + 66, h.getWidth() - 42, 18);
            hdr.mute->setBounds(h.getX() + 8, h.getY() + kHeaderH - 24, 34, 18);
            hdr.solo->setBounds(h.getX() + 48, h.getY() + kHeaderH - 24, 34, 18);
        }
    }

    void paint(juce::Graphics& g) override {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        g.fillAll(kBg);
        const int nTracks = (int)project_.tracks.size();
        const int nScenes = (int)project_.scenes.size();
        const bool flash = (juce::Time::getMillisecondCounter() / 280) % 2 == 0;

        // transport panel
        g.setColour(kPanel);
        g.fillRoundedRectangle(
            juce::Rectangle<int>(kMargin, kMargin, getWidth() - kMargin * 2, kTransportH)
                .toFloat(),
            6.0f);

        for (int t = 0; t < nTracks; ++t) {
            const auto& track = project_.tracks[(size_t)t];
            juce::Colour colour = trackColour(track, t);

            // header
            auto h = headerRect(t, nTracks);
            g.setColour(kPanel);
            g.fillRoundedRectangle(h.toFloat(), 6.0f);
            g.setColour(colour);
            g.fillRoundedRectangle(
                juce::Rectangle<int>(h.getX(), h.getY(), h.getWidth(), 7).toFloat(), 3.0f);
            g.setColour(kText);
            g.setFont(juce::Font(juce::FontOptions(15.0f).withStyle("Bold")));
            g.drawText(track.name, h.getX() + 8, h.getY() + 12, h.getWidth() - 16, 20,
                       juce::Justification::centredLeft, true);
            g.setColour(kMuted);
            g.setFont(juce::Font(juce::FontOptions(11.0f)));
            g.drawText(track.isMidi ? "MIDI" : "Audio", h.getX() + 8, h.getY() + 30,
                       h.getWidth() - 16, 14, juce::Justification::centredLeft, true);
            g.drawText("VOL", h.getX() + 8, h.getY() + 44, 26, 18,
                       juce::Justification::centredLeft);
            g.drawText("PAN", h.getX() + 8, h.getY() + 66, 26, 18,
                       juce::Justification::centredLeft);

            // clip slots
            for (int s = 0; s < nScenes; ++s) {
                auto cell = cellRect(t, s, nTracks);
                const auto& slot = track.clipSlots[(size_t)s];
                bool playing = engine_.playingScene(t) == s && engine_.playing();
                bool pending = engine_.hasPending(t) && engine_.pendingScene(t) == s;
                if (!slot) {
                    g.setColour(kCellEmpty);
                    g.fillRoundedRectangle(cell.toFloat(), 5.0f);
                    g.setColour(kPanelEdge);
                    g.drawRoundedRectangle(cell.toFloat().reduced(0.5f), 5.0f, 1.0f);
                    g.setColour(kMuted.withAlpha(0.5f));
                    g.setFont(juce::Font(juce::FontOptions(16.0f)));
                    g.drawText("+", cell, juce::Justification::centred);
                    continue;
                }
                g.setColour(playing ? colour : colour.withAlpha(0.28f));
                g.fillRoundedRectangle(cell.toFloat(), 5.0f);
                if (pending && flash) {
                    g.setColour(juce::Colours::white);
                    g.drawRoundedRectangle(cell.toFloat().reduced(1.0f), 5.0f, 2.0f);
                }
                g.setColour(playing ? juce::Colours::black : kText);
                g.setFont(juce::Font(juce::FontOptions(13.0f).withStyle("Bold")));
                g.drawText(juce::String::fromUTF8("\xe2\x96\xb6 ") + slot->name,
                           cell.getX() + 8, cell.getY() + 6, cell.getWidth() - 16, 20,
                           juce::Justification::centredLeft, true);
                g.setFont(juce::Font(juce::FontOptions(11.0f)));
                g.setColour(playing ? juce::Colours::black.withAlpha(0.7f) : kMuted);
                juce::String sub = juce::String(slot->lengthBeats, 0) + " beats";
                if (!slot->loop) sub += "  (one-shot)";
                if (pending) sub += "  ...launching";
                g.drawText(sub, cell.getX() + 8, cell.getY() + 28, cell.getWidth() - 16, 16,
                           juce::Justification::centredLeft, true);
                if (playing) {
                    double prog = engine_.clipProgress(t);
                    if (prog >= 0.0) {
                        g.setColour(juce::Colours::black.withAlpha(0.55f));
                        g.fillRect(cell.getX() + 6, cell.getBottom() - 8,
                                   (int)((cell.getWidth() - 12) * prog), 3);
                    }
                }
            }

            // stop button row
            auto stop = stopRect(t, nTracks, nScenes);
            g.setColour(kPanel);
            g.fillRoundedRectangle(stop.toFloat(), 5.0f);
            g.setColour(kMuted);
            g.setFont(juce::Font(juce::FontOptions(12.0f)));
            g.drawText(juce::String::fromUTF8("\xe2\x96\xa0"), stop,
                       juce::Justification::centred);
        }

        // scene launch buttons
        for (int s = 0; s < nScenes; ++s) {
            auto r = sceneRect(s, nTracks);
            g.setColour(kPanel);
            g.fillRoundedRectangle(r.toFloat(), 5.0f);
            g.setColour(kPanelEdge);
            g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 5.0f, 1.0f);
            g.setColour(kAccent);
            g.setFont(juce::Font(juce::FontOptions(14.0f)));
            g.drawText(juce::String::fromUTF8("\xe2\x96\xb6"), r.getX() + 8, r.getY(),
                       20, r.getHeight(), juce::Justification::centredLeft);
            g.setColour(kText);
            g.setFont(juce::Font(juce::FontOptions(13.0f).withStyle("Bold")));
            g.drawText(project_.scenes[(size_t)s].name, r.getX() + 30, r.getY(),
                       r.getWidth() - 36, r.getHeight(),
                       juce::Justification::centredLeft, true);
        }
    }

    void mouseDown(const juce::MouseEvent& e) override {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        const int nTracks = (int)project_.tracks.size();
        const int nScenes = (int)project_.scenes.size();
        const double quantise = quantiseBeats();
        for (int s = 0; s < nScenes; ++s)
            if (sceneRect(s, nTracks).contains(e.getPosition())) {
                engine_.launchScene(s, quantise);
                if (!engine_.playing()) engine_.play();
                repaint();
                return;
            }
        for (int t = 0; t < nTracks; ++t) {
            if (stopRect(t, nTracks, nScenes).contains(e.getPosition())) {
                engine_.launchClip(t, -1, quantise);
                repaint();
                return;
            }
            for (int s = 0; s < nScenes; ++s) {
                if (!cellRect(t, s, nTracks).contains(e.getPosition()))
                    continue;
                auto& slot = project_.tracks[(size_t)t].clipSlots[(size_t)s];
                if (e.mods.isRightButtonDown()) {
                    slot = std::nullopt; // right-click deletes the clip
                } else if (slot) {
                    engine_.launchClip(t, s, quantise);
                    if (!engine_.playing()) engine_.play();
                } else {
                    engine_.launchClip(t, -1, quantise); // empty slot stops track
                }
                repaint();
                return;
            }
        }
    }

    // AudioIODeviceCallback
    void audioDeviceAboutToStart(juce::AudioIODevice* device) override {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        engine_.setSampleRate(device->getCurrentSampleRate());
    }
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext(const float* const*, int,
                                          float* const* output, int numOutputs,
                                          int numFrames,
                                          const juce::AudioIODeviceCallbackContext&) override {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if ((int)scratch_.size() < numFrames * 2)
            scratch_.assign((size_t)numFrames * 2, 0.0f);
        engine_.render(scratch_.data(), numFrames);
        for (int ch = 0; ch < numOutputs; ++ch)
            for (int i = 0; i < numFrames; ++i)
                output[ch][i] = scratch_[(size_t)i * 2 + (ch < 2 ? ch : 1)];
    }

private:
    struct HeaderControls {
        std::unique_ptr<juce::Slider> volume, pan;
        std::unique_ptr<juce::TextButton> mute, solo;
    };

    double quantiseBeats() const {
        switch (quantiseBox_.getSelectedId()) {
            case 2: return 1.0;
            case 3: return 0.0;
            default: return (double)project_.beatsPerBar;
        }
    }

    std::string structureSignature() const {
        std::string sig = std::to_string(project_.tracks.size()) + "/" +
                          std::to_string(project_.scenes.size());
        for (auto& t : project_.tracks) sig += "|" + t.name;
        for (auto& s : project_.scenes) sig += "#" + s.name;
        return sig;
    }

    // Caller holds mutex_ (recursive, so resized() below is safe).
    void rebuildHeaders() {
        headers_.clear();
        for (int t = 0; t < (int)project_.tracks.size(); ++t) {
            HeaderControls hdr;
            auto makeSlider = [this](double lo, double hi, double value) {
                auto s = std::make_unique<juce::Slider>();
                s->setSliderStyle(juce::Slider::LinearHorizontal);
                s->setRange(lo, hi, 0.01);
                s->setValue(value, juce::dontSendNotification);
                s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
                s->setColour(juce::Slider::thumbColourId, kText);
                s->setColour(juce::Slider::trackColourId, kAccent.withAlpha(0.5f));
                s->setColour(juce::Slider::backgroundColourId, kPanelEdge);
                addAndMakeVisible(*s);
                return s;
            };
            hdr.volume = makeSlider(0.0, 1.25, project_.tracks[(size_t)t].volume);
            hdr.pan = makeSlider(-1.0, 1.0, project_.tracks[(size_t)t].pan);
            hdr.volume->onValueChange = [this, t] {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                if (t < (int)project_.tracks.size())
                    project_.tracks[(size_t)t].volume =
                        (float)headers_[(size_t)t].volume->getValue();
            };
            hdr.pan->onValueChange = [this, t] {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                if (t < (int)project_.tracks.size())
                    project_.tracks[(size_t)t].pan =
                        (float)headers_[(size_t)t].pan->getValue();
            };
            auto makeToggle = [this](const char* text, bool state, juce::Colour on) {
                auto b = std::make_unique<juce::TextButton>(text);
                b->setClickingTogglesState(true);
                b->setToggleState(state, juce::dontSendNotification);
                b->setColour(juce::TextButton::buttonColourId, kCellEmpty);
                b->setColour(juce::TextButton::buttonOnColourId, on);
                b->setColour(juce::TextButton::textColourOffId, kMuted);
                b->setColour(juce::TextButton::textColourOnId, juce::Colours::black);
                addAndMakeVisible(*b);
                return b;
            };
            hdr.mute = makeToggle("M", project_.tracks[(size_t)t].mute,
                                  juce::Colour(0xfff2b544));
            hdr.solo = makeToggle("S", project_.tracks[(size_t)t].solo, kAccent);
            hdr.mute->onClick = [this, t] {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                if (t < (int)project_.tracks.size())
                    project_.tracks[(size_t)t].mute =
                        headers_[(size_t)t].mute->getToggleState();
            };
            hdr.solo->onClick = [this, t] {
                std::lock_guard<std::recursive_mutex> lock(mutex_);
                if (t < (int)project_.tracks.size())
                    project_.tracks[(size_t)t].solo =
                        headers_[(size_t)t].solo->getToggleState();
            };
            headers_.push_back(std::move(hdr));
        }
        lastSignature_ = structureSignature();
        structureDirty_ = false;
        resized();
    }

    void timerCallback() override {
        {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            if (structureDirty_ || structureSignature() != lastSignature_)
                rebuildHeaders();
            // sync controls from model (bridge may have changed them)
            playButton_.setButtonText(engine_.playing() ? "Stop" : "Play");
            if (!tempoSlider_.isMouseOverOrDragging())
                tempoSlider_.setValue(project_.tempoBpm, juce::dontSendNotification);
            tempoLabel_.setText(juce::String(project_.tempoBpm, 1) + " BPM",
                                juce::dontSendNotification);
            double pos = engine_.positionBeats();
            int bar = (int)(pos / project_.beatsPerBar) + 1;
            int beat = (int)std::fmod(pos, (double)project_.beatsPerBar) + 1;
            positionLabel_.setText(juce::String(project_.beatsPerBar) + "/4   Bar " +
                                       juce::String(bar) + "  Beat " + juce::String(beat),
                                   juce::dontSendNotification);
            for (int t = 0; t < (int)headers_.size() &&
                            t < (int)project_.tracks.size(); ++t) {
                auto& hdr = headers_[(size_t)t];
                const auto& track = project_.tracks[(size_t)t];
                if (!hdr.volume->isMouseOverOrDragging())
                    hdr.volume->setValue(track.volume, juce::dontSendNotification);
                if (!hdr.pan->isMouseOverOrDragging())
                    hdr.pan->setValue(track.pan, juce::dontSendNotification);
                hdr.mute->setToggleState(track.mute, juce::dontSendNotification);
                hdr.solo->setToggleState(track.solo, juce::dontSendNotification);
            }
        }
        repaint();
    }

    daw::Project project_;
    daw::Engine engine_;
    daw::Bridge bridge_;
    std::recursive_mutex mutex_;
    BridgeServer bridgeServer_;
    juce::AudioDeviceManager deviceManager_;
    juce::AudioPluginFormatManager formatManager_;
    juce::TextButton playButton_, addTrackButton_, addSceneButton_;
    juce::Slider tempoSlider_;
    juce::Label tempoLabel_, positionLabel_, bridgeLabel_;
    juce::ComboBox quantiseBox_;
    std::vector<HeaderControls> headers_;
    std::string lastSignature_;
    bool structureDirty_ = false;
    std::vector<float> scratch_;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

class NativeDawApplication : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override { return "NativeDaw"; }
    const juce::String getApplicationVersion() override { return "0.2.0"; }
    void initialise(const juce::String&) override {
        mainWindow_.reset(new MainWindow(getApplicationName()));
    }
    void shutdown() override { mainWindow_ = nullptr; }

private:
    class MainWindow : public juce::DocumentWindow {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, kBg, DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
            setResizable(true, true);
            setResizeLimits(760, 480, 10000, 10000);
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
