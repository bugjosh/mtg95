// mtg95 setup: installs MicroProse's Magic: The Gathering (1997) from the player's own disc, the way
// the 16-bit setup.exe would have, then the official updates the player supplies (1.1, 1.25, the
// ManaLink module, ManaLink 1.3), then the mtg95 helper. It ships no game files.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using Microsoft.Win32;

// Version information (Properties > Details; code signing checks the product name and version).
// Keep it the same as Setup.Version and ..\mtg95helper\version.h.
[assembly: AssemblyTitle("mtg95 setup")]
[assembly: AssemblyDescription("Installs MicroProse's Magic: The Gathering (1997) from your own disc, with mtg95")]
[assembly: AssemblyCompany("bugjosh")]
[assembly: AssemblyProduct("mtg95")]
[assembly: AssemblyCopyright("(c) 2026 bugjosh, MIT License; contains mtg95.dll with FFmpeg's Indeo 4 decoder, LGPL 2.1 or later")]
[assembly: AssemblyVersion("0.5.0.0")]
[assembly: AssemblyFileVersion("0.5.0.0")]
[assembly: AssemblyInformationalVersion("0.5")]

namespace Mtg95Setup
{
    enum DiscKind { None, Original, Duels, Spells }

    sealed class Disc
    {
        public string Root, Label; public DiscKind Kind;
        public override string ToString()
        {
            string what = Kind == DiscKind.Original ? "Magic: The Gathering (original disc)" :
                          Kind == DiscKind.Duels ? "Duels of the Planeswalkers" :
                          Kind == DiscKind.Spells ? "Spells of the Ancients (an expansion, not a disc to install from)" : "not a Magic disc";
            return Root.TrimEnd('\\') + "  " + what + (string.IsNullOrEmpty(Label) ? "" : "  [" + Label + "]");
        }
    }

    sealed class Known
    {
        public readonly string Key, Name, Sha1, What; public readonly long Size;
        public Known(string key, string name, long size, string sha1, string what) { Key = key; Name = name; Size = size; Sha1 = sha1; What = what; }
    }

    sealed class Options
    {
        public Disc Disc; public Dictionary<string, string> Updates = new Dictionary<string, string>();
        public string Dest; public bool Desktop = true, StartMenu = true, HelperOnly;
    }

    static class Setup
    {
        public const string Version = "0.5";
        public const string Group = "Program Executable Files";
        public const string ManifestName = "mtg95-files.txt";
        public const string UninstallKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\mtg95";
        public const string MenuFolder = "Magic The Gathering (1997)";
        public const string DefaultDest = @"C:\Magic";

        public static readonly Known[] Official = {
            new Known("1.1a", "MTGV11A.EXE", 1082378, "94c4de5e4f61b59e5d34d9dd931bb85398aab76a", "1.1 update, part A"),
            new Known("1.1b", "MTGV11B.EXE", 1431981, "d5da241dc669ce62eccb02215d3790d04db6eb75", "1.1 update, part B"),
            new Known("1.25a", "mtgv125a.exe", 1338169, "da428fe3ec131686a5339fa7d0d4edc1a4594730", "1.25 update, part A"),
            new Known("1.25b", "mtgv125b.exe", 1243069, "fc7f9cb8157b31a7c1910b7f6756f30557432546", "1.25 update, part B"),
            new Known("1.25c", "mtgv125c.exe", 1324947, "12921e9b56a3bc5f7fa8a299a1dc513bdd239e08", "1.25 update, part C"),
            new Known("ml1", "mlus1_11.zip", 10000072, "3cf51505b1ed5de8727b2b80cb9c689e7d5972b1", "ManaLink module, part 1"),
            new Known("ml2", "mlus2_11.zip", 10228293, "b1dc94e2a38d34d0eba1ecc9063c35fc4f4e2e3d", "ManaLink module, part 2"),
            new Known("ml3", "mlus3_11.zip", 10223139, "3b43b3c926f89f42872c7b3cda2dae9ec44fcb09", "ManaLink module, part 3"),
            new Known("ml4", "mlus4_11.zip", 10219414, "a0d73a797fc46e5f5ec30c0095f16f92f69ae120", "ManaLink module, part 4"),
            new Known("ml5", "mlus5_11.zip", 10223364, "d0511c047bc6132ddde771cf54233e0fa5006185", "ManaLink module, part 5"),
            new Known("ml6", "mlus6_11.zip", 9400735, "6f0f8efbd3ad41604f508415ed65ce603b42c097", "ManaLink module, part 6"),
            new Known("1.3", "mtg_13us.exe", 2484975, "72fda110ab0909c83aa3a4e646a98f7082150a04", "ManaLink 1.3 update"),
        };
        static readonly string[] Module = { "ml1", "ml2", "ml3", "ml4", "ml5", "ml6" };
        const string DataZSha1 = "635ad15614414b7844714b843d5fac655deeb49a";
        const string DuelsCabSha1 = "35fb93e7bcdc0a5db4eabe7e3b62697a96740ea2";
        // Manalink.exe gets only the helper's network fix (LAN over TCP/IP)
        static readonly string[] Patched = { "magic.exe", "shandalar.exe", "FaceMaker.exe", "Manalink.exe" };

