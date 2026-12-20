import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { detectBuildName, discover, inspect, installAddon, findOldAddons, backupOldAddons, restoreOldAddons } from '../installer/installer-menu.mjs';
import { keroseneTarget } from '../installer/installer-extras.mjs';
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

test('discovers and handles LARP, LarpMoreBetter (VISE), SHADDER, and Kelvaroq (VISE) layouts', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-runners-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    function binary(file, dll, marker = 0) {
        fs.mkdirSync(path.dirname(file), {recursive: true});
        const bytes = Buffer.alloc(128);
        bytes.writeUInt16LE(0x5a4d, 0);
        bytes.writeUInt32LE(64, 60);
        bytes.writeUInt32LE(0x4550, 64);
        bytes.writeUInt16LE(0x8664, 68);
        bytes.writeUInt16LE(dll ? 0x2000 : 0, 86);
        bytes[127] = marker;
        fs.writeFileSync(file, bytes);
    }
    const game = path.join(dir, 'game');
    binary(path.join(game, 'game_scarlett_master.exe'), false);

    // 1. SHADDER: engine\shadder-v10-engine.exe + engine\mods\
    const shadder = path.join(dir, 'SHADDER');
    const shadderMods = path.join(shadder, 'engine', 'mods');
    binary(path.join(shadder, 'Shadder.exe'), false);
    binary(path.join(shadder, 'engine', 'shadder-v10-engine.exe'), false);
    binary(path.join(shadderMods, 'ViceHook.dll'), true);
    binary(path.join(shadderMods, 'Kerosene.asi'), true);
    assert.deepEqual(discover(game, shadder).mods, [shadderMods]);
    assert.deepEqual(discover(game, path.join(shadder, 'engine', 'shadder-v10-engine.exe')).mods, [shadderMods]);
    assert.equal(detectBuildName(shadderMods), 'SHADDER');
    assert.equal(keroseneTarget(shadder).modsDir, shadderMods);
    assert.equal(keroseneTarget(path.join(shadder, 'engine')).modsDir, shadderMods);

    // 2. Classic LARP (non-VISE): bin\larp.exe + bin\mods\
    const larp = path.join(dir, 'LARP');
    const larpMods = path.join(larp, 'bin', 'mods');
    binary(path.join(larp, 'bin', 'larp.exe'), false);
    binary(path.join(larpMods, 'ViceHook.dll'), true);
    binary(path.join(larpMods, 'Kerosene.asi'), true);
    assert.deepEqual(discover(game, larp).mods, [larpMods]);
    assert.equal(detectBuildName(larpMods), 'LARP');
    const larpTarget = keroseneTarget(larp);
    assert.equal(larpTarget.mode, 'larp-bat');
    assert.equal(larpTarget.variant, 'larp');

    // 3. LarpMoreBetter (VISE): bin\ViceHook.dll + bin\plugins\Kerosene.asi
    const lmb = path.join(dir, 'LarpMoreBetter');
    const lmbPlugins = path.join(lmb, 'bin', 'plugins');
    binary(path.join(lmb, 'larp-launcher.exe'), false);
    binary(path.join(lmb, 'bin', 'larp.exe'), false);
    binary(path.join(lmb, 'bin', 'ViceHook.dll'), true);
    fs.writeFileSync(path.join(lmb, 'bin', 'vise.ini'), 'plugins_dir=plugins\n');
    binary(path.join(lmbPlugins, 'Kerosene.asi'), true);
    assert.deepEqual(discover(game, lmb).mods, [lmbPlugins]);
    assert.deepEqual(discover(game, path.join(lmb, 'bin', 'larp.exe')).mods, [lmbPlugins]);
    assert.equal(detectBuildName(lmbPlugins), 'LARP More Better (VISE)');
    assert.equal(inspect(game, path.join(lmb, 'bin', 'ViceHook.dll')).mods, lmbPlugins);
    assert.equal(keroseneTarget(lmb).mode, 'vise-plugins');
    assert.equal(keroseneTarget(lmb).modsDir, lmbPlugins);

    // 4. Kelvaroq (VISE): vise-kelvaroq\ViceHook.dll + vise-kelvaroq\plugins\Kerosene.asi + old adapter + vise.log
    const kelv = path.join(dir, 'Kelvaroq');
    const kelvPlugins = path.join(kelv, 'vise-kelvaroq', 'plugins');
    binary(path.join(kelv, 'bin', 'native', 'kelvaroq-engine.exe'), false);
    binary(path.join(kelv, 'vise-kelvaroq', 'ViceHook.dll'), true);
    fs.writeFileSync(path.join(kelv, 'vise-kelvaroq', 'vise.ini'), 'plugins_dir=plugins\n');
    fs.writeFileSync(path.join(kelv, 'vise-kelvaroq', 'vise.log'), '[INFO] loaded plain ASI Kerosene.asi\n[INFO] vicewave: WKTT replaced at slot 20\n');
    binary(path.join(kelvPlugins, 'Kerosene.asi'), true);
    assert.deepEqual(discover(game, kelv).mods, [kelvPlugins]);
    assert.deepEqual(discover(game, path.join(kelv, 'bin', 'native', 'kelvaroq-engine.exe')).mods, [kelvPlugins]);
    assert.equal(detectBuildName(kelvPlugins), 'Kelvaroq (VISE)');
    assert.equal(keroseneTarget(kelv).mode, 'vise-plugins');
    assert.equal(keroseneTarget(kelv).modsDir, kelvPlugins);
    assert.equal(keroseneTarget(path.join(kelv, 'bin', 'native', 'kelvaroq-engine.exe')).modsDir, kelvPlugins);

    // Old adapter inside plugins\ must not be double-counted when target itself is plugins\.
    binary(path.join(kelvPlugins, 'SpotifyRadioAmbient.asi'), true);
    fs.writeFileSync(path.join(kelvPlugins, 'SpotifyRadioMetadata.exe'), 'x');
    const oldKelv = findOldAddons(kelvPlugins);
    assert.equal(oldKelv.length, 2);
    const bkKelv = backupOldAddons(kelvPlugins, oldKelv);
    assert.deepEqual(findOldAddons(kelvPlugins), []);
    restoreOldAddons(bkKelv, kelvPlugins);
    assert.equal(findOldAddons(kelvPlugins).length, 2);

    // Diagnostic report picks up vise.log from parent of plugins\.
    const kelvReport = buildReport(game, kelvPlugins);
    assert.match(kelvReport, /vise\.log/);
    assert.match(kelvReport, /vicewave: WKTT replaced at slot 20/);
});
