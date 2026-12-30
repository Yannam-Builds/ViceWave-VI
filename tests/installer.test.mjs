import { createHash } from 'node:crypto';
import test, { after } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { install, stationAppearance, saveStationAppearance, detectBuildName, discover, inspect, installAddon, findOldAddons, backupOldAddons, placeIcon, restoreOldAddons } from '../installer/installer-menu.mjs';
import { installKerosene, loaderFolder, runningFrom, toolsFolder, keroseneTarget, updaterFor } from '../installer/installer-extras.mjs';
import * as runnerLayout from '../installer/runner-layout.mjs';
import { uninstallPlan, uninstall, buildReport, iconFiles } from '../installer/installer-tools.mjs';
import { installRadioIcon, placeStationPicture, radioIconMatches, restoreStationPicture, stationPicture, stationPictureStatus, stationPieces, stockSlot } from '../installer/installer-radio-icon.mjs';
import { ensureLoader, forget, importTools, installTools, missingTools, olderThan, toolSpace, readRelease, replaceFile, source, startedAs, viceHookDetails, withPackage } from '../installer/official.mjs';
import { cookiesFile, iniValue, keepNewerViceHook, setMusicFolder, setSignIn, signInState, musicFolder } from '../installer/installer-extras.mjs';
import { deflateSync } from 'node:zlib';
import { Worker } from 'node:worker_threads';

import { archiveWith, stripes } from './wheel_fixture.mjs';

test('the station checks both pieces in the active bin/data or sibling data store, and leaves recovery files alone', t => {
    const game = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-bin-test-'));
    t.after(() => fs.rmSync(game, {recursive: true, force: true}));
    const bin = path.join(game, 'bin'), stock = archiveWith(Buffer.alloc(32768, 10), 'tail');
    const root = iconFiles(game).archive, local = iconFiles(bin).archive;
    for (const file of [root, local]) fs.mkdirSync(path.dirname(file), {recursive: true});
    assert.match(stationPictureStatus(bin), /missing/);
    fs.writeFileSync(root, stock);
    assert.equal(iconFiles(bin).archive, root);
    assert.match(stationPictureStatus(bin), /stripes/);
    const logo = fs.readFileSync(new URL('../installer/assets/SpotifyRadioLogo.bc1', import.meta.url));
    placeStationPicture(bin, logo);
    assert.deepEqual(stationPicture(bin), stationPieces(logo));
    assert.match(stationPictureStatus(bin), /both setup-sized/);
    assert.equal(restoreStationPicture(bin), true);
    assert.deepEqual(fs.readFileSync(root), stock);
    fs.writeFileSync(local, stock);
    assert.equal(iconFiles(bin).archive, local);
    fs.writeFileSync(local + '.vicewave-old', 'keep');
    assert.throws(() => placeStationPicture(bin, logo), /earlier station backup/);
    assert.equal(fs.readFileSync(local + '.vicewave-old', 'utf8'), 'keep');
    assert.deepEqual(fs.readFileSync(local), stock);
    assert.deepEqual(fs.readFileSync(root), stock);
});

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
    const original = Buffer.alloc(32768, 7), ours = Buffer.alloc(32768, 9);
    fs.writeFileSync(archive, archiveWith(original, 'the game as it was'));
    installRadioIcon(game, ours);
    assert.ok(radioIconMatches(archive, ours) && fs.existsSync(backup));
    const updated = archiveWith(ours, 'the game after an update');   // the backup is older than this
    fs.writeFileSync(archive, updated);
    fs.writeFileSync(path.join(mods, 'ViceWaveStandalone.asi'), 'addon');
    fs.writeFileSync(path.join(mods, 'SpotifyRadio.asi'), 'addon');
    fs.writeFileSync(path.join(mods, 'SpotifyRadio.asi.previous'), 'old');
    fs.writeFileSync(path.join(mods, 'Kerosene.asi'), 'keep');
    fs.writeFileSync(path.join(mods, 'ViceHook.log'), '[1] plugin SpotifyRadio.asi loaded\n[2] vicewave: car radio switched on\n[3] other line\n');

    const report = buildReport(game, mods);
    assert.match(report, /vicewave: car radio switched on/);
    assert.doesNotMatch(report, /other line|Music apps running|last 150/);
    fs.writeFileSync(path.resolve(mods, '..', 'vise.log'), 'unrelated error\n[Other] failed\nvicewave: C:\\Users\\PrivateUser\\Music\nvicewave: D:/users/OtherUser/Music');
    const filtered = buildReport(game, mods);
    assert.doesNotMatch(filtered, /PrivateUser|OtherUser|unrelated|Other\]|SpotifyRadio\.asi\.previous/);
    assert.match(filtered, /<user>.*Music/);
    assert.match(filtered, /before sharing/);
    assert.match(report, /sha256 [0-9a-f]{64}/);
    assert.match(report, /Icon backup: present/);
    fs.writeFileSync(path.join(mods, 'ViceHook.log'), 'vicewave: game mixer: ready\n' +
        'vicewave: station icon: swap refused\n' + '[Kerosene] unrelated tick\n'.repeat(900) +
        'vicewave: game mixer: holding music\n');
    const longReport = buildReport(game, mods);
    assert.match(longReport, /game mixer: ready[\s\S]*station icon: swap refused[\s\S]*game mixer: holding music/);
    assert.equal(longReport.match(/game mixer: ready/g).length, 1);

    const plan = uninstallPlan(game, mods);
    assert.equal(plan.files.length, 3);
    assert.ok(plan.restoreIcon);
    assert.equal(uninstall(plan), true);
    assert.ok(!fs.existsSync(path.join(mods, 'SpotifyRadio.asi')));
    assert.ok(fs.existsSync(path.join(mods, 'Kerosene.asi')));
    assert.ok(!fs.existsSync(path.join(mods, 'ViceWaveStandalone.asi')));
    assert.ok(radioIconMatches(archive, original));
    assert.ok(fs.readFileSync(archive).includes('the game after an update'), 'the updated game file stays');
    assert.deepEqual(fs.readdirSync(path.dirname(archive)), [path.basename(archive)]);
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
    fs.writeFileSync(path.join(lmb, 'bin', 'ViceHook.dll'), bridgeWithExports());
    for (const name of ['vise_core.dll', 'xinput1_4.dll']) binary(path.join(path.join(lmb, 'bin'), name), true);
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
    fs.mkdirSync(path.dirname(kelvPlugins), { recursive: true });
    fs.writeFileSync(path.join(kelv, 'vise-kelvaroq', 'ViceHook.dll'), bridgeWithExports());
    for (const name of ['vise_core.dll', 'xinput1_4.dll']) binary(path.join(path.join(kelv, 'vise-kelvaroq'), name), true);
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

