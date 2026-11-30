#pragma once

// The cutoff parameter class (docs/architecture.md 9.9.5). `lower.filter.cutoff` and `upper.filter.cutoff` are
// CutoffParameters: an AudioParameterFloat that also knows the raw values of its own part's `chip.model` and
// `chip.variation`, so that the text (E2: the cutoff in Hz first, the register in parentheses) depends on them.
//
// The class, its binding and the unbound defaults (E1c); the text functions getText and getValueForText (E2, CutoffText.cpp).
// Per instance, never static: two processors with different models show different texts.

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
        cutoff a text that depends on the model and variation (the editor must refresh such a text, 9.9.3.2). Set from the message thread before any other thread reads the text; empty: none. */
    void setTextOverrideForTests (std::function<juce::String (float)> f) { textOverride = std::move (f); }
    /** The cutoff in Hz first, then the register in parentheses: "2.41 kHz (1100)" (9.9.5). The model and variation are the
        bound ones at the moment of the call (relaxed loads, any thread); unbound: Model B, 50 %. A test override replaces it. */
    juce::String getText (float normalised, int) const override;

    /** Typed text to the normalised value, in the order of 9.9.5: a number in parentheses is a register (with a unit inside
        them, "(2.4 kHz)", a frequency); a number with a unit ("hz", "hertz", "khz", "kilohertz", "k"; any case, spaces
        allowed) is a frequency (the lowest register reaching it, F23); a bare number is a register; no number, text naming
        nan or inf, a non-finite number, or text longer than 256 characters: the default. "." or "," is the decimal mark
        ("2,4 kHz" is 2.4 kHz; "2,400 Hz" is 2.4 Hz); digits grouped by one space and three digits before a unit are one
        number ("12 000 Hz"). ASCII and a few space characters only, so the locale does not matter. Any thread, no
        allocation of its own. */
    float getValueForText (const juce::String& text) const override;

    bool isBound() const noexcept { return model.load (std::memory_order_relaxed) != nullptr && variation.load (std::memory_order_relaxed) != nullptr; }

private:
    std::function<juce::String (float)> textOverride;
    std::atomic<const std::atomic<float>*> model { nullptr }, variation { nullptr };
};
} // namespace bs
