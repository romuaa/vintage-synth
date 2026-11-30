// Hidden "[.bside-bitdump]" test (docs/architecture.md 9.9.1 point 5, 9.9.4.0): writes the raw 32-bit float output (left,
// then right) of every tests/bside/render/scripts script, of every factory program played through one phrase, and of
// stress scripts that move every host input of the part (oscillator 3's pulse width among them), apply programs over
// sounding notes and steal voices (more than 16 notes in one part), at block sizes 512 and 61, to $VS_DUMP_DIR. Two builds
// on the same machine and build type are then compared bit for bit (`cmp`), to prove that a change leaves B-Side's
// sound bit-identical. Never writes inside the repository; does nothing without VS_DUMP_DIR.
//
//   VS_DUMP_DIR=$TMPDIR/bs-dump-before bside_render "[.bside-bitdump]"   (old build)
//   VS_DUMP_DIR=$TMPDIR/bs-dump-after  bside_render "[.bside-bitdump]"   (new build)
//   for f in $TMPDIR/bs-dump-before/*; do cmp "$f" "$TMPDIR/bs-dump-after/${f##*/}"; done
#include <catch2/catch_test_macros.hpp>

#include "RenderHarness.h"

#include <string>
#include <utility>
#include <vector>

using namespace vs::rr;

namespace
{
// Every factory program through one phrase: velocities from soft to hard (velocity to volume and cutoff), a held
// note, a legato pair (glide in the Solo programs), a chord (Poly, Unison, Shared), pitch bend up and down and the mod
// wheel (vibrato), keys low and high (key follow), releases.
constexpr const char* kProgramPhrase = R"(
0.05 on 48 20
0.30 off 48
0.35 on 60 127
0.80 on 67 70
0.85 off 60
1.00 bend 12000
1.20 bend 4000
1.40 bend 8192
1.50 cc 1 127
2.00 off 67
2.05 cc 1 0
2.10 on 72 100
2.10 on 76 45
2.10 on 79 90
2.60 off 72
2.60 off 76
2.60 off 79
2.70 on 84 110
3.00 off 84
)";

// Stress scripts over the Init program: every mapped field of the part's host inputs, moved while notes sound.
struct Stress
{
    const char* name;
    const char* text;
};

