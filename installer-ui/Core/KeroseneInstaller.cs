using System;
using System.IO;
using System.Linq;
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
        public const string RecommendedVersion = OfficialReleases.NeededKerosene;

        // ViceWave won't start on an older one.
        public static bool TooOld(string version)
        {
            return !string.IsNullOrEmpty(version) && OfficialReleases.OlderThan(version, RecommendedVersion);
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

        // The folder of a larp.exe, which loads mods only through the small loader beside it; null for the other builds.
        public static string LoaderFolder(KeroseneInstallPlan plan) =>
            plan.Variant == OfficialReleases.KeroseneLarp && plan.Mode == "larp-bat" ? Path.GetDirectoryName(plan.TargetDir) : null;

        public static Task<string> InstallAsync(KeroseneInstallPlan plan, Action<string> onProgress) =>
            OfficialReleases.KeepNewerViceHookAsync(plan.TargetDir, () => PutAsync(plan, onProgress));

        private static Task<string> PutAsync(KeroseneInstallPlan plan, Action<string> onProgress)
        {
            string backup = OfficialReleases.BackupFolder(plan.TargetDir);
            return OfficialReleases.WithPackageAsync(plan.Variant, onProgress, package =>
            {
                string mods = Path.Combine(package, "mods"), kerosene = Path.Combine(mods, "Kerosene.asi"), hook = Path.Combine(mods, "ViceHook.dll");
                if (!File.Exists(kerosene)) throw new InvalidDataException("The Kerosene archive did not contain Kerosene.asi.");
                onProgress?.Invoke(Strings.F("MsgCopying", plan.TargetDir));
                OfficialReleases.ReplaceFile(kerosene, Path.Combine(plan.TargetDir, "Kerosene.asi"), backup);
                if (plan.Mode != "vise-plugins" && File.Exists(hook))
                    OfficialReleases.ReplaceFile(hook, Path.Combine(plan.TargetDir, "ViceHook.dll"), backup);
                string loader = Path.Combine(package, "bin", "xinput1_4.dll"), beside = LoaderFolder(plan);
                if (beside != null && File.Exists(loader) && !File.Exists(Path.Combine(beside, "xinput1_4.dll")))
                    File.Copy(loader, Path.Combine(beside, "xinput1_4.dll"));
                if (Directory.Exists(Path.Combine(mods, "Kerosene")))
                    CopyDirectory(Path.Combine(mods, "Kerosene"), Path.Combine(plan.TargetDir, "Kerosene"));
            });
        }
    }
}
