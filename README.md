# Persona 2 PSP Recompilation for Windows

<p align="center">
  <img src="docs/images/p2is_cover.jpg" alt="Persona 2: Innocent Sin cover" width="230" />
  <img src="docs/images/p2ep_cover.jpg" alt="Persona 2: Eternal Punishment cover" width="230" />
</p>

Build native Windows versions of **Persona 2: Innocent Sin** and **Persona 2: Eternal Punishment** from your own PSP disc dumps. The launcher detects the disc edition, downloads the build tools, and applies the patches you select.

**[Download the v1.2 Windows prerelease](https://github.com/Saumayd/Persona2-PSP-Recomp/releases/tag/v1.2)** · [Setup guide](profiles/p2_common/WINDOWS_SETUP.md) · [Upgrade the first Innocent Sin ZIP](profiles/p2_common/UPGRADE_FIRST_WINDOWS_BUILD.md)

## Build and play

1. On 64-bit Windows 10 or 11, extract the entire **Persona2-PSP-Recompiler-v1.2-win64.zip** and open **Persona2Recompiler.exe**.
2. Choose your PSP ISO. Optionally choose a PSP save slot, a `SAVEDATA` folder, or a memory-stick backup. The launcher shows compatible patches for the detected disc.
3. Select your patches and click **Build game**. The first build needs internet access and downloads about 300 MB of compiler packages before optional add-ons.
4. Select **Play last build**. Use **Open build folder** to find the executable, its settings, and local saves.

The build cache is under `%LOCALAPPDATA%\Persona2Recompiler`. Building the same disc with the same patches reuses the existing game folder and preserves occupied save slots. Setup logs are in `Setup.log` in that directory.

## Supported discs and optional add-ons

| Game | Disc IDs recognized by the launcher | Optional add-ons |
| --- | --- | --- |
| **Innocent Sin** | `ULUS-10584`, `ULES-01557`, `NPJH-50329`, `ULJM-05759` | Japanese voices (undub), HD interface, portraits, and Xbox prompts for `ULUS-10584`. Climax Theatre for `ULUS-10584` and `ULES-01557`. |
| **Eternal Punishment** | `NPJH-50581`, `ULJM-06081` | English translation for `NPJH-50581`, plus PPSSPP HD textures, Xbox prompts, and the HD opening. You can also build from an already translated ISO. |

For **all eight Imported Films**, select Climax Theatre and supply your original memory-stick copy with `PSP/GAME/NPJH50329`. The launcher can also find that quest folder beside the ISO. It must contain `PARAM.PBP` and `quest01.EDAT` through `quest08.EDAT`. [Mod sources, credits, and manual setup](profiles/p2_common/README.md#optional-mods-on-windows)

## Graphics and controls

Press **F1** to switch between Software, Direct3D 11, Vulkan, and Direct3D 12. The menu also controls frame generation, HD textures, resolution, upscaling, VSync, and the display frame rate. Use the 30 Hz simulation lock to keep normal game speed while changing the display rate. Settings are stored in `p2_config.ini` beside the game executable.

Keyboard and SDL3-compatible controllers are supported. Use a hardware renderer with **HD Textures** enabled for the visual packs. Select **PSP Original** for Prompt Style to let an installed prompt pack supply its own artwork.

## Saves and upgrades

The launcher imports matching PSP saves and saves from the original Windows build. To upgrade that first Innocent Sin ZIP, extract it and select its `game/disc.iso` and `game/ms0` in the launcher. [File-by-file upgrade guide](profiles/p2_common/UPGRADE_FIRST_WINDOWS_BUILD.md)

## Verification and development

Both games were rebuilt and startup-tested on Windows for v1.2. Live switching through all four renderers was verified in bounded runs. The six disc IDs were checked with recognition fixtures. Eternal Punishment testing used an already translated disc, so applying the translation to a clean Japanese dump still needs verification. [Full release notes](https://github.com/Saumayd/Persona2-PSP-Recomp/releases/tag/v1.2)

For manual builds, see the [source setup guide](PERSONA2_SETUP.md). The title profiles are in [profiles/p2is](profiles/p2is) and [profiles/p2ep](profiles/p2ep), with shared PSP runtime and rendering code in [profiles/p2_common](profiles/p2_common).

The project builds on the [Yakumo PSP recompilation framework](https://github.com/TeamGDB/Yakumo). Repository code is available under the [MIT license](LICENSE). Bring your own PSP disc dumps and saves. Persona 2 belongs to ATLUS/SEGA.
