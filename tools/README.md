# Tools

Python 3.12; checkbin.py also needs numpy. Run with `python -I` and pass paths as arguments. None of these tools runs any game or installer code.

| Tool | What it does |
|---|---|
| `disc_toc.py D:` | Shows a CD's track list (data or audio) and session count |
| `dumpiso.py D: out.iso` | Dumps a data CD's whole track to an ISO, retrying bad sectors; prints MD5/SHA-1 |
| `checkbin.py image.zip\|image.bin [--iso out.iso]` | Checks a MODE1/2352 BIN (also inside a zip): sync, header, mode, reserved bytes, EDC. Hashes the 2048-byte data, which equals the hash of the matching ISO |
| `verify_tree.py files.sha1 folder` | Compares a folder with a sha1sum listing |
| `is3x.py data.z --list` / `is3x.py data.z outdir [names]` | Lists or extracts the 1997 InstallShield 3 `data.z` (original CD). 7-Zip and unshield can't open it |
| `blast.py` | PKWARE DCL "implode" decoder used by is3x (port of zlib's blast.c) |
| `is5x.py data1.cab outdir [--list]` | Extracts a single-volume 1997–98 InstallShield 5 cab (Duels of the Planeswalkers). unshield 1.6.2 garbles this one by misreading a flag bit |
| `compare_routes.py --a LAYERS --b LAYERS [--tsv out]` | Builds two simulated installs from layered folders (later layers overwrite) and compares them file by file |

Other tools:
- **unshield** (installed with scoop): use it for the ManaLink module and the ManaLink 1.3 cabs. These 1997–98 cabs need `unshield -O`; the module spans data1–data6.cab.
- **7-Zip:** opens the 1.1/1.25/SotA patch EXEs (WinZip self-extractors), the ManaLink 1.3 EXE (a Microsoft cab) and the ISOs.

Verified results (2026-12-06):
- is3x extracts all 969 files from the original CD at their recorded sizes.
- is5x extracts all 1,240 DotP files; its output matches unshield's on the ManaLink 1.3 cab.
- checkbin found every sector valid on all three archive.org BIN dumps.
