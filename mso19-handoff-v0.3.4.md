# MSO-19 handoff, v0.3.4

Give the new chat this note, the current source zip and the earlier complete handoff zip
(GUI specification, original help file and photos). The current source is authoritative.

## Setup
- Debian 12, native C/GTK4. Project: ~/Documents/WebSites/gethub/mso19
- MSO-19.2, USB 3195:f190, /dev/ttyUSB0, 460800 baud, S/N 000799
- Test signals: PIC16F18446 generator (250 Hz triangle, sync square on D0). No reprogramming needed.
- Patches/zips are saved in the project folder. Stage commits with `git add --all`.

## Done in 0.3.4 (patches: layout, narrow, nocsv, probe, acdc, panel, fill)
- Left panel grouped as Horizontal / Trigger / Vertical; MSO, Scope, Digital views
- G, 0, F5 toggle Run/Stop; CSV button hidden
- 1x/10x and AC/DC switch while running (register 14 bit 7: set = DC, clear = AC)
- Choosing Time/div puts sample rate on Auto, so the trace fills the screen
- Owner reports the fill patch was a major improvement

## Not explicitly confirmed on hardware
- AC coupling readings, live probe switching, keyboard shortcuts
- 200 and 20 kS/s clock accuracy

## Earlier, working
Calibration, analog and digital pattern triggers, Auto/Normal/Single, trigger position
(20/50/80%, applies at next Run), A/B time cursors (click to place), frequency/period/duty,
settings persistence (coupling and view mode are NOT saved).

## Still to do, from the spec
Draggable A/B/T lines and horizontal cursors, vertical sliders, fine-move arrows,
real hardware offset (View center is display only), Setup dialog, full measurements,
holdoff, zoom, timebases slower than 10 ms/div (need the slow-mode bit), pulse-width
trigger, SPI and I2C trigger/decode, Autosetup.
Deferred: pattern generator, FFT, TDR, state list, calibration.

## Working notes from the owner
Look at the supplied photos, help and spec before designing anything. Behave like a real
oscilloscope and the original program. No print or file features.

## Technical reference
The Windows app is unobfuscated .NET (IL disassembly in mso19_extracted.zip).
The assistant could not compile GTK code; the owner's build is the only GUI check.
