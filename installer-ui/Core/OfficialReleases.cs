using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

namespace ViceWaveStudio.Core
{
    public sealed class OfficialFile
    {
        public string Version { get; set; }
        public string Url { get; set; }
        public string Sha256 { get; set; }
    }

    public sealed class OfficialRelease
    {
        public string Version { get; set; }
        public Dictionary<string, OfficialFile> Files { get; } = new Dictionary<string, OfficialFile>(StringComparer.OrdinalIgnoreCase);
    }

    // One of the programs YouTube imports need. Sizes are in MB.
    public sealed class ImportTool
    {
        public string Part { get; set; }
        public string Name { get; set; }
        public string Exe { get; set; }
        public int Download { get; set; }
        public int Disk { get; set; }
    }

    // ViceHook, Kerosene and the YouTube tools from their own GitHub releases, and nowhere else: the newest one, checked against the SHA-256
    // GitHub lists for it. When GitHub can't be asked, the version ViceWave was tested with, whose SHA-256 is below.
    public static class OfficialReleases
    {
        public const string NeededViceHook = "0.29.2";
        public const string NeededKerosene = "0.14.5-alpha";
        public const string ViceHook = "vicehook", Loader = "loader", KeroseneLarp = "larp", KeroseneOther = "victory-darner";
        public const string YtDlp = "yt-dlp", Ffmpeg = "ffmpeg", QuickJs = "quickjs";

        private static readonly Dictionary<string, string> Tested = new Dictionary<string, string>
        {
            [ViceHook] = "b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56",
            [Loader] = "7e34e53047e9b10548a04ed6bd7e41703572ba1be6b72ec93abf4ab92b4474c2",
            [KeroseneLarp] = "499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea",
            [KeroseneOther] = "ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961",
            [YtDlp] = "4ecf269cf8d492df9a1e5c8b52658a2b531bb18cb7739045229707fa3d8c76b6",
            [Ffmpeg] = "b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd",
            [QuickJs] = "ff03398d74ea6e6bd3a8e58058f7003225abcac229d7d57775b7aaae812a49c7",
        };

        private static bool IsHook(string part) => part == ViceHook || part == Loader;
        private static string Repository(string part) => IsHook(part) ? "0x000NULL/vicehook" : part == YtDlp ? "yt-dlp/yt-dlp" :
            part == Ffmpeg ? "GyanD/codexffmpeg" : part == QuickJs ? "quickjs-ng/quickjs" : "ACDevkit/Kerosene";
        private static string Needed(string part) => IsHook(part) ? NeededViceHook : part == YtDlp ? "2026.12.12" :
            part == Ffmpeg ? "9.1" : part == QuickJs ? "0.18.0" : NeededKerosene;
        private static string FileName(string part, string version) =>
            part == ViceHook ? $"ViceHook-{version}-windows-x64.zip" : part == Loader ? $"ViceHook-loader-{version}-x64.zip" :
            part == YtDlp ? "yt-dlp.exe" : part == Ffmpeg ? $"ffmpeg-{version}-essentials_build.zip" : part == QuickJs ? "qjs-windows-x86_64.exe" :
            $"Kerosene-{version}-{part}.zip";
        private static string Tag(string part, string version) => part == YtDlp || part == Ffmpeg ? version : "v" + version;

        public static bool OlderThan(string version, string than)
        {
            var a = Regex.Match(version ?? "", @"^v?(\d+)\.(\d+)(?:\.(\d+))?", RegexOptions.IgnoreCase);
            var b = Regex.Match(than ?? "", @"^v?(\d+)\.(\d+)(?:\.(\d+))?", RegexOptions.IgnoreCase);
            if (!a.Success || !b.Success) return false;
            for (int i = 1; i <= 3; i++)
            {
                int x = a.Groups[i].Success ? int.Parse(a.Groups[i].Value) : 0, y = b.Groups[i].Success ? int.Parse(b.Groups[i].Value) : 0;
                if (x != y) return x < y;
            }
            return false;
        }

