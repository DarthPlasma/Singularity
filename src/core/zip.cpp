#include "core/zip.h"

#include <algorithm>
#include <array>
#include <vector>

namespace sing {

namespace {

constexpr size_t kLimit = size_t{1} << 30;  // of a file, unpacked

struct Bits {
    const uint8_t* p;
    const uint8_t* end;
    uint64_t hold = 0;
    int count = 0;
    int extra = 0;  // zeros added after the end

    void fill() {
        while (count <= 56) {
            if (p < end) hold |= static_cast<uint64_t>(*p++) << count;
            else ++extra;
            count += 8;
        }
    }
    uint32_t take(int n) {
        fill();
        const uint32_t v = static_cast<uint32_t>(hold & ((uint64_t{1} << n) - 1));
        hold >>= n;
        count -= n;
        return v;
    }
    bool past() const { return extra * 8 > count; }  // bits that were not there have been used
};

// Decoding by a table with an entry for each value of the next `bits` bits.
struct Huffman {
    int bits = 0;
    std::vector<uint32_t> table;  // symbol << 4 | length; 0: no such code

    bool build(const uint8_t* lengths, int n) {
        std::array<int, 16> count{};
        for (int i = 0; i < n; ++i) ++count[lengths[i]];
        count[0] = 0;
        bits = 0;
        std::array<uint32_t, 16> next{};
        uint32_t code = 0;
        for (int l = 1; l <= 15; ++l) {
            code = (code + static_cast<uint32_t>(count[l - 1])) << 1;
            next[l] = code;
            if (count[l]) bits = l;
            if (code + static_cast<uint32_t>(count[l]) > (1u << l)) return false;
        }
        table.assign(size_t{1} << bits, 0);
        for (int i = 0; i < n; ++i) {
            const int l = lengths[i];
            if (!l) continue;
            uint32_t c = next[l]++, r = 0;
            for (int k = 0; k < l; ++k) r |= ((c >> k) & 1u) << (l - 1 - k);
            for (size_t k = r; k < table.size(); k += size_t{1} << l) table[k] = static_cast<uint32_t>(i) << 4 | static_cast<uint32_t>(l);
        }
        return true;
    }
    int get(Bits& b) const {
        b.fill();
        const uint32_t e = table[static_cast<size_t>(b.hold & (table.size() - 1))];
        const int l = static_cast<int>(e & 15);
        if (!l) return -1;
        b.hold >>= l;
        b.count -= l;
        return static_cast<int>(e >> 4);
    }
};

uint32_t crc32(const std::string& s) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (char ch : s) c = table[(c ^ static_cast<uint8_t>(ch)) & 255] ^ (c >> 8);
    return ~c;
}

}  // namespace

