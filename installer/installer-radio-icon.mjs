import fs from 'node:fs';
import path from 'node:path';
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
        if (texture.length === 32768) return { table, i, start, end, size, texture };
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

export function radioIconMatches(file) {
    const fd = fs.openSync(file, 'r');
    try { return findLogo(fd).texture.equals(fs.readFileSync(logo)); }
    finally { fs.closeSync(fd); }
}

export function installRadioIcon(game) {
    const archive = path.join(game, 'data', 'ttdb', 'ui', 'ttdb_ui.ttpf');
    if (!fs.lstatSync(archive).isFile() || path.relative(archive, fs.realpathSync(archive)) !== '')
        throw new Error('The radio texture archive must be a regular file.');
    const staging = archive + '.spotify-radio.installing';
    const backup = archive + '.spotify-radio-v08-vicewave.previous';
    const replacement = fs.readFileSync(logo);
    if (replacement.length !== 32768) throw new Error('The installer logo is incomplete.');
    let staged = false;
    try {
        const source = fs.openSync(archive, 'r');
        try {
            const { table, i, start, end, size, texture } = findLogo(source);
            if (texture.equals(replacement)) return null;
            if (fs.existsSync(backup)) throw new Error('Move the existing radio icon rollback file before updating again.');
            const compressed = deflateSync(replacement, { level: 9 });
            const packed = Buffer.alloc(Math.ceil(compressed.length / 256) * 256);
            compressed.copy(packed);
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
        if (!radioIconMatches(staging)) throw new Error('The staged radio icon failed readback.');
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
