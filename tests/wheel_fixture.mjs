import fs from 'node:fs';
import { pathToFileURL } from 'node:url';
import { deflateSync } from 'node:zlib';

// The smallest texture archive with a WKTT logo and the station's test picture in it that setup accepts; the last block is the
// game's own business.
export const stripes = [Buffer.alloc(8192, 5), Buffer.alloc(32768, 6)];
export function archiveWith(logo, rest) {
    const pad = bytes => Buffer.concat([bytes, Buffer.alloc((256 - bytes.length % 256) % 256)]);
    const pieces = [logo, ...stripes].map(bytes => { const packed = deflateSync(bytes); return { packed, block: pad(packed), bytes: bytes.length }; });
    const metadata = 256, directory = Buffer.alloc(256);
    directory.write('ETPF', 0, 'ascii');
    directory.writeUInt32LE(2, 8);
    [[0x103fc0ff, 0x01200238, 0], [0x103fc0ff, 0x02200239, 0x20400008]].forEach((record, i) => record.forEach((word, k) => directory.writeUInt32LE(word, 16 + i * 16 + k * 4)));
    directory.writeBigUInt64LE(0x1f5a153c36033d58n, 48);
    directory.writeBigUInt64LE(0xddc56a09b8ed7c0en, 56);
    const at = (physical, virtual, slack = 0) => BigInt(slack) << 52n | BigInt(virtual / 4096) << 30n | 8n << 26n | BigInt(physical / 256);
    const entries = [at(metadata, 4096 * 100)];
    let physical = metadata + directory.length, virtual = 0;
    for (const { packed, block, bytes } of pieces) { entries.push(at(physical, virtual, block.length - packed.length)); physical += block.length; virtual += bytes; }
    const tail = pad(Buffer.from(rest));
    entries.push(at(physical, virtual), at(physical + tail.length, virtual + 32768));
    const head = Buffer.alloc(256);
    head.write('RDS5', 0, 'ascii');
    head.writeUInt32LE(entries.length + 1, 4);
    entries.forEach((entry, i) => head.writeBigUInt64LE(entry, 24 + i * 8));
    return Buffer.concat([head, directory, ...pieces.map(piece => piece.block), tail]);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href)
    fs.writeFileSync(process.argv[2], archiveWith(Buffer.alloc(32768), 'wheel test'), { flag: 'wx' });
