#include "../src/phone/headphones_guard.h"
#include <cstdio>
#include <vector>
using namespace headphones_guard;
int fails = 0;
#define CHECK(x) do { if (!(x)) { ++fails; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
int takes = 0; std::vector<uint32_t> off;
int main() {
    alignas(16) static uint8_t me[0x100]{}, other[0x100]{};
    uint8_t myLook[16]{}, otherLook[16]{};
    const uint32_t a = 0x60012, b = 0x60013;
    memcpy(me + 0x9c, &a, 4); memcpy(other + 0x9c, &b, 4);
    uintptr_t p = reinterpret_cast<uintptr_t>(me) | 3; memcpy(myLook + 8, &p, 8);   // the game keeps flags in the low bits
    p = reinterpret_cast<uintptr_t>(other); memcpy(otherLook + 8, &p, 8);
    take = [](uint8_t*, void*) { ++takes; };
    category = [](uint8_t*, uint32_t c, uint8_t, uint32_t, void*) { off.push_back(c); };
    categories = [](uint8_t*, const List* l, uint32_t, void*) { off.insert(off.end(), l->data, l->data + l->count); };
    const uint32_t hat = 0x1234, phones = 0xBCC9A791;
    const uint32_t both[] = {hat, phones, 0x77}, only[] = {phones};
    const List l3{both, 3, 3}, l1{only, 1, 1};
    // Down: everything goes through.
    onTake(me, nullptr); onCategory(myLook, phones, 0, 0, nullptr); onCategories(myLook, &l3, 0, nullptr);
    CHECK(takes == 1); CHECK((off == std::vector<uint32_t>{phones, hat, phones, 0x77}));
    owner = a; off.clear();
    onTake(me, nullptr); onCategory(myLook, phones, 0, 0, nullptr); onCategories(myLook, &l1, 0, nullptr);
    CHECK(takes == 1); CHECK(off.empty());
    onCategories(myLook, &l3, 0, nullptr); onCategory(myLook, hat, 0, 0, nullptr);
    CHECK((off == std::vector<uint32_t>{hat, 0x77, hat}));
    off.clear();   // other people's headphones are theirs
    onTake(other, nullptr); onCategory(otherLook, phones, 0, 0, nullptr); onCategories(otherLook, &l3, 0, nullptr);
    CHECK(takes == 2); CHECK(off.size() == 4);
    std::vector<uint32_t> many(80, phones); const List big{many.data(), 80, 80}; off.clear();
    onCategories(myLook, &big, 0, nullptr); CHECK(off.size() == 80);
    CHECK(kept[0] == 1 && kept[1] == 1 && kept[2] == 2);
    printf(fails ? "%d failed\n" : "headphones guard: all passed\n", fails);
    return fails != 0;
}
