# mtg95: MicroProse's Magic: The Gathering (1997) on Windows 10 and 11

mtg95 lets you install and play your own copy of MicroProse's *Magic: The Gathering* on a modern PC.
That covers the main game, World (Shandalar), the Gauntlet, the deck builder, FaceMaker, the
Tutorial and ManaLink. It is built on MicroProse's last official version, ManaLink 1.3.

mtg95 contains no MicroProse files. You need your own disc, and the free official updates that
MicroProse released in 1997 and 1998.

## What you need

- **One of these discs**, in a CD drive or as a mounted disc image (double-click an `.iso` file to
  mount it):
  - the original *Magic: The Gathering* CD (1997, "MTG v1.0"), or
  - *Magic: The Gathering: Duels of the Planeswalkers* (1998).
- **The official updates for that disc.** Put them all in one folder (subfolders are fine). Setup
  identifies each file by its contents, so the names don't matter and a damaged or altered copy is
  ignored.

  | File | Size (bytes) | For the original CD | For Duels of the Planeswalkers |
  |---|---|---|---|
  | `mtg_13us.exe` (ManaLink 1.3) | 2,484,975 | needed | needed |
  | `mlus1_11.zip` to `mlus6_11.zip` (the ManaLink module, 6 parts) | about 10 MB each | needed | not used |
  | `MTGV11A.EXE`, `MTGV11B.EXE` (version 1.1) | 1,082,378 and 1,431,981 | optional | not used |
  | `mtgv125a.exe`, `mtgv125b.exe`, `mtgv125c.exe` (version 1.25) | 1,338,169, 1,243,069, 1,324,947 | optional | not used |

  MicroProse no longer hosts these files. These copies were checked byte for byte against what
  Setup expects (December 2026):
  - **ManaLink 1.3, the ManaLink module and version 1.25:** the
    [patches/mtg folder](https://ftpmirror.your.org/pub/misc/ftp.atari.com/patches/mtg/) of a
    mirror of Atari's old FTP site, where MicroProse's patches ended up. Download `mtg_13us.exe`,
    `mlus1_11.zip` to `mlus6_11.zip` and, if you want them, `mtgv125a.exe` to `mtgv125c.exe`.
  - **Version 1.1:** archive.org,
    [MTGV11A.EXE](https://archive.org/download/MTGV11B/MTGV11A.EXE) and
    [MTGV11B.EXE](https://archive.org/download/MTGV11B/MTGV11B.EXE).

  Use the `mtg_13us.exe` of 2,484,975 bytes. MicroProse's earlier package of the same name
  (1,622,747 bytes, spring 1998) has the same programs, but Setup doesn't read it.

  Setup never runs these files. It only reads them.
- **Optional: the *Spells of the Ancients* expansion disc** (1997). It isn't a disc to install
  from: install the game from the original CD or *Duels of the Planeswalkers*, as above. Then keep
  *Spells of the Ancients* in a drive (or mounted) while you play, and its content (Sealed Deck, its
  cards) appears, as it did in 1997.

## Installing

1. Run `mtg95setup.exe`. It needs no administrator rights and installs for your Windows account only.
2. Choose your disc and the folder with the updates. Setup lists anything still missing.
3. Choose where to install (the default is `C:\Magic`). Windows doesn't let the game save inside
   Program Files, so Setup won't install there. The game also can't run from a folder whose name has
   characters outside the set Windows gives older programs (on an English or Western European Windows,
   accented letters are fine but Japanese, say, is not), so Setup refuses those names too.
4. Click **Install**, then **Play**.

Running Setup again on the same folder offers to update only mtg95. A full reinstall also keeps your
saved games and any installed file the game has changed (such as the default player's records), and
lists those files. Close the game first: Setup tells you if it is still running.

Setup unpacks the game from your disc, applies the official updates in order, and adds mtg95. It
then makes a **Magic The Gathering (1997)** Start-menu folder with these shortcuts:

- **Magic The Gathering**: the game.
- **ManaLink**: network play (see [Playing over a network](#playing-over-a-network-manalink)).
  ManaLink shows a small button at the top right of the screen; double-click it to open ManaLink.
- **Read Me**: MicroProse's own Read Me.
- **mtg95 Settings**: the settings file, explained below.
- **Uninstall**.

### Windows may warn you

- **"Windows protected your PC"** (SmartScreen): Setup isn't code-signed, so Windows may warn about
  a downloaded copy. Check its SHA-256 against `SHA256SUMS.txt` from the place you got it, then
  click **More info** → **Run anyway**.
- **ManaLink**: the first time it starts, Windows may offer to install the DirectPlay feature and
  ask whether ManaLink and "Microsoft DirectPlay Helper" may use the network (Windows Firewall).
  Allow them if you want to play over a network. You don't need any of this for the rest of the
  game.
- **Smart App Control** (Windows 11, on some PCs) blocks unsigned programs it doesn't know. When it
  is on, it blocks Setup and the game: Windows says "Smart App Control blocked an app that may be
  unsafe". The game's programs date from 1997-98 and were never code-signed, and mtg95 can't sign
  MicroProse's files, so signing Setup won't be enough. Smart App Control has no setting to allow a
  single program: the game only runs with it off. To see whether it is on, or to turn it off:
  **Windows Security → App & browser control → Smart App Control settings**. Read what Windows says
  there about turning it back on before you decide.

## Playing

The game runs in a 1024×768 window with a title bar, at the size it was designed for. Where that
window doesn't fit on the screen (for example a laptop's 1920×1080 screen at 150% scaling), the game
uses its own 800×600 layout instead; `[screen]` in the settings chooses the size. Drag the title
bar to move the window; the game remembers where you left it (and moves it back onto the screen if
it no longer fits there). Dialogs and messages open over the game window. The movies play, Help opens in your web browser, and Read Me opens in Notepad.

### Playing over a network (ManaLink)

Two players need two PCs on the same network, each with its own install. ManaLink can't run twice
on one PC.

1. Before starting ManaLink, give the two players different names: in the game, **Player** →
   **Screen Name** → **New Player**. In testing, invitations between two players with the same name
   didn't get through.
2. On both PCs, start **ManaLink** from the Start menu and then the game. Allow ManaLink and
   Microsoft DirectPlay Helper through Windows Firewall when asked.
3. Double-click ManaLink's button at the top right of the screen. Choose **Local Area Network** and
   connect. A **Locate Session** box asks for an address (ManaLink may also connect this way by
   itself as it starts; the box then opens on its own, in a corner of the screen):
   - on the first PC, leave it empty: ManaLink finds no game and starts one;
   - on the second PC, type the first PC's IP address (`ipconfig` shows it).
4. Both players now appear in ManaLink's list. One selects the other and clicks **Invite**. The
   other double-clicks the invitation in ManaLink's message list and clicks **Accept**.
5. In the game, choose **Duel**, then **Duel Opponent**. The player who invited sets the match
   options and clicks **Send Parameters**; the other clicks **Agree**. The duel then starts on both
   PCs.

## Settings

**mtg95 Settings** in the Start menu opens `mtg95.ini` in the game's `Program` folder. A line that
starts with `;` is ignored: remove the `;` to use a setting. Changes apply the next time the game
starts.

| Setting | What it does |
|---|---|
| `[screen] width=1024`, `height=768` | The game's screen size: 1024×768, 800×600 or 640×480. Without it, mtg95 uses 1024×768, or 800×600 when a 1024×768 window doesn't fit on the screen. |
| `[ai] think=100` | The computer's thinking time, in percent of the original. `10` makes its turns much quicker. |
| `[discs] spells=auto`, `duels=auto` | Unlock the expansion content while its disc is in a drive (`auto`), always (`1`) or never (`0`). |
| `[video] indeo=1` | `0` turns off mtg95's decoder for the game's movies. |
| `[debug] log=1` | mtg95 writes what it does to `mtg95.log` next to the game. Include this file when you report a problem. `0` turns the log off. |
| `[fixes] village=1`, `msgloop=1`, `lan=1` | Turn a fix off (`0`) to compare with the original behaviour. |

## Uninstalling

Use **Uninstall** in the Start menu, or **Settings → Apps → Installed apps**. Uninstall removes what
Setup installed and the help pages mtg95 made, and keeps your saved games: any file the game changed
after installation stays, along with its folder. If you install into that folder again, Setup keeps
those files too.

## What mtg95 fixes

The game runs from the original program files, with these fixes:

- **The game wouldn't start.** It needed two Windows 95 registry values that Windows 10/11 no longer
  has. mtg95 gives the game stand-ins; nothing in Windows is changed.
- **Crashes and display problems on today's screens.** A duel crashed at high resolutions, the game
  needed a 256-colour display, and World and FaceMaker switched the screen mode. The game now sees
  a 1024×768 screen (800×600 where that doesn't fit) and runs in a window.
- **Wrong CD drive.** The game picked the first CD drive, even when it was empty. It now sees the
  drive that holds a Magic disc.
- **Spells of the Ancients and Duels of the Planeswalkers content.** It unlocks when the expansion
  disc is in a drive, as the expansion installers arranged in 1997.
- **Video, help and tutorial:**
  - Movies were black (the intro, the Tutorial's lessons, World's ending and the Wiz Stats
    animations), because Windows 10/11 can't decode their Indeo 4 video. mtg95 includes a decoder
    for the game.
  - Help used WinHelp, which Windows no longer has. It now opens in your web browser.
  - The Tutorial needed a 16-bit component. It now runs without it.
- **CPU use.** Menus, World's screens, FaceMaker, the Tutorial's notes and every duel kept a whole
  CPU core busy. They now wait without using the processor.
- **World runs at its intended speed.** Its frame limiter never waited, so it ran too fast.
- **World after a minimise.** World draws each screen once, as it could when it ran full-screen, so
  after a minimise and restore its window was black apart from the map. mtg95 keeps the picture
  and puts it back.
- **Repeated clicks.** One click on "Buy 10 food" bought it many times over. A held button now acts
  once, then repeats like a key.
- **ManaLink network play.** ManaLink's "Local Area Network" used IPX, which Windows no longer
  has, so it couldn't connect. mtg95 makes it use TCP/IP instead.
- **Original 1.3 bugs:**
  - Entering a village could freeze World for good (artwork only, no buttons).
  - Installing to a folder whose path has a space (such as `Program Files`) broke making a new
    World character.
  - Every menu page shown kept about 260 KB of memory and a handle until the game closed.
  - In World, the Windows key (opening Start, or Win+D) left every screen ignoring clicks until Esc
    was pressed. Keys World doesn't know, and the newer media keys, now go to Windows instead.
- **Windows 11's "Beta: Use Unicode UTF-8" option.** With it on, accented letters showed as
  diamonds in the game's text boxes, and a deck named with one would have been saved under a garbled
  file name. The game now runs with your language's code page, as it does without the option.

## Known limits

- ManaLink's online service, GatheringNet, closed long ago. Local network play works: it was tested
  between two Windows 11 PCs, from the invitation through the first turns of a duel. Modem and
  serial-cable play, and play over the internet, haven't been tested.
- Only the English (US) releases have been tested.
- On Windows 10 with "Beta: Use Unicode UTF-8" turned on, accented letters typed into the game's
  text boxes show as diamonds, and a deck named with one gets a garbled file name. Windows 10 has no
  way to give one program its old code page; Windows 11 has, and mtg95 uses it.

## For developers

The source is in `src/`:

- `mtg95helper/` is `mtg95.dll`, written in C. Setup adds one import entry to `magic.exe`,
  `shandalar.exe`, `FaceMaker.exe` and `Manalink.exe` so they load the DLL. Everything else happens in memory at
  run time: the DLL hooks the game's imports and makes byte-checked patches to its code.
  - Build it with `build.cmd`. It needs Visual Studio (any edition, or the Build Tools) with the
    C++ x86/x64 tools; the script finds it with `vswhere`. The build is reproducible: the same
    compiler gives a byte-identical `mtg95.dll`.
  - The version is in `version.h` (and in `Setup.cs` for the installer).
- `mtg95setup/` is the installer, in C# for the .NET Framework 4.x that comes with Windows.
  - It has its own decoders for InstallShield 3 and 5, zip and Microsoft cabinet files.
  - `build.cmd` uses the `csc.exe` included with Windows and embeds `mtg95.dll`.
  - It also runs without its window:
    `mtg95setup.exe /install /disc F: /updates DIR [/dest DIR] [/nodesktop] [/nostartmenu] [/helperonly] [/log FILE]`
    and `mtg95setup.exe /uninstall [/dest DIR] [/quiet]`.

`.github/workflows/build.yml` builds both on GitHub's Windows runner for every push and keeps the
release files, with their checksums, on the run's page.

`tools/` holds the disc and installer research scripts. `PATCH_SOURCES.md` lists the official files
with their checksums. The `.gitignore` tracks only these sources, notes and the
licence: never commit game files, disc images or test installs.

## Licences

- MicroProse's game files are not part of mtg95.
- The Indeo 4 decoder in `mtg95.dll` is FFmpeg's (`src/mtg95helper/iv41/ffmpeg/`, unchanged),
  under the GNU Lesser General Public License 2.1 or later (`COPYING.LGPLv2.1`).
- The rest of mtg95 is © 2026 bugjosh, under the MIT License (`LICENSE`).

## Code signing

Releases aren't code-signed yet; check each download against `SHA256SUMS.txt`. Free signing for
open-source projects from SignPath Foundation is planned. This section will say when releases are
signed, and who approves each signature.

## Privacy

mtg95 and its Setup send nothing over the network. The game's own ManaLink connects to other
players only when you choose a connection in it.
