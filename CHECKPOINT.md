# MSO-19 GUI research checkpoint — December 25, 2026

**Project:** `~/Documents/WebSites/gethub/mso19`  
**State:** GUI research in progress. **No coding yet.** Seven original Windows 7 photographs included in `photos/`.

## Linux project status
- GTK4 MSO-19 v0.3.3 working: analog and digital acquisition, triggering, cursor functionality, digital pattern triggering, stabilization fix, and persistent settings.
- Last known baseline before settings-persistence commit: `1637b67` (`v0.3.3: digital pattern triggering, stabilization and documentation`). User reported subsequent settings-persistence/README commit and push completed; exact commit hash not captured.
- Compact-layout test improved the GUI, but top control rows still consume excessive waveform height. Whether that test is committed is unknown; inspect `git status` before any edits.
- Exchange source ZIPs in repo root; never assume direct repo access. When user requests a commit, run `git add --all` from repo root.

## Original Windows layout and modes
- Compact toolbar across top; narrow **left** control column with Run/Stop, Auto/Normal/Single, timebase, sample rate, holdoff, trigger source/slope/level, V/div, offset, probe/coupling, A/B arrow controls and PG GO.
- Waveform area uses nearly full available height. Cursor readouts overlay plot rather than consuming top control rows.
- Three display buttons: **Oscilloscope** (analog full plot), **MSO** (analog above eight digital traces, shared time alignment), **Digital only** (eight digital traces in upper region, time readouts across top; lower portion unused in observed screenshot).
- Digital channel trace colors match colored probe leads; exact mapping not yet confirmed.
- Analog horizontal cursor lines can park at bottom of analog area, right above digital region. A draggable analog/digital divider risks collision. **Proposal:** fixed split first; adjustable only with separate unambiguous control.

## Cursor measurements and interactions — confirmed by user
- **Six lines:** A and B each have a vertical time line and horizontal voltage line; T has a vertical trigger-time line and a horizontal trigger-voltage line.
- Hover changes mouse cursor to directional resize indicator. Single press-and-hold drag, **not** double-click.
- Moving vertical T changes A/B time readings and Trigger time reading. Align A/B/T => A and B read 0 ns. A–B time difference independent of T.
- Moving A or B horizontal line changes its voltage reading and A–B voltage difference. Changing V/div does not move lines physically, but their voltage readings change.
- Moving horizontal T changes the trigger voltage dial reading.
- Left sidebar A/B directional arrows provide press-and-hold continuous fine movement. At 10 ms/div, left/right observed 0.1 ms per step. Up/down voltage increments were nonuniform (examples 31.7, 39.7, 55.6, 63.5 mV). Cause not established.
- **A/B dragging:** waveform keeps updating live.
- **Vertical T dragging:** waveform dims and temporarily stops updating in all three modes, readouts update as T moves; on release, waveform realigns and resumes.
- **Horizontal T dragging:** whether waveform freezes is NOT yet established.

## Live acquisition and rendering — confirmed/inferred distinction
- Timebase, V/div, offset and other controls can change while running; no manual stop/restart needed. Observed response when changing timebase ~1 second or less.
- With acquisition STOPPED, changing time/div changes displayed numbers while old waveform remains static and slightly dimmed; does not visibly rescale captured waveform immediately.
- Dense waveforms remain inside analog plot; analog/digital regions remain separated. **Rendering implementation unknown:** do not infer multi-scan accumulation, sample count, or min/max envelopes solely from photographs.
- At 50 ms/div and 2 KSa/s, ~500 ms across 10 divisions implies ~1000 samples, potentially possible in one acquisition; this is an estimate, not proof.

## Proposed Linux GUI direction (NOT yet approved for coding)
- Compact left sidebar + minimal top toolbar; waveform gets full vertical height.
- Three mode buttons; draggable A/B/T lines and press-and-hold fine arrows; numeric readouts within plot.
- Distinguish live A/B dragging from temporary frozen/dim vertical-T dragging; preserve existing trigger/acquisition code.
- Keep fixed analog/digital divider initially to avoid drag conflict. Investigate renderer clipping and dense waveform fidelity before implementing changes.
- Preserve digital trigger, stabilization and settings persistence. Test before committing.

## Still to explore
1. Horizontal T drag effect on running display.
2. Digital trace rearrangement or fixed positions.
3. Toolbar modes/features: FFT, TDR, SPI, I²C, pattern generator, settings, save/capture.
4. Exact channel colors, digital trigger controls, holdoff behavior.
5. Cursor overlapping/selection and any extra menus/dialogs.
6. Review current GTK source and Git state only after Windows survey concludes.

## Photos
1. `01-original-oscilloscope.webp` — analog mode and left panel.
2. `02-combined-mso.webp` — combined view, analog top/digital bottom.
3. `03-instrument-and-leads.webp` — hardware and color-coded digital lead harness.
4. `04-running-triangle.webp` — live analog triangle and Ch0 digital.
5. `05-dense-waveform.webp` — dense analog waveform example.
6. `06-50ms-timebase.webp` — 50 ms/div, 2 KSa/s, displayed 250 Hz.
7. `07-digital-only.webp` — digital-only view and timing readouts.

**Checkpoint rule: no source changes until user completes the original Windows GUI walkthrough.**
