# Stereo Upmixer (VST3) - for Equalizer APO XT and any VST3 host

The same upmixer as the foobar2000 component, as a VST3 plug-in: **stereo in -> 5.1 or 7.1 out** (2.1 mode too),
with a Linkwitz-Riley low-passed LFE for a subwoofer / bass shaker. Built for system-wide use through
[EqualizerAPO-XT](https://github.com/115dkk/EqualizerAPO-XT), which hosts VST3 plug-ins and supports
`Input Stereo Output 7.1` bus layouts. The original Equalizer APO only loads VST2 plug-ins, so it cannot use this.

## What it does
* **LFE**: (L+R)/2 -> 4th-order Linkwitz-Riley low-pass (40-200 Hz). Taken from the untouched input, time-aligned to the other channels.
* **Direct sound** (correlated between L and R) stays in front; **centred** direct sound moves to the center;
  **ambience** (uncorrelated) goes to the surrounds, within a frequency window.
* **7.1**: ambience is shared between sides and rears, and *Separation* makes the two pairs genuinely different
  (diffuse and high-frequency content to the rears, cross-fed so they are decorrelated from the sides).
* **5.1**: all surround ambience goes to the back pair.  **2.1**: no processing delay; L/R pass through, LFE added.
* Latency: 2048 samples (about 43 ms at 48 kHz) in 5.1/7.1, 0 in 2.1.

Channel order is the VST3/Windows one: L R C LFE Ls Rs (Sl Sr).

## Build and install (Windows, 64-bit)
You need Visual Studio (Desktop development with C++) and Git for Windows. That's all.

1. Double-click **`setup.bat`** once. It downloads the Steinberg VST3 SDK (MIT-licensed) into a `vst3sdk` folder next to the project.
2. Open **`StereoUpmixer.sln`** in Visual Studio, choose **Release / x64**, and press **Ctrl+Shift+B**.
3. A Release build copies the plug-in to EqualizerAPO-XT's plug-in folder by itself:

       %LOCALAPPDATA%\EqualizerAPO-XT\config\VSTPlugins\StereoUpmixer.vst3   (a single file)

   The Output window says `[InstallToXT] Installed ...`. The build renames the previous file to `StereoUpmixer.vst3.<time>.old` first (Windows allows renaming a plug-in that is in use), so the copy normally succeeds even while Windows Audio has it loaded;
   restart the *Windows Audio* service to start using the new build. If it still says the copy FAILED, close the XT Editor, stop the *Windows Audio* service (services.msc) and build again. To skip the automatic copy, build with `/p:InstallToXT=false`.

The audio service cannot read plug-ins from arbitrary user folders (Desktop, Downloads), which is why the plug-in goes into XT's own folder.

## Use it in Equalizer APO XT
1. Windows Sound settings: set the playback device to **7.1** (or 5.1) speakers.
2. Install EqualizerAPO-XT for that device (Device Selector).
3. Add the lines from `EqualizerAPO_XT_config_example.txt` to your config (use the full path, not `%LOCALAPPDATA%`: the audio service runs as another user),
   or use the XT Editor to add a VST plug-in card, pick *StereoUpmixer*, Input *Stereo*, Output *7.1*.
   The plug-in has its own settings panel (sliders for every parameter, a Mode drop-down, a Highpass check box and *Reset to defaults*):
   open it with *Open panel* on the plug-in's card. If your host does not show it, you can still append `Name value` pairs to the `VSTPlugin:` line (see Parameters below).
4. If it does not load, XT writes errors to `C:\Windows\ServiceProfiles\LocalService\AppData\Local\Temp\EqualizerAPO.log`
   (the file only exists after an error; set the registry value `EnableTrace` = `true` under `HKLM\SOFTWARE\EqualizerAPO` for more detail).

## Parameters
The settings panel covers all of these. Without it (or in hosts that only show generic parameter sheets), append them to the `VSTPlugin:` line,
e.g. `VSTPlugin: Library C:\...\StereoUpmixer.vst3 Input Stereo Output 7.1 Rear 0.642857 Separation 0.7`.
XT takes **normalized 0-1 values**: `(value - min) / (max - min)` (e.g. Rear -3 dB on a -30..+12 range = 27/42 = 0.642857; 0 dB = 0.714286; percentages are just value/100).

Mode (Auto = follows the output bus: 7.1 bus -> 7.1, 5.1 bus -> 5.1; or force 2.1 / 5.1 / 7.1), Front, Center, Side, Rear, LFE (levels, -30..+12 dB),
Crossover (40-200 Hz), Focus, Amount, CenterFocus, LowCut, HighCut, RearShare, RearDelay (0-30 ms), Separation, Highpass (L/R high-pass at the crossover).
See the foobar2000 component's README for what each one does; they are the same.

## Notes
* A stream that is already 5.1/7.1 should not be upmixed. Use `Input 7.1 Output 7.1` (see the example config): the plug-in then passes real surround content through untouched and upmixes only while the surround channels are silent (switching back after 1 s). With `Input Stereo` it always upmixes.
* Checked with Steinberg's VST3 validator (47/47 checks) and a separate host test of the 5.1/7.1 buses, Mode, automation, 32/64-bit audio, block sizes and
  state save/load, run on a build of these same sources. The Windows build itself was done with Visual Studio 2026 on Windows 11.
