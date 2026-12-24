using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;

namespace ViceWaveStudio.Core
{
    public enum ViceWaveEdition
    {
        Kerosene = 0,
        Standalone = 1,
        Vise = 2          // Standalone for VISE's plugins folder
    }

    public sealed class RunnerCandidate
    {
        public string BuildRoot { get; set; }
        public string TargetDir { get; set; }
        public string ViceHookPath { get; set; }
        public string BuildName { get; set; }
        public string ViceHookVersion { get; set; }
        public bool ViceHookOfficial { get; set; }   // ViceHook's own, in the mods folder: setup may update it
        public bool IsVise { get; set; }
        public bool HasKerosene { get; set; }
        public string KeroseneVersion { get; set; }
        public bool HasViceWaveKerosene { get; set; }
        public bool HasViceWaveStandalone { get; set; }
        public bool HasViceWaveVise { get; set; }
        public bool HasViceWave => HasViceWaveKerosene || HasViceWaveStandalone || HasViceWaveVise;
        public bool Has(ViceWaveEdition edition) => edition == ViceWaveEdition.Kerosene ? HasViceWaveKerosene
            : edition == ViceWaveEdition.Vise ? HasViceWaveVise : HasViceWaveStandalone;
        // The edition without Kerosene this folder takes, and the one it has or would get.
        public ViceWaveEdition OwnMenuEdition => IsVise ? ViceWaveEdition.Vise : ViceWaveEdition.Standalone;
        public ViceWaveEdition Edition => HasViceWaveVise || HasViceWaveStandalone || (!HasViceWaveKerosene && !HasKerosene)
            ? OwnMenuEdition : ViceWaveEdition.Kerosene;
        public List<string> OldAdapters { get; set; } = new List<string>();
    }

    public static class RunnerDiscovery
    {
        public const string GameExe = "game_scarlett_master.exe";
        public static readonly string[] Competitors =
        {
            "SpotifyRadioAmbient.asi",
            "SpotifyRadioVise.asi",
            "zSpotifyRadioTrial.dll",
            "SpotifyRadioTrial.dll"
        };
        public static readonly string[] Companions =
        {
            "SpotifyRadioMetadata.exe",
            "SpotifySpatialAudio.exe",
            "SpotifyRadio.ini"
        };

        public static bool IsValidPe64(string file, bool expectDll)
        {
            try
            {
                if (!File.Exists(file)) return false;
                using (var fs = new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                using (var br = new BinaryReader(fs))
                {
                    if (fs.Length < 128) return false;
                    if (br.ReadUInt16() != 0x5A4D) return false;
                    fs.Seek(60, SeekOrigin.Begin);
                    uint peOffset = br.ReadUInt32();
                    if (peOffset + 26 > fs.Length) return false;
                    fs.Seek(peOffset, SeekOrigin.Begin);
                    if (br.ReadUInt32() != 0x4550) return false;
                    if (br.ReadUInt16() != 0x8664) return false;
                    fs.Seek(peOffset + 22, SeekOrigin.Begin);
                    ushort chars = br.ReadUInt16();
                    return ((chars & 0x2000) != 0) == expectDll;
                }
            }
            catch
            {
                return false;
            }
        }

        public static string ValidateGameFolder(string input)
        {
            if (string.IsNullOrWhiteSpace(input)) return null;
            string cleaned = input.Trim().Trim('"');
            if (!Directory.Exists(cleaned) && !File.Exists(cleaned)) return null;
            string root = File.Exists(cleaned) ? Path.GetDirectoryName(cleaned) : cleaned;
            root = Path.GetFullPath(root);
            foreach (string candidate in new[] { root, Path.Combine(root, "bin") })
            {
                string exe = Path.Combine(candidate, GameExe);
                if (IsValidPe64(exe, false)) return candidate;
            }
            return null;
        }

        public static string TrimDir(string path)
        {
            if (string.IsNullOrWhiteSpace(path)) return path;
            string full = Path.GetFullPath(path.Trim().Trim('"'));
            string root = Path.GetPathRoot(full);
            if (!string.IsNullOrEmpty(root) && string.Equals(full, root, StringComparison.OrdinalIgnoreCase))
                return full;
            return full.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar);
        }

