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
function movePhysical(descriptor, to) {
    if (!Number.isSafeInteger(to) || to < 0 || to % 256 || BigInt(to / 256) > offsetMask)
        throw new Error('Radio texture archive offset out of bounds.');
    return (descriptor & ~offsetMask) | BigInt(to / 256);
}

function openArchive(fd) {
    const header = read(fd, 24, 0);
    const count = header.readUInt32LE(4) - 1;
    if (header.toString('ascii', 0, 4) !== 'RDS5' || count < 2 || count > 100000)
        throw new Error('Unsupported radio texture archive.');
    const table = read(fd, count * 8, 24);
    const metadata = Math.ceil((24 + table.length) / 256) * 256;
    const dictionary = read(fd, 16, metadata);
    const textures = dictionary.readUInt32LE(8);
    if (dictionary.toString('ascii', 0, 4) !== 'ETPF' || textures < 1 || textures > 100000)
        throw new Error('Unsupported radio texture dictionary.');
    const records = read(fd, textures * 24, metadata + 16);
    const size = fs.fstatSync(fd).size;
    if (physical(table.readBigUInt64LE((count - 1) * 8)) !== size) throw new Error('Unexpected archive length.');
    const record = hash => {
        for (let i = 0; i < textures; i++)
            if (records.readBigUInt64LE(textures * 16 + i * 8) === hash) return [0, 4, 8].map(at => records.readUInt32LE(i * 16 + at));
        return null;
    };
    return { table, count, size, record, floor: metadata + 16 + records.length };
}

// The piece of the file that holds this part of the textures' memory.
function slotAt(fd, { table, count, size, floor }, offset, bytes) {
    for (let i = 0; i < count - 1; i++) {
        const current = table.readBigUInt64LE(i * 8), next = table.readBigUInt64LE((i + 1) * 8);
        if (virtual(current) !== offset || virtual(next) !== offset + bytes) continue;
        const start = physical(current), end = physical(next);
        const length = end - start - Number(current >> 52n);
        if (Number((current >> 26n) & 15n) !== 8 || start < floor || end > size || length <= 0 || length > 65536) return null;
        const texture = inflateSync(read(fd, length, start), { maxOutputLength: bytes });
        return texture.length === bytes ? { i, start, end, texture, stored: length } : null;
    }
    return null;
}

