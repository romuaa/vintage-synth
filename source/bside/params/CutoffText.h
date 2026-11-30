#pragma once

// The cutoff parameter class (docs/architecture.md 9.9.5). `lower.filter.cutoff` and `upper.filter.cutoff` are
// CutoffParameters: an AudioParameterFloat that also knows the raw values of its own part's `chip.model` and
// `chip.variation`, so that the text (E2: the cutoff in Hz first, the register in parentheses) depends on them.
//
// E1c (this step): the class, its binding and the unbound defaults. The text is still the register value of the layout's
// own functions: getText and getValueForText are E2's (they add the Hz text and its typed forms). Per instance, never
// static: two processors with different models show different texts.

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <functional>

namespace bs
{
class CutoffParameter final : public juce::AudioParameterFloat
{
public:
    using juce::AudioParameterFloat::AudioParameterFloat;

    /** Binds the raw values of this part's `chip.model` and `chip.variation` (the pointers outlive this parameter: they are
        the same tree's). Message thread, once, from the processor's constructor, before any other thread reads the text. */
    void bind (const std::atomic<float>* chipModelRaw, const std::atomic<float>* chipVariationRaw) noexcept
    {
        model.store (chipModelRaw, std::memory_order_relaxed);
        variation.store (chipVariationRaw, std::memory_order_relaxed);
    }

    /** The chip model (0 Model A, 1 Model B) and the variation in percent as they are now: relaxed loads, any thread.
        Unbound (tests, a processor before binding): Model B, 50 %. */
    struct ModelAndVariation
    {
        int model = 1;
        double variationPercent = 50.0;
    };
    ModelAndVariation currentModelAndVariation() const noexcept
    {
        ModelAndVariation r;
        if (const auto* m = model.load (std::memory_order_relaxed))
            r.model = m->load (std::memory_order_relaxed) < 0.5f ? 0 : 1;
        if (const auto* v = variation.load (std::memory_order_relaxed))
            r.variationPercent = static_cast<double> (v->load (std::memory_order_relaxed));
        return r;
    }
    /** TEST ONLY: a text function that replaces getText (the normalised value in, the text out), so that a test can give the
        cutoff a text that depends on the model and variation before E2's real one exists (the editor must refresh a text
        that depends on them, 9.9.3.2). Set from the message thread before any other thread reads the text; empty: none. */
    void setTextOverrideForTests (std::function<juce::String (float)> f) { textOverride = std::move (f); }
    /** The layout's own text (the register value, Disp::Register) unless a test override is set. E2 replaces this body with the
        Hz text of 9.9.5. (AudioParameterFloat::getText is private, so the register text is made here the way the layout makes it.) */
    juce::String getText (float normalised, int) const override
    {
        return textOverride ? textOverride (normalised) : juce::String (juce::roundToInt (convertFrom0to1 (normalised)));
    }

    bool isBound() const noexcept { return model.load (std::memory_order_relaxed) != nullptr && variation.load (std::memory_order_relaxed) != nullptr; }

private:
    std::function<juce::String (float)> textOverride;
    std::atomic<const std::atomic<float>*> model { nullptr }, variation { nullptr };
};
} // namespace bs
