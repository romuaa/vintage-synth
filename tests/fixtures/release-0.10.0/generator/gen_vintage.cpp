// Usage: gen_vintage <output directory>
#include "Gen0100.h"
#include "vintage/PluginProcessor.h"

int main (int argc, char** argv)
{
    if (argc != 2)
    {
        std::fprintf (stderr, "usage: gen_vintage <output directory>\n");
        return 1;
    }
    juce::ScopedJuceInitialiser_GUI init;
    gen0100::generate<vs::VintageSynthProcessor> (juce::File (juce::String::fromUTF8 (argv[1])), "vintage");
    return 0;
}
