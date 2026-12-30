import fs from 'node:fs';
import crypto from 'node:crypto';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { printBanner, terminal } from './installer-banner.mjs';
import { placeIcons, restoreRadioIcon, loadCustomIcon } from './installer-radio-icon.mjs';
import { spawn } from 'node:child_process';
import * as extras from './installer-extras.mjs';
import { isSuspectEngine, isViseFolder, loaderIssue, validPe64, viceHookFor, viseBridgeWarning, viseIssue } from './runner-layout.mjs';
export { isViseFolder } from './runner-layout.mjs';
import { ensureLoader, importTools, installTools, installViceHook, missingTools, needed, newerDownloader, toolSpace, newest, olderThan, startedAs, viceHookDetails } from './official.mjs';

const addon = 'SpotifyRadio.asi';
export const files = { kerosene: addon, standalone: 'ViceWaveStandalone.asi', vise: 'ViceWaveVISE.asi' };
const competitors = ['SpotifyRadioAmbient.asi', 'SpotifyRadioVise.asi', 'zSpotifyRadioTrial.dll', 'SpotifyRadioTrial.dll'];
// Helpers an older Spotify Radio / ViceWave install keeps next to its adapter. Moved only with an adapter.
const companions = ['SpotifyRadioMetadata.exe', 'SpotifySpatialAudio.exe', 'SpotifyRadio.ini'];
const local = fileURLToPath(new URL('.', import.meta.url));
const pathsFile = path.join(local, 'vicewave-paths.json');

// The folders from the last successful setup, so the uninstaller and log maker can offer them.
export function loadPaths(file = pathsFile) {
    try {
        const saved = JSON.parse(fs.readFileSync(file, 'utf8'));
        return { game: String(saved.game || ''), build: String(saved.build || '') };
    } catch { return { game: '', build: '' }; }
}

export function savePaths(game, build, file = pathsFile) {
    try { fs.writeFileSync(file, JSON.stringify({ game, build }, null, 2)); } catch {}
}

// Asks for the game and build folders (Enter keeps the saved ones), finds the mods folder.
export async function chooseFolders(ui, answer, saved = loadPaths(), edition = 'any') {
    const ask = async (label, fallback) => {
        const value = (await answer(fallback ? label + ' [Enter: ' + fallback + ']' : label)).replace(/^"([^"]+)"$/, '$1');
        return value || fallback;
    };
    const game = await ask('Game folder', saved.game);
    const suspect = process.env.LOCALAPPDATA && path.join(process.env.LOCALAPPDATA, 'Suspect');
    const fallback = saved.build || (suspect && fs.existsSync(suspect) ? suspect : '');
    const build = await ask('Build folder (Suspect, VODKA, Vodka Continued, LARP, SHADDER, Kelvaroq, etc.)', fallback);
    return resolveFolders(ui, answer, game, build, edition);
}

async function resolveFolders(ui, answer, game, build, edition) {
    let found;
    try { found = discover(game, build, edition === 'kerosene', edition); }
    catch (error) { error.inputs = { game, build }; throw error; }
    let mods = found.mods[0];
    if (found.mods.length > 1) {
        ui.section('Choose the mods folder');
        found.mods.forEach((dir, index) => ui.row('[' + (index + 1) + ']', detectBuildName(dir) + '  ' + dir));
        mods = found.mods[Number(await answer('Mods folder number, or Enter to cancel')) - 1];
        if (!mods) return null;
    }
    return { game: found.game, mods, gameInput: game, buildInput: build };
}

function checkedDir(input) {
    const dir = path.resolve(input);
    if (!fs.statSync(dir).isDirectory() || path.relative(dir, fs.realpathSync(dir)) !== '')
        throw new Error('Choose a regular folder without a junction.');
    return dir;
}

function checkBinary(file, dll) {
    if (!validPe64(file, dll))
        throw new Error('Expected a Windows x64 ' + (dll ? 'plugin' : 'game executable') + ': ' + file);
}

const gameExe = 'game_scarlett_master.exe';

function folderOf(input, acceptFile) {
    if (!input) throw new Error('Paste a folder path.');
    const absolute = path.resolve(input);
    if (!fs.existsSync(absolute)) throw new Error('Path does not exist: ' + absolute);
    if (fs.statSync(absolute).isDirectory()) return checkedDir(absolute);
    if (acceptFile(path.basename(absolute).toLowerCase())) return checkedDir(path.dirname(absolute));
    throw new Error('Choose a supported folder or executable: ' + absolute);
}

