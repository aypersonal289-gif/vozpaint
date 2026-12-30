#pragma once
#include "PluginProcessor.h"
static const juce::Colour kFx[] { juce::Colour (0xffa935ff), juce::Colour (0xff12d8e0), juce::Colour (0xffff1fa0), juce::Colour (0xffe8323c) };
static const char* kNames[] { "Backverb", "StutterVox", "ThrowVox", "DeepVox" };

struct Look : juce::LookAndFeel_V4 {
    Look() {
        setColour (juce::Slider::rotarySliderFillColourId, kFx[0]);
        setColour (juce::Slider::rotarySliderOutlineColourId, juce::Colour (0xff2a1d45));
        setColour (juce::Slider::thumbColourId, juce::Colours::white);
        setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff15102a));
        setColour (juce::ComboBox::outlineColourId, kFx[0]);
    }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& c, bool over, bool down) override {
        auto r = b.getLocalBounds().toFloat().reduced (1.5f);
        auto col = over || down ? c.brighter (0.2f) : c;
        g.setGradientFill ({ col.brighter (0.15f), 0, 0, col.darker (0.3f), 0, r.getBottom(), false });
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (col.brighter (0.6f).withAlpha (0.6f)); g.drawRoundedRectangle (r, 14.0f, 1.2f);
    }
};

struct View : juce::Component, private juce::Timer {
    VozProcessor& p; int sel = 0, active = -1; double zoom = 1, scroll = 0;
    juce::TextButton undo { "Undo" }, redo { "Redo" }, clear { "Clear all" }, help { "?" }, settings { "Sync BPM" },
        capture { "Capture" }, play { "Play" }, drag { "Drag out" }, tabs[4], zin { "+" }, zout { "-" };
    juce::Slider bpm, size, tone, level; juce::ComboBox length, trem;
    std::unique_ptr<juce::FileChooser> chooser;
    const juce::Rectangle<int> wave { 30, 205, 1040, 350 };

