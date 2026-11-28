# REAPER checklist: the Soul rename

**Passed by the user, 28 November 2026**, with the plugins of run 46040002787 (commit `4f29002`).

About 20 minutes. What you see changes from Fancy to Soul; nothing a saved project or preset depends on may change.

## Before installing

1. Open one or two projects saved with v1.7.2 that use several of the plugins, ideally all sixteen between them. Render a short stretch of each to WAV: these are the "before" files.
2. Note one or two of your own saved presets by name (for example a Comp preset made with **+ New**).

## Install

3. Run `.\scripts\get-latest.ps1`, then move the bundles into the default VST3 folder over the old ones. Their file names are unchanged (`Fancy Comp.vst3` …), so they replace the old files rather than sitting beside them.
4. In REAPER: Options > Preferences > Plug-ins > VST > **Clear cache and re-scan** (a plain re-scan may keep the cached old names).

## Names

5. The FX browser lists **Soul Comp**, **Soul EQ** and so on, by **Soul Plugs**, with no Fancy duplicates beside them.
6. Open each plugin once: the title strip reads **SOUL** and the plugin's name. A Listen switch still shows the **LISTENING** tag.

## Old projects

7. Re-open the projects from step 1. Every plugin loads with no "plugin not found", and every setting and automation lane is as it was. The FX chain may still show "Fancy …" for existing instances, because REAPER stores the name with the project; that's harmless.
8. Render the same stretch again and put it against its "before" file with one polarity flipped: the result is silence (bit-identical output).
9. Optional: an FX chain or track template saved with Fancy plugins loads too.

## Presets

10. Open a plugin's preset browser: your presets from step 2 and the factory presets are there.
11. `%APPDATA%\Soul Plugs\Soul <name>\Presets` exists, and `%APPDATA%\Fancy Plugs` is still there, untouched. The copy happens the first time each plugin opens, and only if the Soul folder doesn't exist yet.
12. **+ New** saves a preset into the Soul folder, and it shows in the browser.
13. DS-Mini's EDIT drawer, **Save as DS preset…**: the preset appears in Soul DS under **From DS-Mini**.