bool inflateRaw(const uint8_t* in, size_t size, std::string& out, size_t limit) {
    static const uint16_t kLen[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t kLenBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t kDist[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t kDistBits[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    static const uint8_t kOrder[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    out.clear();
    Bits b{in, in + size};
    for (bool last = false; !last;) {
        last = b.take(1) != 0;
        const uint32_t type = b.take(2);
        if (b.past() || type == 3) return false;
        if (type == 0) {
            b.take(b.count % 8);
            const uint32_t n = b.take(16), inverse = b.take(16);
            if (b.past() || (n ^ inverse) != 0xFFFF || out.size() + n > limit) return false;
            for (uint32_t i = 0; i < n; ++i) out += static_cast<char>(b.take(8));
            if (b.past()) return false;
            continue;
        }
        Huffman lit, dist;
        uint8_t lengths[320] = {};
        if (type == 1) {
            for (int i = 0; i < 288; ++i) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lit.build(lengths, 288);
            std::fill_n(lengths, 30, uint8_t{5});
            dist.build(lengths, 30);
        } else {
            const int nl = static_cast<int>(b.take(5)) + 257, nd = static_cast<int>(b.take(5)) + 1, nc = static_cast<int>(b.take(4)) + 4;
            if (nl > 286 || nd > 30) return false;
            for (int i = 0; i < nc; ++i) lengths[kOrder[i]] = static_cast<uint8_t>(b.take(3));
            Huffman codes;
            if (!codes.build(lengths, 19)) return false;
            std::fill(std::begin(lengths), std::end(lengths), uint8_t{0});
            for (int i = 0; i < nl + nd;) {
                const int s = codes.get(b);
                if (s < 0 || b.past()) return false;
                if (s < 16) {
                    lengths[i++] = static_cast<uint8_t>(s);
                    continue;
                }
                if (s == 16 && i == 0) return false;
                const uint8_t v = s == 16 ? lengths[i - 1] : uint8_t{0};
                int n = s == 16 ? 3 + static_cast<int>(b.take(2)) : s == 17 ? 3 + static_cast<int>(b.take(3)) : 11 + static_cast<int>(b.take(7));
                if (i + n > nl + nd) return false;
                while (n--) lengths[i++] = v;
            }
            if (!lit.build(lengths, nl) || !dist.build(lengths + nl, nd)) return false;
        }
        for (;;) {
            const int s = lit.get(b);
            if (s < 0 || b.past()) return false;
            if (s == 256) break;
            if (s < 256) {
                if (out.size() >= limit) return false;
                out += static_cast<char>(s);
                continue;
            }
            if (s > 285) return false;
            const size_t n = kLen[s - 257] + b.take(kLenBits[s - 257]);
            const int d = dist.get(b);
            if (d < 0 || d > 29) return false;
            const size_t back = kDist[d] + b.take(kDistBits[d]);
            if (b.past() || back > out.size() || out.size() + n > limit) return false;
            for (size_t i = 0, from = out.size() - back; i < n; ++i) out += out[from + i];
        }
    }
    return true;
}

bool ZipReader::open(std::string bytes) {
    bytes_ = std::move(bytes);
    entries_.clear();
    auto u16 = [this](size_t at) { return static_cast<uint32_t>(static_cast<uint8_t>(bytes_[at])) | static_cast<uint32_t>(static_cast<uint8_t>(bytes_[at + 1])) << 8; };
    auto u32 = [&](size_t at) { return u16(at) | u16(at + 2) << 16; };
    if (bytes_.size() < 22) return false;
    // the directory is at the end, before a comment
    size_t end = bytes_.size() - 22;
    const size_t stop = end > 65535 ? end - 65535 : 0;
    while (u32(end) != 0x06054b50) {
        if (end == stop) return false;
        --end;
    }
    size_t at = u32(end + 16);
    for (uint32_t k = u16(end + 10); k > 0; --k) {
        if (at + 46 > bytes_.size() || u32(at) != 0x02014b50) return false;
        const size_t name = u16(at + 28), more = u16(at + 30) + u16(at + 32);
        if (at + 46 + name > bytes_.size()) return false;
        entries_[bytes_.substr(at + 46, name)] = {u32(at + 42), u32(at + 20), u32(at + 24), u32(at + 16),
                                                  static_cast<uint16_t>(u16(at + 10)), static_cast<uint16_t>(u16(at + 8))};
        at += 46 + name + more;
    }
    return true;
}

bool ZipReader::read(const std::string& name, std::string& out) const {
    const auto it = entries_.find(name);
    if (it == entries_.end()) return false;
    const Entry& e = it->second;
    const size_t at = e.offset;
    if (at + 30 > bytes_.size() || bytes_.compare(at, 4, "PK\3\4") != 0 || (e.flags & 1) || e.size > kLimit) return false;
    auto u16 = [&](size_t i) { return static_cast<size_t>(static_cast<uint8_t>(bytes_[i])) | static_cast<size_t>(static_cast<uint8_t>(bytes_[i + 1])) << 8; };
    const size_t data = at + 30 + u16(at + 26) + u16(at + 28);
    if (data > bytes_.size() || e.packed > bytes_.size() - data) return false;
    if (e.method == 0) out = bytes_.substr(data, e.packed);
    else if (e.method != 8 || !inflateRaw(reinterpret_cast<const uint8_t*>(bytes_.data()) + data, e.packed, out, e.size)) return false;
    return out.size() == e.size && crc32(out) == e.crc;
}

}  // namespace sing
