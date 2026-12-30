import { hasVise, isViseFolder, loaderIssue, protectedHook, validPe64 } from './runner-layout.mjs';
// ViceHook, Kerosene and the YouTube tools from their own GitHub releases, and nowhere else: the newest one, checked against the SHA-256
// GitHub lists for it. When GitHub can't be asked, the version ViceWave was tested with, whose SHA-256 is below.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { pipeline } from 'node:stream/promises';
import { fileURLToPath } from 'node:url';

// What YouTube imports need, all in <build>\\ViceWaveTools. download and disk are in MB.
export const importTools = [
    { part: 'yt-dlp', name: 'yt-dlp', exe: 'yt-dlp.exe', download: 23, disk: 23 },
    { part: 'ffmpeg', name: 'FFmpeg', exe: 'ffmpeg.exe', download: 114, disk: 106 },
    { part: 'quickjs', name: 'QuickJS', exe: 'qjs.exe', download: 2, disk: 2 },
];
export const needed = { vicehook: '0.29.2', kerosene: '0.14.5-alpha', 'yt-dlp': '2026.12.12', ffmpeg: '9.1', quickjs: '0.18.0' };
const repos = { vicehook: '0x000NULL/vicehook', kerosene: 'ACDevkit/Kerosene', 'yt-dlp': 'yt-dlp/yt-dlp', ffmpeg: 'GyanD/codexffmpeg', quickjs: 'quickjs-ng/quickjs' };
const fileName = {
    vicehook: version => 'ViceHook-' + version + '-windows-x64.zip',
    loader: version => 'ViceHook-loader-' + version + '-x64.zip',
    larp: version => 'Kerosene-' + version + '-larp.zip',
    'victory-darner': version => 'Kerosene-' + version + '-victory-darner.zip',
    'yt-dlp': () => 'yt-dlp.exe',
    ffmpeg: version => 'ffmpeg-' + version + '-essentials_build.zip',
    quickjs: () => 'qjs-windows-x86_64.exe',
};
const tested = {
    vicehook: 'b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56',
    loader: '7e34e53047e9b10548a04ed6bd7e41703572ba1be6b72ec93abf4ab92b4474c2',
    larp: '499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea',
    'victory-darner': 'ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961',
    'yt-dlp': '4ecf269cf8d492df9a1e5c8b52658a2b531bb18cb7739045229707fa3d8c76b6',
    ffmpeg: 'b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd',
    quickjs: 'ff03398d74ea6e6bd3a8e58058f7003225abcac229d7d57775b7aaae812a49c7',
};
const projectOf = part => part === 'loader' ? 'vicehook' : part in repos ? part : 'kerosene';
const tagOf = (project, version) => (project === 'yt-dlp' || project === 'ffmpeg' ? '' : 'v') + version;

// Whether a script was started by itself. The real path counts: a build folder can be a link to another drive.
export function startedAs(moduleUrl) {
    try { return Boolean(process.argv[1]) && fs.realpathSync(process.argv[1]) === fs.realpathSync(fileURLToPath(moduleUrl)); }
    catch { return false; }
}

export function olderThan(version, than) {
    const parts = value => String(value).replace(/^v/i, '').split(/[.-]/).slice(0, 3).map(part => parseInt(part, 10) || 0);
    const a = parts(version), b = parts(than);
    for (let i = 0; i < 3; ++i) if (a[i] !== b[i]) return a[i] < b[i];
    return false;
}

