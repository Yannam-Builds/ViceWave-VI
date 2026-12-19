#!/usr/bin/env python3
"""Generate ViceWave's full streaming Opus packet index (custom-index.lsix)
directly from the game's audio.rpf archive.

Format (LSIX v1):
  Header:  b"LSIX\\x01\\x00\\x00\\x00" (8 bytes) + uint32 entry_count (4 bytes)
  Entries: entry_count * 12 bytes, each <Q (crc_prev << 32 | crc_curr), <I recording_id
           sorted ascending by the 64-bit key.

Each 48 kHz Opus streaming ADAT bank (512 KB blocks) contributes the first 64
consecutive packet CRC32 pairs plus every 8th pair thereafter (matching the
Game Mixer's lookup cadence while keeping the full-archive index around 19 MB).
"""

import argparse
import os
import struct
import sys
import time
import zlib

CHUNK_SCAN_SIZE = 32 * 1024 * 1024
PAGE_SIZE = 2048
ADAT_STREAMING_FLAG = 0x40000
CODEC_OPUS = 0x0B


def parse_adat_header(buf: bytes):
    if len(buf) < 0x30 or buf[:4] != b"ADAT":
        return None
    flags, nstreams, hdroff = struct.unpack_from("<III", buf, 4)
    if not (flags & ADAT_STREAMING_FLAG):
        return None
    if not (1 <= nstreams <= 64 and 0x20 <= hdroff <= len(buf)):
        return None

    for streams_off in (0x20, 0x10, 0x18, 0x14):
        if streams_off + nstreams * 4 > hdroff:
            continue
        stream_hdrs = struct.unpack_from(f"<{nstreams}I", buf, streams_off)
        nchunks = sum(x >> 29 for x in stream_hdrs)
        if streams_off + nstreams * 4 + nchunks * 8 != hdroff:
            continue
        chunks_off = streams_off + nstreams * 4
        sf_chunk = None
        data_chunk = None
        for ci in range(nchunks):
            q = struct.unpack_from("<Q", buf, chunks_off + ci * 8)[0]
            tag = q >> 56
            csize = (q >> 28) & 0x0FFFFFFF
            coff = q & 0x0FFFFFFF
            if tag == 0x48:
                sf_chunk = (coff, csize)
            elif tag == 0x55:
                data_chunk = (coff, csize)
        if sf_chunk and data_chunk:
            return sf_chunk, data_chunk
    return None


def scan_streaming_banks(rpf_path: str):
    file_size = os.path.getsize(rpf_path)
    banks = []
    with open(rpf_path, "rb") as f:
        off = 0
        while off < file_size:
            buf = f.read(CHUNK_SCAN_SIZE)
            if not buf:
                break
            pos = 0
            while True:
                i = buf.find(b"ADAT", pos)
                if i == -1:
                    break
                if (i & 0x7FF) == 0 and i + 0x40 <= len(buf):
                    flags = struct.unpack_from("<I", buf, i + 4)[0]
                    if flags & ADAT_STREAMING_FLAG:
                        abs_off = off + i
                        cur = f.tell()
                        f.seek(abs_off)
                        hdr = f.read(0x4000)
                        f.seek(cur)
                        parsed = parse_adat_header(hdr)
                        if parsed:
                            (sf_off, _sf_sz), (d_off, d_sz) = parsed
                            if sf_off + 28 <= len(hdr):
                                nblk, blksz, nch_s = struct.unpack_from("<III", hdr, sf_off)
                                _sid, samples, w5, w6 = struct.unpack_from("<IIII", hdr, sf_off + 12)
                                sr = (w5 >> 16) & 0xFFFF
                                codec = w6 & 0xFF
                                ch = (w6 >> 8) & 0xFF
                                if (
                                    codec == CODEC_OPUS
                                    and sr == 48000
                                    and ch == 2
                                    and blksz == 0x80000
                                    and nch_s == 1
                                    and nblk > 0
                                    and d_sz >= PAGE_SIZE * 2
                                ):
                                    banks.append((abs_off, nblk, blksz, d_off, d_sz, samples))
                pos = i + 4
            off += len(buf)
    return banks


