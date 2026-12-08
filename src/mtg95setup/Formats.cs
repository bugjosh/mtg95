// Readers for the archive formats of the 1997-98 Magic: The Gathering discs and official updates,
// and the one change mtg95 makes to the game's EXEs (an extra import of mtg95.dll).
// Written for mtg95 from the format notes in mtg95\tools (is3x.py, is5x.py, blast.py, addimport.py).
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;

namespace Mtg95Setup
{
    /// <summary>A file taken out of an archive: path inside it ('\' separators), contents, time.</summary>
    sealed class Entry
    {
        public readonly string Path; public readonly byte[] Data; public readonly DateTime? Time;
        public Entry(string path, byte[] data, DateTime? time) { Path = path; Data = data; Time = time; }
    }

    static class Bin
    {
        public static readonly Encoding Latin1 = Encoding.GetEncoding(28591);
        public static int U16(byte[] b, int o) { return b[o] | b[o + 1] << 8; }
        public static uint U32(byte[] b, int o) { return (uint)(b[o] | b[o + 1] << 8 | b[o + 2] << 16 | b[o + 3] << 24); }
        public static int I32(byte[] b, int o) { return (int)U32(b, o); }
        public static void Put16(byte[] b, int o, int v) { b[o] = (byte)v; b[o + 1] = (byte)(v >> 8); }
        public static void Put32(byte[] b, int o, uint v) { b[o] = (byte)v; b[o + 1] = (byte)(v >> 8); b[o + 2] = (byte)(v >> 16); b[o + 3] = (byte)(v >> 24); }

        public static string CStr(byte[] b, int o)
        {
            int e = o;
            while (e < b.Length && b[e] != 0) e++;
            return Latin1.GetString(b, o, e - o);
        }

        public static DateTime? Dos(int date, int time)
        {
            try { return new DateTime(1980 + (date >> 9), (date >> 5) & 15, date & 31, time >> 11, (time >> 5) & 63, (time & 31) * 2); }
            catch (ArgumentException) { return null; }
        }

        public static string Hex(byte[] h)
        {
            var s = new StringBuilder(h.Length * 2);
            foreach (byte x in h) s.Append(x.ToString("x2"));
            return s.ToString();
        }