test('official releases: newest one, only from its own repository, only with the right checksum', async t => {
    const sum = 'a'.repeat(64), base = 'https://github.com/0x000NULL/vicehook/releases/download/v0.30.0/';
    const asset = (name, url = base + name, digest = 'sha256:' + sum) => ({ name, browser_download_url: url, digest });
    const release = { tag_name: 'v0.30.0', assets: [asset('ViceHook-0.30.0-windows-x64.zip'),
        asset('elsewhere.zip', 'https://example.com/elsewhere.zip'), asset('unsigned.zip', base + 'unsigned.zip', null)] };
    const read = readRelease('vicehook', release);
    assert.equal(read.version, '0.30.0');
    assert.deepEqual([...read.files.keys()], ['ViceHook-0.30.0-windows-x64.zip']);
    assert.equal(readRelease('vicehook', { ...release, prerelease: true }), null);
    assert.equal(readRelease('vicehook', { message: 'rate limit' }), null);
    assert.ok(olderThan('0.29.2', '0.30.0') && !olderThan('0.29.2', '0.29.2') && olderThan('0.14.2-alpha', '0.14.5-alpha') && !olderThan('0.15.0', '0.14.5-alpha'));

    const answer = body => async url => url.includes('api.github.com') ? new Response(JSON.stringify(release)) : new Response(body);
    forget();
    assert.equal((await source('vicehook', answer(''))).version, '0.30.0');
    await assert.rejects(withPackage('vicehook', () => assert.fail('must not get this far'), answer('something else')), /SHA-256/);
    forget();
    const fallback = await source('vicehook', async () => new Response('{}', { status: 403 }));
    assert.equal(fallback.version, '0.29.2');
    assert.match(fallback.url, /^https:\/\/github\.com\/0x000NULL\/vicehook\/releases\/download\/v0\.29\.2\//);
    forget();
});

test('the YouTube tools: only the missing ones, checked, all in one folder', async t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-tools-test-'));
    t.after(() => { forget(); fs.rmSync(dir, {recursive: true, force: true}); });
    const folder = path.join(dir, 'ViceWaveTools');
    assert.deepEqual(missingTools(folder).map(tool => tool.exe), ['yt-dlp.exe', 'ffmpeg.exe', 'qjs.exe']);
    const all = toolSpace(importTools);
    assert.ok(all.download === 139 && all.disk === 131 && all.free > all.download + all.disk);

    const body = Buffer.from('a program'), sum = createHash('sha256').update(body).digest('hex');
    const names = {'yt-dlp/yt-dlp': ['2027.01.02', 'yt-dlp.exe'], 'quickjs-ng/quickjs': ['v0.19.0', 'qjs-windows-x86_64.exe']};
    const web = damaged => async url => {
        const repo = /repos\/([^/]+\/[^/]+)\/releases/.exec(url)?.[1];
        if (!repo) return new Response(damaged ? 'something else' : body);
        const [tag, name] = names[repo];
        return new Response(JSON.stringify({tag_name: tag, assets: [{name, digest: 'sha256:' + sum,
            browser_download_url: 'https://github.com/' + repo + '/releases/download/' + tag + '/' + name}]}));
    };
    forget();
    const two = importTools.filter(tool => tool.part !== 'ffmpeg'), seen = [];
    await assert.rejects(installTools(folder, two, () => {}, web(true)), /SHA-256/);
    assert.deepEqual(fs.readdirSync(folder), []);
    await installTools(folder, two, (tool, version) => seen.push(tool.name + ' ' + version), web(false));
    assert.deepEqual(seen, ['yt-dlp 2027.01.02', 'QuickJS 0.19.0']);
    assert.deepEqual(fs.readdirSync(folder).sort(), ['qjs.exe', 'yt-dlp.exe']);
    assert.deepEqual(missingTools(folder).map(tool => tool.name), ['FFmpeg']);
    forget();
    const down = async () => new Response('{}', {status: 403});
    assert.match((await source('ffmpeg', down)).url, /GyanD\/codexffmpeg\/releases\/download\/9\.1\/ffmpeg-9\.1-essentials_build\.zip$/);
    assert.match((await source('quickjs', down)).url, /\/v0\.18\.0\/qjs-windows-x86_64\.exe$/);
});