def extract_pairs_for_bank(f, bank_off: int, nblk: int, blksz: int, d_off: int, d_sz: int,
                           head_pairs: int = 64, stride: int = 8):
    data_start = bank_off + d_off
    f.seek(data_start)
    pairs = []
    prev_crc = None
    pair_idx = 0
    remaining = d_sz

    for _ in range(nblk):
        to_read = min(blksz, remaining)
        if to_read < PAGE_SIZE * 2:
            break
        blk = f.read(to_read)
        remaining -= len(blk)
        if len(blk) < PAGE_SIZE * 2:
            break
        marker, page_count = struct.unpack_from("<II", blk, 0)
        if marker != 0xFFFFFFFF:
            continue
        max_pages = (len(blk) // PAGE_SIZE) - 1
        if page_count > max_pages:
            page_count = max_pages

        mv = memoryview(blk)
        for p in range(page_count):
            p_off = (1 + p) * PAGE_SIZE
            p_end = p_off + PAGE_SIZE
            cur = p_off
            while cur + 2 <= p_end:
                plen = blk[cur] | (blk[cur + 1] << 8)
                if plen == 0 or cur + 2 + plen > p_end:
                    break
                if plen >= 4:
                    c = zlib.crc32(mv[cur + 2 : cur + 2 + plen]) & 0xFFFFFFFF
                    if prev_crc is not None:
                        if pair_idx < head_pairs or (pair_idx % stride) == 0:
                            pairs.append((prev_crc << 32) | c)
                        pair_idx += 1
                    prev_crc = c
                cur += 2 + plen
    return pairs


def build_index(rpf_path: str, out_path: str, head_pairs: int = 64, stride: int = 8):
    t0 = time.time()
    print(f"Scanning {rpf_path} for 48 kHz stereo Opus streaming ADAT banks...")
    banks = scan_streaming_banks(rpf_path)
    t1 = time.time()
    print(f"Found {len(banks)} banks in {t1 - t0:.2f}s. Extracting packet pairs...")

    entries = []
    vault_rec = None
    vault_pairs = 0
    with open(rpf_path, "rb") as f:
        for idx, (abs_off, nblk, blksz, d_off, d_sz, samples) in enumerate(banks, start=1):
            pairs = extract_pairs_for_bank(f, abs_off, nblk, blksz, d_off, d_sz, head_pairs, stride)
            if not pairs:
                continue
            for key in pairs:
                entries.append((key, idx))
            if abs_off == 8909967360:
                vault_rec = idx
                vault_pairs = len(pairs)
            if idx % 400 == 0:
                print(f"  processed {idx}/{len(banks)} banks ({len(entries):,} pairs so far)...")

    t2 = time.time()
    print(f"Extracted {len(entries):,} raw pairs in {t2 - t1:.2f}s. Sorting and deduplicating...")
    entries.sort(key=lambda e: e[0])

    # Drop any exact 64-bit key collisions so lookup is unambiguous.
    unique = []
    i = 0
    n = len(entries)
    dropped = 0
    while i < n:
        j = i + 1
        while j < n and entries[j][0] == entries[i][0]:
            j += 1
        if j == i + 1:
            unique.append(entries[i])
        else:
            # Keep if all colliding keys belong to the same recording; drop if cross-recording.
            rec0 = entries[i][1]
            if all(entries[k][1] == rec0 for k in range(i + 1, j)):
                unique.append(entries[i])
            else:
                dropped += j - i
        i = j

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    tmp_path = out_path + ".tmp"
    with open(tmp_path, "wb") as out:
        out.write(b"LSIX\x01\x00\x00\x00")
        out.write(struct.pack("<I", len(unique)))
        buf = bytearray(len(unique) * 12)
        pack_into = struct.Struct("<QI").pack_into
        pos = 0
        for key, rec in unique:
            pack_into(buf, pos, key, rec)
            pos += 12
        out.write(buf)
    os.replace(tmp_path, out_path)

    t3 = time.time()
    size_bytes = os.path.getsize(out_path)
    print(
        f"Wrote {out_path}: {len(unique):,} entries ({size_bytes:,} bytes, {size_bytes / (1024 * 1024):.2f} MiB), "
        f"dropped {dropped} cross-recording collisions, total {t3 - t0:.2f}s."
    )
    if vault_rec is not None:
        print(f"Vault bank (offset 8909967360): recording_id={vault_rec}, pairs={vault_pairs:,}")
    else:
        print("Warning: Vault bank offset 8909967360 not seen.")


def main():
    ap = argparse.ArgumentParser(description="Build ViceWave custom-index.lsix from audio.rpf")
    ap.add_argument("rpf", help="Path to audio.rpf")
    ap.add_argument("output", help="Output path for custom-index.lsix")
    ap.add_argument("--head-pairs", type=int, default=64)
    ap.add_argument("--stride", type=int, default=8)
    args = ap.parse_args()
    build_index(args.rpf, args.output, args.head_pairs, args.stride)


if __name__ == "__main__":
    main()
