# Makes src/assets/wktt-show.lsix, the part of installer/data/custom-index.lsix that ViceWave needs: the packets of the one
# show WKTT plays, without any that another recording has too. Run it again after build_index.py made a new full index.
import pathlib, struct
root = pathlib.Path(__file__).resolve().parent.parent
raw = (root / 'installer/data/custom-index.lsix').read_bytes()
assert raw[:8] == b'LSIX\x01\0\0\0'
count = struct.unpack_from('<I', raw, 8)[0]
packets = {}
for key, recording in struct.iter_unpack('<QI', raw[12:12 + count * 12]):
    packets.setdefault(recording, set()).add(key)
show = min((r for r, k in packets.items() if 25000 <= len(k) <= 35000), key=lambda r: abs(len(packets[r]) - 31395))
keys = packets.pop(show)
for other in packets.values():
    keys -= other
assert len(keys) >= 25000, len(keys)
out = root / 'src/assets/wktt-show.lsix'
out.write_bytes(raw[:8] + struct.pack('<I', len(keys)) + b''.join(struct.pack('<QI', k, show) for k in sorted(keys)))
print(f'recording {show}: {len(keys)} packets, {out.stat().st_size} bytes')
