// ViceWave setup helpers for Kerosene, optional imports, and the Local Files music folder.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { pipeline } from 'node:stream/promises';
import { fileURLToPath } from 'node:url';

export const recommendedKerosene = '0.14.5-alpha';

// <build>\ViceWaveTools, beside the mods folder: kept out of mods\ so no loader or asset overlay looks at it.
export function toolsFolder(mods) {
    return path.resolve(mods, '..', 'ViceWaveTools');
}

// ---- the game must be closed --------------------------------------------------------------------------------------

function runnerExes(folder) {
    const dirs = [
        folder,
        path.join(folder, 'bin'),
        path.join(folder, 'bin', 'native'),
        path.join(folder, 'engine'),
    ];
    const hasEngine = fs.existsSync(path.join(folder, 'engine', 'shadder-v10-engine.exe'));
    const hasKelvaroqEngine = fs.existsSync(path.join(folder, 'bin', 'native', 'kelvaroq-engine.exe'));
    const exes = new Set();
    for (const dir of dirs) {
        let entries;
        try { entries = fs.readdirSync(dir); } catch { continue; }
        for (const raw of entries) {
            const name = raw.toLowerCase();
            if (!name.endsWith('.exe')) continue;
            if (/launcher|watch|cli|nvprofile|desktop/.test(name)) continue;
            if (hasEngine && dir === folder && name === 'shadder.exe') continue;
            if (hasKelvaroqEngine && name === 'kelvaroq.exe') continue;
            exes.add(name);
        }
    }
    return [...exes];
}