test('replaced files are kept, settings survive, and a linked folder still runs', async t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-setup-test-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const mods = path.join(dir, 'mods'), backup = path.join(dir, 'backup');
    fs.mkdirSync(mods);
    fs.writeFileSync(path.join(mods, 'ViceHook.dll'), 'old');
    fs.writeFileSync(path.join(dir, 'new.dll'), 'new');
    replaceFile(path.join(dir, 'new.dll'), path.join(mods, 'ViceHook.dll'), backup);
    assert.equal(fs.readFileSync(path.join(mods, 'ViceHook.dll'), 'utf8'), 'new');
    assert.equal(fs.readFileSync(path.join(backup, 'ViceHook.dll'), 'utf8'), 'old');

    const ini = path.join(mods, 'ViceWave.ini');
    fs.writeFileSync(ini, '; mine\r\n[Lyrics]\r\nLyricsFont=5\r\n\r\n[MusicLibrary]\r\nMusicFolder=\r\nShuffle=0\r\n[OnFoot]\r\nPhoneApp=0\r\n');
    const music = path.join(dir, 'My Music');
    setMusicFolder(mods, music, 'standalone');
    assert.equal(musicFolder(mods, 'standalone'), music);
    assert.equal(fs.readFileSync(ini, 'utf8'), '; mine\r\n[Lyrics]\r\nLyricsFont=5\r\n\r\n[MusicLibrary]\r\nMusicFolder=' + music + '\r\nShuffle=0\r\n[OnFoot]\r\nPhoneApp=0\r\n');
    iniValue(ini, 'Lyrics', 'LyricsColor', '2');
    iniValue(ini, 'New', 'Key', '1');
    assert.equal(iniValue(ini, 'lyrics', 'lyricscolor'), '2');
    assert.equal(iniValue(ini, 'Lyrics', 'LyricsFont'), '5');
    assert.equal(iniValue(ini, 'New', 'Key'), '1');

    const real = path.join(dir, 'real'), link = path.join(dir, 'link');
    fs.mkdirSync(real);
    fs.copyFileSync(new URL('../installer/server-library.mjs', import.meta.url), path.join(real, 'server-library.mjs'));
    fs.symlinkSync(real, link, 'junction');
    for (const folder of [real, link]) {
        const worker = new Worker(path.join(folder, 'server-library.mjs'), {stderr: true});
        let message = '';
        worker.stderr.on('data', chunk => { message += chunk; });
        const status = await new Promise((resolve, reject) => worker.once('exit', resolve).once('error', reject));
        assert.equal(status, 1);
        assert.match(message, /Usage: node server-library/);
    }
    assert.equal(startedAs(new URL('../installer/official.mjs', import.meta.url).href), false);
});

// A file with the details a DLL has, as far as setup reads them.
const dllWith = (version, description = 'ViceHook, by 0x000NULL') => Buffer.concat(
    [['FileDescription', description], ['FileVersion', version]].map(([key, value]) => Buffer.from(key + '\0' + value + '\0\0', 'utf16le')));

test('the game\'s picture file: WKTT gets its own logo back, the station\'s picture is ours, and uninstall puts the very same file back', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-icon-test-'));
    const was = { ...stockSlot };
    t.after(() => { Object.assign(stockSlot, was); fs.rmSync(dir, {recursive: true, force: true}); });
    const mods = path.join(dir, 'runner', 'mods'), game = path.join(dir, 'game');
    fs.mkdirSync(mods, {recursive: true});
    const { archive } = iconFiles(game), name = path.basename(archive), small = name + '.vicewave-original-station';
    fs.mkdirSync(path.dirname(archive), {recursive: true});
    const files = () => fs.readdirSync(path.dirname(archive)).sort();
    // Bytes that don't pack, so an icon of ours takes another size than the game's own.
    const original = Buffer.from(Array.from({length: 32768}, (_, i) => i % 97 === 0 ? i * 31 >> 3 & 255 : 7)), ours = Buffer.alloc(32768, 9), other = Buffer.alloc(32768, 3);
    const rest = 'the rest of the game', stock = archiveWith(original, rest);
    const stored = deflateSync(original).length;
    Object.assign(stockSlot, { start: 512, stored, room: Math.ceil(stored / 256) * 256 });
    const shows = icon => stationPieces(icon).every((piece, n) => piece.equals(stationPicture(game)[n]));
    const said = [];
    const place = icon => placeIcon(game, mods, icon, line => said.push(line));
    const clean = () => {
        assert.equal(uninstall(uninstallPlan(game, mods)), true);
        assert.ok(fs.readFileSync(archive).equals(stock), 'uninstall: the very same file');
    };

    // A new user: only the test picture changes, and always takes the same room.
    fs.writeFileSync(archive, stock);
    for (const icon of [ours, other, ours, ours]) {
        place(icon);
        assert.ok(radioIconMatches(archive, original) && shows(icon));
        assert.equal(fs.statSync(archive).size, stock.length + 8448 + 33024 - 512);
        assert.ok(fs.readFileSync(archive).includes(rest));
        assert.deepEqual(files(), [name, small]);
    }
    assert.equal(placeStationPicture(game, ours), false);
    clean();
    assert.deepEqual(files(), [name]);

    // As 2.0.5 left it: patched, the original in the small file.
    fs.writeFileSync(archive, archiveWith(ours, rest));
    fs.writeFileSync(archive + '.vicewave-original-icon', stock.subarray(512, 512 + stockSlot.room));
    place(ours);
    assert.ok(radioIconMatches(archive, original) && shows(ours));
    assert.deepEqual(files(), [name, small]);
    clean();

    // As 2.0.4 left it: the original in a copy of the archive, and another copy.
    fs.writeFileSync(archive + '.spotify-radio-v08-vicewave.previous', stock);
    fs.writeFileSync(archive, archiveWith(ours, rest));
    fs.copyFileSync(archive, archive + '.vicewave-icon-1.previous');
    place(other);
    assert.ok(radioIconMatches(archive, original) && shows(other));
    assert.deepEqual(files(), [name, small]);
    clean();

    // Our copy isn't the original: it is found in the one an older Spotify Radio made, and that one is left there.
    fs.writeFileSync(archive + '.spotify-radio-original', stock);
    fs.writeFileSync(archive + '.spotify-radio-v08-vicewave.previous', archiveWith(other, rest));
    fs.writeFileSync(archive, archiveWith(ours, rest));
    place(ours);
    assert.ok(radioIconMatches(archive, original));
    assert.deepEqual(files(), [name, name + '.spotify-radio-original', small].sort());
    clean();
    fs.rmSync(archive + '.spotify-radio-original');
    assert.deepEqual(said, []);

    // No copy of the original anywhere: WKTT stays as it is and setup says so, the station's picture still goes in.
    fs.writeFileSync(archive, archiveWith(ours, rest));
    place(ours);
    assert.ok(radioIconMatches(archive, ours) && shows(ours));
    assert.match(said.join(), /WKTT still shows/);
});

