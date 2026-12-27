#include "states/states.hpp"
#include "states/phrase.hpp"
namespace states {
std::string States::the(int p) const { return data->powers[size_t(p)].name; }
std::string States::The(int p) const { return the(p); }
std::string States::does(int p, const std::string& rest) const { return p == player ? "We" + phrase::ours(rest) : The(p) + rest; }
bool States::receivesBriefs() const { return player >= 0; }
std::string States::told(const std::string& text) const { return player < 0 ? text : phrase::toUs(text, the(player)); }

std::vector<int> States::rowsOf(const std::vector<uint32_t>& saved, int which, bool names) const {
    const auto rows = rowsNamed(which);
    std::vector<int> at;
    if (!names) {
        for (size_t i = 0; i < rows.size(); ++i) at.push_back(int(i));
        return at;
    }
    std::map<uint32_t, int> byName;
    for (size_t i = 0; i < rows.size(); ++i) byName[rows[i]] = int(i);
    for (auto key : saved) {
        const auto it = byName.find(key);
        at.push_back(it == byName.end() ? -1 : it->second);
    }
    return at;
}
}