        public static string Sha1(string path)
        {
            using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20))
            using (var h = SHA1.Create()) return Hex(h.ComputeHash(f));
        }

        /// <summary>Raw deflate, stopping at the end of the input; size is the expected output size or -1.</summary>
        public static byte[] Inflate(byte[] src, int off, int len, int size)
        {
            using (var ms = new MemoryStream(src, off, len, false))
            using (var ds = new DeflateStream(ms, CompressionMode.Decompress))
            {
                if (size >= 0)
                {
                    var o = new byte[size]; int n = 0, r;
                    while (n < size && (r = ds.Read(o, n, size - n)) > 0) n += r;
                    if (n != size) throw new InvalidDataException("deflate data ended early");
                    return o;
                }
                var all = new MemoryStream();
                ds.CopyTo(all);
                return all.ToArray();
            }
        }
    }

    static class Crc32
    {
        static readonly uint[] T = MakeTable();
        static uint[] MakeTable()
        {
            var t = new uint[256];
            for (uint i = 0; i < 256; i++)
            {
                uint c = i;
                for (int k = 0; k < 8; k++) c = (c & 1) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
                t[i] = c;
            }
            return t;
        }
        public static uint Of(byte[] d)
        {
            uint c = 0xFFFFFFFFu;
            foreach (byte b in d) c = T[(c ^ b) & 0xFF] ^ (c >> 8);
            return ~c;
        }
    }

    /// <summary>Zip archives, including WinZip self-extracting EXEs (the 1.1 and 1.25 updates).</summary>
    static class Zip
    {
        public static void Extract(string path, Func<string, bool> want, Action<Entry> sink)
        {
            byte[] d = File.ReadAllBytes(path);
            int e = -1;
            for (int i = d.Length - 22; i >= 0 && i >= d.Length - 22 - 65535; i--)
                if (Bin.U32(d, i) == 0x06054b50) { e = i; break; }
            if (e < 0) throw new InvalidDataException(System.IO.Path.GetFileName(path) + " is not a zip archive");
            int n = Bin.U16(d, e + 10);
            long cdSize = Bin.U32(d, e + 12), cdOff = Bin.U32(d, e + 16);
            long delta = e - cdSize - cdOff;            // non-zero when offsets count from the zip's own start
            int p = (int)(cdOff + delta);
            for (int k = 0; k < n; k++)
            {
                if (Bin.U32(d, p) != 0x02014b50) throw new InvalidDataException(System.IO.Path.GetFileName(path) + ": damaged zip directory");
                int method = Bin.U16(d, p + 10), time = Bin.U16(d, p + 12), date = Bin.U16(d, p + 14);
                uint crc = Bin.U32(d, p + 16), csize = Bin.U32(d, p + 20), size = Bin.U32(d, p + 24);
                int nl = Bin.U16(d, p + 28), xl = Bin.U16(d, p + 30), cl = Bin.U16(d, p + 32);
                long lho = Bin.U32(d, p + 42);
                string name = Bin.Latin1.GetString(d, p + 46, nl).Replace('/', '\\');
                p += 46 + nl + xl + cl;
                if (name.EndsWith("\\") || (want != null && !want(name))) continue;
                int lh = (int)(lho + delta);
                if (Bin.U32(d, lh) != 0x04034b50) throw new InvalidDataException(System.IO.Path.GetFileName(path) + ": damaged zip entry " + name);
                int at = lh + 30 + Bin.U16(d, lh + 26) + Bin.U16(d, lh + 28);
                byte[] data;
                if (method == 0) { data = new byte[size]; Buffer.BlockCopy(d, at, data, 0, (int)size); }
                else if (method == 8) data = Bin.Inflate(d, at, (int)csize, (int)size);
                else throw new InvalidDataException(name + ": unsupported zip method " + method);
                if (Crc32.Of(data) != crc) throw new InvalidDataException(System.IO.Path.GetFileName(path) + ": " + name + " fails its CRC check");
                sink(new Entry(name, data, Bin.Dos(date, time)));
            }
        }
    }

    /// <summary>PKWARE DCL "implode" streams, as in zlib's contrib/blast.c (Mark Adler).</summary>
    static class Blast
    {
        static readonly byte[] LitLen = {
            11, 124, 8, 7, 28, 7, 188, 13, 76, 4, 10, 8, 12, 10, 12, 10, 8, 23, 8, 9, 7, 6, 7, 8, 7, 6, 55, 8, 23, 24, 12, 11, 7, 9, 11, 12, 6, 7, 22, 5,
            7, 24, 6, 11, 9, 6, 7, 22, 7, 11, 38, 7, 9, 8, 25, 11, 8, 11, 9, 12, 8, 12, 5, 38, 5, 38, 5, 11, 7, 5, 6, 21, 6, 10, 53, 8, 7, 24, 10, 27,
            44, 253, 253, 253, 252, 252, 252, 13, 12, 45, 12, 45, 12, 61, 12, 45, 44, 173 };
        static readonly byte[] LenLen = { 2, 35, 36, 53, 38, 23 };
        static readonly byte[] DistLen = { 2, 20, 53, 230, 247, 151, 248 };
        static readonly short[] Base = { 3, 2, 4, 5, 6, 7, 8, 9, 10, 12, 16, 24, 40, 72, 136, 264 };
        static readonly byte[] Extra = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8 };

        sealed class Huff { public readonly int[] Count = new int[14]; public int[] Sym; }

        static Huff Construct(byte[] rep)
        {
            var lengths = new List<int>();
            foreach (byte b in rep) for (int i = 0; i <= b >> 4; i++) lengths.Add(b & 15);
            var h = new Huff { Sym = new int[lengths.Count] };
            foreach (int l in lengths) h.Count[l]++;
            var offs = new int[14];
            for (int l = 1; l < 13; l++) offs[l + 1] = offs[l] + h.Count[l];
            for (int s = 0; s < lengths.Count; s++) if (lengths[s] != 0) h.Sym[offs[lengths[s]]++] = s;
            return h;
        }

        static readonly Huff Lit = Construct(LitLen), Len = Construct(LenLen), Dist = Construct(DistLen);

        sealed class In
        {
            readonly byte[] d; int p; readonly int end; int buf, cnt;
            public In(byte[] d, int p, int len) { this.d = d; this.p = p; end = p + len; }
            public int Bits(int n)
            {
                int v = buf;
                while (cnt < n)
                {
                    if (p >= end) throw new InvalidDataException("implode data ended early");
                    v |= d[p++] << cnt; cnt += 8;
                }
                buf = v >> n; cnt -= n;
                return v & ((1 << n) - 1);
            }
            public int Decode(Huff h)
            {
                int code = 0, first = 0, index = 0;
                for (int l = 1; l < 14; l++)
                {
                    code |= Bits(1) ^ 1;
                    int c = h.Count[l];
                    if (code < first + c) return h.Sym[index + code - first];
                    index += c; first += c; first <<= 1; code <<= 1;
                }
                throw new InvalidDataException("bad implode code");
            }
        }

        public static byte[] Decode(byte[] src, int off, int len, int size)
        {
            var s = new In(src, off, len);
            int lit = s.Bits(8), dict = s.Bits(8);
            if (lit > 1 || dict < 4 || dict > 6) throw new InvalidDataException("not an implode stream");
            var o = new byte[size]; int n = 0;
            for (;;)
            {
                if (s.Bits(1) != 0)
                {
                    int sym = s.Decode(Len), l = Base[sym] + s.Bits(Extra[sym]);
                    if (l == 519) break;
                    int sh = l == 2 ? 2 : dict;
                    int dist = (s.Decode(Dist) << sh) + s.Bits(sh) + 1;
                    if (dist > n || n + l > size) throw new InvalidDataException("bad implode distance or length");
                    for (int i = 0; i < l; i++, n++) o[n] = o[n - dist];
                }
                else
                {
                    if (n >= size) throw new InvalidDataException("implode data longer than expected");
                    o[n++] = (byte)(lit != 0 ? s.Decode(Lit) : s.Bits(8));
                }
            }
            if (n != size) throw new InvalidDataException("implode data shorter than expected");
            return o;
        }
    }

    /// <summary>InstallShield 3 data.z (the original 1.0 disc): one implode stream per file.</summary>
    static class Is3
    {
        public static int Count(string path)
        {
            using (var f = File.OpenRead(path)) { var h = new byte[0x40]; f.Read(h, 0, h.Length); return Bin.U16(h, 0x0C); }
        }

        public static void Extract(string path, Action<Entry> sink)
        {
            byte[] d = File.ReadAllBytes(path);
            int nfiles = Bin.U16(d, 0x0C), toc = Bin.I32(d, 0x29), ndirs = Bin.U16(d, 0x31), pos = toc;
            var dirs = new List<string>();
            for (int i = 0; i < ndirs; i++)
            {
                int esz = Bin.U16(d, pos + 2), nl = Bin.U16(d, pos + 4);
                dirs.Add(Bin.Latin1.GetString(d, pos + 6, nl));
                pos += esz;
            }
            for (int i = 0; i < nfiles; i++)
            {
                int di = Bin.U16(d, pos + 1), usz = Bin.I32(d, pos + 3), csz = Bin.I32(d, pos + 7), off = Bin.I32(d, pos + 11);
                int date = Bin.U16(d, pos + 15), time = Bin.U16(d, pos + 17), esz = Bin.U16(d, pos + 23), nl = d[pos + 29];
                string name = Bin.Latin1.GetString(d, pos + 30, nl);
                string rel = dirs[di].Length > 0 ? dirs[di] + "\\" + name : name;
                sink(new Entry(rel, Blast.Decode(d, off, csz, usz), Bin.Dos(date, time)));
                pos += esz;
            }
        }
    }

    /// <summary>InstallShield 5 cabinets of 1997-98 (Duels of the Planeswalkers, the ManaLink module and
    /// ManaLink 1.3), "old" compression: raw-deflate chunks that each end with 00 00 FF FF. Volumes
    /// data1.cab, data2.cab, ...; the file table is in data1.cab. Flag bit 2 is ignored: the Duels
    /// cabinet sets it on files that are not obfuscated.</summary>
    static class Is5
    {
        const int Split = 1, Compressed = 4, Invalid = 8;

        sealed class Vol { public byte[] D; public int First, Last; public int FOff, FComp, LOff, LComp; }

        public static int Count(IList<string> volumes, string group)
        {
            int n = 0;
            Extract(volumes, group, null, ref n);
            return n;
        }

        public static void Extract(IList<string> volumes, string group, Action<Entry> sink)
        {
            int n = 0;
            Extract(volumes, group, sink, ref n);
        }

        static void Extract(IList<string> volumes, string group, Action<Entry> sink, ref int count)
        {
            var vols = new List<Vol>();
            foreach (string v in volumes)
            {
                byte[] d = sink == null && vols.Count > 0 ? new byte[0x3C] : File.ReadAllBytes(v);
                if (sink == null && vols.Count > 0) using (var f = File.OpenRead(v)) f.Read(d, 0, d.Length);
                if (Bin.U32(d, 0) != 0x28635349) throw new InvalidDataException(System.IO.Path.GetFileName(v) + " is not an InstallShield cabinet");
                vols.Add(new Vol { D = d, First = Bin.I32(d, 0x1C), Last = Bin.I32(d, 0x20), FOff = Bin.I32(d, 0x24), FComp = Bin.I32(d, 0x2C),
                                   LOff = Bin.I32(d, 0x30), LComp = Bin.I32(d, 0x38) });
            }
            byte[] cab = vols[0].D;
            int cd = Bin.I32(cab, 0x0C);
            int ftOff = Bin.I32(cab, cd + 0x0C), ndirs = Bin.I32(cab, cd + 0x1C), nfiles = Bin.I32(cab, cd + 0x28), bas = cd + ftOff;
            var dirs = new string[ndirs];
            for (int i = 0; i < ndirs; i++) dirs[i] = Bin.CStr(cab, bas + Bin.I32(cab, bas + 4 * i));

            int gFirst = -1, gLast = -2;                      // the file range of the wanted group
            var seen = new HashSet<int>();
            for (int k = 0; k < 71; k++)
            {
                int o = Bin.I32(cab, cd + 0x3E + 4 * k);
                while (o != 0 && seen.Add(o))
                {
                    int desc = cd + Bin.I32(cab, cd + o + 4);
                    string g = Bin.CStr(cab, cd + Bin.I32(cab, desc));
                    if (string.Equals(g, group, StringComparison.OrdinalIgnoreCase)) { gFirst = Bin.I32(cab, desc + 4 + 0x48); gLast = Bin.I32(cab, desc + 8 + 0x48); }
                    o = Bin.I32(cab, cd + o + 8);
                }
            }
            if (gFirst < 0) throw new InvalidDataException("the cabinet has no \"" + group + "\" group");

            for (int i = gFirst; i <= gLast && i < nfiles; i++)
            {
                int p = bas + Bin.I32(cab, bas + 4 * (ndirs + i));
                int nameOff = Bin.I32(cab, p), di = Bin.I32(cab, p + 4), flags = Bin.U16(cab, p + 8);
                int size = Bin.I32(cab, p + 10), comp = Bin.I32(cab, p + 14), date = Bin.U16(cab, p + 22), time = Bin.U16(cab, p + 26);
                int dataOff = Bin.I32(cab, p + 38);
                if ((flags & Invalid) != 0 || di < 0 || di >= ndirs) continue;
                count++;
                if (sink == null) continue;
                string name = Bin.CStr(cab, bas + nameOff);
                string rel = dirs[di].Length > 0 ? dirs[di] + "\\" + name : name;

                byte[] packed = new byte[comp]; int got = 0;
                int v = vols.FindIndex(x => x.First <= i && i <= x.Last);
                if (v < 0) throw new InvalidDataException(rel + ": its cabinet volume is missing");
                if ((flags & Split) == 0)
                {
                    Buffer.BlockCopy(vols[v].D, dataOff, packed, 0, comp); got = comp;
                }
                else
                {
                    for (; got < comp; v++)
                    {
                        if (v >= vols.Count || vols[v].First > i) throw new InvalidDataException(rel + ": it continues in a cabinet volume that is missing");
                        Vol x = vols[v]; int at, len;
                        if (x.First == i && x.FComp > 0 && got > 0) { at = x.FOff; len = x.FComp; }   // where the file ends
                        else if (x.Last == i) { at = x.LOff; len = x.LComp; }                      // where it starts or runs on
                        else throw new InvalidDataException(rel + ": unexpected cabinet volume layout");
                        len = Math.Min(len, comp - got);
                        Buffer.BlockCopy(x.D, at, packed, got, len); got += len;
                    }
                }
                byte[] data = (flags & Compressed) != 0 ? InflateChunks(packed, size) : packed;
                if (data.Length != size) throw new InvalidDataException(rel + ": unpacked to " + data.Length + " bytes, expected " + size);
                sink(new Entry(rel, data, Bin.Dos(date, time)));
            }
        }

        static byte[] InflateChunks(byte[] d, int size)
        {
            var o = new MemoryStream(size);
            int p = 0;
            while (p < d.Length)
            {
                int m = Find(d, p);
                int end = m < 0 ? d.Length : m + 4;
                byte[] part = Bin.Inflate(d, p, end - p, -1);
                o.Write(part, 0, part.Length);
                p = end;
            }
            return o.ToArray();
        }

        static int Find(byte[] d, int from)
        {
            for (int i = from; i + 3 < d.Length; i++)
                if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 0xFF && d[i + 3] == 0xFF) return i;
            return -1;
        }
    }

    /// <summary>Microsoft cabinets (ManaLink 1.3's mtg_13us.exe is one behind a self-extractor),
    /// unpacked with Windows' own setupapi.</summary>
    static class MsCab
    {
        delegate uint FileCallback(IntPtr context, uint notification, IntPtr param1, IntPtr param2);

        [DllImport("setupapi.dll", CharSet = CharSet.Unicode, SetLastError = true)]
        static extern bool SetupIterateCabinetW(string cabinetFile, uint reserved, FileCallback handler, IntPtr context);

        [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
        struct FileInCabinetInfo
        {
            public IntPtr NameInCabinet; public uint FileSize; public uint Win32Error;
            public ushort DosDate, DosTime, DosAttribs;
            [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string FullTargetName;
        }

        /// <summary>Copies the cabinet out of an EXE (or a .cab) to dir\name.cab and unpacks it into dir.</summary>
        public static List<string> ExtractFromExe(string exe, string dir)
        {
            byte[] d = File.ReadAllBytes(exe);
            int at = -1;
            for (int i = 0; i + 36 <= d.Length; i++)
                if (d[i] == 'M' && d[i + 1] == 'S' && d[i + 2] == 'C' && d[i + 3] == 'F' && Bin.U32(d, i + 4) == 0 &&
                    d[i + 25] == 1 && Bin.U32(d, i + 8) <= d.Length - i) { at = i; break; }
            if (at < 0) throw new InvalidDataException(Path.GetFileName(exe) + " holds no Microsoft cabinet");
            int size = (int)Bin.U32(d, at + 8);
            Directory.CreateDirectory(dir);
            string cab = Path.Combine(dir, "_mtg95.cab");
            using (var f = File.Create(cab)) f.Write(d, at, size);
            var files = new List<string>();
            string error = null;
            FileCallback cb = (ctx, note, p1, p2) =>
            {
                if (note == 0x11)            // SPFILENOTIFY_FILEINCABINET
                {
                    var info = (FileInCabinetInfo)Marshal.PtrToStructure(p1, typeof(FileInCabinetInfo));
                    string name = Path.GetFileName(Marshal.PtrToStringUni(info.NameInCabinet));
                    info.FullTargetName = Path.Combine(dir, name);
                    Marshal.StructureToPtr(info, p1, false);
                    files.Add(info.FullTargetName);
                    return 1;                // FILEOP_DOIT
                }
                if (note == 0x12) { error = "the cabinet continues in another file"; return 0xFFFFFFFF; }
                return 0;
            };
            bool ok = SetupIterateCabinetW(cab, 0, cb, IntPtr.Zero);
            int err = Marshal.GetLastWin32Error();
            GC.KeepAlive(cb);
            File.Delete(cab);
            if (!ok || error != null) throw new IOException(Path.GetFileName(exe) + ": could not unpack its cabinet (" + (error ?? "Windows error " + err) + ")");
            return files;
        }
    }

    /// <summary>Adds an import of DLL!FUNC to a 32-bit EXE in a new section, as addimport.py does.</summary>
    static class PeImport
    {
        static int Align(int v, int a) { return (v + a - 1) / a * a; }

        public static bool Imports(byte[] d, string dll)
        {
            return Latin1Index(d, dll + "\0") >= 0 && HasSection(d, ".mtg95");
        }

        static int Latin1Index(byte[] d, string s)
        {
            byte[] n = Bin.Latin1.GetBytes(s);
            for (int i = 0; i + n.Length <= d.Length; i++)
            {
                int k = 0;
                while (k < n.Length && char.ToLowerInvariant((char)d[i + k]) == char.ToLowerInvariant((char)n[k])) k++;
                if (k == n.Length) return i;
            }
            return -1;
        }

        static bool HasSection(byte[] d, string name)
        {
            int pe = Bin.I32(d, 0x3C), nsec = Bin.U16(d, pe + 6), sh = pe + 24 + Bin.U16(d, pe + 20);
            for (int i = 0; i < nsec; i++) if (Bin.CStr(d, sh + 40 * i).StartsWith(name, StringComparison.Ordinal)) return true;
            return false;
        }

        public static byte[] AddImport(byte[] src, string dll, string func)
        {
            int pe = Bin.I32(src, 0x3C);
            if (Bin.U32(src, pe) != 0x00004550) throw new InvalidDataException("not a PE file");
            int nsec = Bin.U16(src, pe + 6), optsz = Bin.U16(src, pe + 20), opt = pe + 24;
            if (Bin.U16(src, opt) != 0x10B) throw new InvalidDataException("not a 32-bit EXE");
            int salign = Bin.I32(src, opt + 32), falign = Bin.I32(src, opt + 36), sizehdr = Bin.I32(src, opt + 60);
            int dd = opt + 96, impRva = Bin.I32(src, dd + 8), sh = opt + optsz;
            var secs = new int[nsec, 4];                       // virtual size, VA, raw size, raw pointer
            for (int i = 0; i < nsec; i++)
                for (int k = 0; k < 4; k++) secs[i, k] = Bin.I32(src, sh + 40 * i + 8 + 4 * k);
            Func<int, int> r2o = rva =>
            {
                for (int i = 0; i < nsec; i++)
                    if (secs[i, 1] <= rva && rva < secs[i, 1] + Math.Max(secs[i, 0], secs[i, 2])) return secs[i, 3] + rva - secs[i, 1];
                throw new InvalidDataException("bad import table");
            };
            var descs = new List<byte[]>();
            for (int o = r2o(impRva); ; o += 20)
            {
                if (Bin.U32(src, o + 12) == 0 && Bin.U32(src, o + 16) == 0) break;
                if (string.Equals(Bin.CStr(src, r2o(Bin.I32(src, o + 12))), dll, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidOperationException("already imports " + dll);
                var raw = new byte[20]; Buffer.BlockCopy(src, o, raw, 0, 20); descs.Add(raw);
            }
            int hdrEnd = sh + 40 * (nsec + 1), firstRaw = int.MaxValue, lastEnd = 0, top = 0;
            for (int i = 0; i < nsec; i++)
            {
                if (secs[i, 2] != 0) firstRaw = Math.Min(firstRaw, secs[i, 3]);
                lastEnd = Math.Max(lastEnd, secs[i, 3] + secs[i, 2]);
                top = Math.Max(top, secs[i, 1] + Math.Max(secs[i, 0], secs[i, 2]));
            }
            if (hdrEnd > firstRaw || hdrEnd > sizehdr) throw new InvalidDataException("no room for another section header");
            if (src.Length > Align(lastEnd, falign)) throw new InvalidDataException("the file has extra data at its end");

            int newVa = Align(top, salign), ndesc = descs.Count + 2;
            var body = new List<byte>(new byte[ndesc * 20]);
            int nameRva = newVa + body.Count;
            body.AddRange(Bin.Latin1.GetBytes(dll)); body.Add(0);
            if (body.Count % 2 != 0) body.Add(0);
            int hintRva = newVa + body.Count;
            body.Add(0); body.Add(0); body.AddRange(Bin.Latin1.GetBytes(func)); body.Add(0);
            while (body.Count % 4 != 0) body.Add(0);
            int iltRva = newVa + body.Count;
            body.AddRange(BitConverter.GetBytes(hintRva)); body.AddRange(new byte[4]);
            int iatRva = newVa + body.Count;
            body.AddRange(BitConverter.GetBytes(hintRva)); body.AddRange(new byte[4]);
            byte[] b = body.ToArray();
            Bin.Put32(b, 0, (uint)iltRva); Bin.Put32(b, 12, (uint)nameRva); Bin.Put32(b, 16, (uint)iatRva);
            for (int i = 0; i < descs.Count; i++) Buffer.BlockCopy(descs[i], 0, b, 20 * (i + 1), 20);

            int rawPtr = Align(src.Length, falign), rawSize = Align(b.Length, falign);
            var d = new byte[rawPtr + rawSize];
            Buffer.BlockCopy(src, 0, d, 0, src.Length);
            Buffer.BlockCopy(b, 0, d, rawPtr, b.Length);
            int s = sh + 40 * nsec;
            Buffer.BlockCopy(Bin.Latin1.GetBytes(".mtg95\0\0"), 0, d, s, 8);
            Bin.Put32(d, s + 8, (uint)b.Length); Bin.Put32(d, s + 12, (uint)newVa); Bin.Put32(d, s + 16, (uint)rawSize);
            Bin.Put32(d, s + 20, (uint)rawPtr); for (int k = 24; k < 36; k++) d[s + k] = 0; Bin.Put32(d, s + 36, 0xC0000040);
            Bin.Put16(d, pe + 6, nsec + 1);
            Bin.Put32(d, opt + 56, (uint)Align(newVa + b.Length, salign));   // SizeOfImage
            Bin.Put32(d, opt + 64, 0);                                         // CheckSum
            Bin.Put32(d, dd + 8, (uint)newVa); Bin.Put32(d, dd + 12, (uint)(ndesc * 20));
            Bin.Put32(d, dd + 88, 0); Bin.Put32(d, dd + 92, 0);               // bound imports
            return d;
        }
    }
}