test('Suspect launcher, Native and Classic find shared mods and only active VISE engines', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-suspect-'));
    const previous = process.env.LOCALAPPDATA;
    process.env.LOCALAPPDATA = dir;
    t.after(() => {
        if (previous == null) delete process.env.LOCALAPPDATA;
        else process.env.LOCALAPPDATA = previous;
        fs.rmSync(dir, {recursive: true, force: true});
    });
    const root = path.join(dir, 'Suspect'), mods = path.join(root, 'mods');
    const native = path.join(root, 'native', 'native'), classic = path.join(root, 'versions', 'v22');
    const launcher = path.join(dir, 'elsewhere', 'Suspect-Launcher.exe');
    for (const folder of [mods, path.dirname(launcher), native, classic]) fs.mkdirSync(folder, {recursive: true});
    const dll = Buffer.alloc(128);
    dll.writeUInt16LE(0x5a4d); dll.writeUInt32LE(64, 60); dll.writeUInt32LE(0x4550, 64); dll.writeUInt16LE(0x8664, 68);
    fs.writeFileSync(path.join(dir, 'game_scarlett_master.exe'), dll);
    fs.writeFileSync(launcher, '');
    dll.writeUInt16LE(0x2000, 86);
    for (const engine of [native, classic]) {
        fs.mkdirSync(path.join(engine, 'plugins'));
        fs.writeFileSync(path.join(engine, engine === native ? 'suspect-native.exe' : 'suspect-classic.exe'), '');
        for (const file of ['vise_core.dll', 'xinput1_4.dll']) fs.writeFileSync(path.join(engine, file), dll);
    }
    const plugins = [native, classic].map(engine => path.join(engine, 'plugins'));
    assert.equal(keroseneTarget(launcher).modsDir, mods);
    assert.deepEqual(discover(dir, root, false, 'vise').mods, plugins);
    for (const engine of [native, classic]) fs.writeFileSync(path.join(engine, 'ViceHook.dll'), bridgeWithExports());
    assert.deepEqual(discover(dir, root, false, 'vise').mods, plugins);
    for (const file of ['ViceHook.dll', 'Kerosene.asi']) fs.writeFileSync(path.join(mods, file), dll);
    for (const input of [launcher, root, native, classic]) {
        assert.deepEqual(discover(dir, input).mods, [mods]);
        assert.deepEqual(discover(dir, input, false, 'standalone').mods, [mods]);
        assert.deepEqual(discover(dir, input, false, 'vise').mods, input === native ? [plugins[0]] : input === classic ? [plugins[1]] : plugins);
        assert.equal(keroseneTarget(input).modsDir, input === native ? plugins[0] : input === classic ? plugins[1] : mods);
    }
    assert.deepEqual([mods, ...plugins].map(detectBuildName), ['Suspect (both engines)', 'Suspect Native with VISE', 'Suspect Classic with VISE']);
    assert.equal(toolsFolder(mods), path.join(root, 'ViceWaveTools'));
    assert.equal(toolsFolder(plugins[0]), path.join(native, 'ViceWaveTools'));
    fs.writeFileSync(path.join(native, 'ViceHook.dll'), bridgeWithExports());
    fs.writeFileSync(path.join(plugins[0], 'Kerosene.asi'), dll);
    assert.equal(keroseneTarget(plugins[0]).mode, 'vise-plugins');
    assert.equal(keroseneTarget(plugins[0]).modsDir, plugins[0]);
    assert.equal(keroseneTarget(native).modsDir, plugins[0]);
    fs.renameSync(path.join(classic, 'xinput1_4.dll'), path.join(classic, 'xinput1_4.dll.off'));
    assert.throws(() => discover(dir, classic, false, 'vise'), /xinput1_4\.dll is disabled/);
    assert.throws(() => discover(dir, plugins[1], false, 'vise'), /xinput1_4\.dll is disabled/);
    assert.deepEqual(discover(dir, root, false, 'vise').mods, [plugins[0]]);
    assert.deepEqual(runningFrom(root, '"Suspect-Launcher.exe","1"'), []);
    assert.deepEqual(runningFrom(root, '"suspect-native-avx.exe","2"\n"suspect-classic.exe","3"'), ['suspect-native-avx.exe', 'suspect-classic.exe']);
});

