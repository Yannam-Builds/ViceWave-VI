// ViceWave setup helpers for Kerosene, optional imports, and the Local Files music folder.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { hasVise, isSuspectEngine, isViseFolder, loaderIssue, validPe64, viceHookFor, viseIssue } from './runner-layout.mjs';
import { ensureLoader, needed, olderThan, withPackage, replaceFile, backupFolder, viceHookDetails } from './official.mjs';

export { isSuspectEngine, olderThan };
export const recommendedKerosene = needed.kerosene;

// <build>\ViceWaveTools, beside the mods folder: kept out of mods\ so no loader or asset overlay looks at it.
export function toolsFolder(mods) {
    return path.resolve(mods, '..', 'ViceWaveTools');
}

// ---- the game must be closed --------------------------------------------------------------------------------------

export function suspectRoot(dir) {
    for (let i = 0, p = dir; i < 4; i++, p = path.dirname(p)) {
        if (path.basename(p).toLowerCase() === 'suspect') return p;
    }
}

export function selectedSuspectRoot(input, dir) {
    const launcher = 'suspect-launcher.exe';
    const explicit = fs.statSync(input, { throwIfNoEntry: false })?.isFile();
    if (explicit && path.basename(input).toLowerCase() === launcher)
        return process.env.LOCALAPPDATA && path.join(process.env.LOCALAPPDATA, 'Suspect');
    const root = suspectRoot(dir);
    if (explicit) return /^suspect-(?:native.*|classic)\.exe$/i.test(path.basename(input)) ? root : null;
    if (isSuspectEngine(dir)) return root;
    const entries = fs.readdirSync(dir).map(name => name.toLowerCase());
    if (!entries.includes(launcher)) return root === dir ? root : null;
    const localRunner = entries.some(name => name !== launcher && name.endsWith('.exe')) ||
        ['mods', 'plugins', 'bin', 'engine', 'vise-kelvaroq'].some(name => fs.statSync(path.join(dir, name), { throwIfNoEntry: false })?.isDirectory());
    return !localRunner && process.env.LOCALAPPDATA
        ? path.join(process.env.LOCALAPPDATA, 'Suspect') : null;
}

export function isSuspectPlugin(dir) {
    return isViseFolder(dir) && isSuspectEngine(path.dirname(dir));
}

export function suspectPlugins(root) {
    const versions = path.join(root, 'versions');
    let classic = [];
    try { classic = fs.readdirSync(versions).filter(n => /^v/i.test(n)).map(n => path.join(versions, n, 'plugins')); } catch {}
    return [path.join(root, 'native', 'native', 'plugins'), ...classic].filter(isSuspectPlugin);
}

export function loaderFolder(target, forViceHook = false) {
    const dir = path.dirname(target.modsDir);
    if (target.mode === 'larp-bat') return forViceHook ? dir : null;
    return target.mode === 'direct-mods' && ['vodka.exe', 'vodka-continued.exe'].some(n => fs.existsSync(path.join(dir, n))) ? dir : null;
}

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

