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

    // ViceHook and Kerosene from their own GitHub releases, and nowhere else: the newest one, checked against the SHA-256
    // GitHub lists for it. When GitHub can't be asked, the version ViceWave was tested with, whose SHA-256 is below.
    public static class OfficialReleases
    {
        public const string NeededViceHook = "0.29.2";
        public const string NeededKerosene = "0.14.5-alpha";
        public const string ViceHook = "vicehook", Loader = "loader", KeroseneLarp = "larp", KeroseneOther = "victory-darner";

        private static readonly Dictionary<string, string> Tested = new Dictionary<string, string>
        {
            [ViceHook] = "b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56",
            [Loader] = "7e34e53047e9b10548a04ed6bd7e41703572ba1be6b72ec93abf4ab92b4474c2",
            [KeroseneLarp] = "499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea",
            [KeroseneOther] = "ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961",
        };

        private static bool IsHook(string part) => part == ViceHook || part == Loader;
        private static string Repository(string part) => IsHook(part) ? "0x000NULL/vicehook" : "ACDevkit/Kerosene";
        private static string Needed(string part) => IsHook(part) ? NeededViceHook : NeededKerosene;
        private static string FileName(string part, string version) =>
            part == ViceHook ? $"ViceHook-{version}-windows-x64.zip" : part == Loader ? $"ViceHook-loader-{version}-x64.zip" : $"Kerosene-{version}-{part}.zip";

        public static bool OlderThan(string version, string than)
        {
            var a = Regex.Match(version ?? "", @"^v?(\d+)\.(\d+)\.(\d+)", RegexOptions.IgnoreCase);
            var b = Regex.Match(than ?? "", @"^v?(\d+)\.(\d+)\.(\d+)", RegexOptions.IgnoreCase);
            if (!a.Success || !b.Success) return false;
            for (int i = 1; i <= 3; i++)
            {
                int x = int.Parse(a.Groups[i].Value), y = int.Parse(b.Groups[i].Value);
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
            var tag = Regex.Match(Text(release, "tag_name"), @"^v?(\d+\.\d+\.\d+(?:-[0-9a-z.]+)?)$", RegexOptions.IgnoreCase);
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
            return new OfficialFile { Version = version, Sha256 = Tested[part], Url = $"https://github.com/{Repository(part)}/releases/download/v{version}/{FileName(part, version)}" };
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
                using (var http = Client(TimeSpan.FromMinutes(5)))
                using (var response = await http.GetAsync(source.Url, HttpCompletionOption.ResponseHeadersRead).ConfigureAwait(false))
                {
                    response.EnsureSuccessStatusCode();
                    using (var from = await response.Content.ReadAsStreamAsync().ConfigureAwait(false))
                    using (var to = File.Create(zip)) await from.CopyToAsync(to).ConfigureAwait(false);
                }
                using (var sha = SHA256.Create())
                using (var file = File.OpenRead(zip))
                    if (!string.Equals(BitConverter.ToString(sha.ComputeHash(file)).Replace("-", ""), source.Sha256, StringComparison.OrdinalIgnoreCase))
                        throw new InvalidOperationException(Strings.T("MsgDownloadHash"));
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

        // The newest ViceHook.dll into the mods folder. program: the folder of a larp.exe that needs ViceHook's small loader beside it.
        public static async Task<string> InstallViceHookAsync(string targetDir, string program, Action<string> onProgress)
        {
            string backup = BackupFolder(targetDir);
            string version = await WithPackageAsync(ViceHook, onProgress, folder =>
            {
                string dll = Path.Combine(folder, "bin", "ViceHook.dll");
                ViceHookVersion(dll, out bool official);
                if (!official) throw new InvalidDataException("The ViceHook release did not hold ViceHook.dll.");
                ReplaceFile(dll, Path.Combine(targetDir, "ViceHook.dll"), backup);
            }).ConfigureAwait(false);
            string loader = program == null ? null : Path.Combine(program, "xinput1_4.dll");
            if (loader != null && !File.Exists(loader))
                await WithPackageAsync(Loader, onProgress, folder => ReplaceFile(Path.Combine(folder, "xinput1_4.dll"), loader, backup)).ConfigureAwait(false);
            return version;
        }
    }
}
