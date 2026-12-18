import fs from 'node:fs';
import crypto from 'node:crypto';
import path from 'node:path';
import readline from 'node:readline';
import { fileURLToPath } from 'node:url';
import { printBanner, terminal } from './installer-banner.mjs';
import { installRadioIcon } from './installer-radio-icon.mjs';

const addon = 'SpotifyRadio.asi';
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
export async function chooseFolders(ui, answer, saved = loadPaths()) {
    const ask = async (label, fallback) => {
        const value = (await answer(fallback ? label + ' [Enter: ' + fallback + ']' : label)).replace(/^"([^"]+)"$/, '$1');
        return value || fallback;
    };
    const game = await ask('Game folder', saved.game);
    const build = await ask('Build folder (VODKA, SHADDER, etc.)', saved.build);
    const found = discover(game, build);
    let mods = found.mods[0];
    if (found.mods.length > 1) {
        ui.section('Choose the mods folder');
        found.mods.forEach((dir, index) => ui.row('[' + (index + 1) + ']', dir));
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
    const fd = fs.openSync(file, 'r');
    try {
        const mz = Buffer.alloc(64), pe = Buffer.alloc(26);
        if (fs.readSync(fd, mz, 0, mz.length, 0) !== mz.length || mz.readUInt16LE(0) !== 0x5a4d ||
            fs.readSync(fd, pe, 0, pe.length, mz.readUInt32LE(60)) !== pe.length ||
            pe.readUInt32LE(0) !== 0x4550 || pe.readUInt16LE(4) !== 0x8664 ||
            Boolean(pe.readUInt16LE(22) & 0x2000) !== dll)
            throw new Error('Expected a Windows x64 ' + (dll ? 'plugin' : 'game executable') + ': ' + file);
    } finally { fs.closeSync(fd); }
}

const gameExe = 'game_scarlett_master.exe';
const requiredPlugins = ['ViceHook.dll', 'Kerosene.asi'];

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

function checkMods(mods) {
    for (const name of requiredPlugins) checkBinary(path.join(mods, name), true);
}

