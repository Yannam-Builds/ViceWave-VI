import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { inspect, installAddon, findOldAddons, backupOldAddons, restoreOldAddons } from '../installer/installer-menu.mjs';
import { uninstallPlan, uninstall, buildReport, iconFiles } from '../installer/installer-tools.mjs';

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

test('uninstall removes the add-on, restores the icon, and the log report lists the setup', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-tools-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const mods = path.join(dir, 'runner', 'mods'), game = path.join(dir, 'game');
    fs.mkdirSync(mods, {recursive: true});
    const { archive, backup } = iconFiles(game);
    fs.mkdirSync(path.dirname(archive), {recursive: true});
    fs.writeFileSync(archive, 'patched');
    fs.writeFileSync(backup, 'original');
    fs.writeFileSync(path.join(mods, 'SpotifyRadio.asi'), 'addon');
    fs.writeFileSync(path.join(mods, 'SpotifyRadio.asi.previous'), 'old');
    fs.writeFileSync(path.join(mods, 'Kerosene.asi'), 'keep');
    fs.writeFileSync(path.join(mods, 'ViceHook.log'), '[1] plugin SpotifyRadio.asi loaded\n[2] vicewave: car radio switched on\n[3] other line\n');

    const report = buildReport(game, mods);
    assert.match(report, /vicewave: car radio switched on/);
    assert.match(report, /sha256 [0-9a-f]{64}/);
    assert.match(report, /Icon backup: present/);

    const plan = uninstallPlan(game, mods);
    assert.equal(plan.files.length, 2);
    assert.ok(plan.restoreIcon);
    assert.equal(uninstall(plan), true);
    assert.ok(!fs.existsSync(path.join(mods, 'SpotifyRadio.asi')));
    assert.ok(fs.existsSync(path.join(mods, 'Kerosene.asi')));
    assert.equal(fs.readFileSync(archive, 'utf8'), 'original');
    assert.ok(!fs.existsSync(backup));
    assert.match(buildReport(game, mods), /NOT INSTALLED/);
});
