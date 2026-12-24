import fs from 'node:fs';
import path from 'node:path';
import { randomUUID } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { inflateSync, deflateSync } from 'node:zlib';

const stationHash = 0x1f5a153c36033d58n;
const offsetMask = 0x3ffffffn;
const logo = new URL('./assets/SpotifyRadioLogo.bc1', import.meta.url);

function read(fd, length, position) {
    const bytes = Buffer.alloc(length);
    if (fs.readSync(fd, bytes, 0, length, position) !== length)
        throw new Error('Unexpected end of the radio texture archive.');
    return bytes;
}

const physical = descriptor => Number(descriptor & offsetMask) * 256;
const virtual = descriptor => Number((descriptor >> 30n) & 0x3fffffn) * 4096;

function findLogo(fd) {
    const header = read(fd, 24, 0);
    const count = header.readUInt32LE(4) - 1;
    if (header.toString('ascii', 0, 4) !== 'RDS5' || count < 2 || count > 100000)
        throw new Error('Unsupported radio texture archive.');
    const table = read(fd, count * 8, 24);
    const entry = index => table.readBigUInt64LE(index * 8);
    const metadata = Math.ceil((24 + table.length) / 256) * 256;
    const dictionary = read(fd, 16, metadata);
    const textures = dictionary.readUInt32LE(8);
    if (dictionary.toString('ascii', 0, 4) !== 'ETPF' || textures < 1 || textures > 100000)
        throw new Error('Unsupported radio texture dictionary.');
    const records = read(fd, textures * 24, metadata + 16);
    let offset = -1;
    for (let i = 0; i < textures; i++) {
        if (records.readBigUInt64LE(textures * 16 + i * 8) !== stationHash) continue;
        if (records.readUInt32LE(i * 16) !== 0x103fc0ff ||
            records.readUInt32LE(i * 16 + 4) !== 0x01200238)
            throw new Error('WKTT does not have the expected 256 × 256 BC1 layout.');
        offset = (records.readUInt32LE(i * 16 + 8) & 0x1fffff) * 4096;
        break;
    }
    const size = fs.fstatSync(fd).size;
    if (physical(entry(count - 1)) !== size) throw new Error('Unexpected archive length.');
    for (let i = 0; i < count - 1; i++) {
        const current = entry(i), next = entry(i + 1);
        if (virtual(current) !== offset || virtual(next) !== offset + 32768) continue;
        const start = physical(current), end = physical(next);
        const length = end - start - Number(current >> 52n);
        if (Number((current >> 26n) & 15n) !== 8 || start < metadata + 16 + records.length ||
            end > size || length <= 0 || length > 65536)
            break;
        const texture = inflateSync(read(fd, length, start), { maxOutputLength: 32768 });
        if (texture.length === 32768) return { table, i, start, end, size, texture, stored: length };
        break;
    }
    throw new Error('This game archive has no supported WKTT logo slot.');
}

function writeAll(fd, bytes, position) {
    let written = 0;
    while (written < bytes.length)
        written += fs.writeSync(fd, bytes, written, bytes.length - written, position + written);
}

function copyRange(source, destination, begin, end, output) {
    const buffer = Buffer.alloc(4 * 1024 * 1024);
    while (begin < end) {
        const count = Math.min(buffer.length, end - begin);
        if (fs.readSync(source, buffer, 0, count, begin) !== count)
            throw new Error('The radio texture archive changed during installation.');
        writeAll(destination, buffer.subarray(0, count), output);
        begin += count;
        output += count;
    }
}

function radioIcon(file) {
    const fd = fs.openSync(file, 'r');
    try { return findLogo(fd).texture; }
    finally { fs.closeSync(fd); }
}

export function radioIconMatches(file, expected = fs.readFileSync(logo)) {
    return radioIcon(file).equals(expected);
}

const archivePath = game => path.join(game, 'data', 'ttdb', 'ui', 'ttdb_ui.ttpf');
const originalIconBackup = archive => archive + '.spotify-radio-v08-vicewave.previous';
const backupForEdit = archive => {
    const original = originalIconBackup(archive);
    return fs.existsSync(original) ? archive + '.vicewave-icon-' + randomUUID() + '.previous' : original;
};

// The game's own icon as it is stored in build 1.0.2.1, so the file can be put back exactly as it was.
export const stockSlot = { start: 104080640, stored: 5850, room: 6912 };
const isStock = slot => slot.start === stockSlot.start && slot.stored === stockSlot.stored && slot.end - slot.start === stockSlot.room;
const slotIn = file => {
    const fd = fs.openSync(file, 'r');
    try { const slot = findLogo(fd); return { ...slot, raw: read(fd, slot.end - slot.start, slot.start) }; }
    finally { fs.closeSync(fd); }
};