        // ---------- finding the disc and the updates ----------

        public static Disc Classify(string root, string label)
        {
            root = root.TrimEnd('\\') + "\\";
            var d = new Disc { Root = root, Label = label, Kind = DiscKind.None };
            if (label != null && !label.StartsWith("MTG", StringComparison.OrdinalIgnoreCase)) return d;
            try
            {
                if (File.Exists(root + @"DuelSounds\Deep.wav") && File.Exists(root + @"Setup\data1.cab")) d.Kind = DiscKind.Duels;
                else if (File.Exists(root + @"DuelSounds\Manaball.wav")) d.Kind = DiscKind.Spells;
                else if (File.Exists(root + @"Setup\data.z") && File.Exists(root + @"Sound\Locmus15.wav")) d.Kind = DiscKind.Original;
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return d;
        }

        public static List<Disc> FindDiscs()
        {
            var list = new List<Disc>();
            foreach (DriveInfo di in DriveInfo.GetDrives())
            {
                try
                {
                    if (di.DriveType != DriveType.CDRom || !di.IsReady) continue;
                    Disc d = Classify(di.RootDirectory.FullName, di.VolumeLabel);
                    if (d.Kind != DiscKind.None) list.Add(d);
                }
                catch (IOException) { }
            }
            return list;
        }

        /// <summary>Finds the official update files in the given folders (and folders below them), by size and SHA-1.</summary>
        public static Dictionary<string, string> FindUpdates(IEnumerable<string> folders)
        {
            var found = new Dictionary<string, string>();
            var sizes = new HashSet<long>(Official.Select(k => k.Size));
            foreach (string folder in folders)
            {
                if (string.IsNullOrEmpty(folder) || !Directory.Exists(folder)) continue;
                foreach (string f in Files(folder, 3))
                {
                    long len;
                    try { len = new FileInfo(f).Length; } catch (IOException) { continue; }
                    if (!sizes.Contains(len)) continue;
                    string h;
                    try { h = Bin.Sha1(f); } catch (IOException) { continue; } catch (UnauthorizedAccessException) { continue; }
                    foreach (Known k in Official)
                        if (k.Size == len && k.Sha1 == h && !found.ContainsKey(k.Key)) found[k.Key] = f;
                }
            }
            return found;
        }

        static IEnumerable<string> Files(string dir, int depth)
        {
            string[] here;
            try { here = Directory.GetFiles(dir); } catch (Exception) { yield break; }
            foreach (string f in here) yield return f;
            if (depth <= 0) yield break;
            string[] subs;
            try { subs = Directory.GetDirectories(dir); } catch (Exception) { yield break; }
            foreach (string s in subs)
                foreach (string f in Files(s, depth - 1)) yield return f;
        }

        /// <summary>What is missing for an install from this disc: required files, then a note on optional ones.</summary>
        public static void Missing(Disc disc, Dictionary<string, string> have, out List<string> required, out List<string> optional)
        {
            required = new List<string>(); optional = new List<string>();
            Func<string, Known> k = key => Official.First(x => x.Key == key);
            if (!have.ContainsKey("1.3")) required.Add(k("1.3").Name + " (" + k("1.3").What + ")");
            if (disc != null && disc.Kind == DiscKind.Original)
            {
                foreach (string m in Module) if (!have.ContainsKey(m)) required.Add(k(m).Name + " (" + k(m).What + ")");
                foreach (string o in new[] { "1.1a", "1.1b", "1.25a", "1.25b", "1.25c" })
                    if (!have.ContainsKey(o)) optional.Add(k(o).Name + " (" + k(o).What + ")");
            }
        }

        public static string BadDestination(string dest)
        {
            if (string.IsNullOrWhiteSpace(dest)) return "Choose a folder to install to.";
            string full;
            try { full = Path.GetFullPath(dest).TrimEnd('\\') + "\\"; } catch (Exception) { return "That is not a valid folder name."; }
            if (full.Length <= 3) return "Choose a folder, not the top of a drive.";
            foreach (var sf in new[] { Environment.SpecialFolder.ProgramFiles, Environment.SpecialFolder.ProgramFilesX86, Environment.SpecialFolder.Windows })
            {
                string p = Environment.GetFolderPath(sf);
                if (!string.IsNullOrEmpty(p) && full.StartsWith(p.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase))
                    return "The game saves into its own folder, which Windows does not allow under " + p + ". Choose another folder, such as " + DefaultDest + ".";
            }
            string outside = OutsideAnsi(full);
            if (outside.Length > 0)
                return "The game is from 1997 and can only run from a folder whose name fits the character set Windows gives older programs (code page " +
                       GameCodePage() + "). These characters don't: " + outside + ". Choose another folder, such as " + DefaultDest + ".";
            return null;
        }

        /// <summary>The ANSI code page the game's programs run with. Windows gives programs the system's code page, which
        /// is 65001 (UTF-8) when "Beta: Use Unicode UTF-8 for worldwide language support" is on; the manifest Setup puts
        /// next to each of the game's programs asks Windows 11 for the system locale's own code page instead (1252 for
        /// English), as Windows does for a locale with none. Windows 10 accepts only "UTF-8" there, so there the
        /// programs keep 65001.</summary>
        public static int GameCodePage()
        {
            int acp = Encoding.Default.CodePage;
            if (acp != 65001 || Environment.OSVersion.Version.Build < 22000) return acp;
            try
            {
                int cp = CultureInfo.GetCultureInfo(GetSystemDefaultLCID()).TextInfo.ANSICodePage;
                return cp > 0 && cp != 65001 ? cp : 1252;
            }
            catch (Exception) { return 1252; }
        }

        // The characters of s that the system's ANSI code page has no exact code for. The game and its DLLs use the
        // ANSI file functions, and Windows can't even start the game from such a folder (0xc0000142 with a folder named
        // in Japanese katakana, on code page 1252), while accented letters within the code page work (a folder named
        // "Magie" with u-umlaut). Exact codes only: Windows' own conversion would turn a-macron into "a", the name of
        // a different folder.
        static string OutsideAnsi(string s)
        {
            var ansi = Encoding.GetEncoding(GameCodePage(), EncoderFallback.ExceptionFallback, DecoderFallback.ExceptionFallback);
            var bad = new List<string>();
            for (int i = 0; i < s.Length; i++)
            {
                string c = char.IsSurrogatePair(s, i) ? s.Substring(i, 2) : s.Substring(i, 1);
                if (c.Length == 2) i++;
                try { ansi.GetBytes(c); }
                catch (EncoderFallbackException) { if (!bad.Contains(c)) bad.Add(c); }
            }
            return string.Join(" ", bad);
        }

        public static bool IsInstalled(string dest)
        {
            try { return File.Exists(Path.Combine(dest, ManifestName)) && File.Exists(Path.Combine(dest, @"Program\magic.exe")); }
            catch (Exception) { return false; }
        }

        // ---------- installing ----------

        sealed class Run
        {
            public string Dest; public Action<string> Log; public Action<double> Progress;
            public double Done, Weight; public readonly Dictionary<string, string> Written = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            // Installing again over an install: its manifest lines, and those of the files kept because the game
            // changed them after installation (the default player's records, a deck saved over a shipped one)
            public Dictionary<string, string> Old = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            public readonly Dictionary<string, string> Kept = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            public void Step(string what, double weight) { Done += Weight; Weight = weight; Log(what); Progress(Done); }
            public void Part(double f) { Progress(Done + Weight * Math.Max(0, Math.Min(1, f))); }

            // Decided the first time this run meets the file: later writes (an update replacing the disc's
            // version) are this run's own and go ahead. The uninstaller uses the same test.
            public bool Keep(string rel)
            {
                if (Written.ContainsKey(rel)) return false;
                if (Kept.ContainsKey(rel)) return true;
                string line;
                if (!Old.TryGetValue(rel, out line)) return false;
                string[] p = line.Split('\t');
                var fi = new FileInfo(Path.Combine(Dest, rel));
                if (!fi.Exists || (fi.Length.ToString() == p[0] && fi.LastWriteTimeUtc.Ticks.ToString() == p[1])) return false;
                Kept[rel] = line;
                return true;
            }

            public void Put(string rel, byte[] data, DateTime? time)
            {
                if (Keep(rel)) return;
                string full = Path.Combine(Dest, rel);
                Directory.CreateDirectory(Path.GetDirectoryName(full));
                if (File.Exists(full)) File.SetAttributes(full, FileAttributes.Normal);
                Written[rel] = rel;     // first, so a write that fails half way is still this run's file
                File.WriteAllBytes(full, data);
                if (time.HasValue) File.SetLastWriteTime(full, time.Value);
            }
        }

        public static void Install(Options o, Action<string> log, Action<double> progress)
        {
            string bad = BadDestination(o.Dest);
            if (bad != null) throw new InvalidOperationException(bad);
            var r = new Run { Dest = Path.GetFullPath(o.Dest), Log = log, Progress = progress };
            ReadyToChange(r.Dest);
            r.Old = ReadManifest(r.Dest);
            Directory.CreateDirectory(r.Dest);
            string temp = Path.Combine(Path.GetTempPath(), "mtg95setup-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            try
            {
                if (!o.HelperOnly) InstallGame(o, r, temp);
                r.Step("Adding the mtg95 helper", 0.04);
                AddHelper(r);
                r.Step("Adding shortcuts and the uninstall entry", 0.01);
                Finish(o, r);
                r.Step("Done.", 0);
                progress(1);
            }
            catch (Exception)
            {
                // Stopped part way: note the files this run wrote, so that running Setup again replaces them
                // rather than keeping them as files the game changed
                if (r.Written.Count > 0) try { WriteManifest(r, true); } catch (Exception) { }
                throw;
            }
            finally
            {
                try { if (Directory.Exists(temp)) Directory.Delete(temp, true); } catch (Exception) { }
            }
        }

        static void InstallGame(Options o, Run r, string temp)
        {
            Disc disc = o.Disc;
            if (disc == null || (disc.Kind != DiscKind.Original && disc.Kind != DiscKind.Duels))
                throw new InvalidOperationException("Insert the original Magic: The Gathering disc or Duels of the Planeswalkers (or mount its disc image), then choose it.");
            List<string> req, opt;
            Missing(disc, o.Updates, out req, out opt);
            if (req.Count > 0) throw new InvalidOperationException("These official update files are needed:\r\n  " + string.Join("\r\n  ", req));
            foreach (string s in opt) r.Log("Not found, so not applied: " + s + ". The game works without it.");
            bool original = disc.Kind == DiscKind.Original;
            string setupData = disc.Root + (original ? @"Setup\data.z" : @"Setup\data1.cab");

            r.Step("Checking the disc (" + disc.Root.TrimEnd('\\') + ")", 0.04);
            string h = Bin.Sha1(setupData);
            if (h != (original ? DataZSha1 : DuelsCabSha1))
                r.Log("  This disc's setup data differs from the known US disc (SHA-1 " + h + "). Carrying on, but the install may not work.");

            r.Step("Unpacking the game from the disc", 0.30);
            if (original)
            {
                int total = Is3.Count(setupData), n = 0;
                Is3.Extract(setupData, e => { r.Put(e.Path, e.Data, e.Time); r.Part(++n / (double)total); });
                r.Log("  " + n + " files");
            }
            else
            {
                var vols = new List<string> { setupData };
                int total = Is5.Count(vols, Group), n = 0;
                Is5.Extract(vols, Group, e => { r.Put(e.Path, e.Data, e.Time); r.Part(++n / (double)total); });
                r.Log("  " + n + " files");
            }

            r.Step("Copying the disc's sounds, movies and tutorial (this takes a while from a real CD)", 0.40);
            var folders = new[] { new[] { "Sound", @"Program\Sound" }, new[] { "StatWin", @"Program\StatWin" }, new[] { "Tutorial", "Tutorial" } };
            var all = new List<KeyValuePair<string, string>>();
            foreach (var f in folders)
            {
                string src = disc.Root + f[0];
                if (!Directory.Exists(src)) continue;
                foreach (string file in Files(src, 8))
                    all.Add(new KeyValuePair<string, string>(file, Path.Combine(f[1], file.Substring(src.Length + 1))));
            }
            long bytes = all.Sum(p => new FileInfo(p.Key).Length), copied = 0;
            foreach (var p in all)
            {
                if (r.Keep(p.Value)) continue;
                string dst = Path.Combine(r.Dest, p.Value);
                Directory.CreateDirectory(Path.GetDirectoryName(dst));
                if (File.Exists(dst)) File.SetAttributes(dst, FileAttributes.Normal);
                r.Written[p.Value] = p.Value;
                File.Copy(p.Key, dst, true);
                File.SetAttributes(dst, FileAttributes.Normal);
                copied += new FileInfo(dst).Length;
                r.Part(copied / (double)Math.Max(1, bytes));
            }
            r.Log("  " + all.Count + " files");

            if (original)
            {
                foreach (string key in new[] { "1.1a", "1.1b", "1.25a", "1.25b", "1.25c" })
                {
                    string f;
                    if (!o.Updates.TryGetValue(key, out f)) continue;
                    r.Step("Applying " + Path.GetFileName(f) + " (" + Official.First(k => k.Key == key).What + ")", 0.01);
                    int n = 0;
                    Zip.Extract(f, name => name.StartsWith(@"Program\", StringComparison.OrdinalIgnoreCase), e => { r.Put(e.Path, e.Data, e.Time); n++; });
                    r.Log("  " + n + " files");
                }

                r.Step("Applying the ManaLink module (" + Official.First(k => k.Key == "ml1").Name + " to " + Official.First(k => k.Key == "ml6").Name + ")", 0.12);
                string mod = Path.Combine(temp, "module");
                Directory.CreateDirectory(mod);
                foreach (string key in Module)
                    Zip.Extract(o.Updates[key], null, e => File.WriteAllBytes(Path.Combine(mod, Path.GetFileName(e.Path)), e.Data));
                var vols = Enumerable.Range(1, 6).Select(i => Path.Combine(mod, "data" + i + ".cab")).ToList();
                int total = Is5.Count(vols, Group), n2 = 0;
                Is5.Extract(vols, Group, e => { r.Put(e.Path, e.Data, e.Time); r.Part(++n2 / (double)total); });
                r.Log("  " + n2 + " files");
            }

            r.Step("Applying ManaLink 1.3 (" + Path.GetFileName(o.Updates["1.3"]) + ")", 0.03);
            string ml13 = Path.Combine(temp, "ml13");
            MsCab.ExtractFromExe(o.Updates["1.3"], ml13);
            {
                var vols = new List<string> { Path.Combine(ml13, "data1.cab") };
                int n = 0;
                Is5.Extract(vols, Group, e => { r.Put(e.Path, e.Data, e.Time); n++; });
                r.Log("  " + n + " files");
            }
            if (r.Kept.Count > 0)
            {
                r.Log("Kept " + r.Kept.Count + " installed files that the game had changed (to get the original of one back, delete it and run Setup again):");
                foreach (string rel in r.Kept.Keys.OrderBy(k => k, StringComparer.OrdinalIgnoreCase)) r.Log("  " + rel);
            }
            WriteManifest(r, false);
        }

        static void AddHelper(Run r)
        {
            string prog = Path.Combine(r.Dest, "Program");
            if (!Directory.Exists(prog)) throw new InvalidOperationException("No game found in " + r.Dest + ".");
            using (Stream s = Assembly.GetExecutingAssembly().GetManifestResourceStream("mtg95.dll"))
            {
                var dll = new byte[s.Length];
                s.Read(dll, 0, dll.Length);
                string path = Path.Combine(prog, "mtg95.dll");
                if (File.Exists(path)) File.SetAttributes(path, FileAttributes.Normal);
                r.Written[@"Program\mtg95.dll"] = @"Program\mtg95.dll";
                File.WriteAllBytes(path, dll);
            }
            string ini = Path.Combine(prog, "mtg95.ini");
            if (!File.Exists(ini)) File.WriteAllText(ini, DefaultIni.Replace("\n", "\r\n"), Encoding.ASCII);
            foreach (string exe in Patched)
            {
                string path = Path.Combine(prog, exe);
                if (!File.Exists(path)) throw new InvalidOperationException(exe + " is missing from " + prog + ".");
                byte[] d = File.ReadAllBytes(path);
                if (PeImport.Imports(d, "mtg95.dll")) { r.Log("  " + exe + " already loads mtg95"); continue; }
                File.SetAttributes(path, FileAttributes.Normal);
                r.Written[@"Program\" + exe] = @"Program\" + exe;
                File.WriteAllBytes(path, PeImport.AddImport(d, "mtg95.dll", "mtg95_init"));
                r.Log("  " + exe + " now loads mtg95.dll");
            }
            // The game's text is in the system locale's code page (1252 for English): its card data, and what the
            // player types, which reaches it in the keyboard's code page. With "Beta: Use Unicode UTF-8" on, Windows
            // reads its programs' text as UTF-8 instead: text boxes showed accented letters as diamonds, and a deck
            // titled with one was to be saved under a name with U+FFFD in it. A manifest next to each program asks
            // Windows 11 for the locale's code page ("Legacy"); Windows 10 starts the programs as before.
            foreach (string exe in Patched)
            {
                string path = Path.Combine(prog, exe), man = path + ".manifest";
                r.Written[@"Program\" + exe + ".manifest"] = @"Program\" + exe + ".manifest";
                if (File.Exists(man) && File.ReadAllText(man) == CodePageManifest) continue;
                if (File.Exists(man)) File.SetAttributes(man, FileAttributes.Normal);
                File.WriteAllText(man, CodePageManifest, new UTF8Encoding(false));
                // Windows keeps what it found for a program that has run until the program's file changes
                if (!r.Written.ContainsKey(@"Program\" + exe))
                {
                    File.SetLastWriteTimeUtc(path, DateTime.UtcNow);
                    r.Written[@"Program\" + exe] = @"Program\" + exe;
                }
                r.Log("  " + exe + " now runs with the system locale's code page (manifest)");
            }
        }

        const string CodePageManifest =
            "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n" +
            "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n" +
            "  <!-- mtg95: run with the system locale's code page even when \"Beta: Use Unicode UTF-8\" is on (Windows 11) -->\r\n" +
            "  <application xmlns=\"urn:schemas-microsoft-com:asm.v3\">\r\n" +
            "    <windowsSettings>\r\n" +
            "      <activeCodePage xmlns=\"http://schemas.microsoft.com/SMI/2019/WindowsSettings\">Legacy</activeCodePage>\r\n" +
            "    </windowsSettings>\r\n" +
            "  </application>\r\n" +
            "</assembly>\r\n";

        const string DefaultIni =
            "; mtg95 settings. Changes take effect the next time the game starts.\n" +
            "; A line starting with ; is ignored: remove the ; to use a setting.\n" +
            "\n" +
            "[screen]\n" +
            "; The game's screen size: 1024x768, 800x600 or 640x480. Without this, mtg95 uses 1024x768,\n" +
            "; or 800x600 when a 1024x768 window doesn't fit on the screen (for example a laptop with a\n" +
            "; 1920x1080 screen at 150% scaling).\n" +
            "; width=1024\n" +
            "; height=768\n" +
            "\n" +
            "[ai]\n" +
            "; The computer's thinking time, in percent of the original. 10 makes its turns much\n" +
            "; quicker and it still thinks more than it did on a 1997 PC.\n" +
            "; think=100\n" +
            "\n" +
            "[discs]\n" +
            "; Spells of the Ancients and Duels of the Planeswalkers content: auto unlocks each one\n" +
            "; while its disc (or disc image) is in a drive, as the original game did.\n" +
            "; spells=auto\n" +
            "; duels=auto\n" +
            "\n" +
            "[video]\n" +
            "; 1 plays the game's movies with mtg95's Indeo 4 decoder (FFmpeg's, under the GNU LGPL 2.1\n" +
            "; or later; its source and licence come with mtg95).\n" +
            "; indeo=1\n" +
            "\n" +
            "[debug]\n" +
            "; mtg95 notes what it does in mtg95.log (useful when reporting a problem; it is kept\n" +
            "; under 1 MB). 0 turns the log off.\n" +
            "; log=1\n" +
            "\n" +
            "[fixes]\n" +
            "; Each fix can be turned off with 0, to compare with the original behaviour:\n" +
            "; village=1   a village quest with no destination no longer hangs the village screen\n" +
            "; msgloop=1   waiting screens (duels, Wiz Stats) no longer keep a CPU core busy\n" +
            "; lan=1       ManaLink's Local Area Network uses TCP/IP (Windows no longer has IPX)\n";

        static void Finish(Options o, Run r)
        {
            string self = Assembly.GetExecutingAssembly().Location;
            string copy = Path.Combine(r.Dest, "mtg95setup.exe");
            if (!string.Equals(Path.GetFullPath(self), Path.GetFullPath(copy), StringComparison.OrdinalIgnoreCase))
            {
                if (File.Exists(copy)) File.SetAttributes(copy, FileAttributes.Normal);
                File.Copy(self, copy, true);
            }
            r.Written["mtg95setup.exe"] = "mtg95setup.exe";
            WriteManifest(r, true);

            string magic = Path.Combine(r.Dest, @"Program\magic.exe"), prog = Path.Combine(r.Dest, "Program");
            string menu = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), MenuFolder);
            if (o.StartMenu)
            {
                Directory.CreateDirectory(menu);
                Shortcut(Path.Combine(menu, "Magic The Gathering.lnk"), magic, "", prog, "MicroProse's Magic: The Gathering (1997)");
                string readme = Path.Combine(r.Dest, "README.TXT");
                if (File.Exists(readme)) Shortcut(Path.Combine(menu, "Read Me.lnk"), readme, "", r.Dest, "The game's own Read Me");
                // the ManaLink module's own setup made this one: ManaLink waits as a small button at the top right of the screen
                string manalink = Path.Combine(prog, "Manalink.exe");
                if (File.Exists(manalink)) Shortcut(Path.Combine(menu, "ManaLink.lnk"), manalink, "RUNFROMSHELL", prog, "Play Magic over a network (double-click ManaLink's button at the top right of the screen)");
                string notepad = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "notepad.exe");
                Shortcut(Path.Combine(menu, "mtg95 Settings.lnk"), notepad, "\"" + Path.Combine(prog, "mtg95.ini") + "\"", prog, "mtg95's settings (computer thinking time, expansion discs, logging)");
                Shortcut(Path.Combine(menu, "Uninstall.lnk"), copy, "/uninstall", r.Dest, "Remove the game (keeps your saved games)");
            }
            if (o.Desktop)
                Shortcut(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "Magic The Gathering.lnk"), magic, "", prog, "MicroProse's Magic: The Gathering (1997)");

            using (RegistryKey k = Registry.CurrentUser.CreateSubKey(UninstallKey))
            {
                k.SetValue("DisplayName", "Magic: The Gathering (1997), installed by mtg95");
                k.SetValue("DisplayVersion", Version);
                k.SetValue("Publisher", "mtg95 (unofficial fan project)");
                k.SetValue("InstallLocation", r.Dest);
                k.SetValue("DisplayIcon", magic);
                k.SetValue("UninstallString", "\"" + copy + "\" /uninstall");
                k.SetValue("NoModify", 1, RegistryValueKind.DWord);
                k.SetValue("NoRepair", 1, RegistryValueKind.DWord);
                k.SetValue("EstimatedSize", (int)(DirSize(r.Dest) / 1024), RegistryValueKind.DWord);
            }
        }

        static long DirSize(string dir)
        {
            long n = 0;
            foreach (string f in Files(dir, 8)) { try { n += new FileInfo(f).Length; } catch (IOException) { } }
            return n;
        }

        /// <summary>The manifest lists each installed file with its size and time, so that uninstalling removes
        /// those files and keeps anything the player made or the game changed (saved games, decks, options).</summary>
        static void WriteManifest(Run r, bool merge)
        {
            string path = Path.Combine(r.Dest, ManifestName);
            var lines = new SortedDictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            if (merge && File.Exists(path))
                foreach (string line in File.ReadAllLines(path))
                {
                    string[] p = line.Split('\t');
                    if (p.Length == 3) lines[p[2]] = line;
                }
            foreach (string rel in r.Written.Keys)
            {
                var fi = new FileInfo(Path.Combine(r.Dest, rel));
                if (fi.Exists) lines[rel] = fi.Length + "\t" + fi.LastWriteTimeUtc.Ticks + "\t" + rel;
            }
            foreach (var k in r.Kept) lines[k.Key] = k.Value;    // as first installed, so it still counts as changed
            File.WriteAllLines(path, lines.Values, Encoding.UTF8);
        }

        static Dictionary<string, string> ReadManifest(string dest)
        {
            var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            string path = Path.Combine(dest, ManifestName);
            if (File.Exists(path))
                foreach (string line in File.ReadAllLines(path))
                {
                    string[] p = line.Split('\t');
                    if (p.Length == 3) d[p[2]] = line;
                }
            return d;
        }

        // ---------- before changing an install ----------

        /// <summary>Before installing into or uninstalling from a folder: the game must not be running from it, and the
        /// fonts it added to Windows are taken back. The game adds each of its fonts twice and removes it once
        /// (FaceMaker never), so after playing they stay in use until the player signs out of Windows, and
        /// installing again couldn't write them. Every game, World or FaceMaker run leaves one more, so a font
        /// can need hundreds of removals: Windows says when none is left.</summary>
        static void ReadyToChange(string dest)
        {
            if (!Directory.Exists(dest)) return;
            string running = RunningFrom(dest);
            if (running != null) throw new InvalidOperationException("Close the game first: " + running + " is still running from " + dest + ".");
            foreach (string f in Files(Path.Combine(dest, "Program"), 0).Where(f => f.EndsWith(".ttf", StringComparison.OrdinalIgnoreCase)))
                for (int i = 0; i < 100000 && RemoveFontResource(f); i++) { }
        }

        static string RunningFrom(string dest)
        {
            string prefix = Path.GetFullPath(dest).TrimEnd('\\') + "\\";
            int me = Process.GetCurrentProcess().Id;
            foreach (Process p in Process.GetProcesses())
            {
                using (p)
                {
                    if (p.Id == me) continue;
                    IntPtr h = OpenProcess(0x1000, false, p.Id);   // PROCESS_QUERY_LIMITED_INFORMATION
                    if (h == IntPtr.Zero) continue;
                    try
                    {
                        var sb = new StringBuilder(1024); int n = sb.Capacity;
                        if (QueryFullProcessImageName(h, 0, sb, ref n) && sb.ToString().StartsWith(prefix, StringComparison.OrdinalIgnoreCase))
                            return Path.GetFileName(sb.ToString());
                    }
                    finally { CloseHandle(h); }
                }
            }
            return null;
        }

        [DllImport("gdi32.dll", CharSet = CharSet.Unicode, EntryPoint = "RemoveFontResourceW")]
        static extern bool RemoveFontResource(string file);
        [DllImport("kernel32.dll")]
        static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode, EntryPoint = "QueryFullProcessImageNameW")]
        static extern bool QueryFullProcessImageName(IntPtr process, int flags, StringBuilder name, ref int size);
        [DllImport("kernel32.dll")]
        static extern bool CloseHandle(IntPtr h);
        [DllImport("kernel32.dll")]
        static extern int GetSystemDefaultLCID();

        static void Shortcut(string lnk, string target, string args, string dir, string desc)
        {
            Type t = Type.GetTypeFromProgID("WScript.Shell");
            object sh = Activator.CreateInstance(t), sc = null;
            try
            {
                sc = t.InvokeMember("CreateShortcut", BindingFlags.InvokeMethod, null, sh, new object[] { lnk });
                Type st = sc.GetType();
                st.InvokeMember("TargetPath", BindingFlags.SetProperty, null, sc, new object[] { target });
                st.InvokeMember("Arguments", BindingFlags.SetProperty, null, sc, new object[] { args });
                st.InvokeMember("WorkingDirectory", BindingFlags.SetProperty, null, sc, new object[] { dir });
                st.InvokeMember("Description", BindingFlags.SetProperty, null, sc, new object[] { desc });
                st.InvokeMember("Save", BindingFlags.InvokeMethod, null, sc, null);
            }
            finally
            {
                if (sc != null) Marshal.FinalReleaseComObject(sc);
                Marshal.FinalReleaseComObject(sh);
            }
        }

        // ---------- uninstalling ----------

        /// <summary>Removes what mtg95 installed. Returns the number of files kept (saved games and the like).</summary>
        public static int Uninstall(string dest, Action<string> log)
        {
            dest = Path.GetFullPath(dest);
            string manifest = Path.Combine(dest, ManifestName);
            if (!File.Exists(manifest)) throw new InvalidOperationException("No mtg95 install found in " + dest + ".");
            ReadyToChange(dest);
            string self = Path.GetFullPath(Assembly.GetExecutingAssembly().Location);
            int removed = 0, changed = 0;
            var keptLines = new List<string>();
            foreach (string line in File.ReadAllLines(manifest))
            {
                string[] p = line.Split('\t');
                if (p.Length != 3) continue;
                var fi = new FileInfo(Path.Combine(dest, p[2]));
                if (!fi.Exists || string.Equals(fi.FullName, self, StringComparison.OrdinalIgnoreCase)) continue;
                if (fi.Length.ToString() != p[0] || fi.LastWriteTimeUtc.Ticks.ToString() != p[1]) { changed++; keptLines.Add(line); continue; }
                fi.Attributes = FileAttributes.Normal;
                fi.Delete();
                removed++;
            }
            foreach (string ours in new[] { @"Program\mtg95.ini", @"Program\mtg95.log", @"Program\mtg95.old.log", ManifestName })
            {
                string f = Path.Combine(dest, ours);
                if (File.Exists(f)) { File.SetAttributes(f, FileAttributes.Normal); File.Delete(f); }
            }
            // The installed files the game changed stay, and so do their lines of the manifest: installing into
            // this folder again then keeps them as well (the default player's records, a deck saved over a
            // shipped one), where it would otherwise write the disc's versions over them.
            if (keptLines.Count > 0) File.WriteAllLines(manifest, keptLines, Encoding.UTF8);
            // Wiz Stats' scratch files: it makes them again each time it runs
            string statwin = Path.Combine(dest, @"Program\StatWin");
            if (Directory.Exists(statwin))
                foreach (string f in Directory.GetFiles(statwin, "*.tmp")) { File.SetAttributes(f, FileAttributes.Normal); File.Delete(f); }
            // The help pages mtg95 makes from the game's help file (it makes them again when asked): in AppData, or
            // in the game's folder when the AppData path doesn't fit the ANSI code page
            DeleteTree(Path.Combine(dest, @"Program\mtg95-help"));
            string appdata = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "mtg95");
            DeleteTree(Path.Combine(appdata, "help"));
            if (Directory.Exists(appdata) && Directory.GetFileSystemEntries(appdata).Length == 0) { try { Directory.Delete(appdata); } catch (IOException) { } }
            RemoveEmptyDirs(dest);
            log("Removed " + removed + " installed files.");
            if (changed > 0) log("Kept " + changed + " installed files that the game had changed.");

            string menu = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Programs), MenuFolder);
            if (Directory.Exists(menu)) Directory.Delete(menu, true);
            string desk = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory), "Magic The Gathering.lnk");
            if (File.Exists(desk)) File.Delete(desk);
            Registry.CurrentUser.DeleteSubKeyTree(UninstallKey, false);

