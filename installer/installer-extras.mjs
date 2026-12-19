// ViceWave setup helpers for Kerosene, optional imports, and the Local Files music folder.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { pipeline } from 'node:stream/promises';
import { fileURLToPath } from 'node:url';

export const recommendedKerosene = '0.14.0-alpha';

// <build>\ViceWaveTools, beside the mods folder: kept out of mods\ so no loader or asset overlay looks at it.
export function toolsFolder(mods) {
    return path.resolve(mods, '..', 'ViceWaveTools');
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

const keroseneAssets = {
    larp: '96670568da388bc843266c3d0da31a5c756065734b75f6f12d9f8e829375ec5a',
    'victory-darner': 'd914787520445b3dfd4941c6a31f159e79517fc7c10b1bd60131d6ee5e0e9fca',
};

export function keroseneTarget(input) {
    const candidate = path.resolve(input);
    let build = fs.statSync(candidate).isFile() ? path.dirname(candidate) : candidate;
    if (path.basename(build).toLowerCase() === 'mods') build = path.dirname(build);
    const names = fs.readdirSync(build).map(name => name.toLowerCase());
    const victory = names.some(name => /^(victory|darner|foxhound|ocean[ _-]?drive).*\.exe$/.test(name));
    return { build, variant: victory ? 'victory-darner' : 'larp' };
}

export async function installKerosene({ build, variant }) {
    const name = 'Kerosene-' + recommendedKerosene + '-' + variant + '.zip';
    const url = 'https://github.com/ACDevkit/Kerosene/releases/download/v' + recommendedKerosene + '/' + name;
    const work = fs.mkdtempSync(path.join(os.tmpdir(), 'ViceWave-Kerosene-'));
    const zip = path.join(work, name);
    const payload = path.join(work, 'payload');
    try {
        const response = await fetch(url, { signal: AbortSignal.timeout(120000) });
        if (!response.ok || !response.body) throw new Error('Kerosene download returned HTTP ' + response.status);
        await pipeline(response.body, fs.createWriteStream(zip, { flags: 'wx' }));
        const hash = createHash('sha256').update(fs.readFileSync(zip)).digest('hex');
        if (hash !== keroseneAssets[variant]) throw new Error('Kerosene download failed SHA-256 verification.');
        execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
            'Expand-Archive -LiteralPath $env:VW_ZIP -DestinationPath $env:VW_DEST -ErrorAction Stop'],
            { env: { ...process.env, VW_ZIP: zip, VW_DEST: payload }, stdio: 'inherit' });
        if (!fs.statSync(path.join(payload, 'install.bat'), { throwIfNoEntry: false })?.isFile())
            throw new Error('The Kerosene release did not contain its installer.');
        const result = spawnSync(process.env.ComSpec || 'cmd.exe',
            ['/d', '/v:on', '/c', 'install.bat "!VW_BUILD!" /y /nopause'],
            { cwd: payload, env: { ...process.env, VW_BUILD: build }, stdio: 'inherit', windowsVerbatimArguments: true });
        if (result.error || result.status !== 0) throw new Error('Kerosene setup did not finish. Check its output above.');
    } finally {
        fs.rmSync(work, { recursive: true, force: true });
    }
}

export function refreshToolPath() {
    const registered = execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
        "@([Environment]::GetEnvironmentVariable('Path','Machine'),[Environment]::GetEnvironmentVariable('Path','User')) -join ';'"],
        { encoding: 'utf8', windowsHide: true }).trim();
    const links = process.env.LOCALAPPDATA ? path.join(process.env.LOCALAPPDATA, 'Microsoft', 'WinGet', 'Links') : '';
    process.env.PATH = [...new Set([...(process.env.PATH || '').split(path.delimiter),
        ...registered.split(path.delimiter), links].filter(Boolean))].join(path.delimiter);
}

export const importPackages = [
    { name: 'FFmpeg', exe: 'ffmpeg.exe', id: 'Gyan.FFmpeg' },
    { name: 'yt-dlp', exe: 'yt-dlp.exe', id: 'yt-dlp.yt-dlp' },
];

export function installImportTool(mods, tool) {
    const winget = findImportTool(mods, 'winget.exe', false);
    if (!winget) throw new Error('WinGet is unavailable. Install Microsoft App Installer, then rerun ViceWave setup.');
    const result = spawnSync(winget, ['install', '--id', tool.id, '--exact', '--source', 'winget', '--no-upgrade'],
        { stdio: 'inherit' });
    refreshToolPath();
    if (result.error || !findImportTool(mods, tool.exe))
        throw new Error(tool.name + ' is still missing after WinGet. Check its output, then rerun setup.');
}

// ---- Optional import tools -------------------------------------------------------------------------------

export function findImportTool(mods, name, includeBuild = true) {
    const dirs = (process.env.PATH || '').split(path.delimiter);
    if (includeBuild) dirs.unshift(toolsFolder(mods));
    for (const dir of dirs) {
        const folder = dir.replace(/^"|"$/g, '');
        if (!path.isAbsolute(folder)) continue;
        const exe = path.join(folder, name);
        if (fs.statSync(exe, { throwIfNoEntry: false })?.isFile()) return exe;
    }
    return null;
}

export function prepareImportFolder(mods) {
    const folder = toolsFolder(mods);
    fs.mkdirSync(folder, { recursive: true });
    return folder;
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
    const node = findImportTool(mods, 'node.exe');
    if (node) args.push('--js-runtimes', 'node:' + node);
    args.push('--', 'https://www.youtube.com/watch?v=jNQXAC9IVRw');
    const downloader = findImportTool(mods, 'yt-dlp.exe');
    if (!downloader) return { ok: false, title: '', error: 'yt-dlp is missing.' };
    const result = spawnSync(downloader, args, { encoding: 'utf8', timeout: 120000, windowsHide: true });
    const error = ((result.stderr || '').split(/\r?\n/).filter(line => line.startsWith('ERROR:')).pop() || '').slice(0, 200);
    return { ok: result.status === 0 && !error, title: (result.stdout || '').trim(), error };
}

// ---- Game Mixer packet index ----------------------------------------------------------------------------------------

// Game Mixer recognizes the carried show's stream by its packet fingerprints (files\data\custom-index.lsix, the show's
// part of the index published by GTA6 Custom Radio). It goes in the add-on's Kerosene data folder; a fuller copy
// already there is kept.
export function installMixerIndex(mods) {
    const source = fileURLToPath(new URL('./data/custom-index.lsix', import.meta.url));
    if (!fs.existsSync(source)) return 'not in this ZIP';
    const target = path.join(path.dirname(valuesFile(mods)), 'custom-index.lsix');
    fs.mkdirSync(path.dirname(target), { recursive: true });
    if (fs.existsSync(target) && fs.statSync(target).size >= fs.statSync(source).size) return 'kept the one already installed';
    const stage = target + '.installing';
    fs.copyFileSync(source, stage);
    fs.renameSync(stage, target);
    return 'installed';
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
