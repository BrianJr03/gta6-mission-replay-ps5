#include "check.hpp"
#include "game.hpp"

#include "replay/menu_link.h"
#include "settings/settings.hpp"

#include "ol/ol.hpp"

#include <cstring>

using namespace ol;

namespace {

constexpr uint32_t openButtons = buttons::l1 | buttons::r3;

uintptr_t place; /* MENU_LINK_AT in the game */

menu_link &theLink() {
    return *reinterpret_cast<menu_link *>(place);
}

/* As the program does it in core/menu_link.c. */
void beat(uint32_t phase, const char *state) {
    theLink().beat++;
    theLink().world = 1;
    theLink().phase = phase;
    std::strcpy(theLink().state, state);
}

void answer(uint32_t ok, const char *text) {
    std::strcpy(theLink().answer, text);
    theLink().ok = ok;
    theLink().answered = theLink().asked;
}

void giveMissions(int32_t count, uint8_t chapter = 1) {
    theLink().list = 0;
    for (int32_t i = 0; i < count; i++) {
        menu_mission &mission = theLink().missions[i];
        mission = {.key = 0x100U + static_cast<uint32_t>(i),
                   .who = static_cast<uint8_t>(i % 3),
                   .marks = 0,
                   .chapter = chapter,
                   .state = MENU_CAN_REPLAY,
                   .title = {}};
        TextWriter(mission.title).append("Mission number ", i);
    }
    theLink().count = static_cast<uint32_t>(count);
    static uint32_t list = 100;
    theLink().list = ++list;
}

void start(const char *settings = nullptr) {
    place = 0;
    test::start(settings);
    test::put(menu::addresses::replayLink, &place);
}

void openMenu() {
    test::press(openButtons);
}

void seconds(int32_t count) {
    for (int32_t i = 0; i < count * 10; i++) {
        test::game.clock += 100'000;
        test::frame();
    }
}

} // namespace

TEST(opensWithButtonsThatLeonidaLeavesFree) {
    test::start();
    test::frames(3);
    test::press(buttons::r3 | buttons::padRight);
    CHECK(!isMenuOpen());
    openMenu();
    CHECK(isMenuOpen());
    openMenu();
    CHECK(!isMenuOpen());
    CHECK(test::game.saved.find("own_open_buttons=1\n") != std::string::npos);
    CHECK(test::game.saved.find("open_left=4\n") != std::string::npos);
}

TEST(keepsButtonsThatThePlayerChose) {
    test::start("own_open_buttons=1\nopen_left=5\nopen_right=1\n");
    test::frames(3);
    test::press(buttons::l2 | buttons::r1);
    CHECK(isMenuOpen());
}

TEST(saysWhenTheProgramIsNotThere) {
    start();
    test::frames(3);
    openMenu();
    CHECK(test::shows("Not running"));
    CHECK(test::choose("Bring my car to me"));
    test::frames(3);
    CHECK(test::game.help.find("not running") != std::string::npos);
    CHECK(theLink().asked == 0);
}

TEST(tellsTheProgramWhereItIs) {
    start();
    test::frames(3);
    CHECK(place != 0);
    CHECK_EQUAL(theLink().magic, MENU_LINK_MAGIC);
}

TEST(startsAMission) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    giveMissions(102);
    test::frames(3);
    openMenu();
    CHECK(test::shows("Ready"));
    CHECK(test::choose("Replay a mission"));
    CHECK(test::choose("Chapter 1: Just Like Paradise"));
    CHECK(test::shows("/102<"));
    CHECK(test::choose("Mission number 101"));
    CHECK_EQUAL(theLink().asked, 1U);
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_REPLAY));
    CHECK_EQUAL(theLink().key, 0x100U + 101U);
    CHECK(test::choose("Mission number 3")); /* before the answer */
    CHECK_EQUAL(theLink().asked, 1U);
    seconds(20); /* the program is busy with it */
    answer(1, "Its marker is coming up on your map.");
    beat(2, "Its marker is coming up on your map.");
    test::frames(3);
    CHECK_EQUAL(test::game.help, "Its marker is coming up on your map.");
    CHECK(test::choose("Mission number 3"));
    CHECK_EQUAL(theLink().asked, 2U);
}

