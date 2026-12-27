#include "world_io.hpp"
#include <fstream>
#include <iterator>

namespace map {
bool World::readTerrain(const std::string& terrain, std::string& error) {
    left = kX0 + east(chart);
    file_ = openSource(terrain);
    std::vector<uint8_t> room;
    const uint8_t* p = file_ ? file_->read(0, sizeof(Header), room) : nullptr;
    sum_ = 0;
    if (!p) { error = "cannot read " + terrain; return false; }
    Header h;
    std::memcpy(&h, p, sizeof h);
    entries_ = std::memcmp(h.magic, strategikon::profile::terrain, 8) ? nullptr : table<Entry>(*file_, h.index, h.count, index_);
    if (!entries_) { error = terrain + " is not a terrain file"; return false; }
    leaf_ = int(h.leaf), count_ = h.count;
    add(entries_, count_ * sizeof(Entry));
    terrain_ = sum_;
    return true;
}

bool World::readVectors(const std::string& path, std::string& error,
                        void (World::*extraTowns)(), std::initializer_list<const char*> rails) {
    const std::vector<uint8_t> b = readWhole(path);
    if (b.size() < 12 || std::memcmp(b.data(), strategikon::profile::vectors, 8)) { error = "cannot read " + path; return false; }
    Reader r{b.data() + 8, b.data() + b.size()};
    for (uint32_t n = r.get<uint32_t>(); n-- && r.ok();) {
        Country c;
        c.id = r.get<uint8_t>(), c.r = r.get<uint8_t>(), c.g = r.get<uint8_t>(), c.b = r.get<uint8_t>();
        c.x = r.get<float>(), c.y = r.get<float>(), c.reach = r.get<float>(), c.name = r.str();
        countries.push_back(std::move(c));
    }
    for (uint32_t n = r.get<uint32_t>(); n-- && r.ok();) {
        Place p;
        p.x = r.get<float>(), p.y = r.get<float>(), p.people = r.get<uint32_t>();
        p.rank = r.get<uint8_t>(), p.capital = r.get<uint8_t>(), p.owner = r.get<uint8_t>(), p.name = r.str();
        p.row = uint32_t(places.size());
        places.push_back(std::move(p));
    }
    if (extraTowns) (this->*extraTowns)();
    std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b) {
        int ra = a.capital ? -1 : a.rank, rb = b.capital ? -1 : b.rank;
        return ra != rb ? ra < rb : a.people > b.people;
    });
    add(b.data(), b.size());
    for (auto& d : detail_) d.squares.resize(size_t(1) << (2 * d.level));
    readLines(r);
    // Railways whose licence asks for sharing alike are kept in files of their own.
    const auto slash = path.rfind('/');
    for (const char* name : rails) {
        std::ifstream g((slash == std::string::npos ? "" : path.substr(0, slash + 1)) + name, std::ios::binary);
        std::vector<uint8_t> more((std::istreambuf_iterator<char>(g)), {});
        if (more.size() < 12 || std::memcmp(more.data(), strategikon::profile::tunnels, 8)) continue;
        add(more.data(), more.size());
        Reader q{more.data() + 8, more.data() + more.size()};
        readLines(q);
        if (!q.ok()) { error = std::string(name) + " is cut short"; return false; }
    }
    ownerSide = r.get<uint32_t>();
    auto z = r.get<uint32_t>();
    if (!ownerSide || ownerSide > 16384 || !r.require(z)) { error = path + " is cut short"; return false; }
    owner.resize(size_t(ownerSide) * ownerSide);
    if (ZSTD_decompress(owner.data(), owner.size(), r.p, z) != owner.size()) { error = path + ": bad ownership grid"; return false; }
    return true;
}

}
