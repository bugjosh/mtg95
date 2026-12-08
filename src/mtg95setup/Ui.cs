// mtg95 setup: the window, and the command line for unattended use and testing.
//   mtg95setup.exe                                  the window
//   mtg95setup.exe /install /disc F: /updates DIR [/updates DIR2] [/dest DIR] [/nodesktop] [/nostartmenu]
//                  [/helperonly] [/log FILE]       install without the window (exit code 0 = done)
//   mtg95setup.exe /uninstall [/dest DIR] [/quiet] [/log FILE]
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32;

namespace Mtg95Setup
{
    static class Program
    {
        [STAThread]
        static int Main(string[] args)
        {
            var a = args.ToList();
            Func<string, bool> flag = n => a.Any(x => string.Equals(x, n, StringComparison.OrdinalIgnoreCase));
            Func<string, List<string>> values = n =>
            {
                var r = new List<string>();
                for (int i = 0; i + 1 < a.Count; i++) if (string.Equals(a[i], n, StringComparison.OrdinalIgnoreCase)) r.Add(a[i + 1]);
                return r;
            };
            string logFile = values("/log").FirstOrDefault();
            Action<string> log = s =>
            {
                if (logFile != null) File.AppendAllText(logFile, s + "\r\n");
            };

            if (flag("/uninstall"))
            {
                string dest = values("/dest").FirstOrDefault() ?? InstalledAt();
                if (dest == null) { Say(flag("/quiet"), "No mtg95 install was found.", MessageBoxIcon.Information); return 1; }
                if (!flag("/quiet") && MessageBox.Show("Remove Magic: The Gathering from " + dest + "?\r\n\r\nYour saved games, decks and other files the game made are kept in that folder.",
                                                       "mtg95", MessageBoxButtons.OKCancel, MessageBoxIcon.Question) != DialogResult.OK) return 1;
                try
                {
                    var text = new List<string>();
                    Setup.Uninstall(dest, s => { log(s); text.Add(s); });
                    Setup.DeleteSelfLater(dest);
                    Say(flag("/quiet"), string.Join("\r\n", text), MessageBoxIcon.Information);
                    return 0;
                }
                catch (Exception e) { log("ERROR: " + e.Message); Say(flag("/quiet"), e.Message, MessageBoxIcon.Error); return 1; }
            }

            if (flag("/install"))
            {
                var o = new Options
                {
                    Dest = values("/dest").FirstOrDefault() ?? Setup.DefaultDest,
                    Desktop = !flag("/nodesktop"), StartMenu = !flag("/nostartmenu"), HelperOnly = flag("/helperonly")
                };
                try
                {
                    string disc = values("/disc").FirstOrDefault();
                    if (disc != null) o.Disc = Setup.Classify(disc.Length == 2 && disc[1] == ':' ? disc + "\\" : disc, null);
                    else o.Disc = Setup.FindDiscs().FirstOrDefault(d => d.Kind == DiscKind.Original || d.Kind == DiscKind.Duels);
                    var folders = values("/updates");
                    if (folders.Count == 0) folders.Add(AppDomain.CurrentDomain.BaseDirectory);
                    if (!o.HelperOnly) o.Updates = Setup.FindUpdates(folders);
                    log("mtg95 setup " + Setup.Version + ": " + (o.Disc == null ? "no disc" : o.Disc.ToString()) + "; updates found: " + string.Join(", ", o.Updates.Keys));
                    Setup.Install(o, log, p => { });
                    return 0;
                }
                catch (Exception e) { log("ERROR: " + e.Message); log(e.ToString()); return 1; }
            }

            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new SetupForm());
            return 0;
        }

        static void Say(bool quiet, string text, MessageBoxIcon icon)
        {
            if (!quiet) MessageBox.Show(text, "mtg95", MessageBoxButtons.OK, icon);
        }

