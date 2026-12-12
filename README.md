<p align="center"><img src="docs/logo1.png" alt="Stereo Upmixer VST3" width="288"></p>

# Stereo Upmixer (VST3) - for Equalizer APO XT and any VST3 host

The same upmixer as the [foobar2000 component](https://github.com/SanguShellz/StereoUpmixerDSP), as a VST3 plug-in: **stereo in -> 5.1 or 7.1 out** (2.1 mode too),
with a Linkwitz-Riley low-passed LFE for a subwoofer / bass shaker. Built for system-wide use through
[EqualizerAPO-XT](https://github.com/115dkk/EqualizerAPO-XT), which hosts VST3 plug-ins and supports
`Input Stereo Output 7.1` bus layouts. The original Equalizer APO only loads VST2 plug-ins, so it cannot use this.

## What it does
* **LFE**: (L+R)/2 -> 4th-order Linkwitz-Riley low-pass (40-300 Hz), then a soft limiter (so LFE gains up to +30 dB do not hard-clip). Taken from the untouched input, time-aligned to the other channels.
* **BassFeed** (0-100 %, default 0 = off): also mixes the low-passed, limited LFE signal into the center channel. For a bass shaker on a centre/sub jack (C on one wire, LFE on the other) both wires then carry bass, which is what HeSuVi does with its centre/sub outputs. The other channels are not touched. Needs the center channel to exist: 5.1/7.1, or 2.1 with the 5.1 layout. Not applied while real 5.1/7.1 content is passed through.
* **Direct sound** (correlated between L and R) stays in front; **centred** direct sound moves to the center;
  **ambience** (uncorrelated) goes to the surrounds, within a frequency window.
* **7.1**: ambience is shared between sides and rears, and *Separation* makes the two pairs genuinely different
  (diffuse and high-frequency content to the rears, cross-fed so they are decorrelated from the sides).
* **5.1**: all surround ambience goes to the back pair.  **2.1**: no processing delay; L/R pass through, LFE added.
* Latency: 2048 samples (about 43 ms at 48 kHz) in 5.1/7.1, 0 in 2.1.

Channel order is the VST3/Windows one: L R C LFE Ls Rs (Sl Sr).

## Install from the release (no Visual Studio needed)
Download `StereoUpmixer-VST3-v1.2.5-win64.zip` from the Releases page, unzip it, and copy **`StereoUpmixer.vst3`** and the **`StereoUpmixer_presets`** folder into

    %LOCALAPPDATA%\EqualizerAPO-XT\config\VSTPlugins\

then restart the *Windows Audio* service. If the copy fails because the plug-in is in use, rename the old `StereoUpmixer.vst3` first (Windows allows renaming a plug-in that is loaded), then copy. When upgrading, do not overwrite your own `.preset` files or `active_preset.txt`.
The release is Windows x64, built with a static runtime (no VC++ redistributable needed). `PresetSwitcher.exe` is unsigned, so SmartScreen may warn.

**Upgrading from v1.0.0:** the LFE and Crossover ranges changed (see Parameters), so their *normalized* 0-1 values mean something different now. If your `VSTPlugin:` line sets `LFE` or `Crossover` as numbers, recalculate them. `.preset` files use plain units and are not affected; saved state from older builds still loads (BassFeed starts at 0).

## Build and install from source (Windows, 64-bit)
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

## Presets
The settings panel has a **Preset** row: pick a preset from the drop-down, or set the sliders, type a name and press **Save as**. *Delete* removes the selected one. Touching any control by hand releases the preset again (the drop-down shows *(manual)*).

Presets are plain text files in `StereoUpmixer_presets` next to `StereoUpmixer.vst3`, one `Parameter=value` per line in normal units (the `.preset` files are easy to edit by hand):

    Mode=7.1
    Rear=-3
    Separation=70
    Highpass=off
    BassFeed=100

Parameters a preset does not list are left alone. The release ships three 7.1 presets, `Music`, `Movies` and `Games`; each sets `BassFeed=100` (delete that line or set it to 0 if you do not use a centre/sub jack for a shaker). The file `StereoUpmixer_presets\active_preset.txt` holds the name of the preset in force (`none` = no preset). The plug-in watches it from a background thread inside the audio service, so **writing a name into it switches presets instantly while audio plays**, with no restart and no config change. While a preset is in force its values take precedence over the same parameters on the `VSTPlugin:` line.

To switch from outside (a desktop shortcut, a script, a hotkey tool, a Stream Deck), write the preset name into that file. A shortcut with the target `cmd /c echo Movie> "C:\...\StereoUpmixer_presets\active_preset.txt"` is enough (use `none` to release the preset). The panel and the Preset Manager follow the change.

### Panel size
The settings panel follows the Windows display scaling. To make it bigger or smaller, put a number between 0.5 and 3.0 (1.0 = normal) in `StereoUpmixer_presets\panel_scale.txt` and reopen the panel; no rebuild is needed.

### Preset Manager (optional GUI)
`tools\PresetSwitcher` builds `PresetSwitcher.exe` (built automatically whenever the plug-in is built; Release builds copy it into `StereoUpmixer_presets`). It lists the presets, puts one in force with a click, and has the same 17 controls as the settings panel: while a preset is selected, moving a control rewrites its `.preset` file and the plug-in follows live. With *None* selected the controls edit a draft; type a name and press **Save as** to keep it. A control marked `*` is not stored in that preset (it is left to the host). Run it from the presets folder, or pass the folder as an argument. For shortcuts and hotkeys it also has a no-window mode: `PresetSwitcher.exe /set Movie` puts that preset in force and exits (`/set none` releases it), so a plain `.lnk` with that target and arguments switches presets.

## Parameters
The settings panel covers all of these. Without it (or in hosts that only show generic parameter sheets), append them to the `VSTPlugin:` line,
e.g. `VSTPlugin: Library C:\...\StereoUpmixer.vst3 Input Stereo Output 7.1 Rear 0.642857 Separation 0.7`.
XT takes **normalized 0-1 values**: `(value - min) / (max - min)` (e.g. Rear -3 dB on a -30..+12 range = 27/42 = 0.642857; 0 dB = 0.714286; LFE uses -30..+30, so 0 dB = 0.5; percentages are just value/100).

Mode (Auto = follows the output bus: 7.1 bus -> 7.1, 5.1 bus -> 5.1; or force 2.1 / 5.1 / 7.1), Front, Center, Side, Rear, LFE (Front..Rear -30..+12 dB; LFE -30..+30 dB),
Crossover (40-300 Hz), Focus, Amount, CenterFocus, LowCut, HighCut, RearShare, RearDelay (0-30 ms), Separation, Highpass (L/R high-pass at the crossover), BassFeed (0-100 %).
See the [foobar2000 component's README](https://github.com/SanguShellz/StereoUpmixerDSP) for what each one does; they are the same.

## Notes
* A stream that is already 5.1/7.1 should not be upmixed. Use `Input 7.1 Output 7.1` (see the example config): the plug-in then passes real surround content through untouched and upmixes only while the surround channels are silent (switching back after 1 s). With `Input Stereo` it always upmixes.
* Checked with Steinberg's VST3 validator (47/47 checks) and a separate host test of the 5.1/7.1 buses, Mode, automation, 32/64-bit audio, block sizes and
  state save/load, run on a build of these same sources. The Windows build itself was done with Visual Studio 2026 on Windows 11.

## AI Disclosure

This project was created with the assistance of AI.

## License
Released under the GNU General Public License v3.0 (see `LICENSE.txt`). The Steinberg VST3 SDK, downloaded separately by `setup.bat`, is MIT-licensed.

VST is a trademark of Steinberg Media Technologies GmbH. This project is not affiliated with or endorsed by Steinberg.