// The copies of the whole archive (845 MB each) that setup made. The first one can hold the original icon.
export function iconCopies(game) {
    const archive = archivePath(game), name = path.basename(archive);
    let names = [];
    try { names = fs.readdirSync(path.dirname(archive)); } catch {}
    return names.filter(file => file === name + '.spotify-radio-v08-vicewave.previous' || file.startsWith(name + '.vicewave-icon-') && file.endsWith('.previous'))
        .map(file => path.join(path.dirname(archive), file));
}
const originalFile = archive => archive + '.vicewave-original-icon';
// The original icon: from the small file setup keeps, or any copy that still has it (ViceWave's own, or an older Spotify Radio's).
function stockCopy(game) {
    const archive = archivePath(game);
    try {
        const raw = fs.readFileSync(originalFile(archive));
        const texture = raw.length === stockSlot.room && inflateSync(raw.subarray(0, stockSlot.stored), { maxOutputLength: 32768 });
        if (texture?.length === 32768) return { raw, texture, stored: stockSlot.stored };
    } catch {}
    for (const file of [...iconCopies(game), archive + '.spotify-radio-original', archive + '.spotify-radio-v08.previous']) {
        try { const slot = slotIn(file); if (isStock(slot)) return slot; } catch {}
    }
    return null;
}
export function dropIconCopies(game) { for (const file of iconCopies(game)) fs.rmSync(file, { force: true }); }

// Keeps the game's own icon in a file of 7 KB, so no copy of the 845 MB archive is needed. False: it isn't there to keep.
export function keepOriginalIcon(game) {
    const archive = archivePath(game);
    let slot = null;
    try { slot = slotIn(archive); } catch {}
    const original = slot && isStock(slot) ? slot : stockCopy(game);
    if (!original) return false;
    fs.writeFileSync(originalFile(archive), original.raw);
    return stockCopy(game) !== null;
}
export const hasOriginalIcon = game => fs.existsSync(originalFile(archivePath(game))) || iconCopies(game).length > 0;
export function dropOriginalIcon(game) { dropIconCopies(game); fs.rmSync(originalFile(archivePath(game)), { force: true }); }

export function installRadioIcon(game, replacement = fs.readFileSync(logo)) {
    const archive = archivePath(game);
    return replaceRadioIcon(archive, backupForEdit(archive), replacement);
}

export function restoreRadioIcon(game) {
    const archive = archivePath(game);
    const original = originalIconBackup(archive), stock = stockCopy(game);
    if (!stock && !fs.existsSync(original)) return null;
    return replaceRadioIcon(archive, backupForEdit(archive), stock ? stock.texture : radioIcon(original), stock);
}

// stored: a slot whose bytes go in as they are, so the file ends up the same as the one they came from.
function replaceRadioIcon(archive, backup, replacement, stored = null) {
    if (!fs.lstatSync(archive).isFile() || path.relative(archive, fs.realpathSync(archive)) !== '')
        throw new Error('The radio texture archive must be a regular file.');
    const staging = archive + '.spotify-radio.installing';
    if (!Buffer.isBuffer(replacement) || replacement.length !== 32768)
        throw new Error('The icon must be a 256 × 256 BC1 texture.');
    let staged = false;
    try {
        const source = fs.openSync(archive, 'r');
        try {
            const { table, i, start, end, size, texture } = findLogo(source);
            if (texture.equals(replacement) && (!stored || stored.raw.length === end - start)) return null;
            const compressed = stored ? stored.raw.subarray(0, stored.stored) : deflateSync(replacement, { level: 9 });
            const packed = stored ? stored.raw : Buffer.alloc(Math.ceil(compressed.length / 256) * 256);
            if (!stored) compressed.copy(packed);
            const delta = packed.length - (end - start);
            const descriptor = table.readBigUInt64LE(i * 8);
            table.writeBigUInt64LE(BigInt(packed.length - compressed.length) << 52n |
                (descriptor & ((1n << 52n) - 1n)), i * 8);
            for (let j = i + 1; j < table.length / 8; j++) {
                const value = table.readBigUInt64LE(j * 8);
                table.writeBigUInt64LE((value & ~offsetMask) | BigInt((physical(value) + delta) / 256), j * 8);
            }
            const destination = fs.openSync(staging, 'wx');
            staged = true;
            try {
                copyRange(source, destination, 0, start, 0);
                writeAll(destination, table, 24);
                writeAll(destination, packed, start);
                copyRange(source, destination, end, size, start + packed.length);
                fs.fsyncSync(destination);
            } finally { fs.closeSync(destination); }
        } finally { fs.closeSync(source); }
        if (!radioIconMatches(staging, replacement)) throw new Error('The staged radio icon failed readback.');
        fs.renameSync(archive, backup);
        try { fs.renameSync(staging, archive); }
        catch (error) {
            fs.renameSync(backup, archive);
            throw error;
        }
        return { archive, backup };
    } finally {
        if (staged && fs.existsSync(staging)) fs.unlinkSync(staging);
    }
}

