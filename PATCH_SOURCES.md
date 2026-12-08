# MicroProse Magic: The Gathering: official media and patches

Collected 2026-12-06. Nothing in these folders has been run. Where two copies of a file existed, the copy in MicroProse's original distribution form was kept, and the other was deleted only after its contents were confirmed byte-identical.

## Version chain

| Version | Date | What it is | Folder |
|---|---|---|---|
| 1.0 | built 1997-02-22 | Original CD, "MTG v1.0". Our own dump; the archive.org Redump-style "(USA)" dump has identical data | `Magic The Gathering (Original v1.0)\` (ISO and checksums, plus `disc_contents\`) |
| 1.1 | 1997-04-15 | Base game patch, 2 parts (A: program files, B: Duel.exe and coin-toss video) | `1.1_PATCH\` |
| 1.25 | 1997-07-03 | Base game patch, 3 parts; makes older saves unloadable | `1.25_PATCH\` |
| 2.0 | ISO mastered 1997-09-08 | Spells of the Ancients CD, label "MTG v2 0". Data identical to the archive.org Redump-style "(Europe)" dump | `Spells of the Ancients\` |
| 2.1 | 1997-10-22 | SotA patch: shandalar.exe, magic.exe, deckdll.dll, cards.dat | `SotA_2.1_PATCH\` |
| 2.15 | 1997-11-19 (readme) | SotA patch: same files as 2.1, with a newer shandalar.exe | `SotA_2.15_PATCH\` |
| ManaLink module (SotA owners) | 1998-01-15 | InstallShield 5 setup, tagged engine "3.0" | `ManaLink_UPGRADE\for_Spells_of_the_Ancients\` |
| ManaLink module (original-game owners) | 1998-02-05 | InstallShield 5 setup in 6 parts (mlus1_11 to mlus6_11), tagged engine "3.0"; contains Magic.exe and Manalink.exe | `ManaLink_UPGRADE\for_original_game\` |
| Duels of the Planeswalkers | 1998-01-14 | Standalone re-release, engine "3.0", label "MTG v3 0" | `Duels of the Planeswalkers\` (Redump-style BIN/CUE, `disc_contents\`, manual PDF) |
| ManaLink 1.3 | 1998-05-01 | Final official update. Works on DotP, or on any install that has the ManaLink module | `ManaLink\` |

No base-game 1.2 or ManaLink 1.2 turned up anywhere. Unofficial fan updates exist (ManaLink 1.3.2, "Manalink 2.0/2.01", Shandalar 2010/2012/2015) and are not collected here.

`Duels of the Planeswalkers\Magic-The-Gathering---Duels-of-the-Planeswalkers_Manual_Win_EN.pdf` is a 22-page manual from myabandonware. SHA-1 de4103a59208e7bb2bcae1109fb8d665f1486226.

Disc images checked 2026-12-06. The three archive.org Redump-style "(USA)"/"(Europe)" BIN/CUE dumps from item `20240816_20240816_0053` ("MicroProse Software PC CD Image Collection") were each verified sector by sector: sync, header, mode and EDC all valid in every sector.
- `Magic - The Gathering (USA)`: user data byte-identical to our own 1.0 dump (SHA-1 b1377cb3…). Not kept, as a duplicate.
- `Magic - The Gathering - Spells of the Ancients (Europe)`: user data byte-identical to `Spells of the Ancients\MTGv2_00.iso` (SHA-1 1257ccb2…). Not kept, as a duplicate.
- `Magic - The Gathering - Duels of the Planeswalkers (USA)`: kept, 308,984 sectors. User-data SHA-1 3f8ca7c1a4ec8c3f74c3652057cb85ce5adeeac7, MD5 2bc4907eac02a3b201c1a387f94ed071. Its zip was MD5 65746fddd006992b5d1e9554b8b21972 on archive.org.
- A French Duels release also exists: archive.org item `magic-lassemblee-duels-des-arpenteurs-de-spheres-pc-france`, labelled "MTG v3  2".

Duels of the Planeswalkers installer: `Setup\data1.cab` is InstallShield 5. unshield 1.6.2 misreads flag bit 2 as "obfuscated" on this cabinet and garbles every file. Decoding the data directly (raw-deflate chunks ending 00 00 FF FF) extracts all 1,240 files at their recorded sizes. Its DECK.EXE matches the 1.3 reference MD5. The Tutorial, Movie and Sound groups are copied from the CD's own folders, not from the cabinet.

Route comparison (2026-12-06): Route A is 1.0 → 1.1 → 1.25 → ManaLink module → 1.3; Route B is Duels install → 1.3. Of about 1,230 game files, 1,205 are byte-identical. Differences:
- DECK.EXE: the same program; Duels' copy has 45 extra encoded bytes appended.
- Duel.hlp/Duel.cnt: Duels' help file is newer and larger.
- COINTOSS_Heads/Tails.avi and LIFE_REDpict.pic: Route A has the 1.1/1.25 versions; Duels ships the original 1.0 versions.
- msvcrtd.dll: Route A has 1.1's 99-byte stub; Duels has the full debug runtime.
- Exp1Art\Roguesogue66.pic: 11 bytes differ.
- facedata.txt: Duels' copy names the faces.
- readme.txt.
- Only in Duels: 17 extra preset decks in `playdeck\`, DuelSounds\deep.wav, and the electronic-registration files.
- Only in Route A: Duel.exe, newdata.csv, lairs.txt, FaceMaker fonts and ManaLink\Sounds\taunt.wav, plus readmes.
- The original-game ManaLink module carries the same card-art catalogs as Duels, including the expansion art folders.

## Verified: getting the 1.0 disc to ManaLink 1.3 (2026-12-06)

Extracted with `unshield -O` (InstallShield 5 cabs from 1997–98 need old-compression mode) and compared with the MD5s in github.com/rlerrr/shandalar-patch `specs.json`, which lists the final DotP + ManaLink 1.3 files:

- The ManaLink 1.3 update replaces 9 whole files: magic.exe, shandalar.exe, deckdll.dll, cardartlib.dll, drawcardlib.dll, CdTools.dll, Manalink.exe, ManalinkInterface.dll and cards.dat. All 8 of them that specs.json lists match byte for byte (it doesn't list cards.dat).
- The original-game ManaLink module (`mlus1-6_11`, 300 files) supplies FaceMaker.exe, gcconn.dll, MAGSND.DLL, MAGVID.DLL and STATWIN.DLL. All match.
- `DECK.EXE` is the one mismatch: the module has 16,384 bytes (identical to 1.1's), while specs.json lists 16,429. The fix doesn't patch DECK.EXE and only checks files it patches.
- So 1.0 disc + module + 1.3 gives the exact binaries the Windows 10/11 fix expects, without the DotP disc.
- The 1.3 executables still read `DuelArt\COINTOSS_Heads/Tails.avi`, `DuelArt\LIFE_REDpict.pic` and `Duel.hlp` from the base install. 1.0 provides older versions of these; 1.25 provides newer ones. Nothing else from 1.1 or 1.25 is needed: the module and 1.3 replace it, or the 3.0 engine no longer uses it (Duel.exe, msvcrtd.dll, Newdata.csv).

## How the 1.3 game decides which disc you own (found 2026-12-06)

`CdTools.dll` (ManaLink 1.3) exports `CheckOriginalCD`, `CheckSotaCD`, `CheckDoPCD` and `IsCDDrive`. It calls `GetDriveTypeA` and `GetVolumeInformationA`, looks for a CD whose label starts with "MTG", then checks for one marker file per disc:

| Disc | Sound\Locmus15.wav | DuelSounds\Manaball.wav | DuelSounds\Deep.wav |
|---|---|---|---|
| Original 1.0 ("MTG v1.0") | yes | no | no |
| Spells of the Ancients ("MTG v2 0") | yes | yes | no |
| Duels of the Planeswalkers ("MTG v3 0") | yes | no | yes |

So the final engine unlocks content based on the disc it finds. This is why the free ManaLink module ships all the expansion card art.

What the installers write to the registry, from the setup.ins strings: `Software\MicroProse\Magic: The Gathering\1.0` value `Path` (the install folder, default `C:\Magic`), plus a ManaLink "on" value and the Name/Email the player typed in. The game itself reads and writes `Software\MicroProse\Magic: The Gathering` and its subkeys DuelOptions, GauntletOptions, GauntletEx1Options, SoloOptions, MultiOptions, SealedDeckOptions and ScreenNames.

## Files

| File | SHA-1 | Source / check |
|---|---|---|
| Spells of the Ancients\MTGv2_00.iso | 1257ccb219747c56cc6eae45361275497a8019d1 | supplied by user |
| 1.1_PATCH\MTGV11A.EXE | 94c4de5e4f61b59e5d34d9dd931bb85398aab76a | archive.org MTGV11B (MD5 verified) |
| 1.1_PATCH\MTGV11B.EXE | d5da241dc669ce62eccb02215d3790d04db6eb75 | archive.org MTGV11B (MD5 verified) |
| 1.25_PATCH\mtgv125a.exe | da428fe3ec131686a5339fa7d0d4edc1a4594730 | user download; identical to archive.org MAGIC_20160619 (MD5 verified) |
| 1.25_PATCH\mtgv125b.exe | fc7f9cb8157b31a7c1910b7f6756f30557432546 | same as above |
| 1.25_PATCH\mtgv125c.exe | 12921e9b56a3bc5f7fa8a299a1dc513bdd239e08 | same as above |
| 1.25_PATCH\mtgv125.txt | 482615eb870b091bcf7fed38113150d186638da4 | same as above |
| SotA_2.1_PATCH\SOTAV21.EXE | b89ba7679e97951c9ee9327a2386473ed98820e9 | archive.org readme_20161023_0232 (MD5 verified) |
| SotA_2.15_PATCH\sotav215.exe | 5ec1b2300cd199466db4961d96d9a1fb9ce735bb | user download; identical to Patches Scrolls sotav215.zip |
| SotA_2.15_PATCH\sotav215.txt | c8cfa9b04afcf626ef9e6d51663e87abcc252878 | user download |
| ManaLink_UPGRADE\for_original_game\mlus1_11.zip | 3cf51505b1ed5de8727b2b80cb9c689e7d5972b1 | user download; the 6 parts together match Patches Scrolls mlus_11.zip |
| ManaLink_UPGRADE\for_original_game\mlus2_11.zip | b1dc94e2a38d34d0eba1ecc9063c35fc4f4e2e3d | same as above |
| ManaLink_UPGRADE\for_original_game\mlus3_11.zip | 3b43b3c926f89f42872c7b3cda2dae9ec44fcb09 | same as above |
| ManaLink_UPGRADE\for_original_game\mlus4_11.zip | a0d73a797fc46e5f5ec30c0095f16f92f69ae120 | same as above |
| ManaLink_UPGRADE\for_original_game\mlus5_11.zip | d0511c047bc6132ddde771cf54233e0fa5006185 | same as above |
| ManaLink_UPGRADE\for_original_game\mlus6_11.zip | 6f0f8efbd3ad41604f508415ed65ce603b42c097 | same as above |
| ManaLink_UPGRADE\for_Spells_of_the_Ancients\ml_sota_us.zip | b24c4dfb122de757491248825b8fa9ea18b79e1d | user download; contents match Patches Scrolls ml_sota_us.zip |
| ManaLink\mtg_13us.exe | 72fda110ab0909c83aa3a4e646a98f7082150a04 | user download |
| ManaLink\mtgml13.txt | c0ec34b0a536f7d4203a049ca1a55c6447f012f7 | user download (ManaLink 1.3 readme) |

Comparisons were made per archive member, by size and CRC. The Patches Scrolls copies differed only by a `Game Patches.url` file that site added in 2005.

Public sources: archive.org items MTGV11B, MAGIC_20160619 and readme_20161023_0232. Patches Scrolls: `dl.php?file=X` sets a session cookie, and the file comes from `getfile.php?file=X&mirror=1`.

### Where players can download the files Setup needs (checked 2026-12-07)
- `https://ftpmirror.your.org/pub/misc/ftp.atari.com/patches/mtg/`, a mirror of Atari's old FTP site (where the user got the patches). Downloaded and hashed: `mtg_13us.exe`, `mlus1_11.zip` to `mlus6_11.zip` and `mtgv125a/b/c.exe` all have the SHA-1s above. It also has `ml_sota_us.zip`, `sotav215.exe` and the readmes, but not 1.1.
- 1.1: archive.org item MTGV11B serves `MTGV11A.EXE` and `MTGV11B.EXE` directly; its metadata lists the SHA-1s above.
- 1.25 on archive.org (MAGIC_20160619) is one `MAGIC.zip` holding the three files; Setup doesn't look inside other zips, so the README points to the mirror instead.
- Wayback Machine captures of MicroProse's own FTP (`ftp.microprose.com/ftp/mps-online/new-versions/`, 1998-04-21): `mtgv125a/b/c.exe` have the same SHA-1s as ours (CDX digests). No capture of `mlus*_11.zip` was found under microprose.com.

### Two packages named mtg_13us.exe
- **Final** (ours, 2,484,975 bytes, SHA-1 72fda110…): an InstallShield 5 setup inside a Microsoft cabinet; readme "1 May 1998". This is the copy on the Atari mirror and the one Setup accepts.
- **Early** (Wayback capture of ftp.microprose.com, 1998-04-21; 1,622,747 bytes, SHA-1 58b3de12…): a zip self-extractor of 14 files with a draft readme dated "March 25, 1998". Its magic.exe, shandalar.exe and Manalink.exe have the same link times and code as the final ones (Manalink.exe byte-identical to the unpatched final copy); deckdll, cardartlib, drawcardlib, CdTools, ManalinkInterface, cards.dat, Legacy.csv, Credits.txt, promptsX2.txt and FilterBackground.bmp are identical. Only the packaging and the readme differ. Setup doesn't read this package.
- A 2000-08-18 Wayback capture of `www.microprose.com/ftp/.../mtg_13us.exe` is the final file cut off after 1,048,330 bytes, not another version.
