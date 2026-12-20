using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ViceWaveStudio.Core;
using WinForms = System.Windows.Forms;

namespace ViceWaveStudio
{
    public partial class MainWindow : Window
    {
        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        private List<RunnerCandidate> _candidates = new List<RunnerCandidate>();
        private RunnerCandidate _selected;
        private string _customLogoPath;
        private bool _loading = true;

        public MainWindow()
        {
            InitializeComponent();
            SourceInitialized += OnSourceInitialized;
            Loaded += OnLoaded;
        }

        private void OnSourceInitialized(object sender, EventArgs e)
        {
            IntPtr hwnd = new WindowInteropHelper(this).Handle;
            int dark = 1;
            DwmSetWindowAttribute(hwnd, 20, ref dark, sizeof(int));
            int captionColor = 0x0015080E; // BGR for #0E0815 twilight canvas
            DwmSetWindowAttribute(hwnd, 35, ref captionColor, sizeof(int));
        }

        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            _loading = true;
            var saved = ViceWaveInstaller.LoadPaths();
            if (saved.Edition == 1) RbStandalone.IsChecked = true;
            else RbKerosene.IsChecked = true;

            TxtGameFolder.Text = saved.GameFolder;
            TxtBuildFolder.Text = saved.BuildFolder;
            TxtMusicFolder.Text = string.IsNullOrWhiteSpace(saved.MusicFolder)
                ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyMusic), "ViceWave")
                : saved.MusicFolder;

            // Auto-fill game folder if empty and found on disk
            if (string.IsNullOrWhiteSpace(TxtGameFolder.Text))
            {
                var games = RunnerDiscovery.ScanCommonGameFolders();
                if (games.Count > 0) TxtGameFolder.Text = games[0];
            }

            LoadPreviewImage(null);
            _loading = false;
            RefreshDetection();
            RefreshToolStatus();
        }

        private ViceWaveEdition SelectedEdition =>
            RbStandalone.IsChecked == true ? ViceWaveEdition.Standalone : ViceWaveEdition.Kerosene;

        private void Nav_Checked(object sender, RoutedEventArgs e)
        {
            if (ViewInstall == null) return;
            ViewInstall.Visibility = NavInstall.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
            ViewStudio.Visibility = NavStudio.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
            ViewTools.Visibility = NavTools.IsChecked == true ? Visibility.Visible : Visibility.Collapsed;
            if (NavStudio.IsChecked == true) LoadStudioFromTarget();
            if (NavTools.IsChecked == true) RefreshToolStatus();
        }

        private void Edition_Changed(object sender, RoutedEventArgs e)
        {
            if (_loading || ViewInstall == null) return;
            RefreshDetection();
        }

        private void Folders_Changed(object sender, TextChangedEventArgs e)
        {
            if (_loading) return;
            RefreshDetection();
        }

        private void Target_Changed(object sender, SelectionChangedEventArgs e)
        {
            if (_loading || CmbTargets.SelectedIndex < 0 || CmbTargets.SelectedIndex >= _candidates.Count) return;
            _selected = _candidates[CmbTargets.SelectedIndex];
            UpdateDetectionCard();
        }

        private void RefreshDetection()
        {
            string validGame = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (string.IsNullOrWhiteSpace(TxtGameFolder.Text))
            {
                GameCheckText.Text = "";
            }
            else if (validGame != null)
            {
                GameCheckText.Text = "Verified";
                GameCheckText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            else
            {
                GameCheckText.Text = "game_scarlett_master.exe not found";
                GameCheckText.Foreground = (Brush)FindResource("ErrorBrush");
            }

            _candidates = RunnerDiscovery.DiscoverTargets(TxtBuildFolder.Text, SelectedEdition);
            _selected = _candidates.FirstOrDefault();

            if (_candidates.Count > 1)
            {
                _loading = true;
                CmbTargets.Items.Clear();
                foreach (var c in _candidates) CmbTargets.Items.Add($"{c.BuildName} — {c.TargetDir}");
                CmbTargets.SelectedIndex = 0;
                MultiTargetRow.Visibility = Visibility.Visible;
                _loading = false;
            }
            else
            {
                MultiTargetRow.Visibility = Visibility.Collapsed;
            }

            UpdateDetectionCard();
        }

        private void UpdateDetectionCard()
        {
            string rawBuild = TxtBuildFolder.Text.Trim();
            if (string.IsNullOrEmpty(rawBuild))
            {
                DetectionCard.Visibility = Visibility.Collapsed;
                RailDetectedBox.Visibility = Visibility.Collapsed;
                BtnInstall.Content = "Install ViceWave";
                return;
            }

            DetectionCard.Visibility = Visibility.Visible;
            if (_selected != null)
            {
                BtnInstallKerosene.Visibility = Visibility.Collapsed;
                DetectTitle.Text = _selected.BuildName;
                DetectTitle.Foreground = (Brush)FindResource("AccentAmber");

                var parts = new List<string> { _selected.TargetDir };
                if (SelectedEdition == ViceWaveEdition.Kerosene)
                    parts.Add("Kerosene " + (_selected.KeroseneVersion ?? "detected"));
                else
                    parts.Add("ViceHook ready (no Kerosene required)");

                if (_selected.OldAdapters.Count > 0)
                    parts.Add($"{_selected.OldAdapters.Count} older radio file(s) will be backed up");

                DetectDetail.Text = string.Join("\n", parts);
                RailDetectedBox.Visibility = Visibility.Visible;
                RailBuildName.Text = _selected.BuildName;
                RailTargetShort.Text = Path.GetFileName(Path.GetDirectoryName(_selected.TargetDir)) + "\\" + Path.GetFileName(_selected.TargetDir);

                bool updating = SelectedEdition == ViceWaveEdition.Kerosene ? _selected.HasViceWaveKerosene : _selected.HasViceWaveStandalone;
                BtnInstall.Content = updating ? "Update ViceWave" : "Install ViceWave";
            }
            else
            {
                RailDetectedBox.Visibility = Visibility.Collapsed;
                BtnInstall.Content = "Install ViceWave";
                string norm = RunnerDiscovery.NormalizeBuildRoot(rawBuild);
                if (string.IsNullOrEmpty(norm) || !Directory.Exists(norm))
                {
                    DetectTitle.Text = "Folder not found";
                    DetectTitle.Foreground = (Brush)FindResource("ErrorBrush");
                    DetectDetail.Text = "Choose the runner folder or click Scan to search common game folders.";
                    BtnInstallKerosene.Visibility = Visibility.Collapsed;
                    return;
                }

                if (SelectedEdition == ViceWaveEdition.Kerosene)
                {
                    var standaloneCheck = RunnerDiscovery.DiscoverTargets(rawBuild, ViceWaveEdition.Standalone);
                    if (standaloneCheck.Count > 0)
                    {
                        DetectTitle.Text = standaloneCheck[0].BuildName + " needs Kerosene";
                        DetectTitle.Foreground = (Brush)FindResource("AccentAmber");
                        DetectDetail.Text = "ViceHook.dll is installed, but Kerosene.asi is missing. Install Kerosene 0.14.1-alpha or switch to Standalone edition.";
                    }
                    else
                    {
                        DetectTitle.Text = "Kerosene and ViceHook not found";
                        DetectTitle.Foreground = (Brush)FindResource("AccentAmber");
                        DetectDetail.Text = "Install the official Kerosene 0.14.1-alpha release into this build first.";
                    }
                    BtnInstallKerosene.Visibility = Visibility.Visible;
                }
                else
                {
                    DetectTitle.Text = "ViceHook.dll not found";
                    DetectTitle.Foreground = (Brush)FindResource("ErrorBrush");
                    DetectDetail.Text = "Standalone edition needs ViceHook.dll (or VISE) in this build. You can install ViceHook via Kerosene or switch builds.";
                    BtnInstallKerosene.Visibility = Visibility.Visible;
                }
            }
        }

        private string PickFolder(string current, string description)
        {
            using (var dlg = new WinForms.FolderBrowserDialog())
            {
                dlg.Description = description;
                dlg.ShowNewFolderButton = true;
                if (!string.IsNullOrWhiteSpace(current) && Directory.Exists(current))
                    dlg.SelectedPath = current;
                return dlg.ShowDialog() == WinForms.DialogResult.OK ? dlg.SelectedPath : null;
            }
        }

        private void BrowseGame_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtGameFolder.Text, "Select game folder (containing game_scarlett_master.exe)");
            if (picked != null) TxtGameFolder.Text = picked;
        }

        private void BrowseBuild_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtBuildFolder.Text, "Select build folder (VODKA, LARP, LarpMoreBetter, SHADDER, Kelvaroq...)");
            if (picked != null) TxtBuildFolder.Text = picked;
        }

        private void BrowseMusic_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtMusicFolder.Text, "Select music folder for Local Files");
            if (picked != null) TxtMusicFolder.Text = picked;
        }

        private void ScanRunners_Click(object sender, RoutedEventArgs e)
        {
            var games = RunnerDiscovery.ScanCommonGameFolders();
            if (games.Count > 0 && RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text) == null)
                TxtGameFolder.Text = games[0];

            var runners = RunnerDiscovery.ScanCommonRunners(SelectedEdition);
            if (runners.Count == 0 && SelectedEdition == ViceWaveEdition.Kerosene)
                runners = RunnerDiscovery.ScanCommonRunners(ViceWaveEdition.Standalone);

            if (runners.Count == 0)
            {
                SetStatus("No builds found in common Games folders. Browse to your build folder.", true);
                return;
            }

            if (runners.Count == 1)
            {
                TxtBuildFolder.Text = runners[0].BuildRoot;
                SetStatus($"Found {runners[0].BuildName}.", false);
                return;
            }

            // Show clean picker dialog
            var picker = new Window
            {
                Title = "Select detected build",
                Width = 520,
                Height = 320,
                WindowStartupLocation = WindowStartupLocation.CenterOwner,
                Owner = this,
                Background = (Brush)FindResource("BgCanvas"),
                Foreground = (Brush)FindResource("TextPrimary"),
                ResizeMode = ResizeMode.NoResize
            };
            picker.SourceInitialized += (s, args) =>
            {
                IntPtr h = new WindowInteropHelper(picker).Handle;
                int dark = 1;
                DwmSetWindowAttribute(h, 20, ref dark, sizeof(int));
            };
            var root = new StackPanel { Margin = new Thickness(20) };
            root.Children.Add(new TextBlock { Text = "Detected builds", FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 12) });
            var list = new ListBox
            {
                Height = 185,
                Background = (Brush)FindResource("BgSurface"),
                Foreground = (Brush)FindResource("TextPrimary"),
                BorderBrush = (Brush)FindResource("BorderHairline"),
                BorderThickness = new Thickness(1)
            };
            foreach (var r in runners)
                list.Items.Add($"{r.BuildName}  ({r.BuildRoot})");
            list.SelectedIndex = 0;
            root.Children.Add(list);
            var btn = new Button { Content = "Use selected build", Style = (Style)FindResource("PrimaryButton"), Margin = new Thickness(0, 12, 0, 0), HorizontalAlignment = HorizontalAlignment.Right };
            btn.Click += (s, args) => { picker.DialogResult = true; picker.Close(); };
            root.Children.Add(btn);
            picker.Content = root;

            if (picker.ShowDialog() == true && list.SelectedIndex >= 0)
            {
                TxtBuildFolder.Text = runners[list.SelectedIndex].BuildRoot;
                SetStatus($"Selected {runners[list.SelectedIndex].BuildName}.", false);
            }
        }

        private async void InstallKerosene_Click(object sender, RoutedEventArgs e)
        {
            try
            {
                var plan = KeroseneInstaller.PlanFor(TxtBuildFolder.Text);
                var running = RunnerDiscovery.RunningGameProcesses(plan.BuildRoot);
                if (running.Count > 0)
                {
                    SetStatus($"Close the game first ({string.Join(", ", running)} is running).", true);
                    return;
                }
                BtnInstallKerosene.IsEnabled = false;
                BtnInstall.IsEnabled = false;
                await KeroseneInstaller.InstallAsync(plan, msg => Dispatcher.Invoke(() => SetStatus(msg, false)));
                RefreshDetection();
                SetStatus($"Kerosene {KeroseneInstaller.RecommendedVersion} installed to {plan.TargetDir}.", false);
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
            }
            finally
            {
                BtnInstallKerosene.IsEnabled = true;
                BtnInstall.IsEnabled = true;
            }
        }

        private async void Install_Click(object sender, RoutedEventArgs e)
        {
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null)
            {
                SetStatus("Choose a valid game folder containing game_scarlett_master.exe.", true);
                return;
            }
            if (_selected == null)
            {
                SetStatus("Choose a valid build folder or install Kerosene first.", true);
                return;
            }

            var edition = SelectedEdition;
            string target = _selected.TargetDir;
            string music = TxtMusicFolder.Text.Trim();
            string station = TxtStationName.Text.Trim();
            string customLogo = _customLogoPath;

            BtnInstall.IsEnabled = false;
            try
            {
                string backup = await Task.Run(() =>
                    ViceWaveInstaller.Install(game, target, edition, music, station, customLogo,
                        msg => Dispatcher.Invoke(() => SetStatus(msg, false))));

                ViceWaveInstaller.SavePaths(new SavedPaths
                {
                    GameFolder = game,
                    BuildFolder = TxtBuildFolder.Text.Trim(),
                    MusicFolder = music,
                    Edition = (int)edition
                });

                RefreshDetection();
                string edText = edition == ViceWaveEdition.Kerosene
                    ? "Installed Kerosene edition. Open Kerosene > Addons > ViceWave and switch on Enabled."
                    : "Installed Standalone edition (no Kerosene required). Tune to Vice Spotify in-game.";
                if (!string.IsNullOrEmpty(backup)) edText += " Older radio add-ons were moved to _backup.";
                SetStatus(edText, false, true);
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
            }
            finally
            {
                BtnInstall.IsEnabled = true;
            }
        }

        private void LoadStudioFromTarget()
        {
            if (_selected == null) return;
            TxtStationName.Text = ViceWaveInstaller.ReadStationName(_selected.TargetDir);
            string installedPng = Path.Combine(_selected.TargetDir, "ViceWaveStation", "logo.png");
            LoadPreviewImage(File.Exists(installedPng) ? installedPng : null);

            var s = ViceWaveInstaller.LoadStandaloneSettings(_selected.TargetDir);
            CmbPlayer.SelectedIndex = Math.Max(0, Math.Min(4, s.Player));
            CmbShowCard.SelectedIndex = Math.Max(0, Math.Min(3, s.ShowCard));
            CmbCardStyle.SelectedIndex = Math.Max(0, Math.Min(1, s.CardStyle));
            int[] cfMap = { 0, 1, 2, 3, 4, 5, 6, 8 };
            int cfIdx = Array.IndexOf(cfMap, s.Crossfade);
            CmbCrossfade.SelectedIndex = cfIdx >= 0 ? cfIdx : 3;

            ChkGameMixer.IsChecked = s.GameMixer;
            ChkAutoRoute.IsChecked = s.AutoRoute;
            ChkAccent.IsChecked = s.AlbumArtAccent;
            ChkMood.IsChecked = s.DynamicMood;
            ChkPauseExit.IsChecked = s.PauseOnExit;
            ChkLyrics.IsChecked = s.SyncedLyrics;
            ChkOnlineLyrics.IsChecked = s.FindLyricsOnline;
            ChkSeekStrip.IsChecked = s.SeekStrip;
            ChkStickShortcuts.IsChecked = s.StickShortcuts;
            ChkKeyboardShortcuts.IsChecked = s.KeyboardShortcuts;
        }

        private void LoadPreviewImage(string path)
        {
            try
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                bmp.UriSource = !string.IsNullOrEmpty(path) && File.Exists(path)
                    ? new Uri(Path.GetFullPath(path))
                    : new Uri("pack://application:,,,/Assets/ViceWaveLogo.png");
                bmp.EndInit();
                bmp.Freeze();
                ImgStationPreview.Source = bmp;
            }
            catch { }
        }

        private void ChooseLogo_Click(object sender, RoutedEventArgs e)
        {
            var dlg = new Microsoft.Win32.OpenFileDialog
            {
                Title = "Choose station logo",
                Filter = "Images (*.png;*.jpg;*.jpeg)|*.png;*.jpg;*.jpeg"
            };
            if (dlg.ShowDialog() == true)
            {
                _customLogoPath = dlg.FileName;
                LoadPreviewImage(_customLogoPath);
                StudioStatusText.Text = "Ready to apply " + Path.GetFileName(_customLogoPath) + ".";
                StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
            }
        }

        private void ResetLogo_Click(object sender, RoutedEventArgs e)
        {
            _customLogoPath = null;
            TxtStationName.Text = "Vice Spotify";
            LoadPreviewImage(null);
            StudioStatusText.Text = "Default Vice Spotify artwork selected. Click Apply to update.";
            StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
        }

        private async void ApplyArtwork_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { StudioStatusText.Text = "Select a build folder on the Install tab first."; StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            string target = _selected.TargetDir;
            string name = TxtStationName.Text.Trim();
            string logo = _customLogoPath;
            try
            {
                await Task.Run(() => ViceWaveInstaller.SaveStationAppearance(game, target, name, logo,
                    msg => Dispatcher.Invoke(() => { StudioStatusText.Text = msg; })));
                StudioStatusText.Text = "Station artwork updated for next launch.";
                StudioStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                StudioStatusText.Text = ex.Message;
                StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private void SaveSettings_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { StudioStatusText.Text = "Select a build folder on the Install tab first."; StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            try
            {
                int[] cfMap = { 0, 1, 2, 3, 4, 5, 6, 8 };
                var s = ViceWaveInstaller.LoadStandaloneSettings(_selected.TargetDir);
                s.Player = Math.Max(0, CmbPlayer.SelectedIndex);
                s.ShowCard = Math.Max(0, CmbShowCard.SelectedIndex);
                s.CardStyle = Math.Max(0, CmbCardStyle.SelectedIndex);
                s.Crossfade = cfMap[Math.Max(0, Math.Min(cfMap.Length - 1, CmbCrossfade.SelectedIndex))];
                s.GameMixer = ChkGameMixer.IsChecked == true;
                s.AutoRoute = ChkAutoRoute.IsChecked == true;
                s.AlbumArtAccent = ChkAccent.IsChecked == true;
                s.DynamicMood = ChkMood.IsChecked == true;
                s.PauseOnExit = ChkPauseExit.IsChecked == true;
                s.SyncedLyrics = ChkLyrics.IsChecked == true;
                s.FindLyricsOnline = ChkOnlineLyrics.IsChecked == true;
                s.SeekStrip = ChkSeekStrip.IsChecked == true;
                s.StickShortcuts = ChkStickShortcuts.IsChecked == true;
                s.KeyboardShortcuts = ChkKeyboardShortcuts.IsChecked == true;
                s.MusicFolder = TxtMusicFolder.Text.Trim();

                ViceWaveInstaller.SaveStandaloneSettings(_selected.TargetDir, s);
                StudioStatusText.Text = "Saved ViceWave.ini. Active Standalone sessions reload within 2 seconds.";
                StudioStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                StudioStatusText.Text = ex.Message;
                StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private void RefreshToolStatus()
        {
            string target = _selected?.TargetDir;
            bool hasYt = ViceWaveInstaller.FindToolOnPath("yt-dlp.exe", target);
            bool hasFf = ViceWaveInstaller.FindToolOnPath("ffmpeg.exe", target);
            if (hasYt && hasFf)
            {
                ToolsDepStatus.Text = "yt-dlp and FFmpeg are installed.";
                BtnInstallDeps.IsEnabled = false;
                BtnInstallDeps.Content = "Installed";
            }
            else
            {
                var missing = new List<string>();
                if (!hasYt) missing.Add("yt-dlp");
                if (!hasFf) missing.Add("FFmpeg");
                ToolsDepStatus.Text = "Missing: " + string.Join(", ", missing) + ". Optional, only needed for YouTube imports.";
                BtnInstallDeps.IsEnabled = true;
                BtnInstallDeps.Content = "Install via WinGet";
            }
        }

        private void ExportLog_Click(object sender, RoutedEventArgs e)
        {
            try
            {
                string file = ViceWaveInstaller.ExportDiagnosticLog(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected?.TargetDir);
                ToolsStatusText.Text = "Saved " + file;
                ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
                try { Process.Start("explorer.exe", $"/select,\"{file}\""); } catch { }
            }
            catch (Exception ex)
            {
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private void RestoreIcon_Click(object sender, RoutedEventArgs e)
        {
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null) { ToolsStatusText.Text = "Select the game folder on the Install tab first."; ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            try
            {
                bool restored = RadioIconPatcher.RestoreRadioIcon(game);
                ToolsStatusText.Text = restored ? "Restored original WKTT icon." : "No icon backup found in the game folder.";
                ToolsStatusText.Foreground = (Brush)FindResource(restored ? "SuccessBrush" : "TextSecondary");
            }
            catch (Exception ex)
            {
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private async void InstallImportTools_Click(object sender, RoutedEventArgs e)
        {
            BtnInstallDeps.IsEnabled = false;
            ToolsStatusText.Text = "Installing missing tools via WinGet...";
            ToolsStatusText.Foreground = (Brush)FindResource("TextSecondary");
            try
            {
                string target = _selected?.TargetDir;
                await Task.Run(() =>
                {
                    if (!ViceWaveInstaller.FindToolOnPath("ffmpeg.exe", target))
                        Process.Start(new ProcessStartInfo("winget", "install --id Gyan.FFmpeg --exact --source winget --no-upgrade") { UseShellExecute = true })?.WaitForExit();
                    if (!ViceWaveInstaller.FindToolOnPath("yt-dlp.exe", target))
                        Process.Start(new ProcessStartInfo("winget", "install --id yt-dlp.yt-dlp --exact --source winget --no-upgrade") { UseShellExecute = true })?.WaitForExit();
                });
                RefreshToolStatus();
                ToolsStatusText.Text = "WinGet finished. Restart your runner if PATH updated.";
                ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private void Uninstall_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { ToolsStatusText.Text = "Select a build folder on the Install tab first."; ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            var confirm = MessageBox.Show($"Remove ViceWave from {_selected.BuildName} ({_selected.TargetDir}) and restore the stock radio icon?", "Uninstall ViceWave", MessageBoxButton.YesNo, MessageBoxImage.Question);
            if (confirm != MessageBoxResult.Yes) return;
            try
            {
                bool restored = ViceWaveInstaller.UninstallFromBuild(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected.TargetDir);
                RefreshDetection();
                ToolsStatusText.Text = restored ? "ViceWave removed and original WKTT icon restored." : "ViceWave removed from build.";
                ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
        }

        private void SetStatus(string text, bool isError, bool isSuccess = false)
        {
            StatusText.Text = text;
            StatusText.Foreground = (Brush)FindResource(isError ? "ErrorBrush" : isSuccess ? "SuccessBrush" : "TextSecondary");
        }
    }
}
