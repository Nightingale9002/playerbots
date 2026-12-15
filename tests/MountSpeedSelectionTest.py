"""Exercise the production mount overloads, spell list and group speed cap."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1] / "playerbot/strategy"
header = (root / "values/MountValues.h").read_text()
values = (root / "values/MountValues.cpp").read_text()
action = (root / "actions/CheckMountStateAction.cpp").read_text()


def section(source, start, end):
    pos = source.index(start)
    return source[pos:source.index(end, pos)]


mount = section(header, "class MountValue\n", "class CurrentMountSpeedValue")
speed = section(values, "uint32 MountValue::GetSpeed", "uint32 MountValue::GetMountSpell")
listing = section(values, "std::vector<MountValue> MountListValue::Calculate()", "uint32 MaxMountSpeedValue")
cap = section(action, "uint32 memberSpeed =", "\n        }")
selection = section(action, "mountList.erase", "if (mountList.empty())")
source = r"""
#include <algorithm>
#include <cassert>
#include <vector>
#include <map>
#include <list>
using uint32 = unsigned;
struct Player;
struct ItemPrototype { uint32 ItemId; };
struct Item { ItemPrototype proto{}; ItemPrototype* GetProto() { return &proto; } };
enum { SPELL_AURA_MOUNTED=1, SPELL_AURA_MOD_FLIGHT_SPEED_MOUNTED,
       SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED, PLAYERSPELL_REMOVED };
struct SpellEntry { uint32 Id, EffectApplyAuraName[3], EffectBasePoints[3]; };
struct Store {
    template<class T> const T* LookupEntry(uint32 id) {
        static const T spells[] = {
            {34767,{1,3},{0,99}}, {2,{1,3},{0,59}}, {3,{1,2},{0,279}}
        };
        for (auto& spell : spells) if (spell.Id == id) return &spell;
        return nullptr;
    }
} sSpellTemplate;
""" + mount + speed + r"""
uint32 MountValue::GetMountSpell(uint32) { return 0; }
struct State { int state; bool disabled; };
using PlayerSpellMap = std::map<uint32,State>;
struct Bot {
    PlayerSpellMap spells{{34767,{}},{2,{}},{3,{}}};
    PlayerSpellMap& GetSpellMap() { return spells; }
} player, *bot=&player;
bool IsPassiveSpell(uint32) { return false; }
#define AI_VALUE2(...) std::list<Item*>{}
struct MountListValue { std::vector<MountValue> Calculate(); };
""" + listing + r"""
#define PAI_VALUE2(type,name,q) (*(q) ? flight : ground)
uint32 limit(bool canFly, uint32 ground, uint32 flight) {
    uint32 maxSpeed=9999;
""" + cap + r"""
    return maxSpeed;
}
int main() {
    const MountValue known(34767u);
    assert(known.GetSpeed(false)==99);
    assert(known.GetSpeed(true)==0);
    for (bool canFly : {false,true}) {
        auto mountList=MountListValue{}.Calculate();
        assert(mountList.size()==3);
""" + selection + r"""
        assert(mountList.size()==(canFly ? 2 : 1));
        assert(mountList.back().GetSpellId()==34767);
        assert(known.TravelSpeed(canFly)==99);
    }
    assert(limit(true,99,59)==99 && limit(true,99,0)==99);
    assert(limit(true,99,279)==279 && limit(false,99,279)==99);
    assert(limit(false,59,0)==9999);
}
"""
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / "mount-test"
    subprocess.run(["g++", "-std=c++17", "-x", "c++", "-", "-o", exe],
                   input=source, text=True, check=True)
    subprocess.run([exe], check=True)
    old = source.split("int main()")[0].replace("GetSpeed(bool canFly) const", "GetSpeed(bool canFly)")
    old += """
int main() {
    const MountValue known(34767u);
    assert(MountValue::GetSpeed(34767u, false)==99);
    assert(known.GetSpeed(false)==0);
}
"""
    subprocess.run(["g++", "-std=c++17", "-x", "c++", "-", "-o", exe],
                   input=old, text=True, check=True)
    subprocess.run([exe], check=True)
    print("Mount list, const overload, epic selection and group cap passed")