export function runningFrom(folder, list) {
    const exes = runnerExes(folder);
    const suspect = suspectRoot(folder);
    if (!exes.length && !suspect) return [];
    if (list == null) try { list = execFileSync('tasklist.exe', ['/fo', 'csv', '/nh'], { encoding: 'utf8', windowsHide: true }); } catch { return []; }
    const running = new Set(list.split(/\r?\n/).map(line => (line.split('","')[0] || '').replace(/^"/, '').toLowerCase()));
    return [...running].filter(name => exes.includes(name) || (suspect && /^suspect-(native.*|classic)\.exe$/.test(name)));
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

export function keroseneTarget(input) {
    const candidate = path.resolve(input);
    let build = fs.statSync(candidate).isFile() ? path.dirname(candidate) : candidate;
    const leaf = path.basename(build).toLowerCase();
    const direct = (dir, root = path.dirname(dir)) => ({ build: root, variant: 'victory-darner', mode: 'direct-mods', modsDir: dir });
    const plugins = dir => ({ build: path.dirname(dir), variant: 'victory-darner', mode: 'vise-plugins', modsDir: dir });
    const larp = dir => ({ build: path.resolve(dir, '..', '..'), variant: 'larp', mode: 'larp-bat', modsDir: dir });
    if (leaf === 'plugins') return plugins(build);
    if (leaf === 'mods') {
        const engine = path.dirname(build);
        if (path.basename(engine).toLowerCase() === 'bin' &&
            fs.readdirSync(engine).some(name => /^larp.*\.exe$/i.test(name))) return larp(build);
        return direct(build);
    }

    const root = selectedSuspectRoot(candidate, build);
    if (root && (path.basename(candidate).toLowerCase() === 'suspect-launcher.exe' || !isSuspectEngine(build)))
        return direct(path.join(root, 'mods'), root);
    if (hasVise(build)) return plugins(path.join(build, 'plugins'));
    if (root) return direct(path.join(root, 'mods'), root);

    if (leaf === 'native' && path.basename(path.dirname(build)).toLowerCase() === 'bin') {
        build = path.resolve(build, '..', '..');
    } else if (leaf === 'bin' && fs.existsSync(path.join(path.dirname(build), 'vise-kelvaroq'))) {
        build = path.dirname(build);
    }

    for (const dir of [build, path.join(build, 'bin'), path.join(build, 'engine'), path.join(build, 'vise-kelvaroq')])
        if (hasVise(dir)) return plugins(path.join(dir, 'plugins'));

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
        return { build, variant: 'victory-darner', mode: 'vd-bat', vdTarget: darner ? 'darner' : 'victory',
            modsDir: path.join(process.env.LOCALAPPDATA || os.homedir(), darner ? 'darner' : 'victory', 'mods') };
    }

    // VODKA, Kelvaroq standalone, and other local-mods builds.
    return { build, variant: 'victory-darner', mode: 'direct-mods', modsDir: path.join(build, 'mods') };
}

function copyKeroseneFiles(payloadMods, targetDir, includeViceHook) {
    const backup = backupFolder(targetDir);
    replaceFile(path.join(payloadMods, 'Kerosene.asi'), path.join(targetDir, 'Kerosene.asi'), backup);
    if (includeViceHook) replaceFile(path.join(payloadMods, 'ViceHook.dll'), path.join(targetDir, 'ViceHook.dll'), backup);
    const srcData = path.join(payloadMods, 'Kerosene');
    const dstData = path.join(targetDir, 'Kerosene');
    if (fs.existsSync(srcData)) {
        fs.cpSync(srcData, dstData, { recursive: true, force: true });
    }
}

// Kerosene brings the ViceHook it was made with, which can be older than the one that is there. The newer one stays.
export async function keepNewerViceHook(mods, work) {
    const dll = path.join(mods, 'ViceHook.dll'), had = viceHookDetails(dll);
    const bytes = had?.official ? fs.readFileSync(dll) : null;
    const result = await work();
    const has = bytes && viceHookDetails(dll);
    if (has && olderThan(has.version, had.version)) {
        const held = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'ViceWave-setup-')), 'ViceHook.dll');
        try { fs.writeFileSync(held, bytes); replaceFile(held, dll, backupFolder(mods)); }
        finally { fs.rmSync(path.dirname(held), { recursive: true, force: true }); }
    }
    return result;
}

export function keroseneIssue(mods) {
    if (!validPe64(path.join(mods, 'Kerosene.asi')))
        return 'ViceWave needs Kerosene.asi, so install Kerosene in the selected folder.';
    const version = keroseneVersion(mods);
    return version && olderThan(version, recommendedKerosene)
        ? 'ViceWave needs Kerosene ' + recommendedKerosene + ' or newer, so update Kerosene in the selected folder.'
        : null;
}

export function updaterFor(target) {
    const file = path.join(target.modsDir, 'Kerosene', 'update.bat');
    return target.mode !== 'vise-plugins' && !hasVise(path.dirname(target.modsDir)) && fs.existsSync(file) ? file : null;
}

export async function updateKerosene(target) {
    const updater = updaterFor(target);
    if (!updater) return installKerosene(target);
    await ensureLoader(loaderFolder(target));
    if (target.mode === 'larp-bat' && fs.existsSync(path.join(path.dirname(target.modsDir), 'xinput1_4.dll.off')))
        throw new Error(loaderIssue(path.dirname(target.modsDir)));
    await keepNewerViceHook(target.modsDir, () => {
        const result = spawnSync(process.env.ComSpec || 'cmd.exe', ['/d', '/c', 'update.bat'],
            { cwd: path.dirname(updater), stdio: 'inherit' });
        if (result.error || result.status !== 0) throw new Error('Kerosene did not update, so check its updater and run setup again.');
    });
    requireKerosene(target);
    return keroseneVersion(target.modsDir);
}

