import fs from 'node:fs/promises';
import { createWriteStream } from 'node:fs';
import { createHash, randomBytes } from 'node:crypto';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { Readable, Transform } from 'node:stream';
import { pipeline } from 'node:stream/promises';

const playable = new Set(['mp3', 'flac', 'wav', 'ogg', 'm4a', 'aac', 'mp4', 'wma']);
const metadataLimit = 8 * 1024 * 1024;

function origin(value) {
    const url = new URL(value);
    if (!['https:', 'http:'].includes(url.protocol) || url.username || url.password || url.search || url.hash)
        throw new Error('Use an HTTP(S) server URL without embedded credentials or query parameters.');
    if (!url.pathname.endsWith('/')) url.pathname += '/';
    return url;
}

function requestAt(server, endpoint, query = {}) {
    const url = new URL(endpoint, server);
    if (url.origin !== server.origin || url.username || url.password || url.hash)
        throw new Error('Rejected a media URL outside the configured server.');
    for (const [key, value] of Object.entries(query)) url.searchParams.set(key, String(value));
    return url;
}

async function request(url, headers = {}) {
    let response;
    try {
        response = await fetch(url, { headers, redirect: 'error', signal: AbortSignal.timeout(30000) });
    } catch {
        throw new Error('Could not reach the configured server.');
    }
    if (!response.ok) {
        await response.body?.cancel();
        throw new Error('Server request failed (HTTP ' + response.status + ').');
    }
    return response;
}

async function json(url, headers) {
    const response = await request(url, headers);
    const chunks = [];
    let bytes = 0;
    for await (const chunk of response.body) {
        bytes += chunk.length;
        if (bytes > metadataLimit) throw new Error('Server metadata exceeded the size limit.');
        chunks.push(chunk);
    }
    try { return JSON.parse(Buffer.concat(chunks).toString('utf8')); }
    catch { throw new Error('The server did not return valid JSON.'); }
}

function plexTracks(server, config) {
    const token = config.token;
    if (typeof token !== 'string' || !token) throw new Error('Set the Plex token in the private configuration file.');
    const headers = { Accept: 'application/json', 'X-Plex-Token': token, 'X-Plex-Client-Identifier': 'ViceWave' };
    const get = async (endpoint, query) => (await json(requestAt(server, endpoint, query), headers)).MediaContainer ?? {};
    const pages = async function* (endpoint, query = {}) {
        const size = 100;
        for (let offset = 0; ; offset += size) {
            const page = await get(endpoint, { ...query, 'X-Plex-Container-Start': offset, 'X-Plex-Container-Size': size });
            const items = page.Metadata ?? [];
            yield* items;
            if (items.length < size || (Number.isFinite(page.totalSize) && offset + items.length >= page.totalSize)) break;
        }
    };
    const tracks = async function* () {
        const endpoint = config.playlistId
            ? 'playlists/' + encodeURIComponent(config.playlistId) + '/items'
            : 'library/sections/' + encodeURIComponent(config.sectionId) + '/all';
        if (!config.playlistId && !config.sectionId) throw new Error('Set a Plex playlistId or music sectionId.');
        for await (const track of pages(endpoint, config.playlistId ? {} : { type: 10 })) {
            if (track.type !== 'track') continue;
            const media = track.Media?.[0];
            const part = media?.Part?.[0];
            if (!part?.key || !track.ratingKey) continue;
            yield { id: track.ratingKey, artist: track.grandparentTitle, title: track.title,
                ext: part.container ?? media.container, bytes: Number(part.size), open: () => request(requestAt(server, part.key), headers) };
        }
    };
    return tracks();
}

function subsonicTracks(server, config) {
    if (!config.username || !config.password) throw new Error('Set the Subsonic username and password in the private configuration file.');
    const url = (endpoint, args = {}) => {
        const salt = randomBytes(12).toString('hex');
        const token = createHash('md5').update(config.password + salt).digest('hex');
        return requestAt(server, 'rest/' + endpoint + '.view', {
            u: config.username, t: token, s: salt, v: '1.16.1', c: 'ViceWave', f: 'json', ...args,
        });
    };
    const get = async (endpoint, args) => {
        const data = (await json(url(endpoint, args)))['subsonic-response'];
        if (!data || data.status !== 'ok') throw new Error('Subsonic rejected the request. Check the server and credentials.');
        return data;
    };
    const tracks = async function* () {
        if (config.playlistId) {
            yield* (await get('getPlaylist', { id: config.playlistId })).playlist?.entry ?? [];
        } else if (config.shuffle) {
            yield* (await get('getRandomSongs', { size: 500 })).randomSongs?.song ?? [];
        } else {
            const size = 100;
            for (let offset = 0; ; offset += size) {
                const albums = (await get('getAlbumList2', { type: 'alphabeticalByName', size, offset })).albumList2?.album ?? [];
                for (const album of albums) yield* (await get('getAlbum', { id: album.id })).album?.song ?? [];
                if (albums.length < size) break;
            }
        }
    };
    const bitrate = Math.max(0, Math.min(320, Math.trunc(Number(config.bitrate) || 0)));
    return (async function* () {
        for await (const track of tracks()) {
            if (!track.id || track.isVideo) continue;
            const supported = playable.has(String(track.suffix).toLowerCase());
            const transcode = bitrate > 0 || !supported;
            const params = transcode ? { id: track.id, format: 'mp3', maxBitRate: bitrate || 256 } : { id: track.id };
            yield { id: track.id, artist: track.artist, title: track.title,
                ext: transcode ? 'mp3' : track.suffix, bytes: transcode ? NaN : Number(track.size),
                open: () => request(url(transcode ? 'stream' : 'download', params)) };
        }
    })();
}