function findGame(input) {
    const root = folderOf(input, name => name === gameExe);
    const candidates = [root, path.join(root, 'bin')];
    const game = candidates.find(folder => fs.existsSync(path.join(folder, gameExe)));
    if (!game) throw new Error('Could not find ' + gameExe + ' in ' + root);
    checkBinary(path.join(checkedDir(game), gameExe), false);
    return game;
}

function checkMods(mods, needsKerosene = true) {
    const issue = path.basename(mods).toLowerCase() === 'plugins' ? viseIssue(mods) : !viceHookFor(mods)
        ? 'ViceWave needs ViceHook.dll, so install or repair ViceHook in the selected folder.' : null;
    if (issue) throw new Error(issue);
    if (needsKerosene) checkBinary(path.join(mods, 'Kerosene.asi'), true);
}

function checkInstall(mods, name) {
    const needsKerosene = name === files.kerosene;
    checkMods(mods, needsKerosene);
    const plan = extras.keroseneTarget(mods);
    const loader = extras.loaderFolder(plan, true);
    const issue = (loader && loaderIssue(loader)) || (needsKerosene && extras.keroseneIssue(mods));
    if (issue) throw new Error(issue);
}

// Older station adapters (and their helpers) in mods\ and/or plugins\ beside the runner.
export function findOldAddons(mods) {
    const found = [];
    const seen = new Set();
    const folders = [mods, path.resolve(mods, '..', 'mods'), path.resolve(mods, '..', 'plugins')];
    for (const raw of folders) {
        const folder = path.resolve(raw);
        const key = folder.toLowerCase();
        if (seen.has(key) || !fs.existsSync(folder)) continue;
        seen.add(key);
        const adapters = competitors.filter(name => fs.existsSync(path.join(folder, name)));
        if (!adapters.length) continue;
        for (const name of [...adapters, ...companions])
            if (fs.existsSync(path.join(folder, name))) found.push(path.join(folder, name));
    }
    return found;
}

// Moves them into <build>\_backup\spotify-radio-old-<time>, keeping mods\ and plugins\ apart.
// Puts everything back if one of them can't be moved (still open, say).
export function backupOldAddons(mods, files) {
    if (!files.length) return null;
    const stamp = new Date().toISOString().replace(/[-:]/g, '').replace('T', '-').slice(0, 15);
    const root = path.resolve(mods, '..', '_backup', 'spotify-radio-old-' + stamp);
    const moved = [];
    try {
        for (const file of files) {
            const dest = path.join(root, path.basename(path.dirname(file)), path.basename(file));
            fs.mkdirSync(path.dirname(dest), { recursive: true });
            if (fs.existsSync(dest)) throw new Error('Backup already has ' + dest);
            fs.renameSync(file, dest);
            moved.push([file, dest]);
        }
    } catch (error) {
        for (const [file, dest] of moved.reverse()) fs.renameSync(dest, file);
        throw new Error('Could not move ' + (error.path || '') + '. Close the game and any ViceWave helper, then run setup again.');
    }
    return root;
}

export function restoreOldAddons(root, mods) {
    if (!root) return;
    for (const sub of fs.readdirSync(root)) {
        const folder = path.resolve(mods, '..', sub);
        for (const name of fs.readdirSync(path.join(root, sub)))
            if (!fs.existsSync(path.join(folder, name))) fs.renameSync(path.join(root, sub, name), path.join(folder, name));
    }
}

export function inspect(gameFolder, viceHook) {
    const game = findGame(gameFolder);
    const dir = folderOf(viceHook, name => name === 'vicehook.dll');
    let mods = dir;
    if (path.basename(dir).toLowerCase() !== 'mods') {
        const visePlugins = path.join(dir, 'plugins');
        if (fs.existsSync(path.join(visePlugins, 'Kerosene.asi'))) mods = checkedDir(visePlugins);
        else throw new Error('Select ViceHook.dll inside the runner\'s mods folder.');
    }
    checkMods(mods);
    const old = findOldAddons(mods);
    if (old.length) throw new Error('Disable the existing station adapter before continuing: ' + old[0]);
    return { game, mods };
}

function normalizeBuildRoot(build) {
    let dir = path.resolve(build);
    const leaf = path.basename(dir).toLowerCase();
    // If the user dragged bin\native\kelvaroq-engine.exe or bin\Kelvaroq.exe, step up to the build root.
    if (leaf === 'native' && path.basename(path.dirname(dir)).toLowerCase() === 'bin') {
        dir = path.resolve(dir, '..', '..');
    } else if (leaf === 'bin' && fs.existsSync(path.join(path.dirname(dir), 'vise-kelvaroq'))) {
        dir = path.dirname(dir);
    }
    return dir;
}