function requireKerosene(target) {
    const loader = target.mode === 'larp-bat' ? path.dirname(target.modsDir) : loaderFolder(target);
    const issue = (target.mode === 'vise-plugins' ? viseIssue(target.modsDir) : loader && loaderIssue(loader)) ||
        (target.mode !== 'vise-plugins' && !viceHookFor(target.modsDir) && 'ViceWave needs ViceHook.dll, so repair Kerosene in the selected folder.') ||
        keroseneIssue(target.modsDir);
    if (issue) throw new Error(issue);
}

export async function installKerosene(target, unpackPackage = withPackage) {
    const engine = path.dirname(target.modsDir);
    if (target.mode === 'vise-plugins') {
        const issue = viseIssue(target.modsDir);
        if (issue) throw new Error(issue);
    }
    if ((target.mode === 'larp-bat' || target.mode === 'vd-bat') && hasVise(engine))
        throw new Error('VISE owns the loader in this runner, so select its plugins folder for Kerosene.');
    if (target.mode === 'larp-bat') {
        if (fs.existsSync(path.join(engine, 'xinput1_4.dll.off'))) throw new Error(loaderIssue(engine));
    }
    const version = target.mode === 'vise-plugins' ? await putKerosene(target, unpackPackage)
        : await keepNewerViceHook(target.modsDir, () => putKerosene(target, unpackPackage));
    requireKerosene(target);
    return version;
}
async function putKerosene(target, unpackPackage) {
    const { build, variant, mode = 'larp-bat', modsDir, vdTarget } = target;
    await ensureLoader(loaderFolder(target));
    return unpackPackage(variant, (payload, version) => {
        const payloadMods = path.join(payload, 'mods');
        if (!fs.statSync(path.join(payloadMods, 'Kerosene.asi'), { throwIfNoEntry: false })?.isFile())
            throw new Error('The Kerosene release did not contain Kerosene.asi.');
        if (mode === 'vise-plugins' || mode === 'direct-mods') {
            copyKeroseneFiles(payloadMods, modsDir || path.join(build, 'mods'), mode === 'direct-mods');
            return version;
        }
        if (!fs.statSync(path.join(payload, 'install.bat'), { throwIfNoEntry: false })?.isFile())
            throw new Error('The Kerosene release did not contain its installer.');
        const arg = mode === 'vd-bat' ? (vdTarget || 'victory') : build;
        const result = spawnSync(process.env.ComSpec || 'cmd.exe',
            ['/d', '/v:on', '/c', 'install.bat "!VW_BUILD!" /y /nopause'],
            { cwd: payload, env: { ...process.env, VW_BUILD: arg }, stdio: 'inherit', windowsVerbatimArguments: true });
        if (result.error || result.status !== 0) throw new Error('Kerosene setup did not finish. Check its output above.');
        return version;
    });
}

// ---- YouTube import tools ----------------------------------------------------------------------------------

