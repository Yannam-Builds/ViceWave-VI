// ViceWave uninstaller and log maker. Run through "Uninstall ViceWave.bat" and "Make ViceWave Log.bat".
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import crypto from 'node:crypto';
import readline from 'node:readline';
import { execFileSync, spawn } from 'node:child_process';
import { printBanner, terminal } from './installer-banner.mjs';
import { dropOriginalIcon, hasOriginalIcon, radioIconMatches, restoreRadioIcon, restoreStationPicture } from './installer-radio-icon.mjs';
import { chooseFolders, files as editions, findOldAddons, loadPaths } from './installer-menu.mjs';
import { toolsFolder } from './installer-extras.mjs';
import { startedAs, viceHookDetails } from './official.mjs';

const addon = 'SpotifyRadio.asi';

export function iconFiles(game) {
    const archive = path.join(game, 'data', 'ttdb', 'ui', 'ttdb_ui.ttpf');
    return { archive, backup: archive + '.spotify-radio-v08-vicewave.previous' };
}

// What an uninstall would touch: the add-on (and the copies setup kept of older versions), and the icon.
export function uninstallPlan(game, mods) {
    const files = fs.readdirSync(mods)
        .filter(name => Object.values(editions).some(own => name === own || name.startsWith(own + '.previous')) || name === 'server-library.mjs')
        .map(name => path.join(mods, name));
    const { archive, backup } = iconFiles(game);
    const tools = toolsFolder(mods);
    return { game, files, archive, backup, restoreIcon: hasOriginalIcon(game) && fs.existsSync(archive),
        tools: fs.existsSync(tools) ? tools : null };
}

export function uninstall(plan) {
    for (const file of plan.files) fs.unlinkSync(file);
    // The import tools move to a backup beside them: a cookies file the player saved there stays theirs.
    if (plan.tools) {
        const stamp = new Date().toISOString().replace(/[-:]/g, '').replace('T', '-').slice(0, 15);
        const target = path.resolve(plan.tools, '..', '_backup', 'ViceWaveTools-' + stamp);
        fs.mkdirSync(path.dirname(target), { recursive: true });
        fs.renameSync(plan.tools, target);
        plan.toolsBackup = target;
    }
    if (!plan.restoreIcon) return false;
    // Only the icon goes back, into the file as it is now: the game may have been updated since the backup was made.
    restoreStationPicture(plan.game);
    const replaced = restoreRadioIcon(plan.game);
    if (replaced) fs.unlinkSync(replaced.backup);
    dropOriginalIcon(plan.game);
    return true;
}

function sha256(file) {
    return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex');
}

function listing(folder) {
    if (!fs.existsSync(folder)) return ['  (missing)'];
    return fs.readdirSync(folder, { withFileTypes: true }).map(entry => {
        const full = path.join(folder, entry.name);
        if (entry.isDirectory()) return '  [dir] ' + entry.name;
        const stat = fs.statSync(full);
        return '  ' + String(stat.size).padStart(10) + '  ' + stat.mtime.toISOString().slice(0, 16).replace('T', ' ') + '  ' + entry.name;
    });
}