        public static string NormalizeBuildRoot(string input)
        {
            if (string.IsNullOrWhiteSpace(input)) return null;
            string cleaned = input.Trim().Trim('"');
            if (!Directory.Exists(cleaned) && !File.Exists(cleaned)) return null;
            string dir = TrimDir(File.Exists(cleaned) ? Path.GetDirectoryName(cleaned) : cleaned);
            string leaf = Path.GetFileName(dir)?.ToLowerInvariant() ?? "";

            if (leaf == "native" && string.Equals(Path.GetFileName(Path.GetDirectoryName(dir)), "bin", StringComparison.OrdinalIgnoreCase))
                dir = TrimDir(Path.Combine(dir, "..", ".."));
            else if (leaf == "bin" && Directory.Exists(Path.Combine(Path.GetDirectoryName(dir) ?? "", "vise-kelvaroq")))
                dir = TrimDir(Path.GetDirectoryName(dir));
            return dir;
        }

        public static string ViceHookFor(string targetDir)
        {
            string direct = Path.Combine(targetDir, "ViceHook.dll");
            if (File.Exists(direct)) return direct;
            string leaf = Path.GetFileName(targetDir.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar))?.ToLowerInvariant();
            if (leaf == "plugins")
            {
                string parent = Path.Combine(Path.GetDirectoryName(targetDir) ?? "", "ViceHook.dll");
                if (File.Exists(parent)) return parent;
                // VISE uses the one the runner loads from mods\ when that is there first.
                string beside = Path.Combine(Path.GetDirectoryName(targetDir) ?? "", "mods", "ViceHook.dll");
                if (IsViseFolder(targetDir) && File.Exists(beside)) return beside;
            }
            return null;
        }

        private static bool HasExe(string dir, string pattern)
        {
            try
            {
                if (!Directory.Exists(dir)) return false;
                var rx = new Regex(pattern, RegexOptions.IgnoreCase);
                return Directory.GetFiles(dir, "*.exe").Any(f => rx.IsMatch(Path.GetFileName(f)));
            }
            catch { return false; }
        }

        public static string DetectBuildName(string targetDir)
        {
            string target = Path.GetFullPath(targetDir);
            bool isVise = string.Equals(Path.GetFileName(target), "plugins", StringComparison.OrdinalIgnoreCase) &&
                          File.Exists(Path.Combine(Path.GetDirectoryName(target) ?? "", "ViceHook.dll"));

            var roots = new List<string> { target };
            string p1 = Path.GetDirectoryName(target);
            if (!string.IsNullOrEmpty(p1)) roots.Add(p1);
            string p2 = !string.IsNullOrEmpty(p1) ? Path.GetDirectoryName(p1) : null;
            if (!string.IsNullOrEmpty(p2)) roots.Add(p2);

            string label = "Runner";
            foreach (string root in roots)
            {
                if (Directory.Exists(Path.Combine(root, "vise-kelvaroq")) ||
                    File.Exists(Path.Combine(root, "bin", "native", "kelvaroq-engine.exe")) ||
                    string.Equals(Path.GetFileName(root), "vise-kelvaroq", StringComparison.OrdinalIgnoreCase))
                { label = "Kelvaroq"; break; }

                if (HasExe(root, @"^shadder.*\.exe$") || HasExe(Path.Combine(root, "engine"), @"^shadder.*\.exe$"))
                { label = "SHADDER"; break; }

                if (HasExe(root, @"^vodka.*\.exe$"))
                { label = "VODKA"; break; }

                if (HasExe(root, @"^larp.*\.exe$") || HasExe(Path.Combine(root, "bin"), @"^larp.*\.exe$"))
                {
                    bool moreBetter = roots.Any(r =>
                        File.Exists(Path.Combine(r, "larp-launcher.exe")) ||
                        File.Exists(Path.Combine(r, "bin", "larp-znver5.exe")) ||
                        File.Exists(Path.Combine(r, "larp-znver5.exe")));
                    label = moreBetter ? "LARP More Better" : "LARP";
                    break;
                }

                if (HasExe(root, @"^foxhound.*\.exe$")) { label = "Foxhound"; break; }
                if (HasExe(root, @"^ocean[ _-]?drive.*\.exe$")) { label = "Ocean Drive"; break; }
                if (HasExe(root, @"^darner.*\.exe$") || string.Equals(Path.GetFileName(root), "darner", StringComparison.OrdinalIgnoreCase)) { label = "Darner"; break; }
                if (HasExe(root, @"^victory.*\.exe$") || string.Equals(Path.GetFileName(root), "victory", StringComparison.OrdinalIgnoreCase)) { label = "VIctory"; break; }
            }

            return isVise ? label + " (VISE)" : label;
        }

