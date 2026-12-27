// One file for a whole game: a header a list can be made from without reading the rest, then parts, each with its length
// and hash. Who makes a part knows what is in it (Campaign::save, Economy::save, Battle::save); the file does not.
#pragma once
#include "profile.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace savefile {

using Signature = std::array<char, 8>;
inline constexpr Signature defaultSignature = [] {
    constexpr char magic[] = STRATEGIKON_SAVE;
    static_assert(sizeof magic == 8);
    Signature id{};
    for (int i = 0; i < 7; ++i) id[i] = magic[i];
    id[7] = '\n';
    return id;
}();

constexpr uint32_t kVersion = 1;                                // of the container; every part has a version of its own

struct Part { std::string name; std::vector<uint8_t> bytes; };  // "theatre", "economy", "battle:Mokra", "battle:sector 3", ...
struct Header {
    uint32_t version = kVersion;
    std::string commit;                                         // of the program that wrote it
    int64_t minutes = 0;                                        // since the scenario epoch
    int64_t written = 0;                                        // seconds since 1970, from the caller: nothing here reads a clock
    std::string line;                                           // for the list: "17 September 1939, before Warsaw"
    std::vector<std::pair<std::string, uint64_t>> parts;        // names and sizes; filled in by write()
};
struct File {
    Header head;
    std::vector<Part> parts;
    const Part* find(const std::string& name) const;            // null when there is none
};

// Under a new name first, then renamed over the old one: a full disk or a crash never costs the last good save.
bool write(const std::string& path, const File& f, std::string& error, const Signature& signature = defaultSignature);
// All or nothing: a file that is cut short, damaged or from a newer program leaves `f` alone. `error` says which.
bool read(const std::string& path, File& f, std::string& error, const Signature& signature = defaultSignature);
bool peek(const std::string& path, Header& h, std::string& error, const Signature& signature = defaultSignature);                      // only the header, checked by its own hash

std::vector<uint8_t> pack(const File& f, const Signature& signature = defaultSignature);
bool unpack(const std::vector<uint8_t>& bytes, File& f, std::string& error, const Signature& signature = defaultSignature);
uint64_t hash(const uint8_t* p, size_t n);

}  // namespace savefile
