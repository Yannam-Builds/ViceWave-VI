#include "../src/listening.h"
#include <cassert>

int main() {
    using namespace listening;
    assert(choose(true, true, true, true) == Source::Car);
    assert(choose(true, false, true, true) == Source::None);
    assert(choose(false, false, true, true) == Source::Headphones);
    assert(choose(false, false, false, true) == Source::Speaker);
    assert(choose(false, false, false, false) == Source::None);
    assert(withinRange({0, 0, 0}, {0, 0, 35}, 35));
    assert(!withinRange({0, 0, 0}, {0, 0, 36}, 35));
    assert(expandCard(true, 12, 10));
    assert(expandCard(false, 9.9, 10));
    assert(!expandCard(false, 10, 10));

    // Falloff: full beside the prop, silent past the edge, quieter and duller in between.
    const auto at = speaker({0, 0, 0}, {0, 0.5f, 0}, 0, 35, 1);
    const auto mid = speaker({0, 0, 0}, {0, 17.5f, 0}, 0, 35, 1);
    const auto out = speaker({0, 0, 0}, {0, 36, 0}, 0, 35, 1);
    assert(at.left > 0.95f && at.right > 0.95f && at.cutoff > 17000);
    assert(mid.left < at.left && mid.cutoff < 5000 && mid.cutoff > 3000);
    assert(out.left == 0 && out.right == 0);
    // Prop volume scales it.
    assert(speaker({0, 0, 0}, {0, 0.5f, 0}, 0, 35, 0.3f).left < 0.31f);
    // Facing north (heading 0), a prop to the east is louder on the right.
    const auto east = speaker({0, 0, 0}, {10, 0, 0}, 0, 35, 1);
    assert(east.right > east.left);
    // Turned around (heading 180) it moves to the left.
    const auto behind = speaker({0, 0, 0}, {10, 0, 0}, 180, 35, 1);
    assert(behind.left > behind.right);
}
