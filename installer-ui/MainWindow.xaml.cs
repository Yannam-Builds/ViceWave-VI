using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ViceWaveStudio.Core;
using WinForms = System.Windows.Forms;

namespace ViceWaveStudio
{
    public partial class MainWindow : Window
    {
        private List<RunnerCandidate> _discoveredPcBuilds = new List<RunnerCandidate>();
        private List<RunnerCandidate> _candidates = new List<RunnerCandidate>();
        private RunnerCandidate _selected;
        private string _lastBuildInput;
        private UpdateInfo _availableUpdate;
        private string _customLogoPath;
        private bool _resetLogoRequested;
        private bool _stationNameDirty;
        private bool _showAllBuilds;
        private bool _loading = true;
        private bool _checkingUpdates;
        private bool _busy;
        private bool _musicEdited;         // typed or picked here, so it is not the build's own any more
        private string _newestViceHook, _newestKerosene;

        private enum Offer { None, InstallKerosene, UpdateKerosene, InstallViceHook, UpdateViceHook }
        private Offer _offer;

        private static readonly int[] CrossfadeMap = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };

        public MainWindow()
        {
            InitializeComponent();
            Loaded += OnLoaded;
        }

        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            _loading = true;
            RailVersionText.Text = "v" + UpdateService.CurrentVersion;

            var saved = ViceWaveInstaller.LoadPaths();
            if (saved.Language == "es") Strings.IsSpanish = true;
            else if (saved.Language == "en") Strings.IsSpanish = false;

            if (saved.Edition == 0) RbKerosene.IsChecked = true;
            else if (saved.Edition == 2) RbVise.IsChecked = true;
            else RbStandalone.IsChecked = true;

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

