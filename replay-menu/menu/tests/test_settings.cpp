#include "check.hpp"
#include "game.hpp"

#include "ol/ol.hpp"

using namespace ol;

TEST(layoutChangesApplyAndSave) {
    test::start();
    test::frames(3);
    test::press(buttons::l1 | buttons::r3);
    CHECK(test::choose("Settings"));
    CHECK(test::choose("Layout"));
    CHECK(test::select("Menu scale"));
    test::press(buttons::padRight);
    CHECK_EQUAL(config.theme.scale, 120);
    test::press(buttons::l1 | buttons::r3);
    CHECK(test::game.saved.find("menu_scale=120\n") != std::string::npos);
}