        static string InstalledAt()
        {
            string here = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
            if (Setup.IsInstalled(here)) return here;
            using (RegistryKey k = Registry.CurrentUser.OpenSubKey(Setup.UninstallKey))
                return k == null ? null : k.GetValue("InstallLocation") as string;
        }
    }

    sealed class SetupForm : Form
    {
        readonly ComboBox disc = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Dock = DockStyle.Fill };
        readonly TextBox updates = new TextBox { Dock = DockStyle.Fill }, dest = new TextBox { Dock = DockStyle.Fill, Text = Setup.DefaultDest };
        readonly Label found = new Label { AutoSize = true, Dock = DockStyle.Fill, MaximumSize = new Size(560, 0) };
        readonly CheckBox desktop = new CheckBox { Text = "Shortcut on the desktop", Checked = true, AutoSize = true };
        readonly CheckBox helperOnly = new CheckBox { Text = "The game is already installed there: only update mtg95", AutoSize = true, Visible = false };
        readonly Button install = new Button { Text = "Install", AutoSize = true }, play = new Button { Text = "Play", AutoSize = true, Visible = false };
        readonly ProgressBar bar = new ProgressBar { Dock = DockStyle.Fill, Maximum = 1000 };
        readonly TextBox log = new TextBox { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Dock = DockStyle.Fill, Height = 160 };
        Dictionary<string, string> have = new Dictionary<string, string>();
        System.Windows.Forms.Timer typing;

        public SetupForm()
        {
            Text = "mtg95 " + Setup.Version + ": Magic: The Gathering (1997) for Windows 10 and 11";
            AutoScaleMode = AutoScaleMode.None;           // sizes below are scaled by hand for the screen's DPI
            Font = SystemFonts.MessageBoxFont;
            float k;
            using (Graphics g = CreateGraphics()) k = g.DpiX / 96f;
            Func<int, int> px = v => (int)(v * k);
            ClientSize = new Size(px(700), px(600));
            MinimumSize = new Size(px(600), px(520));
            found.MaximumSize = new Size(px(560), 0);
            log.Height = px(180);
            StartPosition = FormStartPosition.CenterScreen;
            try { Icon = Icon.ExtractAssociatedIcon(Assembly.GetExecutingAssembly().Location); } catch (Exception) { }

            var t = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, Padding = new Padding(px(10)) };
            t.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            t.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
            t.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
            var intro = new Label
            {
                AutoSize = true, MaximumSize = new Size(px(660), 0), Margin = new Padding(3, 3, 3, 10),
                Text = "Installs MicroProse's Magic: The Gathering (1997) from your own disc, with the official updates, " +
                       "and adds mtg95, which makes it run on Windows 10 and 11. mtg95 is an unofficial fan project; " +
                       "it includes no game files."
            };
            t.Controls.Add(intro, 0, 0); t.SetColumnSpan(intro, 3);

            var browseDisc = new Button { Text = "Folder...", AutoSize = true };
            var browseUpd = new Button { Text = "Browse...", AutoSize = true };
            var browseDest = new Button { Text = "Browse...", AutoSize = true };
            AddRow(t, 1, "Game disc:", disc, browseDisc);
            AddRow(t, 2, "Official updates:", updates, browseUpd);
            t.Controls.Add(found, 1, 3); t.SetColumnSpan(found, 2);
            AddRow(t, 4, "Install to:", dest, browseDest);
            t.Controls.Add(helperOnly, 1, 5); t.SetColumnSpan(helperOnly, 2);
            t.Controls.Add(desktop, 1, 6);
            var buttons = new FlowLayoutPanel { AutoSize = true, Dock = DockStyle.Fill, FlowDirection = FlowDirection.LeftToRight };
            buttons.Controls.Add(install); buttons.Controls.Add(play);
            t.Controls.Add(buttons, 1, 7);
            t.Controls.Add(bar, 0, 8); t.SetColumnSpan(bar, 3);
            t.Controls.Add(log, 0, 9); t.SetColumnSpan(log, 3);
            t.RowStyles.Clear();
            for (int i = 0; i < 9; i++) t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            t.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
            Controls.Add(t);

            updates.Text = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
            browseDisc.Click += (s, e) => { string f = PickFolder("The folder of a copy of the disc"); if (f != null) AddDisc(Setup.Classify(f, null), true); };
            browseUpd.Click += (s, e) => { string f = PickFolder("The folder with the official update files"); if (f != null) { updates.Text = f; Scan(); } };
            browseDest.Click += (s, e) => { string f = PickFolder("Where to install the game"); if (f != null) dest.Text = f; };
            disc.SelectedIndexChanged += (s, e) => ShowFound();
            dest.TextChanged += (s, e) => { helperOnly.Visible = Setup.IsInstalled(dest.Text); helperOnly.Checked = helperOnly.Visible; ShowFound(); };
            helperOnly.CheckedChanged += (s, e) => ShowFound();
            typing = new System.Windows.Forms.Timer { Interval = 700 };
            typing.Tick += (s, e) => { typing.Stop(); Scan(); };
            updates.TextChanged += (s, e) => { typing.Stop(); typing.Start(); };
            install.Click += (s, e) => Go();
            play.Click += (s, e) =>
            {
                string exe = Path.Combine(dest.Text, @"Program\magic.exe");
                Process.Start(new ProcessStartInfo(exe) { WorkingDirectory = Path.GetDirectoryName(exe) });
                Close();
            };
            Shown += (s, e) =>
            {
                foreach (Disc d in Setup.FindDiscs()) AddDisc(d, false);
                if (disc.Items.Count == 0) Log("No Magic disc found. Insert the disc (or double-click its disc image to mount it), then choose Folder... or restart setup.");
                helperOnly.Visible = helperOnly.Checked = Setup.IsInstalled(dest.Text);
                Scan();
            };
        }

        static void AddRow(TableLayoutPanel t, int row, string label, Control c, Control b)
        {
            t.Controls.Add(new Label { Text = label, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(3, 7, 3, 3) }, 0, row);
            t.Controls.Add(c, 1, row);
            t.Controls.Add(b, 2, row);
        }

        void AddDisc(Disc d, bool select)
        {
            if (d.Kind == DiscKind.None) { Log(d.Root + " is not a copy of a Magic disc."); return; }
            disc.Items.Add(d);
            if (select || disc.SelectedIndex < 0 && (d.Kind == DiscKind.Original || d.Kind == DiscKind.Duels)) disc.SelectedItem = d;
        }

        string PickFolder(string what)
        {
            using (var f = new FolderBrowserDialog { Description = what, ShowNewFolderButton = what.StartsWith("Where") })
                return f.ShowDialog(this) == DialogResult.OK ? f.SelectedPath : null;
        }

        void Scan()
        {
            string folder = updates.Text;
            found.Text = "Looking for the update files...";
            ThreadPool.QueueUserWorkItem(_ =>
            {
                var h = Setup.FindUpdates(new[] { folder });
                BeginInvoke((Action)(() => { if (updates.Text == folder) { have = h; ShowFound(); } }));
            });
        }

        void ShowFound()
        {
            var d = disc.SelectedItem as Disc;
            if (helperOnly.Checked) { found.Text = "Only mtg95 will be updated; the disc and update files are not needed."; install.Enabled = true; return; }
            List<string> req, opt;
            Setup.Missing(d, have, out req, out opt);
            string s = have.Count == 0 ? "No official update files found in this folder. README.md, next to this program, says where to download them." :
                       "Found: " + string.Join(", ", Setup.Official.Where(k => have.ContainsKey(k.Key)).Select(k => k.Name)) + ".";
            if (req.Count > 0) s += "\r\nStill needed: " + string.Join(", ", req) + ".";
            if (opt.Count > 0) s += "\r\nOptional, not found: " + string.Join(", ", opt) + ".";
            if (d != null && d.Kind == DiscKind.Spells) s += "\r\nSpells of the Ancients is an expansion, not a disc to install from: choose the original Magic: The Gathering disc or Duels of the Planeswalkers. Afterwards, keep Spells of the Ancients in a drive (or mounted) while you play to get its content.";
            found.Text = s;
            install.Enabled = d != null && (d.Kind == DiscKind.Original || d.Kind == DiscKind.Duels) && req.Count == 0;
        }

        void Log(string s) { log.AppendText(s + Environment.NewLine); }

        void Go()
        {
            string bad = Setup.BadDestination(dest.Text);
            if (bad != null) { MessageBox.Show(this, bad, "mtg95", MessageBoxButtons.OK, MessageBoxIcon.Warning); return; }
            var o = new Options { Disc = disc.SelectedItem as Disc, Updates = have, Dest = dest.Text, Desktop = desktop.Checked, HelperOnly = helperOnly.Checked };
            install.Enabled = false; Cursor = Cursors.WaitCursor;
            var th = new Thread(() =>
            {
                string error = null;
                try
                {
                    Setup.Install(o, s => BeginInvoke((Action)(() => Log(s))), p => BeginInvoke((Action)(() => bar.Value = (int)(Math.Min(1, p) * 1000))));
                }
                catch (Exception e) { error = e.Message; }
                BeginInvoke((Action)(() =>
                {
                    Cursor = Cursors.Default;
                    if (error != null) { Log("Stopped: " + error); install.Enabled = true; MessageBox.Show(this, error, "mtg95", MessageBoxButtons.OK, MessageBoxIcon.Error); return; }
                    Log("The game is installed in " + Path.GetFullPath(o.Dest) + ".");
                    Log("ManaLink (online and network play) needs Windows' DirectPlay feature: Windows offers to add it the first time ManaLink starts.");
                    Log("Keep an expansion disc (or its mounted image) in a drive to play its content.");
                    play.Visible = true;
                }));
            });
            th.SetApartmentState(ApartmentState.STA);
            th.IsBackground = true;
            th.Start();
        }
    }
}
