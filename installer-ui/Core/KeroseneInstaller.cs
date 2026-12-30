using System;
using System.Diagnostics;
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

        // Kerosene's own updater may replace a loader or bridge.
        public static string Updater(KeroseneInstallPlan plan)
        {
            string file = Path.Combine(plan.TargetDir, "Kerosene", "update.bat");
            return plan.Mode != "vise-plugins" && !RunnerDiscovery.HasVise(Path.GetDirectoryName(plan.TargetDir)) &&
                File.Exists(file) ? file : null;
        }

        public static KeroseneInstallPlan PlanFor(string buildInput)
        {
            string input = buildInput?.Trim().Trim('"');
            if (string.IsNullOrEmpty(input) || !Directory.Exists(input) && !File.Exists(input))
                throw new DirectoryNotFoundException("Choose an existing build folder first.");

            string build = RunnerDiscovery.TrimDir(File.Exists(input) ? Path.GetDirectoryName(Path.GetFullPath(input)) : input);
            string leaf = Path.GetFileName(build).ToLowerInvariant();
            KeroseneInstallPlan Direct(string dir, string root) => new KeroseneInstallPlan
                { BuildRoot = root, Variant = "victory-darner", Mode = "direct-mods", TargetDir = dir };
            KeroseneInstallPlan Plugins(string dir) => new KeroseneInstallPlan
                { BuildRoot = Path.GetDirectoryName(dir), Variant = "victory-darner", Mode = "vise-plugins", TargetDir = dir };
            KeroseneInstallPlan Larp(string dir) => new KeroseneInstallPlan
                { BuildRoot = Path.GetFullPath(Path.Combine(dir, "..", "..")), Variant = "larp", Mode = "larp-bat", TargetDir = dir };

            if (leaf == "plugins") return Plugins(build);
            if (leaf == "mods")
            {
                string engine = Path.GetDirectoryName(build);
                if (Path.GetFileName(engine).Equals("bin", StringComparison.OrdinalIgnoreCase) && AnyExe(engine, @"^larp.*\.exe$"))
                    return Larp(build);
                return Direct(build, engine);
            }

            string suspect = RunnerDiscovery.SelectedSuspectRoot(input, build);
            if (suspect != null && (Path.GetFileName(input).Equals("Suspect-Launcher.exe", StringComparison.OrdinalIgnoreCase) ||
                !RunnerDiscovery.IsSuspectEngine(build)))
                return Direct(Path.Combine(suspect, "mods"), suspect);
            if (RunnerDiscovery.HasVise(build)) return Plugins(Path.Combine(build, "plugins"));
            if (suspect != null) return Direct(Path.Combine(suspect, "mods"), suspect);

            build = RunnerDiscovery.NormalizeBuildRoot(input);
            leaf = Path.GetFileName(build).ToLowerInvariant();
            foreach (string dir in new[] { build, Path.Combine(build, "bin"), Path.Combine(build, "engine"), Path.Combine(build, "vise-kelvaroq") })
                if (RunnerDiscovery.HasVise(dir)) return Plugins(Path.Combine(dir, "plugins"));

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
            if (AnyExe(binDir, @"^larp.*\.exe$")) return Larp(Path.Combine(binDir, "mods"));
            if (leaf == "bin" && AnyExe(build, @"^larp.*\.exe$")) return Larp(Path.Combine(build, "mods"));

            string local = Environment.GetEnvironmentVariable("LOCALAPPDATA") ?? Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            string vd = AnyExe(build, @"^darner.*\.exe$") ? "darner" :
                AnyExe(build, @"^(victory|foxhound|ocean[ _-]?drive).*\.exe$") ? "victory" : null;
            if (vd != null)
                return new KeroseneInstallPlan { BuildRoot = build, Variant = "victory-darner", Mode = "vd-bat", TargetDir = Path.Combine(local, vd, "mods") };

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

        public static string LoaderFolder(KeroseneInstallPlan plan, bool forViceHook = false)
        {
            string dir = Path.GetDirectoryName(plan.TargetDir);
            if (plan.Mode == "larp-bat") return forViceHook ? dir : null;
            return plan.Mode == "direct-mods" && (File.Exists(Path.Combine(dir, "vodka.exe")) ||
                File.Exists(Path.Combine(dir, "vodka-continued.exe"))) ? dir : null;
        }

        internal static void CheckReady(KeroseneInstallPlan plan, bool needsKerosene)
        {
            string loader = LoaderFolder(plan, forViceHook: true);
            string issue = plan.Mode == "vise-plugins" ? RunnerDiscovery.ViseIssue(plan.TargetDir) :
                loader == null ? null : RunnerDiscovery.LoaderIssue(loader);
            if (issue == null && plan.Mode != "vise-plugins" && RunnerDiscovery.ViceHookFor(plan.TargetDir) == null)
                issue = "ViceWave needs ViceHook.dll, so install or repair ViceHook in the selected folder.";
            if (issue == null && needsKerosene)
            {
                if (!RunnerDiscovery.IsValidPe64(Path.Combine(plan.TargetDir, "Kerosene.asi"), true))
                    issue = "ViceWave needs Kerosene.asi, so install Kerosene in the selected folder.";
                else if (TooOld(RunnerDiscovery.ReadKeroseneVersion(plan.TargetDir)))
                    issue = "ViceWave needs Kerosene " + RecommendedVersion + " or newer, so update Kerosene in the selected folder.";
            }
            if (issue != null) throw new InvalidOperationException(issue);
        }

        public static async Task<string> UpdateAsync(KeroseneInstallPlan plan, Action<string> onProgress)
        {
            string updater = Updater(plan);
            if (updater == null) return await InstallAsync(plan, onProgress).ConfigureAwait(false);
            CheckLoaderBeforePackage(plan);
            await OfficialReleases.EnsureLoaderAsync(LoaderFolder(plan), onProgress).ConfigureAwait(false);
            await OfficialReleases.KeepNewerViceHookAsync(plan.TargetDir, () =>
            {
                using (var process = Process.Start(new ProcessStartInfo(updater)
                    { WorkingDirectory = Path.GetDirectoryName(updater), UseShellExecute = true }))
                {
                    process?.WaitForExit();
                    if (process == null || process.ExitCode != 0)
                        throw new InvalidOperationException("Kerosene did not update, so check its updater and run setup again.");
                }
                return Task.FromResult(true);
            }).ConfigureAwait(false);
            CheckReady(plan, needsKerosene: true);
            return RunnerDiscovery.ReadKeroseneVersion(plan.TargetDir);
        }

        private static void CheckLoaderBeforePackage(KeroseneInstallPlan plan)
        {
            string engine = Path.GetDirectoryName(plan.TargetDir);
            string issue = plan.Mode == "vise-plugins" ? RunnerDiscovery.ViseIssue(plan.TargetDir) : null;
            if ((plan.Mode == "larp-bat" || plan.Mode == "vd-bat") && RunnerDiscovery.HasVise(engine))
                issue = "VISE owns the loader in this runner, so select its plugins folder for Kerosene.";
            else if (plan.Mode == "larp-bat" && File.Exists(Path.Combine(engine, "xinput1_4.dll.off")))
                issue = RunnerDiscovery.LoaderIssue(engine);
            if (issue != null) throw new InvalidOperationException(issue);
        }

        public static async Task<string> InstallAsync(KeroseneInstallPlan plan, Action<string> onProgress)
        {
            CheckLoaderBeforePackage(plan);
            string version = plan.Mode == "vise-plugins" ? await PutAsync(plan, onProgress).ConfigureAwait(false) :
                await OfficialReleases.KeepNewerViceHookAsync(plan.TargetDir, () => PutAsync(plan, onProgress)).ConfigureAwait(false);
            CheckReady(plan, needsKerosene: true);
            return version;
        }

        private static async Task<string> PutAsync(KeroseneInstallPlan plan, Action<string> onProgress)
        {
            await OfficialReleases.EnsureLoaderAsync(LoaderFolder(plan), onProgress).ConfigureAwait(false);
            return await OfficialReleases.WithPackageAsync(plan.Variant, onProgress, package =>
                CopyPackage(plan, package, onProgress)).ConfigureAwait(false);
        }

        internal static void CopyPackage(KeroseneInstallPlan plan, string package, Action<string> onProgress)
        {
            string backup = OfficialReleases.BackupFolder(plan.TargetDir);
            string mods = Path.Combine(package, "mods"), kerosene = Path.Combine(mods, "Kerosene.asi"), hook = Path.Combine(mods, "ViceHook.dll");
            if (!File.Exists(kerosene)) throw new InvalidDataException("The Kerosene archive did not contain Kerosene.asi.");
            onProgress?.Invoke(Strings.F("MsgCopying", plan.TargetDir));
            OfficialReleases.ReplaceFile(kerosene, Path.Combine(plan.TargetDir, "Kerosene.asi"), backup);
            if (plan.Mode != "vise-plugins" && File.Exists(hook))
                OfficialReleases.ReplaceFile(hook, Path.Combine(plan.TargetDir, "ViceHook.dll"), backup);
            string loader = Path.Combine(package, "bin", "xinput1_4.dll"), beside = LoaderFolder(plan, forViceHook: true);
            if (plan.Mode == "larp-bat" && beside != null && File.Exists(loader) && !File.Exists(Path.Combine(beside, "xinput1_4.dll")))
                File.Copy(loader, Path.Combine(beside, "xinput1_4.dll"));
            if (Directory.Exists(Path.Combine(mods, "Kerosene")))
                CopyDirectory(Path.Combine(mods, "Kerosene"), Path.Combine(plan.TargetDir, "Kerosene"));
        }
    }
}