            int kept = Directory.Exists(dest) ? Files(dest, 8).Count(f => !string.Equals(Path.GetFullPath(f), self, StringComparison.OrdinalIgnoreCase) &&
                                                                         !string.Equals(Path.GetFullPath(f), manifest, StringComparison.OrdinalIgnoreCase)) : 0;
            if (kept > 0) log("Kept " + kept + " files in " + dest + " (saved games, decks and other files the game made).");
            return kept;
        }

        // A folder of files mtg95 can make again: what can't be deleted stays, without stopping the uninstall
        static void DeleteTree(string dir)
        {
            try
            {
                if (!Directory.Exists(dir)) return;
                foreach (string f in Directory.GetFiles(dir, "*", SearchOption.AllDirectories)) File.SetAttributes(f, FileAttributes.Normal);
                Directory.Delete(dir, true);
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        static void RemoveEmptyDirs(string dir)
        {
            foreach (string s in Directory.GetDirectories(dir)) RemoveEmptyDirs(s);
            if (Directory.GetFileSystemEntries(dir).Length == 0) { try { Directory.Delete(dir); } catch (IOException) { } }
        }

        /// <summary>After uninstalling from the copy inside the install folder: delete that copy (and the
        /// folder, if empty) once this process has ended.</summary>
        public static void DeleteSelfLater(string dest)
        {
            string self = Assembly.GetExecutingAssembly().Location;
            if (!Path.GetFullPath(self).StartsWith(Path.GetFullPath(dest).TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase)) return;
            var psi = new ProcessStartInfo("cmd.exe", "/c ping -n 3 127.0.0.1 >nul & del /f /q \"" + self + "\" & rd \"" + dest + "\"")
            { CreateNoWindow = true, UseShellExecute = false, WorkingDirectory = Path.GetTempPath() };
            Process.Start(psi);
        }
    }
}
