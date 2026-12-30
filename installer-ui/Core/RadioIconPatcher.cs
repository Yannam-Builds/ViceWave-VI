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

        public static string ArchivePath(string gameFolder)
        {
            string At(string dir) => Path.Combine(dir, "data", "ttdb", "ui", "ttdb_ui.ttpf");
            string direct = At(gameFolder);
            // ValidateGameFolder can return game/bin even when data is beside bin.
            var dir = new DirectoryInfo(gameFolder);
            if (!File.Exists(direct) && string.Equals(dir.Name, "bin", StringComparison.OrdinalIgnoreCase) && dir.Parent != null)
            {
                string sibling = At(dir.Parent.FullName);
                if (File.Exists(sibling)) return sibling;
            }
            return direct;
        }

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

        // The file's index, and where to look a texture up in it.
        private sealed class Archive
        {
            public byte[] Table;
            public int Count;
            public long Size;
            public long Floor;
            public byte[] Records;
            public int Textures;
            public ulong Entry(int i) => BitConverter.ToUInt64(Table, i * 8);
            public uint[] Record(ulong hash)
            {
                for (int i = 0; i < Textures; i++)
                    if (BitConverter.ToUInt64(Records, Textures * 16 + i * 8) == hash)
                        return new[] { BitConverter.ToUInt32(Records, i * 16), BitConverter.ToUInt32(Records, i * 16 + 4), BitConverter.ToUInt32(Records, i * 16 + 8) };
                return null;
            }
        }

        private static Archive OpenArchive(FileStream fs)
        {
            byte[] header = ReadExact(fs, 0, 24);
            uint count = BitConverter.ToUInt32(header, 4) - 1;
            if (Encoding.ASCII.GetString(header, 0, 4) != "RDS5" || count < 2 || count > 100000)
                throw new InvalidDataException("Unsupported radio texture archive.");
            var archive = new Archive { Table = ReadExact(fs, 24, (int)(count * 8)), Count = (int)count, Size = fs.Length };
            long metadata = ((24L + archive.Table.Length + 255L) / 256L) * 256L;
            byte[] dictionary = ReadExact(fs, metadata, 16);
            uint textures = BitConverter.ToUInt32(dictionary, 8);
            if (Encoding.ASCII.GetString(dictionary, 0, 4) != "ETPF" || textures < 1 || textures > 100000)
                throw new InvalidDataException("Unsupported radio texture dictionary.");
            archive.Textures = (int)textures;
            archive.Records = ReadExact(fs, metadata + 16, (int)(textures * 24));
            archive.Floor = metadata + 16 + archive.Records.Length;
            if (Physical(archive.Entry(archive.Count - 1)) != archive.Size)
                throw new InvalidDataException("Unexpected archive length.");
            return archive;
        }

        // The piece of the file that holds this part of the textures' memory.
        private static LogoSlot SlotAt(FileStream fs, Archive archive, long offset, int bytes)
        {
            for (int i = 0; i < archive.Count - 1; i++)
            {
                ulong current = archive.Entry(i), next = archive.Entry(i + 1);
                if (Virtual(current) != offset || Virtual(next) != offset + bytes) continue;
                long start = Physical(current), end = Physical(next), length = end - start - (long)(current >> 52);
                if (((current >> 26) & 15UL) != 8 || start < archive.Floor || end > archive.Size || length <= 0 || length > 65536) return null;
                byte[] texture = ZlibInflate(ReadExact(fs, start, (int)length));
                return texture.Length != bytes ? null : new LogoSlot
                {
                    Table = archive.Table, Index = i, Start = start, End = end, Size = archive.Size, Texture = texture, Stored = length,
                    Raw = ReadExact(fs, start, (int)(end - start))
                };
            }
            return null;
        }

        private static LogoSlot FindLogo(FileStream fs)
        {
            var archive = OpenArchive(fs);
            uint[] record = archive.Record(StationHash);
            if (record != null && (record[0] != 0x103FC0FFu || record[1] != 0x01200238u))
                throw new InvalidDataException("WKTT does not have the expected 256x256 BC1 layout.");
            return (record == null ? null : SlotAt(fs, archive, (long)(record[2] & 0x1FFFFFu) * 4096L, TextureBytes))
                ?? throw new InvalidDataException("This game archive has no supported WKTT logo slot.");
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

        // ---- the station's own picture --------------------------------------------------------------------------------

        // Since 2.1 ViceWave has a station of its own and WKTT keeps its logo. The station shows a test picture of four stripes that
        // the game never uses, 256 x 256 with one mip, in two pieces. ViceHook or VISE puts the logo there in memory; where neither
        // can, the game draws what is in its file, so setup writes the logo there too. The same as installer-radio-icon.mjs.
        private const ulong SpareHash = 0xDDC56A09B8ED7C0EUL;
        private static readonly int[] SparePieces = { 8192, 32768 };
        private static string SpareFile(string gameFolder) => ArchivePath(gameFolder) + ".vicewave-original-station";

        private static LogoSlot[] FindSpare(FileStream fs)
        {
            var archive = OpenArchive(fs);
            uint[] record = archive.Record(SpareHash);
            if (record != null && record[0] == 0x103FC0FFu && record[1] == 0x02200239u)
            {
                long at = (long)(record[2] & 0x1FFFFFu) * 4096L;
                LogoSlot first = SlotAt(fs, archive, at, SparePieces[0]), last = SlotAt(fs, archive, at + SparePieces[0], SparePieces[1]);
                if (first != null && last != null && last.Index == first.Index + 1) return new[] { first, last };
            }
            throw new InvalidDataException("This game file has no picture to spare for the station.");
        }
        private static LogoSlot[] SpareIn(string file)
        {
            using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.Read)) return FindSpare(fs);
        }

        // Packed without making it smaller, so the pieces always take the same room: ViceWave looks for them there (station_icon.cpp).
        private static LogoSlot Store(byte[] bytes)
        {
            uint a = 1, b = 0;
            foreach (byte value in bytes) { a = (a + value) % 65521u; b = (b + a) % 65521u; }
            int stored = bytes.Length + 11, size = bytes.Length;
            byte[] raw = new byte[(stored + 255) / 256 * 256];
            new byte[] { 0x78, 0x01, 0x01, (byte)size, (byte)(size >> 8), (byte)~size, (byte)(~size >> 8) }.CopyTo(raw, 0);
            bytes.CopyTo(raw, 7);
            new[] { (byte)(b >> 8), (byte)b, (byte)(a >> 8), (byte)a }.CopyTo(raw, 7 + size);
            return new LogoSlot { Raw = raw, Stored = stored, Texture = bytes };
        }

        // The picture (as EncodeRgbaToBc1 makes it) and the same at half the size, in the order the test picture has.
        private static byte[][] StationPieces(byte[] icon)
        {
            byte[] blocks = new byte[TextureBytes], rgba = new byte[256 * 256 * 4], half = new byte[128 * 128 * 4];
            for (int by = 0; by < 64; by++)
                for (int bx = 0; bx < 64; bx++)
                    Buffer.BlockCopy(icon, BlockIndex(bx, by) * 8, blocks, (by * 64 + bx) * 8, 8);
            DecodeBlocks(blocks, 0, 256, rgba);
            for (int y = 0; y < 128; y++)
                for (int x = 0; x < 128; x++)
                {
                    // Clear pixels have no color of their own: only the solid ones count.
                    int[] at = new[] { 0, 4, 1024, 1028 }.Select(d => (y * 512 + x * 2) * 4 + d).Where(i => rgba[i + 3] != 0).ToArray();
                    if (at.Length < 2) continue;
                    for (int k = 0; k < 3; k++) half[(y * 128 + x) * 4 + k] = (byte)((at.Sum(i => rgba[i + k]) + at.Length / 2) / at.Length);
                    half[(y * 128 + x) * 4 + 3] = 255;
                }
            byte[] whole = blocks.Concat(EncodeBlocks(half, 128)).ToArray(), layout = Convert.FromBase64String(SpareLayout.Base64), woven = new byte[whole.Length];
            for (int i = 0; i < layout.Length / 2; i++) Buffer.BlockCopy(whole, BitConverter.ToUInt16(layout, i * 2) * 8, woven, i * 8, 8);
            return new[] { woven.Take(SparePieces[0]).ToArray(), woven.Skip(SparePieces[0]).ToArray() };
        }

        private static void DecodeBlocks(byte[] icon, int start, int side, byte[] rgba)
        {
            double[] pr = new double[4], pg = new double[4], pb = new double[4];
            for (int by = 0; by < side / 4; by++)
                for (int bx = 0; bx < side / 4; bx++)
                {
                    int from = start + (by * (side / 4) + bx) * 8;
                    ushort c0 = BitConverter.ToUInt16(icon, from), c1 = BitConverter.ToUInt16(icon, from + 2);
                    uint picks = BitConverter.ToUInt32(icon, from + 4);
                    Unpack565(c0, out pr[0], out pg[0], out pb[0]);
                    Unpack565(c1, out pr[1], out pg[1], out pb[1]);
                    double near = c0 > c1 ? 2 : 1, all = c0 > c1 ? 3 : 2;
                    pr[2] = (near * pr[0] + pr[1]) / all; pg[2] = (near * pg[0] + pg[1]) / all; pb[2] = (near * pb[0] + pb[1]) / all;
                    pr[3] = (pr[0] + 2 * pr[1]) / 3; pg[3] = (pg[0] + 2 * pg[1]) / 3; pb[3] = (pb[0] + 2 * pb[1]) / 3;
                    for (int i = 0; i < 16; i++)
                    {
                        int pick = (int)(picks >> (2 * i) & 3);
                        if (pick == 3 && c0 <= c1) continue;
                        int to = ((by * 4 + i / 4) * side + bx * 4 + i % 4) * 4;
                        rgba[to] = (byte)Math.Floor(pr[pick] + 0.5); rgba[to + 1] = (byte)Math.Floor(pg[pick] + 0.5);
                        rgba[to + 2] = (byte)Math.Floor(pb[pick] + 0.5); rgba[to + 3] = 255;
                    }
                }
        }

        public static (BitmapSource Large, BitmapSource Small, bool Matches) InspectArtwork(string gameFolder, byte[] intended)
        {
            var slots = SpareIn(ArchivePath(gameFolder));
            var expected = StationPieces(intended);
            var packed = slots.SelectMany(s => s.Texture).ToArray();
            var layout = Convert.FromBase64String(SpareLayout.Base64);
            var blocks = new byte[40960];
            if (packed.Length != blocks.Length) throw new InvalidDataException("Unexpected station texture size.");
            for (int i = 0; i < layout.Length / 2; ++i)
                Buffer.BlockCopy(packed, i * 8, blocks, BitConverter.ToUInt16(layout, i * 2) * 8, 8);
            BitmapSource Preview(int side, int start)
            {
                var pixels = new byte[side * side * 4];
                DecodeBlocks(blocks, start, side, pixels);
                for (int i = 0; i < pixels.Length; i += 4) {
                    byte r = pixels[i]; pixels[i] = pixels[i + 2]; pixels[i + 2] = r;
                }
                var image = BitmapSource.Create(side, side, 96, 96, PixelFormats.Bgra32, null, pixels, side * 4);
                image.Freeze();
                return image;
            }
            return (Preview(256, 0), Preview(128, TextureBytes),
                slots.Zip(expected, (slot, bytes) => slot.Texture.SequenceEqual(bytes)).All(ok => ok));
        }

        public static string StationPictureStatus(string gameFolder)
        {
            if (string.IsNullOrWhiteSpace(gameFolder)) return "no game folder selected";
            string archive = ArchivePath(gameFolder);
            if (!File.Exists(archive)) return "texture archive missing";
            var slots = SpareIn(archive);
            if (slots.All(slot => slot.Raw.Length == 256))
                return "compact slot (normally test stripes). If visible, apply station artwork and restart.";
            return slots.Select((slot, n) => slot.Stored == SparePieces[n] + 11).All(ok => ok)
                ? "both setup-sized pieces present" : "unrecognized station artwork layout";
        }

        private static void WriteSpare(string archive, LogoSlot[] next)
        {
            string staging = archive + ".spotify-radio.installing", old = archive + ".vicewave-old";
            bool staged = false;
            if (File.Exists(old)) throw new IOException("An earlier station backup still exists: " + old);
            try
            {
                using (var source = new FileStream(archive, FileMode.Open, FileAccess.Read, FileShare.Read))
                {
                    var now = FindSpare(source);
                    byte[] table = now[0].Table, packed = next[0].Raw.Concat(next[1].Raw).ToArray();
                    void Set(int i, ulong value) => Buffer.BlockCopy(BitConverter.GetBytes(value), 0, table, i * 8, 8);
                    ulong Moved(ulong value, long to)
                    {
                        if (to < 0 || to % 256 != 0 || (ulong)(to / 256) > OffsetMask) throw new InvalidDataException("Radio texture archive offset out of 26-bit bounds.");
                        return (value & ~OffsetMask) | (ulong)(to / 256);
                    }
                    for (int n = 0; n < 2; n++)
                        Set(now[n].Index, ((ulong)(next[n].Raw.Length - next[n].Stored) << 52) | (BitConverter.ToUInt64(table, now[n].Index * 8) & ((1UL << 52) - 1)));
                    long start = now[0].Start, end = now[1].End, delta = packed.Length - (end - start);
                    for (int j = now[1].Index + 1; j < table.Length / 8; j++)
                    {
                        ulong value = BitConverter.ToUInt64(table, j * 8);
                        Set(j, Moved(value, Physical(value) + delta));
                    }
                    Set(now[1].Index, Moved(BitConverter.ToUInt64(table, now[1].Index * 8), start + next[0].Raw.Length));
                    using (var dest = new FileStream(staging, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None))
                    {
                        staged = true;
                        CopyRange(source, dest, 0, start);
                        dest.Seek(24, SeekOrigin.Begin);
                        dest.Write(table, 0, table.Length);
                        dest.Seek(start, SeekOrigin.Begin);
                        dest.Write(packed, 0, packed.Length);
                        CopyRange(source, dest, end, now[0].Size);
                        dest.Flush(true);
                    }
                }
                void Verify(string file)
                {
                    SlotIn(file);
                    if (!SpareIn(file).Zip(next, (slot, piece) => slot.Texture.SequenceEqual(piece.Texture)).All(same => same))
                        throw new InvalidDataException("Station artwork failed readback verification.");
                }
                Verify(staging);
                File.Move(archive, old);
                try
                {
                    File.Move(staging, archive);
                    try { Verify(archive); }
                    catch { File.Move(archive, staging); throw; }
                }
                catch
                {
                    if (!File.Exists(archive)) File.Move(old, archive);
                    throw;
                }
                try { File.Delete(old); } catch { }
            }
            finally
            {
                if (staged && File.Exists(staging)) { try { File.Delete(staging); } catch { } }
            }
        }

        // The logo into the test picture. What was there is kept first. False: it is there already.
        public static bool PlaceStationPicture(string gameFolder, byte[] bc1)
        {
            if (bc1 == null || bc1.Length != TextureBytes) throw new ArgumentException("The icon must be a 256x256 BC1 texture.");
            var next = StationPieces(bc1).Select(Store).ToArray();
            var now = SpareIn(ArchivePath(gameFolder));
            if (now[0].Texture.SequenceEqual(next[0].Texture) && now[1].Texture.SequenceEqual(next[1].Texture)) return false;
            if (now.All(slot => slot.Raw.Length == 256)) File.WriteAllBytes(SpareFile(gameFolder), now[0].Raw.Concat(now[1].Raw).ToArray());
            else if (!File.Exists(SpareFile(gameFolder))) throw new InvalidDataException("Another mod uses the station's picture.");
            WriteSpare(ArchivePath(gameFolder), next);
            return true;
        }

        // How much of the piece is the packed texture: the last byte that isn't room. Its checksum may end in zeros, so up to three more.
        private static LogoSlot KeptPiece(byte[] raw, int bytes)
        {
            byte[] texture = ZlibInflate(raw);
            if (texture.Length != bytes) throw new InvalidDataException("The kept station picture is damaged.");
            uint a = 1, b = 0;
            foreach (byte value in texture) { a = (a + value) % 65521u; b = (b + a) % 65521u; }
            byte[] sum = { (byte)(b >> 8), (byte)b, (byte)(a >> 8), (byte)a };
            for (int at = raw.Length - 4; at > 2; at--)
                if (sum.SequenceEqual(raw.Skip(at).Take(4))) return new LogoSlot { Raw = raw, Stored = at + 4, Texture = texture };
            throw new InvalidDataException("The kept station picture is damaged.");
        }

        public static bool RestoreStationPicture(string gameFolder)
        {
            string archive = ArchivePath(gameFolder), kept = SpareFile(gameFolder);
            if (!File.Exists(archive) || !File.Exists(kept)) return false;
            byte[] raw = File.ReadAllBytes(kept);
            if (raw.Length != 512) throw new InvalidDataException("The kept station picture is damaged.");
            var pieces = new[] { KeptPiece(raw.Take(256).ToArray(), SparePieces[0]), KeptPiece(raw.Skip(256).ToArray(), SparePieces[1]) };
            var now = SpareIn(archive);
            if (!now[0].Texture.SequenceEqual(pieces[0].Texture) || !now[1].Texture.SequenceEqual(pieces[1].Texture)) WriteSpare(archive, pieces);
            File.Delete(kept);
            return true;
        }

        // WKTT's own logo back where an older setup wrote over it, and ViceWave's where its own station shows it.
        // False: no copy of WKTT's own is left, so it stays as it is.
        public static bool PlaceIcons(string gameFolder, byte[] bc1)
        {
            string archive = ArchivePath(gameFolder);
            if (!IsStock(SlotIn(archive))) RestoreRadioIcon(gameFolder);
            bool own = IsStock(SlotIn(archive));
            if (own)
            {
                DropIconCopies(gameFolder);
                try { File.Delete(OriginalFile(gameFolder)); } catch { }
            }
            PlaceStationPicture(gameFolder, bc1);
            return own;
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
            if (rgba == null || rgba.Length != 256 * 256 * 4)
                throw new ArgumentException("Expected 256x256 RGBA pixel data.");
            byte[] blocks = EncodeBlocks(rgba, 256), bc1 = new byte[TextureBytes];
            for (int y = 0; y < 64; y++)
                for (int x = 0; x < 64; x++) Buffer.BlockCopy(blocks, (y * 64 + x) * 8, bc1, BlockIndex(x, y) * 8, 8);
            return bc1;
        }

        // The 4 x 4 blocks of a square picture, row by row.
        private static byte[] EncodeBlocks(byte[] rgba, int side)
        {
            byte[] bc1 = new byte[side * side / 2];
            double[] pr = new double[4], pg = new double[4], pb = new double[4];

            for (int y = 0; y < side; y += 4)
            {
                for (int x = 0; x < side; x += 4)
                {
                    int offset = (y / 4 * (side / 4) + x / 4) * 8;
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
            if (!fi.Exists || fi.Length <= 0 || fi.Length > 5 * 1024 * 1024)
                throw new InvalidDataException("The logo must be a PNG of 5 MB or smaller.");

            // Thread-safe System.Drawing decode + center-crop resize (works on MTA Task.Run threads without STA crash).
            byte[] rgba = new byte[256 * 256 * 4];
            using (var rawImg = System.Drawing.Image.FromFile(imagePath))
            {
                if (!rawImg.RawFormat.Equals(System.Drawing.Imaging.ImageFormat.Png)) throw new InvalidDataException("The logo must be a PNG.");
                if (rawImg.Width != rawImg.Height || rawImg.Width < 256 || rawImg.Width > 2048)
                    throw new InvalidDataException("The logo must be square, 256 x 256 to 2048 x 2048 pixels.");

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
