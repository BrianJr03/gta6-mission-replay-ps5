#include "settings/settings.hpp"

using namespace ol;

namespace {

bool haveOwnButtons;

constexpr Setting settings[] = {
    {"own_open_buttons", haveOwnButtons, false},
};

void setButtons() {
    constexpr int32_t l1 = 4; /* in openLeftNames */
    constexpr int32_t r3 = 0; /* in openRightNames */
    if (!haveOwnButtons) {
        config.openLeft = l1;
        config.openRight = r3;
        haveOwnButtons = true;
    }
}

constexpr Item items[] = {
    Choice("Theme", config.theme.accent, accentNames).icon(icons::brush),
    Submenu("Layout", layoutPage).icon(icons::laptop),
    Section("Open menu"),
    Choice("Open menu: left button", config.openLeft, openLeftNames)
        .about("Leonida Enhanced uses R3 with D-pad Right, Left and Up, so leave those to it"),
    Choice("Open menu: right button", config.openRight, openRightNames),
};

} // namespace

const Feature openButtonsFeature = {.settings = settings, .init = setButtons};

const Page settingsPage = {.title = "Settings", .items = items};