export function detectBuildName(mods) {
    const target = path.resolve(mods);
    const suspect = extras.suspectRoot(target);
    if (suspect && path.basename(target).toLowerCase() === 'mods') return 'Suspect (both engines)';
    if (extras.isSuspectPlugin(target)) return fs.existsSync(path.resolve(target, '..', 'suspect-classic.exe'))
        ? 'Suspect Classic with VISE' : 'Suspect Native with VISE';
    const isVise = isViseFolder(target);
    const roots = [target, path.dirname(target), path.resolve(target, '..', '..')];
    const hasExe = (dir, re) => {
        try { return fs.readdirSync(dir).some(name => re.test(name.toLowerCase())); } catch { return false; }
    };
    const hasPath = (...parts) => fs.existsSync(path.join(...parts));
    let label = 'Runner';
    for (const root of roots) {
        if (hasPath(root, 'vise-kelvaroq') || hasPath(root, 'bin', 'native', 'kelvaroq-engine.exe') ||
            path.basename(root).toLowerCase() === 'vise-kelvaroq') { label = 'Kelvaroq'; break; }
        if (hasExe(root, /^shadder.*\.exe$/) || hasExe(path.join(root, 'engine'), /^shadder.*\.exe$/)) {
            label = 'SHADDER'; break;
        }
        if (hasPath(root, 'vodka-continued.exe')) { label = 'Vodka Continued'; break; }
        if (hasExe(root, /^vodka.*\.exe$/)) { label = 'VODKA'; break; }
        if (hasExe(root, /^larp.*\.exe$/) || hasExe(path.join(root, 'bin'), /^larp.*\.exe$/)) {
            const moreBetter = roots.some(r =>
                hasPath(r, 'larp-launcher.exe') || hasPath(r, 'bin', 'larp-znver5.exe') || hasPath(r, 'larp-znver5.exe'));
            label = moreBetter ? 'LARP More Better' : 'LARP';
            break;
        }
        if (hasExe(root, /^foxhound.*\.exe$/)) { label = 'Foxhound'; break; }
        if (hasExe(root, /^ocean[ _-]?drive.*\.exe$/)) { label = 'Ocean Drive'; break; }
        if (hasExe(root, /^darner.*\.exe$/) || path.basename(root).toLowerCase() === 'darner') { label = 'Darner'; break; }
        if (hasExe(root, /^victory.*\.exe$/) || path.basename(root).toLowerCase() === 'victory') { label = 'VIctory'; break; }
    }
    return isVise ? label + ' (VISE)' : label;
}

export function discover(gameInput, buildInput, needsKerosene = true, edition = 'any') {
    const game = findGame(gameInput);
    const picked = folderOf(buildInput, name => name.endsWith('.exe'));
    const direct = ['mods', 'plugins'].includes(path.basename(picked).toLowerCase());
    const suspect = direct ? null : extras.selectedSuspectRoot(path.resolve(buildInput), picked);
    const build = normalizeBuildRoot(picked);
    const engine = isSuspectEngine(picked);
    const rawLocations = direct ? [picked] : suspect && !engine ? [path.join(suspect, 'mods'), ...extras.suspectPlugins(suspect)] : [
        path.join(picked, 'mods'),
        path.join(picked, 'plugins'),
        path.join(build, 'mods'),
        path.join(build, 'plugins'),
        path.join(build, 'bin', 'mods'),
        path.join(build, 'bin', 'plugins'),
        path.join(build, 'engine', 'mods'),
        path.join(build, 'engine', 'plugins'),
        path.join(build, 'vise-kelvaroq', 'plugins'),
        path.join(build, 'vise-kelvaroq', 'mods'),
    ];
    if (!direct && engine && suspect) rawLocations.push(path.join(suspect, 'mods'));
    // Darner and VIctory often live inside the game folder while loading mods from %LOCALAPPDATA%\darner\mods or victory\mods.
    if (!direct && !suspect && process.env.LOCALAPPDATA) {
        const hasExe = re => { try { return fs.readdirSync(build).some(n => re.test(n.toLowerCase())); } catch { return false; } };
        if (hasExe(/^darner.*\.exe$/)) rawLocations.push(path.join(process.env.LOCALAPPDATA, 'darner', 'mods'));
        if (hasExe(/^(victory|foxhound|ocean[ _-]?drive).*\.exe$/)) rawLocations.push(path.join(process.env.LOCALAPPDATA, 'victory', 'mods'));
    }
    const seen = new Set();
    const locations = rawLocations.filter(dir => {
        const key = path.resolve(dir).toLowerCase();
        if (seen.has(key)) return false;
        seen.add(key);
        return true;
    });
    let problem;
    const mods = locations.filter(dir => {
        if (!fs.statSync(dir, { throwIfNoEntry: false })?.isDirectory()) return false;
        const vise = path.basename(dir).toLowerCase() === 'plugins';
        if (edition === 'vise' && !vise || edition === 'standalone' && vise) return false;
        if (vise) {
            if (edition === 'any' && !isViseFolder(dir) && !Object.values(files).some(asi => fs.existsSync(path.join(dir, asi)))) return false;
            const issue = viseIssue(dir);
            if (issue && edition !== 'any') { problem ??= issue; return false; }
        } else if (!viceHookFor(dir)) return false;
        return !needsKerosene || validPe64(path.join(dir, 'Kerosene.asi'));
    }).map(checkedDir);
    if (!mods.length) {
        if (problem) throw new Error(problem);
        if (edition === 'vise') throw new Error('Could not find VISE there, so install VISE in the selected runner.');
        if (edition === 'standalone' && locations.some(isViseFolder) && !engine && !suspect)
            throw new Error('This runner loads plugins through VISE, so pick the VISE edition.');
        const error = new Error(needsKerosene
            ? 'ViceWave needs ViceHook.dll and Kerosene.asi, so install or repair Kerosene in the selected runner.'
            : 'ViceWave needs ViceHook.dll, so install or repair ViceHook in the selected runner.');
        error.canInstallDependencies = true;
        throw error;
    }
    return { game, mods };
}

