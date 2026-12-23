// Reads the files kept in a ZIP archive, as .xlsx are. Stored and deflated
// entries only; no passwords.
#pragma once

#include <cstdint>
#include <map>
#include <string>

namespace sing {

// Raw deflate (RFC 1951). False on broken data or if more than limit bytes come out.
bool inflateRaw(const uint8_t* in, size_t size, std::string& out, size_t limit);

class ZipReader {
public:
    bool open(std::string bytes);  // false: not an archive
    bool has(const std::string& name) const { return entries_.count(name) > 0; }
    bool read(const std::string& name, std::string& out) const;  // false: missing or broken

private:
    struct Entry {
        uint32_t offset, packed, size, crc;
        uint16_t method, flags;
    };
    std::string bytes_;
    std::map<std::string, Entry> entries_;
};

}  // namespace sing