test('Vodka Continued needs a loader beside the game and keeps the VISE loader', async t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-continued-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const exe = path.join(dir, 'vodka-continued.exe'), loader = path.join(dir, 'xinput1_4.dll');
    fs.writeFileSync(exe, '');
    const plan = keroseneTarget(exe);
    assert.equal(loaderFolder(plan), dir);
    assert.equal(detectBuildName(plan.modsDir), 'Vodka Continued');
    assert.deepEqual(runningFrom(dir, '"vodka-continued.exe","4"'), ['vodka-continued.exe']);
    const payload = path.join(dir, 'payload');
    fs.mkdirSync(payload);
    const binary = setupFixture(t).dll;
    fs.writeFileSync(path.join(payload, 'xinput1_4.dll'), binary);
    await ensureLoader(loaderFolder(plan), () => assert.fail('unexpected download'), (part, copy) => {
        assert.equal(part, 'loader');
        copy(payload);
    });
    assert.deepEqual(fs.readFileSync(loader), binary);
    const vise = Buffer.from(binary);
    vise[127] = 2;
    fs.writeFileSync(loader, vise);
    fs.writeFileSync(path.join(dir, 'vise_core.dll'), vise);
    await ensureLoader(dir, () => assert.fail('unexpected download'));
    assert.deepEqual(fs.readFileSync(loader), vise);
});

test('full setup preserves Workshop branding and custom sign-in settings', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-upgrade-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const mods = path.join(dir, 'mods'), workshop = path.join(mods, 'Kerosene', 'addons', 'local.pranav.spotify-radio', 'ViceWaveStation');
    fs.mkdirSync(workshop, {recursive: true});
    fs.writeFileSync(path.join(workshop, 'station.ini'), 'Name=Night Bus');
    const logo = fs.readFileSync(new URL('../installer-ui/Assets/ViceWaveLogo.png', import.meta.url));
    fs.writeFileSync(path.join(workshop, 'logo.png'), logo);
    const appearance = stationAppearance(mods);
    assert.equal(appearance.name, 'Night Bus');
    saveStationAppearance(appearance);
    assert.deepEqual(fs.readFileSync(path.join(appearance.folder, 'logo.png')), logo);
    fs.writeFileSync(path.join(appearance.folder, 'station.ini'), 'Name=Newer');
    assert.equal(stationAppearance(mods).name, 'Newer');
    const {config} = setSignIn(mods, 'firefox');
    fs.appendFileSync(config, '--proxy local');
    const custom = fs.readFileSync(config);
    setSignIn(mods, 'off');
    assert.deepEqual(fs.readFileSync(config + '.previous'), custom);
    fs.writeFileSync(config, '--custom');
    setSignIn(mods, 'file');
    assert.equal(fs.readFileSync(config + '.previous.1', 'utf8'), '--custom');
    assert.deepEqual(fs.readFileSync(config + '.previous'), custom);
});

test('the three editions: each finds its own folder, and VISE\'s plugins folder is told apart', t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-editions-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const binary = library => { const bytes = Buffer.alloc(128); bytes.writeUInt16LE(0x5a4d, 0); bytes.writeUInt32LE(64, 60); bytes.writeUInt32LE(0x4550, 64); bytes.writeUInt16LE(0x8664, 68); bytes.writeUInt16LE(library ? 0x2000 : 0, 86); return bytes; };
    const exe = binary(false), dll = binary(true);
    const game = path.join(dir, 'game'), build = path.join(dir, 'vodka'), mods = path.join(build, 'mods'), plugins = path.join(build, 'plugins');
    for (const folder of [game, mods, plugins]) fs.mkdirSync(folder, {recursive: true});
    fs.writeFileSync(path.join(game, 'game_scarlett_master.exe'), exe);
    fs.writeFileSync(path.join(mods, 'ViceHook.dll'), dll);
    fs.writeFileSync(path.join(mods, 'Kerosene.asi'), dll);
    const find = edition => discover(game, build, edition === 'kerosene', edition).mods;
    assert.deepEqual(find('standalone'), [mods]);
    assert.throws(() => find('vise'), /VISE needs vise_core\.dll/);
    fs.writeFileSync(path.join(build, 'vise_core.dll'), dll);
    fs.writeFileSync(path.join(build, 'xinput1_4.dll'), dll);
    assert.deepEqual(find('vise'), [plugins]);
    assert.deepEqual(find('standalone'), [mods]);
    assert.deepEqual(find('kerosene'), [mods]);
    fs.rmSync(mods, {recursive: true});                                // VISE alone, with its own ViceHook.dll
    fs.writeFileSync(path.join(build, 'ViceHook.dll'), bridgeWithExports());
    assert.deepEqual(find('vise'), [plugins]);
    assert.throws(() => find('standalone'), /pick the VISE edition/);
    assert.equal(setMusicFolder(plugins, path.join(dir, 'music'), 'vise'), path.join(dir, 'music'));
    assert.ok(fs.existsSync(path.join(plugins, 'ViceWave.ini')));
    fs.writeFileSync(path.join(plugins, 'ViceWaveVISE.asi'), 'addon');
    assert.deepEqual(uninstallPlan(game, plugins).files, [path.join(plugins, 'ViceWaveVISE.asi')]);
});

test('Kerosene never brings an older ViceHook, and a cookies file is found under the name Windows gave it', async t => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'vicewave-hook-test-'));
    t.after(() => fs.rmSync(dir, {recursive: true, force: true}));
    const mods = path.join(dir, 'mods'), dll = path.join(mods, 'ViceHook.dll');
    fs.mkdirSync(mods);
    const run = async (had, brings) => {
        if (had) fs.writeFileSync(dll, dllWith(had)); else fs.rmSync(dll, {force: true});
        await keepNewerViceHook(mods, () => fs.writeFileSync(dll, dllWith(brings)));
        return viceHookDetails(dll).version;
    };
    assert.equal(await run('0.31.0', '0.29.2'), '0.31.0');
    assert.equal(await run('0.28.1', '0.29.2'), '0.29.2');
    assert.equal(await run(null, '0.29.2'), '0.29.2');

    const tools = path.join(dir, 'ViceWaveTools');
    fs.mkdirSync(tools);
    assert.equal(cookiesFile(tools), path.join(tools, 'youtube-cookies.txt'));
    fs.writeFileSync(path.join(tools, 'youtube-cookies.txt.txt'), 'x');
    const { config, cookies } = setSignIn(mods, 'file');
    assert.equal(path.basename(cookies), 'youtube-cookies.txt.txt');
    assert.ok(fs.readFileSync(config, 'utf8').includes(cookies));
    assert.equal(signInState(mods), 'file');
});