export function installAddon(mods, source, name = addon) {
    checkBinary(source, true);
    const target = path.join(mods, name);
    const staged = path.join(mods, name + '.installing');
    const previous = path.join(mods, name + '.previous');
    const old = fs.existsSync(previous) ? previous + '.' + crypto.randomUUID() : previous;
    if (fs.existsSync(staged)) fs.unlinkSync(staged);   // from a setup that was closed half-way
    if (fs.existsSync(target) && (!fs.lstatSync(target).isFile() || fs.lstatSync(target).isSymbolicLink()))
        throw new Error('The existing add-on path is linked.');
    if (fs.existsSync(target) && fs.readFileSync(target).equals(fs.readFileSync(source))) return;

    fs.copyFileSync(source, staged, fs.constants.COPYFILE_EXCL);
    let moved = false;
    try {
        if (fs.existsSync(target)) {
            fs.renameSync(target, old);
            moved = true;
        }
        fs.renameSync(staged, target);
    } catch (error) {
        if (moved && !fs.existsSync(target)) fs.renameSync(old, target);
        throw error;
    } finally {
        if (fs.existsSync(staged)) fs.unlinkSync(staged);
    }
}

const stationTemplate = path.join(local, 'ViceWaveStation');
const defaultImage = new URL('./assets/SpotifyRadioLogo.png', import.meta.url);

export function stationAppearance(mods) {
    const folder = path.join(mods, 'ViceWaveStation');
    if (fs.existsSync(folder)) checkedDir(folder);
    const files = ['station.ini', 'logo.png'].map(name => {
        const target = path.join(folder, name);
        const workshop = path.join(mods, 'Kerosene', 'addons', 'local.pranav.spotify-radio', 'ViceWaveStation', name);
        const source = fs.existsSync(target) ? target : fs.existsSync(workshop) ? workshop : path.join(stationTemplate, name);
        if (!fs.lstatSync(source).isFile() || path.relative(source, fs.realpathSync(source)) !== '')
            throw new Error('Choose a regular station file: ' + source);
        return { source, target };
    });
    const [config, artwork] = files;
    const ini = new TextDecoder('utf-8', { fatal: true }).decode(fs.readFileSync(config.source));
    const name = ini.match(/^[ \t]*Name=[ \t]*([^\r\n]*?)[ \t]*$/im)?.[1];
    if (!name || Buffer.byteLength(name, 'utf8') > 95 || /[\x00-\x1f\x7f~]/.test(name))
        throw new Error('Set Name= to a station name of up to 95 UTF-8 bytes without control characters or tildes in ' + config.source);
    let texture, problem = '';
    if (!fs.readFileSync(artwork.source).equals(fs.readFileSync(defaultImage))) {
        try { texture = loadCustomIcon(artwork.source); }
        catch (error) { problem = error.message; }   // ViceWave doesn't use it either and shows its own logo
    }
    return { folder, files, name, texture, problem };
}