const rgb565 = (r, g, b) => ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
const unpack565 = color => [
    Math.round(((color >> 11) & 31) * 255 / 31),
    Math.round(((color >> 5) & 63) * 255 / 63),
    Math.round((color & 31) * 255 / 31),
];

// Where a 4 x 4 block sits in the game's texture: 4 KB tiles of 32 x 16 blocks, their bits woven, the tiles in rows.
export const blockIndex = (x, y) => {
    const bit = (v, from, to) => ((v >> from) & 1) << to;
    return bit(x, 0, 0) | bit(y, 0, 1) | bit(y, 1, 2) | bit(x, 1, 3) | bit(x, 2, 4) | bit(y, 2, 5) | bit(x, 3, 6) | bit(y, 3, 7) |
        bit(x, 4, 8) | bit(x, 5, 9) | bit(y, 4, 10) | bit(y, 5, 11);
};

export function encodeIcon(rgba) {
    const side = 256;
    if (rgba.length !== side * side * 4) throw new Error('Expected 256 × 256 RGBA pixels.');
    const bc1 = Buffer.alloc(side * side / 2);
    for (let y = 0; y < side; y += 4) {
        for (let x = 0; x < side; x += 4) {
            const offset = blockIndex(x / 4, y / 4) * 8;
            let darkest = Infinity, brightest = -Infinity, low = 0, high = 0, alpha = false;
            const pixels = [];
            for (let row = 0; row < 4; row++) {
                for (let col = 0; col < 4; col++) {
                    const i = ((y + row) * side + x + col) * 4;
                    const r = rgba[i], g = rgba[i + 1], b = rgba[i + 2], a = rgba[i + 3];
                    pixels.push([r, g, b, a]);
                    if (a < 128) { alpha = true; continue; }
                    const light = 2 * r + 4 * g + b;
                    if (light < darkest) { darkest = light; low = rgb565(r, g, b); }
                    if (light > brightest) { brightest = light; high = rgb565(r, g, b); }
                }
            }
            const c0 = alpha ? Math.min(low, high) : Math.max(low, high);
            const c1 = alpha ? Math.max(low, high) : Math.min(low, high);
            const first = unpack565(c0), second = unpack565(c1);
            const blend = weight => first.map((value, i) => value * weight + second[i] * (1 - weight));
            const palette = c0 > c1 ? [first, second, blend(2 / 3), blend(1 / 3)] : [first, second, blend(0.5)];
            let indices = 0;
            pixels.forEach(([r, g, b, a], i) => {
                let index = 3;
                if (a >= 128) {
                    let distance = Infinity;
                    palette.forEach(([pr, pg, pb], p) => {
                        const error = (r - pr) ** 2 + (g - pg) ** 2 + (b - pb) ** 2;
                        if (error < distance) { distance = error; index = p; }
                    });
                }
                indices |= index << (2 * i);
            });
            bc1.writeUInt16LE(c0, offset);
            bc1.writeUInt16LE(c1, offset + 2);
            bc1.writeUInt32LE(indices >>> 0, offset + 4);
        }
    }
    return bc1;
}

export function loadCustomIcon(file) {
    const source = path.resolve(file);
    const extension = path.extname(source).toLowerCase();
    if (!['.png', '.jpg', '.jpeg', '.bc1'].includes(extension) || !fs.statSync(source).isFile())
        throw new Error('Choose a local PNG, JPEG or BC1 file.');
    if (extension === '.bc1') {
        if (fs.statSync(source).size !== 32768) throw new Error('BC1 files must be exactly 32768 bytes.');
        return fs.readFileSync(source);
    }
    if (fs.statSync(source).size > 16 * 1024 * 1024) throw new Error('Station artwork must be at most 16 MiB.');
    const powershell = path.join(process.env.SystemRoot || 'C:/Windows', 'System32', 'WindowsPowerShell', 'v1.0', 'powershell.exe');
    const reader = fileURLToPath(new URL('./read-station-icon.ps1', import.meta.url));
    const result = spawnSync(powershell, ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
        '-File', reader, '-ImagePath', source], { windowsHide: true, timeout: 15000, maxBuffer: 1024 * 1024 });
    if (result.error || result.status !== 0 || result.stdout.length !== 256 * 256 * 4)
        throw new Error('Could not decode the station artwork. Choose a valid PNG or JPEG up to 8192 pixels per side.');
    return encodeIcon(result.stdout);
}
