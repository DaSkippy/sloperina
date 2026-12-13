// Host test for the cucco trail's switched-on cuccos: at most four, the oldest dropped for a fifth,
// one switched off taking the last one's place (which then decides who is dropped next).
#include <cassert>
#include <cstdio>
#include <initializer_list>

#include "fakes/fake_memory.hpp"
#include "features/views/trail.hpp"
#include "game/builds.hpp"
#include "game/env.hpp"
#include "render/overlay3d.hpp"

using namespace gz;

namespace {

void expect(std::initializer_list<uptr> on, std::initializer_list<uptr> off) {
  auto& t = features::trail_feature();
  for (const uptr a : on)
    assert(t.own(a));
  for (const uptr a : off)
    assert(!t.own(a));
}

}  // namespace

int main() {
  // a game whose actors can't be read: no instance ids nor pack names to keep
  static test::FakeMemory mem;
  game::set_active_env({&mem, 0x10000000, &game::kBuilds[1]});
  auto& t = features::trail_feature();
  assert(!t.available());
  t.toggle(0);  // none
  expect({}, {0, 1});
  for (const uptr a : {uptr{0x100}, uptr{0x200}, uptr{0x300}, uptr{0x400}})
    t.toggle(a);
  expect({0x100, 0x200, 0x300, 0x400}, {0});
  t.toggle(0x500);  // the oldest goes
  expect({0x200, 0x300, 0x400, 0x500}, {0x100});
  t.toggle(0x300);  // off: the last takes its place
  expect({0x200, 0x400, 0x500}, {0x300});
  t.toggle(0x600);
  t.toggle(0x700);  // drops 0x200
  expect({0x400, 0x500, 0x600, 0x700}, {0x200});
  t.toggle(0x800);  // drops 0x500, which sits where 0x300 was
  expect({0x400, 0x600, 0x700, 0x800}, {0x500});
  t.toggle(0x900);  // then 0x400
  expect({0x600, 0x700, 0x800, 0x900}, {0x400});
  t.toggle(0x900);
  t.toggle(0x600);
  expect({0x700, 0x800}, {0x600, 0x900});
  t.toggle(0x700);
  t.toggle(0x800);
  expect({}, {0x700, 0x800, 0});
  // nothing caught: nothing drawn
  static render::Overlay3DList list{};
  render::Overlay3D ov(list);
  t.on_overlay(ov);
  assert(list.lines.empty() && list.tris.empty());
  game::set_active_env({});
  std::puts("test_trail_cuccos: ok");
  return 0;
}