    View (VozProcessor& pr) : p (pr) {
        auto add = [this] (juce::Button& b, juce::Rectangle<int> r, juce::Colour c, std::function<void()> f) {
            addAndMakeVisible (b); b.setBounds (r); b.setColour (juce::TextButton::buttonColourId, c); b.onClick = f; };
        const juce::Colour dark (0xff17122a);
        add (undo, { 540, 14, 60, 30 }, dark, [this] { p.step (p.undo, p.redo); });
        add (redo, { 606, 14, 60, 30 }, dark, [this] { p.step (p.redo, p.undo); });
        add (clear, { 672, 14, 100, 30 }, dark, [this] { p.snapshot(); p.regions.clear(); active = -1; p.render(); });
        add (settings, { 910, 14, 90, 30 }, dark, [this] { p.syncBpm = true; });
        add (help, { 1006, 14, 40, 30 }, dark, [] { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "VOZPAINT",
            juce::String::fromUTF8 ("1. Capture, reproduce tu voz y pulsa Stop.\n2. Elige un efecto y arrastra sobre la onda.\n3. Clic: seleccionar regi\xc3\xb3n. Clic derecho: borrar.\n4. Play. Arrastra Drag out a FL Studio o haz clic para guardar WAV.")); });
        add (capture, { 500, 56, 160, 46 }, juce::Colour (0xff5a1830), [this] { p.toggleCapture(); active = -1; });
        add (play, { 668, 56, 180, 46 }, juce::Colour (0xff2c1760), [this] { p.pos = 0; p.playing = ! p.playing; });
        add (drag, { 856, 56, 214, 46 }, juce::Colour (0xffb06ae8), [this] { save(); });
        drag.addMouseListener (this, false);
        for (int i = 0; i < 4; ++i) { tabs[i].setButtonText (kNames[i]);
            add (tabs[i], { 30 + i * 262, 118, 250, 72 }, kFx[i].darker (1.2f), [this, i] { sel = i; active = -1; refresh(); }); }
        add (zout, { 980, 515, 36, 30 }, dark, [this] { zoom = juce::jmax (1.0, zoom / 2); scroll = juce::jmin (scroll, 1 - 1 / zoom); });
        add (zin, { 1022, 515, 36, 30 }, dark, [this] { zoom = juce::jmin (16.0, zoom * 2); });
        addAndMakeVisible (bpm); bpm.setSliderStyle (juce::Slider::IncDecButtons); bpm.setRange (40, 240, 1);
        bpm.setBounds (780, 14, 124, 30); bpm.setTextValueSuffix (" BPM");
        bpm.onValueChange = [this] { p.syncBpm = false; p.bpm = bpm.getValue(); p.render(); };
        length.addItemList ({ "Largo 1", "Largo 2", "Largo 3", "Largo 4" }, 1);
        trem.addItemList ({ "OFF", "1/4", "1/8", "1/16" }, 1);
        addAndMakeVisible (length); length.setBounds (300, 605, 130, 34);
        addAndMakeVisible (trem); trem.setBounds (740, 605, 120, 34);
        int x = 470;
        for (auto* s : { &size, &tone, &level }) {
            addAndMakeVisible (*s); s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0); s->setRange (0, 1);
            s->setBounds (x, 590, 90, 75); x = (x == 470 ? 600 : 900);
            s->onDragStart = [this] { if (active >= 0) p.snapshot(); };
            s->onValueChange = [this] { edit(); };
        }
        length.onChange = trem.onChange = [this] { if (active >= 0) p.snapshot(); edit(); };
        refresh(); startTimerHz (30);
    }
    Region current;
    void edit() {
        current.size = (float) size.getValue(); current.tone = (float) tone.getValue(); current.level = (float) level.getValue();
        current.length = length.getSelectedItemIndex(); current.trem = trem.getSelectedItemIndex();
        const juce::ScopedLock l (p.model);
        if (active >= 0 && active < (int) p.regions.size()) { p.regions[(size_t) active] = current; p.render(); }
    }
    void refresh() {
        if (active >= 0) current = p.regions[(size_t) active]; else current.fx = sel;
        size.setValue (current.size, juce::dontSendNotification); tone.setValue (current.tone, juce::dontSendNotification);
        level.setValue (current.level, juce::dontSendNotification);
        length.setSelectedItemIndex (current.length, juce::dontSendNotification);
        trem.setSelectedItemIndex (current.trem, juce::dontSendNotification);
        repaint();
    }
    int toSample (int x) const {
        const double f = scroll + juce::jlimit (0.0, 1.0, (x - wave.getX()) / (double) wave.getWidth()) / zoom;
        return (int) (f * p.dry.getNumSamples());
    }
    float toX (int s) const { return (float) (wave.getX() + (s / (double) juce::jmax (1, p.dry.getNumSamples()) - scroll) * zoom * wave.getWidth()); }
    bool painting = false; int anchor = 0;
    void mouseDown (const juce::MouseEvent& e) override {
        if (e.eventComponent != this || ! wave.contains (e.getPosition()) || p.dry.getNumSamples() == 0) return;
        const int s = toSample (e.x); active = -1;
        for (int i = (int) p.regions.size(); --i >= 0;)
            if (s >= p.regions[(size_t) i].start && s < p.regions[(size_t) i].end) { active = i; break; }
        if (e.mods.isPopupMenu()) {
            if (active >= 0) { p.snapshot(); p.regions.erase (p.regions.begin() + active); active = -1; p.render(); }
        } else if (active >= 0) sel = p.regions[(size_t) active].fx;
        else { painting = true; anchor = s; p.snapshot(); current.fx = sel; current.start = current.end = s;
               p.regions.push_back (current); active = (int) p.regions.size() - 1; }
        refresh();
    }
    void mouseDrag (const juce::MouseEvent& e) override {
        if (e.eventComponent == &drag) {
            if (e.getDistanceFromDragStart() > 10 && ! juce::DragAndDropContainer::isDragAndDropActive()) {
                auto f = juce::File::getSpecialLocation (juce::File::tempDirectory)
                             .getNonexistentChildFile ("VOZPAINT", ".wav");
                if (p.writeWav (f)) juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false);
            }
        } else if (painting && active >= 0) {
            const int s = toSample (e.x); auto& r = p.regions[(size_t) active];
            r.start = juce::jmin (anchor, s); r.end = juce::jmax (anchor, s); repaint();
        }
    }
    void mouseUp (const juce::MouseEvent&) override { if (painting) { painting = false; current = p.regions[(size_t) active]; p.render(); } }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override {
        scroll = juce::jlimit (0.0, 1 - 1 / zoom, scroll - w.deltaY * 0.2 / zoom); repaint(); }
    void save() {
        chooser = std::make_unique<juce::FileChooser> ("Exportar WAV", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("VOZPAINT.wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& c) { if (c.getResult() != juce::File()) p.writeWav (c.getResult()); });
    }
    void timerCallback() override {
        const double h = p.hostBpm;
        if (p.syncBpm && h > 0 && h != p.bpm) { p.bpm = h; p.render(); }
        bpm.setValue (p.bpm, juce::dontSendNotification);
        if (active >= (int) p.regions.size()) active = -1;
        capture.setButtonText (p.capturing ? "Stop " + juce::String (p.recorded / p.sr, 1) + " s" : "Capture");
        play.setButtonText (p.playing ? "Stop" : "Play"); repaint();
    }
    void paint (juce::Graphics& g) override {
        g.fillAll (juce::Colour (0xff05020d));
        auto all = getLocalBounds().toFloat().reduced (8);
        juce::ColourGradient rgb (kFx[0], 0, 0, kFx[2], 1100, 720, false); rgb.addColour (0.5, kFx[1]);
        g.setGradientFill (rgb);
        g.drawRoundedRectangle (all, 24, 4);
        g.setColour (kFx[0]); g.fillEllipse (95, 20, 100, 60); g.fillEllipse (180, 16, 24, 18);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (64.0f, juce::Font::bold | juce::Font::italic)));
        g.drawText ("VozPaint", 36, 24, 420, 80, juce::Justification::centredLeft);
        g.setColour (juce::Colour (0xff12101f)); g.fillRoundedRectangle (wave.toFloat(), 18);
        {
            juce::Graphics::ScopedSaveState clip (g); g.reduceClipRegion (wave);
            const juce::ScopedLock l (p.model);
            for (auto& r : p.regions) {
                g.setColour (kFx[r.fx & 3].withAlpha (0.35f));
                g.fillRect (toX (r.start), (float) wave.getY(), toX (r.end) - toX (r.start), (float) wave.getHeight());
            }
            g.setColour (juce::Colour (0xffc3b4ff));
            const int n = p.dry.getNumSamples(), mid = wave.getCentreY();
            for (int x = wave.getX(); n > 0 && x < wave.getRight(); ++x) {
                const int a = toSample (x), b = juce::jmin (n, juce::jmax (a + 1, toSample (x + 1)));
                if (a >= n) break;
                const float m = p.dry.getMagnitude (a, b - a) * 140.0f;
                g.drawVerticalLine (x, mid - m - 0.5f, mid + m + 0.5f);
            }
            if (n == 0) g.drawText ("Pulsa Capture y reproduce tu voz", wave, juce::Justification::centred);
            else if (p.playing) g.fillRect (toX (p.pos), (float) wave.getY(), 2.0f, (float) wave.getHeight());
        }
        g.setColour (juce::Colour (0xff100c1f)); g.fillRoundedRectangle (30, 575, 1040, 120, 18);
        g.setColour (kFx[sel]); g.drawRoundedRectangle (30, 575, 1040, 120, 18, 1.5f);
        g.setFont (juce::Font (juce::FontOptions (24.0f, juce::Font::bold)));
        g.drawText (kNames[sel], 55, 610, 200, 40, juce::Justification::centredLeft);
        g.setColour (juce::Colours::white); g.setFont (juce::Font (juce::FontOptions (15.0f)));
        const char* sizeName[] { "Size", "Gate", "Feedback", "Pitch" };
        const juce::String names[] { "Length", sizeName[sel], "Tone", "Tremolo", "Level" };
        const int xs[] { 365, 515, 645, 800, 945 };
        for (int i = 0; i < 5; ++i) g.drawText (names[i], xs[i] - 50, 668, 100, 20, juce::Justification::centred);
    }
};

class VozEditor : public juce::AudioProcessorEditor {
    Look look; View view;
public:
    VozEditor (VozProcessor& p) : AudioProcessorEditor (p), view (p) {
        setLookAndFeel (&look); addAndMakeVisible (view); view.setSize (1100, 720);
        setResizable (true, true); setResizeLimits (770, 504, 1650, 1080);
        getConstrainer()->setFixedAspectRatio (1100.0 / 720.0); setSize (1100, 720);
    }
    ~VozEditor() override { setLookAndFeel (nullptr); }
    void resized() override { view.setTransform (juce::AffineTransform::scale (getWidth() / 1100.0f)); }
};
