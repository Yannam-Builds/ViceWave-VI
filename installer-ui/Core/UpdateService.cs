using System;
using System.Diagnostics;
using System.IO;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace ViceWaveStudio.Core
{
    public sealed class UpdateInfo
    {
        public string TagName { get; set; }
        public string Version { get; set; }
        public string MsiUrl { get; set; }
        public string MsiFileName { get; set; }
        public string Sha256Url { get; set; }
        public string ReleaseUrl { get; set; }
    }

    public static class UpdateService
    {
        public static readonly string CurrentVersion = typeof(UpdateService).Assembly.GetName().Version.ToString(3);
        private const string RepoReleasesPrefix = "https://github.com/Yannam-Builds/spotify-radio-kerosene/releases/";
        private const string LatestReleaseApi = "https://api.github.com/repos/Yannam-Builds/spotify-radio-kerosene/releases/latest";

        static UpdateService()
        {
            if (ServicePointManager.SecurityProtocol != SecurityProtocolType.SystemDefault)
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
        }

        public static bool IsTrustedGitHubReleaseUrl(string url)
        {
            if (!Uri.TryCreate(url, UriKind.Absolute, out var u)) return false;
            return u.Scheme == Uri.UriSchemeHttps &&
                   string.Equals(u.Host, "github.com", StringComparison.OrdinalIgnoreCase) &&
                   u.AbsoluteUri.StartsWith(RepoReleasesPrefix, StringComparison.OrdinalIgnoreCase);
        }

        public static bool IsNewerVersion(string candidate, string current)
        {
            if (!TryParseSemver(candidate, out int cMaj, out int cMin, out int cPat)) return false;
            if (!TryParseSemver(current, out int curMaj, out int curMin, out int curPat)) return false;
            if (cMaj != curMaj) return cMaj > curMaj;
            if (cMin != curMin) return cMin > curMin;
            return cPat > curPat;
        }

        private static bool TryParseSemver(string raw, out int maj, out int min, out int pat)
        {
            maj = min = pat = 0;
            if (string.IsNullOrWhiteSpace(raw)) return false;
            var m = Regex.Match(raw.Trim(), @"^[vV]?(\d+)(?:\.(\d+))?(?:\.(\d+))?$");
            if (!m.Success) return false;
            maj = int.Parse(m.Groups[1].Value);
            if (m.Groups[2].Success) min = int.Parse(m.Groups[2].Value);
            if (m.Groups[3].Success) pat = int.Parse(m.Groups[3].Value);
            return true;
        }

        public static async Task<UpdateInfo> CheckLatestAsync()
        {
            using (var http = new HttpClient { Timeout = TimeSpan.FromSeconds(8) })
            {
                http.DefaultRequestHeaders.Add("User-Agent", $"ViceWaveStudio/{CurrentVersion}");
                http.DefaultRequestHeaders.Add("Accept", "application/vnd.github+json");
                var resp = await http.GetAsync(LatestReleaseApi).ConfigureAwait(false);
                if (!resp.IsSuccessStatusCode) return null;
                string json = await resp.Content.ReadAsStringAsync().ConfigureAwait(false);

                string tag = ExtractJsonString(json, "tag_name");
                if (string.IsNullOrWhiteSpace(tag) || !IsNewerVersion(tag, CurrentVersion))
                    return null;

                string htmlUrl = ExtractJsonString(json, "html_url");
                if (!IsTrustedGitHubReleaseUrl(htmlUrl))
                    htmlUrl = RepoReleasesPrefix + "latest";

                string msiUrl = null;
                string msiName = null;
                string shaUrl = null;
                foreach (Match match in Regex.Matches(json, "\"browser_download_url\"\\s*:\\s*\"([^\"]+)\""))
                {
                    string url = match.Groups[1].Value;
                    if (!IsTrustedGitHubReleaseUrl(url)) continue;
                    var u = new Uri(url);
                    string file = Path.GetFileName(u.AbsolutePath);
                    if (Regex.IsMatch(file, @"^[A-Za-z0-9._-]+\.msi$", RegexOptions.IgnoreCase) && msiUrl == null)
                    {
                        msiUrl = url;
                        msiName = file;
                    }
                    else if (string.Equals(file, "SHA256SUMS.txt", StringComparison.OrdinalIgnoreCase) && shaUrl == null)
                    {
                        shaUrl = url;
                    }
                }

                return new UpdateInfo
                {
                    TagName = tag,
                    Version = tag.TrimStart('v', 'V'),
                    MsiUrl = msiUrl,
                    MsiFileName = msiName,
                    Sha256Url = shaUrl,
                    ReleaseUrl = htmlUrl
                };
            }
        }

        public static async Task DownloadAndLaunchMsiAsync(UpdateInfo info, Action<string> onProgress)
        {
            if (info == null || string.IsNullOrEmpty(info.MsiUrl) || !IsTrustedGitHubReleaseUrl(info.MsiUrl))
                throw new InvalidOperationException("No trusted MSI installer asset found in the latest release.");
            if (string.IsNullOrEmpty(info.Sha256Url) || !IsTrustedGitHubReleaseUrl(info.Sha256Url))
                throw new InvalidOperationException(Strings.T("MsgUpdateHashMismatch"));

            string safeName = !string.IsNullOrWhiteSpace(info.MsiFileName) && Regex.IsMatch(info.MsiFileName, @"^[A-Za-z0-9._-]+\.msi$", RegexOptions.IgnoreCase)
                ? info.MsiFileName
                : "ViceWave-Setup.msi";

            string dir = Path.Combine(Path.GetTempPath(), "ViceWaveUpdate-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            Directory.CreateDirectory(dir);
            string msiPath = Path.Combine(dir, safeName);

            using (var http = new HttpClient { Timeout = TimeSpan.FromMinutes(3) })
            {
                http.DefaultRequestHeaders.Add("User-Agent", $"ViceWaveStudio/{CurrentVersion}");

                onProgress?.Invoke(Strings.F("MsgUpdateDownloading", info.TagName));
                using (var resp = await http.GetAsync(info.MsiUrl, HttpCompletionOption.ResponseHeadersRead).ConfigureAwait(false))
                {
                    resp.EnsureSuccessStatusCode();
                    using (var src = await resp.Content.ReadAsStreamAsync().ConfigureAwait(false))
                    using (var dst = File.Create(msiPath))
                    {
                        await src.CopyToAsync(dst).ConfigureAwait(false);
                    }
                }

                onProgress?.Invoke(Strings.T("MsgUpdateVerifying"));
                string sums = await http.GetStringAsync(info.Sha256Url).ConfigureAwait(false);
                string expected = FindExpectedHash(sums, safeName);
                if (string.IsNullOrEmpty(expected))
                {
                    try { File.Delete(msiPath); } catch { }
                    throw new InvalidOperationException(Strings.T("MsgUpdateHashMismatch"));
                }
                string actual = ComputeSha256(msiPath);
                if (!actual.Equals(expected, StringComparison.OrdinalIgnoreCase))
                {
                    try { File.Delete(msiPath); } catch { }
                    throw new InvalidOperationException(Strings.T("MsgUpdateHashMismatch"));
                }
            }

            onProgress?.Invoke(Strings.T("MsgUpdateLaunching"));
            string msiexec = Path.Combine(Environment.SystemDirectory, "msiexec.exe");
            Process.Start(new ProcessStartInfo(msiexec, $"/i \"{msiPath}\"")
            {
                UseShellExecute = false
            });
        }

        private static string ExtractJsonString(string json, string key)
        {
            var m = Regex.Match(json, $"\"{Regex.Escape(key)}\"\\s*:\\s*\"([^\"]+)\"");
            return m.Success ? m.Groups[1].Value : null;
        }

        private static string FindExpectedHash(string sumsText, string fileName)
        {
            if (string.IsNullOrWhiteSpace(sumsText) || string.IsNullOrWhiteSpace(fileName)) return null;
            foreach (string rawLine in sumsText.Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries))
            {
                var m = Regex.Match(rawLine.Trim(), @"^([0-9a-fA-F]{64})\s+\*?(.+?)\s*$");
                if (m.Success && string.Equals(m.Groups[2].Value.Trim(), fileName, StringComparison.OrdinalIgnoreCase))
                    return m.Groups[1].Value;
            }
            return null;
        }

        private static string ComputeSha256(string path)
        {
            using (var sha = SHA256.Create())
            using (var stream = File.OpenRead(path))
            {
                byte[] hash = sha.ComputeHash(stream);
                return BitConverter.ToString(hash).Replace("-", "");
            }
        }
    }
}
