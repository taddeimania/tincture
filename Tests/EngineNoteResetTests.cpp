// EngineNoteResetTests.cpp — All Notes Off (CC 123) and All Sound Off
// (CC 120) from the host must reset the note router as well as the voices.
//
// A host sends these on Stop, seek and loop jumps, often while a note is held
// and without that note's note-off. If only the voices are cleared, the
// router still counts the note as held: the next note-on for it becomes a
// retrigger, its note-off is swallowed, and in MONO + LEGATO the pitch stays
// in the note stack for good. Later notes then glide from it and fall back to
// it when they end (a "ghost" note).
//
// Each case plays, through Synth::process (router + voices):
//     note A on, CC 123 / 120 (no note-off), note A on + off, note B on + off
// and checks that nothing is left sounding afterwards, and that note B starts
// at its own pitch (no portamento from a stuck A).
// Returns non-zero on failure.
#include "Engine/ParamIds.h"
#include "Engine/Synth.h"
#include "Model/Patch.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace tincture;

namespace
{
int failures = 0, checks = 0;

void check (bool ok, const char* what, double value)
{
    ++checks;
    std::printf ("  %-56s %10.3f  %s\n", what, value, ok ? "ok" : "FAIL");
    if (! ok) ++failures;
}

constexpr double kRate = 48000.0;
constexpr int kBlock = 256;
int ms (double t) { return (int) std::lround (t * kRate / 1000.0); }

struct Ev { int at; MidiEvent e; };

struct Result
{
    std::vector<float> out;
    int voicesAtEnd = 0;
};

Result run (const std::function<void (Patch&, ParamValues&)>& setup, std::vector<Ev> events, int length)
{
    auto patch = std::make_shared<Patch>();
    ParamValues v;
    v.resetToDefaults();
    setup (*patch, v);
    Synth s;
    s.prepare (kRate, kBlock);
    s.setPatch (CompiledPatch::compile (patch));
    Result r;
    std::vector<float> L (kBlock), R (kBlock);
    MidiBuffer midiOut;
    HostInfo host;
    for (int pos = 0; pos < length; pos += kBlock)
    {
        std::vector<MidiEvent> ev;
        for (const auto& x : events)
            if (x.at >= pos && x.at < pos + kBlock)
            {
                MidiEvent e = x.e;
                e.offset = x.at - pos;
                ev.push_back (e);
            }
        midiOut.clear();
        s.process (L.data(), R.data(), kBlock, ev.data(), (int) ev.size(), v, host, midiOut);
        r.out.insert (r.out.end(), L.begin(), L.end());
    }
    r.voicesAtEnd = s.telemetry.activeVoices.load();
    return r;
}

// Average frequency from rising zero crossings in [from, to) samples.
double frequency (const std::vector<float>& x, int from, int to)
{
    int first = -1, last = -1, n = 0;
    for (int i = std::max (1, from); i < to && i < (int) x.size(); ++i)
        if (x[(size_t) i - 1] < 0.0f && x[(size_t) i] >= 0.0f)
        {
            if (first < 0) first = i;
            last = i;
            ++n;
        }
    return n >= 2 ? (n - 1) * kRate / (double) (last - first) : 0.0;
}

double peak (const std::vector<float>& x, int from, int to)
{
    float p = 0.0f;
    for (int i = from; i < to && i < (int) x.size(); ++i) p = std::max (p, std::abs (x[(size_t) i]));
    return (double) p;
}

double midiHz (int note) { return 440.0 * std::pow (2.0, (note - 69) / 12.0); }

MidiEvent cc (int number, int value) { return { 0, (uint8_t) 0xB0, (uint8_t) number, (uint8_t) value }; }

// A plain sine (Default Shapes, frame 0), no filter, mono + legato, 50 ms glide.
void monoLegato (Patch&, ParamValues& v)
{
    const auto& I = ids();
    v[I.global.mono] = 1.0f;
    v[I.global.legato] = 1.0f;
    v[I.global.porta] = 0.05f;
    v[I.filter[0].enable] = 0.0f;
    v[I.osc[0].wtpos] = 0.0f;
    v[I.osc[0].unison] = 1.0f;
    v[I.env[0].attack] = 0.0005f;
    v[I.env[0].release] = 0.010f;
}

void caseFor (int ccNumber, const char* name)
{
    std::printf ("%s (CC %d) while a note is held, MONO + LEGATO + PORTA\n", name, ccNumber);
    const int A = 66, B = 74;           // F#4, D5
    const std::vector<Ev> events {
        { ms (0),   MidiEvent::noteOn (0, A, 100) },
        { ms (100), cc (64, 0) },
        { ms (100), cc (ccNumber, 0) },             // the host stops: no note-off for A
        { ms (200), MidiEvent::noteOn (0, A, 100) },
        { ms (300), MidiEvent::noteOff (0, A) },
        { ms (400), MidiEvent::noteOn (0, B, 100) },
        { ms (500), MidiEvent::noteOff (0, B) },
    };
    const auto r = run (monoLegato, events, ms (800));

    // B on its own pitch from the start (a stuck A would glide up from 370 Hz).
    const double f = frequency (r.out, ms (402), ms (440));
    check (std::abs (f - midiHz (B)) < 0.03 * midiHz (B), "note B starts at its own pitch (Hz)", f);
    // Nothing left after B ends (a stuck A would be fallen back to and keep sounding).
    check (r.voicesAtEnd == 0, "no voice left after the last note-off", r.voicesAtEnd);
    check (peak (r.out, ms (600), ms (800)) < 1.0e-4, "silence after the last note-off (peak)", peak (r.out, ms (600), ms (800)));
}

void controlCase()
{
    // Same notes without the CC: the clean sequence the router must give back.
    std::printf ("Control: the same notes with no CC\n");
    const auto r = run (monoLegato, {
        { ms (0),   MidiEvent::noteOn (0, 66, 100) }, { ms (100), MidiEvent::noteOff (0, 66) },
        { ms (200), MidiEvent::noteOn (0, 66, 100) }, { ms (300), MidiEvent::noteOff (0, 66) },
        { ms (400), MidiEvent::noteOn (0, 74, 100) }, { ms (500), MidiEvent::noteOff (0, 74) } }, ms (800));
    const double f = frequency (r.out, ms (402), ms (440));
    check (std::abs (f - midiHz (74)) < 0.03 * midiHz (74), "note B starts at its own pitch (Hz)", f);
    check (r.voicesAtEnd == 0, "no voice left after the last note-off", r.voicesAtEnd);
}

void polyCase()
{
    // Poly: after a CC 123 the same key must still end with its own note-off.
    std::printf ("CC 123 while a note is held, POLY\n");
    const auto r = run ([] (Patch&, ParamValues& v)
                        {
                            const auto& I = ids();
                            v[I.filter[0].enable] = 0.0f;
                            v[I.env[0].release] = 0.010f;
                        },
                        { { ms (0), MidiEvent::noteOn (0, 60, 100) }, { ms (100), cc (123, 0) },
                          { ms (200), MidiEvent::noteOn (0, 60, 100) }, { ms (300), MidiEvent::noteOff (0, 60) } }, ms (600));
    check (r.voicesAtEnd == 0, "the re-played note ends with its note-off", r.voicesAtEnd);
    check (peak (r.out, ms (400), ms (600)) < 1.0e-4, "silence afterwards (peak)", peak (r.out, ms (400), ms (600)));
}

void arpCase()
{
    // ARP on: a held key fed to the arp must not keep it running after CC 123.
    std::printf ("CC 123 while a key holds the ARP\n");
    const auto r = run ([] (Patch&, ParamValues& v)
                        {
                            const auto& I = ids();
                            v[I.global.arpOn] = 1.0f;
                            v[I.filter[0].enable] = 0.0f;
                            v[I.env[0].release] = 0.010f;
                        },
                        { { ms (0), MidiEvent::noteOn (0, 60, 100) }, { ms (300), cc (123, 0) } }, ms (1500));
    check (peak (r.out, ms (900), ms (1500)) < 1.0e-4, "the arp stops (peak after 600 ms)", peak (r.out, ms (900), ms (1500)));
}
} // namespace

int main()
{
    controlCase();
    caseFor (123, "All Notes Off");
    caseFor (120, "All Sound Off");
    polyCase();
    arpCase();
    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
