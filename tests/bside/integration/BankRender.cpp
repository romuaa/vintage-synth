// Hidden: renders B-Side's factory bank for the audition (docs/bside-factory-sounds.md) through the real preset path,
// one standard phrase per program (by category), and measures every program.
//   VS_RENDER_DIR=<dir> build/<dir>/tests/bside/BSideTests "Render bside_bank*"
// Output in $VS_RENDER_DIR (nothing is written without it; never the repository), 48 kHz / 24 bit:
//   <slot>-<name>.wav       one file per program (64): the phrase plus up to 4 s of its release (H7: the kick half's phrase, then the snare half's)
//   bside_audition.wav      all 64 programs in slot order with 0.4 s of silence between them
//   bside_index.txt         start time, slot, name and category of every program in the audition file
//   bside_audition_new.wav  the 48 new programs C1 to H8 only, in slot order, with 0.4 s between them
//   bside_index_new.txt     the index of that file
//   bside_kit.wav           the kit phrase: B1 to B3 and the nine new drums F3 to G3, each played in turn (four hits 0.25 s apart, then 0.5 s of silence)
//   bside_kit_index.txt     the index of the kit file
//   bside_metrics.tsv       the measurement table (BankSound.h has the definitions; dev_dB is the peak's for percussion and H7, and its
//                           chord columns are the two-key chord's; H7 has a row per half, each with the phrase of its own key range)
// The table is also printed to the console whether or not VS_RENDER_DIR is set. The audition files are never rendered by a default
// run (the test is hidden: tag [.render]).
// With VS_BANK_DIR=<folder of program files named like the factory files> the programs are read from that folder and
// applied with PresetManager::applyProgram instead of coming from the embedded bank: the developer's loop for measuring a
// draft without rebuilding (the committed bank is always the embedded one).
#include <catch2/catch_test_macros.hpp>

#include "BankSound.h"

#include <cstdio>
#include <algorithm>

using namespace bsbank;

namespace
{
juce::String fmt (double v, int decimals = 2) { return juce::String (v, decimals); }
} // namespace

