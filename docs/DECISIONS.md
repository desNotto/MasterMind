# Decisions and deviations from the spec

Every deviation from `docs/SPEC.md` and every default chosen for an open question is recorded here with its reason.

## D-001 Product name: MasterMind (2026-11-26, M0)

The user named the plugin **MasterMind**; "MetalBus" in the spec was a working title. The name lives in one CMake variable (`MM_PRODUCT_NAME`). Everywhere the spec says MetalBus, read MasterMind:

| Spec | Actual |
| --- | --- |
| `MetalBus.vst3` | `MasterMind.vst3` |
| `MetalBus-<version>-win64-vst3.zip` | `MasterMind-<version>-win64-vst3.zip` |
| `%APPDATA%\MetalBus\` | `%APPDATA%\MasterMind\` |
| `metalbus_core` | `mastermind_core` |
| `.metalbus-album` | `.mastermind-album` (M6) |
| `.mbpreset` | `.mbpreset` (kept, M3) |

## D-002 Vendor identity (2026-11-26, M0)

- Company (author): `desNotto`. Repository: https://github.com/desNotto/MasterMind
- Bundle ID `com.desnotto.mastermind`, manufacturer code `Dnto`, plugin code `Mmnd`, VST3 categories `Fx|Mastering`.
- `JUCE_VST3_CAN_REPLACE_VST2=0` (there is no VST2 version to replace).
- These values form the VST3 class ID that hosts store in projects. They must never change, or saved REAPER projects lose the plugin.

## D-003 JUCE version and licence (2026-11-26, M0)

- JUCE **8.0.17-security** (the latest 8.x release at M0; the spec asks for 8.x, JUCE 9 exists but is not used). Pinned by tag via `FetchContent`.
- Catch2 **v3.16.1** for unit tests. pluginval **v1.0.4** (latest release) in CI.
- JUCE 8 is dual-licensed: AGPLv3 or a commercial JUCE licence (the free Starter tier covers small revenue). Personal use is assumed. If the plugin is ever distributed, either publish the source under AGPLv3 or obtain a JUCE licence. Catch2 (BSL-1.0) and pluginval (GPLv3, CI tool only, not linked) do not affect the plugin.

## D-004 `mastermind_core` is a CMake INTERFACE (source) library (2026-11-26, M0)

The spec asks for a static library. JUCE modules are source modules compiled into every target that uses them; a static library holding JUCE code linked into a plugin that also compiles JUCE would duplicate symbols or mix module configurations. `mastermind_core` is therefore an INTERFACE library: its sources compile into the plugin and into the test executables. It links only `juce_core` and `juce_audio_basics` (later `juce_dsp`, `juce_audio_formats`); the unit test executable builds without any GUI module, which enforces the "no GUI dependency" rule.

## D-005 M0 placeholder window without a mockup (2026-11-26, M0)

The spec's M0 scope asks for a "plain placeholder window" and M1 starts with the mockups of the real interface. The placeholder is a technical stub (title, size button, size readout, footer) to test resizing, the size button and size memory; it is not the product's look and is replaced completely in M1 after mockup approval.

## D-006 Size button label at a custom size (2026-11-26, M0)

The button shows `100%` or `120%` when the window has exactly that size and `Custom` otherwise. A click from a custom size goes to 100% (spec section 12).

## D-007 Version and build number (2026-11-26, M0)

Version `0.<milestone>.<build>`, where `<build>` is the GitHub Actions run number (local builds use 0). The git hash is the first 7 characters of the commit SHA.

## D-008 Settings file format (2026-11-26, M0)

`%APPDATA%\MasterMind\settings.json`:

```json
{ "formatVersion": 1, "window": { "width": 1280, "height": 800, "sizePreset": "100%" } }
```

Unknown keys are preserved on write. Writes are atomic (temporary file, then rename). A missing or corrupt file means defaults. The stored size is clamped to the work area of the primary display when a window opens.

## D-009 Single-file VST3 (2026-11-26, M0)

CI copies the inner binary of the JUCE bundle to a flat `MasterMind.vst3`. CI proves it with pluginval (strictness 5) and with `MasterMindBinaryTest`, which loads the flat file as a VST3 host and checks bit-exact passthrough at 44.1 to 192 kHz and block sizes 1 to 8192. Whether REAPER accepts the flat file is item 1 of the M0 checklist.

## D-010 CPU load measurement (2026-11-26, M0)

`juce::AudioProcessLoadMeasurer` uses a (try-)lock, which the real-time rules forbid. `mm::dsp::LoadMeter` measures the block time with high-resolution ticks and publishes it through an atomic instead.

## D-011 Tooltips in Russian on every control (2026-11-26, M1, approved with mockup v4)

The user asked for a tooltip on every knob of the module strip that explains what the module and the knob do, written in Russian and following the ASD-STE100 writing rules. This deviates from the spec in two ways:

- The spec requires plain-language tooltips only for traffic lights (section 8). Knob tooltips are an addition at the user's request.
- The spec makes English the default UI language and adds Russian in M7. Knob tooltip text is Russian from the first build that has tooltips. The text lives in the string table under its own keys, so the M7 language switch can add English versions without code changes.

Writing rules applied to the Russian text: one idea per sentence, at most 20 words per sentence, active voice, present tense, the imperative for instructions, one term for one meaning (for example "низкие частоты", never mixed with synonyms), and a warning label ("Внимание") instead of a tip label ("Совет") where a setting can damage the sound. Technical terms stay in English (Hz, dB, Side, Bypassed). Each tooltip has four parts: module and knob name with the parameter range, what the module does, what the knob does, and one tip or warning. A bypassed module adds a status line first. The footer repeats the control gestures from section 8 (double-click resets, Shift for fine adjustment). Tooltips appear after 500 ms of hover and hide on mouse leave or mouse down.

Mockup: `docs/mockups/m1-main-window-v2-2026-11-26/` (static PNGs plus an interactive `mockup.html`).

Mockup v4 (2026-11-26) extends the same tooltips to every control the user can operate, not only knobs: preset controls, Bypass and Match, Monitor and System selectors, reference slots and A/B, the size button, all tabs, analysis controls, spectrum view controls, EQ nodes on the spectrum, band buttons, module headers (bypass LED), polarity buttons, mode switches and drop-down lists. Control tooltips use the parts "Что делает" and "Совет" or "Внимание", plus a gesture line where the control has one. Readouts and graphs are not controls and are not covered; traffic lights keep their own tooltips from section 8. Mockup: `docs/mockups/m1-main-window-v4-2026-11-26/`.

## D-012 Whole plugin in one pass (2026-11-26)

After M0 passed in REAPER and mockup v4 was approved, the user asked to build the whole plugin (M1 to M7) without stopping for REAPER tests or approvals between milestones, and to test the finished product once. Every milestone's automated tests still run in CI. The REAPER test happens once, with a single Russian checklist at the end. New tabs follow the visual language of the approved mockup v4 without separate mockups. M0 result: REAPER loads the flat single-file `.vst3` (D-009 confirmed).

## D-013 DC blocker only with the subsonic filter

The spec asks for an always-on DC blocker and also for a bit-exact default state. Both cannot hold at once. The 5 Hz DC blocker therefore runs together with the subsonic filter (`hpf_on`). Input trim at 0 dB and Output gain at 0 dB skip the multiplication, so the default state is bit-exact.

## D-014 Constant latency with latency-compensated bypass

Every module keeps its latency when it is bypassed (its bypass path is a delay line of the same length), and module on/off crossfades over 20 ms. The reported latency changes only with structural settings: Quality, Limiter lookahead (non-automatable), EQ linear phase and Multiband linear-phase crossovers. With the defaults it is 270 samples at 48 kHz (oversampling filters and the 2 ms limiter lookahead). The default state is a bit-exact copy of the input delayed by exactly that latency; the binary test checks this through the VST3 interface.

## D-015 True-peak interpolation

The BS.1770 example filter is replaced by Kaiser-windowed sinc interpolators that are centred on an input sample, so phase 0 reproduces the samples exactly. Meters use 4x with 16 taps per phase. The limiter uses 8x with 96 taps per phase, aims 0.15 dB below the ceiling and ends with a sample clamp at the ceiling. The acceptance test measures with a separate 8x, 256-tap meter and passes at ceiling + 0.05 dB for pink noise, a sine sweep and a synthetic kick with +24 dB drive.

## D-016 Default tonal target and spectrum tilt

Without references the tonal-balance target is a spectrum whose FFT-bin level falls 4.5 dB per octave, the same slope that the default spectrum tilt makes flat (5.1). With references the target and corridor come from the reference set (7.2). The spectrum shows smoothed band power converted to a density slope, so tilt 3 dB/oct makes pink noise flat and 4.5 dB/oct makes a typical mix flat, as the spec intends. Smoothing interpolates fractional FFT bins, which keeps the curve smooth below 100 Hz.

## D-017 Linear phase

Linear-phase EQ builds one FIR per routing (L/R and M/S combined into four kernels) from the static band curves; dynamic bands add their dynamic part with minimum-phase filters on top. Linear-phase multiband uses complementary FIR low-pass kernels whose differences form the bands, so the bands sum exactly to a delayed input. Kernels are built on a worker thread, never on the audio thread.

## D-018 Low-End Translator without oversampling

The translator shapes a 30 to 90 Hz band with 2nd- and 3rd-order Chebyshev polynomials. Its highest generated harmonic is 270 Hz, far below Nyquist, so oversampling would change nothing; it is omitted.

## D-019 Auto quality

Auto uses 2x/4x (saturation/clipper) in real time and 4x/8x offline. Both oversamplers are prepared and the shorter path is padded, so the latency is the same in real time and in an offline render.

## D-020 Font

The mockup names Inter with Segoe UI as fallback. The plugin uses Segoe UI (part of Windows), so no font file has to be embedded; the look and metrics are close to the approved mockup.

## D-021 Reference memory

Only the selected reference is decoded into memory for playback; analysis results of all slots come from the on-disk cache. Six loaded references stay well under the 300 MB target.

## D-022 Interface details beyond the mockup

The mockup shows the key controls of each module. Every other parameter was reachable through a module detail panel (double-click a module name) with generic controls and generic tooltips. Superseded by D-028: since mockup v9 every module editor shows all of its controls and the detail panel is gone. Also added: a Match EQ panel in the spectrum header, a reference player strip in the tab bar while B is active, a medium layout and a compact top bar for narrow windows, band listen buttons on the Low-End tab, and the harshness (5.7), dynamics per band (5.8) and limiter damage (5.9) panels under the spectrogram. Turning Rotate or Translator above zero switches that sub-feature on; touching a Release knob turns Auto release off.

## D-023 Localisation scope

The options menu (gear in the footer) switches English and Russian. Headings, status texts and explanations are translated. Control, module and tab names stay English because the approved Russian tooltips refer to them by these names, and the spec keeps technical terms in English.

## D-024 Reset on play and chain bypass

Analysis resets on every transport start while "Reset on play" is on (the user can switch it off to measure a song in parts). The chain Bypass with Match is a monitoring feature (6.4): it is never saved and never affects an offline render.

## D-025 Resonance suppressor (4.2, optional)

Implemented inside the Dynamic EQ module, after the ten bands, with new parameter IDs `rs_on`, `rs_low`, `rs_high`, `rs_depth`, `rs_sharp`, `rs_speed`, `rs_mix`, `rs_delta` (adding IDs keeps old projects compatible). STFT with a frame of 2048 samples at 44.1/48 kHz (4096 up to 96 kHz, 8192 above), Hann windows, 75 % overlap, linked L/R gains. A bin is cut when it rises above the log-spectrum averaged over a fraction of an octave (Sharpness sets width and threshold), limited by Depth, smoothed by Speed. `rs_on` is not automatable because it adds one frame of latency, which is then reported. Its controls are in the Dynamic EQ editor on the Master tab (section "Resonance suppressor", D-028).

## D-026 Offline album analyzer (7.5, optional)

`MasterMind Album Analyzer.exe` is a small standalone application in the same zip. Dropping the bounced songs of an album computes their passports with the same analysis as references and stores them in the album file. The plugin itself stays a single `.vst3`; the analyzer is an optional extra and needs no installation.

## D-027 Two factory presets removed (2026-11-27)

At the user's request the factory presets "Tight Modern Metal" and "Wide and Loud" were removed. The remaining factory presets are Init, Djent Low-End Focus, Gentle Glue and Streaming Safe. A project that refers to a removed preset keeps its stored parameter values and shows the preset as modified.

## D-028 Master workspace (approved mockup v9, 2026-11-27)

The Master tab follows mockup v9 (which includes v5 to v8): spectrum, module bar with ten tiles, the editor of the selected module with every control, and the balance column (tonal balance, loudness, non-tonal checks). The module strip and the double-click detail panel are removed. Details the mockup does not fix:

- **Sizes.** At 1280 x 800 the spectrum is 280 units high. In smaller full-mode windows it shrinks (down to 150) so that the tallest editor (Multiband) still fits without scrolling. The balance column is 31 % of the width, 300 to 392 units. In the medium layout mode the balance column is left out (it stays on the Eyes tab) and an editor that does not fit scrolls; in the compact mode (640 x 400) the module bar scrolls with the selection and Multiband and Saturation show one band at a time, as in the mockup.
- **EQ bands on the spectrum.** There is one on/off parameter per band, so a band "exists" on the spectrum when it is on or when any of its settings differs from the default. Double-click on a point (bypass) switches it off and keeps it visible as a dashed point; Delete (Alt+click, menu, the cross button) resets every parameter of the band to its default, which removes the point. Only band 1 can be a low cut and only band 10 a high cut (parameter IDs are frozen): a double-click below 30 Hz makes band 1 a low cut, above 14 kHz band 10 a high cut; if that band is in use, a free band 2-9 becomes a low or high shelf and a short message says so. Frequency fields accept Hz, kHz and note names (E1, D#2, Bb3; A4 = 440 Hz). Snap rounds to the nearest semitone.
- **Threshold rings.** The ring shows the level the threshold acts on: the band detector of Multiband and of a dynamic EQ band, the Bus Comp detector, the Clipper input peak (oversampled) and, for the correlation guard, the lowest correlation of the guarded bands (inverse colours). The DSP stores the block maximum in relaxed atomics; the UI rises at once and falls at about 20 % of the scale per second. No ring when the module (or band) is off.
- **Multiband Auto release.** The Release knob shows "Auto" when `mb_bN_rel_auto` is on; right-click the knob to switch Auto release, moving it switches Auto off.
- **Tonal advice.** The twelve approved texts (mockup v7) are generated into `TooltipText.cpp` by `tools/gen_tooltips.py`. The first step names the Dynamic EQ band that cuts a band below target ("Dynamic EQ уменьшает этот диапазон: полоса N, ...") or boosts a band above target ("Dynamic EQ поднимает этот диапазон: полоса N, ... Сделайте подъём меньше."), when there is one; the second wording follows the approved first. Without such a band, Low-mid below target starts with "Dynamic EQ: Bell 250 Hz, Q 1.0, +1 dB." A tooltip shows at most three steps. Green rows show no tooltip.
- **Saturation transfer curve.** Drawn with the module's own shaper (`Saturation::shape`) at the band's drive, asymmetry and mix; the bright part spans the band's input peak of the last block.

## D-029 Monitor block removed (user decision, mockup v10, 2026-11-27)

At the user's request the Monitor block is gone from the top bar: monitor correction (6.1), system emulation (6.2) and the listen menu (mono, mid, side, band solo and delta listen from the top bar). These modes were never stored in the project, so they can no longer be switched on; their processing code stays in `Source/monitoring/` (dormant, still covered by the bit-exact safety tests) so that the feature can come back without new DSP work. Kept: reference playback with loudness-matched A/B (6.4, 7.1), chain Bypass with Match, band listen on the Low-End tab. While reference B or a band listen plays, the window keeps its red frame and a red MONITOR ON badge appears in the top bar (6.0 rule 3).

## D-030 Reference library (References tab, mockup v11)

A new tab next to Album keeps reference songs in a library folder (settings.json key `referenceFolder`, default `Documents\MasterMind References`). The list shows the audio files of that folder (WAV, FLAC, MP3, OGG, AIFF). Dropped or added files are copied into the folder in the background (through a temporary `.part` name, the originals stay) and analysed into the same cache as the slots, so assigning a song to a slot 1-6 is instant. Remove moves the file to the Windows Recycle Bin after a confirmation and empties any slot that holds it. Slot assignment uses the existing ReferenceLibrary (project state unchanged). The Album tab shows a guide panel (approved Russian text, ASD-STE100) when the window is at least 900 units wide.

## D-031 Auto match (experimental, mockups v11 and v12)

A strip at the top of the Eyes tab names the reference (the selected slot, otherwise the first ready slot in the set) and starts Auto match. It works on the live analysis while the song plays, with an analysis reset and 4 s of signal per measurement, and it moves the knobs of all ten modules in signal order (v12):

1. Undo snapshot of every parameter; B is switched off so that our mix is measured.
2. **Input**: subsonic filter on at 25 Hz; Trim brings the input integrated loudness to about -16 LUFS (gain staging for the dynamics).
3. **Dynamic EQ**: band 1 low shelf 60 Hz (Sub), bands 2-5 bells at 95 Hz, 270 Hz, 1 kHz, 3.5 kHz (Bass to Presence), band 10 high shelf 8 kHz (Air); these bands are overwritten. Band loop: the lowest band up to the current one that is outside +-0.9 dB of the target is corrected (gain -= 0.85 x deviation, limited to +-12 dB); when all bands up to the current one are green, the next band starts, so the lower bands are checked again after every step. A band that stays out of range after 5 attempts is marked and skipped.
4. **Dynamics**: Multiband on (ratio 2:1, auto release); the target gain reduction of a band is the crest factor above the reference in the matching tonal bands (0.5 to 4 dB), the threshold starts at the measured band level minus twice that and is refined twice from the measured gain reduction. Bus Comp on (VCA, 2:1, soft knee, auto release) refined to about 1.5 dB of gain reduction. Saturation on with gentle density (Low Tape 2 dB, Mid Tube 1 dB at 50 %, High clean). Clipper on (Soft, low protect) 1.5 dB below the measured input peak, at most 6 dB below 0 dBFS. Then one more pass over the tonal bands.
5. **Width**: Stereo on, Correlation guard at 0.00, split 4.5 kHz; Mid and High width move towards the reference width (analysis bands 150 Hz-4 kHz and above 4 kHz), 50-150 %, up to 3 steps. Mono material is left alone.
6. **Loudness**: Limiter on, ceiling at most -1 dBTP, Output 0 dB; Drive moves by 0.9 x (reference integrated - measured) until the difference is within 0.5 LU (6 attempts).
7. **Checks**: Low-End mono maker (120 Hz) when mono loss or low-band correlation is not green, the resonance suppressor (2-8 kHz, 4 dB) when harshness is not green; then one more pass over the bands if needed (at most two extra passes in total).
8. The strip reports what stays out of range. PLR usually cannot be green together with a much louder level; the report says so.

Stop keeps the current knobs; Undo restores the snapshot. The order logic is checked by the layout harness (`AutoMatchStrip::nextBand`).

## D-032 Saturation band solo and mute (mockup v12)

New parameters `sat_b1_solo`, `sat_b1_mute` ... `sat_b3_mute` (Off by default). They are appended at the end of the parameter list so that the order and the IDs of all older parameters stay the same; older projects load unchanged. Solo keeps only the soloed bands, Mute removes a band; both change the saved sound (they are processing parameters, not monitoring) and fade in 1 block to avoid clicks. A silent band is hatched on the graph and its card is dimmed.

## D-033 Stereo editor scales and Multiband steps (mockup v12)

The stereo graph shows two different quantities on one plot, each with its own scale: the module's width setting (0-200 %, 100 % = no change) and the measured stereo width of your mix and of the reference from the analysis (0-100 %, side energy share). The labels give the numbers. Mid uses the mean of the analysis bands 150-500 Hz and 0.5-4 kHz, High the band above 4 kHz. Double-click on a band resets its width to 100 %.

Multiband knobs move in whole steps (dB, ms, %) and show whole numbers; Ratio moves in steps of 0.5 so that the default 1.5:1 stays reachable. The parameters keep their ranges and saved values; only the knob steps and the display change. Each Multiband knob tooltip has a section with advice for its band (45 approved texts, generated by `tools/gen_tooltips.py`).

All file and folder dialogs are owned by the plugin window (a folder dialog could disappear behind the plugin window in REAPER).

## D-034 Low-End editor and tooltip completeness (mockup v13)

The Low-End editor is graphical: the low spectrum 20-300 Hz of the output (mid, side and the side after the mono maker, estimated from the filter slope and Amount), the mono zone with a draggable Mono handle and a draggable Rotator handle; a phase dial (drag around it for the angle) with the low-band waveform before (IN tap) and after (OUT tap) and their peak asymmetry; the translator view with the strongest note 30-90 Hz of the output and the 2nd and 3rd harmonics the module adds (bar heights follow Translator and 2nd/3rd; an illustration, not a measurement) against the lower limit of a phone speaker (100 Hz). The vertical scale of the low spectrum follows its loudest point.

Every knob of the plugin now has an approved tooltip with advice (18 new texts in mockup v13). Knob tooltips no longer have the module section; the tooltip of a module tile still describes the module.

## D-035 Clipper Drive, Limiter view and the Output loudness target (mockups v14 and v15, 2026-11-27)

- **Clipper Drive** (`clip_drive`, 0 to 24 dB, new parameter appended to the list) raises the level before the clipper, so the clipper can cut much deeper than the -12 dB threshold range alone allows; the threshold range stays the same so that older automation keeps its meaning. The clipper hands a mono copy of its input (after Drive) and output to the UI through a lock-free single-producer FIFO; the editor aligns them by the clipper latency and shows 40 ms around the loudest hit of the last 0.3 s, refreshed 5 times per second. The transfer curve and the mode pictures use the DSP's own clip function.
- **Limiter view**: the input after Drive, the output (peak per block) and the gain reduction of the last 6 s at 30 Hz, the ceiling, GR now and maximum, true peak and overs of the output; the mode pictures illustrate how fast the gain reduction recovers in each mode. The parameters are unchanged.
- **Output loudness target** (`out_target`, -30 to -3 LUFS, default -9, not automatable, appended): Reach target measures 4 s of signal after an analysis reset and moves Drive: the Clipper takes 40 % of each step while it cuts less than 3 dB of the peaks, the Limiter the rest (ceiling at most -1 dBTP), until the integrated loudness is within 0.3 LU of the target (10 steps at most). Undo restores Clipper on, Clipper Drive, Limiter on, Limiter Drive and the ceiling.
- The loudness target menu on the Eyes tab also offers -6 and -5 LUFS.

## D-036 Limiter rework, reference player, grey Bypass (2026-11-27, no mockup at the user's request)

The user asked to skip the mockup step for this change set and to go straight to code ("в этот раз не создавай макет сразу переходи к написанию кода"). The CLAUDE.md protocol is waived for these items only.

- **Limiter gain computer** (spec 4.9 "two stages"). The old computer released the gain within a bass cycle (35 to 150 ms release after a 2 ms look-ahead), so the gain followed the bass waveform: harmonics on bass (THD 0.33 % in Balanced and 0.68 % in Aggressive on a 55 Hz sine with 7 dB of reduction) and intermodulation on guitars. The user heard this as early crackle. The new computer per channel: required gain -> **hold** (sliding minimum over 25, 18 or 13 ms by mode, longer than half a period of 40 Hz) -> **fast stage** (instant attack, release 120, 60 or 25 ms) and **slow program-dependent stage** (one-pole on the reduction, attack 250, 350 or 500 ms, release 900, 700 or 500 ms); the deeper of the two wins, so the fast stage only releases down to the average reduction of the music -> look-ahead minimum (window + 2 samples, unchanged) -> **two cascaded moving averages** that together span the look-ahead (an S-shaped attack instead of a linear ramp). The latency and the ceiling guarantee are unchanged. Transients 0 to 100 % make the slow attack up to 3 times slower (drum hits pass the slow stage) and the fast release up to 60 % shorter. Manual release sets the fast release and turns the slow stage off. New tests: THD below 0.3 % on a 55 Hz sine with 7 dB of reduction (measured about 1e-6 %), 50 Hz + 1 kHz intermodulation below 0.3 % (about 1e-6 %), and less than 1 dB of extra reduction 700 ms after a single 3 ms peak 12 dB over the ceiling. The ceiling test is unchanged and passes.
- **Buttons 1-6** only select the reference. They no longer switch B on or start playback; while B plays, the new song continues at the same position. Play and Play from start stay in the right-click menu.
- **Reference player**: a strip under the tab bar while B is on, with Play/Pause, From start, the song name, time and loudness match, a waveform overview of the whole song (1200 bins of peak and RMS, computed by the decode job) that shows the played part, and click or drag to seek; a button returns to A. It replaces the player strip in the tab bar. Switching to a shorter song or a loop end beyond the song can no longer read past the end of the audio.
- **Library preview**: a play/pause button in every row of the References table plays the song through B without a slot (`ReferenceLibrary::preview`); the loudness curve comes from the analysis cache when the song is analysed. Selecting a slot ends the preview.
- **Auto match progress**: a bar along the bottom of the strip and a percentage before the status: finished steps plus the running 4 s measurement, never moving back; green when finished, grey after Stop. The strip is 42 px high (was 36).
- **Bypass** greys out the window below the top bar and shows "BYPASS: you hear the input" in the footer; the controls stay usable. **The MONITOR ON badge and the red window frame (spec 6.0 rule 3) are removed** at the user's request; B is visible through the player and the B button, band listen through its button.

## D-037 Spectral limiter after Newfangled Elevate (mockup v16, approved and implemented 2026-11-28)

The user asked to rebuild the per-band ("pinpoint") behaviour of Newfangled Audio Elevate in our Limiter. User decisions (2026-11-28): a linear-phase filter bank (larger latency accepted), the core features first, a mockup before the code.

**What Elevate does** (its user guide, Rev. 5, and public statements of its developer; no code or binary was examined):
- An auditory filter bank splits the signal into up to 26 triangular bands on the Mel scale (critical bands of hearing); the band count is selectable, 1 band turns it into a standard look-ahead limiter. The bands reconstruct the input exactly; the developer describes FIR filters with perfect reconstruction. Users report about 100 ms of latency.
- Limiter: Gain (drive), Speed (combined attack and release), Ceiling, an optimally soft knee for fast release with low distortion, optional true-peak mode.
- Adaptive Gain: the number of dB by which the gain of one band may differ from the others, so the loudest bands near the limit get more reduction.
- Adaptive Speed: adapts attack, release and look-ahead per band; reduces pumping, breathing and perceived distortion. The developer attributes low-end artifacts to intermodulation and cures them with slower speed.
- Per-band gain (EQ inside the limiter), Transient Emphasis after the limiter (0 to 200 % per band, Adaptive Transient smooths it across neighbouring bands), then a spectral clipper (optimal soft curve, up to 12 dB drive, a frequency-domain correction against the dull sound of a clipped full-band signal) that also enforces the ceiling.

**Our design** (Limiter module, `Source/dsp/SpectralLimiter.*`):
1. Drive.
2. Filter bank: B = 26 (or 16, 8) triangular bands with centres from 30 Hz to 16 kHz, closer in the low end than Mel so that kick and bass fall into different bands. Each band is a linear-phase FIR designed from the same window; the triangles sum to one, so the bands sum exactly to the input delayed by half the FIR length. FIR length 4096 at 44.1/48 kHz, scaled with the sample rate (about 43 ms); uniformly partitioned FFT convolution (512-sample partitions, juce::dsp::FFT), one input FFT shared by all bands. Total latency about 55 ms; it does not change when the limiter is switched on or off.
3. Band gain computer per band and channel (stereo link as now): a fast peak envelope and a slow (about 1 s) program envelope. A band whose peak rises above its own program level more than the other bands gets extra reduction: offset = -min(Adaptive Gain, excess above the energy-weighted mean excess), applied only while the limiter is near the limit (scaled by the broadband reduction). With Adaptive Gain at 0 every band has the same gain. The raw input is available half the FIR length earlier than the band signals, so this stage looks ahead for free.
4. Adaptive Speed: hold and release of every band scale with the band period (a hold of at least one period of the band centre, low bands slower, high bands faster); 0 % uses the same time constants in every band (the D-036 values of the mode).
5. Sum of the gained bands -> the D-036 broadband gain computer on the sum (hold, fast and slow stages, look-ahead, cascaded averages) as the shared part of the reduction.
6. Transients (existing `lim_transient`, new meaning): per-band attack emphasis = ratio of a fast to a slow envelope, up to +6 dB, after the limiting; Adaptive Trans smooths it across neighbouring bands (0 % = one emphasis for all bands).
7. A soft clipper (the Clipper's soft curve, 4x oversampled) catches the emphasised attacks at the ceiling, then the D-036 true-peak brickwall stage guarantees the ceiling (unlike Elevate's original sample-peak behaviour).
8. Not in the core step: per-band EQ and per-band transient sliders (Elevate's Limiter/EQ and Transient pages) and the frequency-domain clipper correction.

**Parameters** (appended, IDs frozen afterwards): `lim_bands` (Classic, 8, 16, 26; default 26; not automatable, it changes the latency), `lim_adapt_gain` (0 to 12 dB, default 6), `lim_adapt_speed` (0 to 100 %, default 70), `lim_adapt_trans` (0 to 100 %, default 50). `lim_transient` keeps its ID and range and becomes the attack emphasis. Classic is the D-036 limiter with its 2 ms look-ahead.

**Deviation from the spec**: with the defaults the plugin latency grows from 270 samples to about 2,900 samples at 48 kHz (spec section 10 quotes 270). Classic restores the old latency.

**Tests planned**: perfect reconstruction of the filter bank (bands sum to the delayed input within -100 dB); the ceiling test with every band count; the D-036 THD and IMD tests; a pinpoint test: a 60 Hz kick burst plus a steady 1 kHz tone, the 1 kHz tone is pumped at least 3 dB less with Adaptive Gain 6 dB than with 0 dB; CPU at 26 bands reported.

## D-038 Inflator replaces the Clipper (mockup v17, approved and implemented 2026-11-28)

The user asked to replace the Clipper module with an Inflator after the open-source JS Inflator (https://github.com/Kiriki-liszt/JS_Inflator, GPL-3.0, itself a recreation of the Sonnox Inflator curve).

**How JS Inflator works** (read from its source): Input gain (-12 to +12 dB), optional clip to +-1 (0 dBFS) before and after the curve, an odd-symmetric polynomial on |x| with a Curve parameter c in -0.5..+0.5: y = A|x| + B|x|^2 + C|x|^3 - D(|x|^2 - 2|x|^3 + |x|^4) with A = 1.5 + c, B = -2c, C = c - 0.5, D = 0.0625 - c/4 + c^2/4 for |x| <= 1 (unity gain at 0 and at 1, so quiet parts rise more than peaks and only odd harmonics are added); above 1 the curve folds back (2|x| - |x|^2), which is why the clip option exists. Effect mixes dry and curve output (0 to 100 %), Output -12 to 0 dB. Optional Band split: three bands at 240 Hz and 2.4 kHz through the curve separately. Oversampling 1x to 8x.

**Our module** (slot 7, between Stereo and Limiter, where the Clipper was): Input, Effect, Curve, Output, Clip 0 dB, Band split (complementary split at 240 Hz and 2.4 kHz, sum equal to the input), oversampled by the Quality setting (4x normal, 8x high) with the Clipper's oversampler, so the plugin latency does not change. The editor shows the waveform before and after, the transfer curve with the current Effect, the odd harmonics of a sine at the current level and the loudness the module adds (RMS after minus before).

**Parameters**: the `clip_*` IDs stay in the parameter list so old projects load, but they no longer act; `clip_on` stays the module switch and is renamed "Inflator On". New, appended: `infl_input` (-6 to +12 dB, 0), `infl_effect` (0 to 100 %, 30), `infl_curve` (-50 to +50, 0), `infl_output` (-12 to 0 dB, 0), `infl_clip` (on), `infl_split` (off).

**Other modules**: Output Reach target moves only the Limiter Drive (the Inflator stays as set). Auto match replaces its Clipper step: when the mix is more dynamic than the reference (crest factor), it raises Inflator Effect up to 50 %.

**Licence (open question to the user)**: copying the GPL-3.0 code would make MasterMind GPL-3.0 as a whole. The alternative is our own implementation of the published curve formula with credit in the docs, without copying code.

## D-039 How D-037 and D-038 were built (2026-11-28)

The user approved mockups v16 and v17 and asked to write the code without further mockup confirmations.

**Licence**: the user chose to copy the JS Inflator code, so MasterMind is now distributed under GPL-3.0 (`LICENSE`). The Inflator curve, coefficients, clip stages and band split in `Source/dsp/Inflator.*` follow JS Inflator by yg331 (Copyright (c) 2024, GPL-3.0); the file headers say so. JUCE 8 is used under its AGPLv3 option, which is compatible with GPL-3.0 (section 13).

**Spectral limiter, as built** (differs in detail from the D-037 plan):
- `SpectralBank`: filter length 4096 at 44.1/48 kHz (8192 at 88.2/96, 16384 above), frames of 256 (512, 1024) samples, uniformly partitioned FFT convolution with 16 partitions. Per frame the effective filter `sum_b g_b H_b` is built in the frequency domain; gains change per frame and are interpolated linearly inside it (the output with the previous and with the new gains is crossfaded), so the output is exactly the gain-weighted band sum. With all gains at one the bands reconstruct the input to about -126 dB (test).
- Band reductions come from a Hann analysis over the newest half filter length (about 21 ms ahead of the output, every second frame); the attack emphasis comes from the frame spectrum and is delayed to line up. Reductions act only while the input is above the ceiling (pressure, feed-forward), never more than that pressure, and at most Adaptive Gain dB beyond the energy-weighted mean.
- The broadband D-036 core listens to the band output without emphasis and applies its gain to the band output with emphasis; a 4x oversampled hard clipper at the ceiling and a 1 ms true-peak safety Limiter catch the emphasised attacks. Without emphasis (Transients 0 %) a delay line replaces the clipper and the safety stage (crossfaded when Transients changes), which halves the cost.
- CPU at 48 kHz on the build machine (20 s benchmark, one core): Classic 3.4 %, 26 bands 6.3 %, 26 bands with Transients 12.2 %.
- Latency with 26 bands at 48 kHz: 2,735 samples (57 ms). The chain latency is cached per module, and the processor's worker thread does not update the host latency while `prepareToPlay` runs (a race found by the binary null test).
- Tests: band reconstruction (3 sample rates, 3 band sets), the ceiling test for Classic and 26 bands in every mode plus 26 bands with full emphasis, THD and IMD (below 0.01 %), and the pinpoint test (a steady 1 kHz tone under a 55 Hz kick pumps 7.9 dB with Adaptive Gain 0 and 5.2 dB with 9 dB).
- The mockup's separate GR and meter column moved into the mode list footer (max GR, true peak, overs), as drawn in v16.

**Inflator, as built**: Effect mixes in the oversampled domain (the dry part passes the same filters), so the module latency equals the old Clipper's and the total latency does not change from the Inflator. Output Reach target: the Inflator takes up to 40 % of each step through Effect (up to 50 %, dB per percent from the measured inflate gain), the Limiter Drive the rest; Undo restores both. Auto match: Effect = 12 x the mean crest-factor excess over the reference, at most 50 %. The tooltip check in the UI harness confirms that every knob on every screen has a tooltip with advice.

## D-040 Mockup v18: no A/B, hint bar, Momentary readouts, phase Auto, three Auto match modes (2026-11-28)

The user asked for a batch of changes and approved mockup v18 with "давай реализуем" after choosing to implement all three Auto match variants.

**Interface** (mockup v18):
- The A/B switch is gone. The buttons 1-6 only choose the reference for the analysis, the checks and Auto match (`ReferenceLibrary::choose`); they never start or switch playback, which belongs to the References tab. The Play items left the right-click menu of the buttons.
- Match is renamed Match Volume (label only; the parameter-free monitoring flag is unchanged).
- The tooltip bubbles are replaced by a two-line hint bar at the bottom of the window where the version was: line 1 name, range and what it does, line 2 the advice and the other sections. The hint appears at once (no 0.5 s delay). One line does not fit: the hints with advice are about 280 characters (about 1700 px at 12 px). The bar is 38 px high (30 px in the compact layout); the BYPASS label moved into its right half.
- The Integrated row left the checks (it was information only); `computeChecks` returns 11 rows.
- The Match EQ button left the spectrum header (Auto match sets the EQ).
- The user found the loudness readouts slow. The analysis keeps up (about 3 % of one core for both taps, benchmark in the tests); the slowness is the 3 s Short-term window and values held since the start. The top bar (M) and the Master loudness panel now show Momentary (0.4 s), and the panel shows the true peak of the last 3 s. Eyes keeps Short-term and the held values.
- Low-End phase Auto: two looks 2 s apart at the analysed input low band (20-150 Hz of the mid signal at the low analysis rate), then every 5 degrees with a copy of the rotator at that rate (an allpass commutes with the analysis filter), and the angle with the smallest mean peak asymmetry (`dsp/PhaseAuto.h`). A second click restores the previous rotator settings; a manual change of the angle ends the Auto state. Test: a 55 Hz note with a lopsided 2nd harmonic goes from 49 % to 0.5 % asymmetry.

**Auto match** (`Source/automatch/MatchEngine.*`, `ui/AutoMatch.*`), replacing the live loop of D-031:
- Research. Matchering 2.0 (sergree, GPL-3.0) matches RMS, frequency response (FIR EQ from smoothed average spectra, mid and side), peak and width, then limits. The Ozone 11 Master Assistant analyses the loudest 8 s, sets the EQ from the tonal balance, Impact per band from microdynamics, the Imager per band from mid/side, and the Maximizer gain from the loudness. ST-ITO (Steinmetz et al., ISMIR 2024) searches the parameters of an effect chain at inference time with CMA-ES (population 64, up to 25 steps, about 1 min) on an audio-embedding distance; ITO-Master (Koo et al., Sony, ISMIR 2025) applies the idea to mastering; a 2025 follow-up adds a Gaussian prior on the parameters. Neural parameter estimators (DeepAFx-ST) were rejected: they need a trained model and large runtime files.
- Common to all modes: the engine thread records 12 s of the plugin input (silent chunks skipped, never the audio thread), the loudest 8 s plus 1 s of preroll are used. A private copy of the chain (`Twin`: its own parameter tree with the real layout and its own `MasterChain`) runs the excerpt on background threads (hardware threads minus 2, at most 8, plus one for the final check), and a lightweight `TapAnalyzer` measures it. The fixed setup of D-031 (subsonic filter, EQ band layout, neutral dynamics, gentle saturation, stereo guard, Inflator neutral, Limiter ceiling at most -1 dBTP, input gain staging to -16 LUFS) stays; mono maker and the resonance suppressor are switched on when the neutral pass shows low-band correlation below 0.8 or harshness 1.5 dB above the reference.
- The distance (lower is better): tonal deviation per band over the corridor (at least 0.75 dB), squared; loudness error over 0.5 LU, weight 1.5; crest factor per band over 1.5 dB, weight 0.4; width per stereo band over max(8, 15 %), weight 0.5; true peak above the ceiling, weight 2; harshness more than 1 dB above the reference, weight 0.3; plus a prior term in the search.
- Sixteen knobs: six EQ gains (-9..+9 dB), five Multiband thresholds (-40..0 dB), Bus Comp threshold (-30..0), Inflator Effect (0-60 %), Limiter Drive (0-24 dB), mid and high width (60-150 %, 60-160 %).
- Fast: neutral pass, formulas (EQ = -0.85 x tonal difference; Multiband target gain reduction from the crest factor above the reference, threshold = band level - 2 x target; Bus Comp 3 dB under its detector level; Inflator 12 x the mean crest excess up to 50 %; width ratio^0.8; Drive from the loudness gap), then correction passes. Hybrid: Fast, then separable CMA-ES (12 x 10, sigma 0.07) around it with a prior weight 0.4, then two correction passes. Precise: separable CMA-ES from neutral settings with the Drive seeded from the loudness gap (16 x 22, sigma 0.22, prior 0.15), then two correction passes. Every mode ends with a check on the user's limiter setting and a secant correction of the Drive.
- The search runs the user's limiter setting: with the classic limiter in the search and the band limiter in the final check the results got worse (the two limiters shape the tone differently).
- Measured on the build machine (8 threads, 8.5 s excerpt, synthetic mix vs reference, distance 557 at neutral): Fast 10 s to 8.9, Hybrid 46 s to 7.7, Precise 81 s to 8.7. On a 4-core computer Precise takes about 4 minutes.
- The mode is a global setting (`automatch_mode` in settings.json), not a parameter.

## D-041 Gentle low end in Auto match; buttons 1-6 switch only; pause plays the project; metrics region (2026-11-28)

**The user's report**: every Auto match mode made the low end boomy and bubbly although the numbers matched the reference; the plugin simply raised the low EQ bands to reach the Sub and Bass shares. I named three causes (the reference measured over the whole song while our mix is measured over its loudest 8 s; a static low boost lifts sustained bass notes and resonances, not only the kick; more low energy makes the limiter pump with the bass) and seven remedies. The user chose remedies 3 to 7 and, for the comparison of like with like, a manual metrics region on the References tab instead of remedy 1.

**Auto match, as built** (`automatch/MatchEngine.*`):
- (3) Sub and Bass EQ boosts are capped at +3 dB, Low-mid at +2 dB (mud), the other bands at +-4 dB, Sub and Bass cuts at -6 dB. A boost of Sub or Bass costs (gain / 2 dB)^2 in the distance, a Low-mid boost 0.5 (gain / 1.5 dB)^2.
- (4) EQ bands 1 and 2 are dynamic (compress mode, range 3 dB, attack 15 ms, release 120 ms); after the neutral pass their threshold is set 1 dB above the average detector level of the band, so a boost backs off on loud low passages (long notes) and a kick keeps its weight.
- (5) Two new search knobs: Low-End Translator amount (0-60 %, mix 50 %) and the low band drive of Saturation (0-8 dB, neutral 2 dB). The formula gives what the capped boost cannot: Translator 12 % per missing dB (at most 50 %), low drive 2 dB plus the missing dB.
- (6) Two new terms in the distance: boom (Sub or Bass crest factor more than 0.5 dB below the reference, squared) and pumping (standard deviation of the limiter gain reduction in 10 ms means above 1 dB, weight 0.8 per (0.5 dB)^2).
- (7) The fixed setup: subsonic filter 30 Hz 24 dB/oct, mono below 120 Hz at 100 %.
- A test showed that capping the low boost alone made the formula push the other bands to the limits: the tonal balance is a share of the total, so one band that misses energy makes all others look too loud. The tonal deviations are now median-centred before the EQ formula, the corrections and the distance, so the missing band stays the only one to correct.
- Tests: a thin mix against a reference with far more low end keeps Sub and Bass at +3 dB or less, uses the Translator, has the dynamic bands with a measured threshold, the 30 Hz filter and mono maker, and still gets closer to the reference.

**Buttons 1-6** (mockup v19): they only switch between loaded references. Empty, analysing or failed slots are dimmed and inactive; the right click does nothing (the slot menu is gone; the reference loudness matching mode moved to the options menu at the bottom right); audio files dropped on the top bar are ignored (presets still import). When a reference is in the player, a click moves the player to the new song and keeps its play or pause state (default of section 12: "switch" applied to the player too); otherwise nothing starts.

**Pause**: a paused reference now lets the project play (the monitoring section uses the reference only while it plays); the player stays open and keeps its position, seeking works while paused, and the window greys for Bypass again while paused.

**Metrics region**: the backend is in (`ReferenceLibrary::setRegion`, `Slot::metrics()`, `analyseFile` with a time range, cached per region, saved in the project). The target, the checks and Auto match use the region analysis of a slot when one exists, including the reference loudness. Test: a 60 Hz tone followed by noise gives a Sub share of -2.3 dB for the whole file and -26 dB for a region in the noise. The selection on the player waveform (mockup v19) waits for the user's approval.

## D-042 Louder limiting: spectral clipper, leveler, density, softening, longer lookahead, adaptive release, masking, Reach target with a distortion budget (2026-11-28)

**The user's report**: the band limiter does not reach the loudness of Elevate. I proposed seven additions; the user asked for all of them, without a mockup ("макет не нужен, пиши код"), and approved mockup v19 (metrics region) in the same message. v20 holds only the new tooltip texts.

**Measurement first.** A loudness benchmark (`[.bench]`, dense metal-like mix: kick and snare on a grid, a distorted guitar chord, a bass note, plus a quiet steady 2 kHz pilot tone whose level variation measures pumping) showed the real limit: at Drive +24 dB the limiter stops at about -8.6 LUFS with 1.9-2.2 dB of pilot pumping. More Drive mostly becomes more gain reduction: the program-dependent slow stage of D-036 keeps the reduction at the level of the drum peaks, and the band stage (43 ms analysis) is too slow to treat single kicks.

**Added** (all new parameters appended, defaults keep the earlier sound):
1. `lim_clip` 0-9 dB, **spectral clipper** (`dsp/BandClipper.*`) after Drive, before the band stage or the Classic core: four Linkwitz-Riley bands (120 Hz, 1 kHz, 5 kHz, allpass-compensated), soft clip (linear to 0.7 t, tanh knee to t) at 4x oversampling, threshold `amount` dB below each band's own peak envelope (instant attack, 1.5 s release). Only the clipping residual is added to the band sum, through an 18 kHz 4th-order low-pass: content above it was underestimated by the true-peak detection (a sweep went to -0.86 dBTP with 2x oversampling and no filter; now -1.135). Bypassed through a delay of the same latency at 0 dB (20 ms crossfade). Measured: Clip 6 dB, -8.6 -> -7.6 LUFS and pumping 1.9 -> 1.1 dB.
2. `lim_leveler` 0-100 %, **slow first stage**: up to 3 dB of the overshoot over the ceiling, 40 ms attack, 500 ms release, applied before the clipper. It does not add loudness at the same Drive (it lowers the level before the limiter); it shares the work.
3. **Program-dependent band release** (always on, scaled by Adaptive Speed): the release of each band runs 0.45x after hits and 1.6x on sustained notes, from the attack detector of the band.
4. **Masking** (always on): a band under the spread of a louder neighbour (12 dB per band upward, 27 dB downward, scaled to the band count) may take up to 1.5x the Adaptive Gain and reacts to a lower share of the mean excess.
5. `lim_soften` 0-100 %, **transient softening** in the band stage: the attack detector in the other direction (up to -6 dB), in both band outputs so the core hears it. Band modes only ("off" in Classic). Soften 100 %: +0.8 LU.
6. **Lookahead up to 10 ms** (the range of `lim_lookahead` grew from 0.5-5 to 0.5-10 ms; saved projects keep their value, host automation of this structural parameter would map differently). On the benchmark it changed little.
7. `lim_density` 0-100 %: the fast stage may release up to 12 dB below the slow stage. Measured +0.4 LU at 100 % with more pumping; useful with Clip.
- **Reach target with a distortion budget** (`automatch::LoudnessSearch`): 12 s of the song are recorded (engine thread), the loudest 8 s plus 1 s preroll run on twins of the chain: 11 candidate mixes of Inflator, Clip, Leveler, Density (plus 3 with Soften in band modes), each with the Drive found by secant steps (at most 4 passes), and the candidate that reaches the target within 0.25 LU with the lowest artefact cost wins: (mean limiter reduction / 4 dB)^2 + (pumping / 1 dB)^2 + 0.7 (clip / 3 dB)^2 + 0.5 (Inflator / 50 %)^2 + 0.5 (Soften / 50 %)^2 + 0.3 (Density)^2. Without a candidate that reaches it, the loudest one is set and the message says so. Test: 8 LU louder than the input in about 4 s for a 4.5 s excerpt (8 threads).
- All together at their maximum: -8.6 -> -7.3 LUFS on the benchmark with pumping 2.2 -> 1.1 dB; the ceiling test now also covers Classic and 26 bands with every new stage at maximum. CPU at 48 kHz: 26 bands 6.0 %, with all stages 8.5 %.
- The Limiter editor has two knob rows: Drive, Ceiling, Release, Lookahead, Link | Clip, Leveler, Density; then Adaptive Gain, Adaptive Speed, Transients, Soften, Adaptive Trans.

**Metrics region UI** (mockup v19, approved): a drag over the waveform of the reference player selects the region (at least 1 s), the edges can be dragged, the label in the zone shows the time and "analysing..." and has a cross that clears it; a click without a drag still seeks. The library table has a Metrics column.

## D-043 EQ band panel removed; static Auto match EQ; fast band limiting; loudness limits measured (2026-11-28)

**The user's report** (build 0.7.19): the floating EQ band panel covers the curve; points 2, 5 and 10 cannot be deleted with its cross; the limiter is still much weaker than Elevate; Auto match now makes huge dynamic low bands that pump; the gain of EQ point 5 once fell by itself.

- **EQ band panel removed** (the user asked for it, so no mockup). The panel followed its point; a dynamic band moves its point with the gain changes, so the panel moved away under the mouse between press and release and the cross never fired. The delete itself works for every band (a new check in the UI harness). The band is edited in the Dyn EQ editor and with the right click on a point (Delete is in that menu).
- **"Gain fell by itself"**: band 5 had Dynamic on (the screenshot shows it). The dashed curve and the moving point show the live dynamic gain (the default Range of 6 dB at -24 dB threshold cuts while the band is loud); the Gain knob does not move. Not changed; explained to the user. A host automation envelope written during Auto match would look the same, also mentioned.
- **Auto match EQ is static again**: the dynamic Sub and Bass bands of D-041 (3 dB range, 15/120 ms) pumped with the kick. The +3 dB cap, the boost penalty, the harmonics, the boom and pumping terms, the 30 Hz filter and mono below 120 Hz stay.
- **Fast band limiting** in the band stage (after Elevate): the overshoot of the newest input frame over the ceiling (known about 40 ms before it reaches the output, because of the bank latency) goes to the bands that carry it: weight ((share of the loudest band - 0.2) / 0.8)^1.5, at most Adaptive Gain (x1.5 when masked) dB; applied at the output frame as the deepest need of that frame and the next two (smooth attack), released per band (80 ms at 150 Hz, scaled by frequency^-0.3, 30-150 ms, faster after hits). It lowers the kick in its bands before the broadband core, so the guitars are ducked less. Measured: 26 bands Balanced at Drive 24 dB -8.6 -> -8.4 LUFS; with Adaptive Gain 12 and Aggressive -7.3.
- **What limits the loudness, measured**: on the benchmark mix the clean limit is about -7 LUFS. The chord of distorted guitars has a crest factor of 6-7 dB, so a gain that does not change the wave shape cannot bring it closer to the ceiling; Release (auto, 50 ms, 20 ms) changes nothing there. A hard clip at +24 dB reaches -1.3 LUFS: everything louder than about -7 comes from changing the wave shape (clipping, saturation), with distortion. Aggressive + Adaptive Gain 12 + Clip 6 + Density 100 reaches -7 LUFS already at Drive 14 dB with half the pumping of the plain band limiter. This cannot be compared with Elevate here (no Elevate in the tests); the user is asked to compare at equal output loudness.
- **Reach target** also tries the Aggressive mode, Clip up to 9 dB and (with bands) Adaptive Gain 12; Undo restores them.

## D-044 Black-box comparison with Newfangled Elevate; output clipper; tuned band stage (2026-11-28)

**The user asked** to look at how Elevate works, pointing at its installed .vst3. I declined to decompile it (licence and copyright; MasterMind is GPL) and proposed a black-box comparison; the user agreed.

**Tool**: `tests/CompareLimiters.cpp` (target `MasterMindCompare`, local only, not in CTest). It loads a VST3 like a host, lists its parameters (what any host shows), and drives both limiters with the same signals: the dense metal-like mix with a quiet 2 kHz pilot tone, a 55 Hz and a 1 kHz sine. For each, the gain is found by bisection for -9, -8, -7 and -6 LUFS; it reports the gain, the pilot pumping (level variation in 20 ms windows), the crest factor and the true peak, and the THD of the sines 12 dB into limiting. Elevate 1.14 ran with Match Level off (on by default: it matches the output level to the input), Ceiling -1.0, True Peak on.

**What the measurements showed about Elevate**: it is not "louder without distortion". It reaches -6 LUFS at +11.3 dB with 0.77 dB of pilot pumping and a crest factor of 5.0 dB, and it distorts a 55 Hz sine at +12 dB to -21 dB THD (about 9 %) and a 1 kHz sine to -34 dB. It lowers the crest factor (it changes the wave shape), its bands follow the peaks fast, and its output has a clipper (parameters Clipper Drive and Shape). Its band centres are Mel-spaced from 0 Hz (0, 102, 218, 351 Hz ...), so the low end is two bands.

**Changes, each measured with the tool**:
- `lim_out_clip` (0-6 dB, band modes): the core aims that many dB above the ceiling and a soft-knee clipper at 4x shaves the peaks back; the true-peak safety stage follows. A wide tanh knee was worse (it started early and lost 1 dB of headroom).
- The spectral clipper (`lim_clip`) clips only peaks that stand more than 6 dB above the band's own mean-square level (300 ms): a steady tone passes clean, drum hits lose up to the amount. Bass THD with Clip 2 dB: -16 -> -21 dB.
- Density (`lim_density`) also shortens the hold of the core, by up to 92 %: the gain may follow the waves, which lowers the crest factor (bass THD at Density 100 %: -37 dB).
- Fast band limiting: release by band 0.02 s x (1 kHz / f)^0.5 within 12-120 ms, x2 Transparent, x0.5 Aggressive, faster after hits; the band weight ((share - 0.1) / 0.9), cap 2 x Adaptive Gain. Broader weights (from 0.05, square root) pumped less but let a kick reach -0.93 dBTP in the ceiling test, so they were not kept.
- Factory preset **Loud Band Limiter**: 26 bands, Aggressive, Adaptive Gain 12, Clip 2, Out Clip 2, Density 100, Drive 6. Reach target also tries this set (with and without Inflator, and with Out Clip 1 and 3).

**Result** (same signals, same output loudness; gain = Elevate Gain or our Drive):

| LUFS | Elevate gain / pumping | MasterMind Loud Band Limiter gain / pumping | MasterMind 26 Balanced |
| --- | --- | --- | --- |
| -9 | 6.5 / 0.38 dB | 7.2 / 0.40 dB | 9.3 / 1.20 dB |
| -8 | 8.0 / 0.45 dB | 8.7 / 0.49 dB | max -8.3 at 24 dB, 1.87 dB |
| -7 | 9.4 / 0.56 dB | 10.3 / 0.64 dB | not reached |
| -6 | 11.3 / 0.77 dB | 12.3 / 0.85 dB | not reached |

Crest factor at -6 LUFS: Elevate 5.0 dB, MasterMind 5.3 dB. THD at +12 dB: 55 Hz both -21 dB; 1 kHz Elevate -34 dB, MasterMind -23 dB. Balanced stays the clean mode (-75 dB on the bass sine).

**Also in this round** (the user's report on 0.7.20): see D-043 for the EQ band panel and the static Auto match EQ.

## D-045 Limiter presets in the module header; the metrics region loops (2026-11-28)

- The user asked to remove the plugin-wide factory preset "Loud Band Limiter" (D-044): it only set the Limiter. It is gone; a "Loud Band Limiter" saved in an old project shows as missing, its values stay.
- Instead the Limiter header has a preset list (where the user pointed, left of Bands): Clean (26 bands, Balanced, every D-042/D-044 stage off), Punchy (Transients 30, Clip 1, Out Clip 1, Density 50), Loud (the set measured against Elevate: Aggressive, Adaptive Gain 12, Clip 2, Out Clip 2, Density 100), Classic (no bands). A preset sets the character, never Drive or Ceiling. The list shows the preset whose values match, otherwise "Custom". The user placed it on the screenshot, so no separate mockup.
- The metrics region of the song in the reference player now also loops the playback (the user's request): the player sets the loop of the monitoring section to the region of the song it plays, and clears it without a region. Only the region is analysed for the target (D-041), so what you hear is what the Eyes tab and Auto match compare with.

## D-046 Limiter grit above +3 dB Drive; value fields close on any click; advice texts stand alone; factory presets removed (2026-11-28)

- **Factory presets**: the user asked to delete all presets. Every factory preset except Init is gone (Djent Low-End Focus, Gentle Glue, Streaming Safe); user preset files and the Limiter module presets stay (they are not plugin presets).
- **Grit**: the user hears the Limiter "crunch" above +3 dB of Drive. A new measurement in `MasterMindCompare grit`: a steady 1 kHz tone and a distorted guitar chord under hard kicks; the energy 950-1050 Hz without the tone, relative to the tone, collects the modulation (ducking at the kick rate) and distortion products on a held note. Before this change: Clean (26 bands, Balanced) -47 / -29 / -20 / -17 dB at +3 / +6 / +9 / +12 dB; Classic -46 / -24 / -17 / -16; Elevate -34 / -37 / -38 / -30. Our steady notes are ducked by every kick: the broadband core takes the part of the peak the bands do not.
- Change: the fast band limiting also weights the bands with an attack (fast level over slow level, from 3 dB), at 0.6, next to the dominant bands (full weight); the cap is 3 x Adaptive Gain. Clean now -48 / -32.5 / -23 / -20 dB, pumping of the pilot on the benchmark mix at -9 LUFS 1.20 -> 0.93 dB. Loud: pumping 0.40 -> 0.50 dB at -9 LUFS (the snare attacks now lower the bands of the pilot), grit at +9 dB -27 -> -28 dB.
- Tried and not kept: (a) attack weight 1.0 with the dominant weight halved: grit better (-38 at +6) but the pinpoint test failed (the kick bands got less reduction and the core ducked more); (b) a larger cap: no change (the bands already take the full need); (c) lowering the attacked bands by what the whole frame needs given the share of the peak they carry: over-reduction, less loudness, more grit. Measured: Drive mode, Density, lookahead and Out Clip barely change the grit of Clean; without the band adaptation (Adaptive Gain 0) Clean equals Classic.
- Conclusion: the remaining gap to Elevate needs real per-band limiting (each band limited from its own peaks with lookahead, the core only as a safety stage), a larger rework of the band stage; proposed to the user.
- **Value fields**: a click anywhere in the window closes an open knob value field and commits it like Enter (the editor listens to every mouse press and takes the keyboard focus from a text field that was not clicked). Not testable in the headless harness (no keyboard focus without a window); in the REAPER checklist.
- **Advice texts** (mockup v22, texts only): the second line of the hint bar must read on its own; seven advices that began with "Так" or "Тогда" (pointing back to the first line) were rewritten, among them SC HPF of Bus Comp, which the user found unclear.

## D-047 Six-band Saturation at the tonal balance limits (mockup v21, approved 2026-11-28)

- The user asked for as many Saturation bands as the tonal balance has, with the same limits. Saturation now has six bands: Sub 20-60, Bass 60-150, Low-mid 150-500, Mid 0.5-2k, Presence 2-6k, Air above 6 kHz. The crossovers are fixed (Linkwitz-Riley 4th order at 60, 150, 500, 2000, 6000 Hz in a cascade; band k passes the allpasses of every later split, so the bands sum to an allpass of the input; test: every tone from 40 Hz to 12 kHz within 0.25 dB at Drive 0).
- **Parameters**: `sat_b1..b3_*` keep their IDs and their place in the list and are now Sub, Bass and Low-mid; `sat_b4..b6_*` (drive, type, bias, mix, out, solo, mute) are appended at the end of the list. `sat_xo1_freq` and `sat_xo2_freq` stay (renamed "Old Low/Mid", "Old Mid/High") only for the migration. The meaning of `sat_b1..b3` changed, which is a breaking change of the saved format; the user asked for it, so a migration was written.
- **Migration** (`params::migrateSaturation`, state version 2): a project (state version 1) or a preset without `sat_b4_drive` gets six bands; each new band takes all settings of the old band that contains its centre (35, 95, 274, 1000, 3464, 9798 Hz) under the old crossovers. With the defaults (150 Hz, 3 kHz): Low -> Sub, Bass; Mid -> Low-mid, Mid; High -> Presence, Air. Test with default and moved crossovers.
- **Editor** (mockup v21): the graph shows six regions with dashed fixed crossovers and a drive handle per band (the label shows the drive only); six compact columns: name and range with S/M, the transfer curve and Drive, the type as a dropdown (it was a radio list), Asym, Mix, Out. In the compact window the band switch has six entries.
- **Auto match**: the gentle density of D-031 on six bands: Sub Tape 1 dB, Bass Tape (its drive is the search knob that was the Low drive), Low-mid and Mid Tube 1 dB at 50 %, Presence and Air clean.

## D-048 Whole-number knobs; Bus Comp and a four-band Multiband from the mastering tables (2026-11-29)

- The user asked that every knob of every module turns in whole numbers (the Bus Comp attack showed long fractions), and that Bus Comp and Multiband follow two mastering tables (typical values and recommended ranges). No mockup (the user waived it); the tooltip texts are in the text-only mockup v23.
- **Knob steps** (UI only): `params::knobStep` gives the step of every float parameter: 1 in its own unit (dB, ms, Hz, %, LUFS, degrees), 0.1 for ratios, the true peak ceiling (dBTP) and unitless ranges of 20 or less (Q, guard threshold). Drag, mouse wheel (about 2 % of the travel per notch, at least one step; Shift one step) and typed values snap to the step; the ends of a range stay reachable (0.5 ms lookahead, 0.1 Q). The knob text prints the snapped value with the decimals of the step (`params::formatStepped`). The parameter ranges stay continuous, so host automation and Auto match are not quantised.
- **Bus Comp** (table: ratio 1.2-4, attack 10-50 ms, release 100-400 ms or Auto, knee soft to medium, makeup 0 to +4 dB, SC HPF 40-150 Hz, link 70-100 %, mix 70-100 %, gain reduction 0.5-4 dB):
  - new `bus_ratio_v` (1.2-4.0:1, default 2.0, appended); the old choice `bus_ratio` stays only for the migration ("Bus Comp Ratio (unused)").
  - new `bus_makeup` (0 to +4 dB, default 0, appended): the makeup when Auto makeup is off (it was 0 before, so old projects sound the same); Auto makeup is now limited to 4 dB (it was 12).
  - ranges and defaults: attack 10-50 ms (25), release 100-400 ms (200, Auto on), SC HPF 40-150 Hz (90), mix 70-100 % (100), link 70-100 % (100). Saved values outside a new range are clamped on load. Host automation of these parameters maps to the new ranges.
  - knee: the choice index 1 is now "Medium" (a 3 dB knee) instead of "Hard" (0 dB); Soft stays 6 dB. A breaking change of the meaning of `bus_knee` = 1, asked for by the user.
  - the gain reduction history says "typical: 1-2.5 dB"; the threshold tooltip names 0.5-4 dB as the limit.
- **Multiband: four bands** Sub 20-120 Hz, Low-mid 120-650 Hz, High-mid 650 Hz-5.5 kHz, Air above 5.5 kHz (crossovers 120, 650, 5500 Hz; the table gives 500-800 Hz and 5-6 kHz for the two upper splits). `mb_b1..b4_*` and `mb_xo1..3_freq` keep their IDs; `mb_b5_*` and `mb_xo4_freq` stay unused ("(unused)" in their names). Per-band ranges and defaults (ratio, attack, release): Sub 1.5-2.0 (1.8), 30-70 ms (50), 150-300 ms (200, Auto on); Low-mid 1.3-1.8 (1.5), 20-50 ms (35), 100-200 ms (150); High-mid 1.2-1.5 (1.4), 10-30 ms (20), 50-150 ms (100); Air 1.1-1.5 (1.3), 1-10 ms (5), 20-80 ms (50). Ratio moves in 0.1 steps. The DSP is a three-split Linkwitz-Riley cascade (band 1 passes the allpasses of splits 2 and 3, band 2 of split 3) or three linear-phase low-passes.
- **Migration** (`params::migrateCompressors`, state version 3; presets by the missing `bus_ratio_v`): Bus Comp ratio from the old choice (clamped to 4:1); with Multiband on, each new band takes all settings of the old band that contains its centre (49, 279, 1891, 10488 Hz) under the old crossovers (defaults: Low -> Sub, Mid -> Low-mid, Hi-mid -> High-mid, High -> Air); with Multiband off, the bands take the new defaults; the crossovers take 120, 650, 5500 Hz; every value is clamped to the new ranges. Test: `[state][compressors]`.
- **Auto match**: four Multiband threshold dimensions (17 in all); the band crest factors fold the six tonal bands onto the four Multiband bands; the fixed setup uses the per-band defaults and the Bus Comp table values (2:1, 25 ms, 90 Hz).
- Tests that switched the Multiband off with ratio 1:1 now bypass the bands (the ratio cannot go below 1.1).

## D-049 Performance pass without a change of sound (2026-11-29)

- The user asked for a lighter plugin on the master channel with the behaviour unchanged and no edge case removed. Every change below is **bit-exact**: the same arithmetic in the same order, only less of it or several values side by side. Proof: a golden test (`[golden]`, hidden; writes the chain output of six configurations — typical, odd block sizes, high quality, linear phase, loud limiter with all D-042 stages, mid/side — and compares it later) shows a difference of exactly 0 after every step; unit tests compare the new oversampler with `juce::dsp::Oversampling` and the saturation shaper with the D-047 formula bit for bit.
- **Measurements** (`[.bench]` "CPU per module of the chain": 20 s of a dense test mix, 48 kHz, 512-sample blocks, one core of the build PC; all modules on with typical settings): 14.4 % -> 9.9 % of real time (Quality High: 18.1 % -> 12.5 %). Limiter 6.4 -> 4.0 %, Saturation 2.8 -> 1.7 %, Dynamic EQ 2.3 -> 1.9 %, Inflator 1.7 -> 0.85 %, Multiband 1.6 -> 1.1 %, Bus Comp 0.54 -> 0.43 %.
- **True-peak detectors** (limiter 8x/96 taps, meters 4x/16 taps): the phases run side by side in SSE lanes, each lane adds its taps in the scalar order (no fused multiply-add on MSVC x64), about 2.5x faster.
- **Oversampling** (Inflator, Saturation, limiter clippers): `FastOversampling` replaces `juce::dsp::Oversampling` (half-band equiripple FIR, maximum quality, integer latency) with the same JUCE-designed coefficients and the same Thiran fractional delay. JUCE shifts the whole filter state for every sample; here the state is a linear history moved once per block and four outputs are computed in SIMD lanes. 3-4.6x faster.
- **Resonance suppressor**: the window-edge factors `2^(+-width/2)` once per frame instead of twice per bin; no `pow` for a bin without reduction (10^0 is exactly 1); the meter takes the smallest gain and converts it once (the dB conversion is monotonic).
- **Multiband and Bus Comp, fully linked** (Link 100 %, the default): the level, the compressor curve and, when both channels have the same smoothed reduction, the gain are computed once for both channels.
- **Saturation**: the bias offset of each band is computed once per sample for both channels and only when the bias or the type changes; the six-band split runs both channels side by side (`StereoCascade`, `StereoLinkwitzRiley`, bit-exact with one filter per channel).
- **Spectrum view** (message thread): the EQ band filters are designed once per paint instead of once per point of the 400-point curve.
- Not done (they would change the sound slightly or need a large rework): approximate `pow`/`log`, incremental filter building in the spectral bank, block-wise gain smoothing.

## D-050 Last Stand in the Limiter, no Output card, Multiband auto gain, solo for the ears only, new Bus Comp graphics, one Auto match mode (2026-11-29)

The user asked for all of this without a mockup ("макет не нужен"); the tooltip texts are in the text-only mockup v23.

- **Last Stand**: the Output Gain (`out_gain`, ID kept, renamed "Limiter Last Stand", -12..+12 dB) is a knob of the Limiter between Drive and Ceiling. It is a gain after the limiter followed by a final true-peak stage at the Ceiling (a nested limiter, 1 ms look-ahead, Aggressive), so the gain can never lift the true peak over the Ceiling (test: +3, +6, +12 dB stay at -1 dBTP). Below +0.01 dB a delay line of the same length replaces the stage; switching crossfades in 10 ms after a warm-up with a sample clamp at the Ceiling. The limiter latency grows by the stage (about 2 ms). Old projects with a positive Output Gain are now limited at the Ceiling (before, they could exceed it).
- **No Output card**: nine module cards (they take the free space). The Output stage stays at the end of the chain for the dither only and is always on (`out_on` is unused, "(unused)" in its name). Dither (Off, TPDF, Noise-shaped; 16/24 bit) and Quality are in the options menu (gear). Reach target and the loudness target are removed (the user does not need them; `out_target` stays unused); `LoudnessSearch` is deleted.
- **Multiband auto gain**: new `mb_b1..b4_auto_gain` (appended, default off), button **A** in each band. The band gets back its average gain reduction (the reduction smoothed over about 1 s, mean of both channels); Makeup adds or removes level on top. The UI shows the auto gain in green next to GR. Test: a band compressed by 4.6 dB returns to -0.04 dB.
- **Solo for the ears only**: solo in Multiband and Saturation no longer changes the module output. The module writes the soloed bands into a solo tap (Saturation: summed at the oversampled rate and brought down by a second oversampler); the chain delays it by the latency of the later modules and the processor plays it after the analysis tap. The chain output, which the analysis (tonal balance, loudness, checks) and the later modules hear, is the whole mix. Test: with a solo the chain output is bit-identical to the output without it.
- **Bus Comp editor**: knob row (with Makeup, which shows "Auto +x.x" while Auto makeup is on), header with model, knee (Soft / Medium), Auto release, Auto makeup; three graphs: the transfer curve with the threshold, the knee zone, the compression area and a live dot with a 1-second trail; a gain-reduction meter with the zones of the mastering table (0.5-4 dB useful, 1-2.5 dB typical, over 4 dB red) and a 3-second peak hold; a 10-second history of the detector level against the threshold with the gain reduction from the top and the typical zone.
- **One Auto match mode** (replaces Fast, Hybrid, Precise): the "most accurate" approach proposed to the user, built from variants 2, 3, 5 and 7: (1) analyse the neutral chain and the user's current settings; (2) start point from the measured distributions (the D-031 formulas: EQ from the tonal difference, thresholds from the crest factor per band, width, Drive) with corrections; (3) separable CMA-ES around it (sigma 0.12, 16 x 18), with the distance measured in 1/3-octave bands from 31.5 Hz to 16 kHz against the corridor of the reference set as a dead band (at least +-1 dB), plus the crest per band, loudness, width, and artefact costs (pumping, limiting over 4 dB on average, clipping over 2 dB, low boosts, boom); (4) verify with the user's limiter (loudness by the secant method) and keep the current settings unless the result is at least 10 % closer. The sections are matched by the user: the reference region (D-041) and the part of the song that is playing. Measured: 301 passes in about 52 s on the build PC (8.5 s excerpt). New button: a gradient pill with a target mark.

## D-051 The Pultec EQ replaces the Dynamic EQ (mockup v24, approved 2026-11-29)

- The user asked to replace the EQ module with a Pultec, using EQP-WDF-1A (https://github.com/ABSounds/EQP-WDF-1A, Alberto Barrera, SMC 2024; GPL-3.0, compatible with MasterMind, D-038). The user chose to replace the whole Dynamic EQ: the 10 bands, dynamic bands, linear phase, the band points on the spectrum, the floating band editing, Match EQ code and the resonance suppressor are removed (`DynamicEq.*`, `Resonance.*`, `EqControls.*`, `MatchEq.*`).
- **DSP** (`Source/dsp/PultecEq.*`): the EQP-1A circuit as a wave digital filter, ported from `EQP1A.h/.cpp` (component values, control mapping, the 15.4882 makeup of the insertion loss) on chowdsp_wdf (BSD-3-Clause, `Source/third_party/chowdsp_wdf`, licence file next to it). One model per channel at the oversampled rate of the Quality setting (2x normal like the original, 4x high; `FastOversampling`, D-049). The knobs glide over about 20 ms in 16-sample steps (no clicks); the frequency switches act at once like the hardware. Output gain -12..+12 dB after the model.
- **Knob scale**: 0..10 in whole steps like the marks of the hardware. Low Boost and Low Atten follow the skew 0.3 of the original knobs (the marks sit evenly on the knob travel); measured: Low Boost 10 = +15.9 dB, Low Atten 10 = -19.9 dB at 60 Hz, High Boost 10 = +13.1 dB at 10 kHz, High Atten 10 = -18.7 dB at 20 kHz (test table "Pultec EQ: dB per knob position").
- **Parameters**: appended `pq_lo_freq` (20/30/60/100 Hz, default 60), `pq_lo_boost`, `pq_lo_atten`, `pq_hi_freq` (3/4/5/8/10/12/16 kHz, default 10), `pq_hi_boost`, `pq_hi_bw` (default 5), `pq_hi_atten_freq` (5/10/20 kHz, default 20), `pq_hi_atten`, `pq_out`. `eq_on` switches the Pultec ("Pultec EQ On"). The `eq_b*`, `eq_phase` and `rs_*` IDs stay, unused ("(unused)" in their names). Old projects keep `eq_on` but not their EQ bands (no sensible mapping); the Pultec starts flat (all knobs 0). The user accepted this.
- **Editor** (mockup v24): Response graph measured from the model (impulse at 96 kHz, FFT; re-measured at most every 100 ms while a control moves): the whole curve and its four parts dashed; sections Low frequency, High frequency, High atten, Output; under each knob the dB it gives (measured); a low readout in the header. The spectrum at the top shows the real signal only (the user's change to v24); its left dB scale is shown in the Delta view only.
- **Tooltips and advice**: `pq.*` texts, the module text, and the tonal advice (TBA) point to the Pultec; the Eyes tab names the Pultec knob that pushes a band the wrong way.
- **Auto match**: four Pultec knobs instead of six EQ gains (Low Boost 0..4, Low Atten 0..5 at 60 Hz, High Boost 0..5 at 10 kHz, Bandwidth 5, High Atten 0..5 at 20 kHz), whole steps; formulas and corrections go through the measured dB table. Low-mid and Mid cannot be corrected by the EQ any more (coarser tonal matching, as told to the user). The resonance-suppressor fix for a harsh mix is gone.
- **Phase rotator** (Low-End): the four first-order allpasses now run in direct form I. The transposed form clicked when the angle was automated with the pole near z = 1; the extra latency of the Pultec moved the test signal and showed it.

## D-052 Adaptive Gain fix, Bus Comp ratio values, Low-End mono solo, no limiter presets, new texts, Auto match leaves Input (2026-11-29)

No mockup (the user waived it).

- **Adaptive Gain** (user: above 1 dB the sound turns into a pumping, hissy mush). Diagnosis with the black-box tool (D-044) on a kick, a held 110 Hz bass note, a 1.5 kHz tone and cymbal noise: the fast band limiting (D-043) let a band drop by up to 3 x AG dB (x1.5 when masked), so on every kick the low band took nearly all of the reduction. Drive +10 dB: the bass note dipped 8.9 dB (Classic 5.4 dB), the highs rose about 2.5 dB against the lows (brighter, hissy), and the loudness stayed the same (-9.0 -> -8.8 LUFS). Fix: the cap is now 1 x AG (x1.5 when masked), so the knob acts gradually (the old 1 dB is now about 3 dB); the default is 3 dB (was 6). A slower band release with a 30 ms hold was tried and dropped: the onset click of a kick also touches the middle bands, and holding them made the middle pump more (the test "Spectral limiter ... pumps a steady tone less" failed). The remaining deeper low-end dip with large AG is how band limiting works (the low band carries both the kick and the bass); the tooltip says to stay at 2-3 dB.
- **Bus Comp ratio** takes only 1.2, 1.5, 2, 3 and 4:1. `bus_ratio_v` keeps its ID; its range is a custom NormalisableRange (`Spec::snapValues`) that steps evenly through the five values for the host, the knob (the wheel moves one value per notch) and saved states (other values snap to the nearest). Whole ratios print as "2:1".
- **Low-End mono solo**: new `lem_mono_solo` (appended, not automatable), button S next to the blue Mono button. The Low-End output below the Mono frequency (Linkwitz-Riley of the Mono slope) goes to the solo tap of D-050: it is heard, while the analysis and the tonal balance hear the whole mix (test: the chain output is bit-identical with and without the solo).
- **Limiter presets removed** (Clean, Punchy, Loud, Classic and the dropdown in the Limiter header; D-045 is withdrawn).
- **Texts** (ASD-STE100, in the text mockup v23): every Limiter knob and Saturation Asymmetry rewritten; `le.solo` added; `li.preset` removed.
- **Auto match leaves the Input module alone**: no trim to -16 LUFS, no subsonic filter at 30 Hz (D-041) any more; the Limiter Drive takes the loudness.

## D-053 Low-End rework: Sub Synth, Bass Lift, Harmonics characters, Tighten, Delta, a graph of what the module does (2026-12-01)

No mockup (the user waived it). The user's mixes usually lack sub and bass; the module now adds them, and the editor shows what it does.

- **Order in the module**: Mono maker -> Phase rotator -> Tighten -> Bass Lift -> Harmonics -> Sub Synth, all on mid/side. The new stages are skipped when they are off (Lift 0 dB, Tighten 0 %, Sub off), so the default output is bit-identical to D-052 (golden test and binary null test pass).
- **Sub Synth** (`lem_sub_on`, `lem_sub_mode`, `lem_sub_amount`, `lem_sub_tune`, `lem_sub_decay`, `lem_sub_octave`): a clean sine added to the mid, soft-limited to -4.4 dBFS (0.6 tanh).
  - Kick: an onset detector on the 35-120 Hz band of the module input (the fast level 8 dB over its 250 ms average, re-armed when it falls back to 1.5 x the average, 60 ms hold). The sine starts at 1.5 x Tune and glides down to Tune in 25 ms; 3 ms attack to 1.4 x the kick band level (the loudest in the first 35 ms), then the Decay. The kick fundamental is measured from zero crossings 35-120 ms after each onset, median of the last 8 kicks; Auto tune copies it to Tune.
  - Follow: YIN pitch detection (threshold 0.2, parabolic interpolation) on the 30-160 Hz band decimated to about 4 kHz, window 256, every 20 ms, range 35-160 Hz; the sine follows the note (or an octave down), folded into 25-100 Hz, and fades out when the confidence is below 0.75.
  - The detectors run whenever Sub Synth is on, so the kick frequency is known also at Amount 0.
- **Bass Lift** (`lem_lift_db` 0-6 dB, `lem_lift_freq` 60-200 Hz): an RBJ low shelf (Q 0.71). Dynamic: the 40 Hz-Freq band level against its own average (rises in 0.3 s, falls in 2 s); every dB above the average takes 1/9 of the lift away, down to 35 %.
- **Harmonics** (the Translator, `lem_tr_*` kept): four characters by Chebyshev polynomials of the envelope-normalised 30-90 Hz band (finite order, no aliasing): Clean (2nd/3rd as before, bit-identical), Warm (0.65 T2 + 0.25 T4 + 0.10 T3), Growl (0.45 T3 + 0.30 T5 + 0.15 T7 + 0.10 T2), Tape (0.40 T2 + 0.45 T3 + 0.15 T5). `lem_harm_tone`: a 300 Hz shelf on the harmonics, -6 dB low shelf (darker) to +6 dB high shelf (brighter).
- **Tighten** (`lem_tight_amount`, `lem_tight_speed`): the low band below 150 Hz of mid and side (linked detector |M| + 0.5 |S|) is turned down where its fast envelope (attack 4-20 ms, release 40-150 ms by Speed) is more than 2 dB over its slow envelope (attack 0.3 s, release 1 s); 0.75 dB per dB at 100 %, at most 12 dB. A steady note is not touched.
- **Delta** (`lem_delta`, not automatable): the solo tap of D-050 plays what Tighten, Lift, Harmonics and Sub add or take away (the output minus the signal after the mono maker and rotator); the analysis and the tonal balance hear the whole mix. It has priority over the Mono solo.
- **Meters**: sub peak, the lift now, the Tighten reduction, the output/input peak growth per block, the kick frequency, the bass pitch and its confidence, a kick flag; a lock-free FIFO (juce::AbstractFifo, 8192) carries the low-passed (400 Hz, 24 dB/oct) mid of the module input and output, decimated to about 2 kHz, to the editor.
- **Editor**: the graph (FFT 2048 at about 2 kHz, 1/6-octave bands, 20-300 Hz) shows the module input (grey) and output (orange), green where the module adds, red where it takes away, the mono zone, the Bass Lift shelf now (fill) and set (dashed), the Sub Synth note with a pulse on each kick, the harmonics it adds (x2, x3, ...) of the strongest note, the rotator; handles for Mono, Lift Freq, Tune and Rotator. Six sections: Sub Synth, Bass Lift, Harmonics, Mono, Tighten, Phase (the rotator dial is replaced by the Rotate knob; the before/after waveform and Auto stay). Header: Delta, Match low end, Low (energy out/in below 300 Hz) and Peaks (peak growth). Two rows of three sections, three rows of two in narrow windows.
- **Match low end**: Sub (20-60 Hz) and Bass (60-150 Hz) of the last 10 s against the tonal target: Sub Amount + 8 % per missing dB (at most 70 %), Lift + 1/0.7 dB per missing Bass dB (0.5 dB steps, at most 6), Harmonics 6 % per missing dB (at most 40 %), Tune from the measured kick. A second click restores the previous values.
- **Auto match** sets the new stages neutral (Sub off, Lift 0, Clean, Tone 0, Tighten 0, Delta and solo off).
- **Tooltips** (ASD-STE100): new `le.sub.*`, `le.lift`, `le.liftfreq`, `le.harmtone`, `le.tight`, `le.tightspeed`, `le.submode`, `le.subauto`, `le.suboct`, `le.subinfo`, `le.subon`, `le.harmon`, `le.harmchar`, `le.harmmeter`, `le.liftmeter`, `le.tightmeter`, `le.monoon`, `le.roton`, `le.delta`, `le.match`, `le.readout`; `le.graph`, `le.trans`, `le.trmix`, `le.mono`, `le.rotfreq` rewritten.

## D-054 Low-End section dots, Solo on the graph, Sub decay in note values, Pultec low cut and high cut (2026-12-01)

No mockup (the user waived it).

- **Low-End sections switch with their dots**: a click on the coloured dot or the title of a section turns it on and off; the On buttons of Sub Synth, Harmonics, Mono and Phase are gone. Bass Lift and Tighten get their own switches, `lem_lift_on` and `lem_tight_on` (appended, default on, so old projects sound the same; off fades the lift and the reduction out over 50 ms).
- **Solo** moved from the Mono section to the graph, next to the blue Mono line (`lem_mono_solo` as in D-052; the tonal balance still hears the whole mix).
- **Symmetric sections**: two rows of three equal sections (three rows of two in narrow windows). Each has the dot and title on the left of the header, at most one control on its right (Kick/Follow, the character, Auto of the rotator), three knob cells on the left of the body (two knobs are centred) and a display on the right in one form (value, caption, bar): Sub Synth note with Auto tune or Octave and the decay list, lift now, harmonics level, the low-band correlation of the output (new in the Mono section), the Tighten reduction, the waveform in/out. The knobs of a section that is off, and knobs that do nothing in the current mode, are dimmed.
- **Sub Synth decay in note values** (`lem_sub_decay_sync`: Free, 1/1, 1/2, 1/4, 1/8, 1/16, appended): with a note value the decay time constant is the note length at the project tempo / 3, so the sub is about 26 dB down at the end of the note. The tempo comes from the host play head (120 BPM when the host gives none); the Decay knob then prints the note value.
- **Pultec low cut and high cut** (`pq_lowcut` Off/11-300 Hz, `pq_highcut` 3-22 kHz/Off, appended): 12 dB/oct Butterworth filters after the Pultec model and its Output gain, at the host rate. The lowest (highest) position is Off (`Spec::offEnd`, printed "Off"); switching on or off fades over 20 ms, frequency changes glide over 50 ms. The Response graph includes them. The low-end trick note under Output moved into the Atten tooltip only.
- Default output stays bit-identical (golden and binary null tests).

## D-055 Tooltip audit: every control says where it works; English tooltips replaced (2026-12-02)

No mockup (texts only).

- **Where it works**: knob and control tooltips get a section "Где работает" with the module, the section and the frequency band, filled with the current values (`scope.*` templates in UITIPS; placeholders such as `{lo}`, `{mono}`, `{split}`, `{range}`). Multiband controls name their band and its crossover range; every Saturation control names its band (fixed edges 60, 150, 500, 2000, 6000 Hz) and gets band advice (`sat.band.1` to `sat.band.6`).
- **Low-End knob titles** name the section ("Sub Synth · Amount", "Harmonics · Amount", "Tighten · Amount", "Mono · Freq", ...), because several knobs share a label.
- **Corrected texts** (checked against the DSP and measured, see the hidden `[.audit]` tests in `tests/PerfTests.cpp`):
  - Multiband has four bands (was "five"), Saturation six (was "three"); the Saturation graph has no crossover handles (the edges are fixed).
  - Stereo does not make the low end mono; it leaves the band below the Low-End Mono frequency unchanged. M/S balance works on all frequencies; the guard works on Mid and High.
  - The DC blocker of the Input works only with the HPF button (the old English tooltip said "always on").
  - Pultec: the low boost is broad (at 4 about +3 dB up to 300 Hz, +1.4 dB at 1 kHz); Boost plus Atten at one frequency lowers the region around 1 kHz, not 200-300 Hz (Boost 6, Atten 4 at 60 Hz: +6.6 dB at 60 Hz, -1.6 dB at 1 kHz); High Atten 20 kHz at 2-3 lowers 10-20 kHz by 0.5-2.3 dB.
  - Bus Comp threshold range -40 to 0 dB; Sub Synth level at 100 % (+3 dB over the kick band, +1.5 dB over the bass band, never above -4.4 dBFS); Decay is a time constant (about -9 dB after Decay); Bass Lift gives half the lift at Freq; Harmonics tone is a 300 Hz shelf of up to 6 dB; Tighten numbers (2 dB threshold, 12 dB maximum, attack 20-4 ms, release 150-40 ms).
- **English free-text tooltips** ("t:...") on 30 controls and displays are replaced by approved Russian texts (`c:` keys): Multiband band buttons and crossovers, Bus Comp Auto buttons, Knee, curve, meter and history, Limiter Auto release, Stereo guard, Input HPF, Auto match Stop, the low-end channel, the band listen, the spectrogram, the album and the reference player buttons.
- Long sentences (over 20 words) split (ASD-STE100); lists stay as lists.

## D-056 Precise tonal balance, one reference or the average, the hexagon, Limiter steps, scale 100/125/150 %, Multiband and Pultec fixes (2026-12-02)

No mockup before the code (the user asked for the code first and a detailed mockup after it: `docs/mockups/m1-main-window-v25-2026-12-02/`, real renders from the UI harness, `MM_GALLERY=<folder> MasterMindUiTest`).

- **Tonal balance measurement** (`analysis/TonalBands`), after the audit of D-055 (hidden `[.audit]` tests):
  - A band is its mean-square power ((L^2 + R^2) / 2) in dB relative to the ungated K-weighted mean-square power of the same audio (the basis of LUFS), not a share of the total energy. A louder sub now moves the other bands only through the loudness: +0.4 dB instead of -1.5 dB in the audit.
  - 20-250 Hz from the decimated low stream (about 1.5 kHz) with a 4096-point Hann FFT (0.37 Hz bins); 250 Hz-16 kHz from its own Hann FFT of 5.4-5.9 Hz bins at every sample rate, independent of the spectrum display FFT. Hann, 50 % overlap; frames count only when the ring is full. A sine 2 Hz from an edge (58, 61.7, 146.8 Hz) counts 99.8-100 % in its own band (before: 52-79 %). The display FFT size no longer changes the readings; 44.1 / 96 kHz read within 0.1 dB of 48 kHz.
  - The spectra of the references and the live delta are relative to the same K-weighted level.
  - Reference caches get the key suffix `|t2` (old cache files are analysed again). `TrackAnalysis.tonalMethod` (2); album passports stored before have method 1 and stay out of the tonal comparisons.
  - Analysis of a 5-minute file: 4.2 s locally (limit 5 s).
- **Target**: the selected reference (buttons 1-6 in the top bar or under the hexagon), or Average of every loaded reference. Without a reference there is no target: the tonal balance shows no numbers and no lights. A song put into a slot becomes the selected reference. Corridor: +/-1 dB for one reference or two, 10th-90th percentile with three or more; the green zone is max(threshold, corridor), the yellow zone 1.5 dB wider. "In set" is no longer used (the button is gone).
- **Eyes**: the target buttons of the tonal balance and the loudness are removed; the header names the target.
- **References**: the slot panel is replaced by a hexagon (Sub, Bass, Low-mid, Mid, Presence, Air) with the polygon of every analysed reference (the radius is the band against a neutral -4.5 dB/oct slope, +/-8 dB), the buttons 1-6 and "Average of all references", and the list of the slots. The polygons come from the analysis of the whole song (or its region), available as soon as the song is analysed, not from the playback; the playing reference is drawn thicker.
- **Pultec**: the Response graph redraws when Low cut or High cut changes.
- **Multiband**: no Link knob and no MS button (every band is stereo and fully linked; `mb_bX_link` and `mb_bX_mode` stay in the state and are ignored); the MS place takes "Auto R" (`mb_bX_rel_auto`), so Auto release can be switched on again after the Release knob was moved. B (bypass) passes the band without compression but keeps its Trim (test). Default crossover type: Linear phase (adds 2048 samples, about 43 ms at 48 kHz, to the plugin latency); Auto match no longer sets it.
- **Limiter**: idle while Drive is 0 dB and every loudness stage is 0 (Clip, Leveler, Soften, Density, Out Clip, Transients, Last Stand): the chain takes the bypass path (same latency), so switching the Limiter on never changes the sound (audit: identical output at 0 dBFS peaks). The editor shows six numbered steps in the order of work (1 Ceiling, 2 Drive, 3 Release, 4 Bands, 5 Loudness stages, 6 Last Stand); the next step is outlined; the header shows "idle: raise Drive".
- **Scale**: the size button becomes one switch with three sectors, 100 % (1280 x 800), 125 % (1600 x 1000) and 150 % (1920 x 1200), clamped to the screen (spec section 8 named 100 and 120 %).
- **Tooltips**: new `hex.*`, `mb.relauto`, `li.steps`; `size`, `mb.xotype`, `mb.bypass`, `li.drive`, `scope.li` rewritten.

## D-057 Reference loudness match fixed per song, player volume (2026-12-02)

No mockup before the code (the user asked for the change directly; a render of the player follows).

- **Match**: the default mode is now "Auto: whole track, fixed per song (integrated)". The gain is our integrated loudness minus the integrated loudness of the reference, computed once when the song starts (a new song, a new mode), and it does not move while the song plays. A resume keeps the gain unless our integrated loudness moved by more than 1 LU since. Without a measurement of our track, the player shows "play your track first". The old default (short-term of the current section, spec 7.1 "Auto: short-term for the current section") moved the level all the time with the sections of both songs; it stays in the menu as "Auto: follows the sections". The gain no longer fades in at the start of a song.
- **Player volume**: a "Vol" bar in the reference player, -30 to +12 dB in 0.5 dB steps, on top of the match; a double click returns 0 dB, the wheel moves 0.5 dB. It changes only the monitoring output: the analysis of reference files (tonal balance, hexagon, loudness) reads the files and never sees it; the "match" readout excludes it. Kept in settings.json (`refVolumeDb`) for every project.

## D-058 Tips in place of the Checks panel, advice per direction, Saturation Mute keeps the band (2026-12-02)

Mockup v26 approved by the user: `docs/mockups/m1-main-window-v26-2026-12-02/tips.html`.

- **Tip card** (`ui/Widgets` `TipCard`, `makeTip`): the tip of the control under the mouse is no longer shown in the footer (the footer shows only the version). The card takes the place of the Checks panel (Master, Eyes, Overview); a long tip grows upwards over the panels above. Where no Checks panel is shown (Low-End, Stereo, Spectrogram, Album, References, small Master windows) the card floats in the bottom-right corner, or in another corner when it would cover the control. A row of Checks or Tonal balance opens its advice inline under the row (the panel stays under the mouse). The card never takes the mouse. In the compact window the description is cut to its first sentence.
- **Format** (ASD-STE100): "Module — Control" with the band and its frequencies (Multiband, Saturation); a red line when the module is off; "Описание"; "Совет" with the first step and then what each direction does: "▲ Больше / ▼ Меньше" for knobs, "● Вкл / ○ Выкл" for buttons, the option names for lists. The new table `DIRS` of the mockup (132 entries; band-specific keys such as `sat.drive.2`) feeds `tips::directions()`; the UI harness fails on a key without a knob or control. The section "Где работает" (D-055) is removed; the `scope.*` texts stay in the mockup table but are no longer used.
- **Saturation Mute**: the button removes the saturation of the band; the band stays, clean, as with the knobs untouched (before: the band was removed from the sound). A muted band can still be soloed. Test: a 100 Hz tone with Drive 18 dB comes back at its own level without harmonics.
- **Analysis speed** (CI 0.7.35 failed the spec limit by 1 ms: 5.001 s for a 5-minute reference): the tonal FFTs (`TonalBands`) and the spectrum frame (`TapAnalyzer::analyseFrame`) now transform both channels in one complex FFT (z = L + iR) instead of two real FFTs, and separate them after it. Same readings (all tests and the `[.audit]` tonal numbers unchanged); the 5-minute analysis takes 3.0 s locally instead of 4.2 s.

## D-059 Stereo fixes, idle modules, CPU work (2026-12-03)

Audit of the Stereo module (white noise, input correlation +0.3) found: the guard read the correlation before the width (at 200 % width and threshold 0 the output correlation was -0.36 and the guard did nothing); the guard law over-corrected (input -0.2, threshold 0 gave +0.29); M/S Balance changed the level (-6 dB: +1.7 dB) and also the side below the Mono frequency; at neutral settings the crossovers still turned the phase (the waveform changed).

- **Stereo DSP** (`dsp/SatStereo`): mid and side through the same three-band Linkwitz-Riley split, one SIMD lane each. The low band (below the mono-maker frequency, 120 Hz when the mono maker is off) passes unchanged, also for the balance. The width scales the side of the mid and high bands; the mono sum stays the same at any width.
- **Guard**: per band the smoothed energies of mid, side and mid*side give the correlation the band will have at the output for any side scale (width and balance together). When that falls under the threshold, a bisection finds the largest side scale that keeps it at the threshold; the guard narrows the band to it (attack 20 ms, release 300 ms). Tests: 200 % with input +0.3 gives 0.00 at threshold 0; input -0.2 is narrowed to 0.00; threshold +0.5 gives +0.50; above the threshold nothing changes. Meters: `guardFactor(band)` and `bandCorrelation(band)` (output) for the new UI.
- **Balance**: tilts mid against side (+-3 dB each) in the mid and high bands, then scales both so the loudness of those bands stays (slow 2 s energies, limited to x0.5..x2). Test: +-6 dB keeps the level within 0.3 dB.
- **Idle modules**: `Module::idle()`; the chain passes the audio of an idle module on its bypass path (same latency, 20 ms fade), like the idle Limiter of D-056. Stereo is idle at 100 / 100 %, balance 0 and the guard off: switched on with its defaults it is bit-exact and costs nothing.
- **Real time**: `LinkwitzRiley::setup` allocated (temporary vectors) and ran on the audio thread while a split frequency moved (Stereo, Low-End, Multiband). It is allocation-free now (`butterworthInto`, fixed arrays); the coefficients are the same.
- **CPU, Multiband linear phase** (the default since D-055): the JUCE convolution (partition = the maximum block) was fed in 32-sample control blocks, so each piece did a full FFT and inverse FFT, 6 times. The FFT split now runs once per block. Multiband 31 % -> 2.5 % of one core at 512-sample blocks (73 % -> 2.9 % at 1024); the whole chain with typical settings 39 % -> 10 %. Golden outputs of all configurations within -116 dBFS (rounding only).
- **CPU, UI**: while the host is stopped no analysis arrives; the views now repaint only after a new snapshot, a parameter change or a mouse move, plus a 4 Hz keep-alive (before: every view at 30 Hz all the time). The footer CPU figure updates at 6 Hz. The UI harness has a paint benchmark (`MM_PAINT_BENCH=1` with `MM_GALLERY`).
- The knob ring of Guard thr shows the output correlation of the mid and high bands.

## D-060 Stereo editor (mockup v27), L/R balance and Side solo (2026-12-03)

Mockup v27 approved by the user with all items tagged NEW: `docs/mockups/m1-stereo-v27-2026-12-03/stereo.html`. Condition of the user: Solo Side must not change the tonal balance.

- **New parameters** (appended, the saved state stays compatible): `st_lr_balance` (-3..+3 dB, positive = right louder), `st_solo_mid`, `st_solo_high` (not automatable, like the other solo switches).
- **L/R balance**: gL = -x/2 dB on the left, gR = +x/2 dB on the right, applied in mid/side form to the mid and high bands only; the low band (below the Mono frequency) stays mono. Test: +3 dB gives -1.5 / +1.5 dB at 1 kHz and 0 dB at 40 Hz.
- **Side solo**: the side of the soloed bands after width, guard and balance goes to the D-050 solo tap (the same signal in both channels, like the Side listen mode). The module output stays the whole mix, so the analysis, the tonal balance and the meters never hear the solo. With neutral settings and a solo on, the module runs only for the tap and its output is the input bit for bit (like the idle bypass). Test: the chain output with and without solo is identical sample for sample at 100 % and 150 % width.
- **Editor** (`ui/ModuleEditors` `StGraph`, `StSide`, `StGuardPill`, `StereoEditor`): width graph with the locked low band, the guard action per band (orange hatching between the set and the kept width, "Guard -> n %"), the output correlation of each band under it with the threshold mark, Solo Side buttons (hidden in the compact window, as in the mockup); right column with the vectorscope, the correlation of the whole band with the guard threshold, and the measured L/R balance; knob groups Width, Balance and Guard with the guard status; the header pill "Guard - off / waiting / active" with its lamp, and "transparent" while the module is on and idle. Both balance knobs move in 0.1 dB steps. Russian texts in `ui/Locale`; new tips `st.lr`, `st.solo`, `st.corrband`, `st.lrmeter` in the mockup tables.
- The measured width and correlation of the Mid zone use the analysis bands 150-500 Hz and 0.5-4 kHz, the High zone the band above 4 kHz, whatever the Split.

## D-061 Full CPU pass: own FFT and convolution, SIMD, fewer repaints (2026-12-03)

The user asked for a full optimization of the plugin with the same sound and the same look. Every change below was checked with the golden outputs (all six configurations within -124 dBFS of the reference, rounding only), the binary null test, all unit tests and the UI harness (LAYOUT OK; 34 gallery shots identical pixel for pixel).

- **FastFFT** (`dsp/FastFFT`): juce::dsp::FFT without an external library runs its fallback engine (a recursive complex FFT behind a spin lock; a real transform of N points as a complex one of N points). FastFFT is an iterative radix-2 FFT on split real/imaginary arrays with SSE, and the real transforms go through a complex FFT of N/2 points. Same conventions as JUCE (inverse scaled by 1/N); about 8x faster (N = 512 .. 8192). Test: agrees with juce::dsp::FFT to float rounding for N = 4 .. 32768, complex and real, both directions. No third-party code.
- **Limiter spectral bank** (`dsp/SpectralBank`): FastFFT, partition spectra in split form with a SIMD complex multiply-add, the long analysis without a modulo per sample. Limiter 4.1 % -> 2.0 % of one core.
- **Multiband linear phase** (`dsp/Convolver`, `StereoConvolver`): the six juce::dsp::Convolution instances are replaced by one zero-latency uniformly partitioned convolver for both channels and the three crossover kernels; the kernels share one forward FFT per channel and partition. New kernels from the worker thread go through three slots and a lock-free hand-over; the audio thread crossfades from the old kernels over 50 ms (as JUCE did). Before kernels are built, the kernels are unit impulses. juce::dsp::Convolution started with an impulse of gain 0.767 (its default 44.1 kHz impulse resampled), which only the golden test ever heard (it never builds the kernels); the golden reference was rewritten after checking that, with the same 0.767 start, the new convolver matches the old golden within -116 dBFS. A kernel handed over before prepare() is refused (the worker tries again 50 ms later): the first version crashed in the harness here. Tests: equal to direct convolution at block sizes 1 .. 2048 and after a kernel change; Trim of the Air band acts as the crossover response predicts (within 0.0001 dB). Multiband 2.6 % -> 0.9 %.
- **Saturation**: Tube (tanh) and Diode (exp) shape both channels in one SSE2 instruction stream (Cephes exp, within 2e-16 of std::exp). Output differs by less than -316 dB per type. Saturation 1.9 % -> 1.6 %. Tape (atan) and Transformer are unchanged.
- **True-peak detector of the Limiter** (`dsp/TruePeak`): with AVX (checked at run time with cpuid and xgetbv; SSE otherwise) the eight phases are one register, with four partial sums. 0.62 % -> 0.25 % for two channels. The partial sums change the rounding (D-049 had the SSE path bit-exact with the scalar one); the AVX result agrees with the SSE path within 2e-6 and the golden outputs within -124 dBFS.
- **Analysis thread**: FastFFT in TapAnalyzer and TonalBands, no modulo per sample in the ring buffers. 1.43 % -> 0.81 % per tap (two taps).
- **UI**: a plain mouse move no longer counts as activity (hover effects repaint themselves; a drag still counts), so the views stay quiet while the mouse moves over the host. Module tiles, Multiband band columns (the GR row only) and the Saturation curves repaint only when what they show changes; the Saturation cards (static) are no longer repainted every frame. The spectrogram shifts its image by the new columns instead of rebuilding it, and writes pixels through BitmapData. The Low-End graph uses FastFFT and a cached window.
- Whole chain, typical settings, 48 kHz: 10.3 % -> 6.1 % of one core at 512-sample blocks, 11.8 % -> 6.9 % at 64, high quality 13.5 % -> 9.2 %.
- Not changed: the Pultec EQ (a WDF circuit model, about 1 %) and the Inflator (mostly its 4x oversampler, about 0.9 %); speeding them up would change the model or the sound.

## D-062 Album removed, Pre-Clean EQ replaces Input, new chain order (2026-12-04)

Requested by the user. Mockup v28 approved by the user, including the resonance marker and the Auto Trim design: `docs/mockups/m1-preclean-v28-2026-12-04/preclean.html`.

- **Album removed** (spec 7.5): the Album tab, `Source/album`, the passport code in the analysis engine, the album state and the offline `MasterMind Album Analyzer.exe` are deleted. The CI zip holds only `MasterMind.vst3` and `README_RU.md`. A saved "Album" tab opens Master.
- **New chain order**: Pre-Clean, Bus Comp, Pultec, Multiband, Saturation, Low-End, Stereo, Inflator, Limiter, Output (user's choice: Inflator between Stereo and Limiter). Old projects can sound slightly different because of the order.
- **Pre-Clean EQ** (`dsp/PreClean`) in the slot of Input, power switch `in_on`. Cuts only, zero latency, minimum phase (no pre-ringing):
  - Trim (`in_trim`, -24..+24 dB) and polarity L/R stay in the module header; new Auto mode `pc_trim_auto`.
  - Sub Clean: Butterworth high-pass, fixed 12 dB/oct, 18-35 Hz (`pc_sub_freq`, default 24). 18 Hz counts as off.
  - Mud Control: bell 130-450 Hz (`pc_mud_freq`), cut 0..-4.5 dB (`pc_mud_cut`, stored positive, shown negative), Q 1.2 -> 3.5 with the depth.
  - Fizz Tamer: bell 2.2-6.5 kHz (`pc_fizz_freq`), cut 0..-4 dB (`pc_fizz_cut`), Q 1.5 -> 4.0 with the depth.
  - Side Low-Cut (`pc_side_lc`): 12 dB/oct high-pass at 85 Hz on the side only, crossfaded over 20 ms.
  - Auto-Listen (`pc_listen`, not automatable): while a Freq knob or a graph handle is held, the solo tap (D-050) plays a band-pass (Q 3) of the band; the module output, the analysis and the meters hear the normal mix. 20 ms crossfade in and out.
  - All gains and frequencies ramp over about 20 ms; biquad coefficients are updated every 32 samples while ramping. Slot bypass keeps its 20 ms fade.
  - Neutral settings (Sub 18 Hz, cuts 0, Side off, Trim 0, no Auto, no polarity) make the module idle: the chain uses the bypass path and the output is bit-exact. An idle module starts with its slot off, so there is no fade at start.
- **Auto Trim**: K-weighted integrated loudness of the module input (400 ms blocks, 100 ms hops, absolute gate -70 LUFS, relative gate -10 LU) steers Trim to -16 LUFS. The gain waits for 1 s of gated audio, follows with a 0.3 s time constant during the first 3 s, then 8 s. It is not reset by Reset on play or the analysis Reset (deviation from what was first told to the user: a reset on every play would make the level jump at each start); switching Auto off and on measures again. The current auto gain is saved with the project (`pcAutoTrimDb`) and restored as settled. Switching Auto off copies the auto value to the Trim knob.
- **Removed behaviour of Input**: the selectable Subsonic slope (12/24/48) and the 5 Hz DC blocker; the Sub Clean high-pass removes DC. `hpf_on`, `hpf_freq`, `hpf_slope` stay registered (frozen IDs) with "(unused)" names.
- **Defaults and migration**: `in_on` now defaults to off, so a new instance stays bit-exact. State version 4: an older state keeps `in_on` as saved (old default on), gets `pc_sub_freq` = `hpf_freq` clamped to 18-35 Hz when `hpf_on` was on, else 18 Hz, cuts 0, Side off, Auto off.
- **Editor and spectrum** (mockup v28): cards Sub Clean, Mud Control, Fizz Tamer and Options with mini graphs, depth bars and the automatic Q; Trim dial, Auto pill and polarity buttons in the header; signal path strip. When the Pre-Clean is selected, the spectrum offers "Pre-Clean view" with the band zones, the module curve, draggable handles (double-click resets), the Side Low-Cut curve and the loudest resonance per zone (the spectrum peak above its own +-1/3 octave average, at least 1.5 dB; a click sets the band frequency). The "output" curve in this view is the input spectrum plus Trim and the module response (computed, not measured). Scales checked at 100, 125 and 150 % (the plugin's scale steps) and in the compact window (editor only).
- **Tooltips**: new ASD-STE100 texts in the v23 mockup tables (`pc.*` knobs and controls, `sp.pcview`, `sp.pcinout`, module text `in`); the `in.*` and Album entries are removed.
- Tests: `tests/PreCleanTests.cpp` (bit-exact at neutral, bell gains and Q, Sub and Side high-pass slopes, no pre-ringing, smooth knob moves, Auto-Listen only on the tap, Auto Trim to -16 LUFS +-0.3 and hold, migration).
- Crackle report after 0.7.38 (user, REAPER, "even with all modules off, gone with Bypass", suspects a low buffer): not reproduced. New checks: test "Pre-Clean: no crackle ... random host block sizes"; UI harness `MM_CRACKLE=1` (the real processor with its threads, 44.1/48/96 kHz, blocks 128-2048, fixed and random sizes, modules off and on: nothing above -124 dBFS over 6 kHz for a 60 + 250 Hz input) and `MM_RTBENCH=1` (time per host block: average 5-7 % of the block, worst 48 % at 32 samples, no block over its time at 32-512 samples on the user's PC). Advice to the user: buffer 256-512 samples on the master, the plugin has 104 ms latency anyway.

## D-063 Low buffer mode, manual Pre-Clean solo, one spectrum view with module overlays (2026-12-04)

Requested by the user after the crackle report (D-062 note): "a separate mode for a low buffer and a normal mode", "one spectrum view", "solo only by the Solo button", overlays for Multiband, Saturation and Low-End like the Pre-Clean. The user waived the mockup step for this change ("no mockup, code and git at once").

- **Processing mode** (new parameter `proc_mode`, choice Normal / Low buffer, default Normal, appended, not automatable because it changes the latency). Low buffer, real time only (`MasterChain::lowBufferMode()` is false when offline, so a render always uses Normal):
  - the Multiband uses minimum-phase crossovers (no linear-phase FIR), so its latency goes;
  - oversampling stays at 2x whatever the Quality (Pultec, Saturation, Inflator, Clip).
  The worker thread reports the new latency to the host (5001 samples Normal, 2953 Low buffer at 48 kHz). The rest of the latency is the limiter look-ahead, the spectral clipper and the oversamplers, which keep their maximum latency so that a Quality change does not change the latency. `MM_RTBENCH=all` (whole chain, all modules on, the user's PC): block 64, worst block 23.6 % Normal and 18.4 % Low buffer of the block time; block 32, about 41 % for both; no block over its time.
- **Manual solo** for the Pre-Clean: new parameters `pc_solo_mud` and `pc_solo_fizz` (appended, not automatable), the S buttons on the Mud and Fizz cards; one turns the other off. Holding a Freq knob or a graph handle no longer solos a band. `pc_listen` (Auto-Listen) stays registered as "(unused)" because IDs are frozen; it has no effect. The analysis still hears the whole mix.
- **One spectrum view**: the "Pre-Clean view" and In/Out switches are removed. The spectrum is redrawn (gradient fills for input and output, glow on the output, dotted peak hold, tonal stripes, band chips that light up on hover, a cursor readout with the band name). When the selected module is Pre-Clean, Multiband, Saturation or Low-End, its overlay is drawn on top of the normal spectrum, with its own left axis:
  - Pre-Clean (+3..-9 dB): band zones, curves, resonance markers, handles (as D-062);
  - Multiband (GR 0..-12 dB): band zones, gain reduction bars from the top, crossover lines (drag; each stays a factor 1.19 from its neighbours);
  - Saturation (drive 0..30 dB): a column per band, drag a dot to set the drive (0-24 dB);
  - Low-End (+9..-3 dB): mono zone, Bass Lift shelf curve and handle (frequency and gain), Mono, Phase and Sub lines.
  Double-click resets a handle to its default. The compact window shows no overlay.
- Tooltips: `pc.solomud`, `pc.solofizz`, `opt.mode` added; `pc.listen`, `sp.pcview`, `sp.pcinout` removed.
- Tests: Pre-Clean "band Solo" (manual solo only on the tap, `pc_listen` alone does nothing), crackle test with random host block sizes; harness gallery shots for each overlay.

## D-064 Colour-coded band buttons, icon pickers, Inflator faders, averaged reference X, tip language flags (2026-12-04)

Requested by the user as one list of 18 items. The user waived the mockup step ("no mockup, code and git at once").

- **Band buttons:** S (solo) is green, M (mute) is red, A (auto gain) is orange in Multiband, Saturation, Pre-Clean, Low-End and Stereo. The Multiband "B" (bypass) is renamed **M**; it keeps its meaning (no compression in the band, Trim stays), the same idea as the Saturation M, which keeps the band clean.
- **Multiband crossovers:** a double-click on a handle (in the editor bar and on the spectrum overlay) resets it to its default (120 Hz, 650 Hz, 5.5 kHz). Grey dashed lines show the default positions while you move them.
- **Pre-Clean:** the polarity buttons L and R are removed. `in_pol_l` and `in_pol_r` stay registered as "(unused)" (IDs are frozen) and the DSP ignores them, so an old project cannot keep an invisible inverted channel. Trim and Auto move into the Options card, above Side Low-Cut.
- **Saturation:** the band graph above the cards is removed (the spectrum overlay sets the drive). Each band card: the transfer curve beside a 2 x 2 knob block (Drive, Out / Asym, Mix), under them a picker with the four model icons (Tube, Tape, Transformer, Diode), no drop-down. The cards fill the editor height.
- **Low-End:** each section has a green solo S. New parameters, appended, not automatable: `lem_sub_solo`, `lem_lift_solo`, `lem_harm_solo`, `lem_tight_solo`, `lem_rot_solo` (the Mono solo is the existing `lem_mono_solo`). One section solo at a time: the editor keeps them exclusive, the DSP takes the first one. The solo tap is the signal of that section (1 the Sub sine, 2 what Lift adds, 3 the harmonics, 4 what Tighten removes, 5 the low band after the rotator); a section solo wins over the Mono solo and the delta. Harmonics character: an icon picker in the section header. Phase: the Auto button is an icon (a wand) in the knob row next to Rotate.
- **Inflator:** four vertical faders (Input with an input meter, Effect, Curve bipolar, Output with an output meter) in one panel with Clip 0 dB and Band split under them; the wave on the right, the curve and the harmonics under it. Shift drags finely, a double-click resets, the wheel steps.
- **Top bar:** the logo is larger. A button **X** after 1-6 selects the averaged reference (`ReferenceManager::setAverage`), a number leaves it. The Normal / Low buffer switch moves from the footer to the top bar, next to the reference buttons. Flags RU and US to the right of the scale switch. Save and Save As hide when the bar has no room (they stay in the preset menu).
- **Language (changes spec section 8):** the interface is English for both flags. The flags choose the language of the tips only: RU = Russian tips, US = English tips. The Russian interface table (`russianTable`) is removed; `tr()` returns English. The setting key is `tipLanguage`, default "ru", so an existing user keeps Russian tips. English texts live in `docs/tooltips_en.txt` (one line per table entry, the fields with Cyrillic letters only, plus INLINE lines for Russian literals in the code). `tools/gen_tooltips.py` writes a Russian-to-English table; `tips::u()` returns the English text with the US flag. The generator stops if a tip that the code uses has no English text. The Checks advice uses the same translator through `analysis::checkText()` (the analysis library does not link the UI).
- **Analysis reset:** the "Reset on play" switch is removed; the analysis always resets when the playback starts. Reset sits joined to the Integrated / 10 s switch of the Tonal balance panel (a `Segmented` action cell).
- **Spectrum height:** module editors are capped near 344 px (Low-End graph 88, Stereo top 196, Limiter graphs 88, Pultec 278), so the spectrum is about 254 px at 1280 x 800 (was about 207).
- **Tips (items 6 and 16):** no mention of 8- or 9-string guitars. Fixed facts: every solo (Multiband, Saturation, Stereo, Low-End sections) changes the plugin output and the render (the texts said "the render does not change"); Saturation M keeps the band clean (the text said "removes the band"); the Saturation mute advice table had wrong rows; the advice that pointed to Subsonic and the Dynamic EQ (removed modules) now points to Pre-Clean Sub Freq, Mud Control and Fizz Tamer. New tips: `ref.avg`, `lang.ru`, `lang.en`, `le.solosub`, `le.sololift`, `le.soloharm`, `le.solotight`, `le.solorot`. Removed: `pc.polL`, `pc.polR`, `pc.pol`, `sat.graph`, `an.rop`.
- Tests: the harness checks that each tip of a key list has English text with the US flag and Russian text with the RU flag, and dumps the tips in both languages (`MM_TIP_DUMP`).

## D-065 Refined classic look (mockup v36), window size memory check (2026-12-06)

The user asked for a mockup built from the asset sheets in `docs/UI ASSet/`. Seven skins were drawn and rejected: v29 (sheet colours only), v30 (cut bitmaps), v31 (glow), v32 (vintage hardware after a reference), v33 (machined knobs, wood and metal), v34 (rounded dark wood from the user's picture), v35 (skin switch Classic / Wood and glow colours gold, pink, purple, green). The user then decided that the classic look is neater and asked to refine it instead. **Mockup v36 (`docs/mockups/m1-classic-v36-2026-12-06/`) is approved.** The skin switch and the glow colours are dropped with the new skins.

- **Panels** (`drawPanel`, radius 10): a soft vertical gradient around the panel colour, border #252a33, a faint light on the top edge. The editor root paints a soft drop shadow under every panel that calls `markPanel`.
- **Cards** (`drawCard`): band cards and module tiles, radius 8, gradient #1c2028 to #181b22, border #2a2f39. **Screens** (`drawScreen`): spectrum, crossover bar, loudness and stat cells, the tonal sentence; #12151a to #0f1216, border #20252d, radius 8.
- **Buttons:** radius 6, gradient #20242c to #1b1f26, border #2c313b, grey text; on = gradient #31578a to #2b4a73, edge #3b6bab, white semibold text. Coloured S / M / A keep D-064. **Segmented:** a sunk tray (radius 8) with raised on-cells (radius 6). **Combo:** sunk, radius 6, a thin chevron. **LED:** a soft glow and a ring when on.
- **Knobs:** a thin track with round ends (#262b34), the value arc in the knob colour with round ends, a cap with a vertical gradient (#323844 to #1a1e25) and a faint ring, a white pointer with round ends.
- **Band colours** (`bandColour`): Sub #4ea1ff, Low-mid #3ccf91, High-mid #ff9f43, Air #b07cff, for the Multiband knob arcs, the card top line, the GR bar and value, the crossover bar dividers and chips, and the spectrum overlay (zones, dashed crossover lines, ring handles). A crossover takes the colour of the band above it. The yellow crossover handles are gone; the tips say "coloured handles" (`mb`, `mb.xo`), the subtitle says "drag a handle to move a crossover". A soloed band keeps the yellow frame.
- **Tiles:** the selected tile and the caret under it are blue (#3b6bab), not orange. The GR bar is 3 px.
- **Tonal balance:** the track has round ends; the corridor of the reference is a soft green zone (was blue), the centre line is #cfd4dc.
- **Header lines** under the panel titles fade out at both ends. The footer top line is #1d2128.
- Not changed: the traffic lights keep the shape plus colour of `drawLight` (circle, triangle, square) instead of the rounded squares in the mockup, because the shape is the colour-blind cue. Segoe UI figures are already tabular.
- **Window size:** the size is stored in `settings.json` (debounced on resize, and when the editor closes) and restored when it opens, limited to the work area of the primary screen. The UI harness now closes and opens the editor at three sizes and checks the size (`window size memory: ok`), and it puts back the stored size of the user when it ends, so a local test run does not change the user's window size.

## D-066 Rich look (mockup v38): accent cards, glowing bars, tick knobs, icons, Inflator capsule faders (2026-12-06)

The user approved the interactive mockup v38 (`docs/mockups/m1-interactive-v38-2026-12-06/`, shots in `shots/`) after three rounds: the Saturation model name moved above the picker, the S / M / A buttons are grey while off, and the Inflator was redrawn with new faders (variant B, "glow capsule", out of three). It builds on D-065.

- **Accent cards** (`drawAccentCard`): the card of D-065 faintly tinted by an accent colour at the top, with a short glowing bar along the top edge. Used for the Multiband band columns, the Saturation band cards, the Pre-Clean cards, the active Low-End sections, the Inflator fader card and the Stereo band cards.
- **Mini bars** (`drawMiniBar`, styles ok / blue / orange): a sunk track with a glowing gradient fill. In the top bar under M, TP and PLR, in the Master loudness cells, the tile GR bars, the Low-End stat cells and the Stereo band cards.
- **Knobs:** 11 scale ticks outside the arc (lit up to the value), a thicker track and a glowing value arc.
- **Traffic lights:** rounded-square badges with a glyph (tick, exclamation mark, cross); the glyph replaces the shape of D-065 as the colour-blind cue. Info stays a circle with "i".
- **Icons** (`drawIcon`) in the panel headers: spectrum, tonal, loudness, checks, low end, stereo, spectrogram, references, wave.
- **Eyes:** tonal rows with a green corridor, a glowing bar from the target and a round cap; check rows are tinted cards with a glowing left edge. **Master loudness:** a large Integrated value on a -24 to 0 ruler with the target mark, four small cells with bars.
- **Inflator:** a fader card with four capsule faders (value on top, dot scale, glowing fill, round handle, thin meters next to Input and Output) and the switches Clip 0 dB and Band split; to the right the wave of the last 4 s (before and after), the curve, the result against bypass (Inflate, quiet parts, peaks, clipped %) and the harmonics. Parameter IDs are unchanged.
- **Tabs:** Low-End crest per band as coloured glowing bars (the difference to the reference stays as a small number), stat cells with bars, a glowing curve; Stereo band table with larger numbers (the row lines no longer cross the vectorscope, a bug fix); Spectrogram Dynamics per band as coloured gradient bars, the reference as a white mark, rounded glowing GR histogram bars, the Harshness line coloured by its state.
- Six tonal colours (`tonalColour`): Sub #4ea1ff, Bass #3fd0e0, Low-mid #3ccf91, Mid #ff9f43, Presence #e35bd8, Air #b07cff.
- Knob value steps were not changed; the user will set them later.
