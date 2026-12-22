import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { blockIndex, encodeIcon } from '../installer/installer-radio-icon.mjs';

const clear = (bc1, x, y) => {
    const at = blockIndex(x, y) * 8;
    return bc1.readUInt16LE(at) <= bc1.readUInt16LE(at + 2) && bc1.readUInt32LE(at + 4) === 0xffffffff;
};

test('every block has a place of its own', () => {
    const seen = new Set();
    for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) seen.add(blockIndex(x, y));
    assert.equal(seen.size, 4096);
    assert.equal(Math.max(...seen), 4095);
});

test('the shipped round logo is clear outside its circle and solid inside, read through the same layout', () => {
    const bc1 = fs.readFileSync(new URL('../installer/assets/SpotifyRadioLogo.bc1', import.meta.url));
    for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) {
        const far = Math.hypot(x - 31.5, y - 31.5);
        if (far > 36) assert.ok(clear(bc1, x, y), `block ${x},${y} should be clear`);
        if (far < 28) assert.ok(!clear(bc1, x, y), `block ${x},${y} should be solid`);
    }
});

test('a custom logo is written in that layout', () => {
    const rgba = Buffer.alloc(256 * 256 * 4);
    for (let y = 0; y < 256; y++) for (let x = 0; x < 256; x++)
        rgba.set(x >= 40 && x < 44 && y >= 100 && y < 104 ? [255, 0, 0, 255] : [0, 0, 255, 255], (y * 256 + x) * 4);
    const bc1 = encodeIcon(rgba);
    const red = [];
    for (let i = 0; i < 4096; i++) if (bc1.readUInt16LE(i * 8) === 0xf800) red.push(i);
    assert.deepEqual(red, [blockIndex(10, 25)]);
});