// Set this to an empty temp directory to replay these fixtures against the built Windows app.
const windowsFixtures = process.env.VICEWAVE_TEST_WINDOWS;
const windowsCases = [];
function compareWindows(op, args, expected) {
    if (windowsFixtures) windowsCases.push({ op, args, expected });
}

function bridgeWithExports() {
    const bytes = Buffer.alloc(1024);
    const pe = 64, optional = pe + 24, section = optional + 240;
    const table = 384, list = 432, rva = 0x1000;
    bytes.writeUInt16LE(0x5a4d, 0);
    bytes.writeUInt32LE(pe, 60);
    bytes.writeUInt32LE(0x4550, pe);
    bytes.writeUInt16LE(0x8664, pe + 4);
    bytes.writeUInt16LE(1, pe + 6);
    bytes.writeUInt16LE(240, pe + 20);
    bytes.writeUInt16LE(0x2000, pe + 22);
    bytes.writeUInt16LE(0x20b, optional);
    bytes.writeUInt32LE(rva, optional + 112);
    bytes.writeUInt32LE(rva, section + 12);
    bytes.writeUInt32LE(bytes.length - table, section + 16);
    bytes.writeUInt32LE(table, section + 20);
    const names = [
        'nativePush64', 'nativeCall', 'nativeExists', 'keyboardHandlerRegister', 'keyboardHandlerUnregister', 'blockGameInput',
        'scriptWait', 'drawRect', 'drawText', 'createTexture', 'drawImage', 'showNotification', 'spawnObject', 'getGameVersion',
        'scriptUnregister', 'logLine', 'getGameBase', 'scriptRegister', 'nativeInit'];
    bytes.writeUInt32LE(names.length, table + 24);
    bytes.writeUInt32LE(rva + list - table, table + 32);
    let at = list + names.length * 4;
    for (const [index, name] of names.entries()) {
        bytes.writeUInt32LE(rva + at - table, list + index * 4);
        at += bytes.write(name, at) + 1;
    }
    return bytes;
}

function setupFixture(t) {
    const root = fs.mkdtempSync(path.join(windowsFixtures || os.tmpdir(), 'vicewave-regression-'));
    if (!windowsFixtures) t.after(() => fs.rmSync(root, { recursive: true, force: true }));
    const write = (name, bytes) => {
        const file = path.join(root, name);
        fs.mkdirSync(path.dirname(file), { recursive: true });
        fs.writeFileSync(file, bytes);
        return file;
    };
    const exe = Buffer.alloc(128);
    exe.writeUInt16LE(0x5a4d, 0);
    exe.writeUInt32LE(64, 60);
    exe.writeUInt32LE(0x4550, 64);
    exe.writeUInt16LE(0x8664, 68);
    const dll = Buffer.from(exe);
    dll.writeUInt16LE(0x2000, 86);
    return { root, write, exe, dll, game: write('original/game_scarlett_master.exe', exe) };
}

test('1: a selected VISE plugins folder owns the Kerosene update plan', async t => {
    const { root, write, dll } = setupFixture(t);
    const engine = 'Suspect/native/native';
    write(engine + '/suspect-native.exe', '');
    const core = write(engine + '/vise_core.dll', dll);
    const loader = write(engine + '/xinput1_4.dll', dll);
    const bridgeBytes = bridgeWithExports();
    const bridge = write(engine + '/plugins/ViceHook.dll', bridgeBytes);
    const plugins = path.dirname(bridge);
    write(engine + '/plugins/Kerosene/update.bat', 'this updater must not run');
    const changed = Buffer.from(dll);
    changed[127] = 42;
    write('package/mods/Kerosene.asi', changed);
    write('package/mods/ViceHook.dll', changed);
    const target = keroseneTarget(plugins);
    assert.deepEqual([target.mode, target.modsDir], ['vise-plugins', plugins]);
    assert.equal(updaterFor(target), null);
    const payload = path.join(root, 'package');
    await installKerosene(target, (part, copy) => copy(payload, '0.15.0-alpha'));
    for (const file of [core, loader]) assert.deepEqual(fs.readFileSync(file), dll);
    assert.deepEqual(fs.readFileSync(bridge), bridgeBytes);
    assert.deepEqual(fs.readFileSync(path.join(plugins, 'Kerosene.asi')), changed);
    compareWindows('plan', [plugins], [target.mode, target.modsDir, loaderFolder(target)]);
    compareWindows('copy-vise', [plugins, payload, core, loader, bridge], [dll, dll, bridgeBytes].map(bytes => bytes.toString('base64')));
});