export function saveStationAppearance(appearance) {
    fs.mkdirSync(appearance.folder, { recursive: true });
    checkedDir(appearance.folder);
    for (const { source, target } of appearance.files) {
        if (source !== target && !fs.existsSync(target))
            fs.copyFileSync(source, target, fs.constants.COPYFILE_EXCL);
    }
    for (const name of ['Change name and logo.bat', 'README.txt', 'files'])   // the window that changes them
        fs.cpSync(path.join(stationTemplate, name), path.join(appearance.folder, name), { recursive: true });
}

// WKTT gets its own logo back, and the station's picture goes where the game shows it for ViceWave's own station: swapping it in
// memory doesn't work on every PC. What was there is kept in small files beside the game's.
export function placeIcon(game, mods, texture, onProgress = () => {}) {
    if (placeIcons(game, texture) === 'missing')
        onProgress('WKTT still shows a ViceWave logo: no copy of its own is left. Get the original data\\ttdb\\ui\\ttdb_ui.ttpf again, then run setup.');
    return null;
}

export function install(game, mods, source, onProgress = () => {}, icon = { mode: 'vicewave' }, name = addon) {
    checkInstall(mods, name);
    onProgress("Checking the station's radio-wheel icon…");
    let changed = null;
    try {
        if (icon.mode === 'vicewave' || icon.mode === 'custom') changed = placeIcon(game, mods, icon.texture, onProgress);
        else if (icon.mode === 'restore') changed = restoreRadioIcon(game);
    } catch (error) { onProgress('Station artwork was not verified. If you see color bars, close the game and run Update Station Artwork.bat for this game folder. ' + error.message); }   // the music doesn't need it
    try {
        onProgress("Installing " + name + "…");
        installAddon(mods, source, name);
        const helper = path.join(mods, 'server-library.mjs');
        const supplied = path.join(local, 'server-library.mjs');
        if (fs.existsSync(supplied)) {
            if (fs.existsSync(helper) && (!fs.lstatSync(helper).isFile() || fs.lstatSync(helper).isSymbolicLink()))
                throw new Error('The server helper path is linked.');
            const stage = helper + '.installing';
            fs.copyFileSync(supplied, stage);
            try { fs.renameSync(stage, helper); }
            finally { if (fs.existsSync(stage)) fs.unlinkSync(stage); }
        }
    } catch (error) {
        if (changed) {
            fs.unlinkSync(changed.archive);
            fs.renameSync(changed.backup, changed.archive);
        }
        throw error;
    }
    return changed;
}

// yt-dlp, FFmpeg and QuickJS into ViceWave's own folder, after saying how much space they take.
async function askTools(ui, answer, prompts, mods) {
    const folder = extras.toolsFolder(mods);
    ui.section('YouTube tools (optional)');
    let tools = missingTools(folder), question = '';
    if (tools.length) {
        const space = toolSpace(tools);
        ui.row('Missing', tools.map(tool => tool.name).join(', '));
        ui.row('Download', space.download + ' MB');
        ui.row('Space it takes', space.disk + ' MB (' + space.free + ' MB free while it installs)');
        ui.row('Goes in', folder);
        ui.note('Only for downloading songs from YouTube. They come from their official releases and are checked. Nothing else on your PC changes.');
        question = 'Download them now? [y/N]';
    } else {
        const latest = await newerDownloader(folder);
        if (!latest) { ui.row('YouTube tools', 'ready in ' + folder); return; }
        tools = importTools.filter(tool => tool.part === 'yt-dlp');
        ui.row('Newer yt-dlp', latest + ' (' + tools[0].download + ' MB). An old one stops working with YouTube.');
        question = 'Update it now? [y/N]';
    }
    if (!/^y(?:es)?$/i.test(await answer(question))) { ui.note('Skipped. Run setup again when you want them.'); return; }
    prompts.pause();
    try {
        await installTools(folder, tools, (tool, version) => ui.progress('Downloading ' + tool.name + ' ' + version + ' (' + tool.download + ' MB)...'));
        ui.row('YouTube tools', 'ready');
    } catch (error) { ui.note('The YouTube tools weren\'t installed: ' + (error?.message || String(error))); }
    finally { prompts.resume(); }
}