// What a release says about itself: its version, and for each file its address and SHA-256. Null when it isn't usable.
export function readRelease(project, release) {
    const version = /^v?(\d+\.\d+(?:\.\d+){0,2}(?:-[0-9a-z.]+)?)$/i.exec(release?.tag_name ?? '')?.[1];
    if (!version || release.draft || release.prerelease) return null;
    const files = new Map();
    const from = 'https://github.com/' + repos[project] + '/releases/download/';
    for (const asset of Array.isArray(release.assets) ? release.assets : []) {
        const sha256 = /^sha256:([0-9a-f]{64})$/i.exec(asset?.digest ?? '')?.[1]?.toLowerCase();
        const url = String(asset?.browser_download_url ?? '');
        if (sha256 && url.toLowerCase().startsWith(from.toLowerCase()) && !/[?#\\]|\.\./.test(url)) files.set(asset.name, { url, sha256 });
    }
    return { version, files };
}

const asked = {};
export async function newest(project, get = fetch) {
    if (asked[project] !== undefined) return asked[project];
    asked[project] = null;
    try {
        const response = await get('https://api.github.com/repos/' + repos[project] + '/releases/latest',
            { headers: { Accept: 'application/vnd.github+json', 'User-Agent': 'ViceWaveSetup' }, signal: AbortSignal.timeout(8000) });
        if (response.ok) asked[project] = readRelease(project, await response.json());
    } catch {}
    return asked[project];
}
export const forget = () => { for (const key of Object.keys(asked)) delete asked[key]; };   // for the tests

// part: 'vicehook', 'loader', 'larp' or 'victory-darner'.
export async function source(part, get = fetch) {
    const project = projectOf(part);
    const release = await newest(project, get);
    const file = release && release.files.get(fileName[part](release.version));
    if (file && !olderThan(release.version, needed[project])) return { version: release.version, ...file };
    const version = needed[project];
    return { version, sha256: tested[part],
        url: 'https://github.com/' + repos[project] + '/releases/download/' + tagOf(project, version) + '/' + fileName[part](version) };
}

async function download(from, file, get) {
    const response = await get(from.url, { signal: AbortSignal.timeout(900000) });
    if (!response.ok || !response.body) throw new Error('The download returned HTTP ' + response.status + ': ' + from.url);
    await pipeline(response.body, fs.createWriteStream(file, { flags: 'wx' }));
    if (createHash('sha256').update(fs.readFileSync(file)).digest('hex') !== from.sha256)
        throw new Error('The download failed its SHA-256 check, so nothing was installed: ' + from.url);
}

// Downloads, checks and unpacks it into a folder of its own, hands that to `use`, and deletes it after.
export async function withPackage(part, use, get = fetch) {
    const from = await source(part, get);
    const work = fs.mkdtempSync(path.join(os.tmpdir(), 'ViceWave-setup-'));
    try {
        const zip = path.join(work, 'package.zip'), unpacked = path.join(work, 'package');
        await download(from, zip, get);
        unpack(zip, unpacked);
        return await use(unpacked, from.version);
    } finally { fs.rmSync(work, { recursive: true, force: true }); }
}

// ---- the YouTube tools ----

export const missingTools = folder => importTools.filter(tool => !fs.existsSync(path.join(folder, tool.exe)));

// MB to download, to keep, and to have free while it runs (the ZIP and what comes out of it are both there for a moment).
export function toolSpace(tools) {
    const sum = key => tools.reduce((all, tool) => all + tool[key], 0);
    return { download: sum('download'), disk: sum('disk'), free: sum('download') + sum('disk') + 20 };
}

// Whether there is a newer yt-dlp than the one in `folder`: YouTube changes often, and an old one stops working.
export async function newerDownloader(folder, get = fetch) {
    const has = viceHookDetails(path.join(folder, 'yt-dlp.exe'))?.version;
    const latest = (await newest('yt-dlp', get))?.version;
    return has && latest && olderThan(has, latest) ? latest : null;
}

export async function installTools(folder, tools, step = () => {}, get = fetch) {
    fs.mkdirSync(folder, { recursive: true });
    const { free } = toolSpace(tools);
    const disk = fs.statfsSync(folder), left = Math.floor(disk.bavail * disk.bsize / 1048576);
    if (left < free) throw new Error('Not enough space: this needs ' + free + ' MB free, and the drive has ' + left + ' MB.');
    const work = fs.mkdtempSync(path.join(folder, 'download-'));
    try {
        for (const tool of tools) {
            const from = await source(tool.part, get);
            step(tool, from.version);
            const got = path.join(work, tool.part), target = path.join(folder, tool.exe);
            await download(from, got, get);
            let exe = got;
            if (from.url.endsWith('.zip')) { exe = path.join(work, tool.exe); unpackOne(got, tool.exe, exe); fs.unlinkSync(got); }
            try { fs.renameSync(exe, target); }
            catch (error) {
                if (['EPERM', 'EBUSY', 'EACCES'].includes(error.code)) throw new Error(tool.exe + ' is in use. Close the game, then try again.');
                throw error;
            }
        }
    } finally { fs.rmSync(work, { recursive: true, force: true }); }
}

// One file out of a ZIP, wherever it is in there.
function unpackOne(zip, name, target) {
    if (process.platform !== 'win32') { fs.writeFileSync(target, execFileSync('unzip', ['-p', zip, '*/' + name], { maxBuffer: 1 << 29 })); return; }
    execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
        "$ErrorActionPreference = 'Stop'; Add-Type -AssemblyName System.IO.Compression.FileSystem; $zip = [IO.Compression.ZipFile]::OpenRead($env:VW_ZIP); " +
        "try { $entry = @($zip.Entries | Where-Object { $_.Name -eq $env:VW_NAME })[0]; if (-not $entry) { throw 'not in the ZIP' }; " +
        '[IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $env:VW_DEST) } finally { $zip.Dispose() }'],
        { env: { ...process.env, VW_ZIP: zip, VW_NAME: name, VW_DEST: target }, stdio: ['ignore', 'ignore', 'inherit'] });
}