            ScanPcBuilds(saved.BuildFolder);
            RefreshDetection();
            RefreshHomeUi();
            RefreshToolStatus();
            TxtMusicFolder.TextChanged += (s, args) => { if (!_loading) _musicEdited = true; };
            if (ViceWaveInstaller.OfflineWanted(_selected?.TargetDir)) return;   // Offline Mode counts here too, until you press a button
            _ = CheckForUpdatesAsync(silent: true);
            _ = CheckOfficialAsync();
        }

        private async Task CheckOfficialAsync()
        {
            _newestViceHook = (await OfficialReleases.NewestAsync(OfficialReleases.ViceHook))?.Version;
            _newestKerosene = (await OfficialReleases.NewestAsync(OfficialReleases.KeroseneOther))?.Version;
            if (!_busy) UpdateDetectionCard();
        }

        // What the button on the detection card does for this build.
        private Offer OfferFor(out string note)
        {
            note = null;
            if (_selected == null)
            {
                if (SelectedEdition == ViceWaveEdition.Kerosene) return Offer.InstallKerosene;
                if (SelectedEdition == ViceWaveEdition.Vise) { note = RunnerDiscovery.ViseProblem(TxtBuildFolder.Text); return Offer.None; }
                try
                {
                    var plan = KeroseneInstaller.PlanFor(TxtBuildFolder.Text);
                    if (plan.Mode != "vise-plugins" && !RunnerDiscovery.DetectBuildName(plan.TargetDir).StartsWith("Kelvaroq")) return Offer.InstallViceHook;
                }
                catch { }
                note = Strings.T("MsgOwnLoader");
                return Offer.None;
            }
            string has = _selected.KeroseneVersion, hook = _selected.ViceHookVersion;
            bool kerosene = SelectedEdition == ViceWaveEdition.Kerosene;
            if (kerosene && KeroseneInstaller.TooOld(has)) { note = Strings.F("DetectKeroOld", KeroseneInstaller.RecommendedVersion); return Offer.UpdateKerosene; }
            if (kerosene && _newestKerosene != null && OfficialReleases.OlderThan(has, _newestKerosene)) { note = Strings.F("DetectNewer", "Kerosene", _newestKerosene); return Offer.UpdateKerosene; }
            if (!_selected.ViceHookOfficial) return Offer.None;
            if (OfficialReleases.OlderThan(hook, OfficialReleases.NeededViceHook)) { note = Strings.F("DetectVhOld", OfficialReleases.NeededViceHook); return Offer.UpdateViceHook; }
            // Kerosene brings the ViceHook it was made with, so there a newer one waits for its next release.
            if (!kerosene && _newestViceHook != null && OfficialReleases.OlderThan(hook, _newestViceHook)) { note = Strings.F("DetectNewer", "ViceHook", _newestViceHook); return Offer.UpdateViceHook; }
            return Offer.None;
        }

        private void ShowOffer(out string note)
        {
            _offer = OfferFor(out note);
            BtnInstallKerosene.Visibility = _offer == Offer.None ? Visibility.Collapsed : Visibility.Visible;
            if (_offer != Offer.None) BtnInstallKerosene.Content = Strings.T("Btn" + _offer);
        }

        private ViceWaveEdition SelectedEdition =>
            RbVise.IsChecked == true ? ViceWaveEdition.Vise : RbStandalone.IsChecked == true ? ViceWaveEdition.Standalone : ViceWaveEdition.Kerosene;

        private static string StatusKey(RunnerCandidate c) => !c.HasViceWave ? "StatusNotInstalled"
            : c.HasViceWaveVise ? "StatusInstalledVise" : c.HasViceWaveStandalone ? "StatusInstalledStand" : "StatusInstalledKero";

        private void ShowView(Grid target)
        {
            ViewHome.Visibility = target == ViewHome ? Visibility.Visible : Visibility.Collapsed;
            ViewInstall.Visibility = target == ViewInstall ? Visibility.Visible : Visibility.Collapsed;
            ViewStudio.Visibility = target == ViewStudio ? Visibility.Visible : Visibility.Collapsed;
            ViewManage.Visibility = target == ViewManage ? Visibility.Visible : Visibility.Collapsed;

            if (target == ViewHome) RefreshHomeUi();
            if (target == ViewInstall) RefreshDetection();
            if (target == ViewStudio) LoadStudioFromTarget();
            if (target == ViewManage) { RefreshManageCard(); RefreshToolStatus(); }
        }

        private void Minimize_Click(object sender, RoutedEventArgs e) => WindowState = WindowState.Minimized;
        private void Close_Click(object sender, RoutedEventArgs e) => Close();

        private void LangToggle_Click(object sender, RoutedEventArgs e)
        {
            Strings.IsSpanish = !Strings.IsSpanish;
            ApplyLanguage();
            RefreshHomeUi();
            RefreshDetection();
            RefreshManageCard();
            RefreshToolStatus();
            var saved = ViceWaveInstaller.LoadPaths();
            saved.Language = Strings.IsSpanish ? "es" : "en";
            ViceWaveInstaller.SavePaths(saved);
        }

        private void ApplyLanguage()
        {
            Title = Strings.T("WindowTitle");
            BtnLangToggle.Content = Strings.IsSpanish ? "ES / EN" : "EN / ES";

            TxtHomeHeadline.Text = Strings.T("HomeHeadline");
            TxtHomeSubtitle.Text = Strings.F("HomeSubtitle", UpdateService.CurrentVersion);
            LblOnThisPc.Text = Strings.T("SectionOnThisPc");
            TxtNoBuilds.Text = Strings.T("NoBuildsYet");
            BtnBrowseHome.Content = Strings.T("LinkBrowseFolder");
            BtnRescanHome.Content = Strings.T("LinkRescan");
            LblAlreadyHave.Text = Strings.T("SectionAlreadyHave");
            TxtRowStationTitle.Text = Strings.T("RowStationTitle");
            TxtRowStationDesc.Text = Strings.T("RowStationDesc");
            TxtRowManageTitle.Text = Strings.T("RowManageTitle");
            TxtRowManageDesc.Text = Strings.T("RowManageDesc");
            BtnHomeClose.Content = Strings.T("BtnClose");
            BtnBackInstall.Content = Strings.T("BtnBack");
            BtnBackStudio.Content = Strings.T("BtnBack");
            BtnBackManage.Content = Strings.T("BtnBack");

            HeadingInstall.Text = Strings.T("HeadingInstall");
            SubInstall.Text = Strings.T("SubInstall");
            LabelEdition.Text = Strings.T("LabelEdition");
            TxtEdKeroTitle.Text = Strings.T("EdKeroTitle");
            TxtEdKeroDesc.Text = Strings.T("EdKeroDesc");
            TxtEdViseTitle.Text = Strings.T("EdViseTitle");
            TxtEdViseDesc.Text = Strings.T("EdViseDesc");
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
            BtnDownloadUpdate.Content = Strings.T("BtnDownloadUpdate");
            if (_availableUpdate != null)
                TxtUpdateBanner.Text = Strings.F("BannerUpdateText", _availableUpdate.TagName);

            HeadingStudio.Text = Strings.T("HeadingStudio");
            LabelStationName.Text = Strings.T("LabelStationName");
            BtnChooseLogo.Content = Strings.T("BtnChoosePng");
            BtnResetLogo.Content = Strings.T("BtnReset");
            BtnApplyLogo.Content = Strings.T("BtnApply");
            HeadingStandaloneIni.Text = Strings.T("HeadingStandaloneIni");
            LabelPlayerSource.Text = Strings.T("LabelPlayerSource");
            LabelShowCard.Text = Strings.T("LabelShowCard");
            LabelCardStyle.Text = Strings.T("LabelCardStyle");
            LabelCrossfade.Text = Strings.T("LabelCrossfade");

            PopulateCombo(CmbPlayer, new[] { Strings.T("Player0"), Strings.T("Player1"), Strings.T("Player2"), Strings.T("Player3"), Strings.T("Player4") });
            PopulateCombo(CmbShowCard, new[] { Strings.T("Card0"), Strings.T("Card1"), Strings.T("Card2"), Strings.T("Card3") });
            PopulateCombo(CmbCardStyle, new[] { Strings.T("Style0"), Strings.T("Style1") });
            PopulateCombo(CmbCrossfade, new[] { Strings.T("Crossfade0"), "1 s", "2 s", "3 s", "4 s", "5 s", "6 s", "7 s", "8 s" });

            ChkGameMixer.Content = Strings.T("ChkGameMixer");
            ChkAutoRoute.Content = Strings.T("ChkAutoRoute");
            ChkAccent.Content = Strings.T("ChkAccent");
            ChkMood.Content = Strings.T("ChkMood");
            ChkPauseExit.Content = Strings.T("ChkPauseExit");
            ChkOffline.Content = Strings.T("ChkOffline");
            ChkLyrics.Content = Strings.T("ChkLyrics");
            ChkOnlineLyrics.Content = Strings.T("ChkOnlineLyrics");
            ChkSeekStrip.Content = Strings.T("ChkSeekStrip");
            ChkStickShortcuts.Content = Strings.T("ChkStickShortcuts");
            ChkKeyboardShortcuts.Content = Strings.T("ChkKeyboardShortcuts");
            BtnSaveSettings.Content = Strings.T("BtnSaveSettings");

            HeadingManage.Text = Strings.T("HeadingManage");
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
            ToolSignTitle.Text = Strings.T("ToolSignTitle");
            BtnTestSignIn.Content = Strings.T("BtnTestSignIn");
            RefreshSignIn();
            BtnManageUninstall.Content = Strings.T("BtnUninstallShort");
        }

        private static void PopulateCombo(ComboBox box, string[] labels)
        {
            int idx = box.SelectedIndex;
            box.Items.Clear();
            foreach (string l in labels) box.Items.Add(l);
            box.SelectedIndex = idx >= 0 && idx < labels.Length ? idx : 0;
        }

        private void ScanPcBuilds(string savedBuildFolder)
        {
            var found = new List<RunnerCandidate>();
            var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

            void AddAll(IEnumerable<RunnerCandidate> list)
            {
                foreach (var c in list)
                {
                    if (seen.Add(c.TargetDir)) found.Add(c);
                }
            }

            if (!string.IsNullOrWhiteSpace(savedBuildFolder))
            {
                AddAll(RunnerDiscovery.DiscoverTargets(savedBuildFolder, ViceWaveEdition.Standalone));
                AddAll(RunnerDiscovery.DiscoverTargets(savedBuildFolder, ViceWaveEdition.Kerosene));
                AddAll(RunnerDiscovery.DiscoverTargets(savedBuildFolder, ViceWaveEdition.Vise));
            }
            AddAll(RunnerDiscovery.ScanCommonRunners(ViceWaveEdition.Standalone));
            AddAll(RunnerDiscovery.ScanCommonRunners(ViceWaveEdition.Kerosene));
            AddAll(RunnerDiscovery.ScanCommonRunners(ViceWaveEdition.Vise));

            _discoveredPcBuilds = found;

            if (string.IsNullOrWhiteSpace(TxtBuildFolder.Text) && _discoveredPcBuilds.Count > 0)
            {
                _loading = true;
                TxtBuildFolder.Text = _discoveredPcBuilds[0].TargetDir;
                _loading = false;
            }
        }

        private void RefreshHomeUi()
        {
            BuildsListPanel.Children.Clear();
            if (_discoveredPcBuilds.Count == 0)
            {
                TxtNoBuilds.Visibility = Visibility.Visible;
                BtnShowAllBuilds.Visibility = Visibility.Collapsed;
            }
            else
            {
                TxtNoBuilds.Visibility = Visibility.Collapsed;
                int limit = _showAllBuilds ? _discoveredPcBuilds.Count : Math.Min(3, _discoveredPcBuilds.Count);
                BtnShowAllBuilds.Visibility = _discoveredPcBuilds.Count > 3 ? Visibility.Visible : Visibility.Collapsed;
                BtnShowAllBuilds.Content = _showAllBuilds ? Strings.T("BtnBack") : Strings.F("LinkShowAll", _discoveredPcBuilds.Count);

                for (int i = 0; i < limit; i++)
                {
                    var cand = _discoveredPcBuilds[i];
                    bool isSelected = _selected != null && string.Equals(_selected.TargetDir, cand.TargetDir, StringComparison.OrdinalIgnoreCase);

                    string statusText = Strings.T(StatusKey(cand));

                    var row = new Border
                    {
                        Background = isSelected ? new SolidColorBrush(Color.FromRgb(0x26, 0x1B, 0x3D)) : Brushes.Transparent,
                        BorderBrush = (Brush)FindResource("BorderHairline"),
                        BorderThickness = i > 0 ? new Thickness(0, 1, 0, 0) : new Thickness(0),
                        Padding = new Thickness(18, 13, 18, 13),
                        Cursor = Cursors.Hand
                    };

                    var grid = new Grid();
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(160) });
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(180) });
                    grid.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });

                    var nameTb = new TextBlock
                    {
                        Text = cand.BuildName,
                        FontSize = 13.5,
                        FontWeight = FontWeights.SemiBold,
                        Foreground = (Brush)FindResource("TextPrimary"),
                        TextTrimming = TextTrimming.CharacterEllipsis,
                        VerticalAlignment = VerticalAlignment.Center
                    };
                    var statusTb = new TextBlock
                    {
                        Text = statusText,
                        FontSize = 12.5,
                        Foreground = cand.HasViceWave
                            ? (Brush)FindResource("TextSecondary")
                            : (Brush)FindResource("TextMuted"),
                        TextTrimming = TextTrimming.CharacterEllipsis,
                        VerticalAlignment = VerticalAlignment.Center,
                        Margin = new Thickness(8, 0, 8, 0)
                    };
                    var pathTb = new TextBlock
                    {
                        Text = cand.TargetDir,
                        FontSize = 12,
                        FontFamily = (FontFamily)FindResource("MonoFont"),
                        Foreground = (Brush)FindResource("TextMuted"),
                        TextTrimming = TextTrimming.CharacterEllipsis,
                        HorizontalAlignment = HorizontalAlignment.Right,
                        VerticalAlignment = VerticalAlignment.Center
                    };

                    Grid.SetColumn(nameTb, 0);
                    Grid.SetColumn(statusTb, 1);
                    Grid.SetColumn(pathTb, 2);
                    grid.Children.Add(nameTb);
                    grid.Children.Add(statusTb);
                    grid.Children.Add(pathTb);
                    row.Child = grid;

                    var captured = cand;
                    row.MouseLeftButtonUp += (s, args) =>
                    {
                        _loading = true;
                        TxtBuildFolder.Text = captured.TargetDir;
                        if (captured.Edition == ViceWaveEdition.Vise) RbVise.IsChecked = true;
                        else if (captured.HasViceWave && captured.Edition == ViceWaveEdition.Kerosene) RbKerosene.IsChecked = true;
                        else if (captured.HasViceWave || RbVise.IsChecked == true) RbStandalone.IsChecked = true;
                        _loading = false;
                        _stationNameDirty = false;
                        RefreshDetection();
                        RefreshHomeUi();
                    };
                    BuildsListPanel.Children.Add(row);
                }
            }

            if (_selected != null)
            {
                TxtRowStationBadge.Text = _selected.HasViceWaveVise ? "VISE" : _selected.HasViceWaveStandalone ? "Standalone"
                    : _selected.HasViceWaveKerosene ? "Kerosene" : "";
                bool installed = _selected.HasViceWave;
                BtnHomePrimary.Content = Strings.T(installed ? "BtnUpdate" : "BtnInstallMain");
            }
            else
            {
                TxtRowStationBadge.Text = "";
                BtnHomePrimary.Content = Strings.T("BtnInstallMain");
            }
        }

        private void OpenInstall_Click(object sender, RoutedEventArgs e) => ShowView(ViewInstall);
        private void OpenStudio_Click(object sender, RoutedEventArgs e) => ShowView(ViewStudio);
        private void OpenManage_Click(object sender, RoutedEventArgs e) => ShowView(ViewManage);
        private void BackHome_Click(object sender, RoutedEventArgs e) => ShowView(ViewHome);

        private void BrowseHomeBuild_Click(object sender, RoutedEventArgs e)
        {
            string picked = PickFolder(TxtBuildFolder.Text, Strings.T("LabelBuildFolder"));
            if (picked == null) return;
            TxtBuildFolder.Text = picked;
            ScanPcBuilds(picked);
            RefreshDetection();
            RefreshHomeUi();
        }

        private void RescanHome_Click(object sender, RoutedEventArgs e)
        {
            ScanPcBuilds(TxtBuildFolder.Text);
            RefreshDetection();
            RefreshHomeUi();
        }

        private void ToggleShowAllBuilds_Click(object sender, RoutedEventArgs e)
        {
            _showAllBuilds = !_showAllBuilds;
            RefreshHomeUi();
        }

        private void Edition_Changed(object sender, RoutedEventArgs e)
        {
            if (_loading || ViewInstall == null) return;
            RefreshDetection();
        }

        private void Folders_Changed(object sender, TextChangedEventArgs e)
        {
            if (_loading) return;
            _stationNameDirty = false;
            RefreshDetection();
        }

        private void Target_Changed(object sender, SelectionChangedEventArgs e)
        {
            if (_loading || CmbTargets.SelectedIndex < 0 || CmbTargets.SelectedIndex >= _candidates.Count) return;
            _selected = _candidates[CmbTargets.SelectedIndex];
            _stationNameDirty = false;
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

            string buildInput = TxtBuildFolder.Text.Trim();
            string previousTarget = string.Equals(buildInput, _lastBuildInput, StringComparison.OrdinalIgnoreCase) ? _selected?.TargetDir : null;
            _lastBuildInput = buildInput;
            _candidates = RunnerDiscovery.DiscoverTargets(buildInput, SelectedEdition);
            _selected = _candidates.FirstOrDefault(c => string.Equals(c.TargetDir, previousTarget, StringComparison.OrdinalIgnoreCase))
                ?? _candidates.FirstOrDefault();

            if (_candidates.Count > 1)
            {
                _loading = true;
                CmbTargets.Items.Clear();
                foreach (var c in _candidates) CmbTargets.Items.Add($"{c.BuildName} ({c.TargetDir})");
                CmbTargets.SelectedIndex = _candidates.IndexOf(_selected);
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
                BtnInstall.Content = Strings.T("BtnInstall");
                BtnInstall.IsEnabled = false;
                return;
            }

            DetectionCard.Visibility = Visibility.Visible;
            if (_selected != null)
            {
                ShowOffer(out string note);
                if (!_musicEdited)
                {
                    string music = ViceWaveInstaller.ReadMusicFolder(_selected.TargetDir, SelectedEdition);
                    if (music != null && music != TxtMusicFolder.Text) { bool was = _loading; _loading = true; TxtMusicFolder.Text = music; _loading = was; }
                }
                DetectTitle.Text = _selected.BuildName;
                DetectTitle.Foreground = (Brush)FindResource("AccentAmber");

                var parts = new List<string> { _selected.TargetDir };
                if (SelectedEdition == ViceWaveEdition.Kerosene)
                    parts.Add(Strings.F("DetectKero", _selected.KeroseneVersion ?? Strings.T("DetectDetected")));
                else
                    parts.Add(Strings.T(SelectedEdition == ViceWaveEdition.Vise ? "DetectViseReady" : "DetectStandaloneReady"));

                if (_selected.IsVise) parts.Add(_selected.ViseWarning ?? "Use VISE setup to update its ViceHook.dll bridge.");
                else if (_selected.ViceHookVersion != null) parts.Add("ViceHook " + _selected.ViceHookVersion);
                if (note != null) parts.Add(note);

                if (_selected.OldAdapters.Count > 0)
                    parts.Add(Strings.F("DetectOldAdapters", _selected.OldAdapters.Count));

                DetectDetail.Text = string.Join("\n", parts);
                bool updating = _selected.Has(SelectedEdition);
                BtnInstall.Content = Strings.T(updating ? "BtnUpdate" : "BtnInstall");
                BtnInstall.IsEnabled = !_busy;
            }
            else
            {
                BtnInstall.Content = Strings.T("BtnInstall");
                BtnInstall.IsEnabled = false;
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
                    standaloneCheck.AddRange(RunnerDiscovery.DiscoverTargets(rawBuild, ViceWaveEdition.Vise));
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
                    ShowOffer(out _);
                    string problem = RunnerDiscovery.ViseProblem(rawBuild);
                    if (problem != null) DetectDetail.Text = problem;
                }
                else
                {
                    bool vise = SelectedEdition == ViceWaveEdition.Vise;
                    DetectTitle.Text = Strings.T(vise ? "DetectNoVise" : "DetectNoVh");
                    DetectTitle.Foreground = (Brush)FindResource("ErrorBrush");
                    ShowOffer(out string note);
                    DetectDetail.Text = note ?? Strings.T(vise ? "DetectNoViseDetail" : "DetectNoVhDetail");
                }
            }
        }

        private void RefreshManageCard()
        {
            if (_selected == null)
            {
                ManageBuildTitle.Text = Strings.T("ManageBuildNone");
                ManageBuildDetail.Text = "";
                BtnManageUpdate.IsEnabled = false;
                BtnManageSwitch.IsEnabled = false;
                BtnManageUninstall.IsEnabled = false;
                return;
            }

            bool hasAny = _selected.HasViceWave;

            ManageBuildTitle.Text = _selected.BuildName;
            string status = Strings.T(StatusKey(_selected));
            ManageBuildDetail.Text = $"{_selected.TargetDir}\n{status}";
            if (_selected.ViseWarning != null) ManageBuildDetail.Text += "\n" + _selected.ViseWarning;

            BtnManageUpdate.Content = Strings.T("BtnUpdate");
            BtnManageUpdate.IsEnabled = hasAny && !_busy;

            BtnManageSwitch.Content = Strings.T(_selected.Edition != ViceWaveEdition.Kerosene ? "BtnSwitchToKero" : _selected.IsVise ? "BtnSwitchToVise" : "BtnSwitchToStand");
            BtnManageSwitch.IsEnabled = hasAny && !_busy;

            BtnManageUninstall.IsEnabled = hasAny && !_busy;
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
            if (games.Count > 0 && string.IsNullOrWhiteSpace(TxtGameFolder.Text))
                TxtGameFolder.Text = games[0];

            ScanPcBuilds(TxtBuildFolder.Text);
            if (_discoveredPcBuilds.Count == 0)
            {
                SetStatus(Strings.T("ErrNoRunnersFound"), true);
                return;
            }
            SetStatus(Strings.F("MsgFoundBuild", _discoveredPcBuilds[0].BuildName), false);
            RefreshDetection();
            RefreshHomeUi();
        }

        private async void InstallKerosene_Click(object sender, RoutedEventArgs e)
        {
            if (_busy || _offer == Offer.None) return;
            var offer = _offer;
            try
            {
                var plan = KeroseneInstaller.PlanFor(_selected?.TargetDir ?? TxtBuildFolder.Text);
                var running = RunnerDiscovery.RunningGameProcesses(plan.BuildRoot, RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text));
                if (running.Count > 0)
                {
                    SetStatus(Strings.F("MsgCloseGame", string.Join(", ", running)), true);
                    return;
                }
                _busy = true;
                BtnInstallKerosene.IsEnabled = false;
                BtnInstall.IsEnabled = false;
                if (offer == Offer.InstallViceHook || offer == Offer.UpdateViceHook)
                {
                    string got = await OfficialReleases.InstallViceHookAsync(plan.TargetDir, KeroseneInstaller.LoaderFolder(plan, forViceHook: true), msg => SafeUi(() => SetStatus(msg, false)));
                    ScanPcBuilds(TxtBuildFolder.Text);
                    RefreshDetection();
                    SetStatus(Strings.F("MsgVhInstalled", got), false, true);
                    return;
                }
                Action<string> progress = msg => SafeUi(() => SetStatus(msg, false));
                string version = offer == Offer.UpdateKerosene
                    ? await Task.Run(() => KeroseneInstaller.UpdateAsync(plan, progress))
                    : await KeroseneInstaller.InstallAsync(plan, progress);
                ScanPcBuilds(TxtBuildFolder.Text);
                RefreshDetection();
                SetStatus(offer == Offer.UpdateKerosene ? Strings.T("MsgKeroUpdated") : Strings.F("MsgKeroInstalled", version, plan.TargetDir), false, true);
            }
            catch (Exception ex)
            {
                SetStatus(ex.Message, true);
            }
            finally
            {
                _busy = false;
                BtnInstallKerosene.IsEnabled = true;
                UpdateDetectionCard();
            }
        }

        private async void Install_Click(object sender, RoutedEventArgs e)
        {
            bool isUpdate = _selected != null && _selected.Has(SelectedEdition);
            await RunInstallOrUpdateAsync(SelectedEdition, isUpdate, false);
        }

        private async void ManageUpdate_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) return;
            var ed = _selected.Edition;   // Standalone in VISE's folder becomes the VISE edition
            await RunInstallOrUpdateAsync(ed, true, true);
        }

        private async void ManageSwitch_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) return;
            var targetEd = _selected.Edition != ViceWaveEdition.Kerosene ? ViceWaveEdition.Kerosene : _selected.OwnMenuEdition;
            if (targetEd == ViceWaveEdition.Kerosene && !_selected.HasKerosene)
            {
                RbKerosene.IsChecked = true;
                ShowView(ViewInstall);
                SetStatus(Strings.T("DetectNeedsKeroDetail"), true);
                return;
            }
            await RunInstallOrUpdateAsync(targetEd, false, true);
        }

        private async Task RunInstallOrUpdateAsync(ViceWaveEdition edition, bool isUpdate, bool fromManage)
        {
            if (_busy) return;
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null) { ReportOp(fromManage, Strings.T("ErrPickGame"), true); return; }
            if (_selected == null) { ReportOp(fromManage, Strings.T("ErrPickBuild"), true); return; }

            string target = _selected.TargetDir;
            string music = (_musicEdited ? null : ViceWaveInstaller.ReadMusicFolder(target, edition)) ?? TxtMusicFolder.Text.Trim();
            string station = _stationNameDirty ? TxtStationName.Text.Trim() : null;
            string customLogo = _customLogoPath;

            _busy = true;
            UpdateDetectionCard();
            RefreshManageCard();
            try
            {
                var plan = KeroseneInstaller.PlanFor(target);
                await OfficialReleases.EnsureLoaderAsync(KeroseneInstaller.LoaderFolder(plan, forViceHook: true),
                    msg => SafeUi(() => ReportOp(fromManage, msg, false)));
                string note = null;
                string backup = await Task.Run(() =>
                    ViceWaveInstaller.Install(game, target, edition, music, station, customLogo,
                        msg => SafeUi(() => ReportOp(fromManage, msg, false)), out note));

                ViceWaveInstaller.SavePaths(new SavedPaths
                {
                    GameFolder = game,
                    BuildFolder = target,
                    MusicFolder = music,
                    Edition = (int)edition,
                    Language = Strings.IsSpanish ? "es" : "en"
                });

                ScanPcBuilds(TxtBuildFolder.Text);
                RefreshDetection();
                RefreshHomeUi();
                RefreshManageCard();

                string key = isUpdate
                    ? (edition == ViceWaveEdition.Kerosene ? "MsgUpdatedKero" : edition == ViceWaveEdition.Vise ? "MsgUpdatedVise" : "MsgUpdatedStand")
                    : (edition == ViceWaveEdition.Kerosene ? "MsgInstalledKero" : edition == ViceWaveEdition.Vise ? "MsgInstalledVise" : "MsgInstalledStand");
                string edText = Strings.T(key);
                if (!string.IsNullOrEmpty(backup)) edText += Strings.T("MsgBackedUp");
                if (note != null) edText += " " + note;
                ReportOp(fromManage, edText, note != null, note == null);

                // The YouTube tools, once ViceWave itself is in: without them only the imports are missing.
                var tools = OfficialReleases.MissingTools(target);
                if (tools.Count > 0)
                {
                    try
                    {
                        if (await DownloadToolsAsync(target, tools, msg => ReportOp(fromManage, msg, false)))
                            ReportOp(fromManage, edText + " " + Strings.T("MsgToolsReady"), note != null, note == null);
                    }
                    catch (Exception ex) { ReportOp(fromManage, edText + " " + ex.Message, true); }
                }
            }
            catch (Exception ex)
            {
                ReportOp(fromManage, ex.Message, true);
            }
            finally
            {
                _busy = false;
                UpdateDetectionCard();
                RefreshManageCard();
            }
        }

        private void ReportOp(bool toTools, string text, bool isError, bool isSuccess = false)
        {
            SetStatus(text, isError, isSuccess);
            if (toTools)
            {
                ToolsStatusText.Text = text;
                ToolsStatusText.Foreground = (Brush)FindResource(isError ? "ErrorBrush" : isSuccess ? "SuccessBrush" : "TextSecondary");
            }
        }

        private void SafeUi(Action action)
        {
            if (Dispatcher.HasShutdownStarted || Dispatcher.HasShutdownFinished) return;
            Dispatcher.BeginInvoke(action);
        }

        private void StationName_TextChanged(object sender, TextChangedEventArgs e)
        {
            if (!_loading) _stationNameDirty = true;
        }

        private int _inspection;
        private async void CheckWheel(bool repair = false)
        {
            int ticket = ++_inspection;
            bool es = Strings.IsSpanish;
            DiskSmall.Source = DiskLarge.Source = null;
            DiskStatus.Text = "";
            BtnRepairIcon.Visibility = Visibility.Collapsed;
            if (_selected == null || !(_selected.HasViceWaveKerosene || _selected.HasViceWaveStandalone || _selected.HasViceWaveVise)) return;
            string target = _selected.TargetDir;
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null) { DiskStatus.Text = Strings.T("ErrPickGame"); return; }
            if (repair && _busy) return;
            if (repair) { _busy = true; BtnApplyLogo.IsEnabled = false; }
            DiskStatus.Text = es ? "Comprobando la radio…" : "Checking both wheel sizes…";
            try
            {
                if (repair) {
                    var running = RunnerDiscovery.RunningGameProcesses(target, game);
                    if (running.Count > 0) throw new InvalidOperationException(Strings.F("MsgCloseGame", string.Join(", ", running)));
                }
                var result = await Task.Run(() => {
                    var logo = ViceWaveInstaller.InstalledArtwork(target);
                    if (repair) RadioIconPatcher.PlaceStationPicture(game, logo);
                    return RadioIconPatcher.InspectArtwork(game, logo);
                });
                if (ticket != _inspection || target != _selected?.TargetDir) return;
                DiskLarge.Source = result.Large;
                DiskSmall.Source = result.Small;
                DiskStatus.Text = result.Matches
                    ? (es ? "Ambos tamaños coinciden con el logo instalado." : "Both wheel sizes match the installed logo.")
                    : (es ? "La radio muestra otra imagen." : "The wheel artwork differs from the installed logo.");
                BtnRepairIcon.Content = es ? "Reparar" : "Repair wheel";
                BtnRepairIcon.Visibility = result.Matches ? Visibility.Collapsed : Visibility.Visible;
            }
            catch (Exception ex) {
                if (ticket == _inspection) {
                    DiskStatus.Text = ex.Message;
                    BtnRepairIcon.Content = es ? "Reintentar" : "Recheck";
                    BtnRepairIcon.Visibility = Visibility.Visible;
                }
            }
            finally { if (repair) { _busy = false; BtnApplyLogo.IsEnabled = true; } }
        }
        private void RepairIcon_Click(object sender, RoutedEventArgs e)
        {
            CheckWheel(DiskLarge.Source != null);
        }

        private void LoadStudioFromTarget()
        {
            CheckWheel();
            _customLogoPath = null;
            if (_selected == null)
            {
                StandaloneSettingsPanel.IsEnabled = false;
                BtnSaveSettings.IsEnabled = false;
                SubStandaloneIni.Text = Strings.T("MsgSelectBuildFirst");
                return;
            }

            _loading = true;
            TxtStationName.Text = ViceWaveInstaller.ReadStationName(_selected.TargetDir);
            _stationNameDirty = false;
            _resetLogoRequested = false;
            string installedPng = ViceWaveInstaller.StationFile(_selected.TargetDir, "logo.png");
            LoadPreviewImage(File.Exists(installedPng) ? installedPng : null);

            bool keroseneOnly = _selected.HasViceWaveKerosene && !_selected.HasViceWaveStandalone && !_selected.HasViceWaveVise;
            StandaloneSettingsPanel.IsEnabled = !keroseneOnly;
            BtnSaveSettings.IsEnabled = !keroseneOnly;
            SubStandaloneIni.Text = Strings.T(keroseneOnly ? "SubKeroseneNote" : "SubStandaloneIni");

            var s = ViceWaveInstaller.LoadStandaloneSettings(_selected.TargetDir);
            CmbPlayer.SelectedIndex = Math.Max(0, Math.Min(4, s.Player));
            CmbShowCard.SelectedIndex = Math.Max(0, Math.Min(3, s.ShowCard));
            CmbCardStyle.SelectedIndex = Math.Max(0, Math.Min(1, s.CardStyle));
            int cfIdx = Array.IndexOf(CrossfadeMap, s.Crossfade);
            CmbCrossfade.SelectedIndex = cfIdx >= 0 ? cfIdx : 3;

            ChkGameMixer.IsChecked = s.GameMixer;
            ChkAutoRoute.IsChecked = s.AutoRoute;
            ChkAccent.IsChecked = s.AlbumArtAccent;
            ChkMood.IsChecked = s.DynamicMood;
            ChkPauseExit.IsChecked = s.PauseOnExit;
            ChkOffline.IsChecked = s.OfflineMode;
            ChkLyrics.IsChecked = s.SyncedLyrics;
            ChkOnlineLyrics.IsChecked = s.FindLyricsOnline;
            ChkSeekStrip.IsChecked = s.SeekStrip;
            ChkStickShortcuts.IsChecked = s.StickShortcuts;
            ChkKeyboardShortcuts.IsChecked = s.KeyboardShortcuts;
            _loading = false;
        }

        private void LoadPreviewImage(string path)
        {
            try
            {
                var bmp = new BitmapImage();
                bmp.BeginInit();
                bmp.CacheOption = BitmapCacheOption.OnLoad;
                bmp.CreateOptions = BitmapCreateOptions.IgnoreImageCache;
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
                Filter = Strings.T("FileFilterImages")
            };
            if (dlg.ShowDialog() == true)
            {
                _customLogoPath = dlg.FileName;
                _resetLogoRequested = false;
                if (!dlg.FileName.EndsWith(".bc1", StringComparison.OrdinalIgnoreCase))
                    LoadPreviewImage(_customLogoPath);
                StudioStatusText.Text = Strings.F("MsgLogoReady", Path.GetFileName(_customLogoPath));
                StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
            }
        }

        private void ResetLogo_Click(object sender, RoutedEventArgs e)
        {
            _customLogoPath = null;
            _resetLogoRequested = true;
            TxtStationName.Text = "Vice Spotify";
            LoadPreviewImage(null);
            StudioStatusText.Text = Strings.T("MsgLogoDefault");
            StudioStatusText.Foreground = (Brush)FindResource("TextSecondary");
        }

        private async void ApplyArtwork_Click(object sender, RoutedEventArgs e)
        {
            if (_busy) return;
            if (_selected == null) { StudioStatusText.Text = Strings.T("MsgSelectBuildFirst"); StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            string game = RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text);
            if (game == null) { StudioStatusText.Text = Strings.T("ErrPickGame"); StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            var running = RunnerDiscovery.RunningGameProcesses(_selected.TargetDir, game);
            if (running.Count > 0)
            {
                StudioStatusText.Text = Strings.F("MsgCloseGame", string.Join(", ", running));
                StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush");
                return;
            }

            string target = _selected.TargetDir;
            string name = TxtStationName.Text.Trim();
            string logo = _customLogoPath;
            bool reset = _resetLogoRequested;

            _busy = true;
            BtnApplyLogo.IsEnabled = false;
            BtnChooseLogo.IsEnabled = false;
            BtnResetLogo.IsEnabled = false;
            try
            {
                await Task.Run(() => ViceWaveInstaller.SaveStationAppearance(game, target, name, logo,
                    msg => SafeUi(() => { StudioStatusText.Text = msg; }), reset));
                _resetLogoRequested = false;
                _stationNameDirty = false;
                _customLogoPath = null;
                CheckWheel();
                StudioStatusText.Text = Strings.T("MsgArtworkApplied");
                StudioStatusText.Foreground = (Brush)FindResource("SuccessBrush");
            }
            catch (Exception ex)
            {
                StudioStatusText.Text = ex.Message;
                StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
            finally
            {
                _busy = false;
                BtnApplyLogo.IsEnabled = true;
                BtnChooseLogo.IsEnabled = true;
                BtnResetLogo.IsEnabled = true;
            }
        }

        private void SaveSettings_Click(object sender, RoutedEventArgs e)
        {
            if (_selected == null) { StudioStatusText.Text = Strings.T("MsgSelectBuildFirst"); StudioStatusText.Foreground = (Brush)FindResource("ErrorBrush"); return; }
            try
            {
                var s = ViceWaveInstaller.LoadStandaloneSettings(_selected.TargetDir);
                s.Player = Math.Max(0, CmbPlayer.SelectedIndex);
                s.ShowCard = Math.Max(0, CmbShowCard.SelectedIndex);
                s.CardStyle = Math.Max(0, CmbCardStyle.SelectedIndex);
                s.Crossfade = CrossfadeMap[Math.Max(0, Math.Min(CrossfadeMap.Length - 1, CmbCrossfade.SelectedIndex))];
                s.GameMixer = ChkGameMixer.IsChecked == true;
                s.AutoRoute = ChkAutoRoute.IsChecked == true;
                s.AlbumArtAccent = ChkAccent.IsChecked == true;
                s.DynamicMood = ChkMood.IsChecked == true;
                s.PauseOnExit = ChkPauseExit.IsChecked == true;
                s.OfflineMode = ChkOffline.IsChecked == true;
                s.SyncedLyrics = ChkLyrics.IsChecked == true;
                s.FindLyricsOnline = ChkOnlineLyrics.IsChecked == true;
                s.SeekStrip = ChkSeekStrip.IsChecked == true;
                s.StickShortcuts = ChkStickShortcuts.IsChecked == true;
                s.KeyboardShortcuts = ChkKeyboardShortcuts.IsChecked == true;
                if (string.IsNullOrWhiteSpace(s.MusicFolder) && !string.IsNullOrWhiteSpace(TxtMusicFolder.Text))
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
            var missing = _selected == null ? new List<ImportTool>(OfficialReleases.ImportTools) : OfficialReleases.MissingTools(_selected.TargetDir);
            OfficialReleases.Space(missing, out int download, out int disk, out int free);
            ToolsDepStatus.Text = missing.Count == 0 ? Strings.T("ToolDepsInstalled")
                : Strings.F("ToolDepsMissing", string.Join(", ", missing.ConvertAll(tool => tool.Name)), download, disk, free);
            BtnInstallDeps.Content = Strings.T(missing.Count == 0 ? "BtnToolsUpdate" : "BtnToolsDownload");
            BtnInstallDeps.IsEnabled = _selected != null && !_busy;
            RefreshSignIn();
        }

        private bool _signInLoading;

        private void RefreshSignIn()
        {
            var mode = SignInMode.Off;
            try { if (_selected != null) mode = YouTubeSignIn.State(_selected.TargetDir); } catch (IOException) { }
            _signInLoading = true;
            CmbSignIn.ItemsSource = new[] { Strings.T("SignOff"), Strings.T("SignFirefox"), Strings.T("SignFile") };
            CmbSignIn.SelectedIndex = mode == SignInMode.Custom ? -1 : (int)mode;
            _signInLoading = false;
            ToolSignDesc.Text = Strings.T(mode == SignInMode.Custom ? "ToolSignCustom" : "ToolSignDesc");
            CmbSignIn.IsEnabled = _selected != null && !_busy;
            BtnTestSignIn.IsEnabled = _selected != null && !_busy && mode != SignInMode.Off && OfficialReleases.MissingTools(_selected.TargetDir).TrueForAll(tool => tool.Part != OfficialReleases.YtDlp);
        }

        private void SaySignIn(string text, string brush)
        {
            ToolsStatusText.Text = text;
            ToolsStatusText.Foreground = (Brush)FindResource(brush);
        }

        private void SignIn_Changed(object sender, SelectionChangedEventArgs e)
        {
            if (_loading || _signInLoading || _selected == null || CmbSignIn.SelectedIndex < 0) return;
            string target = _selected.TargetDir;
            var mode = (SignInMode)CmbSignIn.SelectedIndex;
            try
            {
                string cookies = null;
                if (mode == SignInMode.File)
                {
                    var dlg = new Microsoft.Win32.OpenFileDialog { Title = Strings.T("PickCookies"), Filter = Strings.T("FileFilterCookies") };
                    string found = YouTubeSignIn.FoundCookies(target);
                    if (found != null) { dlg.InitialDirectory = Path.GetDirectoryName(found); dlg.FileName = Path.GetFileName(found); }
                    if (dlg.ShowDialog(this) != true) { RefreshSignIn(); return; }
                    if (!YouTubeSignIn.LooksLikeCookies(dlg.FileName)) { RefreshSignIn(); SaySignIn(Strings.T("ErrCookies"), "ErrorBrush"); return; }
                    cookies = dlg.FileName;
                }
                YouTubeSignIn.Set(target, mode, cookies);
                RefreshSignIn();
                if (mode == SignInMode.Firefox && !YouTubeSignIn.FirefoxReady()) SaySignIn(Strings.T("MsgNoFirefox"), "ErrorBrush");
                else SaySignIn(Strings.T(mode == SignInMode.Off ? "MsgSignOff" : "MsgSignSaved"), "SuccessBrush");
            }
            catch (Exception ex) { RefreshSignIn(); SaySignIn(ex.Message, "ErrorBrush"); }
        }

        private async void TestSignIn_Click(object sender, RoutedEventArgs e)
        {
            if (_busy || _selected == null) return;
            string target = _selected.TargetDir;
            _busy = true;
            RefreshToolStatus();
            RefreshManageCard();
            SaySignIn(Strings.T("MsgSignTesting"), "TextSecondary");
            try
            {
                string error = await Task.Run(() => YouTubeSignIn.Test(target));
                SaySignIn(error == null ? Strings.T("MsgSignWorks") : Strings.F("MsgSignFailed", error), error == null ? "SuccessBrush" : "ErrorBrush");
            }
            catch (Exception ex) { SaySignIn(ex.Message, "ErrorBrush"); }
            finally
            {
                _busy = false;
                RefreshToolStatus();
                RefreshManageCard();
            }
        }

        // Asks first, with the space they take. True when they were downloaded.
        private async Task<bool> DownloadToolsAsync(string target, List<ImportTool> tools, Action<string> say)
        {
            OfficialReleases.Space(tools, out int download, out int disk, out int free);
            string text = Strings.F("AskTools", string.Join(", ", tools.ConvertAll(tool => tool.Name)), download, disk, free, OfficialReleases.ToolsFolder(target));
            if (MessageBox.Show(this, text, Strings.T("AskToolsTitle"), MessageBoxButton.YesNo, MessageBoxImage.Question) != MessageBoxResult.Yes) return false;
            await Task.Run(() => OfficialReleases.InstallToolsAsync(target, tools, msg => SafeUi(() => say(msg))));
            return true;
        }

        private async Task CheckForUpdatesAsync(bool silent)
        {
            if (_checkingUpdates) return;
            _checkingUpdates = true;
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
                _checkingUpdates = false;
                if (!silent) BtnCheckUpdates.IsEnabled = true;
            }
        }

        private async void CheckUpdates_Click(object sender, RoutedEventArgs e)
        {
            if (_availableUpdate != null) { await RunSelfUpdateAsync(); return; }
            await CheckForUpdatesAsync(silent: false);
        }

        private async void DownloadUpdate_Click(object sender, RoutedEventArgs e) => await RunSelfUpdateAsync();

        private async Task RunSelfUpdateAsync()
        {
            if (_availableUpdate == null || _busy) return;
            _busy = true;
            BtnDownloadUpdate.IsEnabled = false;
            BtnCheckUpdates.IsEnabled = false;
            try
            {
                await UpdateService.DownloadAndLaunchMsiAsync(_availableUpdate, msg =>
                    SafeUi(() =>
                    {
                        HomeStatusText.Text = msg;
                        SetStatus(msg, false);
                        ToolsStatusText.Text = msg;
                        ToolsStatusText.Foreground = (Brush)FindResource("TextSecondary");
                    }));
                Application.Current.Shutdown();
            }
            catch (Exception ex)
            {
                HomeStatusText.Text = ex.Message;
                SetStatus(ex.Message, true);
                ToolsStatusText.Text = ex.Message;
                ToolsStatusText.Foreground = (Brush)FindResource("ErrorBrush");
            }
            finally
            {
                _busy = false;
                BtnDownloadUpdate.IsEnabled = true;
                BtnCheckUpdates.IsEnabled = true;
            }
        }

        private void ExportLog_Click(object sender, RoutedEventArgs e)
        {
            try
            {
                string file = ViceWaveInstaller.ExportDiagnosticLog(RunnerDiscovery.ValidateGameFolder(TxtGameFolder.Text), _selected?.TargetDir);
                ToolsStatusText.Text = Strings.F("MsgLogSaved", file);
                ToolsStatusText.Foreground = (Brush)FindResource("SuccessBrush");
                string explorer = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.Windows), "explorer.exe");
                try { using (Process.Start(new ProcessStartInfo(explorer, $"/select,\"{file}\"") { UseShellExecute = false })) { } } catch { }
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
            if (_busy || _selected == null) return;
            string target = _selected.TargetDir;
            void Say(string text, string brush)
            {
                ToolsStatusText.Text = text;
                ToolsStatusText.Foreground = (Brush)FindResource(brush);
            }
            _busy = true;
            RefreshManageCard();
            BtnInstallDeps.IsEnabled = false;
            Say(Strings.T("MsgToolsChecking"), "TextSecondary");
            try
            {
                var tools = OfficialReleases.MissingTools(target);
                if (tools.Count == 0)
                {
                    if (await OfficialReleases.NewerDownloaderAsync(target) == null) { Say(Strings.T("MsgToolsCurrent"), "SuccessBrush"); return; }
                    tools.Add(OfficialReleases.ImportTools[0]);
                }
                bool done = await DownloadToolsAsync(target, tools, msg => Say(msg, "TextSecondary"));
                Say(done ? Strings.T("MsgToolsReady") : "", "SuccessBrush");
            }
            catch (Exception ex)
            {
                Say(ex.Message, "ErrorBrush");
            }
            finally
            {
                _busy = false;
                UpdateDetectionCard();
                RefreshManageCard();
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
                ScanPcBuilds(TxtBuildFolder.Text);
                RefreshDetection();
                RefreshHomeUi();
                RefreshManageCard();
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
