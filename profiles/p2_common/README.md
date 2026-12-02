# Persona 2 Duology Shared Profile Layer (`p2_common`)

Shared infrastructure for both untouched PSP Persona 2 static-recompilation profiles:
- `p2is` — *Persona 2: Innocent Sin* (`ULUS-10584`, USA)
- `p2ep` — *Persona 2: Eternal Punishment* (`NPJH-50581` / `ULJM-06081` + `sayucchin/P2-EP-PSP` English patch)

## Shared Responsibilities
- `tools/prepare_p2_iso.py`: Reuses `profiles/mhp3rd/tools/extract_iso.py` to inspect `PARAM.SFO`, extract `SYSDIR/EBOOT.BIN` & `.prx` modules, skip UMD `Install Data` payloads, invoke external `pspdecrypt.exe`, and populate `profiles/<id>/game/`.
- `host/p2_bootstrap.{hpp,cpp}`: Shared `Elf32Image` loader, `64 MiB` `psprecomp::Runtime` setup, `ms0:/PSP/SAVEDATA/` path wiring (supporting `ULUS10584` -> `NPJH50581` save import), and `30 Hz` simulation-lock configuration stub.

## Import PSP saves

With the game closed, select its profile in the v1.1 launcher and click **Import PSP Saves**. Select a slot folder, the PSP memory stick, or a backup of its `PSP/SAVEDATA` directory. If you prefer PowerShell, run the matching script from the repository root:

```powershell
.\profiles\p2is\scripts\prepare_game.ps1 -PspSaves "E:\PSP\SAVEDATA"
.\profiles\p2ep\scripts\prepare_game.ps1 -PspSaves "E:\PSP\SAVEDATA"
```

You can also pass a single slot folder or the memory stick root. Keep the original folder name and `PARAM.SFO`. The importer copies matching folders into the game's local `ms0/PSP/SAVEDATA` and skips any occupied slot. Launch the matching build and select **Load Game**. The port reads the PSP metadata and decrypts protected data with the key supplied by the game. Existing plaintext PC saves still load.

## Innocent Sin undub

Use AlternativeZero's [Undub Addendum release](https://gbatemp.net/threads/release-persona-2-innocent-sin-undub-addendum.472919/) and a clean USA `ULUS-10584` ISO. Extract `P2IS_UNDUB_v1.0.xdelta` from the archive and use [xdelta3](https://github.com/jmacd/xdelta/releases) to prepare the game:

```powershell
.\profiles\p2is\scripts\prepare_game.ps1 -IsoPath "D:\IS.iso" -UndubPatch "D:\P2IS_UNDUB_v1.0.xdelta" -Xdelta3Path "D:\Tools\xdelta3.exe"
.\profiles\p2is\scripts\generate.ps1 -BuildDir "out\p2is-win"
cmake --build out\p2is-win --target Yakumo -j 2
```

You can omit `-Xdelta3Path` when `xdelta3` is on PATH. The patch is applied to a temporary ISO before setup reads it. The original dump and the local save directory are preserved. Regenerate and rebuild after switching between the clean and undub versions so the compiled code matches the prepared executable. For Eternal Punishment, use the existing [PSP English translation](https://github.com/sayucchin/P2-EP-PSP) workflow with the Japanese release.

## Display checks

The F1 video menu offers Direct3D 12 on builds that find `glslangValidator`, `spirv-cross`, and Microsoft's `dxc`. Add the tools to PATH or configure CMake with `-DP2_DXC=<path-to-dxc.exe>` and `-DP2_SPIRV_CROSS=<path-to-spirv-cross.exe>`. The build embeds DXIL, so the shader tools are build-time dependencies. SDL selects its native Direct3D 12 driver. Direct3D 12 and Vulkan use the same scene, post-processing, and motion interpolation code.

The host latches guest frames and presents them on a separate 30, 60 or 120 Hz schedule while normal-speed pacing is active. Late display slots are dropped. Frame generation uses adjacent guest frames when available. Unlocked modes present each guest frame as it arrives.

`p2_display_schedule_tests` exercises the scheduler with a synthetic clock. For a local smoke test on either title, `P2_AUTO_INPUT` accepts one-shot host actions `f1`, `settings-up`, `settings-down`, `settings-left`, `settings-right`, `settings-tab`, and `settings-close` alongside PSP button ranges. `P2_SCRIPT_ONLY_INPUT=1` keeps the test from accepting physical input. `P2_LOG_DISPLAY=1` logs the active renderer, guest frame count, attempted and successful presents, and sample duration. Use `P2_MAX_FRAMES` to bound the run, `P2_NO_CONFIG_SAVE=1` to suppress settings writes, and `P2_DUMP_FRAME_AT` with `P2_DUMP_FRAME` to capture a single frame outside the timed interval.

On an incremental MinGW build with the runtime DLLs already staged, `-DP2_COPY_WINDOWS_RUNTIME_DEPS=OFF` skips the transitive DLL rescan. The default still stages dependencies for a fresh build.
