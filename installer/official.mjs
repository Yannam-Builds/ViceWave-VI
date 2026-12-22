// ViceHook and Kerosene from their own GitHub releases, and nowhere else: the newest one, checked against the SHA-256
// GitHub lists for it. When GitHub can't be asked, the version ViceWave was tested with, whose SHA-256 is below.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { pipeline } from 'node:stream/promises';
import { fileURLToPath } from 'node:url';

export const needed = { vicehook: '0.29.2', kerosene: '0.14.5-alpha' };
const repos = { vicehook: '0x000NULL/vicehook', kerosene: 'ACDevkit/Kerosene' };
const fileName = {
    vicehook: version => 'ViceHook-' + version + '-windows-x64.zip',
    loader: version => 'ViceHook-loader-' + version + '-x64.zip',
    larp: version => 'Kerosene-' + version + '-larp.zip',
    'victory-darner': version => 'Kerosene-' + version + '-victory-darner.zip',
};
const tested = {
    vicehook: 'b259d1b9e0b840665075d0ab5bfd0a53a9cb8e09b28ffa24d266009676b8dd56',
    loader: '7e34e53047e9b10548a04ed6bd7e41703572ba1be6b72ec93abf4ab92b4474c2',
    larp: '499cdbd3e5a0d3d32eba5689a3531c4bdc996dbf641d42320f0de3c4d23463ea',
    'victory-darner': 'ce689909c35354b866cee9a7a6c0a6d971aae7e514cb49cc9e73d9bf37ecb961',
};
const projectOf = part => part === 'vicehook' || part === 'loader' ? 'vicehook' : 'kerosene';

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
    const version = /^v?(\d+\.\d+\.\d+(?:-[0-9a-z.]+)?)$/i.exec(release?.tag_name ?? '')?.[1];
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
        url: 'https://github.com/' + repos[project] + '/releases/download/v' + version + '/' + fileName[part](version) };
}

// Downloads, checks and unpacks it into a folder of its own, hands that to `use`, and deletes it after.
export async function withPackage(part, use, get = fetch) {
    const from = await source(part, get);
    const work = fs.mkdtempSync(path.join(os.tmpdir(), 'ViceWave-setup-'));
    try {
        const zip = path.join(work, 'package.zip'), unpacked = path.join(work, 'package');
        const response = await get(from.url, { signal: AbortSignal.timeout(300000) });
        if (!response.ok || !response.body) throw new Error('The download returned HTTP ' + response.status + ': ' + from.url);
        await pipeline(response.body, fs.createWriteStream(zip, { flags: 'wx' }));
        if (createHash('sha256').update(fs.readFileSync(zip)).digest('hex') !== from.sha256)
            throw new Error('The download failed its SHA-256 check, so nothing was installed: ' + from.url);
        unpack(zip, unpacked);
        return await use(unpacked, from.version);
    } finally { fs.rmSync(work, { recursive: true, force: true }); }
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

// The newest ViceHook.dll into `mods`. program: the folder of a larp.exe that needs ViceHook's small loader beside it.
export async function installViceHook(mods, program = null, get = fetch) {
    const backup = backupFolder(mods);
    const version = await withPackage('vicehook', (folder, version) => {
        const dll = path.join(folder, 'bin', 'ViceHook.dll');
        if (!viceHookDetails(dll)?.official) throw new Error('The ViceHook release did not hold ViceHook.dll.');
        replaceFile(dll, path.join(mods, 'ViceHook.dll'), backup);
        return version;
    }, get);
    const loader = program && path.join(program, 'xinput1_4.dll');
    if (loader && !fs.existsSync(loader))
        await withPackage('loader', folder => replaceFile(path.join(folder, 'xinput1_4.dll'), loader, backup), get);
    return { version, backup: fs.existsSync(backup) ? backup : null };
}