TEST(asksForEachHelp) {
    start();
    test::frames(3);
    beat(3, "Go to the marker.");
    openMenu();
    CHECK(test::shows("Go to the marker"));
    const struct {
        const char *label;
        uint32_t what;
    } helps[] = {
        {"Cancel the replay", MENU_CANCEL}, {"Unlock doors near me", MENU_DOORS},
        {"Move me 2 m ahead", MENU_STEP},   {"Bring my partner to me", MENU_PARTNER},
        {"Bring my car to me", MENU_CAR},
    };
    for (const auto &help : helps) {
        beat(3, "Go to the marker.");
        CHECK(test::choose(help.label));
        CHECK_EQUAL(theLink().what, help.what);
        answer(0, help.label);
        test::frames(3);
        CHECK_EQUAL(test::game.help, help.label);
    }
}

TEST(noticesWhenTheProgramStops) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    giveMissions(3);
    test::frames(3);
    openMenu();
    CHECK(test::shows("Ready"));
    seconds(6);
    CHECK(test::shows("Not running"));
    beat(0, "Pick a mission.");
    test::frames(3);
    CHECK(test::shows("Ready"));
    CHECK(test::choose("Move me 2 m ahead"));
    seconds(62); /* no answer at all */
    CHECK(test::game.help.find("not running") != std::string::npos);
}

TEST(leavesTheListAloneWhileItIsOpen) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    openMenu();
    CHECK(test::choose("Replay a mission"));
    CHECK(test::shows("No missions to show yet"));
    giveMissions(5);
    test::frames(3);
    CHECK(test::choose("Chapter 1: Just Like Paradise"));
    CHECK(test::shows("Mission number 4"));
    CHECK(test::select("Mission number 4"));
    giveMissions(2);
    test::frames(3);
    CHECK(test::shows("Mission number 4"));
    test::press(buttons::circle);
    test::press(buttons::circle);
    CHECK(test::choose("Replay a mission"));
    CHECK(test::choose("Chapter 1: Just Like Paradise"));
    CHECK(!test::shows("Mission number 4"));
    CHECK(test::shows("Mission number 1"));
}

TEST(sortsTheMissionsByChapter) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    giveMissions(9);
    for (int32_t i = 0; i < 9; i++) {
        constexpr uint8_t chapters[] = {4, 2, 0, 2, 4, 200, 1, 4, 2};
        theLink().missions[i].chapter = chapters[i];
    }
    test::frames(3);
    openMenu();
    CHECK(test::choose("Replay a mission"));
    CHECK(test::shows("Chapter 1: Just Like Paradise"));
    CHECK(!test::shows("Chapter 3"));
    CHECK(!test::shows("Chapter 5"));
    CHECK(!test::shows("Unfinished missions"));
    CHECK(test::choose("Chapter 4: Vice City, Baby"));
    CHECK(test::shows("Mission number 0"));
    CHECK(test::shows("/3<"));
    CHECK(!test::shows("Mission number 1"));
    CHECK(test::choose("Mission number 7"));
    CHECK_EQUAL(theLink().key, 0x107U);
    answer(1, "Good.");
    test::frames(3);
    test::press(buttons::circle);
    CHECK(test::choose("Other"));
    CHECK(test::shows("Mission number 2"));
    CHECK(test::shows("Mission number 5"));
}

TEST(asksWhetherToSwitch) {
    start();
    test::frames(3);
    theLink().auto_switch = 1;
    beat(0, "Pick a mission.");
    test::frames(3);
    openMenu();
    CHECK(test::choose("Switch character for me"));
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_AUTO_SWITCH));
    CHECK_EQUAL(theLink().key, 0U);
    theLink().auto_switch = 0;
    answer(1, "You switch yourself now.");
    test::frames(3);
    CHECK(test::choose("Switch character for me"));
    CHECK_EQUAL(theLink().key, 1U);
    answer(0, "The choice could not be saved.");
    test::frames(3);
    CHECK(test::choose("Switch character for me")); /* still off, as the program says */
    CHECK_EQUAL(theLink().key, 1U);
    answer(1, "On.");
    beat(7, "Switching to Lucia, then the mission opens.");
    test::frames(3);
    CHECK(test::shows("Switching"));
}