TEST_CASE ("Render bside_bank audition and measurements", "[.render]")
{
    const auto dir = renderDir();
    if (dir != juce::File())
        dir.createDirectory();

    const auto folder = juce::SystemStats::getEnvironmentVariable ("VS_BANK_DIR", {});
    vs::presets::Bank folderBank;
    if (folder.isNotEmpty())
    {
        Rig schemaRig (-1);
        std::vector<juce::MemoryBlock> blocks;
        std::vector<vs::presets::FactoryFile> files;
        for (const auto& f : juce::File (folder).findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            blocks.emplace_back();
            REQUIRE (f.loadFileAsData (blocks.back()));
        }
        size_t i = 0;
        for (const auto& f : juce::File (folder).findChildFiles (juce::File::findFiles, false, "*.json"))
        {
            files.push_back ({ f.getFileName(), static_cast<const char*> (blocks[i].getData()), blocks[i].getSize() });
            ++i;
        }
        juce::StringArray errors;
        folderBank = vs::presets::makeBankFromFiles (schemaRig.schema(), "Folder", files, &errors);
        INFO (errors.joinIntoString ("; "));
        REQUIRE (errors.isEmpty());
    }
    const auto& bank = folder.isNotEmpty() ? folderBank : factoryBank();
    const auto rigFor = [&] (int slot, bool limiter) {
        return std::make_unique<Rig> (slot, limiter, folder.isNotEmpty() ? &bank.programs[static_cast<size_t> (slot)] : nullptr);
    };
    constexpr double kAuditionTail = 4.0, kGap = 0.4;
    std::vector<float> allL, allR, newL, newR;
    juce::String index, indexNew, table;
    table << "slot\tname\tcategory\tgroup\toffset_dB\tmix_level_dB\tpeak_dBFS\trms_dB\tdev_dB\tcentroid_Hz\tchord_peak_dBFS\tchord_rms_dB\t"
             "reported_tail_s\tlim_on_peak_dBFS\tlim_on_chord_peak_dBFS";
    for (int b = 0; b < kBands; ++b)
        table << "\tband" << static_cast<int> (kBandEdges[b]) << "_dB";
    table << "\n";

    const auto appendClip = [] (std::vector<float>& outL, std::vector<float>& outR, const std::vector<float>& l, const std::vector<float>& r, double gap) {
        outL.insert (outL.end(), l.begin(), l.end());
        outR.insert (outR.end(), r.begin(), r.end());
        outL.resize (outL.size() + static_cast<size_t> (at (gap)), 0.0f);
        outR.resize (outR.size() + static_cast<size_t> (at (gap)), 0.0f);
    };
    const auto stamp = [] (size_t samples) {
        const double start = static_cast<double> (samples) / kFs;
        return juce::String::formatted ("%02d:%05.2f", static_cast<int> (start) / 60, std::fmod (start, 60.0));
    };

    for (int slot = 0; slot < kBankSize; ++slot)
    {
        const auto& prog = bank.programs[static_cast<size_t> (slot)];
        const auto info = slotInfo (slot, prog.meta.category);
        INFO (prog.meta.name);
        REQUIRE (info.known);
        const auto phrases = levelPhrases (slot, prog.meta.category); // H7: one phrase per half
        const auto chords = headroomChords (slot, info.group);        // two keys for percussion (8.21.2 after the drafting); H7 three chords

        auto probeRig = rigFor (slot, false);
        const double reported = probeRig->proc.getTailLengthSeconds();
        const auto pos = probeRig->presets().positionName (slot);

        // the chord columns: the highest peak and the highest RMS over the program's headroom chords (one for every program but H7)
        double chordPeak = -200.0, chordRms = -200.0, chordOnPeak = -200.0;
        for (auto chord : chords)
        {
            auto chordRig = rigFor (slot, false);
            Performance window = chord;
            window.firstOn = at (0.55); // steady part of the chord
            const auto cm = measure (chordRig->play (chord, 0.0), window);
            auto chordOnRig = rigFor (slot, true);
            const auto cmOn = measure (chordOnRig->play (chord, 0.0), chord);
            chordPeak = std::max (chordPeak, cm.peakDb);
            chordRms = std::max (chordRms, cm.rmsDb);
            chordOnPeak = std::max (chordOnPeak, cmOn.peakDb);
        }

        std::vector<float> clipL, clipR;
        for (size_t h = 0; h < phrases.size(); ++h)
        {
            const auto& perf = phrases[h];
            auto rigP = rigFor (slot, false); // levels with the limiter off: the rule compares programs, not the limiter
            auto& rig = *rigP;
            const auto m = measure (rig.play (perf, std::max (reported, 1.0) + 0.5), perf);
            // ... and the audition as a new instance plays it: limiter on at its defaults.
            auto onRig = rigFor (slot, true);
            const auto out = onRig->play (perf, kAuditionTail + 0.5);
            const auto mOn = measure (out, perf);

            const juce::String label = slot == kH7 ? pos + (h == 0 ? " kick half" : " snare half") : pos;
            juce::String line;
            line << label << "\t" << prog.meta.name << "\t" << prog.meta.category << "\t" << groupName (info.group) << "\t"
                 << fmt (levelOffsetDb (slot), 1) << "\t" << fmt (rig.get ("lower.mix.level"), 1) << "/" << fmt (rig.get ("upper.mix.level"), 1) << "\t" << fmt (m.peakDb) << "\t"
                 << fmt (m.rmsDb) << "\t";
            // the deviation from the group's fixed target plus the program's offset (8.22: constants in BankSound.h)
            const double dev = info.group == Group::Reference ? 0.0
                                                               : (judgedByPeak (info.group) ? m.peakDb : m.rmsDb) - (groupTargetDb (info.group) + levelOffsetDb (slot));
            line << fmt (dev) << "\t" << fmt (m.centroidHz, 0) << "\t" << fmt (chordPeak) << "\t" << fmt (chordRms) << "\t"
                 << fmt (reported) << "\t" << fmt (mOn.peakDb) << "\t" << fmt (chordOnPeak);
            for (int b = 0; b < kBands; ++b)
                line << "\t" << fmt (m.bandDb[b], 1);
            line << "\n";
            table << line;
            CHECK (m.finite);

            if (dir != juce::File())
            {
                // Audition clip: the phrase plus up to 4 s of release, with a 50 ms fade if cut.
                const size_t len = std::min (out.l.size(), static_cast<size_t> (perf.lastOff + at (kAuditionTail)));
                std::vector<float> l (out.l.begin(), out.l.begin() + static_cast<std::ptrdiff_t> (len));
                std::vector<float> r (out.r.begin(), out.r.begin() + static_cast<std::ptrdiff_t> (len));
                if (len < out.l.size())
                {
                    const size_t fade = static_cast<size_t> (at (0.05));
                    for (size_t i = 0; i < fade; ++i)
                    {
                        const float g = static_cast<float> (i) / static_cast<float> (fade);
                        l[len - 1 - i] *= g;
                        r[len - 1 - i] *= g;
                    }
                }
                clipL.insert (clipL.end(), l.begin(), l.end());
                clipR.insert (clipR.end(), r.begin(), r.end());
            }
        }

        if (dir != juce::File())
        {
            writeWav (dir.getChildFile (pos + "-" + prog.meta.name.replaceCharacter (' ', '_') + ".wav"), clipL, clipR);
            const juce::String entry = pos + "  " + prog.meta.name + "  [" + prog.meta.category + "]\n";
            index << stamp (allL.size()) << "  " << entry;
            appendClip (allL, allR, clipL, clipR, kGap);
            if (slot >= kFirstSixteen)
            {
                indexNew << stamp (newL.size()) << "  " << entry;
                appendClip (newL, newR, clipL, clipR, kGap);
            }
        }
    }

    table << "# fixed targets (BankSound.h): sustained RMS " << fmt (kTargetSustainedRmsDb) << " dB, bass RMS " << fmt (kTargetBassRmsDb)
          << " dB, percussion (and H7, each half) phrase peak " << fmt (kTargetPercussionPeakDb) << " dBFS\n";

    if (dir != juce::File())
    {
        writeWav (dir.getChildFile ("bside_audition.wav"), allL, allR);
        dir.getChildFile ("bside_index.txt").replaceWithText (index);
        writeWav (dir.getChildFile ("bside_audition_new.wav"), newL, newR);
        dir.getChildFile ("bside_index_new.txt").replaceWithText (indexNew);
        dir.getChildFile ("bside_metrics.tsv").replaceWithText (table);

        // The kit phrase: B1 to B3 and the nine new drums, each in turn on C3, four hits 0.25 s apart, 0.5 s of silence after each.
        std::vector<float> kitL, kitR;
        juce::String kitIndex;
        for (const int slot : { 8, 9, 10, 42, 43, 44, 45, 46, 47, 48, 49, 50 })
        {
            const auto& prog = bank.programs[static_cast<size_t> (slot)];
            Performance perf;
            for (int i = 0; i < 4; ++i)
                addNote (perf, 0.05 + 0.25 * i, 0.05 + 0.25 * i + 0.2, 48, kVelocity);
            finish (perf);
            auto rig = rigFor (slot, true);
            const auto out = rig->render (perf.lastOff + at (0.5), perf.midi);
            kitIndex << stamp (kitL.size()) << "  " << rig->presets().positionName (slot) << "  " << prog.meta.name << "\n";
            appendClip (kitL, kitR, out.l, out.r, 0.5);
        }
        writeWav (dir.getChildFile ("bside_kit.wav"), kitL, kitR);
        dir.getChildFile ("bside_kit_index.txt").replaceWithText (kitIndex);
    }
    std::printf ("%s", table.toRawUTF8());
}
