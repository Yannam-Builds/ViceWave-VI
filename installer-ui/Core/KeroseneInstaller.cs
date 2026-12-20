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
        public const string RecommendedVersion = "0.14.1-alpha";
        private const string ShaLarp = "cdd5b6b7faf4a0910d88f38998e672f046ccd4d1078aecd63ff1d76476922c6d";
        private const string ShaVictoryDarner = "f358337d6b7fde7eedaf416b7ac21fe901acece8d6493a6601d00a7c497d0c7a";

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