TEST(showsUnfinishedMissionsAndAsksForThem) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    test::frames(3);
    openMenu();
    CHECK(test::choose("Show unfinished missions"));
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_UNFINISHED));
    CHECK_EQUAL(theLink().key, 1U);
    giveMissions(4);
    theLink().missions[3].chapter = 5;
    theLink().missions[3].state = MENU_NOT_FINISHED;
    theLink().missions[1].state = MENU_NOT_FINISHED;
    theLink().missions[2].state = MENU_NO_DATA;
    theLink().unfinished = 1;
    answer(1, "The lists now show every mission.");
    test::frames(3);
    CHECK(test::choose("Replay a mission"));
    CHECK(test::choose("Chapter 1: Just Like Paradise"));
    CHECK(test::shows("Mission number 0"));
    CHECK(!test::shows("Mission number 1"));
    CHECK(!test::shows("Mission number 2"));
    test::press(buttons::circle);
    CHECK(!test::shows("Chapter 5")); /* nothing finished in it */
    CHECK(test::choose("Unfinished missions"));
    CHECK(test::shows("Chapter 1: Just Like Paradise"));
    CHECK(test::shows("Chapter 5: Top of the World, Ma"));
    CHECK(test::shows("Mission number 3"));
    CHECK(!test::shows("Mission number 0"));
    CHECK(test::shows("No replay"));
    const uint32_t asked = theLink().asked;
    test::choose("Mission number 2");
    CHECK_EQUAL(theLink().asked, asked);
    CHECK(test::choose("Mission number 1"));
    CHECK_EQUAL(theLink().asked, asked + 1);
    CHECK_EQUAL(theLink().key, 0x101U);
    answer(0, "Not finished yet.");
    test::frames(3);
    CHECK(test::choose("Mission number 1"));
    CHECK_EQUAL(theLink().asked, asked + 2);
}

TEST(keepsFavoritesByChapter) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    giveMissions(4);
    theLink().missions[0].chapter = 2;
    theLink().missions[1].chapter = 4;
    theLink().missions[1].marks = MENU_MARK_FAVORITE;
    theLink().missions[3].state = MENU_NOT_FINISHED;
    test::frames(3);
    openMenu();
    CHECK(test::choose("Replay a mission"));
    CHECK(test::choose("Favorites"));
    CHECK(test::shows("Chapter 4: Vice City, Baby"));
    CHECK(test::shows("Mission number 1"));
    CHECK(!test::shows("Mission number 0"));
    test::press(buttons::circle);
    CHECK(test::choose("Chapter 2: Paradise Lost"));
    CHECK(test::select("Mission number 0"));
    test::press(buttons::padRight);
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_FAVORITE));
    CHECK_EQUAL(theLink().key, 0x100U);
    CHECK(test::shows("Favorite"));
    answer(1, "Added to your favorites.");
    test::frames(3);
    test::press(buttons::cross); /* still replays */
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_REPLAY));
    CHECK_EQUAL(theLink().key, 0x100U);
    answer(1, "Good.");
    test::frames(3);
    test::press(buttons::circle);
    CHECK(test::choose("Favorites"));
    CHECK(test::shows("Chapter 2: Paradise Lost"));
    CHECK(test::shows("Mission number 0"));
    CHECK(test::select("Mission number 1"));
    test::press(buttons::padLeft);
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_NO_FAVORITE));
    CHECK_EQUAL(theLink().key, 0x101U);
    answer(0, "The favorite could not be saved."); /* so it stays */
    test::frames(3);
    test::press(buttons::circle);
    CHECK(test::choose("Favorites"));
    CHECK(test::shows("Mission number 1"));
    CHECK(test::select("Mission number 1"));
    test::press(buttons::padLeft);
    answer(1, "Taken out of your favorites.");
    test::frames(3);
    test::press(buttons::circle);
    CHECK(test::choose("Favorites"));
    CHECK(!test::shows("Mission number 1"));
    CHECK(!test::shows("Chapter 4"));
}

TEST(saysHowToMarkAFavorite) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    giveMissions(2);
    test::frames(3);
    openMenu();
    CHECK(test::choose("Replay a mission"));
    CHECK(test::choose("Favorites"));
    CHECK(test::shows("No favorites yet"));
}

TEST(namesTheMissionThatIsPlayed) {
    start();
    test::frames(3);
    std::strcpy(theLink().mission, "Read the Label");
    beat(4, "Playing Read the Label.");
    test::frames(3);
    openMenu();
    CHECK(test::shows(">Playing Read the Label<"));
    std::strcpy(theLink().mission, "Hit Payday Loans Store - Southside");
    beat(4, "Playing.");
    test::frames(3);
    CHECK(test::shows(">Playing<"));
}

TEST(asksForARandomEvent) {
    start();
    test::frames(3);
    beat(0, "Pick a mission.");
    test::frames(3);
    openMenu();
    CHECK(test::choose("Waypoint to a random event"));
    CHECK_EQUAL(theLink().what, static_cast<uint32_t>(MENU_EVENT));
}

TEST(worksInAGameVersionWithoutThePlace) {
    test::start();
    test::frames(3);
    openMenu();
    CHECK(test::choose("Move me 2 m ahead"));
    test::frames(3);
    CHECK(test::game.help.find("01.003.001") != std::string::npos);
}