        // Null when it isn't usable: a draft, a test version, or an error message in its place.
        public static OfficialRelease Read(string repository, string json)
        {
            if (!(new JavaScriptSerializer { MaxJsonLength = 8 * 1024 * 1024 }.DeserializeObject(json) is IDictionary<string, object> release)) return null;
            string Text(IDictionary<string, object> from, string key) => from.TryGetValue(key, out object v) ? v as string ?? "" : "";
            bool Flag(string key) => release.TryGetValue(key, out object v) && v is bool on && on;
            var tag = Regex.Match(Text(release, "tag_name"), @"^v?(\d+\.\d+(?:\.\d+){0,2}(?:-[0-9a-z.]+)?)$", RegexOptions.IgnoreCase);
            if (!tag.Success || Flag("draft") || Flag("prerelease")) return null;
            var result = new OfficialRelease { Version = tag.Groups[1].Value };
            string from = $"https://github.com/{repository}/releases/download/";
            if (release.TryGetValue("assets", out object list) && list is IEnumerable assets)
            {
                foreach (object item in assets)
                {
                    if (!(item is IDictionary<string, object> asset)) continue;
                    var sum = Regex.Match(Text(asset, "digest"), @"^sha256:([0-9a-f]{64})$", RegexOptions.IgnoreCase);
                    string url = Text(asset, "browser_download_url"), name = Text(asset, "name");
                    if (!sum.Success || name == "" || !url.StartsWith(from, StringComparison.OrdinalIgnoreCase) || Regex.IsMatch(url, @"[?#\\]|\.\.")) continue;
                    result.Files[name] = new OfficialFile { Version = result.Version, Url = url, Sha256 = sum.Groups[1].Value.ToLowerInvariant() };
                }
            }
            return result;
        }

        private static readonly Dictionary<string, OfficialRelease> Asked = new Dictionary<string, OfficialRelease>();

        private static HttpClient Client(TimeSpan timeout)
        {
            if (ServicePointManager.SecurityProtocol != SecurityProtocolType.SystemDefault)
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            var http = new HttpClient { Timeout = timeout };
            http.DefaultRequestHeaders.UserAgent.ParseAdd($"ViceWaveSetup/{UpdateService.CurrentVersion}");
            return http;
        }

        // The newest release, asked once a run; null when GitHub can't be reached.
        public static async Task<OfficialRelease> NewestAsync(string part)
        {
            string repository = Repository(part);
            lock (Asked) if (Asked.TryGetValue(repository, out var known) && known != null) return known;
            OfficialRelease release = null;
            try
            {
                using (var http = Client(TimeSpan.FromSeconds(8)))
                {
                    http.DefaultRequestHeaders.Add("Accept", "application/vnd.github+json");
                    release = Read(repository, await http.GetStringAsync($"https://api.github.com/repos/{repository}/releases/latest").ConfigureAwait(false));
                }
            }
            catch { }
            lock (Asked) Asked[repository] = release;
            return release;
        }

        public static async Task<OfficialFile> SourceAsync(string part)
        {
            var release = await NewestAsync(part).ConfigureAwait(false);
            if (release != null && !OlderThan(release.Version, Needed(part)) && release.Files.TryGetValue(FileName(part, release.Version), out var file)) return file;
            string version = Needed(part);
            return new OfficialFile { Version = version, Sha256 = Tested[part], Url = $"https://github.com/{Repository(part)}/releases/download/{Tag(part, version)}/{FileName(part, version)}" };
        }