// The YouTube sign-in step: in setup, and alone through "YouTube Sign-in.bat".
async function askSignIn(ui, answer, mods) {
    ui.section('YouTube sign-in for imports (optional)');
    const names = { off: 'Off', firefox: 'Firefox', file: 'Cookies file', custom: 'Your own yt-dlp.conf' };
    ui.row('Now', names[extras.signInState(mods)]);
    ui.note('Only needed when an import says YouTube wants a sign-in (a bot check or an age-restricted video).');
    ui.note('yt-dlp signs in with a browser\'s YouTube cookies. Chrome and Edge lock theirs, so use Firefox or a cookies file.');
    ui.note('A spare Google account is safer: the cookies give full access to the account they come from.');
    ui.row('[1]', 'Leave it as it is');
    ui.row('[2]', 'Off');
    ui.row('[3]', 'Firefox (sign in to YouTube in Firefox first)');
    ui.row('[4]', 'Cookies file (youtube.com cookies exported from your browser)');
    const mode = { 2: 'off', 3: 'firefox', 4: 'file' }[(await answer('Choice [Enter: 1]')) || '1'];
    if (!mode) return;
    const result = extras.setSignIn(mods, mode);
    if (mode === 'off') { ui.note('Sign-in is off.'); return; }
    if (mode === 'firefox' && !extras.firefoxProfiles())
        ui.note('Firefox is not installed or has no profile yet. Install it, sign in to YouTube there, then run "YouTube Sign-in.bat" to test.');
    if (mode === 'file') {
        if (!fs.existsSync(result.cookies)) {
            ui.row('Save it as', result.cookies);
            ui.note('Export the youtube.com cookies in Netscape format (a "cookies.txt" browser extension does this) and save them with that name.');
            try { spawn('explorer.exe', [extras.toolsFolder(mods)], { detached: true, stdio: 'ignore' }).unref(); } catch {}
            await answer('Press Enter once the file is there');
            result.cookies = extras.setSignIn(mods, 'file').cookies;      // it may be there under a name of its own
        }
        if (fs.existsSync(result.cookies)) ui.row('Cookies file', result.cookies);
        else {
            extras.setSignIn(mods, 'off');
            ui.note('No cookies file yet, so sign-in stays off. Save the file, then run "YouTube Sign-in.bat".');
            return;
        }
    }
    if (/^y(?:es)?$/i.test(await answer('Test the sign-in now? Needs internet. [y/N]'))) {
        ui.progress('Asking YouTube...');
        const test = extras.testSignIn(mods);
        ui.row('Test', test.ok ? 'worked (' + test.title + ')' : 'failed: ' + (test.error || 'no answer from yt-dlp'));
    }
}

