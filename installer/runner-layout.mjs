import fs from 'node:fs';
import path from 'node:path';

export function validPe64(file, dll = true) {
    if (!file) return false;
    try {
        const fd = fs.openSync(file, 'r');
        try {
            const mz = Buffer.alloc(64), pe = Buffer.alloc(26);
            return fs.fstatSync(fd).size >= 128 && fs.readSync(fd, mz, 0, mz.length, 0) === mz.length &&
                mz.readUInt16LE(0) === 0x5a4d && fs.readSync(fd, pe, 0, pe.length, mz.readUInt32LE(60)) === pe.length &&
                pe.readUInt32LE(0) === 0x4550 && pe.readUInt16LE(4) === 0x8664 &&
                Boolean(pe.readUInt16LE(22) & 0x2000) === dll;
        } finally { fs.closeSync(fd); }
    } catch { return false; }
}

export function hasVise(root) {
    return ['vise_core.dll', 'vise.ini', 'vise-bundle.json'].some(name => fs.existsSync(path.join(root, name)));
}

export function isViseFolder(dir) {
    return path.basename(dir).toLowerCase() === 'plugins' && hasVise(path.dirname(dir));
}

export function isSuspectEngine(dir) {
    return ['suspect-native.exe', 'suspect-classic.exe'].some(name => fs.existsSync(path.join(dir, name)));
}

// The names imported by ViceWaveVISE.asi in the 2.2 payload.
const viceWaveImports = 'nativePush64 nativeCall nativeExists keyboardHandlerRegister keyboardHandlerUnregister blockGameInput scriptWait drawRect drawText createTexture drawImage showNotification spawnObject getGameVersion scriptUnregister logLine getGameBase scriptRegister nativeInit'.split(' ');

function hasBridgeExports(file) {
    if (!validPe64(file)) return false;
    try {
        const bytes = fs.readFileSync(file);
        const pe = bytes.readUInt32LE(60);
        const optional = pe + 24;
        const sections = optional + bytes.readUInt16LE(pe + 20);
        if (bytes.readUInt16LE(optional) !== 0x20b || sections < optional + 120) return false;
        const offset = (rva, size) => {
            for (let i = 0, at = sections; i < bytes.readUInt16LE(pe + 6); i++, at += 40) {
                const relative = rva - bytes.readUInt32LE(at + 12);
                const start = bytes.readUInt32LE(at + 20) + relative;
                if (relative >= 0 && relative + size <= bytes.readUInt32LE(at + 16) && start + size <= bytes.length)
                    return start;
            }
            throw new RangeError('Invalid PE export address');
        };
        const table = offset(bytes.readUInt32LE(optional + 112), 40);
        const count = bytes.readUInt32LE(table + 24);
        if (count < viceWaveImports.length) return false;
        const list = offset(bytes.readUInt32LE(table + 32), count * 4);
        const missing = new Set(viceWaveImports);
        for (let i = 0; i < count; i++) {
            const start = offset(bytes.readUInt32LE(list + i * 4), 1);
            const end = bytes.indexOf(0, start);
            if (end !== -1) missing.delete(bytes.toString('ascii', start, end));
            if (!missing.size) return true;
        }
    } catch { return false; }
    return false;
}

export function viceHookFor(dir) {
    if (path.basename(dir).toLowerCase() === 'plugins') {
        const root = path.dirname(dir);
        const folders = [root, path.join(root, 'compat'), dir];
        if (isSuspectEngine(root) && process.env.LOCALAPPDATA)
            folders.push(path.join(process.env.LOCALAPPDATA, 'Suspect', 'mods'));
        else if (['vodka.exe', 'vodka-continued.exe'].some(name => fs.existsSync(path.join(root, name))))
            folders.push(path.join(root, 'mods'));
        return folders.map(folder => path.join(folder, 'ViceHook.dll')).find(hasBridgeExports) ?? null;
    }
    const hook = path.join(dir, 'ViceHook.dll');
    return validPe64(hook) ? hook : null;
}

export function loaderIssue(root) {
    const loader = path.join(root, 'xinput1_4.dll');
    if (fs.existsSync(loader + '.off'))
        return 'xinput1_4.dll is disabled, so turn the loader back on in the selected runner before continuing.';
    if (validPe64(loader)) return null;
    if (hasVise(root))
        return 'The VISE loader xinput1_4.dll is missing or invalid, so repair VISE in the selected runner.';
    return 'The loader xinput1_4.dll is missing or invalid, so install or repair the loader in the selected runner.';
}

export function viseIssue(plugins) {
    const root = path.dirname(plugins);
    if (!validPe64(path.join(root, 'vise_core.dll')))
        return 'VISE needs vise_core.dll, so repair VISE in the selected runner.';
    return loaderIssue(root);
}

export function viseBridgeWarning(plugins) {
    return viceHookFor(plugins) ? null :
        'Setup could not verify ViceHook.dll for VISE. You can continue, but ViceWave may not load.';
}

export const protectedHook = 'VISE owns this ViceHook.dll, so use VISE setup to update its bridge.';