function fileLabel(text) {
    return String(text ?? '').replace(/[<>:"/\\|?*\p{Cc}]/gu, '_').trim().replace(/[. ]+$/u, '').slice(0, 98);
}

async function cacheTrack(track, file, remaining, open) {
    if (Number.isFinite(track.bytes) && track.bytes > remaining) return -1;
    const response = await open();
    const type = response.headers.get('content-type') ?? '';
    if (/(json|xml|text\/|html)/i.test(type) || !response.body) {
        await response.body?.cancel();
        throw new Error('Server returned metadata in place of audio. Check streaming permissions and formats.');
    }
    const size = Number(response.headers.get('content-length'));
    if (size > remaining) { await response.body.cancel(); return -1; }
    const temporary = file + '.' + randomBytes(8).toString('hex') + '.download';
    let bytes = 0;
    let exceeded = false;
    try {
        await pipeline(Readable.fromWeb(response.body), new Transform({
            transform(chunk, _encoding, done) {
                bytes += chunk.length;
                if (bytes > remaining) { exceeded = true; done(new Error('Cache limit reached.')); }
                else done(null, chunk);
            },
        }), createWriteStream(temporary, { flags: 'wx' }));
        if (!bytes) throw new Error('Server returned an empty audio stream.');
        try {
            await fs.link(temporary, file);
        } catch (linkErr) {
            if (linkErr && ['EPERM', 'ENOTSUP', 'EXDEV', 'EINVAL'].includes(linkErr.code)) {
                try {
                    await fs.access(file);
                    return 0;
                } catch {
                    await fs.rename(temporary, file);
                }
            } else {
                throw linkErr;
            }
        }
        return bytes;
    } catch (error) {
        if (exceeded) return -1;
        if (error.code === 'EEXIST') return 0;
        throw new Error('Could not save an audio track to the local library.');
    } finally { await fs.rm(temporary, { force: true }); }
}

export async function syncLibrary(kind, config, music, progress = console.log) {
    const server = origin(config.server);
    const source = kind === 'plex' ? plexTracks(server, config) :
        kind === 'subsonic' ? subsonicTracks(server, config) : null;
    if (!source) throw new Error('Choose Plex or Subsonic.');
    const folder = path.join(await fs.realpath(music), kind === 'plex' ? 'Plex' : 'Subsonic');
    await fs.mkdir(folder, { recursive: true });
    if ((await fs.lstat(folder)).isSymbolicLink()) throw new Error('The cache folder cannot be a symbolic link.');
    const maximum = Math.max(1, Math.min(16384, Number(config.cacheMiB) || 2048)) * 1024 * 1024;
    let used = 0, downloaded = 0, skipped = 0;
    const present = new Set();
    for (const entry of await fs.readdir(folder, { withFileTypes: true })) {
        if (!entry.isFile()) continue;
        used += (await fs.stat(path.join(folder, entry.name))).size;
        present.add(entry.name.toLowerCase());
    }
    for await (const track of source) {
        if (used >= maximum) { progress('Cache limit reached. Existing music was kept.'); break; }
        const ext = String(track.ext).toLowerCase();
        if (!playable.has(ext)) { ++skipped; continue; }
        const name = fileLabel([track.artist, track.title].filter(Boolean).join(' - ')) || 'Track';
        const id = createHash('sha256').update(server.href + '\0' + track.id).digest('hex').slice(0, 12);
        const leaf = name + ' [' + id + '].' + ext;
        if (present.has(leaf.toLowerCase())) { ++skipped; continue; }
        const bytes = await cacheTrack(track, path.join(folder, leaf), maximum - used, track.open);
        if (bytes < 0) { progress('Cache limit reached. Existing music was kept.'); break; }
        if (bytes) { used += bytes; ++downloaded; present.add(leaf.toLowerCase()); }
        if (downloaded && downloaded % 25 === 0) progress(downloaded + ' tracks cached.');
    }
    progress(downloaded + ' tracks downloaded, ' + skipped + ' skipped.');
    return { downloaded, skipped };
}

// By the real path: the mods folder may be a link to another drive.
const startedAsProgram = async () => {
    try { return Boolean(process.argv[1]) && await fs.realpath(process.argv[1]) === await fs.realpath(fileURLToPath(import.meta.url)); }
    catch { return false; }
};
if (await startedAsProgram()) {
    const [kind, settings, music] = process.argv.slice(2);
    try {
        if (!settings || !music) throw new Error('Usage: node server-library.mjs plex|subsonic settings.json music-folder');
        let config;
        try { config = JSON.parse((await fs.readFile(settings, 'utf8')).replace(/^\uFEFF/, '')); }
        catch { throw new Error('Could not read the private source configuration.'); }
        await syncLibrary(kind, config, music);
    } catch (error) {
        const known = typeof error.message === 'string' && !/[?=&]/.test(error.message);
        console.error(known ? error.message : 'Server synchronization failed.');
        process.exitCode = 1;
    }
}