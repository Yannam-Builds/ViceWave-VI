#include "../src/radio/listening.h"
#include <cassert>

int main() {
    using namespace listening;
    assert(choose(true, true, true, true) == Source::Car);
    assert(choose(true, false, true, true) == Source::None);
    assert(choose(false, false, true, true) == Source::Headphones);
    assert(choose(false, false, false, true) == Source::Speaker);
    assert(choose(false, false, false, false) == Source::None);
    // The phone, once picked, comes before any radio around, but never in a car.
    assert(choose(false, false, false, false, true) == Source::Phone);
    assert(choose(false, false, false, true, true) == Source::Phone);
    assert(choose(false, false, true, false, true) == Source::Phone);
    assert(choose(true, false, false, false, true) == Source::None);
    assert(withinRange({0, 0, 0}, {0, 0, 35}, 35));
    assert(!withinRange({0, 0, 0}, {0, 0, 36}, 35));
    {   // The boombox follows its own wheel, and nobody else's.
        using B = BoomboxSwitch;
        B b;
        b.placed(100, B::Tuned::Other, B::Power::Off);                                  // whatever a car's wheel left behind
        assert(b.on && !b.tuned);
        assert(!b.update(100, B::Tuned::Other, B::Power::Off, true) && b.on);           // nothing changed
        assert(!b.update(200, B::Tuned::Ours, B::Power::Unknown, true) && b.on && b.tuned);
        assert(!b.update(200, B::Tuned::Ours, B::Power::On, true) && b.on);
        assert(b.update(200, B::Tuned::Ours, B::Power::Off, true) && !b.on && !b.tuned);    // Turn Off
        assert(!b.update(200, B::Tuned::Ours, B::Power::Off, true) && !b.on);           // it stays off
        assert(b.update(200, B::Tuned::Ours, B::Power::On, true) && b.on && b.tuned);   // Turn On
        assert(b.update(300, B::Tuned::Other, B::Power::Unknown, true) && !b.on);       // another station
        assert(b.update(400, B::Tuned::Ours, B::Power::Unknown, true) && b.on);         // and back
        assert(!b.update(500, B::Tuned::Other, B::Power::Off, false) && b.on);          // a car's wheel, far from it
        assert(!b.update(500, B::Tuned::Other, B::Power::Off, true) && b.on);           // walking back changes nothing
    }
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
    {   // A call: the radio is cut first, the talking is seen a moment later, and it stays down over pauses.
        Talk t;
        assert(!t.update(10, false) && t.level() == 1);
        t.radioCut(10.1);
        assert(t.hushed() && t.update(10.2, false) && t.level() < .2f);
        assert(!t.update(12, true) && !t.update(13.5, false) && t.hushed());
        assert(!t.update(14, true) && t.update(16.1, false) && t.level() == 1);
        t.radioCut(20);                                             // no call after all
        assert(t.update(20.1, false) && t.update(22.6, false) && !t.hushed());
    }
    {   // From Windows to the game's radio and back, never both, never loud in between.
        Handover h;
        assert(!h.silent(0, false, false));                         // nothing to wait for
        assert(h.silent(1, true, false) && h.silent(1.5, true, true) && h.silent(60, true, false) && h.silent(62.9, true, false));
        assert(!h.silent(63.1, true, false));                       // it didn't come: heard after all
        assert(h.silent(64, true, true));
    }
}
