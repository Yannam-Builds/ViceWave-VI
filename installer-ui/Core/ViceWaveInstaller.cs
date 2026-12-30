using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace ViceWaveStudio.Core
{
    public sealed class SavedPaths
    {
        public string GameFolder { get; set; } = "";
        public string BuildFolder { get; set; } = "";
        public string MusicFolder { get; set; } = "";
        public int Edition { get; set; } = 0;
        public string Language { get; set; } = "";
    }

    public sealed class StandaloneSettings
    {
        public bool Enabled { get; set; } = true;
        public int PlayOn { get; set; } = 4;
        public int Player { get; set; } = 0;
        public bool PauseOnExit { get; set; } = true;
        public bool OfflineMode { get; set; } = false;
        public bool GameMixer { get; set; } = true;
        public bool AutoRoute { get; set; } = true;
        public string RouteApp { get; set; } = "";
        public int RadioVolume { get; set; } = 0;

        public int ShowCard { get; set; } = 3;
        public int CardStyle { get; set; } = 1;
        public bool AlbumArtAccent { get; set; } = true;
        public int PillPosition { get; set; } = 7;
        public double CardX { get; set; } = 100.0;
        public double CardY { get; set; } = 0.0;
        public double CardSize { get; set; } = 100.0;
        public bool Visualizer { get; set; } = false;

        public bool SyncedLyrics { get; set; } = false;
        public bool FindLyricsOnline { get; set; } = false;
        public int LyricsLanguage { get; set; } = 0;
        public double LyricsX { get; set; } = 50.0;
        public double LyricsY { get; set; } = 82.0;
        public int LyricsSize { get; set; } = 21;

        public int WheelControls { get; set; } = 0;
        public bool ControlsPanel { get; set; } = false;
        public bool TrackAndArtist { get; set; } = true;
        public bool SeekStrip { get; set; } = true;
        public double SeekStripY { get; set; } = 34.0;
        public bool TriggerSeeking { get; set; } = true;
        public int SeekStep { get; set; } = 10;

        public bool StickShortcuts { get; set; } = true;
        public bool KeyboardShortcuts { get; set; } = true;
        public int VolumeStep { get; set; } = 5;
        public bool PauseWhenUnfocused { get; set; } = false;

        public string MusicFolder { get; set; } = "";
        public bool Shuffle { get; set; } = true;
        public int Crossfade { get; set; } = 3;
        public bool DynamicMood { get; set; } = true;
        public bool RememberPosition { get; set; } = false;
        public bool RadioClock { get; set; } = true;
        public bool LevelTracks { get; set; } = true;
        public int LoudnessTarget { get; set; } = -14;
        public int RepeatCount { get; set; } = 1;
        public int RadioPropRange { get; set; } = 35;
    }

    public static class ViceWaveInstaller
    {
        public const string KeroseneAsi = "SpotifyRadio.asi";
        public const string StandaloneAsi = "ViceWaveStandalone.asi";
        public const string ViseAsi = "ViceWaveVISE.asi";
        public static readonly string[] AllAsis = { KeroseneAsi, StandaloneAsi, ViseAsi };
        public static string AsiFor(ViceWaveEdition edition) => AllAsis[(int)edition];

        public static string PayloadRoot()
        {
            string exeDir = AppDomain.CurrentDomain.BaseDirectory;
            if (Directory.Exists(Path.Combine(exeDir, "payload"))) return Path.Combine(exeDir, "payload");
            // Development fallback inside repo
            string dev = Path.GetFullPath(Path.Combine(exeDir, "..", "..", "..", ".."));
            if (File.Exists(Path.Combine(dev, "src", KeroseneAsi))) return dev;
            return exeDir;
        }

        public static string ResolvePayloadFile(params string[] relativeOptions)
        {
            string root = PayloadRoot();
            foreach (string rel in relativeOptions)
            {
                string full = Path.Combine(root, rel);
                if (File.Exists(full)) return full;
            }
            return null;
        }

        private static string SavedPathsFile()
        {
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ViceWave");
            Directory.CreateDirectory(dir);
            return Path.Combine(dir, "paths.ini");
        }

        public static SavedPaths LoadPaths()
        {
            var p = new SavedPaths
            {
                MusicFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyMusic), "ViceWave")
            };
            try
            {
                string file = SavedPathsFile();
                if (!File.Exists(file)) return p;
                foreach (string line in File.ReadAllLines(file, Encoding.UTF8))
                {
                    int eq = line.IndexOf('=');
                    if (eq <= 0) continue;
                    string k = line.Substring(0, eq).Trim();
                    string v = line.Substring(eq + 1).Trim();
                    if (k == "GameFolder") p.GameFolder = v;
                    else if (k == "BuildFolder") p.BuildFolder = v;
                    else if (k == "MusicFolder" && !string.IsNullOrEmpty(v)) p.MusicFolder = v;
                    else if (k == "Edition" && int.TryParse(v, out int ed)) p.Edition = ed;
                    else if (k == "Language") p.Language = v;
                }
            }
            catch { }
            return p;
        }

        public static void SavePaths(SavedPaths paths)
        {
            try
            {
                string text = $"GameFolder={paths.GameFolder ?? ""}\r\nBuildFolder={paths.BuildFolder ?? ""}\r\nMusicFolder={paths.MusicFolder ?? ""}\r\nEdition={paths.Edition}\r\nLanguage={paths.Language ?? ""}\r\n";
                File.WriteAllText(SavedPathsFile(), text, new UTF8Encoding(false));
            }
            catch { }
        }

        private static string Sha256File(string file)
        {
            using (var sha = SHA256.Create())
            using (var fs = File.OpenRead(file))
                return BitConverter.ToString(sha.ComputeHash(fs)).Replace("-", "").ToLowerInvariant();
        }

        public static string BackupFiles(string targetDir, IEnumerable<string> files, string label)
        {
            var list = files.Where(File.Exists).Distinct(StringComparer.OrdinalIgnoreCase).ToList();
            if (list.Count == 0) return null;
            string stamp = DateTime.UtcNow.ToString("yyyyMMdd-HHmmss");
            string cleanTarget = RunnerDiscovery.TrimDir(targetDir);
            string root = Path.Combine(Path.GetDirectoryName(cleanTarget) ?? cleanTarget, "_backup", $"{label}-{stamp}");
            var moved = new List<Tuple<string, string>>();
            try
            {
                foreach (string src in list)
                {
                    string sub = Path.GetFileName(Path.GetDirectoryName(src));
                    string dest = Path.Combine(root, sub, Path.GetFileName(src));
                    Directory.CreateDirectory(Path.GetDirectoryName(dest));
                    if (File.Exists(dest)) dest = dest + "." + Guid.NewGuid().ToString("N").Substring(0, 6);
                    File.Move(src, dest);
                    moved.Add(Tuple.Create(src, dest));
                }
                return root;
            }
            catch (Exception ex)
            {
                for (int i = moved.Count - 1; i >= 0; i--)
                {
                    try { File.Move(moved[i].Item2, moved[i].Item1); } catch { }
                }
                throw new IOException("Could not move existing files. Close the game first. " + ex.Message, ex);
            }
        }

        private static void AtomicInstallFile(string source, string target, bool keepPrevious)
        {
            if (File.Exists(target) && Sha256File(source) == Sha256File(target)) return;
            string staged = target + ".installing";
            if (File.Exists(staged)) File.Delete(staged);
            File.Copy(source, staged, false);
            string movedPrev = null;
            try
            {
                if (File.Exists(target))
                {
                    if (keepPrevious)
                    {
                        string prev = target + ".previous";
                        if (File.Exists(prev)) prev = prev + "." + Guid.NewGuid().ToString("N").Substring(0, 6);
                        File.Move(target, prev);
                        movedPrev = prev;
                    }
                    else
                    {
                        string prev = target + ".replacing-" + Guid.NewGuid().ToString("N").Substring(0, 6);
                        File.Move(target, prev);
                        movedPrev = prev;
                    }
                }
                File.Move(staged, target);
                if (!keepPrevious && movedPrev != null && File.Exists(movedPrev))
                {
                    try { File.Delete(movedPrev); } catch { }
                }
            }
            catch
            {
                if (!File.Exists(target) && movedPrev != null && File.Exists(movedPrev))
                {
                    try { File.Move(movedPrev, target); } catch { }
                }
                throw;
            }
            finally
            {
                if (File.Exists(staged)) { try { File.Delete(staged); } catch { } }
            }
        }

        public static void SetKeroseneMusicFolder(string targetDir, string musicFolder)
        {
            if (string.IsNullOrWhiteSpace(musicFolder)) return;
            string full = Path.GetFullPath(musicFolder.Trim().Trim('"'));
            Directory.CreateDirectory(full);
            string valuesPath = Path.Combine(targetDir, "Kerosene", "addons", "local.pranav.spotify-radio", "values.ini");
            Directory.CreateDirectory(Path.GetDirectoryName(valuesPath));
            var lines = File.Exists(valuesPath)
                ? File.ReadAllLines(valuesPath, Encoding.UTF8).ToList()
                : new List<string> { "# Kerosene: values this addon asked to keep (page/label = value)" };
            while (lines.Count > 0 && string.IsNullOrEmpty(lines[lines.Count - 1])) lines.RemoveAt(lines.Count - 1);

            foreach (string key in new[] { "Music Library/Music Folder=", "ViceWave/Music Folder=" })
            {
                int idx = lines.FindIndex(l => l.StartsWith(key, StringComparison.Ordinal));
                if (idx >= 0) lines[idx] = key + full;
                else lines.Add(key + full);
            }
            File.WriteAllText(valuesPath, string.Join("\r\n", lines) + "\r\n", new UTF8Encoding(false));
        }

        internal static string StationFile(string target, string name)
        {
            string local = Path.Combine(target, "ViceWaveStation", name);
            string workshop = Path.Combine(target, "Kerosene", "addons", "local.pranav.spotify-radio", "ViceWaveStation", name);
            return !File.Exists(local) && File.Exists(workshop) ? workshop : local;
        }

        public static string ReadStationName(string targetDir)
        {
            string ini = StationFile(targetDir, "station.ini");
            if (!File.Exists(ini)) return "Vice Spotify";
            foreach (string line in File.ReadAllLines(ini, Encoding.UTF8))
            {
                var m = Regex.Match(line, @"^\s*Name\s*=\s*(.+?)\s*$", RegexOptions.IgnoreCase);
                if (m.Success) return m.Groups[1].Value;
            }
            return "Vice Spotify";
        }

        private static string CheckStationName(string stationName)
        {
            string cleanName = (stationName ?? "").Trim();
            if (string.IsNullOrEmpty(cleanName) || Encoding.UTF8.GetByteCount(cleanName) > 95 || Regex.IsMatch(cleanName, @"[\x00-\x1F\x7F~]"))
                throw new ArgumentException("Station name must be 1 to 95 UTF-8 bytes without control characters or tildes.");
            return cleanName;
        }

        // Moves what BackupFiles put away back to where it was.
        private static void RestoreFiles(string targetDir, string backupRoot)
        {
            if (backupRoot == null || !Directory.Exists(backupRoot)) return;
            string parent = Path.GetDirectoryName(RunnerDiscovery.TrimDir(targetDir)) ?? targetDir;
            foreach (string sub in Directory.GetDirectories(backupRoot))
                foreach (string file in Directory.GetFiles(sub))
                {
                    string home = Path.Combine(parent, Path.GetFileName(sub), Path.GetFileName(file));
                    try { if (!File.Exists(home)) File.Move(file, home); } catch { }
                }
        }

        // WKTT gets its own logo back, and the station's picture goes where the game shows it for ViceWave's own station: swapping it
        // in memory doesn't work on every PC.
        internal static byte[] InstalledArtwork(string target)
        {
            string logo = StationFile(target, "logo.png");
            string original = ResolvePayloadFile(Path.Combine("ViceWaveStation", "logo.png"), Path.Combine("installer", "ViceWaveStation", "logo.png"));
            if (File.Exists(logo) && (original == null || Sha256File(logo) != Sha256File(original)))
                return RadioIconPatcher.LoadIconAsBc1(logo);
            string bc1 = ResolvePayloadFile(Path.Combine("assets", "SpotifyRadioLogo.bc1"), Path.Combine("installer", "assets", "SpotifyRadioLogo.bc1"));
            if (bc1 == null) throw new FileNotFoundException("Default station artwork missing.");
            return File.ReadAllBytes(bc1);
        }

        private static void PlaceIcon(string gameFolder, string targetDir, byte[] bc1, Action<string> onProgress)
        {
            if (string.IsNullOrEmpty(gameFolder)) throw new InvalidDataException(Strings.T("ErrPickGame"));
            string archive = RadioIconPatcher.ArchivePath(gameFolder);
            if (!File.Exists(archive)) throw new FileNotFoundException(Strings.F("MsgIconMissing", archive));
            onProgress?.Invoke("Checking the station's radio-wheel icon...");
            if (!RadioIconPatcher.PlaceIcons(gameFolder, bc1)) throw new InvalidDataException(Strings.T("MsgWkttNoCopy"));
        }

        public static void SaveStationAppearance(string gameFolder, string targetDir, string stationName, string customPngPath, Action<string> onProgress, bool resetToDefault = false)
        {
            string cleanName = CheckStationName(stationName);

            string stationDir = Path.Combine(targetDir, "ViceWaveStation");
            Directory.CreateDirectory(stationDir);
            string iniPath = Path.Combine(stationDir, "station.ini");
            File.WriteAllText(iniPath, $"# ViceWave station name (up to 95 UTF-8 bytes)\r\nName={cleanName}\r\n", new UTF8Encoding(false));

            // The window that changes the name and logo later on.
            string picker = ResolvePayloadFile(Path.Combine("ViceWaveStation", "files", "editor.ps1"), Path.Combine("installer", "ViceWaveStation", "files", "editor.ps1"));
            if (picker != null)
            {
                string from = Path.GetDirectoryName(Path.GetDirectoryName(picker));
                Directory.CreateDirectory(Path.Combine(stationDir, "files"));
                foreach (string name in new[] { "Change name and logo.bat", "README.txt", Path.Combine("files", "editor.ps1"), Path.Combine("files", "default-logo.png") })
                    if (File.Exists(Path.Combine(from, name))) File.Copy(Path.Combine(from, name), Path.Combine(stationDir, name), true);
            }

            string defaultPng = ResolvePayloadFile(Path.Combine("ViceWaveStation", "logo.png"), Path.Combine("installer", "ViceWaveStation", "logo.png"), Path.Combine("assets", "SpotifyRadioLogo.png"));
            string defaultBc1 = ResolvePayloadFile(Path.Combine("assets", "SpotifyRadioLogo.bc1"), Path.Combine("installer", "assets", "SpotifyRadioLogo.bc1"));
            string targetPng = Path.Combine(stationDir, "logo.png");

            byte[] bc1;
            if (resetToDefault)
            {
                if (defaultPng != null && File.Exists(defaultPng))
                    File.Copy(defaultPng, targetPng, true);
                if (defaultBc1 != null && File.Exists(defaultBc1))
                    bc1 = File.ReadAllBytes(defaultBc1);
                else
                    throw new FileNotFoundException("Default radio icon texture (SpotifyRadioLogo.bc1) is missing.");
            }
            else if (!string.IsNullOrEmpty(customPngPath) && File.Exists(customPngPath))
            {
                RadioIconPatcher.LoadIconAsBc1(customPngPath);   // says what is wrong with it before anything changes
                if (!string.Equals(Path.GetFullPath(customPngPath), Path.GetFullPath(targetPng), StringComparison.OrdinalIgnoreCase))
                    File.Copy(customPngPath, targetPng, true);
                if (defaultPng != null && File.Exists(defaultPng) && Sha256File(targetPng) == Sha256File(defaultPng) && defaultBc1 != null)
                    bc1 = File.ReadAllBytes(defaultBc1);
                else
                    bc1 = RadioIconPatcher.LoadIconAsBc1(targetPng);
            }
            else
            {
                string installed = StationFile(targetDir, "logo.png");
                if (!File.Exists(targetPng) && File.Exists(installed)) File.Copy(installed, targetPng);
                else if (!File.Exists(targetPng) && defaultPng != null) File.Copy(defaultPng, targetPng);
                bc1 = null;
                if (File.Exists(targetPng) && defaultPng != null && Sha256File(targetPng) != Sha256File(defaultPng))
                    try { bc1 = RadioIconPatcher.LoadIconAsBc1(targetPng); }
                    catch (InvalidDataException) { }   // ViceWave doesn't use a logo that breaks the rules either
                if (bc1 != null) { }
                else if (defaultBc1 != null)
                    bc1 = File.ReadAllBytes(defaultBc1);
                else
                    throw new FileNotFoundException("Default radio icon texture (SpotifyRadioLogo.bc1) is missing.");
            }

            PlaceIcon(gameFolder, targetDir, bc1, onProgress);
        }

        public static string Install(string gameFolder, string targetDir, ViceWaveEdition edition, string musicFolder, string stationName, string customPngPath, Action<string> onProgress, out string note)
        {
            note = null;
            string cleanTarget = RunnerDiscovery.TrimDir(targetDir);
            var running = RunnerDiscovery.RunningGameProcesses(cleanTarget, gameFolder);
            if (running.Count > 0)
                throw new InvalidOperationException(Strings.F("MsgCloseGame", string.Join(", ", running)));

            var plan = KeroseneInstaller.PlanFor(cleanTarget);
            KeroseneInstaller.CheckReady(plan, edition == ViceWaveEdition.Kerosene);
            string asiName = AsiFor(edition);
            string asiSource = ResolvePayloadFile(asiName, Path.Combine("src", asiName));
            if (string.IsNullOrEmpty(asiSource))
                throw new FileNotFoundException($"Missing {asiName} in the ViceWave installation payload.");

            string parentDir = Path.GetDirectoryName(cleanTarget) ?? cleanTarget;
            CheckStationName(string.IsNullOrWhiteSpace(stationName) ? ReadStationName(cleanTarget) : stationName);

            string helperSrc = ResolvePayloadFile("server-library.mjs", Path.Combine("installer", "server-library.mjs"));
            if (helperSrc != null)
                AtomicInstallFile(helperSrc, Path.Combine(cleanTarget, "server-library.mjs"), false);

            // Game Mixer's packet index was a file of 24 MB. Since 2.1 what it needs is built in, so the old one goes.
            foreach (string folder in new[] { Path.Combine(cleanTarget, "Kerosene", "addons", "local.pranav.spotify-radio"), Path.Combine(cleanTarget, "ViceWaveData") })
                foreach (string index in new[] { "custom-index.lsix", "custom-index.dat" })
                    try { File.Delete(Path.Combine(folder, index)); } catch (Exception ex) when (ex is IOException || ex is UnauthorizedAccessException) { }

            Directory.CreateDirectory(Path.Combine(parentDir, "ViceWaveTools"));

            if (!string.IsNullOrWhiteSpace(musicFolder))
            {
                string fullMusic = Path.GetFullPath(musicFolder.Trim().Trim('"'));
                Directory.CreateDirectory(fullMusic);
                if (edition == ViceWaveEdition.Kerosene)
                {
                    SetKeroseneMusicFolder(cleanTarget, fullMusic);
                }
                else
                {
                    var st = LoadStandaloneSettings(cleanTarget);
                    st.MusicFolder = fullMusic;
                    SaveStandaloneSettings(cleanTarget, st);
                }
            }
            else if (edition != ViceWaveEdition.Kerosene && !File.Exists(Path.Combine(cleanTarget, "ViceWave.ini")))
            {
                SaveStandaloneSettings(cleanTarget, new StandaloneSettings());
            }

            // Last, once everything else is there: back up old conflicting adapters and the other ViceWave editions across target & sibling folders.
            var toBackup = RunnerDiscovery.FindOldAdapters(cleanTarget);
            foreach (string dir in new[] { cleanTarget, Path.Combine(parentDir, "mods"), Path.Combine(parentDir, "plugins") }.Distinct(StringComparer.OrdinalIgnoreCase))
                foreach (string other in AllAsis.Where(name => name != asiName))
                    if (File.Exists(Path.Combine(dir, other))) toBackup.Add(Path.Combine(dir, other));
            string backupDir = toBackup.Count > 0 ? BackupFiles(cleanTarget, toBackup, "vicewave-previous") : null;

            onProgress?.Invoke($"Installing {asiName}...");
            try { AtomicInstallFile(asiSource, Path.Combine(cleanTarget, asiName), true); }
            catch
            {
                RestoreFiles(cleanTarget, backupDir);   // the edition that was there goes on working
                throw;
            }

            // ViceWave is in now. The icon is only a picture: when it can't be placed, the rest still counts.
            try { SaveStationAppearance(gameFolder, cleanTarget, string.IsNullOrWhiteSpace(stationName) ? ReadStationName(cleanTarget) : stationName, customPngPath, onProgress); }
            catch (Exception ex) { note = Strings.F("MsgIconFailed", ex.Message); }

            return backupDir;
        }

        public static StandaloneSettings LoadStandaloneSettings(string targetDir)
        {
            var s = new StandaloneSettings();
            string ini = Path.Combine(targetDir, "ViceWave.ini");
            if (!File.Exists(ini)) return s;

            string section = "";
            using (var sr = new StreamReader(ini, Encoding.UTF8, detectEncodingFromByteOrderMarks: true))
            while (!sr.EndOfStream)
            {
                string raw = sr.ReadLine() ?? "";
                string line = raw.Trim();
                if (string.IsNullOrEmpty(line) || line.StartsWith(";") || line.StartsWith("#")) continue;
                if (line.StartsWith("[") && line.EndsWith("]")) { section = line.Substring(1, line.Length - 2).Trim().ToLowerInvariant(); continue; }
                int eq = line.IndexOf('=');
                if (eq <= 0) continue;
                string key = line.Substring(0, eq).Trim().ToLowerInvariant();
                string val = line.Substring(eq + 1).Trim();
                int iv;
                double dv;
                bool hasInt = int.TryParse(val, NumberStyles.Integer, CultureInfo.InvariantCulture, out iv);
                bool hasDbl = double.TryParse(val, NumberStyles.Float, CultureInfo.InvariantCulture, out dv);

                switch (section + "/" + key)
                {
                    case "vicewave/enabled": if (hasInt) s.Enabled = iv != 0; break;
                    case "vicewave/playon": if (hasInt) s.PlayOn = iv; break;
                    case "vicewave/player": if (hasInt) s.Player = iv; break;
                    case "vicewave/pauseonexit": if (hasInt) s.PauseOnExit = iv != 0; break;
                    case "vicewave/offlinemode": if (hasInt) s.OfflineMode = iv != 0; break;
                    case "vicewave/gamemixer": if (hasInt) s.GameMixer = iv != 0; break;
                    case "vicewave/autoroute": if (hasInt) s.AutoRoute = iv != 0; break;
                    case "vicewave/routeapp": s.RouteApp = val; break;
                    case "vicewave/radiovolume": if (hasInt) s.RadioVolume = iv; break;

                    case "playercard/showcard": if (hasInt) s.ShowCard = iv; break;
                    case "playercard/cardstyle": if (hasInt) s.CardStyle = iv; break;
                    case "playercard/albumartaccent": if (hasInt) s.AlbumArtAccent = iv != 0; break;
                    case "playercard/pillposition": if (hasInt) s.PillPosition = iv; break;
                    case "playercard/cardx": if (hasDbl) s.CardX = dv; break;
                    case "playercard/cardy": if (hasDbl) s.CardY = dv; break;
                    case "playercard/cardsize": if (hasDbl) s.CardSize = dv; break;
                    case "playercard/visualizer": if (hasInt) s.Visualizer = iv != 0; break;

                    case "lyrics/syncedlyrics": if (hasInt) s.SyncedLyrics = iv != 0; break;
                    case "lyrics/findlyricsonline": if (hasInt) s.FindLyricsOnline = iv != 0; break;
                    case "lyrics/lyricslanguage": if (hasInt) s.LyricsLanguage = iv; break;
                    case "lyrics/lyricsx": if (hasDbl) s.LyricsX = dv; break;
                    case "lyrics/lyricsy": if (hasDbl) s.LyricsY = dv; break;
                    case "lyrics/lyricssize": if (hasInt) s.LyricsSize = iv; break;

                    case "radiowheel/wheelcontrols": if (hasInt) s.WheelControls = iv; break;
                    case "radiowheel/controlspanel": if (hasInt) s.ControlsPanel = iv != 0; break;
                    case "radiowheel/trackandartist": if (hasInt) s.TrackAndArtist = iv != 0; break;
                    case "radiowheel/seekstrip": if (hasInt) s.SeekStrip = iv != 0; break;
                    case "radiowheel/seekstripy": if (hasDbl) s.SeekStripY = dv; break;
                    case "radiowheel/triggerseeking": if (hasInt) s.TriggerSeeking = iv != 0; break;
                    case "radiowheel/seekstep": if (hasInt) s.SeekStep = iv; break;

                    case "shortcuts/stickshortcuts": if (hasInt) s.StickShortcuts = iv != 0; break;
                    case "shortcuts/keyboardshortcuts": if (hasInt) s.KeyboardShortcuts = iv != 0; break;
                    case "shortcuts/volumestep": if (hasInt) s.VolumeStep = iv; break;
                    case "shortcuts/pausewhenunfocused": if (hasInt) s.PauseWhenUnfocused = iv != 0; break;

                    case "musiclibrary/musicfolder": s.MusicFolder = val; break;
                    case "musiclibrary/shuffle": if (hasInt) s.Shuffle = iv != 0; break;
                    case "musiclibrary/crossfade": if (hasInt) s.Crossfade = iv; break;
                    case "musiclibrary/dynamicmood": if (hasInt) s.DynamicMood = iv != 0; break;
                    case "musiclibrary/rememberposition": if (hasInt) s.RememberPosition = iv != 0; break;
                    case "musiclibrary/radioclock": if (hasInt) s.RadioClock = iv != 0; break;
                    case "musiclibrary/leveltracks": if (hasInt) s.LevelTracks = iv != 0; break;
                    case "musiclibrary/loudnesstarget": if (hasInt) s.LoudnessTarget = iv; break;
                    case "musiclibrary/repeatcount": if (hasInt) s.RepeatCount = iv; break;

                    case "onfoot/radioproprange": if (hasInt) s.RadioPropRange = iv; break;
                }
            }
            return s;
        }

        // The values of `changes` in `text`; every line it says nothing about stays (settings made in the game, comments).
        public static string MergeIni(string text, string changes)
        {
            List<string> Lines(string t) => t.Replace("\r\n", "\n").Split('\n').ToList();
            var lines = Lines(text);
            while (lines.Count > 0 && lines[lines.Count - 1].Trim() == "") lines.RemoveAt(lines.Count - 1);
            string section = "";
            foreach (string line in Lines(changes))
            {
                string t = line.Trim();
                if (t.StartsWith("[") && t.EndsWith("]")) { section = t; continue; }
                int eq = t.IndexOf('=');
                if (eq <= 0 || t[0] == ';' || t[0] == '#') continue;
                string key = t.Substring(0, eq);
                int head = lines.FindIndex(l => string.Equals(l.Trim(), section, StringComparison.OrdinalIgnoreCase));
                if (head < 0) { lines.Add(""); lines.Add(section); lines.Add(t); continue; }
                int last = head, at = -1;
                for (int i = head + 1; i < lines.Count && !lines[i].TrimStart().StartsWith("["); i++)
                {
                    if (lines[i].Trim() != "") last = i;
                    int e = lines[i].IndexOf('=');
                    if (e > 0 && string.Equals(lines[i].Substring(0, e).Trim(), key, StringComparison.OrdinalIgnoreCase)) { at = i; break; }
                }
                if (at >= 0) lines[at] = t; else lines.Insert(last + 1, t);
            }
            return string.Join("\r\n", lines) + "\r\n";
        }

        private static IEnumerable<string> KeroseneValues(string targetDir)
        {
            string file = Path.Combine(targetDir, "Kerosene", "addons", "local.pranav.spotify-radio", "values.ini");
            try { return File.Exists(file) ? File.ReadAllLines(file, Encoding.UTF8) : new string[0]; } catch { return new string[0]; }
        }

        // The music folder that build uses now: the edition's own setting, else the other edition's. Null: none yet.
        public static string ReadMusicFolder(string targetDir, ViceWaveEdition edition)
        {
            string kerosene = null;
            foreach (string key in new[] { "Music Library/Music Folder=", "ViceWave/Music Folder=" })
                kerosene = kerosene ?? KeroseneValues(targetDir).FirstOrDefault(l => l.StartsWith(key, StringComparison.Ordinal) && l.Length > key.Length)?.Substring(key.Length);
            string own = null;
            try { own = LoadStandaloneSettings(targetDir).MusicFolder; } catch { }
            if (string.IsNullOrWhiteSpace(own)) own = null;
            return edition == ViceWaveEdition.Kerosene ? kerosene ?? own : own ?? kerosene;
        }

        // Offline Mode is on in that build: setup then asks no server anything by itself.
        public static bool OfflineWanted(string targetDir)
        {
            if (string.IsNullOrEmpty(targetDir)) return false;
            if (File.Exists(Path.Combine(targetDir, StandaloneAsi)) || File.Exists(Path.Combine(targetDir, ViseAsi))) { try { return LoadStandaloneSettings(targetDir).OfflineMode; } catch { return false; } }
            return KeroseneValues(targetDir).Any(l => l.Trim() == "ViceWave/Offline Mode=1");
        }

        public static void SaveStandaloneSettings(string targetDir, StandaloneSettings s)
        {
            Directory.CreateDirectory(targetDir);
            string ini = Path.Combine(targetDir, "ViceWave.ini");
            string before = File.Exists(ini) ? File.ReadAllText(ini, Encoding.UTF8) : null;
            int B(bool v) => v ? 1 : 0;
            string F(double v) => v.ToString("0.0", CultureInfo.InvariantCulture);
            var sb = new StringBuilder();
            sb.AppendLine("; ViceWave Standalone (No Kerosene required)");
            sb.AppendLine("; Press Ctrl+F7 or RB+D-Pad Down in-game for the live editor. Changes reload within 2s.");
            sb.AppendLine();
            sb.AppendLine("[ViceWave]");
            sb.AppendLine($"Enabled={B(s.Enabled)}");
            sb.AppendLine($"PlayOn={s.PlayOn}");
            sb.AppendLine($"Player={s.Player}");
            sb.AppendLine($"PauseOnExit={B(s.PauseOnExit)}");
            sb.AppendLine($"OfflineMode={B(s.OfflineMode)}");
            sb.AppendLine($"GameMixer={B(s.GameMixer)}");
            sb.AppendLine($"AutoRoute={B(s.AutoRoute)}");
            sb.AppendLine($"RouteApp={s.RouteApp ?? ""}");
            sb.AppendLine($"RadioVolume={s.RadioVolume}");
            sb.AppendLine();
            sb.AppendLine("[PlayerCard]");
            sb.AppendLine($"ShowCard={s.ShowCard}");
            sb.AppendLine($"CardStyle={s.CardStyle}");
            sb.AppendLine($"AlbumArtAccent={B(s.AlbumArtAccent)}");
            sb.AppendLine($"PillPosition={s.PillPosition}");
            sb.AppendLine($"CardX={F(s.CardX)}");
            sb.AppendLine($"CardY={F(s.CardY)}");
            sb.AppendLine($"CardSize={F(s.CardSize)}");
            sb.AppendLine($"Visualizer={B(s.Visualizer)}");
            sb.AppendLine();
            sb.AppendLine("[Lyrics]");
            sb.AppendLine($"SyncedLyrics={B(s.SyncedLyrics)}");
            sb.AppendLine($"FindLyricsOnline={B(s.FindLyricsOnline)}");
            sb.AppendLine($"LyricsLanguage={s.LyricsLanguage}");
            sb.AppendLine($"LyricsX={F(s.LyricsX)}");
            sb.AppendLine($"LyricsY={F(s.LyricsY)}");
            sb.AppendLine($"LyricsSize={s.LyricsSize}");
            sb.AppendLine();
            sb.AppendLine("[RadioWheel]");
            sb.AppendLine($"WheelControls={s.WheelControls}");
            sb.AppendLine($"ControlsPanel={B(s.ControlsPanel)}");
            sb.AppendLine($"TrackAndArtist={B(s.TrackAndArtist)}");
            sb.AppendLine($"SeekStrip={B(s.SeekStrip)}");
            sb.AppendLine($"SeekStripY={F(s.SeekStripY)}");
            sb.AppendLine($"TriggerSeeking={B(s.TriggerSeeking)}");
            sb.AppendLine($"SeekStep={s.SeekStep}");
            sb.AppendLine();
            sb.AppendLine("[Shortcuts]");
            sb.AppendLine($"StickShortcuts={B(s.StickShortcuts)}");
            sb.AppendLine($"KeyboardShortcuts={B(s.KeyboardShortcuts)}");
            sb.AppendLine($"VolumeStep={s.VolumeStep}");
            sb.AppendLine($"PauseWhenUnfocused={B(s.PauseWhenUnfocused)}");
            sb.AppendLine();
            sb.AppendLine("[MusicLibrary]");
            sb.AppendLine($"MusicFolder={s.MusicFolder ?? ""}");
            sb.AppendLine($"Shuffle={B(s.Shuffle)}");
            sb.AppendLine($"Crossfade={s.Crossfade}");
            sb.AppendLine($"DynamicMood={B(s.DynamicMood)}");
            sb.AppendLine($"RememberPosition={B(s.RememberPosition)}");
            sb.AppendLine($"RadioClock={B(s.RadioClock)}");
            sb.AppendLine($"LevelTracks={B(s.LevelTracks)}");
            sb.AppendLine($"LoudnessTarget={s.LoudnessTarget}");
            sb.AppendLine($"RepeatCount={s.RepeatCount}");
            sb.AppendLine();
            sb.AppendLine("[OnFoot]");
            sb.AppendLine($"RadioPropRange={s.RadioPropRange}");
            string tmp = ini + ".tmp";
            File.WriteAllText(tmp, before == null ? sb.ToString() : MergeIni(before, sb.ToString()), new UTF8Encoding(false));
            if (File.Exists(ini)) File.Replace(tmp, ini, null, true);
            else File.Move(tmp, ini);
        }

        public static string ExportDiagnosticLog(string gameFolder, string targetDir)
        {
            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            string outFile = Path.Combine(desktop, $"ViceWave-log-{DateTime.Now:yyyyMMdd-HHmmss}.txt");
            File.WriteAllText(outFile, BuildReport(gameFolder, targetDir), new UTF8Encoding(false));
            return outFile;
        }

        public static string BuildReport(string gameFolder, string targetDir)
        {
            var sb = new StringBuilder();
            sb.AppendLine($"ViceWave {UpdateService.CurrentVersion} diagnostic log");
            sb.AppendLine("Made: " + DateTime.UtcNow.ToString("O"));
            sb.AppendLine("OS: " + Environment.OSVersion);
            sb.AppendLine("Game folder: " + (gameFolder ?? "(unset)"));
            sb.AppendLine("Target folder: " + (targetDir ?? "(unset)"));
            try { sb.AppendLine("Station artwork: " + RadioIconPatcher.StationPictureStatus(gameFolder)); }
            catch (Exception ex) { sb.AppendLine("Station artwork unreadable: " + ex.Message); }
            if (!string.IsNullOrEmpty(targetDir))
                sb.AppendLine("Detected build: " + RunnerDiscovery.DetectBuildName(targetDir));
            sb.AppendLine();

            if (!string.IsNullOrEmpty(targetDir) && Directory.Exists(targetDir))
            {
                foreach (string name in AllAsis)
                {
                    string p = Path.Combine(targetDir, name);
                    if (File.Exists(p))
                    {
                        var fi = new FileInfo(p);
                        sb.AppendLine($"Installed: {p} ({fi.Length} bytes, sha256 {Sha256File(p)})");
                    }
                }
                string hook = RunnerDiscovery.ViceHookFor(targetDir);
                if (hook != null)
                {
                    string version = OfficialReleases.ViceHookVersion(hook, out bool official);
                    sb.AppendLine($"ViceHook: {version ?? "unknown version"}{(official ? "" : " (not ViceHook's own, VISE's perhaps)")}, {hook}");
                }
                string kerosene = RunnerDiscovery.ReadKeroseneVersion(targetDir);
                if (kerosene != null) sb.AppendLine("Kerosene: " + kerosene);
                sb.AppendLine();

                string parent = Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir;
                var logs = new[]
                {
                    Path.Combine(targetDir, "ViceHook.log"),
                    Path.Combine(parent, "ViceHook.log"),
                    Path.Combine(parent, "mods", "ViceHook.log"),
                    Path.Combine(parent, "vise.log")
                }.Distinct(StringComparer.OrdinalIgnoreCase).Where(File.Exists).ToList();

                var rx = new Regex(@"^\s*(?:\[(?:\d{1,2}(?::\d{2}){0,2}(?:\.\d+)?|TRACE|DEBUG|INFO|WARN(?:ING)?|ERR(?:OR)?|FATAL)\]\s*)*vicewave:", RegexOptions.IgnoreCase);
                // A long drive can push the entire mixer history out of the last 500 lines.
                // Keep a bounded, chronological excerpt and avoid loading the whole runner log.
                var mixer = new Regex(@"vicewave: (game mixer:|station icon:|its own station|WKTT replaced|taking WKTT|station still waiting|this game build|car radio switched)", RegexOptions.IgnoreCase);
                foreach (string logFile in logs)
                {
                    var recent = new Queue<string>();
                    var setup = new List<string>();
                    var earlier = new Queue<string>();
                    long count = 0;
                    using (var fs = new FileStream(logFile, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                    using (var sr = new StreamReader(fs, Encoding.UTF8))
                    {
                        while (sr.ReadLine() is string line)
                        {
                            ++count;
                            if (!rx.IsMatch(line)) continue;
                            recent.Enqueue(line);
                            if (recent.Count <= 500) continue;
                            string old = recent.Dequeue();
                            if (!mixer.IsMatch(old)) continue;
                            if (setup.Count < 12) setup.Add(old);
                            else
                            {
                                earlier.Enqueue(old);
                                if (earlier.Count > 80) earlier.Dequeue();
                            }
                        }
                    }
                    sb.AppendLine($"== {Path.GetFileName(logFile)} ({logFile}) [{count} lines] ==");
                    foreach (string l in setup.Concat(earlier).Concat(recent)) sb.AppendLine("  " + l);
                    sb.AppendLine();
                }
                if (logs.Count == 0)
                    sb.AppendLine("== No ViceHook.log or vise.log found yet (launch the game once first). ==");
            }

            sb.AppendLine("Review this report for personal details before sharing.");
            return Regex.Replace(sb.ToString(), @"([\\/]+Users[\\/]+)[^\\/\r\n]+", "$1<user>", RegexOptions.IgnoreCase);
        }

        public static bool UninstallFromBuild(string gameFolder, string targetDir)
        {
            var running = RunnerDiscovery.RunningGameProcesses(targetDir, gameFolder);
            if (running.Count > 0)
                throw new InvalidOperationException(Strings.F("MsgCloseGame", string.Join(", ", running)));

            if (!string.IsNullOrEmpty(targetDir) && Directory.Exists(targetDir))
            {
                foreach (string file in Directory.GetFiles(targetDir))
                {
                    string name = Path.GetFileName(file);
                    if (AllAsis.Any(asi => name.Equals(asi, StringComparison.OrdinalIgnoreCase) ||
                            name.StartsWith(asi + ".previous", StringComparison.OrdinalIgnoreCase)) ||
                        name.Equals("server-library.mjs", StringComparison.OrdinalIgnoreCase))
                    {
                        File.Delete(file);
                    }
                }
            }
            if (string.IsNullOrEmpty(gameFolder)) return false;
            bool station = RadioIconPatcher.RestoreStationPicture(gameFolder);
            return RadioIconPatcher.RestoreRadioIcon(gameFolder) || station;
        }
    }
}