// Older station adapters (and their helpers) in mods\ or, for VISE runners, plugins\.
export function findOldAddons(mods) {
    const found = [];
    for (const folder of [mods, path.resolve(mods, '..', 'plugins')]) {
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
    const mods = folderOf(viceHook, name => name === 'vicehook.dll');
    if (path.basename(mods).toLowerCase() !== 'mods')
        throw new Error('Select ViceHook.dll inside the runner\'s mods folder.');
    checkMods(mods);
    const old = findOldAddons(mods);
    if (old.length) throw new Error('Disable the existing station adapter before continuing: ' + old[0]);
    return { game, mods };
}

export function discover(gameInput, buildInput) {
    const game = findGame(gameInput);
    const build = folderOf(buildInput, name => name.endsWith('.exe'));
    const direct = path.basename(build).toLowerCase() === 'mods';
    const locations = direct ? [build] : [path.join(build, 'mods'), path.join(build, 'bin', 'mods')];
    const candidates = locations.filter(dir => requiredPlugins.every(name => fs.existsSync(path.join(dir, name))));
    if (!candidates.length) {
        throw new Error('Could not find ViceHook.dll and Kerosene.asi together. Checked ' +
            locations.join(' and ') + '. Install both in the build first.');
    }
    const mods = candidates.map(dir => {
        checkedDir(dir);
        for (const name of requiredPlugins) checkBinary(path.join(dir, name), true);
        return dir;
    });
    return { game, mods };
}

export function installAddon(mods, source) {
    checkBinary(source, true);
    const target = path.join(mods, addon);
    const staged = path.join(mods, addon + '.installing');
    const previous = path.join(mods, addon + '.previous');
    const old = fs.existsSync(previous) ? previous + '.' + crypto.randomUUID() : previous;
    if (fs.existsSync(staged)) throw new Error('A previous staging file remains: ' + staged);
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

export function install(game, mods, source, onProgress = () => {}) {
    onProgress('Checking the WKTT radio-wheel icon…');
    const changed = installRadioIcon(game);
    try {
        onProgress("Installing the Kerosene add-on…");
        installAddon(mods, source);
    } catch (error) {
        if (changed) {
            fs.unlinkSync(changed.archive);
            fs.renameSync(changed.backup, changed.archive);
        }
        throw error;
    }
    return changed;
}

async function main() {
    const ui = terminal();
    const prompts = readline.createInterface({ input: process.stdin, output: process.stdout });
    const answer = text => new Promise(resolve => prompts.question(ui.prompt(text), value => resolve(value.trim())));
    const inputPath = async text => (await answer(text)).replace(/^"([^"]+)"$/, '$1');
    try {
        printBanner();
        ui.section('Choose folders');
        ui.note('Close the game. Keep Kerosene and ViceHook installed.');
        ui.note('ViceRPF is not required.');
        ui.write('');
        const chosen = await chooseFolders(ui, answer);
        if (!chosen) { ui.note('Cancelled. No files changed.'); return; }
        const found = { game: chosen.game };
        const mods = chosen.mods;
        checkMods(mods);
        const old = findOldAddons(mods);
        if (old.length) {
            ui.section('Old Spotify Radio add-on found');
            old.forEach(file => ui.row('Found', file));
            ui.note('It takes over WKTT too, so both can\'t run together.');
            ui.note('Setup can move it to a backup folder in the build. Nothing is deleted.');
            ui.write('');
            if (!/^y(?:es)?$/i.test(await answer('Move it to a backup folder? [y/N]'))) {
                ui.note('Cancelled. No files changed. Remove it yourself, then run setup again.');
                return;
            }
        }
        const target = { game: found.game, mods };
        ui.section('Review installation');
        ui.row('Game', target.game);
        ui.row('Mods', mods);
        ui.row('Found', 'ViceHook.dll + Kerosene.asi');
        ui.row('Installs', addon + ' (ViceWave 1.0) + Vice Spotify icon');
        if (old.length) ui.row('Backs up', old.length + ' old add-on file' + (old.length > 1 ? 's' : ''));
        ui.note('The icon is shared by builds using this game folder.');
        ui.write('');
        if (!/^y(?:es)?$/i.test(await answer('Install ViceWave? [y/N]'))) {
            ui.note('Cancelled. No files changed.');
            return;
        }

        ui.section('Installing');
        let backup = null;
        if (old.length) {
            ui.progress('Moving the old add-on to a backup folder…');
            backup = backupOldAddons(mods, old);
        }
        let icon;
        try {
            icon = install(target.game, target.mods, path.join(local, addon), ui.progress);
        } catch (error) {
            restoreOldAddons(backup, mods);
            throw error;
        }
        if (backup) ui.row('Old add-on', backup);
        if (icon) ui.row('Icon backup', icon.backup);
        savePaths(chosen.gameInput, chosen.buildInput);

        ui.section('Ready to play');
        ui.row('Open', 'Kerosene > Addons > ViceWave, switch on Enabled');
        ui.row('Tune', 'Any radio to Vice Spotify: car, Clef headphones or a Radio prop.');
        ui.section('Audio routing');
        ui.note(ui.accent('FOR IN-GAME RADIO PLAYBACK, ROUTE SPOTIFY OR SPOTIFAST', 'gold'));
        ui.note(ui.accent('TO A SEPARATE, SILENT WINDOWS OUTPUT. KEEP THE APP UNMUTED.', 'gold'));
        ui.note('ON DEFAULT OUTPUT, MUSIC STILL PLAYS THROUGH WINDOWS.');
        ui.note('Look for Routed audio playing in Kerosene > ViceWave > Now > Audio Route.');
    } finally {
        prompts.close();
    }
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url))
    main().catch(error => {
        const ui = terminal(process.stderr);
        ui.section('Setup could not continue');
        ui.note(error.message);
        process.exitCode = 1;
    });