test('2: a launcher-only Suspect folder uses AppData, and a local runner wins beside a launcher', t => {
    const { write, dll, game } = setupFixture(t);
    const previous = process.env.LOCALAPPDATA;
    process.env.LOCALAPPDATA = windowsFixtures || path.dirname(path.dirname(game));
    t.after(() => {
        if (previous == null) delete process.env.LOCALAPPDATA;
        else process.env.LOCALAPPDATA = previous;
    });
    const shared = path.join(process.env.LOCALAPPDATA, 'Suspect', 'mods');
    fs.mkdirSync(shared, { recursive: true });
    fs.writeFileSync(path.join(shared, 'ViceHook.dll'), dll);
    const launcher = write('launcher/Suspect/Suspect-Launcher.exe', '');
    for (const input of [launcher, path.dirname(launcher)]) {
        assert.equal(keroseneTarget(input).modsDir, shared);
        assert.deepEqual(discover(game, input, false, 'standalone').mods, [shared]);
        compareWindows('targets', [input, 'Standalone'], [shared]);
        compareWindows('plan', [input], ['direct-mods', shared, null]);
    }

    const exe = write('mixed/Suspect/vodka-continued.exe', '');
    write('mixed/Suspect/Suspect-Launcher.exe', '');
    const mods = path.dirname(write('mixed/Suspect/mods/ViceHook.dll', dll));
    for (const input of [exe, path.dirname(exe), mods]) {
        assert.equal(keroseneTarget(input).modsDir, mods);
        assert.deepEqual(discover(game, input, false, 'standalone').mods, [mods]);
        compareWindows('targets', [input, 'Standalone'], [mods]);
        compareWindows('plan', [input], ['direct-mods', mods, path.dirname(exe)]);
    }
});

test('5: VISE accepts any compatible bridge and warns if no provider can be verified', t => {
    const previous = process.env.LOCALAPPDATA;
    t.after(() => {
        if (previous == null) delete process.env.LOCALAPPDATA;
        else process.env.LOCALAPPDATA = previous;
    });
    for (const [engine, exe, provider] of [
        ['Suspect/native/native', 'suspect-native.exe', 'Suspect/mods/ViceHook.dll'],
        ['vodka', 'vodka.exe', 'vodka/mods/ViceHook.dll'],
        ['continued', 'vodka-continued.exe', 'continued/mods/ViceHook.dll'],
        ['other', 'runner.exe', 'other/ViceHook.dll'],
        ['other', 'runner.exe', 'other/compat/ViceHook.dll'],
        ['other', 'runner.exe', 'other/plugins/ViceHook.dll'],
        ['other', 'runner.exe', 'other/mods/ViceHook.dll'],
        ['other', 'runner.exe', null],
    ]) {
        const { write, dll, game } = setupFixture(t);
        process.env.LOCALAPPDATA = path.dirname(path.dirname(game));
        write(engine + '/' + exe, '');
        write(engine + '/vise_core.dll', dll);
        write(engine + '/xinput1_4.dll', dll);
        write(engine + '/ViceHook.dll', dll);
        const plugins = path.dirname(write(engine + '/plugins/Kerosene.asi', dll));
        const bridge = provider && write(provider, bridgeWithExports());
        const expected = provider === 'other/mods/ViceHook.dll' ? null : bridge;
        assert.equal(runnerLayout.viceHookFor(plugins), expected);
        assert.match(runnerLayout.viseBridgeWarning(plugins) ?? '', expected ? /^$/ : /could not verify ViceHook\.dll/i);
        assert.deepEqual(discover(game, plugins, false, 'vise').mods, [plugins]);
        assert.deepEqual(discover(game, plugins, true, 'kerosene').mods, [plugins]);
        compareWindows('targets', [plugins, 'Vise'], [plugins]);
        compareWindows('targets', [plugins, 'Kerosene'], [plugins]);
        compareWindows('provider', [plugins, process.env.LOCALAPPDATA], expected);
        compareWindows('vise-problem', [plugins], null);
        compareWindows('ready', [plugins, true], null);
    }
});

test('6: a disabled loader is reported and never re-enabled by setup', async t => {
    const { write, dll, game } = setupFixture(t);
    const loader = write('vodka/xinput1_4.dll.off', dll);
    write('vodka/vodka-continued.exe', '');
    const mods = path.dirname(write('vodka/mods/ViceHook.dll', dll));
    write('vodka/mods/Kerosene.asi', dll);
    const noDownload = () => assert.fail('unexpected download');
    await assert.rejects(ensureLoader(path.dirname(loader), noDownload, noDownload), /xinput1_4\.dll.*disabled/i);
    assert.deepEqual(fs.readFileSync(loader), dll);
    assert.equal(fs.existsSync(loader.slice(0, -4)), false);
    const asi = write('payload/SpotifyRadio.asi', dll);
    assert.throws(() => install(path.dirname(game), mods, asi), /xinput1_4\.dll is disabled/);
    assert.equal(fs.existsSync(path.join(mods, 'SpotifyRadio.asi')), false);
    compareWindows('ready', [mods, true], 'xinput1_4.dll is disabled, so turn the loader back on in the selected runner before continuing.');
    const missing = path.dirname(write('missing/vodka-continued.exe', ''));
    const missingMods = path.dirname(write('missing/mods/ViceHook.dll', dll));
    write('missing/mods/Kerosene.asi', dll);
    await assert.rejects(ensureLoader(missing, noDownload, () => { throw new Error('injected package failure'); }), /missing or invalid/);
    compareWindows('ready', [missingMods, true], 'The loader xinput1_4.dll is missing or invalid, so install or repair the loader in the selected runner.');
});

test('7: a changed cookie path, encoding or line ending is backed up byte for byte', t => {
    const { root, write } = setupFixture(t);
    const mods = path.join(root, 'mods');
    const config = setSignIn(mods, 'file').config;
    const generated = fs.readFileSync(config);
    setSignIn(mods, 'off');
    assert.equal(fs.existsSync(config + '.previous'), false);
    const variants = [
        Buffer.from(generated.toString().replace('youtube-cookies.txt', 'elsewhere.txt')),
        Buffer.concat([Buffer.from([0xef, 0xbb, 0xbf]), generated]),
        Buffer.from(generated.toString().replaceAll('\r\n', '\n')),
        Buffer.from(generated.toString().replace(/[\r\n]+$/, '')),
    ];
    for (const [index, bytes] of variants.entries()) {
        write('ViceWaveTools/yt-dlp.conf', bytes);
        setSignIn(mods, 'off');
        assert.deepEqual(fs.readFileSync(config + '.previous' + (index ? '.' + index : '')), bytes);
        const replayMods = path.join(root, 'windows-' + index, 'mods');
        const replayConfig = write('windows-' + index + '/ViceWaveTools/yt-dlp.conf', bytes);
        compareWindows('sign-in-off', [replayMods, replayConfig], bytes.toString('base64'));
    }
});

