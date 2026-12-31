#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

// Read the picture belonging to this file. All reads are bounded and run on the library worker.
namespace embedded_art {
using Bytes = std::vector<unsigned char>;
constexpr size_t limit = 32u * 1024u * 1024u;
inline uint32_t be(const unsigned char* p) { return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3]; }
inline uint32_t le(const unsigned char* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
inline uint16_t le16(const unsigned char* p) { return uint16_t(p[0] | (p[1] << 8)); }
inline uint64_t le64(const unsigned char* p) { return uint64_t(le(p)) | (uint64_t(le(p + 4)) << 32); }
inline uint32_t syncsafe(const unsigned char* p) { return (uint32_t(p[0] & 127) << 21) | (uint32_t(p[1] & 127) << 14) | (uint32_t(p[2] & 127) << 7) | (p[3] & 127); }
inline bool tag(const unsigned char* p, const char* s, size_t n = 4) { return std::memcmp(p, s, n) == 0; }
inline bool image(const unsigned char* p, size_t n) {
    return (n >= 3 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff) ||
        (n >= 8 && tag(p, "\x89PNG\r\n\x1a\n", 8)) || (n >= 2 && tag(p, "BM", 2)) ||
        (n >= 6 && (tag(p, "GIF87a", 6) || tag(p, "GIF89a", 6)));
}
inline Bytes picture(const unsigned char* p, size_t n) {
    if (!n || n > limit || !image(p, n)) return {};
    return Bytes(p, p + n);
}
inline bool take(FILE* f, uint64_t pos, size_t n, Bytes& out) {
    if (n > limit || _fseeki64(f, static_cast<__int64>(pos), SEEK_SET)) return false;
    out.resize(n);
    return !n || fread(out.data(), 1, n, f) == n;
}
inline Bytes unsync(const Bytes& in) {
    Bytes out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        out.push_back(in[i]);
        if (in[i] == 0xff && i + 1 < in.size() && in[i + 1] == 0) ++i;
    }
    return out;
}
inline Bytes id3Picture(const Bytes& raw, int version, bool tagUnsync) {
    const Bytes decoded = tagUnsync && version < 4 ? unsync(raw) : Bytes{};
    const Bytes& b = tagUnsync && version < 4 ? decoded : raw;
    size_t at = 0;
    Bytes fallback;
    while (at + (version == 2 ? 6 : 10) <= b.size()) {
        const auto* p = b.data() + at;
        const size_t header = version == 2 ? 6 : 10;
        if (!p[0]) break;
        const size_t n = version == 2 ? (size_t(p[3]) << 16 | size_t(p[4]) << 8 | p[5]) :
            version == 4 ? syncsafe(p + 4) : be(p + 4);
        const bool apic = version == 2 ? tag(p, "PIC", 3) : tag(p, "APIC");
        if (n > b.size() - at - header) break;
        const bool unsupported = version == 3 ? (p[9] & 0xe0) != 0 : version == 4 && (p[9] & 0x4d) != 0;
        if (apic && !unsupported && n >= 5) {
            const bool frameUnsync = version == 4 && (tagUnsync || (p[9] & 2));
            Bytes frame;
            const unsigned char* q = p + header;
            size_t len = n;
            if (frameUnsync) { frame = unsync(Bytes(q, q + len)); q = frame.data(); len = frame.size(); }
            const unsigned encoding = q[0];
            size_t k = 1;
            if (version == 2) k += 3;
            else { while (k < len && q[k]) ++k; ++k; }
            if (k < len) {
                const unsigned type = q[k++];
                if (encoding == 1 || encoding == 2) {
                    while (k + 1 < len && (q[k] || q[k + 1])) k += 2;
                    k += 2;
                } else { while (k < len && q[k]) ++k; ++k; }
                if (k < len) {
                    auto pic = picture(q + k, len - k);
                    if (!pic.empty() && type == 3) return pic;
                    if (fallback.empty()) fallback = std::move(pic);
                }
            }
        }
        at += header + n;
    }
    return fallback;
}
inline Bytes flacPicture(const unsigned char* p, size_t n, bool& front) {
    if (n < 8) return {};
    const uint32_t type = be(p), mime = be(p + 4);
    size_t at = 8;
    if (mime > n - at) return {};
    at += mime;
    if (n - at < 4) return {};
    const uint32_t desc = be(p + at); at += 4;
    if (desc > n - at) return {};
    at += desc;
    if (n - at < 20) return {};
    at += 16;
    const uint32_t bytes = be(p + at); at += 4;
    if (bytes > n - at) return {};
    front = type == 3;
    return picture(p + at, bytes);
}
inline Bytes flac(FILE* f) {
    uint64_t at = 4;
    Bytes h, block, fallback;
    for (int i = 0; i < 4096 && take(f, at, 4, h); ++i) {
        const bool last = (h[0] & 128) != 0;
        const size_t n = size_t(h[1]) << 16 | size_t(h[2]) << 8 | h[3];
        at += 4;
        if ((h[0] & 127) == 6 && take(f, at, n, block)) {
            bool front = false;
            auto pic = flacPicture(block.data(), block.size(), front);
            if (front && !pic.empty()) return pic;
            if (fallback.empty()) fallback = std::move(pic);
        }
        at += n;
        if (last) break;
    }
    return fallback;
}
inline Bytes mp4Atoms(const unsigned char* p, size_t n, int depth) {
    if (depth > 8) return {};
    for (size_t at = 0; at + 8 <= n;) {
        uint64_t size = be(p + at);
        const auto* kind = p + at + 4;
        size_t header = 8;
        if (size == 1) {
            if (n - at < 16) break;
            size = (uint64_t(be(p + at + 8)) << 32) | be(p + at + 12); header = 16;
        } else if (!size) size = n - at;
        if (size < header || size > n - at) break;
        const auto* body = p + at + header;
        size_t len = size_t(size) - header;
        if (tag(kind, "data") && depth && len > 8) {
            auto pic = picture(body + 8, len - 8);
            if (!pic.empty()) return pic;
        }
        if (tag(kind, "moov") || tag(kind, "udta") || tag(kind, "meta") || tag(kind, "ilst") || tag(kind, "covr")) {
            const size_t skip = tag(kind, "meta") ? 4 : 0;
            if (len >= skip) {
                auto pic = mp4Atoms(body + skip, len - skip, depth + 1);
                if (!pic.empty()) return pic;
            }
        }
        at += size_t(size);
    }
    return {};
}
inline Bytes mp4(FILE* f) {
    uint64_t at = 0;
    Bytes h, body;
    for (int i = 0; i < 100000 && take(f, at, 8, h); ++i) {
        uint64_t n = be(h.data());
        size_t header = 8;
        if (n == 1) {
            Bytes large;
            if (!take(f, at + 8, 8, large)) break;
            n = (uint64_t(be(large.data())) << 32) | be(large.data() + 4); header = 16;
        }
        if (n < header || n > INT64_MAX - at) break;
        if (tag(h.data() + 4, "moov") && n - header <= limit && take(f, at + header, size_t(n - header), body))
            return mp4Atoms(body.data(), body.size(), 0);
        at += n;
    }
    return {};
}
inline Bytes base64(const unsigned char* p, size_t n) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Bytes out;
    unsigned acc = 0, bits = 0;
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == '=') break;
        const char* c = std::strchr(alphabet, p[i]);
        if (!c || !p[i]) return {};
        acc = (acc << 6) | unsigned(c - alphabet); bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back(static_cast<unsigned char>(acc >> bits)); }
    }
    return out;
}
inline Bytes comments(const Bytes& packet, size_t at) {
    if (packet.size() - at < 4) return {};
    const uint32_t vendor = le(packet.data() + at); at += 4;
    if (vendor > packet.size() - at) return {};
    at += vendor;
    if (packet.size() - at < 4) return {};
    const uint32_t count = le(packet.data() + at); at += 4;
    for (uint32_t i = 0; i < count && packet.size() - at >= 4; ++i) {
        const uint32_t n = le(packet.data() + at); at += 4;
        if (n > packet.size() - at) return {};
        constexpr char key[] = "METADATA_BLOCK_PICTURE=";
        if (n >= sizeof(key) - 1 && _strnicmp(reinterpret_cast<const char*>(packet.data() + at), key, sizeof(key) - 1) == 0) {
            auto block = base64(packet.data() + at + sizeof(key) - 1, n - sizeof(key) + 1);
            bool front = false;
            auto pic = flacPicture(block.data(), block.size(), front);
            if (!pic.empty()) return pic;
        }
        at += n;
    }
    return {};
}
inline Bytes ogg(FILE* f) {
    uint64_t at = 0;
    Bytes h, sizes, body, packet;
    int complete = 0;
    for (int page = 0; page < 8192 && complete < 3 && take(f, at, 27, h); ++page) {
        if (!tag(h.data(), "OggS") || !take(f, at + 27, h[26], sizes)) break;
        at += 27 + sizes.size();
        size_t n = 0;
        for (auto size : sizes) n += size;
        if (!take(f, at, n, body)) break;
        at += n;
        size_t pos = 0;
        for (auto size : sizes) {
            if (packet.size() + size > limit) return {};
            packet.insert(packet.end(), body.begin() + pos, body.begin() + pos + size); pos += size;
            if (size < 255) {
                if (packet.size() >= 7 && packet[0] == 3 && tag(packet.data() + 1, "vorbis", 6)) return comments(packet, 7);
                if (packet.size() >= 8 && tag(packet.data(), "OpusTags", 8)) return comments(packet, 8);
                packet.clear(); ++complete;
                if (complete >= 3) return {};
            }
        }
    }
    return {};
}
inline Bytes id3(FILE* f, uint64_t at, const Bytes& h) {
    if (h.size() < 10 || !tag(h.data(), "ID3", 3) || h[3] < 2 || h[3] > 4) return {};
    Bytes body;
    const int version = h[3];
    if (!take(f, at + 10, syncsafe(h.data() + 6), body)) return {};
    if ((h[5] & 0x40) && version >= 3 && body.size() >= 4) {
        const size_t skip = version == 4 ? syncsafe(body.data()) : size_t(be(body.data())) + 4;
        if (skip > body.size()) return {};
        body.erase(body.begin(), body.begin() + skip);
    }
    return id3Picture(body, version, (h[5] & 0x80) != 0);
}
inline Bytes wave(FILE* f) {
    uint64_t at = 12;
    Bytes h, body;
    for (int i = 0; i < 4096 && take(f, at, 8, h); ++i) {
        const uint32_t n = le(h.data() + 4);
        if ((tag(h.data(), "id3 ") || tag(h.data(), "ID3 ")) && n >= 10 && take(f, at + 8, 10, body))
            return id3(f, at + 8, body);
        at += 8ull + n + (n & 1);
    }
    return {};
}
inline Bytes asfPicture(const unsigned char* p, size_t n) {
    if (n < 5) return {};
    const uint32_t bytes = le(p + 1);
    size_t at = 5;
    for (int field = 0; field < 2; ++field) {
        while (at + 1 < n && le16(p + at)) at += 2;
        if (at + 1 >= n) return {};
        at += 2;
    }
    return bytes <= n - at ? picture(p + at, bytes) : Bytes{};
}
inline Bytes asf(FILE* f) {
    static constexpr unsigned char extended[] = {0x40,0xa4,0xd0,0xd2,0x07,0xe3,0xd2,0x11,0x97,0xf0,0x00,0xa0,0xc9,0x5e,0xa8,0x50};
    static constexpr unsigned char library[] = {0x94,0x1c,0x23,0x44,0x98,0x94,0xd1,0x49,0xa1,0x41,0x1d,0x13,0x4e,0x45,0x70,0x54};
    constexpr unsigned char key[] = {'W',0,'M',0,'/',0,'P',0,'i',0,'c',0,'t',0,'u',0,'r',0,'e',0};
    Bytes h, b;
    for (uint64_t at = 30, i = 0; i < 4096 && take(f, at, 24, h); ++i) {
        const uint64_t n = le64(h.data() + 16);
        if (n < 24 || n > INT64_MAX - at) break;
        const bool ext = !std::memcmp(h.data(), extended, 16), lib = !std::memcmp(h.data(), library, 16);
        if ((ext || lib) && n - 24 <= limit && take(f, at + 24, size_t(n - 24), b) && b.size() >= 2) {
            const unsigned count = le16(b.data());
            size_t pos = 2;
            for (unsigned j = 0; j < count; ++j) {
                size_t name = 0, value = 0; unsigned type = 0;
                if (lib) {
                    if (b.size() - pos < 12) break;
                    name = le16(b.data() + pos + 4); type = le16(b.data() + pos + 6);
                    value = le(b.data() + pos + 8); pos += 12;
                } else {
                    if (b.size() - pos < 2) break;
                    name = le16(b.data() + pos); pos += 2;
                }
                if (name > b.size() - pos) break;
                const bool match = name >= sizeof key && !std::memcmp(b.data() + pos, key, sizeof key);
                pos += name;
                if (ext) {
                    if (b.size() - pos < 4) break;
                    type = le16(b.data() + pos); value = le16(b.data() + pos + 2); pos += 4;
                }
                if (value > b.size() - pos) break;
                if (match && type == 1) { auto pic = asfPicture(b.data() + pos, value); if (!pic.empty()) return pic; }
                pos += value;
            }
        }
        at += n;
    }
    return {};
}
inline Bytes read(FILE* f) {
    Bytes h, body;
    if (!take(f, 0, 10, h)) return {};
    if (tag(h.data(), "ID3", 3)) return id3(f, 0, h);
    if (tag(h.data(), "fLaC")) return flac(f);
    if (tag(h.data(), "OggS")) return ogg(f);
    if (tag(h.data(), "RIFF")) return wave(f);
    static constexpr unsigned char asfHeader[] = {0x30,0x26,0xb2,0x75,0x8e,0x66,0xcf,0x11,0xa6,0xd9,0x00,0xaa,0x00,0x62,0xce,0x6c};
    if (take(f, 0, sizeof asfHeader, body) && !std::memcmp(body.data(), asfHeader, sizeof asfHeader)) return asf(f);
    if (tag(h.data() + 4, "ftyp") || tag(h.data() + 4, "moov") || tag(h.data() + 4, "free") || tag(h.data() + 4, "wide")) return mp4(f);
    return {};
}
// Cache by file identity and modification time so two songs in one folder never share an image.
inline std::wstring extract(const std::wstring& path, const std::wstring& data, uint64_t size, uint64_t modified) {
    if (data.empty()) return {};
    uint64_t hash = 14695981039346656037ull;
    const auto mix = [&](uint64_t v) { hash = (hash ^ v) * 1099511628211ull; };
    for (wchar_t c : path) mix(c);
    mix(size); mix(modified);
    wchar_t name[40]{};
    swprintf_s(name, L"%016llx", static_cast<unsigned long long>(hash));
    const auto dir = data + L"\\embedded-covers";
    const auto base = dir + L"\\" + name;
    for (const auto* ext : {L".jpg", L".png", L".bmp", L".gif"}) {
        const auto candidate = base + ext;
        const DWORD attr = GetFileAttributesW(candidate.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return candidate;
    }
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return {};
    auto pic = read(f);
    fclose(f);
    if (pic.empty()) return {};
    const auto dest = base + (pic[0] == 0xff ? L".jpg" : pic[0] == 0x89 ? L".png" : pic[0] == 'B' ? L".bmp" : L".gif");
    CreateDirectoryW(dir.c_str(), nullptr);
    const auto temp = dest + L".tmp";
    if (_wfopen_s(&f, temp.c_str(), L"wb") || !f) return {};
    const bool written = fwrite(pic.data(), 1, pic.size(), f) == pic.size();
    const bool closed = fclose(f) == 0;
    if (!written || !closed || !MoveFileExW(temp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return {};
    }
    return dest;
}
}