        public static string ReadKeroseneVersion(string targetDir)
        {
            try
            {
                string verFile = Path.Combine(targetDir, "Kerosene", "version.txt");
                if (File.Exists(verFile))
                {
                    var m = Regex.Match(File.ReadAllText(verFile), @"\d+\.\d+\.\d+(?:-[a-z]+)?");
                    if (m.Success) return m.Value;
                }
                string asi = Path.Combine(targetDir, "Kerosene.asi");
                if (File.Exists(asi))
                {
                    byte[] bytes = File.ReadAllBytes(asi);
                    string text = System.Text.Encoding.GetEncoding("ISO-8859-1").GetString(bytes);
                    var m = Regex.Match(text, @"\b0\.\d+\.\d+-alpha\b");
                    if (m.Success) return m.Value;
                }
            }
            catch { }
            return null;
        }

        public static List<string> FindOldAdapters(string targetDir)
        {
            var found = new List<string>();
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            string parent = Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir;
            foreach (string dir in new[] { targetDir, Path.Combine(parent, "mods"), Path.Combine(parent, "plugins") })
            {
                string full = Path.GetFullPath(dir);
                if (!seen.Add(full) || !Directory.Exists(full)) continue;
                var adapters = Competitors.Where(c => File.Exists(Path.Combine(full, c))).ToList();
                if (adapters.Count == 0) continue;
                foreach (string name in adapters.Concat(Companions))
                {
                    string p = Path.Combine(full, name);
                    if (File.Exists(p)) found.Add(p);
                }
            }
            return found;
        }

        // VISE's plugins folder: beside vise_core.dll, or with VISE's ViceHook.dll next to it and none inside.
        public static bool IsViseFolder(string dir)
        {
            if (!string.Equals(Path.GetFileName(TrimDir(dir)), "plugins", StringComparison.OrdinalIgnoreCase)) return false;
            string parent = Path.GetDirectoryName(TrimDir(dir)) ?? "";
            return File.Exists(Path.Combine(parent, "vise_core.dll")) || File.Exists(Path.Combine(parent, "vise.ini")) ||
                (File.Exists(Path.Combine(parent, "ViceHook.dll")) && !File.Exists(Path.Combine(dir, "ViceHook.dll")));
        }

        public static List<RunnerCandidate> DiscoverTargets(string buildInput, ViceWaveEdition edition)
        {
            var results = new List<RunnerCandidate>();
            string build = NormalizeBuildRoot(buildInput);
            if (string.IsNullOrEmpty(build) || !Directory.Exists(build)) return results;

            string leaf = Path.GetFileName(build.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar))?.ToLowerInvariant() ?? "";
            bool direct = leaf == "mods" || leaf == "plugins";

