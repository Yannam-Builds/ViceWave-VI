using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

namespace ViceWaveStudio.Core
{
    public sealed class KeroseneInstallPlan
    {
        public string BuildRoot { get; set; }
        public string Variant { get; set; }     // "larp" or "victory-darner"
        public string Mode { get; set; }        // "vise-plugins", "direct-mods", "larp-bat", "vd-bat"
        public string TargetDir { get; set; }
        public string VdTarget { get; set; }    // "victory" or "darner"
    }

    public static class KeroseneInstaller
    {
        public const string RecommendedVersion = "0.14.5-alpha";
        private const string ShaLarp = "499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea";
        private const string ShaVictoryDarner = "ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961";

        // ViceWave 2.0 won't start on an older one.
        public static bool TooOld(string version)
        {
            if (string.IsNullOrEmpty(version)) return false;
            var have = Regex.Match(version, @"^(\d+)\.(\d+)\.(\d+)");
            var need = Regex.Match(RecommendedVersion, @"^(\d+)\.(\d+)\.(\d+)");
            if (!have.Success) return false;
            for (int i = 1; i <= 3; i++)
            {
                int a = int.Parse(have.Groups[i].Value), b = int.Parse(need.Groups[i].Value);
                if (a != b) return a < b;
            }
            return false;
        }

        // Kerosene's own updater keeps its settings and everything the player added; null when it isn't there.
        public static string Updater(string targetDir)
        {
            string file = Path.Combine(targetDir, "Kerosene", "update.bat");
            return File.Exists(file) ? file : null;
        }

        private static bool HasViseBridge(string dir) =>
            File.Exists(Path.Combine(dir, "ViceHook.dll")) &&
            (File.Exists(Path.Combine(dir, "vise.ini")) || File.Exists(Path.Combine(dir, "vise_core.dll")) || Directory.Exists(Path.Combine(dir, "plugins")));

        public static KeroseneInstallPlan PlanFor(string buildInput)
        {
            string build = RunnerDiscovery.NormalizeBuildRoot(buildInput);
            if (string.IsNullOrEmpty(build) || !Directory.Exists(build))
                throw new DirectoryNotFoundException("Choose an existing build folder first.");

            string leaf = Path.GetFileName(build.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar))?.ToLowerInvariant() ?? "";
            if (leaf == "mods" || leaf == "plugins") build = Path.GetDirectoryName(build);

            foreach (string dir in new[]
            {
                build,
                Path.Combine(build, "bin"),
                Path.Combine(build, "engine"),
                Path.Combine(build, "vise-kelvaroq")
            })
            {
                if (HasViseBridge(dir))
                {
                    return new KeroseneInstallPlan
                    {
                        BuildRoot = build,
                        Variant = "victory-darner",
                        Mode = "vise-plugins",
                        TargetDir = Path.Combine(dir, "plugins")
                    };
                }
            }

            bool AnyExe(string dir, string rx)
            {
                if (!Directory.Exists(dir)) return false;
                return Directory.GetFiles(dir, "*.exe").Any(f => Regex.IsMatch(Path.GetFileName(f), rx, RegexOptions.IgnoreCase));
            }

