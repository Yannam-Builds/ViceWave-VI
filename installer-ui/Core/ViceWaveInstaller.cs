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
            string root = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir, "_backup", $"{label}-{stamp}");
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
            try
            {
                if (File.Exists(target))
                {
                    if (keepPrevious)
                    {
                        string prev = target + ".previous";
                        if (File.Exists(prev)) prev = prev + "." + Guid.NewGuid().ToString("N").Substring(0, 6);
                        File.Move(target, prev);
                    }
                    else
                    {
                        File.Delete(target);
                    }
                }
                File.Move(staged, target);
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

        public static string ReadStationName(string targetDir)
        {
            string ini = Path.Combine(targetDir, "ViceWaveStation", "station.ini");
            if (!File.Exists(ini)) return "Vice Spotify";
            foreach (string line in File.ReadAllLines(ini, Encoding.UTF8))
            {
                var m = Regex.Match(line, @"^\s*Name\s*=\s*(.+?)\s*$", RegexOptions.IgnoreCase);
                if (m.Success) return m.Groups[1].Value;
            }
            return "Vice Spotify";
        }

        public static void SaveStationAppearance(string gameFolder, string targetDir, string stationName, string customPngPath, Action<string> onProgress)
        {
            string cleanName = (stationName ?? "").Trim();
            if (string.IsNullOrEmpty(cleanName) || Encoding.UTF8.GetByteCount(cleanName) > 95 || Regex.IsMatch(cleanName, @"[\x00-\x1F\x7F~]"))
                throw new ArgumentException("Station name must be 1 to 95 UTF-8 bytes without control characters or tildes.");

            string stationDir = Path.Combine(targetDir, "ViceWaveStation");
            Directory.CreateDirectory(stationDir);
            string iniPath = Path.Combine(stationDir, "station.ini");
            File.WriteAllText(iniPath, $"# ViceWave station name (up to 95 UTF-8 bytes)\r\nName={cleanName}\r\n", new UTF8Encoding(false));

            string defaultPng = ResolvePayloadFile(Path.Combine("ViceWaveStation", "logo.png"), Path.Combine("installer", "ViceWaveStation", "logo.png"), Path.Combine("assets", "SpotifyRadioLogo.png"));
            string defaultBc1 = ResolvePayloadFile(Path.Combine("assets", "SpotifyRadioLogo.bc1"), Path.Combine("installer", "assets", "SpotifyRadioLogo.bc1"));
            string targetPng = Path.Combine(stationDir, "logo.png");

            byte[] bc1;
            if (!string.IsNullOrEmpty(customPngPath) && File.Exists(customPngPath))
            {
                if (!string.Equals(Path.GetFullPath(customPngPath), Path.GetFullPath(targetPng), StringComparison.OrdinalIgnoreCase))
                    File.Copy(customPngPath, targetPng, true);
                if (defaultPng != null && File.Exists(defaultPng) && Sha256File(targetPng) == Sha256File(defaultPng) && defaultBc1 != null)
                    bc1 = File.ReadAllBytes(defaultBc1);
                else
                    bc1 = RadioIconPatcher.LoadIconAsBc1(targetPng);
            }
            else
            {
                if (!File.Exists(targetPng) && defaultPng != null) File.Copy(defaultPng, targetPng, true);
                if (File.Exists(targetPng) && defaultPng != null && Sha256File(targetPng) != Sha256File(defaultPng))
                    bc1 = RadioIconPatcher.LoadIconAsBc1(targetPng);
                else if (defaultBc1 != null)
                    bc1 = File.ReadAllBytes(defaultBc1);
                else
                    throw new FileNotFoundException("Default radio icon texture (SpotifyRadioLogo.bc1) is missing.");
            }

            if (!string.IsNullOrEmpty(gameFolder) && File.Exists(RadioIconPatcher.ArchivePath(gameFolder)))
            {
                onProgress?.Invoke("Updating WKTT radio-wheel icon in ttdb_ui.ttpf...");
                RadioIconPatcher.InstallRadioIcon(gameFolder, bc1);
            }
        }

        public static string Install(string gameFolder, string targetDir, ViceWaveEdition edition, string musicFolder, string stationName, string customPngPath, Action<string> onProgress)
        {
            var running = RunnerDiscovery.RunningGameProcesses(targetDir);
            if (running.Count > 0)
                throw new InvalidOperationException($"Close the game first ({string.Join(", ", running)} is running).");

            // Back up old conflicting adapters and the opposite ViceWave edition so both never run at once.
            var toBackup = RunnerDiscovery.FindOldAdapters(targetDir);
            string oppositeAsi = Path.Combine(targetDir, edition == ViceWaveEdition.Kerosene ? StandaloneAsi : KeroseneAsi);
            if (File.Exists(oppositeAsi)) toBackup.Add(oppositeAsi);
            string backupDir = toBackup.Count > 0 ? BackupFiles(targetDir, toBackup, "vicewave-previous") : null;

            string asiName = edition == ViceWaveEdition.Kerosene ? KeroseneAsi : StandaloneAsi;
            string asiSource = ResolvePayloadFile(asiName, Path.Combine("src", asiName));
            if (string.IsNullOrEmpty(asiSource))
                throw new FileNotFoundException($"Missing {asiName} in the ViceWave installation payload.");

            onProgress?.Invoke($"Installing {asiName}...");
            AtomicInstallFile(asiSource, Path.Combine(targetDir, asiName), true);

            string helperSrc = ResolvePayloadFile("server-library.mjs", Path.Combine("installer", "server-library.mjs"));
            if (helperSrc != null)
                AtomicInstallFile(helperSrc, Path.Combine(targetDir, "server-library.mjs"), false);

            string idxSource = ResolvePayloadFile(Path.Combine("data", "custom-index.lsix"), Path.Combine("installer", "data", "custom-index.lsix"));
            if (idxSource != null)
            {
                onProgress?.Invoke("Installing Game Mixer packet index...");
                string idxDest = edition == ViceWaveEdition.Kerosene
                    ? Path.Combine(targetDir, "Kerosene", "addons", "local.pranav.spotify-radio", "custom-index.lsix")
                    : Path.Combine(targetDir, "ViceWaveData", "custom-index.lsix");
                Directory.CreateDirectory(Path.GetDirectoryName(idxDest));
                if (!File.Exists(idxDest) || new FileInfo(idxDest).Length < new FileInfo(idxSource).Length)
                    AtomicInstallFile(idxSource, idxDest, false);
            }

            Directory.CreateDirectory(Path.Combine(Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir, "ViceWaveTools"));

            if (!string.IsNullOrWhiteSpace(musicFolder))
            {
                string fullMusic = Path.GetFullPath(musicFolder.Trim().Trim('"'));
                Directory.CreateDirectory(fullMusic);
                if (edition == ViceWaveEdition.Kerosene)
                {
                    SetKeroseneMusicFolder(targetDir, fullMusic);
                }
                else
                {
                    var st = LoadStandaloneSettings(targetDir);
                    st.MusicFolder = fullMusic;
                    SaveStandaloneSettings(targetDir, st);
                }
            }
            else if (edition == ViceWaveEdition.Standalone && !File.Exists(Path.Combine(targetDir, "ViceWave.ini")))
            {
                SaveStandaloneSettings(targetDir, new StandaloneSettings());
            }

            SaveStationAppearance(gameFolder, targetDir, string.IsNullOrWhiteSpace(stationName) ? ReadStationName(targetDir) : stationName, customPngPath, onProgress);

            return backupDir;
        }

        public static StandaloneSettings LoadStandaloneSettings(string targetDir)
        {
            var s = new StandaloneSettings();
            string ini = Path.Combine(targetDir, "ViceWave.ini");
            if (!File.Exists(ini)) return s;

            string section = "";
            foreach (string raw in File.ReadAllLines(ini, Encoding.UTF8))
            {
                string line = raw.Trim();
                if (string.IsNullOrEmpty(line) || line.StartsWith(";") || line.StartsWith("#")) continue;
                if (line.StartsWith("[") && line.EndsWith("]")) { section = line.Substring(1, line.Length - 2).Trim(); continue; }
                int eq = line.IndexOf('=');
                if (eq <= 0) continue;
                string key = line.Substring(0, eq).Trim();
                string val = line.Substring(eq + 1).Trim();
                int iv;
                double dv;
                bool hasInt = int.TryParse(val, NumberStyles.Integer, CultureInfo.InvariantCulture, out iv);
                bool hasDbl = double.TryParse(val, NumberStyles.Float, CultureInfo.InvariantCulture, out dv);

                switch (section + "/" + key)
                {
                    case "ViceWave/Enabled": if (hasInt) s.Enabled = iv != 0; break;
                    case "ViceWave/PlayOn": if (hasInt) s.PlayOn = iv; break;
                    case "ViceWave/Player": if (hasInt) s.Player = iv; break;
                    case "ViceWave/PauseOnExit": if (hasInt) s.PauseOnExit = iv != 0; break;
                    case "ViceWave/GameMixer": if (hasInt) s.GameMixer = iv != 0; break;
                    case "ViceWave/AutoRoute": if (hasInt) s.AutoRoute = iv != 0; break;
                    case "ViceWave/RouteApp": s.RouteApp = val; break;
                    case "ViceWave/RadioVolume": if (hasInt) s.RadioVolume = iv; break;

                    case "PlayerCard/ShowCard": if (hasInt) s.ShowCard = iv; break;
                    case "PlayerCard/CardStyle": if (hasInt) s.CardStyle = iv; break;
                    case "PlayerCard/AlbumArtAccent": if (hasInt) s.AlbumArtAccent = iv != 0; break;
                    case "PlayerCard/PillPosition": if (hasInt) s.PillPosition = iv; break;
                    case "PlayerCard/CardX": if (hasDbl) s.CardX = dv; break;
                    case "PlayerCard/CardY": if (hasDbl) s.CardY = dv; break;
                    case "PlayerCard/CardSize": if (hasDbl) s.CardSize = dv; break;
                    case "PlayerCard/Visualizer": if (hasInt) s.Visualizer = iv != 0; break;

                    case "Lyrics/SyncedLyrics": if (hasInt) s.SyncedLyrics = iv != 0; break;
                    case "Lyrics/FindLyricsOnline": if (hasInt) s.FindLyricsOnline = iv != 0; break;
                    case "Lyrics/LyricsLanguage": if (hasInt) s.LyricsLanguage = iv; break;
                    case "Lyrics/LyricsX": if (hasDbl) s.LyricsX = dv; break;
                    case "Lyrics/LyricsY": if (hasDbl) s.LyricsY = dv; break;
                    case "Lyrics/LyricsSize": if (hasInt) s.LyricsSize = iv; break;

                    case "RadioWheel/WheelControls": if (hasInt) s.WheelControls = iv; break;
                    case "RadioWheel/ControlsPanel": if (hasInt) s.ControlsPanel = iv != 0; break;
                    case "RadioWheel/TrackAndArtist": if (hasInt) s.TrackAndArtist = iv != 0; break;
                    case "RadioWheel/SeekStrip": if (hasInt) s.SeekStrip = iv != 0; break;
                    case "RadioWheel/SeekStripY": if (hasDbl) s.SeekStripY = dv; break;
                    case "RadioWheel/TriggerSeeking": if (hasInt) s.TriggerSeeking = iv != 0; break;
                    case "RadioWheel/SeekStep": if (hasInt) s.SeekStep = iv; break;

                    case "Shortcuts/StickShortcuts": if (hasInt) s.StickShortcuts = iv != 0; break;
                    case "Shortcuts/KeyboardShortcuts": if (hasInt) s.KeyboardShortcuts = iv != 0; break;
                    case "Shortcuts/VolumeStep": if (hasInt) s.VolumeStep = iv; break;
                    case "Shortcuts/PauseWhenUnfocused": if (hasInt) s.PauseWhenUnfocused = iv != 0; break;

                    case "MusicLibrary/MusicFolder": s.MusicFolder = val; break;
                    case "MusicLibrary/Shuffle": if (hasInt) s.Shuffle = iv != 0; break;
                    case "MusicLibrary/Crossfade": if (hasInt) s.Crossfade = iv; break;
                    case "MusicLibrary/DynamicMood": if (hasInt) s.DynamicMood = iv != 0; break;
                    case "MusicLibrary/RememberPosition": if (hasInt) s.RememberPosition = iv != 0; break;
                    case "MusicLibrary/RadioClock": if (hasInt) s.RadioClock = iv != 0; break;
                    case "MusicLibrary/LevelTracks": if (hasInt) s.LevelTracks = iv != 0; break;
                    case "MusicLibrary/LoudnessTarget": if (hasInt) s.LoudnessTarget = iv; break;
                    case "MusicLibrary/RepeatCount": if (hasInt) s.RepeatCount = iv; break;

                    case "OnFoot/RadioPropRange": if (hasInt) s.RadioPropRange = iv; break;
                }
            }
            return s;
        }

        public static void SaveStandaloneSettings(string targetDir, StandaloneSettings s)
        {
            Directory.CreateDirectory(targetDir);
            string ini = Path.Combine(targetDir, "ViceWave.ini");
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
            File.WriteAllText(ini, sb.ToString(), new UTF8Encoding(false));
        }

        public static string ExportDiagnosticLog(string gameFolder, string targetDir)
        {
            var sb = new StringBuilder();
            sb.AppendLine("ViceWave 1.7.0 diagnostic log");
            sb.AppendLine("Made: " + DateTime.UtcNow.ToString("O"));
            sb.AppendLine("OS: " + Environment.OSVersion);
            sb.AppendLine("Game folder: " + (gameFolder ?? "(unset)"));
            sb.AppendLine("Target folder: " + (targetDir ?? "(unset)"));
            if (!string.IsNullOrEmpty(targetDir))
                sb.AppendLine("Detected build: " + RunnerDiscovery.DetectBuildName(targetDir));
            sb.AppendLine();

            if (!string.IsNullOrEmpty(targetDir) && Directory.Exists(targetDir))
            {
                foreach (string name in new[] { KeroseneAsi, StandaloneAsi })
                {
                    string p = Path.Combine(targetDir, name);
                    if (File.Exists(p))
                    {
                        var fi = new FileInfo(p);
                        sb.AppendLine($"Installed: {p} ({fi.Length} bytes, sha256 {Sha256File(p)})");
                    }
                }
                sb.AppendLine();

                string parent = Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir;
                var logs = new[]
                {
                    Path.Combine(targetDir, "ViceHook.log"),
                    Path.Combine(parent, "ViceHook.log"),
                    Path.Combine(parent, "vise.log")
                }.Distinct(StringComparer.OrdinalIgnoreCase).Where(File.Exists).ToList();

                var rx = new Regex(@"vicewave|spotify radio|spotify-radio|\[Kerosene\]|plugin .* loaded|loaded plain ASI|ViceHook|error|fail|crash", RegexOptions.IgnoreCase);
                foreach (string logFile in logs)
                {
                    string[] lines = File.ReadAllLines(logFile, Encoding.UTF8);
                    sb.AppendLine($"== {Path.GetFileName(logFile)} ({logFile}) [{lines.Length} lines] ==");
                    foreach (string l in lines.Where(x => rx.IsMatch(x)).Reverse().Take(500).Reverse())
                        sb.AppendLine("  " + l);
                    sb.AppendLine();
                }
                if (logs.Count == 0)
                    sb.AppendLine("== No ViceHook.log or vise.log found yet (launch the game once first). ==");
            }

            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            string outFile = Path.Combine(desktop, $"ViceWave-log-{DateTime.Now:yyyyMMdd-HHmmss}.txt");
            File.WriteAllText(outFile, sb.ToString(), new UTF8Encoding(false));
            return outFile;
        }

        public static bool UninstallFromBuild(string gameFolder, string targetDir)
        {
            var running = RunnerDiscovery.RunningGameProcesses(targetDir);
            if (running.Count > 0)
                throw new InvalidOperationException($"Close the game first ({string.Join(", ", running)} is running).");

            if (!string.IsNullOrEmpty(targetDir) && Directory.Exists(targetDir))
            {
                foreach (string file in Directory.GetFiles(targetDir))
                {
                    string name = Path.GetFileName(file);
                    if (name.Equals(KeroseneAsi, StringComparison.OrdinalIgnoreCase) ||
                        name.StartsWith(KeroseneAsi + ".previous", StringComparison.OrdinalIgnoreCase) ||
                        name.Equals(StandaloneAsi, StringComparison.OrdinalIgnoreCase) ||
                        name.StartsWith(StandaloneAsi + ".previous", StringComparison.OrdinalIgnoreCase) ||
                        name.Equals("server-library.mjs", StringComparison.OrdinalIgnoreCase))
                    {
                        File.Delete(file);
                    }
                }
            }
            return !string.IsNullOrEmpty(gameFolder) && RadioIconPatcher.RestoreRadioIcon(gameFolder);
        }

        public static bool FindToolOnPath(string exeName, string targetDir)
        {
            var dirs = new List<string>();
            if (!string.IsNullOrEmpty(targetDir))
            {
                string buildRoot = Path.GetDirectoryName(Path.GetFullPath(targetDir)) ?? targetDir;
                dirs.Add(Path.Combine(buildRoot, "ViceWaveTools"));
            }

            foreach (var scope in new[] { EnvironmentVariableTarget.Process, EnvironmentVariableTarget.User, EnvironmentVariableTarget.Machine })
            {
                try
                {
                    string p = Environment.GetEnvironmentVariable("PATH", scope) ?? "";
                    dirs.AddRange(p.Split(Path.PathSeparator));
                }
                catch { }
            }

            string localApp = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
            string userProfile = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
            string progFiles = Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles);
            string progData = Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData);

            if (!string.IsNullOrEmpty(localApp))
            {
                dirs.Add(Path.Combine(localApp, "Microsoft", "WinGet", "Links"));
                dirs.Add(Path.Combine(localApp, "Microsoft", "WindowsApps"));
                dirs.Add(Path.Combine(localApp, "Programs", "yt-dlp"));
            }
            if (!string.IsNullOrEmpty(userProfile))
                dirs.Add(Path.Combine(userProfile, "scoop", "shims"));
            if (!string.IsNullOrEmpty(progData))
                dirs.Add(Path.Combine(progData, "chocolatey", "bin"));
            dirs.Add(@"C:\ffmpeg\bin");
            if (!string.IsNullOrEmpty(progFiles))
            {
                dirs.Add(Path.Combine(progFiles, "ffmpeg", "bin"));
                dirs.Add(Path.Combine(progFiles, "yt-dlp"));
            }

            if (!string.IsNullOrEmpty(localApp))
            {
                string wgPkgs = Path.Combine(localApp, "Microsoft", "WinGet", "Packages");
                if (Directory.Exists(wgPkgs))
                {
                    try
                    {
                        foreach (string pkg in Directory.GetDirectories(wgPkgs))
                        {
                            string name = Path.GetFileName(pkg);
                            if (name.IndexOf("ffmpeg", StringComparison.OrdinalIgnoreCase) < 0 &&
                                name.IndexOf("yt-dlp", StringComparison.OrdinalIgnoreCase) < 0)
                                continue;
                            dirs.Add(pkg);
                            try
                            {
                                foreach (string sub in Directory.GetDirectories(pkg))
                                {
                                    dirs.Add(sub);
                                    dirs.Add(Path.Combine(sub, "bin"));
                                }
                            }
                            catch { }
                        }
                    }
                    catch { }
                }
            }

            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string raw in dirs)
            {
                string dir = (raw ?? "").Trim().Trim('"');
                if (string.IsNullOrWhiteSpace(dir) || !seen.Add(dir)) continue;
                try
                {
                    if (File.Exists(Path.Combine(dir, exeName))) return true;
                }
                catch { }
            }
            return false;
        }
    }
}
