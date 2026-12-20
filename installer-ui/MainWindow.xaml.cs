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
        private UpdateInfo _availableUpdate;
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
            if (saved.Language == "es") Strings.IsSpanish = true;
            else if (saved.Language == "en") Strings.IsSpanish = false;

            RbLangEs.IsChecked = Strings.IsSpanish;
            RbLangEn.IsChecked = !Strings.IsSpanish;

            if (saved.Edition == 1) RbStandalone.IsChecked = true;
            else RbKerosene.IsChecked = true;

            TxtGameFolder.Text = saved.GameFolder;
            TxtBuildFolder.Text = saved.BuildFolder;
            TxtMusicFolder.Text = string.IsNullOrWhiteSpace(saved.MusicFolder)
                ? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyMusic), "ViceWave")
                : saved.MusicFolder;

            if (string.IsNullOrWhiteSpace(TxtGameFolder.Text))
            {
                var games = RunnerDiscovery.ScanCommonGameFolders();
                if (games.Count > 0) TxtGameFolder.Text = games[0];
            }

            LoadPreviewImage(null);
            ApplyLanguage();
            _loading = false;
            RefreshDetection();
            RefreshToolStatus();
            _ = CheckForUpdatesAsync(silent: true);
        }

        private ViceWaveEdition SelectedEdition =>
            RbStandalone.IsChecked == true ? ViceWaveEdition.Standalone : ViceWaveEdition.Kerosene;

        private void Lang_Changed(object sender, RoutedEventArgs e)
        {
            if (_loading || ViewInstall == null) return;
            Strings.IsSpanish = RbLangEs.IsChecked == true;
            ApplyLanguage();
            RefreshDetection();
            RefreshToolStatus();
            var saved = ViceWaveInstaller.LoadPaths();
            saved.Language = Strings.IsSpanish ? "es" : "en";
            ViceWaveInstaller.SavePaths(saved);
        }

        private void ApplyLanguage()
        {
            Title = Strings.T("WindowTitle");
            NavInstall.Content = Strings.T("NavInstall");
            NavStudio.Content = Strings.T("NavStudio");
            NavTools.Content = Strings.T("NavTools");

            HeadingInstall.Text = Strings.T("HeadingInstall");
            LabelEdition.Text = Strings.T("LabelEdition");
            TxtEdKeroTitle.Text = Strings.T("EdKeroTitle");
            TxtEdKeroDesc.Text = Strings.T("EdKeroDesc");
            TxtEdStandTitle.Text = Strings.T("EdStandTitle");
            TxtEdStandDesc.Text = Strings.T("EdStandDesc");

            LabelGameFolder.Text = Strings.T("LabelGameFolder");
            LabelBuildFolder.Text = Strings.T("LabelBuildFolder");
            LabelTargetFolder.Text = Strings.T("LabelTargetFolder");
            LabelMusicFolder.Text = Strings.T("LabelMusicFolder");
            HintMusicFolder.Text = Strings.T("HintMusicFolder");
            BtnBrowseGame.Content = Strings.T("BtnBrowse");
            BtnBrowseBuild.Content = Strings.T("BtnBrowse");
            BtnBrowseMusic.Content = Strings.T("BtnBrowse");
            BtnScan.Content = Strings.T("BtnScan");
            BtnInstallKerosene.Content = Strings.T("BtnInstallKerosene");
            BtnInstall.Content = Strings.T("BtnInstall");
            BtnUpdateMain.Content = Strings.T("BtnUpdate");
            BtnUninstallMain.Content = Strings.T("BtnUninstallShort");
            BtnDownloadUpdate.Content = Strings.T("BtnDownloadUpdate");
            if (_availableUpdate != null)
                TxtUpdateBanner.Text = Strings.F("BannerUpdateText", _availableUpdate.TagName);

            HeadingStudio.Text = Strings.T("HeadingStudio");
            LabelStationName.Text = Strings.T("LabelStationName");
            BtnChooseLogo.Content = Strings.T("BtnChoosePng");
            BtnResetLogo.Content = Strings.T("BtnReset");
            BtnApplyLogo.Content = Strings.T("BtnApply");
            HeadingStandaloneIni.Text = Strings.T("HeadingStandaloneIni");
            SubStandaloneIni.Text = Strings.T("SubStandaloneIni");
            LabelPlayerSource.Text = Strings.T("LabelPlayerSource");
            LabelShowCard.Text = Strings.T("LabelShowCard");
            LabelCardStyle.Text = Strings.T("LabelCardStyle");
            LabelCrossfade.Text = Strings.T("LabelCrossfade");

            PopulateCombo(CmbPlayer, new[] { Strings.T("Player0"), Strings.T("Player1"), Strings.T("Player2"), Strings.T("Player3"), Strings.T("Player4") });
            PopulateCombo(CmbShowCard, new[] { Strings.T("Card0"), Strings.T("Card1"), Strings.T("Card2"), Strings.T("Card3") });
            PopulateCombo(CmbCardStyle, new[] { Strings.T("Style0"), Strings.T("Style1") });
            PopulateCombo(CmbCrossfade, new[] { Strings.T("Crossfade0"), "1 s", "2 s", "3 s", "4 s", "5 s", "6 s", "8 s" });

            ChkGameMixer.Content = Strings.T("ChkGameMixer");
            ChkAutoRoute.Content = Strings.T("ChkAutoRoute");
            ChkAccent.Content = Strings.T("ChkAccent");
            ChkMood.Content = Strings.T("ChkMood");
            ChkPauseExit.Content = Strings.T("ChkPauseExit");
            ChkLyrics.Content = Strings.T("ChkLyrics");
            ChkOnlineLyrics.Content = Strings.T("ChkOnlineLyrics");
            ChkSeekStrip.Content = Strings.T("ChkSeekStrip");
            ChkStickShortcuts.Content = Strings.T("ChkStickShortcuts");
            ChkKeyboardShortcuts.Content = Strings.T("ChkKeyboardShortcuts");
            BtnSaveSettings.Content = Strings.T("BtnSaveSettings");

            HeadingTools.Text = Strings.T("HeadingTools");
            ToolUpdateTitle.Text = Strings.T("ToolUpdateTitle");
            ToolUpdateDesc.Text = _availableUpdate != null
                ? Strings.F("ToolUpdateFound", _availableUpdate.TagName)
                : Strings.F("ToolUpdateCurrent", UpdateService.CurrentVersion);
            BtnCheckUpdates.Content = _availableUpdate != null ? Strings.T("BtnDownloadUpdate") : Strings.T("BtnCheckUpdates");
            ToolLogTitle.Text = Strings.T("ToolLogTitle");
            ToolLogDesc.Text = Strings.T("ToolLogDesc");
            BtnExportLog.Content = Strings.T("BtnExportLog");
            ToolIconTitle.Text = Strings.T("ToolIconTitle");
            ToolIconDesc.Text = Strings.T("ToolIconDesc");
            BtnRestoreIcon.Content = Strings.T("BtnRestoreIcon");
            ToolDepsTitle.Text = Strings.T("ToolDepsTitle");
            ToolUninstallTitle.Text = Strings.T("ToolUninstallTitle");
            ToolUninstallDesc.Text = Strings.T("ToolUninstallDesc");
            BtnUninstall.Content = Strings.T("BtnUninstall");
        }

        private static void PopulateCombo(ComboBox box, string[] labels)
        {
            int idx = box.SelectedIndex;
            box.Items.Clear();
            foreach (string l in labels) box.Items.Add(l);
            box.SelectedIndex = idx >= 0 && idx < labels.Length ? idx : 0;
        }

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
                GameCheckText.Text = Strings.T("GameVerified");
                GameCheckText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            else
            {
                GameCheckText.Text = Strings.T("GameMissing");
                GameCheckText.Foreground = (Brush)FindResource("ErrorBrush");
            }

            _candidates = RunnerDiscovery.DiscoverTargets(TxtBuildFolder.Text, SelectedEdition);
            _selected = _candidates.FirstOrDefault();

            if (_candidates.Count > 1)
            {
                _loading = true;
                CmbTargets.Items.Clear();
                foreach (var c in _candidates) CmbTargets.Items.Add($"{c.BuildName} ({c.TargetDir})");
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

        private void UpdateActionButtons()
        {
            bool hasTarget = _selected != null;
            bool hasAnyInstall = hasTarget && (_selected.HasViceWaveKerosene || _selected.HasViceWaveStandalone);
            bool hasSelectedEdition = hasTarget && (SelectedEdition == ViceWaveEdition.Kerosene
                ? _selected.HasViceWaveKerosene
                : _selected.HasViceWaveStandalone);

            BtnUninstallMain.IsEnabled = hasAnyInstall;
            BtnUpdateMain.IsEnabled = hasAnyInstall;
            BtnInstall.IsEnabled = hasTarget;

            // Highlight the primary action for the current state: Update when already installed, Install when fresh.
            var primary = (Style)FindResource("PrimaryButton");
            var secondary = (Style)FindResource("SecondaryButton");
            if (hasSelectedEdition)
            {
                BtnUpdateMain.Style = primary;
                BtnInstall.Style = secondary;
                BtnInstall.Height = 38;
                BtnUpdateMain.Height = 38;
            }
            else
            {
                BtnInstall.Style = primary;
                BtnUpdateMain.Style = secondary;
                BtnInstall.Height = 38;
                BtnUpdateMain.Height = 38;
            }
        }

        private void UpdateDetectionCard()
        {
            string rawBuild = TxtBuildFolder.Text.Trim();
            if (string.IsNullOrEmpty(rawBuild))
            {
                DetectionCard.Visibility = Visibility.Collapsed;
                RailDetectedBox.Visibility = Visibility.Collapsed;
                UpdateActionButtons();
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
                    parts.Add(Strings.F("DetectKero", _selected.KeroseneVersion ?? Strings.T("DetectDetected")));
                else
                    parts.Add(Strings.T("DetectStandaloneReady"));

                if (_selected.OldAdapters.Count > 0)
                    parts.Add(Strings.F("DetectOldAdapters", _selected.OldAdapters.Count));

                DetectDetail.Text = string.Join("\n", parts);
                RailDetectedBox.Visibility = Visibility.Visible;
                RailBuildName.Text = _selected.BuildName;
                RailTargetShort.Text = Path.GetFileName(Path.GetDirectoryName(_selected.TargetDir)) + "\\" + Path.GetFileName(_selected.TargetDir);
                UpdateActionButtons();
            }
            else
            {
                RailDetectedBox.Visibility = Visibility.Collapsed;
                UpdateActionButtons();
                string norm = RunnerDiscovery.NormalizeBuildRoot(rawBuild);
                if (string.IsNullOrEmpty(norm) || !Directory.Exists(norm))
                {
                    DetectTitle.Text = Strings.T("DetectNotFound");
                    DetectTitle.Foreground = (Brush)FindResource("ErrorBrush");
                    DetectDetail.Text = Strings.T("DetectNotFoundDetail");
                    BtnInstallKerosene.Visibility = Visibility.Collapsed;
                    return;
                }

                if (SelectedEdition == ViceWaveEdition.Kerosene)
                {
                    var standaloneCheck = RunnerDiscovery.DiscoverTargets(rawBuild, ViceWaveEdition.Standalone);
                    if (standaloneCheck.Count > 0)
                    {
                        DetectTitle.Text = Strings.F("DetectNeedsKero", standaloneCheck[0].BuildName);
                        DetectTitle.Foreground = (Brush)FindResource("AccentAmber");
                        DetectDetail.Text = Strings.T("DetectNeedsKeroDetail");
                    }
                    else
                    {
                        DetectTitle.Text = Strings.T("DetectNoKeroOrVh");
                        DetectTitle.Foreground = (Brush)FindResource("AccentAmber");
                        DetectDetail.Text = Strings.T("DetectNoKeroOrVhDetail");
                    }
                    BtnInstallKerosene.Visibility = Visibility.Visible;
                }
                else
                {
                    DetectTitle.Text = Strings.T("DetectNoVh");
                    DetectTitle.Foreground = (Brush)FindResource("ErrorBrush");
                    DetectDetail.Text = Strings.T("DetectNoVhDetail");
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
            string picked = PickFolder(TxtGameFolder.Text, Strings.T("LabelGameFolder"));
            if (picked != null) TxtGameFolder.Text = picked;
        }

        private void BrowseBuild_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtBuildFolder.Text, Strings.T("LabelBuildFolder"));
            if (picked != null) TxtBuildFolder.Text = picked;
        }

        private void BrowseMusic_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtMusicFolder.Text, Strings.T("LabelMusicFolder"));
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
                SetStatus(Strings.T("ErrNoRunnersFound"), true);
                return;
            }

            if (runners.Count == 1)
            {
                TxtBuildFolder.Text = runners[0].BuildRoot;
                SetStatus(Strings.F("MsgFoundBuild", runners[0].BuildName), false);
                return;
            }

            var picker = new Window
            {
                Title = Strings.T("DlgSelectBuildTitle"),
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
            root.Children.Add(new TextBlock { Text = Strings.T("DlgDetectedBuilds"), FontSize = 16, FontWeight = FontWeights.SemiBold, Margin = new Thickness(0, 0, 0, 12) });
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
            var btn = new Button { Content = Strings.T("DlgUseSelected"), Style = (Style)FindResource("PrimaryButton"), Margin = new Thickness(0, 12, 0, 0), HorizontalAlignment = HorizontalAlignment.Right };
            btn.Click += (s, args) => { picker.DialogResult = true; picker.Close(); };
            root.Children.Add(btn);
            picker.Content = root;

            if (picker.ShowDialog() == true && list.SelectedIndex >= 0)
            {
                TxtBuildFolder.Text = runners[list.SelectedIndex].BuildRoot;
                SetStatus(Strings.F("MsgSelectedBuild", runners[list.SelectedIndex].BuildName), false);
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
                    SetStatus(Strings.F("MsgCloseGame", string.Join(", ", running)), true);
                    return;
                }
                BtnInstallKerosene.IsEnabled = false;
                BtnInstall.IsEnabled = false;
                await KeroseneInstaller.InstallAsync(plan, msg => Dispatcher.Invoke(() => SetStatus(msg, false)));
                RefreshDetection();
                SetStatus(Strings.F("MsgKeroInstalled", KeroseneInstaller.RecommendedVersion, plan.TargetDir), false, true);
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
            await RunInstallOrUpdateAsync(isUpdate: false);
        }

        private async void Update_Click(object sender, RoutedEventArgs e)
        {
            await RunInstallOrUpdateAsync(isUpdate: true);
        }

        private async Task RunInstallOrUpdateAsync(bool isUpdate)
        {
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null) { SetStatus(Strings.T("ErrPickGame"), true); return; }
            if (_selected == null) { SetStatus(Strings.T("ErrPickBuild"), true); return; }

            var edition = SelectedEdition;
            string target = _selected.TargetDir;
            string music = TxtMusicFolder.Text.Trim();
            string station = TxtStationName.Text.Trim();
            string customLogo = _customLogoPath;

            BtnInstall.IsEnabled = false;
            BtnUpdateMain.IsEnabled = false;
            BtnUninstallMain.IsEnabled = false;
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
                    Edition = (int)edition,
                    Language = Strings.IsSpanish ? "es" : "en"
                });

                RefreshDetection();
                string key = isUpdate
                    ? (edition == ViceWaveEdition.Kerosene ? "MsgUpdatedKero" : "MsgUpdatedStand")
                    : (edition == ViceWaveEdition.Kerosene ? "MsgInstalledKero" : "MsgInstalledStand");
                string edText = Strings.T(key);
                if (!string.IsNullOrEmpty(backup)) edText += Strings.T("MsgBackedUp");
                SetStatus(edText, false, true);
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
            }
            finally
            {
                UpdateActionButtons();
            }
        }

        private void UninstallMain_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { SetStatus(Strings.T("ErrPickBuild"), true); return; }
            var confirm = MessageBox.Show(Strings.F("MsgUninstallConfirm", _selected.BuildName, _selected.TargetDir), Strings.T("MsgUninstallTitle"), MessageBoxButton.YesNo, MessageBoxImage.Question);
            if (confirm != MessageBoxResult.Yes) return;
            try
            {
                bool restored = ViceWaveInstaller.UninstallFromBuild(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected.TargetDir);
                RefreshDetection();
                SetStatus(Strings.T(restored ? "MsgRemovedIcon" : "MsgRemoved"), false, true);
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
            }
        }

        private async Task CheckForUpdatesAsync(bool silent)
        {
            try
            {
                if (!silent) BtnCheckUpdates.IsEnabled = false;
                var info = await UpdateService.CheckLatestAsync();
                _availableUpdate = info;
                if (info != null)
                {
                    TxtUpdateBanner.Text = Strings.F("BannerUpdateText", info.TagName);
                    UpdateBanner.Visibility = Visibility.Visible;
                    ToolUpdateDesc.Text = Strings.F("ToolUpdateFound", info.TagName);
                    BtnCheckUpdates.Content = Strings.T("BtnDownloadUpdate");
                    if (!silent)
                    {
                        ToolsStatusText.Text = Strings.F("ToolUpdateFound", info.TagName);
                        ToolsStatusText.Foreground = (Brush)FindResource("AccentAmber");
                    }
                }
                else
                {
                    UpdateBanner.Visibility = Visibility.Collapsed;
                    ToolUpdateDesc.Text = Strings.F("ToolUpdateUpToDate", UpdateService.CurrentVersion);
                    BtnCheckUpdates.Content = Strings.T("BtnCheckUpdates");
                    if (!silent)
                    {
                        ToolsStatusText.Text = Strings.F("ToolUpdateUpToDate", UpdateService.CurrentVersion);
                        ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
                    }
                }
            }
            catch
            {
                if (!silent)
                {
                    ToolsStatusText.Text = Strings.T("ToolUpdateFailed");
                    ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
                }
            }
            finally
            {
                if (!silent) BtnCheckUpdates.IsEnabled = true;
            }
        }

        private async void CheckUpdates_Click(object sender, RoutedEventArgs e)
        {
            if (_availableUpdate != null)
            {
                await RunSelfUpdateAsync();
                return;
            }
            await CheckForUpdatesAsync(silent: false);
        }

        private async void DownloadUpdate_Click(object sender, RoutedEventArgs e)
        {
            await RunSelfUpdateAsync();
        }

        private async Task RunSelfUpdateAsync()
        {
            if (_availableUpdate == null) return;
            BtnDownloadUpdate.IsEnabled = false;
            BtnCheckUpdates.IsEnabled = false;
            try
            {
                await UpdateService.DownloadAndLaunchMsiAsync(_availableUpdate, msg =>
                    Dispatcher.Invoke(() =>
                    {
                        SetStatus(msg, false);
                        ToolsStatusText.Text = msg;
                        ToolsStatusText.Foreground = (Brush)FindResource("TextSecondary");
                    }));
                Application.Current.Shutdown();
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
                if (!string.IsNullOrEmpty(_availableUpdate?.ReleaseUrl))
                {
                    try { Process.Start(new ProcessStartInfo(_availableUpdate.ReleaseUrl) { UseShellExecute = true }); } catch { }
                }
            }
            finally
            {
                BtnDownloadUpdate.IsEnabled = true;
                BtnCheckUpdates.IsEnabled = true;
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
                Title = Strings.T("BtnChoosePng"),
                Filter = "Images (*.png;*.jpg;*.jpeg)|*.png;*.jpg;*.jpeg"
            };
            if (dlg.ShowDialog() == true)
            {
                _customLogoPath = dlg.FileName;
                LoadPreviewImage(_customLogoPath);
                StudioStatusText.Text = Strings.F("MsgLogoReady", Path.GetFileName(_customLogoPath));
                StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
            }
        }

        private void ResetLogo_Click(object sender, RoutedEventArgs e)
        {
            _customLogoPath = null;
            TxtStationName.Text = "Vice Spotify";
            LoadPreviewImage(null);
            StudioStatusText.Text = Strings.T("MsgLogoDefault");
            StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
        }

        private async void ApplyArtwork_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { StudioStatusText.Text = Strings.T("MsgSelectBuildFirst"); StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            string target = _selected.TargetDir;
            string name = TxtStationName.Text.Trim();
            string logo = _customLogoPath;
            try
            {
                await Task.Run(() => ViceWaveInstaller.SaveStationAppearance(game, target, name, logo,
                    msg => Dispatcher.Invoke(() => { StudioStatusText.Text = msg; })));
                StudioStatusText.Text = Strings.T("MsgArtworkApplied");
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
            if (_selected == null) { StudioStatusText.Text = Strings.T("MsgSelectBuildFirst"); StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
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
                StudioStatusText.Text = Strings.T("MsgSavedIni");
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
                ToolsDepStatus.Text = Strings.T("ToolDepsInstalled");
                BtnInstallDeps.IsEnabled = false;
                BtnInstallDeps.Content = Strings.T("BtnInstalled");
            }
            else
            {
                var missing = new List<string>();
                if (!hasYt) missing.Add("yt-dlp");
                if (!hasFf) missing.Add("FFmpeg");
                ToolsDepStatus.Text = Strings.F("ToolDepsMissing", string.Join(", ", missing));
                BtnInstallDeps.IsEnabled = true;
                BtnInstallDeps.Content = Strings.T("BtnInstallWinget");
            }
        }

        private void ExportLog_Click(object sender, RoutedEventArgs e)
        {
            try
            {
                string file = ViceWaveInstaller.ExportDiagnosticLog(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected?.TargetDir);
                ToolsStatusText.Text = Strings.F("MsgLogSaved", file);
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
            if (game == null) { ToolsStatusText.Text = Strings.T("ErrPickGame"); ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            try
            {
                bool restored = RadioIconPatcher.RestoreRadioIcon(game);
                ToolsStatusText.Text = Strings.T(restored ? "MsgIconRestored" : "MsgNoIconBackup");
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
            ToolsStatusText.Text = Strings.T("MsgWingetRunning");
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
                ToolsStatusText.Text = Strings.T("MsgWingetDone");
                ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
            finally
            {
                RefreshToolStatus();
            }
        }

        private void Uninstall_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { ToolsStatusText.Text = Strings.T("MsgSelectBuildFirst"); ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            var confirm = MessageBox.Show(Strings.F("MsgUninstallConfirm", _selected.BuildName, _selected.TargetDir), Strings.T("MsgUninstallTitle"), MessageBoxButton.YesNo, MessageBoxImage.Question);
            if (confirm != MessageBoxResult.Yes) return;
            try
            {
                bool restored = ViceWaveInstaller.UninstallFromBuild(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected.TargetDir);
                RefreshDetection();
                ToolsStatusText.Text = Strings.T(restored ? "MsgRemovedIcon" : "MsgRemoved");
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