function unpack(zip, folder) {
    if (process.platform !== 'win32') { execFileSync('unzip', ['-q', zip, '-d', folder]); return; }
    execFileSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command',
        'Expand-Archive -LiteralPath $env:VW_ZIP -DestinationPath $env:VW_DEST -ErrorAction Stop'],
        { env: { ...process.env, VW_ZIP: zip, VW_DEST: folder }, stdio: ['ignore', 'ignore', 'inherit'] });
}

// The version in a DLL's file details, and whether it is ViceHook itself (VISE has a ViceHook.dll of its own).
export function viceHookDetails(dll) {
    let bytes;
    try { bytes = fs.readFileSync(dll); } catch { return null; }
    const value = key => {
        const name = Buffer.from(key + '\0', 'utf16le');
        let at = bytes.lastIndexOf(name);
        if (at < 0) return '';
        at += name.length;
        while (at + 1 < bytes.length && bytes.readUInt16LE(at) === 0) at += 2;
        let text = '';
        for (; at + 1 < bytes.length && text.length < 200; at += 2) {
            const c = bytes.readUInt16LE(at);
            if (!c) break;
            text += String.fromCharCode(c);
        }
        return text;
    };
    const version = /^\d+\.\d+\.\d+/.exec(value('FileVersion'))?.[0] ?? '';
    return { version, official: Boolean(version) && /^ViceHook\b/.test(value('FileDescription')) };
}

// Puts `source` in place of `target`; what was there goes to the backup folder first.
export function replaceFile(from, target, backup) {
    const staged = target + '.installing';
    fs.mkdirSync(path.dirname(target), { recursive: true });
    fs.copyFileSync(from, staged);
    try {
        if (fs.existsSync(target)) {
            const old = fs.lstatSync(target);
            if (!old.isFile()) throw new Error('This is a link, not a file, so setup leaves it alone: ' + target);
            const kept = path.join(backup, path.basename(target));
            fs.mkdirSync(backup, { recursive: true });
            if (!fs.existsSync(kept)) fs.copyFileSync(target, kept);
        }
        fs.renameSync(staged, target);
    } catch (error) {
        if (error.code === 'EPERM' || error.code === 'EBUSY' || error.code === 'EACCES')
            throw new Error(path.basename(target) + ' is in use. Close the game, then run setup again.');
        throw error;
    } finally { if (fs.existsSync(staged)) fs.unlinkSync(staged); }
}

export function backupFolder(mods) {
    const stamp = new Date().toISOString().replace(/[-:]/g, '').replace('T', '-').slice(0, 15);
    return path.resolve(mods, '..', '_backup', 'vicewave-setup-' + stamp);
}

export async function ensureLoader(program, get = fetch, unpackPackage = withPackage) {
    if (!program) return;
    const loader = path.join(program, 'xinput1_4.dll');
    const issue = loaderIssue(program);
    if (!issue) return;
    if (fs.existsSync(loader) || fs.existsSync(loader + '.off') || hasVise(program)) throw new Error(issue);
    try {
        await unpackPackage('loader', folder => {
            const source = path.join(folder, 'xinput1_4.dll');
            if (!validPe64(source)) throw new Error(issue);
            fs.copyFileSync(source, loader, fs.constants.COPYFILE_EXCL);
        }, get);
    } catch (error) {
        throw new Error(issue, { cause: error });
    }
    const after = loaderIssue(program);
    if (after) throw new Error(after);
}

export async function installViceHook(mods, program = null, get = fetch) {
    if (isViseFolder(mods) || hasVise(mods)) throw new Error(protectedHook);
    await ensureLoader(program, get);
    const backup = backupFolder(mods);
    const version = await withPackage('vicehook', (folder, version) => {
        const dll = path.join(folder, 'bin', 'ViceHook.dll');
        if (!viceHookDetails(dll)?.official) throw new Error('The ViceHook release did not hold ViceHook.dll.');
        replaceFile(dll, path.join(mods, 'ViceHook.dll'), backup);
        return version;
    }, get);
    return { version, backup: fs.existsSync(backup) ? backup : null };
}
