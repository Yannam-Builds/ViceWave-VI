using System.Collections.Generic;
using System.Globalization;

namespace ViceWaveStudio.Core
{
    public static class Strings
    {
        public static bool IsSpanish { get; set; } =
            CultureInfo.CurrentUICulture.TwoLetterISOLanguageName.Equals("es", System.StringComparison.OrdinalIgnoreCase);

        private static readonly Dictionary<string, (string En, string Es)> Map = new Dictionary<string, (string, string)>
        {
            ["WindowTitle"] = ("ViceWave Setup", "Instalador de ViceWave"),
            ["HomeHeadline"] = ("SET UP VICEWAVE", "CONFIGURAR VICEWAVE"),
            ["HomeSubtitle"] = ("Custom music radio for offline story mode, version {0}. You'll see every change before Setup makes it.", "Radio personalizada para el modo historia offline, versión {0}. Verás cada cambio antes de aplicarlo."),
            ["SectionOnThisPc"] = ("On this PC", "En este PC"),
            ["NoBuildsYet"] = ("No builds detected yet. Click Browse folder to choose your build.", "No se detectaron emuladores. Pulsa Examinar carpeta para elegir uno."),
            ["LinkBrowseFolder"] = ("Browse folder...", "Examinar carpeta..."),
            ["LinkRescan"] = ("Rescan", "Volver a buscar"),
            ["LinkShowAll"] = ("Show all {0}", "Mostrar todos ({0})"),
            ["SectionAlreadyHave"] = ("Already have ViceWave?", "¿Ya tienes ViceWave?"),
            ["RowStationTitle"] = ("Customize station & settings", "Personalizar estación y ajustes"),
            ["RowStationDesc"] = ("Change radio logo, station name, or Standalone ViceWave.ini settings.", "Cambia el logo de la radio, el nombre o los ajustes de ViceWave.ini."),
            ["RowManageTitle"] = ("Update, switch edition, or uninstall", "Actualizar, cambiar edición o desinstalar"),
            ["RowManageDesc"] = ("Manage installed copies of ViceWave, logs, and updates on this PC.", "Administra copias instaladas, registros y actualizaciones en este PC."),
            ["StatusInstalledStand"] = ("Standalone installed", "Independiente instalado"),
            ["StatusInstalledKero"] = ("Kerosene installed", "Kerosene instalado"),
            ["StatusNotInstalled"] = ("Not installed", "No instalado"),
            ["BtnClose"] = ("Close", "Cerrar"),
            ["BtnBack"] = ("Back", "Volver"),
            ["BtnInstallMain"] = ("Install ViceWave", "Instalar ViceWave"),

            ["HeadingInstall"] = ("INSTALL VICEWAVE", "INSTALAR VICEWAVE"),
            ["SubInstall"] = ("Pick an edition and confirm your folders before Setup writes any files.", "Elige una edición y confirma tus carpetas antes de copiar archivos."),
            ["LabelEdition"] = ("Edition", "Edición"),
            ["EdKeroTitle"] = ("Kerosene edition", "Edición Kerosene"),
            ["EdKeroDesc"] = ("In-game menu inside Kerosene. Installs SpotifyRadio.asi.", "Menú dentro de Kerosene. Instala SpotifyRadio.asi."),
            ["EdStandTitle"] = ("Standalone (no Kerosene)", "Independiente (sin Kerosene)"),
            ["EdStandDesc"] = ("No Kerosene needed. Built-in animated live editor (Ctrl+F7 / RB+Down) + ViceWave.ini.", "Sin Kerosene. Editor en vivo animado (Ctrl+F7 / RB+Abajo) y ViceWave.ini."),

            ["LabelGameFolder"] = ("Game folder", "Carpeta del juego"),
            ["LabelBuildFolder"] = ("Build folder", "Carpeta del emulador"),
            ["LabelTargetFolder"] = ("Target folder", "Carpeta destino"),
            ["LabelMusicFolder"] = ("Music folder", "Carpeta de música"),
            ["HintMusicFolder"] = ("Local Files and YouTube imports", "Archivos locales e importaciones de YouTube"),
            ["BtnBrowse"] = ("Browse", "Examinar"),
            ["BtnScan"] = ("Scan", "Buscar"),
            ["BtnInstallKerosene"] = ("Install Kerosene 0.14.5", "Instalar Kerosene 0.14.5"),
            ["BtnInstall"] = ("Install ViceWave", "Instalar ViceWave"),
            ["BtnUpdate"] = ("Update ViceWave", "Actualizar ViceWave"),
            ["BtnSwitchToStand"] = ("Switch to Standalone", "Cambiar a Independiente"),
            ["BtnSwitchToKero"] = ("Switch to Kerosene", "Cambiar a Kerosene"),
            ["BtnUninstallShort"] = ("Uninstall", "Desinstalar"),

            ["BannerUpdateText"] = ("ViceWave {0} is available", "ViceWave {0} disponible"),
            ["BtnDownloadUpdate"] = ("Download & Update", "Descargar y actualizar"),
            ["ToolUpdateTitle"] = ("Check for updates", "Buscar actualizaciones"),
            ["ToolUpdateCurrent"] = ("You are on ViceWave {0}.", "Tienes ViceWave {0}."),
            ["ToolUpdateUpToDate"] = ("Up to date (ViceWave {0}).", "Actualizado (ViceWave {0})."),
            ["ToolUpdateFound"] = ("ViceWave {0} is available to download.", "ViceWave {0} está disponible para descargar."),
            ["ToolUpdateFailed"] = ("Could not reach GitHub Releases.", "No se pudo conectar con GitHub Releases."),
            ["BtnCheckUpdates"] = ("Check now", "Buscar ahora"),
            ["MsgUpdateDownloading"] = ("Downloading ViceWave {0}...", "Descargando ViceWave {0}..."),
            ["MsgUpdateVerifying"] = ("Verifying SHA-256 checksum...", "Verificando suma SHA-256..."),
            ["MsgUpdateHashMismatch"] = ("Downloaded installer failed SHA-256 verification.", "El instalador descargado falló la verificación SHA-256."),
            ["MsgUpdateLaunching"] = ("Launching installer...", "Abriendo instalador..."),
            ["MsgUpdatedKero"] = ("Updated Kerosene edition in place.", "Edición Kerosene actualizada."),
            ["MsgUpdatedStand"] = ("Updated Standalone edition in place.", "Edición independiente actualizada."),

            ["GameVerified"] = ("Verified", "Verificada"),
            ["GameMissing"] = ("game_scarlett_master.exe not found", "No se encontró game_scarlett_master.exe"),
            ["DetectKero"] = ("Kerosene {0}", "Kerosene {0}"),
            ["DetectKeroOld"] = ("TOO OLD: ViceWave 2.0 needs Kerosene {0} or newer.", "DEMASIADO ANTIGUO: ViceWave 2.0 necesita Kerosene {0} o posterior."),
            ["BtnUpdateKerosene"] = ("Update Kerosene", "Actualizar Kerosene"),
            ["MsgKeroUpdating"] = ("Kerosene's own updater is open. Finish it, then come back here.", "Se abrió el actualizador de Kerosene. Termínalo y vuelve aquí."),
            ["MsgKeroUpdated"] = ("Kerosene is up to date.", "Kerosene está actualizado."),
            ["DetectDetected"] = ("detected", "detectado"),
            ["DetectStandaloneReady"] = ("ViceHook ready (no Kerosene required)", "ViceHook listo (sin Kerosene)"),
            ["DetectOldAdapters"] = ("{0} older radio file(s) will be backed up", "Se respaldarán {0} archivo(s) de radio anterior"),
            ["DetectNotFound"] = ("Folder not found", "Carpeta no encontrada"),
            ["DetectNotFoundDetail"] = ("Choose the runner folder or click Scan to search common game folders.", "Elige la carpeta del emulador o pulsa Buscar para escanear carpetas comunes."),
            ["DetectNeedsKero"] = ("{0} needs Kerosene", "{0} necesita Kerosene"),
            ["DetectNeedsKeroDetail"] = ("ViceHook.dll is installed, but Kerosene.asi is missing. Install Kerosene 0.14.5-alpha or switch to Standalone edition.", "ViceHook.dll está instalado, pero falta Kerosene.asi. Instala Kerosene 0.14.5-alpha o cambia a la edición independiente."),
            ["DetectNoKeroOrVh"] = ("Kerosene and ViceHook not found", "Faltan Kerosene y ViceHook"),
            ["DetectNoKeroOrVhDetail"] = ("Install the official Kerosene 0.14.5-alpha release into this build first.", "Instala primero la versión oficial Kerosene 0.14.5-alpha en este emulador."),
            ["DetectNoVh"] = ("ViceHook.dll not found", "No se encontró ViceHook.dll"),
            ["DetectNoVhDetail"] = ("Standalone edition needs ViceHook.dll (or VISE) in this build. You can install ViceHook via Kerosene or switch builds.", "La edición independiente requiere ViceHook.dll (o VISE). Puedes instalar ViceHook con Kerosene o elegir otro emulador."),

            ["ErrPickGame"] = ("Choose a valid game folder containing game_scarlett_master.exe.", "Elige una carpeta del juego válida con game_scarlett_master.exe."),
            ["ErrPickBuild"] = ("Choose a valid build folder or install Kerosene first.", "Elige una carpeta de emulador válida o instala Kerosene primero."),
            ["ErrNoRunnersFound"] = ("No builds found in common Games folders. Browse to your build folder.", "No se encontraron emuladores en carpetas comunes. Examina manualmente."),
            ["MsgFoundBuild"] = ("Found {0}.", "Encontrado: {0}."),
            ["MsgSelectedBuild"] = ("Selected {0}.", "Seleccionado: {0}."),
            ["MsgKeroInstalled"] = ("Kerosene {0} installed to {1}.", "Kerosene {0} instalado en {1}."),
            ["MsgInstalledKero"] = ("Installed Kerosene edition. Open Kerosene > Addons > ViceWave and switch on Enabled.", "Edición Kerosene instalada. Abre Kerosene > Addons > ViceWave y activa Enabled."),
            ["MsgInstalledStand"] = ("Installed Standalone edition (no Kerosene required). Tune to Vice Spotify in-game.", "Edición independiente instalada (sin Kerosene). Sintoniza Vice Spotify en el juego."),
            ["MsgBackedUp"] = (" Older radio add-ons were moved to _backup.", " Los mods anteriores se movieron a _backup."),

            ["HeadingStudio"] = ("STATION & SETTINGS", "ESTACIÓN Y AJUSTES"),
            ["LabelStationName"] = ("Station name", "Nombre de la estación"),
            ["BtnChoosePng"] = ("Choose image", "Elegir imagen"),
            ["BtnReset"] = ("Reset", "Restablecer"),
            ["BtnApply"] = ("Apply", "Aplicar"),
            ["HeadingStandaloneIni"] = ("Standalone settings (ViceWave.ini)", "Ajustes independientes (ViceWave.ini)"),
            ["SubStandaloneIni"] = ("Reloads automatically in-game within 2 seconds while running Standalone edition.", "Se recarga automáticamente en el juego en 2 segundos en la edición independiente."),
            ["SubKeroseneNote"] = ("Kerosene edition is active on this build (uses Kerosene's in-game menu instead of ViceWave.ini).", "La edición Kerosene está activa en este emulador (usa el menú de Kerosene en lugar de ViceWave.ini)."),
            ["LabelPlayerSource"] = ("Player source", "Fuente de música"),
            ["LabelShowCard"] = ("Show player card", "Tarjeta del reproductor"),
            ["LabelCardStyle"] = ("Card style", "Estilo de tarjeta"),
            ["LabelCrossfade"] = ("Local Files crossfade", "Crossfade de archivos locales"),

            ["Player0"] = ("Any Music (Spotify, browser, VLC...)", "Cualquier música (Spotify, navegador, VLC...)"),
            ["Player1"] = ("Spotify desktop", "Spotify escritorio"),
            ["Player2"] = ("Spotifast", "Spotifast"),
            ["Player3"] = ("Local Files", "Archivos locales"),
            ["Player4"] = ("TIDAL", "TIDAL"),

            ["Card0"] = ("Off", "Oculta"),
            ["Card1"] = ("When track changes (5 s)", "Al cambiar canción (5 s)"),
            ["Card2"] = ("Always (full card)", "Siempre (tarjeta completa)"),
            ["Card3"] = ("Always (pill after 2 s)", "Siempre (píldora a los 2 s)"),
            ["Style0"] = ("Classic", "Clásico"),
            ["Style1"] = ("Animated", "Animado"),
            ["Crossfade0"] = ("0 s (gapless)", "0 s (sin pausas)"),

            ["ChkGameMixer"] = ("Game Mixer", "Mezclador del juego (Game Mixer)"),
            ["ChkAutoRoute"] = ("Auto-route app audio", "Enrutar audio automáticamente"),
            ["ChkAccent"] = ("Album art accent", "Color dinámico de carátula"),
            ["ChkMood"] = ("Dynamic mood playlists", "Playlists dinámicas por ambiente"),
            ["ChkPauseExit"] = ("Pause on car exit", "Pausar al bajar del coche"),
            ["ChkLyrics"] = ("Synced lyrics", "Letras sincronizadas"),
            ["ChkOnlineLyrics"] = ("Find lyrics online (LRCLIB)", "Buscar letras en línea (LRCLIB)"),
            ["ChkSeekStrip"] = ("Radio wheel seek strip", "Barra de progreso en la rueda"),
            ["ChkStickShortcuts"] = ("Controller stick shortcuts", "Atajos de mando (stick derecho)"),
            ["ChkKeyboardShortcuts"] = ("Keyboard shortcuts", "Atajos de teclado"),
            ["BtnSaveSettings"] = ("Save settings", "Guardar ajustes"),
            ["MsgSelectBuildFirst"] = ("Select a build on the Home screen first.", "Selecciona un emulador en la pantalla principal primero."),
            ["MsgArtworkApplied"] = ("Station artwork updated for next launch.", "Arte de la estación actualizado para el próximo inicio."),
            ["MsgLogoReady"] = ("Ready to apply {0}.", "Listo para aplicar {0}."),
            ["MsgLogoDefault"] = ("Default Vice Spotify artwork selected. Click Apply to reset.", "Arte predeterminado seleccionado. Pulsa Aplicar para restablecer."),
            ["MsgSavedIni"] = ("Saved ViceWave.ini. Active Standalone sessions reload within 2 seconds.", "ViceWave.ini guardado. La edición independiente recarga en 2 segundos."),

            ["HeadingManage"] = ("MANAGE & TOOLS", "ADMINISTRAR Y HERRAMIENTAS"),
            ["ManageBuildNone"] = ("No build selected yet. Go back and pick a build.", "Ningún emulador seleccionado. Vuelve y elige uno."),
            ["ToolLogTitle"] = ("Diagnostic log", "Registro de diagnóstico"),
            ["ToolLogDesc"] = ("Saves ViceHook.log, vise.log, and build status to your Desktop.", "Guarda ViceHook.log, vise.log y estado del emulador en el Escritorio."),
            ["BtnExportLog"] = ("Export log", "Exportar registro"),
            ["ToolIconTitle"] = ("Restore stock radio icon", "Restaurar icono original"),
            ["ToolIconDesc"] = ("Patches the original WKTT icon back into ttdb_ui.ttpf.", "Restaura solo el icono original de WKTT en ttdb_ui.ttpf."),
            ["BtnRestoreIcon"] = ("Restore icon", "Restaurar icono"),
            ["ToolDepsTitle"] = ("YouTube import tools", "Herramientas de importación de YouTube"),
            ["ToolDepsInstalled"] = ("yt-dlp and FFmpeg are installed.", "yt-dlp y FFmpeg están instalados."),
            ["ToolDepsMissing"] = ("Missing: {0}. Optional, only needed for YouTube imports.", "Faltan: {0}. Opcionales, solo para descargas de YouTube."),
            ["BtnInstalled"] = ("Installed", "Instalado"),
            ["BtnInstallWinget"] = ("Install via WinGet", "Instalar con WinGet"),
            ["MsgLogSaved"] = ("Saved {0}", "Guardado en {0}"),
            ["MsgIconRestored"] = ("Restored original WKTT icon.", "Icono original de WKTT restaurado."),
            ["MsgNoIconBackup"] = ("No icon backup found in the game folder.", "No se encontró respaldo del icono en la carpeta del juego."),
            ["MsgUninstallConfirm"] = ("Remove ViceWave from {0} ({1}) and restore the stock radio icon?", "¿Eliminar ViceWave de {0} ({1}) y restaurar el icono original?"),
            ["MsgUninstallTitle"] = ("Uninstall ViceWave", "Desinstalar ViceWave"),
            ["MsgRemovedIcon"] = ("ViceWave removed and original WKTT icon restored.", "ViceWave eliminado e icono original restaurado."),
            ["MsgRemoved"] = ("ViceWave removed from build.", "ViceWave eliminado del emulador."),
            ["MsgWingetRunning"] = ("Installing missing tools via WinGet...", "Instalando herramientas con WinGet..."),
            ["MsgWingetDone"] = ("WinGet finished. Restart your runner if PATH updated.", "WinGet terminó. Reinicia el emulador si se actualizó el PATH."),
            ["MsgWingetFailed"] = ("WinGet did not complete cleanly. Check if WinGet is available.", "WinGet no pudo completar la instalación."),
            ["MsgCloseGame"] = ("Close the game first ({0} is running).", "Cierra el juego primero ({0} está en ejecución)."),
            ["FileFilterImages"] = ("Images (*.png;*.jpg;*.jpeg;*.bc1)|*.png;*.jpg;*.jpeg;*.bc1", "Imágenes (*.png;*.jpg;*.jpeg;*.bc1)|*.png;*.jpg;*.jpeg;*.bc1")
        };

        public static string T(string key)
        {
            if (Map.TryGetValue(key, out var pair))
                return IsSpanish ? pair.Es : pair.En;
            return key;
        }

        public static string F(string key, params object[] args) =>
            string.Format(CultureInfo.InvariantCulture, T(key), args);
    }
}
