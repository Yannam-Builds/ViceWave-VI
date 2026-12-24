using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace ViceWaveStudio.Core
{
    public static class RadioIconPatcher
    {
        private const ulong StationHash = 0x1F5A153C36033D58UL;
        private const ulong OffsetMask = 0x3FFFFFFUL;
        private const int TextureBytes = 32768; // 256x256 BC1

        public static string ArchivePath(string gameFolder) =>
            Path.Combine(gameFolder, "data", "ttdb", "ui", "ttdb_ui.ttpf");

        public static string OriginalBackupPath(string gameFolder) =>
            ArchivePath(gameFolder) + ".spotify-radio-v08-vicewave.previous";

        private static long Physical(ulong descriptor) => (long)(descriptor & OffsetMask) * 256L;
        private static long Virtual(ulong descriptor) => (long)((descriptor >> 30) & 0x3FFFFFUL) * 4096L;

        private sealed class LogoSlot
        {
            public byte[] Table;
            public int Index;
            public long Start;
            public long End;
            public long Size;
            public byte[] Texture;
            public long Stored;
            public byte[] Raw;      // the slot as it is in the file, with the room after the texture
        }

        private static byte[] ReadExact(FileStream fs, long position, int count)
        {
            fs.Seek(position, SeekOrigin.Begin);
            byte[] buf = new byte[count];
            int total = 0;
            while (total < count)
            {
                int n = fs.Read(buf, total, count - total);
                if (n <= 0) throw new IOException("Unexpected end of the radio texture archive.");
                total += n;
            }
            return buf;
        }

        private static byte[] ZlibInflate(byte[] zlibBytes)
        {
            if (zlibBytes.Length < 6) throw new InvalidDataException("Compressed texture chunk is too small.");
            // Skip 2-byte RFC 1950 zlib header, ignore trailing 4-byte Adler-32.
            using (var input = new MemoryStream(zlibBytes, 2, zlibBytes.Length - 2))
            using (var deflate = new DeflateStream(input, CompressionMode.Decompress))
            using (var output = new MemoryStream(TextureBytes))
            {
                byte[] buf = new byte[8192];
                int read;
                while ((read = deflate.Read(buf, 0, buf.Length)) > 0)
                {
                    output.Write(buf, 0, read);
                    if (output.Length > TextureBytes) throw new InvalidDataException("Inflated texture exceeded 32768 bytes.");
                }
                return output.ToArray();
            }
        }

        private static byte[] ZlibDeflate(byte[] raw)
        {
            // Adler-32 checksum per RFC 1950
            uint a = 1, b = 0;
            for (int i = 0; i < raw.Length; i++)
            {
                a = (a + raw[i]) % 65521u;
                b = (b + a) % 65521u;
            }
            uint adler = (b << 16) | a;

            using (var ms = new MemoryStream())
            {
                // RFC 1950 zlib header: CMF=0x78 (deflate, 32K window), FLG=0xDA (best compression, FCHECK valid: 0x78DA % 31 == 0)
                ms.WriteByte(0x78);
                ms.WriteByte(0xDA);
                using (var deflate = new DeflateStream(ms, CompressionLevel.Optimal, true))
                {
                    deflate.Write(raw, 0, raw.Length);
                }
                ms.WriteByte((byte)(adler >> 24));
                ms.WriteByte((byte)(adler >> 16));
                ms.WriteByte((byte)(adler >> 8));
                ms.WriteByte((byte)adler);
                return ms.ToArray();
            }
        }

        private static LogoSlot FindLogo(FileStream fs)
        {
            byte[] header = ReadExact(fs, 0, 24);
            string magic = Encoding.ASCII.GetString(header, 0, 4);
            uint count = BitConverter.ToUInt32(header, 4) - 1;
            if (magic != "RDS5" || count < 2 || count > 100000)
                throw new InvalidDataException("Unsupported radio texture archive.");

            byte[] table = ReadExact(fs, 24, (int)(count * 8));
            ulong Entry(int idx) => BitConverter.ToUInt64(table, idx * 8);

            long metadata = ((24L + table.Length + 255L) / 256L) * 256L;
            byte[] dictionary = ReadExact(fs, metadata, 16);
            string dictMagic = Encoding.ASCII.GetString(dictionary, 0, 4);
            uint textures = BitConverter.ToUInt32(dictionary, 8);
            if (dictMagic != "ETPF" || textures < 1 || textures > 100000)
                throw new InvalidDataException("Unsupported radio texture dictionary.");

            byte[] records = ReadExact(fs, metadata + 16, (int)(textures * 24));
            long offset = -1;
            for (int i = 0; i < textures; i++)
            {
                ulong hash = BitConverter.ToUInt64(records, (int)(textures * 16) + i * 8);
                if (hash != StationHash) continue;
                uint f0 = BitConverter.ToUInt32(records, i * 16);
                uint f1 = BitConverter.ToUInt32(records, i * 16 + 4);
                if (f0 != 0x103FC0FFu || f1 != 0x01200238u)
                    throw new InvalidDataException("WKTT does not have the expected 256x256 BC1 layout.");
                offset = (long)(BitConverter.ToUInt32(records, i * 16 + 8) & 0x1FFFFFu) * 4096L;
                break;
            }

            long size = fs.Length;
            if (Physical(Entry((int)count - 1)) != size)
                throw new InvalidDataException("Unexpected archive length.");

            for (int i = 0; i < count - 1; i++)
            {
                ulong current = Entry(i);
                ulong next = Entry(i + 1);
                if (Virtual(current) != offset || Virtual(next) != offset + TextureBytes) continue;

                long start = Physical(current);
                long end = Physical(next);
                long length = end - start - (long)(current >> 52);
                int codec = (int)((current >> 26) & 15UL);
                if (codec != 8 || start < metadata + 16 + records.Length || end > size || length <= 0 || length > 65536)
                    break;

                byte[] inflated = ZlibInflate(ReadExact(fs, start, (int)length));
                if (inflated.Length == TextureBytes)
                {
                    return new LogoSlot
                    {
                        Table = table,
                        Index = i,
                        Start = start,
                        End = end,
                        Size = size,
                        Texture = inflated,
                        Stored = length,
                        Raw = ReadExact(fs, start, (int)(end - start))
                    };
                }
                break;
            }
            throw new InvalidDataException("This game archive has no supported WKTT logo slot.");
        }

        public static byte[] ReadRadioIcon(string archiveFile)
        {
            using (var fs = new FileStream(archiveFile, FileMode.Open, FileAccess.Read, FileShare.Read))
                return FindLogo(fs).Texture;
        }

        public static bool RadioIconMatches(string archiveFile, byte[] expectedBc1)
        {
            if (!File.Exists(archiveFile) || expectedBc1 == null || expectedBc1.Length != TextureBytes) return false;
            try
            {
                byte[] current = ReadRadioIcon(archiveFile);
                return current.SequenceEqual(expectedBc1);
            }
            catch { return false; }
        }

        private static void CopyRange(FileStream source, FileStream dest, long begin, long end)
        {
            source.Seek(begin, SeekOrigin.Begin);
            byte[] buffer = new byte[4 * 1024 * 1024];
            long remaining = end - begin;
            while (remaining > 0)
            {
                int toRead = (int)Math.Min(buffer.Length, remaining);
                int read = source.Read(buffer, 0, toRead);
                if (read <= 0) throw new IOException("The radio texture archive changed during installation.");
                dest.Write(buffer, 0, read);
                remaining -= read;
            }
        }

        // The game's own icon as build 1.0.2.1 stores it, so the file can be put back exactly as it was.
        private static bool IsStock(LogoSlot slot) => slot.Start == 104080640 && slot.Stored == 5850 && slot.End - slot.Start == 6912;

        private static LogoSlot SlotIn(string file)
        {
            using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read)) return FindLogo(fs);
        }

        // The copies of the whole archive (845 MB each) that setup made.
        private static string[] IconCopies(string gameFolder)
        {
            string archive = ArchivePath(gameFolder), dir = Path.GetDirectoryName(archive);
            if (!Directory.Exists(dir)) return new string[0];
            return new[] { OriginalBackupPath(gameFolder) }.Where(File.Exists)
                .Concat(Directory.GetFiles(dir, Path.GetFileName(archive) + ".vicewave-icon-*.previous")).ToArray();
        }

        private static void DropIconCopies(string gameFolder)
        {
            foreach (string file in IconCopies(gameFolder)) { try { File.Delete(file); } catch { } }
        }

        private static string OriginalFile(string gameFolder) => ArchivePath(gameFolder) + ".vicewave-original-icon";

        // The original icon: from the small file setup keeps, or any copy that still has it (ViceWave's own, or an older Spotify Radio's).
        private static LogoSlot StockCopy(string gameFolder)
        {
            string archive = ArchivePath(gameFolder);
            try
            {
                byte[] raw = File.Exists(OriginalFile(gameFolder)) ? File.ReadAllBytes(OriginalFile(gameFolder)) : new byte[0];
                if (raw.Length == 6912)
                {
                    byte[] texture = ZlibInflate(raw.Take(5850).ToArray());
                    if (texture.Length == TextureBytes) return new LogoSlot { Raw = raw, Stored = 5850, Texture = texture };
                }
            }
            catch { }
            foreach (string file in IconCopies(gameFolder).Concat(new[] { archive + ".spotify-radio-original", archive + ".spotify-radio-v08.previous" }))
            {
                try { if (File.Exists(file)) { var slot = SlotIn(file); if (IsStock(slot)) return slot; } } catch { }
            }
            return null;
        }

        // Keeps the game's own icon in a file of 7 KB, so no copy of the 845 MB archive is needed. False: it isn't there to keep.
        public static bool KeepOriginalIcon(string gameFolder)
        {
            LogoSlot slot = null;
            try { slot = SlotIn(ArchivePath(gameFolder)); } catch (InvalidDataException) { }
            var original = slot != null && IsStock(slot) ? slot : StockCopy(gameFolder);
            if (original == null) return false;
            File.WriteAllBytes(OriginalFile(gameFolder), original.Raw);
            return StockCopy(gameFolder) != null;
        }

        // The icon goes into the game's file. The original is kept in the small file, and the copies of older setups go.
        public static void PlaceRadioIcon(string gameFolder, byte[] bc1)
        {
            bool kept = false;
            try { kept = KeepOriginalIcon(gameFolder); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }
            string copy = InstallRadioIcon(gameFolder, bc1);
            if (!kept) return;
            if (!string.IsNullOrEmpty(copy) && File.Exists(copy)) { try { File.Delete(copy); } catch { } }
            DropIconCopies(gameFolder);
        }

        public static string InstallRadioIcon(string gameFolder, byte[] replacementBc1)
        {
            string archive = ArchivePath(gameFolder);
            string origBackup = OriginalBackupPath(gameFolder);
            bool hasOrig = File.Exists(origBackup);
            string backup = hasOrig
                ? archive + ".vicewave-icon-" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".previous"
                : origBackup;
            string result = ReplaceRadioIcon(archive, backup, replacementBc1);
            if (hasOrig && !string.IsNullOrEmpty(result) && File.Exists(backup))
            {
                try { File.Delete(backup); } catch { }
            }
            return result;
        }

        public static bool RestoreRadioIcon(string gameFolder)
        {
            string archive = ArchivePath(gameFolder);
            string backup = OriginalBackupPath(gameFolder);
            var stock = StockCopy(gameFolder);
            if (!File.Exists(archive) || (stock == null && !File.Exists(backup))) return false;

            // Patch only the original WKTT texture back into the live archive so other UI mods stay intact.
            byte[] originalBc1 = (stock ?? SlotIn(backup)).Texture;
            string transient = archive + ".vicewave-restore-" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".previous";
            ReplaceRadioIcon(archive, transient, originalBc1, stock);
            if (File.Exists(transient)) { try { File.Delete(transient); } catch { } }
            DropIconCopies(gameFolder);
            try { File.Delete(OriginalFile(gameFolder)); } catch { }
            return true;
        }

        // stored: a slot whose bytes go in as they are, so the file ends up the same as the one they came from.
        private static string ReplaceRadioIcon(string archive, string backup, byte[] replacement, LogoSlot stored = null)
        {
            if (!File.Exists(archive)) throw new FileNotFoundException("Missing radio texture archive: " + archive);
            if (replacement == null || replacement.Length != TextureBytes)
                throw new ArgumentException("The icon must be a 256x256 BC1 texture.");

            string staging = archive + ".spotify-radio.installing";
            if (File.Exists(staging)) File.Delete(staging);

            bool staged = false;
            try
            {
                using (var source = new FileStream(archive, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    LogoSlot slot = FindLogo(source);
                    if (slot.Texture.SequenceEqual(replacement) && (stored == null || stored.Raw.Length == slot.End - slot.Start)) return null;

                    byte[] compressed = stored == null ? ZlibDeflate(replacement) : stored.Raw.Take((int)stored.Stored).ToArray();
                    int packedLen = stored == null ? ((compressed.Length + 255) / 256) * 256 : stored.Raw.Length;
                    byte[] packed = stored == null ? new byte[packedLen] : stored.Raw;
                    if (stored == null) Buffer.BlockCopy(compressed, 0, packed, 0, compressed.Length);

                    long delta = packedLen - (slot.End - slot.Start);
                    ulong desc = BitConverter.ToUInt64(slot.Table, slot.Index * 8);
                    ulong newDesc = ((ulong)(packedLen - compressed.Length) << 52) | (desc & ((1UL << 52) - 1UL));
                    Buffer.BlockCopy(BitConverter.GetBytes(newDesc), 0, slot.Table, slot.Index * 8, 8);

                    int entries = slot.Table.Length / 8;
                    for (int j = slot.Index + 1; j < entries; j++)
                    {
                        ulong val = BitConverter.ToUInt64(slot.Table, j * 8);
                        long newPhys = Physical(val) + delta;
                        if (newPhys < 0 || (newPhys % 256L) != 0 || (ulong)(newPhys / 256L) > OffsetMask)
                            throw new InvalidDataException("Radio texture archive offset out of 26-bit bounds.");
                        ulong updated = (val & ~OffsetMask) | (ulong)(newPhys / 256L);
                        Buffer.BlockCopy(BitConverter.GetBytes(updated), 0, slot.Table, j * 8, 8);
                    }

                    using (var dest = new FileStream(staging, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None))
                    {
                        staged = true;
                        CopyRange(source, dest, 0, slot.Start);
                        dest.Seek(24, SeekOrigin.Begin);
                        dest.Write(slot.Table, 0, slot.Table.Length);
                        dest.Seek(slot.Start, SeekOrigin.Begin);
                        dest.Write(packed, 0, packed.Length);
                        CopyRange(source, dest, slot.End, slot.Size);
                        dest.Flush(true);
                    }
                }

                if (!RadioIconMatches(staging, replacement))
                    throw new InvalidDataException("The staged radio icon failed readback verification.");

                File.Move(archive, backup);
                try
                {
                    File.Move(staging, archive);
                }
                catch
                {
                    if (!File.Exists(archive) && File.Exists(backup)) File.Move(backup, archive);
                    throw;
                }
                return backup;
            }
            finally
            {
                if (staged && File.Exists(staging))
                {
                    try { File.Delete(staging); } catch { }
                }
            }
        }

        private static ushort Rgb565(int r, int g, int b) => (ushort)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));

        private static void Unpack565(ushort c, out double r, out double g, out double b)
        {
            r = Math.Round(((c >> 11) & 31) * 255.0 / 31.0);
            g = Math.Round(((c >> 5) & 63) * 255.0 / 63.0);
            b = Math.Round((c & 31) * 255.0 / 31.0);
        }

        // Where a 4 x 4 block sits in the game's texture: 4 KB tiles of 32 x 16 blocks, their bits woven, the tiles in rows.
        private static int BlockIndex(int x, int y)
        {
            int Bit(int v, int from, int to) => ((v >> from) & 1) << to;
            return Bit(x, 0, 0) | Bit(y, 0, 1) | Bit(y, 1, 2) | Bit(x, 1, 3) | Bit(x, 2, 4) | Bit(y, 2, 5) | Bit(x, 3, 6) | Bit(y, 3, 7) |
                Bit(x, 4, 8) | Bit(x, 5, 9) | Bit(y, 4, 10) | Bit(y, 5, 11);
        }

        public static byte[] EncodeRgbaToBc1(byte[] rgba)
        {
            const int side = 256;
            if (rgba == null || rgba.Length != side * side * 4)
                throw new ArgumentException("Expected 256x256 RGBA pixel data.");

            byte[] bc1 = new byte[TextureBytes];
            double[] pr = new double[4], pg = new double[4], pb = new double[4];

            for (int y = 0; y < side; y += 4)
            {
                for (int x = 0; x < side; x += 4)
                {
                    int offset = BlockIndex(x / 4, y / 4) * 8;
                    int darkest = int.MaxValue, brightest = int.MinValue;
                    ushort low = 0, high = 0;
                    bool alpha = false;

                    for (int row = 0; row < 4; row++)
                    {
                        for (int col = 0; col < 4; col++)
                        {
                            int i = ((y + row) * side + (x + col)) * 4;
                            int r = rgba[i], g = rgba[i + 1], b = rgba[i + 2], a = rgba[i + 3];
                            if (a < 128) { alpha = true; continue; }
                            int light = 2 * r + 4 * g + b;
                            if (light < darkest) { darkest = light; low = Rgb565(r, g, b); }
                            if (light > brightest) { brightest = light; high = Rgb565(r, g, b); }
                        }
                    }

                    ushort c0 = alpha ? Math.Min(low, high) : Math.Max(low, high);
                    ushort c1 = alpha ? Math.Max(low, high) : Math.Min(low, high);
                    Unpack565(c0, out pr[0], out pg[0], out pb[0]);
                    Unpack565(c1, out pr[1], out pg[1], out pb[1]);
                    int paletteCount;
                    if (c0 > c1)
                    {
                        pr[2] = (2.0 * pr[0] + pr[1]) / 3.0; pg[2] = (2.0 * pg[0] + pg[1]) / 3.0; pb[2] = (2.0 * pb[0] + pb[1]) / 3.0;
                        pr[3] = (pr[0] + 2.0 * pr[1]) / 3.0; pg[3] = (pg[0] + 2.0 * pg[1]) / 3.0; pb[3] = (pb[0] + 2.0 * pb[1]) / 3.0;
                        paletteCount = 4;
                    }
                    else
                    {
                        pr[2] = 0.5 * (pr[0] + pr[1]); pg[2] = 0.5 * (pg[0] + pg[1]); pb[2] = 0.5 * (pb[0] + pb[1]);
                        paletteCount = 3;
                    }

                    uint indices = 0;
                    int pixIdx = 0;
                    for (int row = 0; row < 4; row++)
                    {
                        for (int col = 0; col < 4; col++)
                        {
                            int i = ((y + row) * side + (x + col)) * 4;
                            int r = rgba[i], g = rgba[i + 1], b = rgba[i + 2], a = rgba[i + 3];
                            uint best = 3;
                            if (a >= 128)
                            {
                                double bestDist = double.PositiveInfinity;
                                for (int p = 0; p < paletteCount; p++)
                                {
                                    double dr = r - pr[p], dg = g - pg[p], db = b - pb[p];
                                    double dist = dr * dr + dg * dg + db * db;
                                    if (dist < bestDist) { bestDist = dist; best = (uint)p; }
                                }
                            }
                            indices |= best << (2 * pixIdx);
                            pixIdx++;
                        }
                    }

                    bc1[offset] = (byte)(c0 & 0xFF);
                    bc1[offset + 1] = (byte)(c0 >> 8);
                    bc1[offset + 2] = (byte)(c1 & 0xFF);
                    bc1[offset + 3] = (byte)(c1 >> 8);
                    bc1[offset + 4] = (byte)(indices & 0xFF);
                    bc1[offset + 5] = (byte)((indices >> 8) & 0xFF);
                    bc1[offset + 6] = (byte)((indices >> 16) & 0xFF);
                    bc1[offset + 7] = (byte)((indices >> 24) & 0xFF);
                }
            }
            return bc1;
        }

        public static byte[] LoadIconAsBc1(string imagePath)
        {
            string ext = Path.GetExtension(imagePath)?.ToLowerInvariant();
            if (ext == ".bc1")
            {
                byte[] raw = File.ReadAllBytes(imagePath);
                if (raw.Length != TextureBytes) throw new InvalidDataException("BC1 files must be exactly 32768 bytes.");
                return raw;
            }

            var fi = new FileInfo(imagePath);
            if (!fi.Exists || fi.Length <= 0 || fi.Length > 16 * 1024 * 1024)
                throw new InvalidDataException("Custom icon image must be between 1 byte and 16 MB.");

            // Thread-safe System.Drawing decode + center-crop resize (works on MTA Task.Run threads without STA crash).
            byte[] rgba = new byte[256 * 256 * 4];
            using (var rawImg = System.Drawing.Image.FromFile(imagePath))
            {
                if (rawImg.Width <= 0 || rawImg.Height <= 0 || rawImg.Width > 8192 || rawImg.Height > 8192)
                    throw new InvalidDataException("Custom icon dimensions must be within 8192x8192.");

                int side = Math.Min(rawImg.Width, rawImg.Height);
                int srcX = (rawImg.Width - side) / 2;
                int srcY = (rawImg.Height - side) / 2;

                using (var dst = new System.Drawing.Bitmap(256, 256, System.Drawing.Imaging.PixelFormat.Format32bppArgb))
                {
                    using (var g = System.Drawing.Graphics.FromImage(dst))
                    {
                        g.CompositingMode = System.Drawing.Drawing2D.CompositingMode.SourceCopy;
                        g.CompositingQuality = System.Drawing.Drawing2D.CompositingQuality.HighQuality;
                        g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
                        g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.HighQuality;
                        g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.HighQuality;
                        g.DrawImage(rawImg,
                            new System.Drawing.Rectangle(0, 0, 256, 256),
                            new System.Drawing.Rectangle(srcX, srcY, side, side),
                            System.Drawing.GraphicsUnit.Pixel);
                    }
                    var rect = new System.Drawing.Rectangle(0, 0, 256, 256);
                    var data = dst.LockBits(rect, System.Drawing.Imaging.ImageLockMode.ReadOnly, System.Drawing.Imaging.PixelFormat.Format32bppArgb);
                    try
                    {
                        byte[] bgra = new byte[256 * 256 * 4];
                        System.Runtime.InteropServices.Marshal.Copy(data.Scan0, bgra, 0, bgra.Length);
                        for (int i = 0; i < bgra.Length; i += 4)
                        {
                            rgba[i] = bgra[i + 2];
                            rgba[i + 1] = bgra[i + 1];
                            rgba[i + 2] = bgra[i];
                            rgba[i + 3] = bgra[i + 3];
                        }
                    }
                    finally
                    {
                        dst.UnlockBits(data);
                    }
                }
            }
            return EncodeRgbaToBc1(rgba);
        }
    }
}