export function runningFrom(folder) {
    const exes = runnerExes(folder);
    if (!exes.length) return [];
    let list = '';
    try { list = execFileSync('tasklist.exe', ['/fo', 'csv', '/nh'], { encoding: 'utf8', windowsHide: true }); } catch { return []; }
    const running = new Set(list.split(/\r?\n/).map(line => (line.split('","')[0] || '').replace(/^"/, '').toLowerCase()));
    return exes.filter(name => running.has(name));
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
    larp: '499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea',
    'victory-darner': 'ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961',
};

function hasViseBridge(dir) {
    return fs.existsSync(path.join(dir, 'ViceHook.dll')) &&
        (fs.existsSync(path.join(dir, 'vise.ini')) || fs.existsSync(path.join(dir, 'vise_core.dll')) ||
         fs.existsSync(path.join(dir, 'plugins')));
}

export function keroseneTarget(input) {
    const candidate = path.resolve(input);
    let build = fs.statSync(candidate).isFile() ? path.dirname(candidate) : candidate;
    let leaf = path.basename(build).toLowerCase();
    if (leaf === 'mods' || leaf === 'plugins') build = path.dirname(build);
    leaf = path.basename(build).toLowerCase();
    if (leaf === 'native' && path.basename(path.dirname(build)).toLowerCase() === 'bin') {
        build = path.resolve(build, '..', '..');
    } else if (leaf === 'bin' && fs.existsSync(path.join(path.dirname(build), 'vise-kelvaroq'))) {
        build = path.dirname(build);
    }

    // VISE runners (LarpMoreBetter, Kelvaroq, VODKA with VISE) keep ViceHook.dll beside plugins\ and load Kerosene.asi from plugins\.
    for (const dir of [build, path.join(build, 'bin'), path.join(build, 'engine'), path.join(build, 'vise-kelvaroq')]) {
        if (hasViseBridge(dir)) {
            return { build, variant: 'victory-darner', mode: 'vise-plugins', modsDir: path.join(dir, 'plugins') };
        }
    }

    // SHADDER keeps its engine and mods folder under engine\.
    const engineDir = path.join(build, 'engine');
    const names = fs.readdirSync(build).map(name => name.toLowerCase());
    if (path.basename(build).toLowerCase() === 'engine' && names.some(name => /^shadder.*\.exe$/.test(name))) {
        return { build, variant: 'victory-darner', mode: 'direct-mods', modsDir: path.join(build, 'mods') };
    }
    const engineNames = fs.existsSync(engineDir) ? fs.readdirSync(engineDir).map(name => name.toLowerCase()) : [];
    if (names.some(name => /^shadder.*\.exe$/.test(name)) || engineNames.some(name => /^shadder.*\.exe$/.test(name))) {
        return { build, variant: 'victory-darner', mode: 'direct-mods', modsDir: path.join(engineDir, 'mods') };
    }

    // LARP / LarpMoreBetter (non-VISE): official larp zip handles bin\xinput1_4.dll + bin\mods\.
    const binDir = path.join(build, 'bin');
    const binNames = fs.existsSync(binDir) ? fs.readdirSync(binDir).map(name => name.toLowerCase()) : [];
    if (binNames.some(name => /^larp.*\.exe$/.test(name))) {
        return { build, variant: 'larp', mode: 'larp-bat', modsDir: path.join(binDir, 'mods') };
    }
    if (path.basename(build).toLowerCase() === 'bin' && names.some(name => /^larp.*\.exe$/.test(name))) {
        const root = path.dirname(build);
        return { build: root, variant: 'larp', mode: 'larp-bat', modsDir: path.join(build, 'mods') };
    }

    // VIctory / Darner / Foxhound / Ocean Drive use %LOCALAPPDATA%\victory or %LOCALAPPDATA%\darner.
    const darner = names.some(name => /^darner.*\.exe$/.test(name));
    const victory = names.some(name => /^(victory|foxhound|ocean[ _-]?drive).*\.exe$/.test(name));
    if (darner || victory) {
        return { build, variant: 'victory-darner', mode: 'vd-bat', vdTarget: darner ? 'darner' : 'victory' };
    }

    // VODKA, Kelvaroq standalone, and other local-mods builds.
    return { build, variant: 'victory-darner', mode: 'direct-mods', modsDir: path.join(build, 'mods') };
}

function copyKeroseneFiles(payloadMods, targetDir, includeViceHook) {
    fs.mkdirSync(targetDir, { recursive: true });
    fs.copyFileSync(path.join(payloadMods, 'Kerosene.asi'), path.join(targetDir, 'Kerosene.asi'));
    if (includeViceHook) {
        fs.copyFileSync(path.join(payloadMods, 'ViceHook.dll'), path.join(targetDir, 'ViceHook.dll'));
    }
    const srcData = path.join(payloadMods, 'Kerosene');
    const dstData = path.join(targetDir, 'Kerosene');
    if (fs.existsSync(srcData)) {
        fs.cpSync(srcData, dstData, { recursive: true, force: true });
    }
}

export async function installKerosene(target) {
    const { build, variant, mode = 'larp-bat', modsDir, vdTarget } = target;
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
        const payloadMods = path.join(payload, 'mods');
        if (!fs.statSync(path.join(payloadMods, 'Kerosene.asi'), { throwIfNoEntry: false })?.isFile())
            throw new Error('The Kerosene release did not contain Kerosene.asi.');
        if (mode === 'vise-plugins' || mode === 'direct-mods') {
            copyKeroseneFiles(payloadMods, modsDir || path.join(build, 'mods'), mode === 'direct-mods');
            return;
        }
        if (!fs.statSync(path.join(payload, 'install.bat'), { throwIfNoEntry: false })?.isFile())
            throw new Error('The Kerosene release did not contain its installer.');
        const arg = mode === 'vd-bat' ? (vdTarget || 'victory') : build;
        const result = spawnSync(process.env.ComSpec || 'cmd.exe',
            ['/d', '/v:on', '/c', 'install.bat "!VW_BUILD!" /y /nopause'],
            { cwd: payload, env: { ...process.env, VW_BUILD: arg }, stdio: 'inherit', windowsVerbatimArguments: true });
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
    const winget = findImportTool(mods, 'winget.exe', false) || 'winget.exe';
    const result = spawnSync(winget, ['install', '--id', tool.id, '--exact', '--source', 'winget', '--no-upgrade'],
        { stdio: 'inherit' });
    if (result.error?.code === 'ENOENT')
        throw new Error('WinGet is unavailable. Install Microsoft App Installer, then rerun ViceWave setup.');
    refreshToolPath();
    if (result.error || !findImportTool(mods, tool.exe))
        throw new Error(tool.name + ' is still missing after WinGet. Check its output, then rerun setup.');
}

// ---- Optional import tools -------------------------------------------------------------------------------

function executableExists(exe) {
    try {
        return Boolean(fs.statSync(exe, { throwIfNoEntry: false })?.isFile());
    } catch (error) {
        // Windows Store app execution aliases in WindowsApps (like winget.exe) are
        // reparse points that throw EACCES on statSync even though they are runnable.
        // Missing files return undefined / ENOENT, so EACCES/EPERM proves the entry exists.
        if (error && (error.code === 'EACCES' || error.code === 'EPERM')) {
            try {
                const entries = fs.readdirSync(path.dirname(exe), { withFileTypes: true });
                const base = path.basename(exe).toLowerCase();
                return entries.some(entry => !entry.isDirectory() && entry.name.toLowerCase() === base);
            } catch {
                return false;
            }
        }
        return false;
    }
}

function commonToolDirs() {
    const local = process.env.LOCALAPPDATA || '';
    const profile = process.env.USERPROFILE || '';
    const progFiles = process.env.ProgramFiles || 'C:\\Program Files';
    const progData = process.env.ProgramData || 'C:\\ProgramData';
    const dirs = [
        local && path.join(local, 'Microsoft', 'WinGet', 'Links'),
        local && path.join(local, 'Microsoft', 'WindowsApps'),
        profile && path.join(profile, 'scoop', 'shims'),
        path.join(progData, 'chocolatey', 'bin'),
        'C:\\ffmpeg\\bin',
        path.join(progFiles, 'ffmpeg', 'bin'),
        path.join(progFiles, 'yt-dlp'),
        local && path.join(local, 'Programs', 'yt-dlp'),
    ].filter(Boolean);

    const wgPkgs = local ? path.join(local, 'Microsoft', 'WinGet', 'Packages') : '';
    if (wgPkgs) {
        try {
            for (const entry of fs.readdirSync(wgPkgs, { withFileTypes: true })) {
                if (!entry.isDirectory()) continue;
                if (!/ffmpeg|yt-dlp/i.test(entry.name)) continue;
                const pkgDir = path.join(wgPkgs, entry.name);
                dirs.push(pkgDir);
                try {
                    for (const sub of fs.readdirSync(pkgDir, { withFileTypes: true })) {
                        if (!sub.isDirectory()) continue;
                        dirs.push(path.join(pkgDir, sub.name));
                        dirs.push(path.join(pkgDir, sub.name, 'bin'));
                    }
                } catch {}
            }
        } catch {}
    }
    return dirs;
}

export function findImportTool(mods, name, includeBuild = true) {
    const dirs = (process.env.PATH || '').split(path.delimiter);
    if (includeBuild && mods) dirs.unshift(toolsFolder(mods));
    dirs.push(...commonToolDirs());
    const seen = new Set();
    for (const dir of dirs) {
        const folder = dir.replace(/^"|"$/g, '').trim();
        if (!folder || !path.isAbsolute(folder)) continue;
        const key = folder.toLowerCase();
        if (seen.has(key)) continue;
        seen.add(key);
        const exe = path.join(folder, name);
        if (executableExists(exe)) return exe;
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

// Game Mixer uses packet fingerprints (files\data\custom-index.lsix, built from audio.rpf by tools\build_index.py)
// alongside live station stream ownership. It goes in the add-on's Kerosene data folder; a fuller copy already there
// is kept.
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
