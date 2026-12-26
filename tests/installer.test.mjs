import { createHash } from 'node:crypto';
import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { detectBuildName, discover, inspect, installAddon, findOldAddons, backupOldAddons, placeIcon, restoreOldAddons } from '../installer/installer-menu.mjs';
import { keroseneTarget } from '../installer/installer-extras.mjs';
import { uninstallPlan, uninstall, buildReport, iconFiles } from '../installer/installer-tools.mjs';
import { installRadioIcon, placeStationPicture, radioIconMatches, stationPicture, stationPieces, stockSlot } from '../installer/installer-radio-icon.mjs';
import { forget, importTools, installTools, missingTools, olderThan, toolSpace, readRelease, replaceFile, source, startedAs, viceHookDetails, withPackage } from '../installer/official.mjs';
import { cookiesFile, iniValue, keepNewerViceHook, setMusicFolder, setSignIn, signInState, musicFolder } from '../installer/installer-extras.mjs';
import { deflateSync } from 'node:zlib';
import { spawnSync } from 'node:child_process';

// The smallest texture archive with a WKTT logo and the station's test picture in it that setup accepts; the last block is the
// game's own business.
const stripes = [Buffer.alloc(8192, 5), Buffer.alloc(32768, 6)];
function archiveWith(logo, rest) {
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
    assert.match(report, /sha256 [0-9a-f]{64}/);
    assert.match(report, /Icon backup: present/);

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

test('replaced files are kept, settings survive, and a linked folder still runs', t => {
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
    for (const folder of [real, link]) assert.equal(spawnSync(process.execPath, [path.join(folder, 'server-library.mjs')]).status, 1, 'it runs and asks for its settings');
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
    assert.throws(() => find('vise'), /Could not find VISE/);
    fs.writeFileSync(path.join(build, 'vise_core.dll'), dll);          // VISE beside a ViceHook that is in mods
    assert.deepEqual(find('vise'), [plugins]);
    assert.deepEqual(find('standalone'), [mods]);
    assert.deepEqual(find('kerosene'), [mods]);
    fs.rmSync(mods, {recursive: true});                                // VISE alone, with its own ViceHook.dll
    fs.writeFileSync(path.join(build, 'ViceHook.dll'), dll);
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
