import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { inspect, installAddon, findOldAddons, backupOldAddons, restoreOldAddons } from '../installer/installer-menu.mjs';

test('installs, updates, backs up the old add-on and refuses duplicate adapters', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'spotify-radio-test-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const mods = path.join(dir, 'runner', 'mods');
    const game = path.join(dir, 'game');
    fs.mkdirSync(mods, {recursive: true});
    fs.mkdirSync(game);
    function binary(file, dll, marker = 0) {
        const bytes = Buffer.alloc(128);
        bytes.writeUInt16LE(0x5a4d, 0);
        bytes.writeUInt32LE(64, 60);
        bytes.writeUInt32LE(0x4550, 64);
        bytes.writeUInt16LE(0x8664, 68);
        bytes.writeUInt16LE(dll ? 0x2000 : 0, 86);
        bytes[127] = marker;
        fs.writeFileSync(file, bytes);
    }
    const vice = path.join(mods, 'ViceHook.dll');
    const source = path.join(dir, 'SpotifyRadio.asi');
    const installed = path.join(mods, 'SpotifyRadio.asi');
    binary(path.join(game, 'game_scarlett_master.exe'), false);
    binary(vice, true);
    binary(path.join(mods, 'Kerosene.asi'), true);
    binary(source, true, 1);
    assert.equal(inspect(game, vice).mods, mods);
    installAddon(mods, source);
    assert.equal(fs.readFileSync(installed)[127], 1);
    binary(source, true, 2);
    installAddon(mods, source);
    assert.equal(fs.readFileSync(installed)[127], 2);
    assert.equal(fs.readFileSync(installed + '.previous')[127], 1);
    installAddon(mods, source);
    binary(path.join(mods, 'SpotifyRadioAmbient.asi'), true);
    assert.throws(() => inspect(game, vice), /existing station adapter/);

    // A VISE runner's plugins\ copy with its helpers is found and backed up, then can be restored.
    const plugins = path.join(dir, 'runner', 'plugins');
    fs.mkdirSync(plugins);
    binary(path.join(plugins, 'SpotifyRadioAmbient.asi'), true);
    fs.writeFileSync(path.join(plugins, 'SpotifyRadioMetadata.exe'), 'x');
    fs.writeFileSync(path.join(plugins, 'SpotifyRadio.ini'), 'x');
    fs.writeFileSync(path.join(plugins, 'Other.asi'), 'x');
    const old = findOldAddons(mods);
    assert.equal(old.length, 4);
    const backup = backupOldAddons(mods, old);
    assert.deepEqual(findOldAddons(mods), []);
    assert.ok(fs.existsSync(path.join(backup, 'plugins', 'SpotifyRadioAmbient.asi')));
    assert.ok(fs.existsSync(path.join(backup, 'mods', 'SpotifyRadioAmbient.asi')));
    assert.ok(fs.existsSync(path.join(plugins, 'Other.asi')));
    assert.equal(inspect(game, vice).mods, mods);
    restoreOldAddons(backup, mods);
    assert.equal(findOldAddons(mods).length, 4);
});
