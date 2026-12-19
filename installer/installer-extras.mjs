// ViceWave setup, the parts around the add-on itself: Kerosene, the bundled import tools (yt-dlp, FFmpeg,
// Node), YouTube sign-in for imports, and the Local Files music folder. Used by installer-menu.mjs.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const local = fileURLToPath(new URL('.', import.meta.url));
export const bundledKerosene = '0.14.0-alpha';
const keroseneZips = { larp: 'Kerosene-0.14.0-alpha-larp.zip', victory: 'Kerosene-0.14.0-alpha-victory-darner.zip' };

// <build>\ViceWaveTools, beside the mods folder: kept out of mods\ so no loader or asset overlay looks at it.
export function toolsFolder(mods) {
    return path.resolve(mods, '..', 'ViceWaveTools');
}

function buildFolder(buildInput) {
    const full = path.resolve(buildInput.replace(/^"([^"]+)"$/, '$1'));
    return fs.existsSync(full) && fs.statSync(full).isFile() ? path.dirname(full) : full;
}

// ---- the game must be closed --------------------------------------------------------------------------------------

export function runningFrom(folder) {
    let exes;
    try { exes = fs.readdirSync(folder).filter(name => name.toLowerCase().endsWith('.exe')).map(name => name.toLowerCase()); }
    catch { return []; }
    let list = '';
    try { list = execFileSync('tasklist.exe', ['/fo', 'csv', '/nh'], { encoding: 'utf8', windowsHide: true }); } catch { return []; }
    const running = new Set(list.split(/\r?\n/).map(line => (line.split('","')[0] || '').replace(/^"/, '').toLowerCase()));
    return exes.filter(name => running.has(name) && !name.includes('launcher'));
}

// ---- Kerosene -----------------------------------------------------------------------------------------------------

export function keroseneVersion(mods) {
    try {
        const text = fs.readFileSync(path.join(mods, 'Kerosene', 'version.txt'), 'utf8').match(/\d+\.\d+\.\d+(?:-[a-z]+)?/);
        if (text) return text[0];
    } catch {}
    try {
        const found = fs.readFileSync(path.join(mods, 'Kerosene.asi')).toString('latin1').match(/\b0\.\d+\.\d+-alpha\b/);
        if (found) return found[0];
    } catch {}
    return null;
}

export function olderThan(version, than) {
    const parts = value => value.split(/[.-]/).slice(0, 3).map(Number);
    const a = parts(version), b = parts(than);
    for (let i = 0; i < 3; ++i) if (a[i] !== b[i]) return a[i] < b[i];
    return false;
}

// Runs Kerosene's own install.bat from the bundled zip: it knows every launcher's layout, keeps settings, and
// backs up what it replaces (/y: the player already said yes in ViceWave setup). VIctory and darner use their own zip; everything else (larp, Vodka, Nerr...) the larp one.
export function runKeroseneInstaller(buildInput) {
    const build = buildFolder(buildInput);
    const exes = fs.existsSync(build) ? fs.readdirSync(build).map(name => name.toLowerCase()) : [];
    const victory = exes.some(name => name.startsWith('victory')) ? 'victory' :
        exes.some(name => name.startsWith('darner')) ? 'darner' : null;
    const zip = path.join(local, 'dependencies', 'Kerosene', victory ? keroseneZips.victory : keroseneZips.larp);
    if (!fs.existsSync(zip)) throw new Error('The bundled Kerosene is missing: ' + zip + '. Extract the whole ViceWave ZIP.');
    const work = fs.mkdtempSync(path.join(os.tmpdir(), 'ViceWave-Kerosene-'));
    execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
        'Expand-Archive -LiteralPath $env:VW_ZIP -DestinationPath $env:VW_DEST -Force'],
        { env: { ...process.env, VW_ZIP: zip, VW_DEST: work }, stdio: 'ignore', windowsHide: true });
    const result = spawnSync('cmd.exe', ['/d', '/c', 'install.bat', victory || build, '/y', '/nopause'], { cwd: work, stdio: 'inherit' });
    return result.status === 0;
}

// ---- yt-dlp, FFmpeg and Node for imports ----------------------------------------------------------------------------

function ytDlpVersion(exe) {
    if (!fs.existsSync(exe)) return null;
    try { return execFileSync(exe, ['--version', '--no-update'], { encoding: 'utf8', timeout: 60000, windowsHide: true }).trim(); }
    catch { return null; }
}

function copyFresh(source, target) {
    const stage = target + '.installing';
    if (fs.existsSync(stage)) fs.unlinkSync(stage);
    fs.copyFileSync(source, stage);
    fs.renameSync(stage, target);
}

function sameFile(a, b) {
    if (!fs.existsSync(b)) return false;
    const x = fs.statSync(a), y = fs.statSync(b);
    return x.size === y.size && Math.abs(x.mtimeMs - y.mtimeMs) < 2000;
}

// Copies the bundled tools in. yt-dlp is replaced only by a newer one (a copy updated with -U stays);
// FFmpeg and Node when missing or different. Returns what is in place.
export function installTools(mods) {
    const source = path.join(local, 'tools');
    const target = toolsFolder(mods);
    fs.mkdirSync(target, { recursive: true });
    const changed = [];
    const bundled = ytDlpVersion(path.join(source, 'yt-dlp.exe'));
    const present = ytDlpVersion(path.join(target, 'yt-dlp.exe'));
    if (!present || (bundled && present < bundled)) {
        copyFresh(path.join(source, 'yt-dlp.exe'), path.join(target, 'yt-dlp.exe'));
        changed.push('yt-dlp ' + bundled);
    }
    let ffmpeg = false;
    for (const name of fs.readdirSync(path.join(source, 'ffmpeg'))) {
        const from = path.join(source, 'ffmpeg', name), to = path.join(target, name);
        if (!sameFile(from, to)) { copyFresh(from, to); fs.utimesSync(to, fs.statSync(from).atime, fs.statSync(from).mtime); ffmpeg = true; }
    }
    if (ffmpeg) changed.push('FFmpeg');
    const node = path.join(local, 'node.exe');
    if (fs.existsSync(node) && !sameFile(node, path.join(target, 'node.exe'))) {
        copyFresh(node, path.join(target, 'node.exe'));
        fs.utimesSync(path.join(target, 'node.exe'), fs.statSync(node).atime, fs.statSync(node).mtime);
        changed.push('Node');
    }
    return { folder: target, changed, ytDlp: ytDlpVersion(path.join(target, 'yt-dlp.exe')) };
}

export function updateYtDlp(mods) {
    const exe = path.join(toolsFolder(mods), 'yt-dlp.exe');
    const result = spawnSync(exe, ['-U'], { encoding: 'utf8', timeout: 180000, windowsHide: true });
    const output = ((result.stdout || '') + (result.stderr || '')).trim().split(/\r?\n/).filter(Boolean);
    return { ok: result.status === 0, line: output[output.length - 1] || '', version: ytDlpVersion(exe) };
}

// ---- YouTube sign-in ---------------------------------------------------------------------------------------------

export function signInState(mods) {
    const config = path.join(toolsFolder(mods), 'yt-dlp.conf');
    if (!fs.existsSync(config)) return 'off';
    const text = fs.readFileSync(config, 'utf8');
    return /--cookies-from-browser\s+firefox/.test(text) ? 'firefox' : /--cookies\s/.test(text) ? 'file' : 'custom';
}

export function firefoxProfiles() {
    const root = path.join(process.env.APPDATA || '', 'Mozilla', 'Firefox', 'Profiles');
    try { return fs.readdirSync(root).length > 0; } catch { return false; }
}

// mode: 'off', 'firefox' or 'file'. Writes (or removes) the yt-dlp.conf ViceWave hands to yt-dlp.
export function setSignIn(mods, mode) {
    const folder = toolsFolder(mods);
    fs.mkdirSync(folder, { recursive: true });
    const config = path.join(folder, 'yt-dlp.conf');
    const cookies = path.join(folder, 'youtube-cookies.txt');
    if (mode === 'off') { if (fs.existsSync(config)) fs.unlinkSync(config); return { config: null, cookies }; }
    const line = mode === 'firefox' ? '--cookies-from-browser firefox' : '--cookies "' + cookies + '"';
    fs.writeFileSync(config, '# Written by ViceWave setup: the YouTube sign-in for imports.\r\n' + line + '\r\n');
    return { config, cookies };
}

// Reads a normal video's title with the chosen sign-in: proves the cookies load, downloads nothing.
export function testSignIn(mods) {
    const folder = toolsFolder(mods);
    const args = ['--ignore-config', '--config-locations', path.join(folder, 'yt-dlp.conf'), '--no-update',
        '--skip-download', '--no-playlist', '--print', 'title', '--socket-timeout', '15'];
    if (fs.existsSync(path.join(folder, 'node.exe'))) args.push('--js-runtimes', 'node:' + path.join(folder, 'node.exe'));
    args.push('--', 'https://www.youtube.com/watch?v=jNQXAC9IVRw');
    const result = spawnSync(path.join(folder, 'yt-dlp.exe'), args, { encoding: 'utf8', timeout: 120000, windowsHide: true });
    const error = ((result.stderr || '').split(/\r?\n/).filter(line => line.startsWith('ERROR:')).pop() || '').slice(0, 200);
    return { ok: result.status === 0 && !error, title: (result.stdout || '').trim(), error };
}

// ---- Local Files music folder ------------------------------------------------------------------------------------

function valuesFile(mods) {
    return path.join(mods, 'Kerosene', 'addons', 'local.pranav.spotify-radio', 'values.ini');
}

export function musicFolder(mods) {
    try {
        // 1.5 keeps it on the Music Library page; 1.0.2 kept it on the first page.
        const lines = fs.readFileSync(valuesFile(mods), 'utf8').split(/\r?\n/);
        for (const key of ['Music Library/Music Folder=', 'ViceWave/Music Folder=']) {
            const line = lines.find(text => text.startsWith(key));
            if (line && line.length > key.length) return line.slice(key.length);
        }
    } catch {}
    return path.join(os.homedir(), 'Music', 'ViceWave');
}

// Creates the folder and saves it as ViceWave's Music Folder, the way Kerosene keeps the setting.
export function setMusicFolder(mods, folder) {
    const typed = folder.trim().replace(/^"([^"]+)"$/, '$1');
    if (!path.isAbsolute(typed)) return null;   // a whole path only, never one relative to wherever setup runs
    const full = path.resolve(typed);
    fs.mkdirSync(full, { recursive: true });
    const file = valuesFile(mods);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    let lines = fs.existsSync(file) ? fs.readFileSync(file, 'utf8').split(/\r?\n/) : ['# Kerosene: values this addon asked to keep (page/label = value)'];
    while (lines.length && lines[lines.length - 1] === '') lines.pop();
    // The Music Library page's key (1.5), and the first page's (what 1.0.2 reads), so either version finds it.
    for (const key of ['Music Library/Music Folder=', 'ViceWave/Music Folder=']) {
        const at = lines.findIndex(text => text.startsWith(key));
        if (at >= 0) lines[at] = key + full; else lines.push(key + full);
    }
    const stage = file + '.installing';
    fs.writeFileSync(stage, lines.join('\r\n') + '\r\n');
    fs.renameSync(stage, file);
    return full;
}
