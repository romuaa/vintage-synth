// Usage: gen_bside <output directory>
#include "Gen0100.h"
#include "bside/PluginProcessor.h"

int main (int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf (stderr, "usage: gen_bside <output directory>\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI init;
    gen0100::generate<bs::BSideProcessor> (juce::File (juce::String::fromUTF8 (argv[1])), "bside");
    return 0;
}
