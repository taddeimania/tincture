Tincture is a wavetable synthesizer VST3 for Ableton Live.

New in 0.1.2: no more stuck or ghost notes after the host stops. When a
host sends All Notes Off or All Sound Off (on Stop, seek or loop jumps)
while a note is held, Tincture now forgets that note as well as silencing
it. Before, the note could stay "held" inside Tincture, so in Mono + Legato
later notes glided from it and it came back as a ghost note when they ended.

Unzip and copy `Tincture.vst3` to:

- macOS: `~/Library/Audio/Plug-Ins/VST3/`
- Windows: `C:\Program Files\Common Files\VST3\`
- Linux: `~/.vst3/`

then rescan plug-ins in your DAW.

The macOS build is signed and notarised by Apple, so your DAW loads it
straight away.