            if (string.Equals(Path.GetFileName(build), "engine", StringComparison.OrdinalIgnoreCase) && AnyExe(build, @"^shadder.*\.exe$"))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "direct-mods", TargetDir = Path.Combine(build, "mods") };
            }
            string engineDir = Path.Combine(build, "engine");
            if (AnyExe(build, @"^shadder.*\.exe$") || AnyExe(engineDir, @"^shadder.*\.exe$"))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "direct-mods", TargetDir = Path.Combine(engineDir, "mods") };
            }

            string binDir = Path.Combine(build, "bin");
            if (AnyExe(binDir, @"^larp.*\.exe$"))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "larp", Mode = "larp-bat", TargetDir = Path.Combine(binDir, "mods") };
            }
            if (string.Equals(Path.GetFileName(build), "bin", StringComparison.OrdinalIgnoreCase) && AnyExe(build, @"^larp.*\.exe$"))
            {
                return new KeroseneInstallPlan { BuildRoot = Path.GetDirectoryName(build), Variant = "larp", Mode = "larp-bat", TargetDir = Path.Combine(build, "mods") };
            }
            if (AnyExe(build, @"^larp.*\.exe$"))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "larp", Mode = "direct-mods", TargetDir = Path.Combine(build, "mods") };
            }

            if (AnyExe(build, @"^darner.*\.exe$") || string.Equals(leaf, "darner", StringComparison.OrdinalIgnoreCase))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "direct-mods", VdTarget = "darner", TargetDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "darner", "mods") };
            }
            if (AnyExe(build, @"^(victory|foxhound|ocean[ _-]?drive).*\.exe$") || string.Equals(leaf, "victory", StringComparison.OrdinalIgnoreCase))
            {
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "direct-mods", VdTarget = "victory", TargetDir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "victory", "mods") };
            }

            return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "direct-mods", TargetDir = Path.Combine(build, "mods") };
        }

        private static void CopyDirectory(string source, string dest)
        {
            Directory.CreateDirectory(dest);
            foreach (string file in Directory.GetFiles(source))
                File.Copy(file, Path.Combine(dest, Path.GetFileName(file)), true);
            foreach (string sub in Directory.GetDirectories(source))
                CopyDirectory(sub, Path.Combine(dest, Path.GetFileName(sub)));
        }

        public static async Task InstallAsync(KeroseneInstallPlan plan, Action<string> onProgress)
        {
            if (ServicePointManager.SecurityProtocol != SecurityProtocolType.SystemDefault)
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            string zipName = $"Kerosene-{RecommendedVersion}-{plan.Variant}.zip";
            string url = $"https://github.com/ACDevkit/Kerosene/releases/download/v{RecommendedVersion}/{zipName}";
            string expectedHash = plan.Variant == "larp" ? ShaLarp : ShaVictoryDarner;

            string work = Path.Combine(Path.GetTempPath(), "ViceWave-Kerosene-" + Guid.NewGuid().ToString("N").Substring(0, 8));
            Directory.CreateDirectory(work);
            string zipPath = Path.Combine(work, zipName);
            string payloadDir = Path.Combine(work, "payload");

            try
            {
                onProgress?.Invoke($"Downloading Kerosene {RecommendedVersion} ({plan.Variant})...");
                using (var http = new HttpClient { Timeout = TimeSpan.FromMinutes(2) })
                {
                    http.DefaultRequestHeaders.UserAgent.ParseAdd($"ViceWaveSetup/{UpdateService.CurrentVersion}");
                    byte[] data = await http.GetByteArrayAsync(url).ConfigureAwait(false);
                    File.WriteAllBytes(zipPath, data);
                }

                onProgress?.Invoke("Verifying Kerosene SHA-256 checksum...");
                using (var sha = SHA256.Create())
                using (var fs = File.OpenRead(zipPath))
                {
                    string actual = BitConverter.ToString(sha.ComputeHash(fs)).Replace("-", "").ToLowerInvariant();
                    if (actual != expectedHash)
                        throw new InvalidOperationException("Kerosene download failed SHA-256 verification.");
                }

                onProgress?.Invoke("Extracting Kerosene package...");
                ZipFile.ExtractToDirectory(zipPath, payloadDir);

                string payloadMods = Path.Combine(payloadDir, "mods");
                if (!File.Exists(Path.Combine(payloadMods, "Kerosene.asi")))
                    throw new InvalidDataException("The Kerosene archive did not contain Kerosene.asi.");

                if (plan.Mode == "vise-plugins" || plan.Mode == "direct-mods")
                {
                    onProgress?.Invoke("Copying Kerosene files to " + plan.TargetDir + "...");
                    Directory.CreateDirectory(plan.TargetDir);
                    File.Copy(Path.Combine(payloadMods, "Kerosene.asi"), Path.Combine(plan.TargetDir, "Kerosene.asi"), true);
                    if (plan.Mode == "direct-mods" && File.Exists(Path.Combine(payloadMods, "ViceHook.dll")))
                        File.Copy(Path.Combine(payloadMods, "ViceHook.dll"), Path.Combine(plan.TargetDir, "ViceHook.dll"), true);
                    string srcKero = Path.Combine(payloadMods, "Kerosene");
                    if (Directory.Exists(srcKero))
                        CopyDirectory(srcKero, Path.Combine(plan.TargetDir, "Kerosene"));
                    return;
                }

                // LARP build: copy Kerosene + ViceHook directly in C# when possible, avoiding cmd.exe /c install.bat.
                onProgress?.Invoke("Copying Kerosene files to " + plan.TargetDir + "...");
                Directory.CreateDirectory(plan.TargetDir);
                File.Copy(Path.Combine(payloadMods, "Kerosene.asi"), Path.Combine(plan.TargetDir, "Kerosene.asi"), true);
                if (File.Exists(Path.Combine(payloadMods, "ViceHook.dll")))
                    File.Copy(Path.Combine(payloadMods, "ViceHook.dll"), Path.Combine(plan.TargetDir, "ViceHook.dll"), true);
                string larpKero = Path.Combine(payloadMods, "Kerosene");
                if (Directory.Exists(larpKero))
                    CopyDirectory(larpKero, Path.Combine(plan.TargetDir, "Kerosene"));
            }
            finally
            {
                try { Directory.Delete(work, true); } catch { }
            }
        }
    }
}
