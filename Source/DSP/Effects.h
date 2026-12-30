#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
using Buf = juce::AudioBuffer<float>;
struct Region { int fx = 0, start = 0, end = 0, length = 2, trem = 0; float size = 0.6f, tone = 0.5f, level = 0.8f; };

namespace fx {
inline void reverb (Buf& b, double sr, float size) {
    juce::Reverb r; r.setSampleRate (sr);
    r.setParameters ({ size, 0.4f, 1.0f, 0.0f, 1.0f, 0.0f });
    if (b.getNumChannels() > 1) r.processStereo (b.getWritePointer (0), b.getWritePointer (1), b.getNumSamples());
    else r.processMono (b.getWritePointer (0), b.getNumSamples());
}
inline void colour (Buf& b, double sr, float tone, float level, int trem, double beat) {
    const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * (400.0f * std::pow (45.0f, tone)) / (float) sr);
    for (int c = 0; c < b.getNumChannels(); ++c) {
        float z = 0; auto* d = b.getWritePointer (c);
        for (int i = 0; i < b.getNumSamples(); ++i) {
            z += a * (d[i] - z);
            float g = level;
            if (trem > 0) g *= 0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * i / (beat / (1 << (trem - 1))));
            d[i] = z * g;
        }
    }
    const int f = juce::jmin (b.getNumSamples() / 2, (int) (sr * 0.005));
    b.applyGainRamp (0, f, 0.0f, 1.0f);
    b.applyGainRamp (b.getNumSamples() - f, f, 1.0f, 0.0f);
}
inline void apply (const Buf& dry, Buf& out, const Region& r, double sr, double bpm) {
    const int total = dry.getNumSamples(), ch = dry.getNumChannels();
    const int s = juce::jlimit (0, total, r.start), n = juce::jlimit (0, total - s, r.end - r.start);
    if (n < 32) return;
    const double beat = sr * 60.0 / bpm;
    const double beats[] = { 1, 2, 4, 8 }, divs[] = { 1.0, 0.5, 0.25, 0.125 }; // negra..1/32
    const int len = juce::jlimit (0, 3, r.length);
    Buf w; int at = s;
    if (r.fx == 0) {            // Backverb: cola invertida que sube hacia la palabra
        const int tail = (int) (beat * beats[len]);
        w.setSize (ch, n + tail); w.clear();
        for (int c = 0; c < ch; ++c) w.copyFrom (c, 0, dry, c, s, n);
        for (int c = 0; c < ch; ++c) w.reverse (c, 0, n);
        reverb (w, sr, r.size);
        w.reverse (0, w.getNumSamples());
        at = s - tail;          // termina donde termina la región
    } else if (r.fx == 1) {     // StutterVox
        const int slice = juce::jmax (32, (int) (beat * divs[len]));
        const int gate = juce::jmax (16, (int) (slice * (0.2f + 0.8f * r.size)));
        const int fade = juce::jmax (1, juce::jmin (gate / 4, (int) (sr * 0.003)));
        w.setSize (ch, n); w.clear();
        for (int c = 0; c < ch; ++c)
            for (int i = 0; i < n; ++i) {
                const int p = i % slice;
                if (p < gate) w.setSample (c, i, dry.getSample (c, s + p) * juce::jmin (1.0f, juce::jmin (p, gate - p) / (float) fade));
            }
        for (int c = 0; c < ch; ++c) out.clear (c, s, n);
    } else if (r.fx == 2) {     // ThrowVox: ecos ping-pong + reverb
        const int d = juce::jmax (32, (int) (beat * divs[len]));
        w.setSize (ch, n + d * 8); w.clear();
        float g = 1.0f;
        for (int k = 1; k <= 8; ++k) {
            g *= 0.3f + 0.55f * r.size;
            for (int c = 0; c < ch; ++c)
                w.addFrom (c, k * d, dry, c, s, n, g * (ch > 1 && (k % 2) != c ? 0.35f : 1.0f));
        }
        Buf v; v.makeCopyOf (w); reverb (v, sr, 0.7f);
        for (int c = 0; c < ch; ++c) w.addFrom (c, 0, v, c, 0, v.getNumSamples(), 0.3f);
    } else {                    // DeepVox: pitch abajo (granos) + saturación
        const double ratio = std::pow (2.0, -(2.0 + 10.0 * r.size) / 12.0);
        const int grain = (int) (sr * 0.05);
        w.setSize (ch, n);
        for (int c = 0; c < ch; ++c)
            for (int i = 0; i < n; ++i) {
                float y = 0;
                for (int k = 0; k < 2; ++k) {
                    const double ph = std::fmod (i / (double) grain + 0.5 * k, 1.0);
                    const double pos = juce::jlimit (0.0, n - 2.0, i + (1.0 - ratio) * (ph - 0.5) * grain);
                    const int a = (int) pos; const float fr = (float) (pos - a);
                    const float smp = dry.getSample (c, s + a) * (1 - fr) + dry.getSample (c, s + a + 1) * fr;
                    y += smp * (float) std::pow (std::sin (juce::MathConstants<double>::pi * ph), 2.0);
                }
                w.setSample (c, i, std::tanh (1.6f * y) * 0.8f);
            }
        for (int c = 0; c < ch; ++c) out.clear (c, s, n);
    }
    colour (w, sr, r.tone, r.level, r.trem, beat);
    const int from = juce::jmax (0, -at), dst = juce::jmax (0, at);
    const int count = juce::jmin (w.getNumSamples() - from, total - dst);
    for (int c = 0; c < ch && count > 0; ++c) out.addFrom (c, dst, w, c, from, count);
}
}
