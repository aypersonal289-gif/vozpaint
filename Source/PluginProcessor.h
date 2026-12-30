#pragma once
#include "DSP/Effects.h"
class VozProcessor : public juce::AudioProcessor {
public:
    VozProcessor() : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo())
                                                     .withOutput ("Out", juce::AudioChannelSet::stereo())) {
        addParameter (mix = new juce::AudioParameterFloat (juce::ParameterID { "mix", 1 }, "Mix", 0.0f, 1.0f, 1.0f));
    }
    // modelo (hilo de mensajes, protegido por model)
    juce::CriticalSection model;
    Buf dry, wet; std::vector<Region> regions; std::vector<std::vector<Region>> undo, redo;
    double sr = 44100, bpm = 140; bool syncBpm = true;
    std::atomic<bool> capturing { false }, playing { false };
    std::atomic<int> recorded { 0 }, pos { 0 };
    std::atomic<double> hostBpm { 0 };
    juce::AudioParameterFloat* mix;

    void snapshot() { const juce::ScopedLock l (model); undo.push_back (regions); redo.clear(); }
    void step (std::vector<std::vector<Region>>& from, std::vector<std::vector<Region>>& to) {
        const juce::ScopedLock l (model);
        if (from.empty()) return;
        to.push_back (regions); regions = from.back(); from.pop_back(); render();
    }
    void render() {
        const juce::ScopedLock l (model);
        Buf out; out.makeCopyOf (dry);
        for (auto& r : regions) fx::apply (dry, out, r, sr, bpm);
        const juce::SpinLock::ScopedLockType s (swap);
        std::swap (wet, out);
    }
    void toggleCapture() {
        playing = false;
        if (! capturing) { recorded = 0; capturing = true; return; }
        capturing = false;
        const juce::ScopedLock l (model);
        const juce::SpinLock::ScopedLockType s (swap); // espera al bloque de audio
        dry.setSize (rec.getNumChannels(), recorded.load());
        for (int c = 0; c < dry.getNumChannels(); ++c) dry.copyFrom (c, 0, rec, c, 0, dry.getNumSamples());
        wet.makeCopyOf (dry); regions.clear(); undo.clear(); redo.clear(); pos = 0;
    }
    bool writeWav (const juce::File& f) {
        const juce::ScopedLock l (model);
        if (wet.getNumSamples() == 0) return false;
        f.deleteFile();
        auto os = f.createOutputStream();
        if (os == nullptr) return false;
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (os.get(), sr, (unsigned) wet.getNumChannels(), 24, {}, 0));
        if (w == nullptr) return false;
        os.release();
        return w->writeFromAudioSampleBuffer (wet, 0, wet.getNumSamples());
    }
    void prepareToPlay (double rate, int) override {
        capturing = playing = false;
        const juce::ScopedLock l (model);
        if (dry.getNumSamples() > 0 && rate != sr) { // remuestrea el audio guardado
            const double k = sr / rate;
            Buf n (dry.getNumChannels(), (int) (dry.getNumSamples() / k));
            for (int c = 0; c < n.getNumChannels(); ++c) { juce::LagrangeInterpolator ip; ip.process (k, dry.getReadPointer (c), n.getWritePointer (c), n.getNumSamples(), dry.getNumSamples(), 0); }
            dry = std::move (n);
            for (auto& r : regions) { r.start = (int) (r.start / k); r.end = (int) (r.end / k); }
            undo.clear(); redo.clear();
        }
        sr = rate;
        rec.setSize (juce::jmax (1, getTotalNumInputChannels()), (int) (rate * 60)); // máx. 60 s
        render();
    }
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& b) const override {
        auto o = b.getMainOutputChannelSet();
        return o == b.getMainInputChannelSet() && (o == juce::AudioChannelSet::mono() || o == juce::AudioChannelSet::stereo());
    }
    void processBlock (Buf& buf, juce::MidiBuffer&) override {
        juce::ScopedNoDenormals nd;
        bool host = false; juce::int64 hostPos = 0;
        if (auto* ph = getPlayHead())
            if (auto p = ph->getPosition()) {
                if (auto b = p->getBpm()) hostBpm = *b;
                if (auto t = p->getTimeInSamples()) hostPos = *t;
                host = p->getIsPlaying();
            }
        const juce::SpinLock::ScopedTryLockType s (swap);
        if (! s.isLocked()) return;
        const int n = buf.getNumSamples();
        if (capturing) {
            const int at = recorded, k = juce::jmin (n, rec.getNumSamples() - at);
            for (int c = 0; c < rec.getNumChannels() && k > 0; ++c) rec.copyFrom (c, at, buf, c, 0, k);
            recorded = at + juce::jmax (0, k);
            return;
        }
        const int len = wet.getNumSamples();
        if (! playing || len == 0) return;
        int p = host ? (int) (hostPos % len) : pos.load(); // sincronizado con el DAW, en bucle
        const float m = *mix;
        for (int i = 0; i < n; ++i, p = (p + 1) % len)
            for (int c = 0; c < buf.getNumChannels(); ++c)
                buf.setSample (c, i, m * wet.getSample (juce::jmin (c, wet.getNumChannels() - 1), p)
                                   + (1 - m) * dry.getSample (juce::jmin (c, dry.getNumChannels() - 1), p));
        pos = p;
    }
    void getStateInformation (juce::MemoryBlock& mb) override {
        const juce::ScopedLock l (model);
        juce::MemoryOutputStream o (mb, false);
        o.writeDouble (sr); o.writeDouble (bpm); o.writeBool (syncBpm); o.writeFloat (*mix);
        o.writeInt ((int) regions.size());
        for (auto& r : regions) o.write (&r, sizeof (Region));
        o.writeInt (dry.getNumChannels()); o.writeInt (dry.getNumSamples());
        for (int c = 0; c < dry.getNumChannels(); ++c) o.write (dry.getReadPointer (c), sizeof (float) * (size_t) dry.getNumSamples());
    }
    void setStateInformation (const void* data, int size) override {
        const juce::ScopedLock l (model);
        juce::MemoryInputStream in (data, (size_t) size, false);
        const double saved = in.readDouble(); bpm = in.readDouble(); syncBpm = in.readBool(); *mix = in.readFloat();
        const int nr = in.readInt();
        if (nr < 0 || nr > 10000) return;
        regions.resize ((size_t) nr);
        for (auto& r : regions) in.read (&r, sizeof (Region));
        const int ch = in.readInt(), len = in.readInt();
        if (ch < 0 || ch > 2 || len < 0 || (juce::int64) ch * len * 4 > size) return;
        const double now = sr; sr = saved;
        { const juce::SpinLock::ScopedLockType s (swap);
          dry.setSize (ch, len);
          for (int c = 0; c < ch; ++c) in.read (dry.getWritePointer (c), len * 4);
          wet.makeCopyOf (dry); }
        prepareToPlay (now, 0);
    }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "VOZPAINT"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
private:
    Buf rec; juce::SpinLock swap;
};