const std::vector<Stress>& stressScripts()
{
    static const std::vector<Stress> s {
        { "stress_osc3_pulse", R"(
length 3.0
channels 2
param lower.chip.model 1
param lower.chip.resolution 0
param lower.osc1.wave 0
param lower.osc2.wave 0
param lower.osc3.wave 3
param lower.osc3.pw 30
param lower.osc3.coarse 0
param lower.osc3.filter 1
param lower.filter.cutoff 1500
0.05 on 48 100
0.05 on 55 90
0.40 param lower.osc3.pw 31.5
0.70 param lower.osc3.pw 47.25
1.00 param lower.osc3.pw 12.8
1.20 param lower.osc3.filter 0
1.30 param lower.macro.pw_offset 7.5
1.60 param lower.osc3.pw 88.1
1.90 param lower.osc3.fine 33
2.20 param lower.osc3.pw 50.05
2.60 off 48
2.60 off 55
)" },
        { "stress_program_apply", R"(
length 3.5
channels 2
0.00 program C2
0.05 on 48 100
0.05 on 60 80
0.60 program B4
0.65 on 64 90
1.20 program A2
1.25 on 67 110
1.80 program E6
1.85 on 72 70
1.85 on 76 70
2.40 off 48
2.40 off 60
2.40 off 64
2.40 off 67
2.40 off 72
2.40 off 76
)" },
        { "stress_voice_steal", R"(
length 3.0
channels 2
param lower.osc1.wave 2
param lower.osc1.release 12
param lower.filter.key_follow 50
0.00 on 36 100
0.05 on 38 60
0.10 on 40 100
0.15 on 41 30
0.20 on 43 100
0.25 on 45 80
0.30 on 47 100
0.35 on 48 50
0.40 on 50 100
0.45 on 52 90
0.50 on 53 100
0.55 on 55 40
0.60 on 57 100
0.65 on 59 70
0.70 on 60 100
0.75 on 62 20
0.80 on 64 100
0.85 on 65 110
0.90 on 67 100
0.95 on 69 60
1.00 on 71 127
1.05 off 40
1.10 on 72 100
2.00 alloff
2.10 on 74 100
2.60 off 74
)" },
        { "stress_model_b_poly", R"(
length 3.5
channels 2
param lower.chip.model 1
param lower.osc1.wave 3
param lower.osc2.wave 2
param lower.osc3.wave 1
param lower.osc2.coarse -12
param lower.osc3.coarse 7
param lower.osc1.fine 13
param lower.osc2.fine -27
param lower.osc3.fine 41
param lower.osc1.pw 20
param lower.osc2.pw 63
param lower.osc3.pw 81
param lower.osc1.attack 2
param lower.osc1.decay 9
param lower.osc1.sustain 10
param lower.osc1.release 4
param lower.osc2.attack 5
param lower.osc2.sustain 7
param lower.osc3.decay 3
param lower.osc3.release 11
param lower.osc3.filter 0
param lower.filter.cutoff 700
param lower.filter.resonance 9
param lower.filter.mode 4
param lower.filter.key_follow 75
param lower.vel.cutoff 0.8
param lower.vel.volume 0.9
param lower.chip.volume 12
param lower.bend.range 7
param lower.mod.wheel_vibrato 0.8
param lower.vibrato.rate 8
param lower.macro.pw_offset 12
param lower.macro.cutoff_offset -30
param lower.macro.sweep_depth 150
0.05 on 40 30
0.05 on 64 120
0.30 on 52 80
0.40 param lower.osc1.pw 70
0.50 param lower.filter.cutoff 1500
0.60 param lower.osc2.fine 50
0.70 param lower.filter.key_follow 20
0.80 bend 16383
1.00 bend 0
1.20 bend 8192
1.30 cc 1 100
1.40 param lower.macro.pw_offset -40
1.50 param lower.macro.cutoff_offset 60
1.60 param lower.vel.cutoff 0.2
1.70 param lower.osc3.fine -90
1.80 param lower.vibrato.rate 3
1.90 param lower.mod.wheel_vibrato 0.3
2.00 param lower.filter.mode 7
2.00 param lower.filter.resonance 15
2.10 param lower.osc1.wave 5
2.20 param lower.osc2.wave 6
2.30 param lower.osc3.wave 8
2.40 param lower.osc1.sync 1
2.50 param lower.osc2.ring 1
2.60 param lower.osc3.mute 1
2.70 param lower.osc2.coarse 24
2.80 param lower.chip.volume 6
2.90 param lower.macro.sweep_depth 30
3.00 off 40
3.00 off 64
3.00 off 52
)" },
        { "stress_model_a_solo_glide", R"(
length 3.5
channels 2
param lower.chip.model 0
param lower.chip.variation 20
param lower.assign.mode 2
param lower.porta.time 0.45
param lower.porta.mode 0
param lower.osc1.wave 2
param lower.osc2.wave 3
param lower.osc2.pw 30
param lower.osc2.coarse 12
param lower.osc2.fine 7
param lower.filter.cutoff 400
param lower.filter.mode 1
param lower.filter.resonance 6
param lower.filter.key_follow 100
param lower.vel.cutoff 0.5
param lower.bend.range 12
param lower.mod.wheel_vibrato 1
param lower.vibrato.rate 6.5
0.05 on 36 60
0.40 on 60 110
0.45 off 36
0.80 on 43 25
0.85 off 60
0.90 param lower.chip.variation 85
1.00 cc 1 127
1.20 bend 2000
1.40 bend 14000
1.60 bend 8192
1.70 param lower.porta.time 0.1
1.80 on 72 127
1.85 off 43
2.10 param lower.porta.mode 1
2.20 on 55 90
2.25 off 72
2.50 param lower.filter.key_follow 0
2.60 param lower.macro.pw_offset 50
2.70 param lower.macro.cutoff_offset 100
2.80 param lower.osc2.pw 95
3.00 off 55
)" },
        { "stress_unison_detune", R"(
length 3.0
channels 2
param lower.assign.mode 1
param lower.assign.unison_voices 2
param lower.unison.detune 0.7
param lower.osc1.wave 2
param lower.osc2.wave 3
param lower.osc2.fine -15
param lower.filter.cutoff 1200
param lower.filter.key_follow 40
param lower.vel.cutoff 0.6
0.05 on 48 100
0.50 param lower.unison.detune 1.0
0.80 bend 11000
1.00 cc 1 80
1.20 param lower.unison.detune 0.1
1.40 off 48
1.50 param lower.assign.unison_voices 3
1.55 param lower.chip.model 0
1.60 on 55 40
2.00 param lower.unison.detune 0.5
2.20 bend 8192
2.50 off 55
)" },
        { "stress_shared_authentic_dual", R"(
length 3.5
channels 2
param key.mode 1
param lower.filter.topology 1
param lower.chip.resolution 1
param lower.osc1.wave 7
param lower.osc2.wave 4
param lower.osc1.pw 35
param lower.filter.cutoff 900
param lower.filter.mode 2
param lower.filter.key_follow 60
param lower.vel.cutoff 1
param upper.chip.model 0
param upper.chip.resolution 1
param upper.osc1.wave 1
param upper.osc2.wave 3
param upper.osc2.coarse 5
param upper.osc2.pw 12
param upper.osc3.wave 2
param upper.osc3.coarse -24
param upper.filter.cutoff 1800
param upper.filter.mode 3
param upper.bend.range 3
param upper.macro.pw_offset -25
param upper.macro.sweep_depth 0
param chip.clock 1
0.05 on 50 30
0.05 on 57 90
0.05 on 62 127
0.50 param lower.osc1.pw 90
0.60 param upper.osc2.pw 77
0.70 bend 15000
0.90 cc 1 64
1.10 param lower.filter.cutoff 200
1.30 param upper.macro.pw_offset 40
1.50 off 50
1.50 off 57
1.50 off 62
1.60 on 45 70
1.60 on 69 115
2.00 bend 8192
2.20 param lower.macro.cutoff_offset -80
2.40 param upper.filter.key_follow 90
3.00 off 45
3.00 off 69
)" },
    };
    return s;
}

