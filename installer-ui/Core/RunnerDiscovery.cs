using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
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
        public string TargetDir { get; set; }
        public string ViceHookPath { get; set; }
        public string BuildName { get; set; }
        public string ViceHookVersion { get; set; }
        public bool ViceHookOfficial { get; set; }   // ViceHook's own, in the mods folder: setup may update it
        public bool IsVise { get; set; }
        internal string ViseWarning => IsVise && ViceHookPath == null ? RunnerDiscovery.ViseBridgeWarning : null;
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

        internal static bool HasVise(string root) =>
            new[] { "vise_core.dll", "vise.ini", "vise-bundle.json" }.Any(name => File.Exists(Path.Combine(root, name)));

        // The names imported by ViceWaveVISE.asi in the 2.2 payload.
        private static readonly string[] ViceWaveImports = ("nativePush64 nativeCall nativeExists keyboardHandlerRegister keyboardHandlerUnregister blockGameInput "
            + "scriptWait drawRect drawText createTexture drawImage showNotification spawnObject getGameVersion "
            + "scriptUnregister logLine getGameBase scriptRegister nativeInit").Split(' ');

        private static bool HasBridgeExports(string file)
        {
            if (!IsValidPe64(file, true)) return false;
            try
            {
                byte[] bytes = File.ReadAllBytes(file);
                using (var stream = new MemoryStream(bytes, false))
                using (var reader = new BinaryReader(stream))
                {
                    uint Read32(long at) { stream.Position = at; return reader.ReadUInt32(); }
                    ushort Read16(long at) { stream.Position = at; return reader.ReadUInt16(); }
                    long pe = Read32(60), optional = pe + 24, sections = optional + Read16(pe + 20);
                    if (Read16(optional) != 0x20b || sections < optional + 120) return false;
                    int sectionCount = Read16(pe + 6);
                    int Offset(uint rva, long size)
                    {
                        for (long at = sections, i = 0; i < sectionCount; i++, at += 40)
                        {
                            long relative = (long)rva - Read32(at + 12);
                            long start = Read32(at + 20) + relative;
                            if (relative >= 0 && relative + size <= Read32(at + 16) && start + size <= bytes.Length)
                                return (int)start;
                        }
                        throw new InvalidDataException("Invalid PE export address");
                    }
                    int table = Offset(Read32(optional + 112), 40);
                    uint count = Read32(table + 24);
                    if (count < ViceWaveImports.Length) return false;
                    int list = Offset(Read32(table + 32), count * 4L);
                    var missing = new HashSet<string>(ViceWaveImports, StringComparer.Ordinal);
                    for (int i = 0; i < count; i++)
                    {
                        int start = Offset(Read32(list + 4L * i), 1);
                        int end = Array.IndexOf(bytes, (byte)0, start);
                        if (end >= 0) missing.Remove(Encoding.ASCII.GetString(bytes, start, end - start));
                        if (missing.Count == 0) return true;
                    }
                }
            }
            catch (Exception ex) when (ex is IOException || ex is ArgumentException || ex is UnauthorizedAccessException) { }
            return false;
        }

        public static string ViceHookFor(string targetDir)
        {
            if (string.Equals(Path.GetFileName(targetDir), "plugins", StringComparison.OrdinalIgnoreCase))
            {
                string root = Path.GetDirectoryName(targetDir);
                var folders = new List<string> { root, Path.Combine(root, "compat"), targetDir };
                string local = Environment.GetEnvironmentVariable("LOCALAPPDATA");
                if (IsSuspectEngine(root) && !string.IsNullOrEmpty(local))
                    folders.Add(Path.Combine(local, "Suspect", "mods"));
                else if (File.Exists(Path.Combine(root, "vodka.exe")) || File.Exists(Path.Combine(root, "vodka-continued.exe")))
                    folders.Add(Path.Combine(root, "mods"));
                return folders.Select(dir => Path.Combine(dir, "ViceHook.dll")).FirstOrDefault(HasBridgeExports);
            }
            string hook = Path.Combine(targetDir, "ViceHook.dll");
            return IsValidPe64(hook, true) ? hook : null;
        }

        internal static string LoaderIssue(string root)
        {
            string loader = Path.Combine(root, "xinput1_4.dll");
            if (File.Exists(loader + ".off"))
                return "xinput1_4.dll is disabled, so turn the loader back on in the selected runner before continuing.";
            if (IsValidPe64(loader, true)) return null;
            return HasVise(root)
                ? "The VISE loader xinput1_4.dll is missing or invalid, so repair VISE in the selected runner."
                : "The loader xinput1_4.dll is missing or invalid, so install or repair the loader in the selected runner.";
        }

        internal static string ViseIssue(string plugins)
        {
            string root = Path.GetDirectoryName(plugins);
            if (!IsValidPe64(Path.Combine(root, "vise_core.dll"), true))
                return "VISE needs vise_core.dll, so repair VISE in the selected runner.";
            return LoaderIssue(root);
        }

        internal const string ViseBridgeWarning = "Setup could not verify ViceHook.dll for VISE. You can continue, but ViceWave may not load.";
        internal const string ProtectedHook = "VISE owns this ViceHook.dll, so use VISE setup to update its bridge.";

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

        internal static string SuspectRoot(string dir)
        {
            if (string.IsNullOrEmpty(dir)) return null;
            var p = new DirectoryInfo(dir);
            for (int i = 0; i < 4 && p != null; i++, p = p.Parent)
                if (p.Name.Equals("Suspect", StringComparison.OrdinalIgnoreCase)) return p.FullName;
            return null;
        }

        internal static string SelectedSuspectRoot(string input, string dir)
        {
            const string launcher = "Suspect-Launcher.exe";
            string local = Environment.GetEnvironmentVariable("LOCALAPPDATA");
            string shared = string.IsNullOrEmpty(local) ? null : Path.Combine(local, "Suspect");
            bool explicitExe = File.Exists(input);
            if (explicitExe && Path.GetFileName(input).Equals(launcher, StringComparison.OrdinalIgnoreCase)) return shared;
            string root = SuspectRoot(dir);
            if (explicitExe)
                return Regex.IsMatch(Path.GetFileName(input), @"^suspect-(?:native.*|classic)\.exe$", RegexOptions.IgnoreCase) ? root : null;
            if (IsSuspectEngine(dir)) return root;
            if (!File.Exists(Path.Combine(dir, launcher)))
                return string.Equals(root, dir, StringComparison.OrdinalIgnoreCase) ? root : null;
            bool localRunner = Directory.GetFiles(dir, "*.exe").Any(file =>
                !Path.GetFileName(file).Equals(launcher, StringComparison.OrdinalIgnoreCase)) ||
                new[] { "mods", "plugins", "bin", "engine", "vise-kelvaroq" }.Any(name => Directory.Exists(Path.Combine(dir, name)));
            return localRunner ? null : shared;
        }

        internal static bool IsSuspectEngine(string dir) =>
            new[] { "suspect-native.exe", "suspect-classic.exe" }.Any(name => File.Exists(Path.Combine(dir, name)));

        private static IEnumerable<string> SuspectPlugins(string root)
        {
            var engines = new List<string> { Path.Combine(root, "native", "native") };
            string versions = Path.Combine(root, "versions");
            if (Directory.Exists(versions))
                try { engines.AddRange(Directory.GetDirectories(versions, "v*")); } catch (IOException) { } catch (UnauthorizedAccessException) { }
            foreach (string dir in engines)
                if (IsSuspectEngine(dir) && Directory.Exists(Path.Combine(dir, "plugins")))
                    yield return Path.Combine(dir, "plugins");
        }

        public static string DetectBuildName(string targetDir)
        {
            string target = Path.GetFullPath(targetDir);
            if (SuspectRoot(target) != null)
            {
                if (Path.GetFileName(target).Equals("mods", StringComparison.OrdinalIgnoreCase)) return "Suspect (both engines)";
                if (Path.GetFileName(target).Equals("plugins", StringComparison.OrdinalIgnoreCase))
                    return File.Exists(Path.Combine(Path.GetDirectoryName(target), "suspect-classic.exe"))
                        ? "Suspect Classic with VISE" : "Suspect Native with VISE";
            }
            bool isVise = IsViseFolder(target);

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

                if (File.Exists(Path.Combine(root, "vodka-continued.exe")))
                { label = "Vodka Continued"; break; }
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

        public static bool IsViseFolder(string dir) =>
            string.Equals(Path.GetFileName(TrimDir(dir)), "plugins", StringComparison.OrdinalIgnoreCase) &&
            HasVise(Path.GetDirectoryName(TrimDir(dir)));

        private static IEnumerable<string> TargetLocations(string buildInput)
        {
            string build = NormalizeBuildRoot(buildInput);
            if (string.IsNullOrEmpty(build) || !Directory.Exists(build)) return Array.Empty<string>();
            string input = buildInput.Trim().Trim('"');
            string picked = TrimDir(File.Exists(input) ? Path.GetDirectoryName(input) : input);
            string leaf = Path.GetFileName(picked).ToLowerInvariant();
            if (leaf == "mods" || leaf == "plugins") return new[] { picked };

            string suspect = SelectedSuspectRoot(input, picked);
            bool engine = IsSuspectEngine(picked);
            if (suspect != null && !engine)
                return new[] { Path.Combine(suspect, "mods") }.Concat(SuspectPlugins(suspect));

            var locations = new List<string>
            {
                Path.Combine(picked, "mods"),
                Path.Combine(picked, "plugins"),
                Path.Combine(build, "mods"),
                Path.Combine(build, "plugins"),
                Path.Combine(build, "bin", "mods"),
                Path.Combine(build, "bin", "plugins"),
                Path.Combine(build, "engine", "mods"),
                Path.Combine(build, "engine", "plugins"),
                Path.Combine(build, "vise-kelvaroq", "plugins"),
                Path.Combine(build, "vise-kelvaroq", "mods")
            };
            if (engine && suspect != null) locations.Add(Path.Combine(suspect, "mods"));
            string local = Environment.GetEnvironmentVariable("LOCALAPPDATA");
            if (!string.IsNullOrEmpty(local) && suspect == null)
            {
                if (HasExe(build, @"^darner.*\.exe$"))
                    locations.Add(Path.Combine(local, "darner", "mods"));
                if (HasExe(build, @"^(victory|foxhound|ocean[ _-]?drive).*\.exe$"))
                    locations.Add(Path.Combine(local, "victory", "mods"));
            }
            return locations;
        }

        public static string ViseProblem(string input) =>
            TargetLocations(input).Where(dir => Directory.Exists(dir) && Path.GetFileName(dir).Equals("plugins", StringComparison.OrdinalIgnoreCase))
                .Select(ViseIssue).FirstOrDefault(issue => issue != null);

        public static List<RunnerCandidate> DiscoverTargets(string buildInput, ViceWaveEdition edition)
        {
            var results = new List<RunnerCandidate>();
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string raw in TargetLocations(buildInput))
            {
                string dir = Path.GetFullPath(raw);
                if (!seen.Add(dir) || !Directory.Exists(dir)) continue;

                bool isVise = Path.GetFileName(dir).Equals("plugins", StringComparison.OrdinalIgnoreCase);
                if (edition != ViceWaveEdition.Kerosene && isVise != (edition == ViceWaveEdition.Vise)) continue;
                string vh = ViceHookFor(dir);
                if (isVise ? ViseIssue(dir) != null : vh == null) continue;
                bool hasKero = IsValidPe64(Path.Combine(dir, "Kerosene.asi"), true);
                if (edition == ViceWaveEdition.Kerosene && !hasKero) continue;

                string hookVersion = OfficialReleases.ViceHookVersion(vh, out bool hookOfficial);
                results.Add(new RunnerCandidate
                {
                    ViceHookVersion = hookVersion,
                    ViceHookOfficial = !isVise && hookOfficial,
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

            return results;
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
            bool suspect = SuspectRoot(targetOrBuildDir) != null;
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
                        if ((watchedExes.Contains(pname) || suspect && Regex.IsMatch(pname, "^suspect-(native.*|classic)$", RegexOptions.IgnoreCase)) && seenRunning.Add(pname + ".exe"))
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
            scanDirs.Add(Path.Combine(localApp, "Suspect"));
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
