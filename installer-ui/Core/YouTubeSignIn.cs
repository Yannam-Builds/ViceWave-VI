using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace ViceWaveStudio.Core
{
    public enum SignInMode { Off, Firefox, File, Custom }

    // The YouTube sign-in for imports: one line in <build>\ViceWaveTools\yt-dlp.conf, which the game hands to yt-dlp.
    // The .bat setup writes the same file (installer-extras.mjs).
    public static class YouTubeSignIn
    {
        private const string CookiesName = "youtube-cookies.txt";
        // Windows hides ".txt", so a file named by hand often ends up with it twice.
        private static readonly string[] CookieNames = { CookiesName, CookiesName + ".txt", "youtube-cookies", "www.youtube.com_cookies.txt", "youtube.com_cookies.txt", "cookies.txt", "cookies.txt.txt" };

        private static string ConfigFile(string targetDir) => Path.Combine(OfficialReleases.ToolsFolder(targetDir), "yt-dlp.conf");

        public static SignInMode State(string targetDir)
        {
            string config = ConfigFile(targetDir);
            if (!File.Exists(config)) return SignInMode.Off;
            string text = File.ReadAllText(config, Encoding.UTF8);
            return Regex.IsMatch(text, @"--cookies-from-browser\s+firefox") ? SignInMode.Firefox : Regex.IsMatch(text, @"--cookies\s") ? SignInMode.File : SignInMode.Custom;
        }

        public static string FoundCookies(string targetDir) =>
            CookieNames.Select(name => Path.Combine(OfficialReleases.ToolsFolder(targetDir), name)).FirstOrDefault(File.Exists);

        public static bool FirefoxReady()
        {
            string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Mozilla", "Firefox", "Profiles");
            try { return Directory.Exists(root) && Directory.EnumerateFileSystemEntries(root).Any(); } catch { return false; }
        }

        // Netscape format, with something of YouTube's in it.
        public static bool LooksLikeCookies(string file)
        {
            var info = new FileInfo(file);
            if (!info.Exists || info.Length == 0 || info.Length > 8 * 1024 * 1024) return false;
            return File.ReadLines(file).Any(line => line.Split('\t').Length >= 7 && line.IndexOf("youtube.com", StringComparison.OrdinalIgnoreCase) >= 0);
        }

        // cookies: the file picked for SignInMode.File; it is copied into ViceWave's own folder.
        public static void Set(string targetDir, SignInMode mode, string cookies = null)
        {
            string folder = OfficialReleases.ToolsFolder(targetDir), config = ConfigFile(targetDir);
            Directory.CreateDirectory(folder);
            const string firefox = "--cookies-from-browser firefox";
            string Generated(string line) => "# Written by ViceWave setup: the YouTube sign-in for imports.\r\n" + line + "\r\n";
            string WithCookies(string file) => "--cookies \"" + file + "\"";
            byte[] existing = File.Exists(config) ? File.ReadAllBytes(config) : null;
            var known = new[] { firefox }.Concat(CookieNames.Select(name => WithCookies(Path.Combine(folder, name))));
            if (existing != null && !known.Any(line => existing.SequenceEqual(Encoding.UTF8.GetBytes(Generated(line)))))
            {
                string backup = config + ".previous";
                for (int i = 1; File.Exists(backup); i++) backup = config + ".previous." + i;
                File.Copy(config, backup);
            }
            if (mode == SignInMode.Off) { if (File.Exists(config)) File.Delete(config); return; }
            string selected = firefox;
            if (mode == SignInMode.File)
            {
                string mine = Path.Combine(folder, CookiesName);
                if (!string.Equals(Path.GetFullPath(cookies), mine, StringComparison.OrdinalIgnoreCase)) File.Copy(cookies, mine, true);
                selected = WithCookies(mine);
            }
            string staged = config + ".new";
            File.WriteAllText(staged, Generated(selected), new UTF8Encoding(false));
            if (File.Exists(config)) File.Replace(staged, config, null, true); else File.Move(staged, config);
        }

        // Reads a normal video's title with the sign-in: proves the cookies load, downloads no video. Null when it worked.
        public static string Test(string targetDir)
        {
            string folder = OfficialReleases.ToolsFolder(targetDir), exe = Path.Combine(folder, "yt-dlp.exe"), js = Path.Combine(folder, "qjs.exe");
            if (!File.Exists(exe)) return Strings.T("ToolSignNoTool");
            string args = "--ignore-config --config-locations \"" + ConfigFile(targetDir) + "\" --no-update --skip-download --no-playlist --print title --socket-timeout 15" +
                (File.Exists(js) ? " --js-runtimes \"quickjs:" + js + "\"" : "") + " -- https://www.youtube.com/watch?v=jNQXAC9IVRw";
            using (var p = new Process { StartInfo = new ProcessStartInfo(exe, args) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true } })
            {
                string error = null;
                p.OutputDataReceived += (s, e) => { };
                p.ErrorDataReceived += (s, e) => { if (e.Data != null && e.Data.StartsWith("ERROR:", StringComparison.Ordinal)) error = e.Data.Substring(6).Trim(); };
                p.Start();
                p.BeginOutputReadLine();
                p.BeginErrorReadLine();
                if (!p.WaitForExit(120000)) { try { p.Kill(); } catch { } return Strings.T("MsgSignTimeout"); }
                p.WaitForExit();
                if (error != null && error.Length > 200) error = error.Substring(0, 200);
                return p.ExitCode == 0 && error == null ? null : error ?? Strings.T("MsgSignTimeout");
            }
        }
    }
}