        // progress: MB so far.
        private static async Task DownloadAsync(OfficialFile source, string file, Action<int> progress)
        {
            using (var http = Client(TimeSpan.FromMinutes(15)))
            using (var response = await http.GetAsync(source.Url, HttpCompletionOption.ResponseHeadersRead).ConfigureAwait(false))
            {
                response.EnsureSuccessStatusCode();
                using (var from = await response.Content.ReadAsStreamAsync().ConfigureAwait(false))
                using (var to = File.Create(file))
                {
                    var buffer = new byte[1 << 17];
                    long all = 0, told = 0;
                    for (int n; (n = await from.ReadAsync(buffer, 0, buffer.Length).ConfigureAwait(false)) > 0;)
                    {
                        await to.WriteAsync(buffer, 0, n).ConfigureAwait(false);
                        all += n;
                        if (all - told >= 2 << 20) { told = all; progress?.Invoke((int)(all >> 20)); }
                    }
                }
            }
            using (var sha = SHA256.Create())
            using (var read = File.OpenRead(file))
                if (!string.Equals(BitConverter.ToString(sha.ComputeHash(read)).Replace("-", ""), source.Sha256, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidOperationException(Strings.T("MsgDownloadHash"));
        }

        // ---- the YouTube tools, all in <build>\ViceWaveTools and nowhere else ----

        public static readonly ImportTool[] ImportTools =
        {
            new ImportTool { Part = YtDlp, Name = "yt-dlp", Exe = "yt-dlp.exe", Download = 23, Disk = 23 },
            new ImportTool { Part = Ffmpeg, Name = "FFmpeg", Exe = "ffmpeg.exe", Download = 114, Disk = 106 },
            new ImportTool { Part = QuickJs, Name = "QuickJS", Exe = "qjs.exe", Download = 2, Disk = 2 },
        };

        public static string ToolsFolder(string targetDir)
        {
            string target = RunnerDiscovery.TrimDir(Path.GetFullPath(targetDir));
            return Path.Combine(Path.GetDirectoryName(target) ?? target, "ViceWaveTools");
        }

        public static List<ImportTool> MissingTools(string targetDir)
        {
            string folder = ToolsFolder(targetDir);
            return new List<ImportTool>(Array.FindAll(ImportTools, tool => !File.Exists(Path.Combine(folder, tool.Exe))));
        }

        // MB to download, to keep, and to have free while it runs (the ZIP and what comes out of it are both there for a moment).
        public static void Space(List<ImportTool> tools, out int download, out int disk, out int free)
        {
            download = disk = 0;
            foreach (var tool in tools) { download += tool.Download; disk += tool.Disk; }
            free = download + disk + 20;
        }

        // A newer yt-dlp than the one here, or null: YouTube changes often, and an old one stops working.
        public static async Task<string> NewerDownloaderAsync(string targetDir)
        {
            string exe = Path.Combine(ToolsFolder(targetDir), "yt-dlp.exe");
            if (!File.Exists(exe)) return null;
            string has = FileVersionInfo.GetVersionInfo(exe).FileVersion;
            var latest = await NewestAsync(YtDlp).ConfigureAwait(false);
            return latest != null && OlderThan(has, latest.Version) ? latest.Version : null;
        }

        public static async Task InstallToolsAsync(string targetDir, List<ImportTool> tools, Action<string> onProgress)
        {
            string folder = ToolsFolder(targetDir);
            Directory.CreateDirectory(folder);
            Space(tools, out _, out _, out int free);
            try
            {
                long left = new DriveInfo(Path.GetPathRoot(folder)).AvailableFreeSpace >> 20;
                if (left < free) throw new InvalidOperationException(Strings.F("ErrToolSpace", free, left));
            }
            catch (ArgumentException) { }   // a network folder: no drive to ask
            string work = Path.Combine(folder, "download-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            Directory.CreateDirectory(work);
            try
            {
                foreach (var tool in tools)
                {
                    var source = await SourceAsync(tool.Part).ConfigureAwait(false);
                    onProgress?.Invoke(Strings.F("MsgToolDownloading", tool.Name, 0, tool.Download));
                    string got = Path.Combine(work, tool.Part + ".part"), exe = got, target = Path.Combine(folder, tool.Exe);
                    await DownloadAsync(source, got, mb => onProgress?.Invoke(Strings.F("MsgToolDownloading", tool.Name, mb, tool.Download))).ConfigureAwait(false);
                    if (source.Url.EndsWith(".zip", StringComparison.OrdinalIgnoreCase))
                    {
                        exe = Path.Combine(work, tool.Exe);
                        using (var zip = ZipFile.OpenRead(got))
                        {
                            ZipArchiveEntry entry = null;
                            foreach (var e in zip.Entries) if (string.Equals(e.Name, tool.Exe, StringComparison.OrdinalIgnoreCase)) { entry = e; break; }
                            if (entry == null) throw new InvalidDataException(tool.Exe + " is not in " + source.Url);
                            entry.ExtractToFile(exe);
                        }
                        File.Delete(got);
                    }
                    try
                    {
                        if (File.Exists(target)) File.Replace(exe, target, null, true);
                        else File.Move(exe, target);
                    }
                    catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException)
                    {
                        throw new IOException(Strings.F("ErrToolInUse", tool.Exe), ex);
                    }
                }
            }
            finally { try { Directory.Delete(work, true); } catch { } }
        }

        // Downloads, checks and unpacks it into a folder of its own, hands that to `use`, and deletes it after.
        public static async Task<string> WithPackageAsync(string part, Action<string> onProgress, Action<string> use)
        {
            var source = await SourceAsync(part).ConfigureAwait(false);
            string work = Path.Combine(Path.GetTempPath(), "ViceWave-setup-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            Directory.CreateDirectory(work);
            try
            {
                string zip = Path.Combine(work, "package.zip"), unpacked = Path.Combine(work, "package");
                onProgress?.Invoke(Strings.F("MsgDownloading", (IsHook(part) ? "ViceHook " : "Kerosene ") + source.Version));
                await DownloadAsync(source, zip, null).ConfigureAwait(false);
                ZipFile.ExtractToDirectory(zip, unpacked);
                use(unpacked);
                return source.Version;
            }
            finally { try { Directory.Delete(work, true); } catch { } }
        }

        // The version in a DLL's file details, and whether it is ViceHook itself (VISE has a ViceHook.dll of its own).
        public static string ViceHookVersion(string dll, out bool official)
        {
            official = false;
            try
            {
                var details = FileVersionInfo.GetVersionInfo(dll);
                var version = Regex.Match(details.FileVersion ?? "", @"^\d+\.\d+\.\d+");
                official = version.Success && Regex.IsMatch(details.FileDescription ?? "", @"^ViceHook\b");
                return version.Success ? version.Value : null;
            }
            catch { return null; }
        }

        // Kerosene brings the ViceHook it was made with, which can be older than the one that is there. The newer one stays.
        public static async Task<T> KeepNewerViceHookAsync<T>(string targetDir, Func<Task<T>> work)
        {
            string dll = Path.Combine(targetDir, "ViceHook.dll"), had = ViceHookVersion(dll, out bool official);
            byte[] bytes = had != null && official ? File.ReadAllBytes(dll) : null;
            T result = await work().ConfigureAwait(false);
            if (bytes != null && OlderThan(ViceHookVersion(dll, out _), had))
            {
                string held = Path.Combine(Path.GetTempPath(), "ViceWave-setup-" + Guid.NewGuid().ToString("N").Substring(0, 8) + ".dll");
                try { File.WriteAllBytes(held, bytes); ReplaceFile(held, dll, BackupFolder(targetDir)); }
                finally { try { File.Delete(held); } catch { } }
            }
            return result;
        }

        public static string BackupFolder(string targetDir)
        {
            string target = RunnerDiscovery.TrimDir(targetDir);
            return Path.Combine(Path.GetDirectoryName(target) ?? target, "_backup", "vicewave-setup-" + DateTime.UtcNow.ToString("yyyyMMdd-HHmmss"));
        }

        // Puts `source` in place of `target`; what was there goes to the backup folder first.
        public static void ReplaceFile(string source, string target, string backup)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(target));
            string staged = target + ".installing";
            File.Copy(source, staged, true);
            try
            {
                if (File.Exists(target))
                {
                    if ((File.GetAttributes(target) & FileAttributes.ReparsePoint) != 0)
                        throw new IOException("This is a link, not a file, so setup leaves it alone: " + target);
                    Directory.CreateDirectory(backup);
                    string kept = Path.Combine(backup, Path.GetFileName(target));
                    if (File.Exists(kept)) File.Replace(staged, target, null, true);
                    else File.Replace(staged, target, kept, true);
                }
                else File.Move(staged, target);
            }
            finally { if (File.Exists(staged)) { try { File.Delete(staged); } catch { } } }
        }

        public static async Task<string> InstallViceHookAsync(string targetDir, string program, Action<string> onProgress)
        {
            if (RunnerDiscovery.IsViseFolder(targetDir) || RunnerDiscovery.HasVise(targetDir))
                throw new InvalidOperationException(RunnerDiscovery.ProtectedHook);
            await EnsureLoaderAsync(program, onProgress).ConfigureAwait(false);
            string backup = BackupFolder(targetDir);
            return await WithPackageAsync(ViceHook, onProgress, folder =>
            {
                string dll = Path.Combine(folder, "bin", "ViceHook.dll");
                ViceHookVersion(dll, out bool official);
                if (!official) throw new InvalidDataException("The ViceHook release did not hold ViceHook.dll.");
                ReplaceFile(dll, Path.Combine(targetDir, "ViceHook.dll"), backup);
            }).ConfigureAwait(false);
        }

        internal static async Task EnsureLoaderAsync(string program, Action<string> onProgress)
        {
            if (program == null) return;
            string loader = Path.Combine(program, "xinput1_4.dll");
            string issue = RunnerDiscovery.LoaderIssue(program);
            if (issue == null) return;
            if (File.Exists(loader) || File.Exists(loader + ".off") || RunnerDiscovery.HasVise(program))
                throw new InvalidOperationException(issue);
            try
            {
                await WithPackageAsync(Loader, onProgress, folder =>
                {
                    string source = Path.Combine(folder, "xinput1_4.dll");
                    if (!RunnerDiscovery.IsValidPe64(source, true)) throw new InvalidDataException(issue);
                    File.Copy(source, loader);
                }).ConfigureAwait(false);
            }
            catch (Exception ex) { throw new IOException(issue, ex); }
            string after = RunnerDiscovery.LoaderIssue(program);
            if (after != null) throw new InvalidOperationException(after);
        }
    }
}