/** Left, then right, as raw 32-bit floats into `file` (replaced); false when the file could not be written. */
bool dump (const std::vector<std::vector<float>>& chans, const juce::File& file)
{
    juce::MemoryBlock data;
    for (const auto& c : chans)
        data.append (c.data(), c.size() * sizeof (float));
    return file.replaceWithData (data.getData(), data.getSize());
}
} // namespace

TEST_CASE ("B-Side bit dump: raw output of the render scripts, the factory programs and the stress scripts", "[.bside-bitdump]")
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("VS_DUMP_DIR", {});
    if (dir.isEmpty())
        SKIP ("VS_DUMP_DIR not set");
    const juce::File out (dir);
    REQUIRE (out.createDirectory());

    std::vector<std::pair<juce::String, Script>> scripts;
    for (const auto& f : juce::File (BS_RR_SCRIPT_DIR).findChildFiles (juce::File::findFiles, false, "*.txt"))
        scripts.emplace_back (f.getFileNameWithoutExtension(), parseScript (f.loadFileAsString().toStdString()));
    REQUIRE (! scripts.empty());
    for (const char row : std::string ("ABCDEFGH"))
        for (int col = 1; col <= 8; ++col)
        {
            const std::string slot = std::string (1, row) + std::to_string (col);
            const std::string text = "length 3.4\nchannels 2\n0 program " + slot + "\n" + kProgramPhrase;
            scripts.emplace_back (juce::String ("factory_") + slot, parseScript (text));
        }
    for (const auto& s : stressScripts())
        scripts.emplace_back (s.name, parseScript (s.text));

    for (const auto& [name, script] : scripts)
        for (const int block : { 512, 61 })
        {
            const auto file = out.getChildFile (name + "_" + juce::String (block) + ".f32");
            INFO ("writing " << file.getFullPathName());
            REQUIRE (dump (renderScriptStereo (script, block), file));
        }
}