function runningPlayers() {
    try {
        const out = execFileSync('tasklist', ['/fo', 'csv', '/nh'], { encoding: 'utf8', windowsHide: true });
        const names = new Set();
        for (const line of out.split(/\r?\n/)) {
            const name = line.split('","')[0].replace(/^"/, '');
            if (/^(spotify|spotifast)\.exe$/i.test(name)) names.add(name);
        }
        return [...names];
    } catch { return ['(could not list processes)']; }
}

// Everything needed to see why ViceWave misbehaves on someone's PC, in one text file.
export function buildReport(game, mods, now = new Date()) {
    const lines = [];
    const add = (...items) => lines.push(...items);
    add('ViceWave log', 'Made: ' + now.toISOString(), 'Windows: ' + os.release() + ' ' + os.arch(), '');
    add('Game folder: ' + game, 'Mods folder: ' + mods, '');

    const asi = path.join(mods, addon);
    if (fs.existsSync(asi)) {
        const stat = fs.statSync(asi);
        add('Add-on: ' + asi, '  size ' + stat.size + ', modified ' + stat.mtime.toISOString(), '  sha256 ' + sha256(asi));
    } else add('Kerosene edition: NOT INSTALLED (' + asi + ' is missing)');
    for (const [label, name] of [['Standalone', editions.standalone], ['VISE edition', editions.vise]]) {
        const file = path.join(mods, name);
        if (fs.existsSync(file)) add(label + ': ' + file, '  size ' + fs.statSync(file).size, '  sha256 ' + sha256(file));
    }
    for (const dll of [path.join(mods, 'ViceHook.dll'), path.resolve(mods, '..', 'ViceHook.dll')]) {
        const details = viceHookDetails(dll);
        if (details) add('ViceHook: ' + (details.version || 'unknown version') + (details.official ? '' : ' (not ViceHook\'s own, VISE\'s perhaps)') + ', ' + dll);
    }
    const old = findOldAddons(mods);
    add('Other station add-ons: ' + (old.length ? old.join(', ') : 'none'), '');

    const { archive, backup } = iconFiles(game);
    let icon = 'archive missing';
    if (fs.existsSync(archive)) {
        try { icon = radioIconMatches(archive) ? 'ViceWave icon in the game file' : 'the game file has another icon (the original, usually)'; }
        catch (error) { icon = 'could not read: ' + error.message; }
    }
    add('Radio icon: ' + icon, 'Icon backup: ' + (hasOriginalIcon(game) ? 'present' : 'none'), '');
    add('Music apps running: ' + (runningPlayers().join(', ') || 'none (Spotify / Spotifast not open)'), '');

    const modsDir = path.resolve(mods, '..', 'mods');
    const pluginsDir = path.resolve(mods, '..', 'plugins');
    add('== target folder (' + path.basename(mods) + ')', ...listing(mods), '');
    for (const [label, dir] of [['mods', modsDir], ['plugins', pluginsDir]]) {
        if (dir.toLowerCase() !== path.resolve(mods).toLowerCase())
            add('== ' + label + ' folder', ...listing(dir), '');
    }

    const logCandidates = [
        path.join(mods, 'ViceHook.log'),
        path.resolve(mods, '..', 'ViceHook.log'),
        path.resolve(mods, '..', 'mods', 'ViceHook.log'),
        path.resolve(mods, '..', 'vise.log'),
    ];
    const seenLogs = new Set();
    const foundLogs = logCandidates.filter(file => {
        const key = file.toLowerCase();
        if (seenLogs.has(key)) return false;
        seenLogs.add(key);
        return fs.existsSync(file);
    });
    if (foundLogs.length) {
        const wanted = /vicewave|spotify radio|spotify-radio|\[Kerosene\]|plugin .* loaded|loaded plain ASI|ViceHook|textures:|phone apps?:|game ui (?:phone|picture|radio)|error|fail|crash/i;
        for (const logFile of foundLogs) {
            const name = path.basename(logFile);
            const log = fs.readFileSync(logFile, 'utf8').split(/\r?\n/);
            add('== ' + name + ' (' + logFile + '): ViceWave, add-on and error lines (' + log.length + ' lines in total)');
            add(...log.filter(line => wanted.test(line)).slice(-600).map(line => '  ' + line), '');
            add('== ' + name + ': last 150 lines', ...log.slice(-150).map(line => '  ' + line), '');
        }
    } else add('== ViceHook.log / vise.log not found (start the game once first)');
    return lines.join('\r\n') + '\r\n';
}

function desktop() {
    const home = os.homedir();
    for (const dir of [path.join(process.env.OneDrive || '', 'Desktop'), path.join(home, 'Desktop')])
        if (dir && fs.existsSync(dir)) return dir;
    return home;
}

async function main(mode) {
    const ui = terminal();
    const prompts = readline.createInterface({ input: process.stdin, output: process.stdout });
    const answer = text => new Promise(resolve => prompts.question(ui.prompt(text), value => resolve(value.trim())));
    try {
        printBanner(process.stdout, process.env, mode === 'uninstall' ? 'ViceWave Uninstall' : 'ViceWave Log Maker');
        ui.section('Choose folders');
        ui.note(loadPaths().game ? 'Press Enter to use the folders from your last setup.' : 'Paste the same folders you gave setup.');
        ui.write('');
        const chosen = await chooseFolders(ui, answer);
        if (!chosen) { ui.note('Cancelled. No files changed.'); return; }

        if (mode === 'log') {
            const file = path.join(desktop(), 'ViceWave-log-' + new Date().toISOString().slice(0, 19).replace(/[-:]/g, '').replace('T', '-') + '.txt');
            fs.writeFileSync(file, buildReport(chosen.game, chosen.mods));
            ui.section('Log saved');
            ui.row('File', file);
            ui.note('Send this file to the ViceWave author. It lists your game and mod folders and files, nothing else.');
            try { spawn('explorer.exe', ['/select,', file], { detached: true, stdio: 'ignore' }).unref(); } catch {}
            return;
        }

        const plan = uninstallPlan(chosen.game, chosen.mods);
        ui.section('Review uninstall');
        if (!plan.files.length) ui.row('Add-on', 'not installed in ' + chosen.mods);
        plan.files.forEach(file => ui.row('Removes', file));
        if (plan.tools) ui.row('Moves', plan.tools + ' (yt-dlp, FFmpeg, sign-in) to a backup folder');
        if (plan.restoreIcon) ui.row('Restores', "the game's own radio pictures");
        else ui.row('Icon', 'no backup found, left as it is');
        ui.note('The icon is shared by every build that uses this game folder.');
        ui.write('');
        if (!plan.files.length && !plan.restoreIcon && !plan.tools) { ui.note('Nothing to remove.'); return; }
        if (!/^y(?:es)?$/i.test(await answer('Uninstall ViceWave? [y/N]'))) { ui.note('Cancelled. No files changed.'); return; }
        ui.section('Uninstalling');
        const restored = uninstall(plan);
        ui.section('Done');
        ui.note('ViceWave is removed' + (restored ? " and the game's own radio pictures are back." : '.'));
        if (plan.toolsBackup) ui.row('Tools backup', plan.toolsBackup);
        ui.note('Its settings stay in Kerosene and are ignored without the add-on. The station folder (ViceWaveStation) stays for a reinstall.');
    } finally {
        prompts.close();
    }
}

if (startedAs(import.meta.url))
    main(process.argv[2] === 'uninstall' ? 'uninstall' : 'log').catch(error => {
        const ui = terminal(process.stderr);
        ui.section('Could not continue');
        ui.note(error.message);
        process.exitCode = 1;
    });
