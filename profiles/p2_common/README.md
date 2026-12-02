# Persona 2 Duology Shared Profile Layer (`p2_common`)

Shared infrastructure for both untouched PSP Persona 2 static-recompilation profiles:
- `p2is` — *Persona 2: Innocent Sin* (`ULUS-10584`, USA)
- `p2ep` — *Persona 2: Eternal Punishment* (`NPJH-50581` / `ULJM-06081` + `sayucchin/P2-EP-PSP` English patch)

## Shared Responsibilities
- `tools/prepare_p2_iso.py`: Reuses `profiles/mhp3rd/tools/extract_iso.py` to inspect `PARAM.SFO`, extract `SYSDIR/EBOOT.BIN` & `.prx` modules, skip UMD `Install Data` payloads, invoke external `pspdecrypt.exe`, and populate `profiles/<id>/game/`.
- `host/p2_bootstrap.{hpp,cpp}`: Shared `Elf32Image` loader, `64 MiB` `psprecomp::Runtime` setup, `ms0:/PSP/SAVEDATA/` path wiring (supporting `ULUS10584` -> `NPJH50581` save import), and `30 Hz` simulation-lock configuration stub.
