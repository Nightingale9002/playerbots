// Standalone smoke test. Link ArenaModel.cpp and libcrypto. Arguments are
// publisher outputs for shadow, active and off, then an invalid file.
// Optional last argument is a six-role package (first two are then legacy).
#include "../playerbot/ArenaModel.h"
#include <iostream>
#include <stdexcept>

using namespace ai::arena_model;

static void Check(bool ok)
{
    if (!ok)
        throw std::runtime_error("arena model check failed");
}

int main(int argc, char** argv)
{
    Check(argc == 5 || argc == 6);
    ModelFile store;
    Check(!store.Pin());
    Check(store.Refresh(argv[1]));
    auto first = store.Pin();
    Check(first && first->shadow && !store.Refresh(argv[1]));
    Check(store.Refresh(argv[2]));
    auto second = store.Pin();
    Check(second && !second->shadow && first->shadow && first->digest != second->digest);
    bool rejected = false;
    try { store.Refresh(argv[4]); }
    catch (std::exception const&) { rejected = true; }
    Check(rejected && store.Pin() == second);
    Check(store.Refresh(argv[1]) && store.Pin()->digest == first->digest);
    Check(store.Refresh(argv[3]) && !store.Pin() && second->epoch > 0);
    std::mt19937 rng(41);
    std::vector<float> scratch;
    Features x{};
    Check(second->Choose(Role::FrostMage, x, {}, rng, scratch) == 0);
    Check(second->Choose(Role::SubtletyRogue, x, {120}, rng, scratch) == 120);
    if (argc == 6)
    {
        Check(!second->ExtendedActions() && !second->Has(Role::SoulLinkWarlock));
        Check(store.Refresh(argv[5]));
        auto six = store.Pin();
        Check(six && six->ExtendedActions());
        for (unsigned i = 0; i < static_cast<unsigned>(Role::Count); ++i)
            Check(six->Has(static_cast<Role>(i)));
        Check(store.Refresh(argv[1]) && !store.Pin()->ExtendedActions());
        Check(six->Has(Role::SoulLinkWarlock));
    }
    std::cout << "round trip ok, epoch " << first->epoch << '\n';
}