// Only ViceWave's own folder: what else is on the PC doesn't matter.
export function findImportTool(mods, name) {
    const exe = path.join(toolsFolder(mods), name);
    return fs.existsSync(exe) ? exe : null;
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

// The cookies file, under the names it tends to get: Windows hides ".txt", so typing it saves "youtube-cookies.txt.txt".
const cookieNames = ['youtube-cookies.txt', 'youtube-cookies.txt.txt', 'youtube-cookies', 'www.youtube.com_cookies.txt', 'youtube.com_cookies.txt', 'cookies.txt', 'cookies.txt.txt'];
export function cookiesFile(folder) {
    return path.join(folder, cookieNames.find(name => fs.existsSync(path.join(folder, name))) ?? cookieNames[0]);
}

// mode: 'off', 'firefox' or 'file'. Writes (or removes) the yt-dlp.conf ViceWave hands to yt-dlp.
export function setSignIn(mods, mode) {
    const folder = toolsFolder(mods);
    fs.mkdirSync(folder, { recursive: true });
    const config = path.join(folder, 'yt-dlp.conf');
    const cookies = cookiesFile(folder);
    const generated = line => '# Written by ViceWave setup: the YouTube sign-in for imports.\r\n' + line + '\r\n';
    const firefox = generated('--cookies-from-browser firefox');
    const withCookies = file => generated('--cookies "' + file + '"');
    const existing = fs.existsSync(config) ? fs.readFileSync(config) : null;
    const known = [firefox, ...cookieNames.map(name => withCookies(path.join(folder, name)))];
    if (existing && !known.some(text => existing.equals(Buffer.from(text)))) {
        let backup = config + '.previous';
        for (let i = 1; fs.existsSync(backup); i++) backup = config + '.previous.' + i;
        fs.copyFileSync(config, backup, fs.constants.COPYFILE_EXCL);
    }
    if (mode === 'off') { if (fs.existsSync(config)) fs.unlinkSync(config); return { config: null, cookies }; }
    fs.writeFileSync(config, mode === 'firefox' ? firefox : withCookies(cookies));
    return { config, cookies };
}

// Reads a normal video's title with the chosen sign-in: proves the cookies load, downloads nothing.
export function testSignIn(mods) {
    const folder = toolsFolder(mods);
    const args = ['--ignore-config', '--config-locations', path.join(folder, 'yt-dlp.conf'), '--no-update',
        '--skip-download', '--no-playlist', '--print', 'title', '--socket-timeout', '15'];
    const quickjs = findImportTool(mods, 'qjs.exe');
    if (quickjs) args.push('--js-runtimes', 'quickjs:' + quickjs);
    args.push('--', 'https://www.youtube.com/watch?v=jNQXAC9IVRw');
    const downloader = findImportTool(mods, 'yt-dlp.exe');
    if (!downloader) return { ok: false, title: '', error: 'yt-dlp is missing.' };
    const result = spawnSync(downloader, args, { encoding: 'utf8', timeout: 120000, windowsHide: true });
    const error = ((result.stderr || '').split(/\r?\n/).filter(line => line.startsWith('ERROR:')).pop() || '').slice(0, 200);
    return { ok: result.status === 0 && !error, title: (result.stdout || '').trim(), error };
}

// Game Mixer's packet index was a file of 24 MB beside the add-on. Since 2.1 what it needs is built in, so the old one goes.
export function dropMixerIndex(mods) {
    for (const folder of [path.join(mods, 'ViceWaveData'), path.dirname(valuesFile(mods))])
        for (const name of ['custom-index.lsix', 'custom-index.dat']) fs.rmSync(path.join(folder, name), { force: true });
}

// ---- Local Files music folder ------------------------------------------------------------------------------------

function valuesFile(mods) {
    return path.join(mods, 'Kerosene', 'addons', 'local.pranav.spotify-radio', 'values.ini');
}

// One value of ViceWave.ini, every other line left as it is. Without a value: reads it.
export function iniValue(file, section, key, value) {
    const lines = fs.existsSync(file) ? fs.readFileSync(file, 'utf8').replace(/^\uFEFF/, '').split(/\r?\n/) : [];
    let now = '', last = -1;
    for (let i = 0; i < lines.length; ++i) {
        const head = /^\s*\[(.+)\]\s*$/.exec(lines[i]);
        if (head) { now = head[1].trim().toLowerCase(); if (now === section.toLowerCase()) last = i; continue; }
        if (now !== section.toLowerCase()) continue;
        if (lines[i].trim()) last = i;
        const pair = /^\s*([^=;#]+?)\s*=\s*(.*?)\s*$/.exec(lines[i]);
        if (pair?.[1].toLowerCase() !== key.toLowerCase()) continue;
        if (value === undefined) return pair[2];
        lines[i] = key + '=' + value;
        last = -2;
        break;
    }
    if (value === undefined) return '';
    if (last === -1) lines.push('[' + section + ']', key + '=' + value);
    else if (last >= 0) lines.splice(last + 1, 0, key + '=' + value);
    const staged = file + '.installing';
    fs.writeFileSync(staged, lines.join('\r\n').replace(/(\r\n)*$/, '\r\n'));
    fs.renameSync(staged, file);
    return value;
}

export function musicFolder(mods, edition = 'kerosene') {
    if (edition !== 'kerosene') {
        const own = iniValue(path.join(mods, 'ViceWave.ini'), 'MusicLibrary', 'MusicFolder');
        if (own) return own;
    }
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
export function setMusicFolder(mods, folder, edition = 'kerosene') {
    const typed = folder.trim().replace(/^"([^"]+)"$/, '$1');
    if (!path.isAbsolute(typed)) return null;   // a whole path only, never one relative to wherever setup runs
    const full = path.resolve(typed);
    fs.mkdirSync(full, { recursive: true });
    if (edition !== 'kerosene') {      // ViceWave fills in the rest with its defaults
        iniValue(path.join(mods, 'ViceWave.ini'), 'MusicLibrary', 'MusicFolder', full);
        return full;
    }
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