test('11: only ViceWave messages survive and all Windows user separators are redacted', t => {
    const { write, game } = setupFixture(t);
    const mods = path.dirname(write('runner/mods/ViceHook.log', [
        String.raw`[09:46:39.783] vicewave: C:\\Users\/\\PrivateA\\Music`,
        String.raw`[INFO] vicewave: D:/\/users///PrivateB/Tracks`,
        'vicewave: genuine event',
        String.raw`[INFO] another plugin opened D:\ViceWave\opaque-detail`,
        '[Other] vicewave: unrelated',
        '[INFO] loaded plain ASI ViceWaveVISE.asi',
    ].join('\n')));
    const report = buildReport(game, mods);
    assert.doesNotMatch(report, /PrivateA|PrivateB|opaque-detail|unrelated|loaded plain ASI/);
    assert.match(report, /<user>.*Music[\s\S]*<user>.*Tracks[\s\S]*genuine event/);
    compareWindows('report', [game, mods], report.split(/\r?\n/).filter(line => /vicewave:/i.test(line)).map(line => line.trim()));
});

test('14: LARP uses its Kerosene package for the loader', t => {
    const { write } = setupFixture(t);
    const exe = write('LARP/bin/larp.exe', '');
    const plan = keroseneTarget(path.dirname(path.dirname(exe)));
    assert.equal(plan.mode, 'larp-bat');
    assert.equal(loaderFolder(plan), null);
    compareWindows('plan', [path.dirname(path.dirname(exe))], ['larp-bat', plan.modsDir, null]);
});

if (windowsFixtures) after(() => {
    fs.writeFileSync(path.join(windowsFixtures, 'cases.json'), JSON.stringify(windowsCases));
    // Windows PowerShell loads the net48 assembly and tests the same inputs without launching the UI.
    fs.writeFileSync(path.join(windowsFixtures, 'Verify-Windows.ps1'), String.raw`
param([Parameter(Mandatory=$true)][string]$Assembly)
$ErrorActionPreference = 'Stop'
$env:LOCALAPPDATA = $PSScriptRoot
$null = [Reflection.Assembly]::LoadFrom($Assembly)
$kerosene = [ViceWaveStudio.Core.KeroseneInstaller]
$runner = [ViceWaveStudio.Core.RunnerDiscovery]
$flags = [Reflection.BindingFlags]'Static,NonPublic'
$cases = Get-Content -Raw -Encoding UTF8 (Join-Path $PSScriptRoot 'cases.json') | ConvertFrom-Json
foreach ($case in $cases) {
    $a = $case.args
    $actual = switch ($case.op) {
        plan {
            $plan = $kerosene::PlanFor($a[0])
            ,@($plan.Mode, $plan.TargetDir, $kerosene::LoaderFolder($plan, $false))
        }
        targets {
            ,@($runner::DiscoverTargets($a[0], [ViceWaveStudio.Core.ViceWaveEdition]$a[1]) |
                ForEach-Object TargetDir)
        }
        'vise-problem' { $runner::ViseProblem($a[0]) }
        provider {
            $local = $env:LOCALAPPDATA
            try {
                $env:LOCALAPPDATA = $a[1]
                $runner::ViceHookFor($a[0])
            } finally { $env:LOCALAPPDATA = $local }
        }
        'copy-vise' {
            $plan = $kerosene::PlanFor($a[0])
            if ($kerosene::Updater($plan)) { throw 'VISE would run the external updater' }
            $null = $kerosene.GetMethod('CopyPackage', $flags).Invoke($null, @($plan, $a[1], $null))
            for ($i = 0; $i -lt 3; $i++) {
                if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($a[$i + 2])) -cne $case.expected[$i]) {
                    throw 'A VISE file was changed'
                }
            }
            $installed = Join-Path $a[0] 'Kerosene.asi'
            $source = Join-Path $a[1] 'mods\Kerosene.asi'
            if ((Get-FileHash $installed).Hash -cne (Get-FileHash $source).Hash) { throw 'Kerosene was not copied' }
            ,$case.expected
        }
        ready {
            try { $kerosene.GetMethod('CheckReady', $flags).Invoke($null, @($kerosene::PlanFor($a[0]), $a[1])) }
            catch { $_.Exception.GetBaseException().Message }
        }
        'sign-in-off' {
            [ViceWaveStudio.Core.YouTubeSignIn]::Set($a[0], [ViceWaveStudio.Core.SignInMode]::Off, $null)
            if (Test-Path -LiteralPath $a[1]) { throw 'Config still present' }
            [Convert]::ToBase64String([IO.File]::ReadAllBytes($a[1] + '.previous'))
        }
        report {
            ,@([ViceWaveStudio.Core.ViceWaveInstaller]::BuildReport($a[0], $a[1]) -split '\r?\n' |
                Where-Object { $_ -match 'vicewave:' } | ForEach-Object { $_.Trim() })
        }
        default { throw "Unknown case $($case.op)" }
    }
    $got = ConvertTo-Json -InputObject $actual -Compress
    $want = ConvertTo-Json -InputObject $case.expected -Compress
    if ($got -cne $want) { throw "$($case.op): got $got, expected $want" }
}
"Windows installer replay: $($cases.Count) cases passed."
`.trimStart());
});