            var rawLocations = new List<string>();
            if (direct)
            {
                rawLocations.Add(build);
            }
            else
            {
                rawLocations.AddRange(new[]
                {
                    Path.Combine(build, "mods"),
                    Path.Combine(build, "plugins"),
                    Path.Combine(build, "bin", "mods"),
                    Path.Combine(build, "bin", "plugins"),
                    Path.Combine(build, "engine", "mods"),
                    Path.Combine(build, "engine", "plugins"),
                    Path.Combine(build, "vise-kelvaroq", "plugins"),
                    Path.Combine(build, "vise-kelvaroq", "mods")
                });
                // Darner and VIctory often live inside the game folder while loading mods from %LOCALAPPDATA%\darner\mods or victory\mods.
                string localApp = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
                if (!string.IsNullOrEmpty(localApp))
                {
                    if (HasExe(build, @"^darner.*\.exe$"))
                        rawLocations.Add(Path.Combine(localApp, "darner", "mods"));
                    if (HasExe(build, @"^(victory|foxhound|ocean[ _-]?drive).*\.exe$"))
                        rawLocations.Add(Path.Combine(localApp, "victory", "mods"));
                }
            }

            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string raw in rawLocations)
            {
                string dir = Path.GetFullPath(raw);
                if (!seen.Add(dir) || !Directory.Exists(dir)) continue;

                string vh = ViceHookFor(dir);
                if (string.IsNullOrEmpty(vh) || !IsValidPe64(vh, true)) continue;

                string keroPath = Path.Combine(dir, "Kerosene.asi");
                bool hasKero = IsValidPe64(keroPath, true);
                if (edition == ViceWaveEdition.Kerosene && !hasKero) continue;

                // A VODKA build can have both mods\ (ViceHook, for Standalone) and plugins\ (VISE, for its own edition).
                bool isVise = IsViseFolder(dir);
                if (edition != ViceWaveEdition.Kerosene && isVise != (edition == ViceWaveEdition.Vise)) continue;
                string hookVersion = OfficialReleases.ViceHookVersion(vh, out bool hookOfficial);
                results.Add(new RunnerCandidate
                {
                    ViceHookVersion = hookVersion,
                    ViceHookOfficial = hookOfficial && string.Equals(Path.GetDirectoryName(vh), dir, StringComparison.OrdinalIgnoreCase),
                    BuildRoot = build,
                    TargetDir = dir,
                    ViceHookPath = vh,
                    BuildName = DetectBuildName(dir),
                    IsVise = isVise,
                    HasKerosene = hasKero,
                    KeroseneVersion = hasKero ? ReadKeroseneVersion(dir) : null,
                    HasViceWaveKerosene = File.Exists(Path.Combine(dir, "SpotifyRadio.asi")),
                    HasViceWaveStandalone = File.Exists(Path.Combine(dir, "ViceWaveStandalone.asi")),
                    HasViceWaveVise = File.Exists(Path.Combine(dir, "ViceWaveVISE.asi")),
                    OldAdapters = FindOldAdapters(dir)
                });
            }

            // Sort so targets with Kerosene or VISE plugins appear first cleanly.
            return results
                .OrderByDescending(r => r.HasViceWave)
                .ThenByDescending(r => r.HasKerosene)
                .ToList();
        }

        public static List<string> RunningGameProcesses(string targetOrBuildDir, string extraBuildOrGameDir = null)
        {
            var running = new List<string>();
            if (string.IsNullOrWhiteSpace(targetOrBuildDir) && string.IsNullOrWhiteSpace(extraBuildOrGameDir)) return running;

            string localApp = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData) ?? "";
            bool IsUnsafeRoot(string d)
            {
                if (string.IsNullOrWhiteSpace(d)) return true;
                string norm = TrimDir(d);
                string root = Path.GetPathRoot(norm);
                if (!string.IsNullOrEmpty(root) && string.Equals(norm, root.TrimEnd('\\', '/'), StringComparison.OrdinalIgnoreCase)) return true;
                if (!string.IsNullOrEmpty(localApp) && string.Equals(norm, TrimDir(localApp), StringComparison.OrdinalIgnoreCase)) return true;
                return false;
            }

            var roots = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            void AddCandidateRoot(string raw)
            {
                if (string.IsNullOrWhiteSpace(raw)) return;
                string norm = TrimDir(raw);
                if (!Directory.Exists(norm)) return;
                string leaf = Path.GetFileName(norm)?.ToLowerInvariant() ?? "";
                if (!IsUnsafeRoot(norm)) roots.Add(norm);
                if (leaf == "mods" || leaf == "plugins" || leaf == "bin" || leaf == "engine" || leaf == "vise-kelvaroq")
                {
                    string p1 = Path.GetDirectoryName(norm);
                    if (!IsUnsafeRoot(p1) && Directory.Exists(p1))
                    {
                        roots.Add(TrimDir(p1));
                        string p1Leaf = Path.GetFileName(TrimDir(p1))?.ToLowerInvariant() ?? "";
                        if (p1Leaf == "bin" || p1Leaf == "engine" || p1Leaf == "vise-kelvaroq")
                        {
                            string p2 = Path.GetDirectoryName(TrimDir(p1));
                            if (!IsUnsafeRoot(p2) && Directory.Exists(p2)) roots.Add(TrimDir(p2));
                        }
                    }
                }
            }
            AddCandidateRoot(targetOrBuildDir);
            AddCandidateRoot(extraBuildOrGameDir);

            var dirs = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            bool anyShadderEngine = false;
            bool anyKelvEngine = false;
            foreach (string r in roots)
            {
                dirs.Add(r);
                dirs.Add(Path.Combine(r, "bin"));
                dirs.Add(Path.Combine(r, "bin", "native"));
                dirs.Add(Path.Combine(r, "engine"));
                if (File.Exists(Path.Combine(r, "engine", "shadder-v10-engine.exe"))) anyShadderEngine = true;
                if (File.Exists(Path.Combine(r, "bin", "native", "kelvaroq-engine.exe"))) anyKelvEngine = true;
            }

            var watchedExes = new HashSet<string>(StringComparer.OrdinalIgnoreCase) { "game_scarlett_master" };
            foreach (string d in dirs)
            {
                if (!Directory.Exists(d)) continue;
                try
                {
                    foreach (string exe in Directory.GetFiles(d, "*.exe"))
                    {
                        string name = Path.GetFileNameWithoutExtension(exe).ToLowerInvariant();
                        if (Regex.IsMatch(name, @"launcher|watch|cli|nvprofile|desktop")) continue;
                        if (anyShadderEngine && name == "shadder") continue;
                        if (anyKelvEngine && name == "kelvaroq") continue;
                        watchedExes.Add(name);
                    }
                }
                catch { }
            }

            if (watchedExes.Count == 0) return running;
            var seenRunning = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            try
            {
                foreach (var proc in Process.GetProcesses())
                {
                    try
                    {
                        string pname = proc.ProcessName;
                        if (watchedExes.Contains(pname) && seenRunning.Add(pname + ".exe"))
                            running.Add(pname + ".exe");
                    }
                    catch { }
                    finally
                    {
                        try { proc.Dispose(); } catch { }
                    }
                }
            }
            catch { }
            return running;
        }

        public static List<string> ScanCommonGameFolders()
        {
            var found = new List<string>();
            var roots = new List<string>();
            foreach (var drive in DriveInfo.GetDrives().Where(d => d.IsReady && d.DriveType == DriveType.Fixed))
            {
                roots.Add(Path.Combine(drive.RootDirectory.FullName, "Games"));
                roots.Add(Path.Combine(drive.RootDirectory.FullName, "GTA6"));
            }
            string userGames = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), "Games");
            roots.Add(userGames);

            foreach (string root in roots.Distinct(StringComparer.OrdinalIgnoreCase))
            {
                if (!Directory.Exists(root)) continue;
                try
                {
                    foreach (string sub in Directory.GetDirectories(root))
                    {
                        string valid = ValidateGameFolder(sub);
                        if (valid != null && !found.Contains(valid, StringComparer.OrdinalIgnoreCase))
                            found.Add(valid);
                    }
                }
                catch { }
            }
            return found;
        }

        public static List<RunnerCandidate> ScanCommonRunners(ViceWaveEdition edition)
        {
            var found = new List<RunnerCandidate>();
            var seenTargets = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            var scanDirs = new List<string>();

            foreach (var drive in DriveInfo.GetDrives().Where(d => d.IsReady && d.DriveType == DriveType.Fixed))
            {
                string games = Path.Combine(drive.RootDirectory.FullName, "Games");
                if (Directory.Exists(games))
                {
                    try { scanDirs.AddRange(Directory.GetDirectories(games)); } catch { }
                }
            }
            string localApp = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            scanDirs.Add(Path.Combine(localApp, "victory"));
            scanDirs.Add(Path.Combine(localApp, "darner"));

            foreach (string dir in scanDirs.Distinct(StringComparer.OrdinalIgnoreCase))
            {
                foreach (var c in DiscoverTargets(dir, edition))
                {
                    if (seenTargets.Add(c.TargetDir))
                        found.Add(c);
                }
            }
            return found;
        }
    }
}