async function main() {
    const ui = terminal();
    const prompts = readline.createInterface({ input: process.stdin, output: process.stdout });
    const answer = text => new Promise(resolve => prompts.question(ui.prompt(text), value => resolve(value.trim())));
    const stationOnly = process.argv.includes('--station-only');
    const signInOnly = process.argv.includes('--sign-in');
    try {
        printBanner();
        ui.section('Choose folders');
        ui.note('Close the game first.');
        ui.write('');
        let edition = 'any';
        if (!stationOnly && !signInOnly) {
            ui.row('[1]', 'Kerosene edition: its menu is a page inside Kerosene');
            ui.row('[2]', 'Standalone: no Kerosene needed, its menu opens with Ctrl+F7');
            ui.row('[3]', 'VISE: for VISE without Kerosene, its menu opens with Ctrl+F7');
            edition = { 2: 'standalone', 3: 'vise' }[await answer('Which ViceWave? [Enter: 1]')] ?? 'kerosene';
            ui.write('');
            ui.section('VICEHOOK IS IMPORTANT');
            ui.note(edition === 'vise' ? 'The VISE edition needs a compatible ViceHook.dll.'
                : 'The phone app and the station don\'t work without ViceHook ' + needed.vicehook + ' or newer.');
            if (edition !== 'vise') ui.note('Setup gets ViceHook' + (edition === 'kerosene' ? ' and Kerosene' : '') + ' for you if you don\'t have ' + (edition === 'kerosene' ? 'them' : 'it') + ' yet.');
            ui.write('');
        }
        let chosen;
        try { chosen = await chooseFolders(ui, answer, loadPaths(), edition); }
        catch (error) {
            if (!error.inputs || !error.canInstallDependencies) throw error;
            if (stationOnly || signInOnly) throw error;
            const target = extras.keroseneTarget(error.inputs.build);
            if (extras.runningFrom(target.build).length) throw new Error('Close the selected game build first.');
            if (edition === 'standalone') {
                if (target.mode === 'vise-plugins' || detectBuildName(target.modsDir).startsWith('Kelvaroq'))
                    throw new Error('This build loads mods through VISE or a launcher of its own. Set ViceHook up there first, then run setup again.');
                const release = await newest('vicehook');
                ui.section('ViceHook');
                ui.row('Install into', target.modsDir);
                ui.row('Official release', (release?.version ?? needed.vicehook) + ', github.com/0x000NULL/vicehook');
                if (!/^y(?:es)?$/i.test(await answer('Download and install ViceHook? [y/N]'))) { ui.note('ViceWave needs ViceHook, so it wasn\'t installed.'); return; }
                const done = await installViceHook(target.modsDir, extras.loaderFolder(target, true));
                ui.row('ViceHook', done.version + ', installed');
            } else {
                const release = await newest('kerosene');
                ui.section('Kerosene and ViceHook');
                ui.row('Install into', target.modsDir || target.build);
                ui.row('Official release', (release?.version ?? extras.recommendedKerosene) + ' (' + target.variant + '), github.com/ACDevkit/Kerosene');
                if (!/^y(?:es)?$/i.test(await answer('Download and install Kerosene and ViceHook? [y/N]'))) { ui.note('The Kerosene edition needs both, so ViceWave wasn\'t installed.'); return; }
                prompts.pause();
                try { await extras.installKerosene(target); }
                finally { prompts.resume(); }
            }
            chosen = await resolveFolders(ui, answer, error.inputs.game, target.modsDir, edition);
        }
        if (!chosen) { ui.note('Cancelled. ViceWave wasn\'t installed.'); return; }
        const found = { game: chosen.game };
        const mods = chosen.mods;
        if (!signInOnly && !stationOnly) checkMods(mods, edition === 'kerosene');
        const running = [...new Set([...extras.runningFrom(path.resolve(mods, '..')), ...extras.runningFrom(path.resolve(mods, '..', '..'))])];
        if (running.length) throw new Error('Close the game first (' + running.join(', ') + ' is running), then run setup again.');
        if (signInOnly) {
            await askTools(ui, answer, prompts, mods);
            if (!extras.findImportTool(mods, 'yt-dlp.exe')) throw new Error('The sign-in is for the YouTube tools, so download those first.');
            extras.prepareImportFolder(mods);
            await askSignIn(ui, answer, mods);
            return;
        }
        const installPlan = extras.keroseneTarget(mods);
        if (edition === 'kerosene') {
            const has = extras.keroseneVersion(mods), latest = (await newest('kerosene'))?.version ?? extras.recommendedKerosene;
            const tooOld = has && olderThan(has, extras.recommendedKerosene);
            if (has && olderThan(has, latest)) {
                ui.section(tooOld ? 'KEROSENE IS TOO OLD' : 'A newer Kerosene is out');
                ui.row('Installed', has);
                ui.row('Newest', latest);
                if (tooOld) ui.note('ViceWave will not start on an older one than ' + extras.recommendedKerosene + '.');
                if (/^y(?:es)?$/i.test(await answer('Update Kerosene from its official release now? [y/N]'))) {
                    prompts.pause();
                    try { await extras.updateKerosene(installPlan); }
                    finally { prompts.resume(); }
                }
                const issue = extras.keroseneIssue(mods);
                if (issue) throw new Error(issue);
                ui.row('Kerosene', (extras.keroseneVersion(mods) || latest) + ', ready');
            }
        }
        if (edition !== 'any') {
            const dll = viceHookFor(mods), has = viceHookDetails(dll);
            // Kerosene brings the ViceHook it was made with, so there only one that is too old is replaced.
            const latest = edition === 'standalone' ? (await newest('vicehook'))?.version ?? needed.vicehook : needed.vicehook;
            if (!isViseFolder(mods) && has?.official && path.dirname(dll) === path.resolve(mods) && olderThan(has.version, latest)) {
                ui.section(olderThan(has.version, needed.vicehook) ? 'VICEHOOK IS TOO OLD' : 'A newer ViceHook is out');
                ui.row('Installed', has.version);
                ui.row('Newest', latest);
                if (/^y(?:es)?$/i.test(await answer('Update ViceHook from its official release now? [y/N]'))) {
                    const done = await installViceHook(mods, extras.loaderFolder(installPlan, true));
                    ui.row('ViceHook', done.version + ', ready');
                    if (done.backup) ui.row('The old one', done.backup);
                }
            }
        }
        const appearance = stationAppearance(mods);
        if (appearance.problem) ui.note("Your logo.png isn't used: " + appearance.problem);
        if (stationOnly) {
            if (!Object.values(files).some(name => fs.existsSync(path.join(mods, name)))) throw new Error('ViceWave is not installed in ' + mods);
            ui.section('Update station artwork');
            ui.row('Station name', appearance.name);
            ui.row('Artwork', appearance.files[1].source);
            ui.note('This icon is shared by builds using the same game folder.');
            if (!/^y(?:es)?$/i.test(await answer('Apply station appearance? [y/N]'))) return;
            saveStationAppearance(appearance);
            placeIcon(found.game, mods, appearance.texture, ui.progress);
            savePaths(chosen.gameInput, chosen.buildInput);
            ui.note('Station appearance is ready for the next launch.');
            return;
        }
        await askTools(ui, answer, prompts, mods);
        const old = findOldAddons(mods);
        if (old.length) {
            ui.section('Old Spotify Radio add-on found');
            old.forEach(file => ui.row('Found', file));
            ui.note('It takes over WKTT too, so both can\'t run together.');
            ui.note('Setup can move it to a backup folder in the build. Nothing is deleted.');
            ui.write('');
            if (!/^y(?:es)?$/i.test(await answer('Move it to a backup folder? [y/N]'))) {
                ui.note('Cancelled. ViceWave wasn\'t installed. Remove it yourself, then run setup again.');
                return;
            }
        }
        const target = { game: found.game, mods };
        const file = files[edition];
        for (const dir of new Set([mods, path.resolve(mods, '..', 'mods'), path.resolve(mods, '..', 'plugins')].map(dir => path.resolve(dir))))
            for (const other of Object.values(files))
                if (other !== file && fs.existsSync(path.join(dir, other))) old.push(path.join(dir, other));   // only one can run
        ui.section('Review installation');
        ui.row('Build', detectBuildName(mods));
        ui.row('Game', target.game);
        ui.row('Target', mods);
        const vise = isViseFolder(mods);
        const bridgeWarning = vise ? viseBridgeWarning(mods) : null;
        ui.row('Found', (vise ? (bridgeWarning ? 'VISE' : 'VISE with ViceHook.dll') : 'ViceHook ' + (viceHookDetails(viceHookFor(mods))?.version || '')) + (edition === 'kerosene' ? ' and Kerosene ' + (extras.keroseneVersion(mods) || '') : ''));
        if (bridgeWarning) ui.note(bridgeWarning);
        else if (vise) ui.note('Use VISE setup to update its ViceHook.dll bridge.');
        ui.row('Installs', file);
        ui.row('Station name', appearance.name);
        ui.row('Station folder', appearance.folder);
        if (old.length) ui.row('Backs up', old.length + ' old add-on file' + (old.length > 1 ? 's' : ''));
        ui.note('The icon is shared by builds using this game folder.');
        ui.write('');
        if (!/^y(?:es)?$/i.test(await answer('Install ViceWave? [y/N]'))) {
            ui.note('Cancelled. ViceWave wasn\'t installed.');
            return;
        }

        ui.section('Installing');
        await ensureLoader(extras.loaderFolder(installPlan, true));
        checkInstall(mods, file);
        let backup = null;
        if (old.length) {
            ui.progress('Moving the old add-on to a backup folder…');
            backup = backupOldAddons(mods, old);
        }
        let icon;
        try {
            saveStationAppearance(appearance);
            icon = install(target.game, target.mods, path.join(local, file), ui.progress, { mode: 'vicewave', texture: appearance.texture }, file);
        } catch (error) {
            restoreOldAddons(backup, mods);
            throw error;
        }
        if (backup) ui.row('Old add-on', backup);
        if (icon) ui.row('Icon backup', icon.backup);
        savePaths(chosen.gameInput, mods);

        extras.prepareImportFolder(mods);
        extras.dropMixerIndex(mods);

        ui.section('Local Files');
        const music = extras.musicFolder(mods, edition);
        ui.note('Your own music, and tracks imported from YouTube (in its Online folder).');
        let folder = null;
        while (!folder) {
            folder = extras.setMusicFolder(mods, (await answer('Music folder [Enter: ' + music + ']')) || music, edition);
            if (!folder) ui.note('Type the whole path, like C:\\Users\\you\\Music.');
        }
        ui.row('Music Folder', folder);

        await askSignIn(ui, answer, mods);

        ui.section('Ready to play');
        ui.row('Open', edition === 'kerosene' ? 'Kerosene > Addons > ViceWave, switch on Enabled' : 'its menu with Ctrl+F7, or RB + D-pad down');
        ui.row('Tune', appearance.name + ' on the radio wheel.');
        ui.section('Audio routing');
        ui.note('Player starts on Any Music: whatever plays on Windows (Spotify, YouTube, VLC...).');
        ui.note('Auto-Route App Audio is on by default: ViceWave moves your music app to an unused output while playing and restores it on pause or exit.');
        ui.note('For your own files and YouTube imports, set Player to Local Files: the Music Folder is set.');
        ui.note('Change the station name or logo: run "Change name and logo.bat" in the ViceWaveStation folder there.');
    } finally {
        prompts.close();
    }
}

if (startedAs(import.meta.url))
    main().catch(error => {
        const ui = terminal(process.stderr);
        ui.section('Setup could not continue');
        ui.note(error.message);
        process.exitCode = 1;
    });
