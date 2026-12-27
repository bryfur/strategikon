#include "arsenal.hpp"
#include <algorithm>

namespace arsenal {
const char* const kShipKind[kShipKinds] = {"battleship", "aircraft carrier", "heavy cruiser", "light cruiser", "destroyer", "submarine", "escort"};
namespace {
template <class T> const T* named(const std::vector<T>& v, std::string_view nation, std::string_view id) { for (auto& x : v) if (x.id == id && (x.nation == nation || x.nation == "*")) return &x; return nullptr; }
}  // namespace

const Hull* Data::hull(std::string_view n, std::string_view id) const { return named(hulls, n, id); }
const Gun* Data::gun(std::string_view n, std::string_view id) const { return named(guns, n, id); }
const Engine* Data::engine(std::string_view n, std::string_view id) const { return named(engines, n, id); }
const Frame* Data::frame(std::string_view n, std::string_view id) const { return named(frames, n, id); }
const AeroEngine* Data::aeroOf(std::string_view n, std::string_view id) const { return named(aero, n, id); }
const ShipGun* Data::turret(std::string_view n, std::string_view name) const { for (auto& g : turrets) if (g.nation == n && g.name == name) return &g; return nullptr; }
const NavyFacts& Data::navy(std::string_view n) const { static const NavyFacts none; for (auto& f : navies) if (f.nation == n) return f; return none; }
int Data::yard(std::string_view id) const { for (size_t i = 0; i < yards.size(); ++i) if (yards[i].id == id) return int(i); return -1; }
int Data::slips(int y, int size, int day) const {
    const Yard& q = yards[size_t(y)];
    if (size < 2) return q.slips[size];
    int most = q.slips[2];
    std::vector<std::pair<int, int>> turns;                     // day, one more or one fewer
    for (auto& l : laid) if (l.yard == q.id && slipOf(l.kind, l.tons) == 2 && l.laid <= day + 180) turns.push_back({l.laid, 1}), turns.push_back({l.launched, -1});
    std::sort(turns.begin(), turns.end());
    int n = 0;
    for (auto& t : turns) if (t.first <= day + 180) most = std::max(most, n += t.second);
    return most;
}
int shipKind(std::string_view k) {
    for (int i = 0; i < kShipKinds; ++i) if (k == kShipKind[i]) return i;
    return k == "battlecruiser" ? int(Battleship) : k == "cruiser" || k == "minelaying cruiser" ? int(LightCruiser) : k == "escort carrier" ? int(Carrier) : k == "escort destroyer" || k == "torpedo boat" ? int(Destroyer) : k == "sloop" || k == "corvette" || k == "escort ship" || k == "patrol vessel" ? int(Escort) : -1;
}
const PlaneArms* Data::armsOf(std::string_view n, std::string_view id) const { return named(arms, n, id); }

}  // namespace arsenal