function findLogo(fd) {
    const archive = openArchive(fd), record = archive.record(stationHash);
    if (record && (record[0] !== 0x103fc0ff || record[1] !== 0x01200238))
        throw new Error('WKTT does not have the expected 256 × 256 BC1 layout.');
    const slot = record && slotAt(fd, archive, (record[2] & 0x1fffff) * 4096, 32768);
    if (!slot) throw new Error('This game archive has no supported WKTT logo slot.');
    return { table: archive.table, size: archive.size, ...slot };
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

// Both setup front ends accept game/bin/game_scarlett_master.exe. The data tree may sit beside bin.
export function archivePath(game) {
    const at = root => path.join(root, 'data', 'ttdb', 'ui', 'ttdb_ui.ttpf');
    const direct = at(game);
    if (!fs.existsSync(direct) && path.basename(game).toLowerCase() === 'bin') {
        const parent = at(path.dirname(game));
        if (fs.existsSync(parent)) return parent;
    }
    return direct;
}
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
export const hasOriginalIcon = game => [originalFile, spareFile].some(kept => fs.existsSync(kept(archivePath(game)))) || iconCopies(game).length > 0;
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
                table.writeBigUInt64LE(movePhysical(value, physical(value) + delta), j * 8);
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

// The 4 x 4 blocks of a square picture, row by row.
function encodeBlocks(rgba, side) {
    const bc1 = Buffer.alloc(side * side / 2);
    for (let y = 0; y < side; y += 4) {
        for (let x = 0; x < side; x += 4) {
            const offset = (y / 4 * (side / 4) + x / 4) * 8;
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

// As WKTT's picture is kept: the blocks woven.
const weave = blocks => {
    const out = Buffer.alloc(32768);
    for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) blocks.copy(out, blockIndex(x, y) * 8, (y * 64 + x) * 8, (y * 64 + x + 1) * 8);
    return out;
};
export function encodeIcon(rgba) {
    if (rgba.length !== 256 * 256 * 4) throw new Error('Expected 256 × 256 RGBA pixels.');
    return weave(encodeBlocks(rgba, 256));
}

// ---- the station's own picture ------------------------------------------------------------------------------------------

// Since 2.1 ViceWave has a station of its own and WKTT keeps its logo. The station shows a test picture of four stripes that the
// game never uses, 256 x 256 with one mip, in two pieces. ViceHook or VISE puts the logo there in memory; where neither can, the
// game draws what is in its file, so setup writes the logo there too.
const spareHash = 0xddc56a09b8ed7c0en;
const sparePieces = [8192, 32768];
const spareFile = archive => archive + '.vicewave-original-station';   // the two pieces as they were, 512 bytes
const spareLayout = new URL('./assets/spare-layout.bin', import.meta.url);

function findSpare(fd) {
    const archive = openArchive(fd), record = archive.record(spareHash);
    if (!record || record[0] !== 0x103fc0ff || record[1] !== 0x02200239) throw new Error('This game file has no picture to spare for the station.');
    const at = (record[2] & 0x1fffff) * 4096;
    const slots = [slotAt(fd, archive, at, sparePieces[0]), slotAt(fd, archive, at + sparePieces[0], sparePieces[1])];
    if (slots.includes(null) || slots[1].i !== slots[0].i + 1) throw new Error('This game file has no picture to spare for the station.');
    return { archive, slots, raw: slots.map(slot => read(fd, slot.end - slot.start, slot.start)) };
}

// Packed without making it smaller, so the pieces always take the same room: ViceWave looks for them there (station_icon.cpp).
function store(bytes) {
    const head = Buffer.from([0x78, 0x01, 0x01, 0, 0, 0, 0]);
    head.writeUInt16LE(bytes.length, 3);
    head.writeUInt16LE(~bytes.length & 0xffff, 5);
    return Buffer.concat([head, bytes, deflateSync(bytes).subarray(-4)]);
}

// The picture (as encodeIcon makes it) and the same at half the size, in the order the test picture has.
export function stationPieces(icon) {
    const blocks = Buffer.alloc(32768), half = Buffer.alloc(128 * 128 * 4), rgba = Buffer.alloc(256 * 256 * 4);
    for (let by = 0; by < 64; by++) for (let bx = 0; bx < 64; bx++) {
        const from = blockIndex(bx, by) * 8;
        icon.copy(blocks, (by * 64 + bx) * 8, from, from + 8);
        const c0 = icon.readUInt16LE(from), c1 = icon.readUInt16LE(from + 2), picks = icon.readUInt32LE(from + 4);
        const a = unpack565(c0), b = unpack565(c1);
        const palette = c0 > c1 ? [a, b, a.map((v, k) => (2 * v + b[k]) / 3), a.map((v, k) => (v + 2 * b[k]) / 3)] : [a, b, a.map((v, k) => (v + b[k]) / 2), null];
        for (let i = 0; i < 16; i++) {
            const color = palette[picks >>> 2 * i & 3];
            if (color) rgba.set([...color.map(Math.round), 255], ((by * 4 + (i >> 2)) * 256 + bx * 4 + (i & 3)) * 4);
        }
    }
    for (let y = 0; y < 128; y++) for (let x = 0; x < 128; x++) {
        // Clear pixels have no color of their own: only the solid ones count.
        const at = [0, 4, 1024, 1028].map(d => (y * 512 + x * 2) * 4 + d).filter(i => rgba[i + 3]);
        if (at.length < 2) continue;
        for (let k = 0; k < 3; k++) half[(y * 128 + x) * 4 + k] = Math.floor((at.reduce((sum, i) => sum + rgba[i + k], 0) + (at.length >> 1)) / at.length);
        half[(y * 128 + x) * 4 + 3] = 255;
    }
    const all = Buffer.concat([blocks, encodeBlocks(half, 128)]), layout = fs.readFileSync(spareLayout), out = Buffer.alloc(all.length);
    for (let i = 0; i < layout.length / 2; i++) all.copy(out, i * 8, layout.readUInt16LE(i * 2) * 8, layout.readUInt16LE(i * 2) * 8 + 8);
    return [out.subarray(0, sparePieces[0]), out.subarray(sparePieces[0])];
}

// A successful swap registration does not establish that the game ever used it.
export function stationPictureStatus(game) {
    const file = archivePath(game);
    if (!fs.existsSync(file)) return 'texture archive missing';
    const fd = fs.openSync(file, 'r');
    try {
        const { slots, raw } = findSpare(fd);
        if (raw.every(bytes => bytes.length === 256))
            return 'compact slot (normally test stripes). If visible, run Update Station Artwork and restart.';
        if (slots.every((slot, n) => slot.stored === sparePieces[n] + 11))
            return 'both setup-sized pieces present';
        return 'unrecognized station artwork layout';
    } finally { fs.closeSync(fd); }
}

export function stationPicture(game) {
    const fd = fs.openSync(archivePath(game), 'r');
    try { return findSpare(fd).slots.map(slot => slot.texture); }
    finally { fs.closeSync(fd); }
}

// next: [{ packed, stored }] for the two pieces. The rest of the file moves with them.
function writeSpare(file, next, textures) {
    if (!fs.lstatSync(file).isFile() || path.relative(file, fs.realpathSync(file)) !== '')
        throw new Error('The radio texture archive must be a regular file.');
    const staging = file + '.spotify-radio.installing', old = file + '.vicewave-old';
    let staged = false;
    try {
        if (fs.existsSync(old)) throw new Error('An earlier station backup still exists: ' + old);
        const source = fs.openSync(file, 'r');
        try {
            const { archive: { table, size }, slots } = findSpare(source);
            const [first, last] = slots, start = first.start, end = last.end;
            const packed = Buffer.concat(next.map(piece => piece.packed));
            next.forEach(({ packed, stored }, n) => {
                const at = slots[n].i * 8;
                table.writeBigUInt64LE(BigInt(packed.length - stored) << 52n | (table.readBigUInt64LE(at) & ((1n << 52n) - 1n)), at);
            });
            const move = (j, to) => table.writeBigUInt64LE(movePhysical(table.readBigUInt64LE(j * 8), to), j * 8);
            const delta = packed.length - (end - start);
            for (let j = last.i + 1; j < table.length / 8; j++) move(j, physical(table.readBigUInt64LE(j * 8)) + delta);
            move(last.i, start + next[0].packed.length);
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
        const verify = path => {
            const check = fs.openSync(path, 'r');
            try {
                findLogo(check);
                if (findSpare(check).slots.some((slot, n) => !slot.texture.equals(textures[n])))
                    throw new Error('Station icon readback failed. Close the game and retry Update Station Artwork.');
            } finally { fs.closeSync(check); }
        };
        verify(staging);
        fs.renameSync(file, old);
        try {
            fs.renameSync(staging, file);
            try { verify(file); }
            catch (error) { fs.renameSync(file, staging); throw error; }
        } catch (error) {
            if (!fs.existsSync(file)) fs.renameSync(old, file);
            throw error;
        }
        fs.rmSync(old, { force: true });
    } finally {
        if (staged && fs.existsSync(staging)) fs.unlinkSync(staging);
    }
}

// The logo into the test picture. What was there is kept first. False: it is there already.
export function placeStationPicture(game, icon = fs.readFileSync(logo)) {
    if (!Buffer.isBuffer(icon) || icon.length !== 32768) throw new Error('The icon must be a 256 × 256 BC1 texture.');
    const file = archivePath(game), textures = stationPieces(icon);
    const fd = fs.openSync(file, 'r');
    let now;
    try { now = findSpare(fd); } finally { fs.closeSync(fd); }
    if (now.slots.every((slot, n) => slot.texture.equals(textures[n]))) return false;
    if (now.raw.every(bytes => bytes.length === 256)) fs.writeFileSync(spareFile(file), Buffer.concat(now.raw));
    else if (!fs.existsSync(spareFile(file))) throw new Error('Another mod uses the station\'s picture.');
    writeSpare(file, textures.map(texture => {
        const stored = store(texture), packed = Buffer.alloc(Math.ceil(stored.length / 256) * 256);
        stored.copy(packed);
        return { packed, stored: stored.length };
    }), textures);
    return true;
}

export function restoreStationPicture(game) {
    const file = archivePath(game), kept = spareFile(file);
    if (!fs.existsSync(kept) || !fs.existsSync(file)) return false;
    const raw = fs.readFileSync(kept);
    if (raw.length !== 512) throw new Error('The kept station picture is damaged.');
    const pieces = [raw.subarray(0, 256), raw.subarray(256)].map((packed, n) => {
        const inflate = inflateSync(packed, { maxOutputLength: sparePieces[n], info: true });
        return { packed, stored: inflate.engine.bytesWritten, texture: inflate.buffer };
    });
    const fd = fs.openSync(file, 'r');
    let now;
    try { now = findSpare(fd); } finally { fs.closeSync(fd); }
    const back = now.slots.every((slot, n) => slot.texture.equals(pieces[n].texture));
    if (!back) writeSpare(file, pieces, pieces.map(piece => piece.texture));
    fs.rmSync(kept, { force: true });
    return !back;
}

// WKTT's own logo back where an older setup wrote over it, and ViceWave's where its own station shows it.
// wktt: 'own', 'restored', or 'missing' when no copy of the original is left.
export function placeIcons(game, icon) {
    const file = archivePath(game);
    let wktt = isStock(slotIn(file)) ? 'own' : 'missing';
    if (wktt === 'missing') {
        const replaced = restoreRadioIcon(game);
        if (isStock(slotIn(file))) wktt = 'restored';
        if (replaced && wktt === 'restored') fs.rmSync(replaced.backup, { force: true });
    }
    if (wktt !== 'missing') dropOriginalIcon(game);
    placeStationPicture(game, icon);
    return wktt;
}

export function loadCustomIcon(file) {
    const source = path.resolve(file);
    const extension = path.extname(source).toLowerCase();
    if (!['.png', '.bc1'].includes(extension) || !fs.statSync(source).isFile())
        throw new Error('Choose a PNG file.');
    if (extension === '.bc1') {
        if (fs.statSync(source).size !== 32768) throw new Error('BC1 files must be exactly 32768 bytes.');
        return fs.readFileSync(source);
    }
    // The rules ViceWave has for a logo (station_icon.cpp).
    const head = fs.readFileSync(source).subarray(0, 24);
    if (head.length < 24 || head.toString('hex', 0, 8) !== '89504e470d0a1a0a') throw new Error('The logo must be a PNG.');
    if (fs.statSync(source).size > 5 * 1024 * 1024) throw new Error('The logo must be 5 MB or smaller.');
    const width = head.readUInt32BE(16), height = head.readUInt32BE(20);
    if (width !== height || width < 256 || width > 2048) throw new Error('The logo must be square, 256 x 256 to 2048 x 2048 pixels. This one is ' + width + ' x ' + height + '.');
    const powershell = path.join(process.env.SystemRoot || 'C:/Windows', 'System32', 'WindowsPowerShell', 'v1.0', 'powershell.exe');
    const reader = fileURLToPath(new URL('./read-station-icon.ps1', import.meta.url));
    const result = spawnSync(powershell, ['-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
        '-File', reader, '-ImagePath', source], { windowsHide: true, timeout: 15000, maxBuffer: 1024 * 1024 });
    if (result.error || result.status !== 0 || result.stdout.length !== 256 * 256 * 4)
        throw new Error('Could not decode the station artwork. Choose another PNG.');
    return encodeIcon(result.stdout);
}
