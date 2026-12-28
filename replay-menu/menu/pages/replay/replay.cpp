#include "replay/replay.hpp"

#include "replay/menu_link.h"

using namespace ol;

namespace {

/* The program finds it here through addresses::replayLink, and writes its side from outside the game at any time. */
menu_link link;

template <typename T> T load(const T &field) {
    return __atomic_load_n(&field, __ATOMIC_ACQUIRE);
}

constexpr uint64_t second = 1'000'000; /* microseconds */

/* --- Is the program there? ------------------------------------------------------------------------ */

uint32_t lastBeat;
uint64_t lastBeatAt;
bool everSeen;

bool isWaiting; /* for an answer */

/* It stands still while it does something for us, such as loading a car. */
bool isRunning() {
    const uint64_t patience = (isWaiting ? 60 : 5) * second;
    return everSeen && clockMicroseconds() - lastBeatAt < patience;
}

void watchBeat() {
    const uint32_t beat = load(link.beat);
    if (beat != lastBeat) {
        lastBeat = beat;
        lastBeatAt = clockMicroseconds();
        everSeen = true;
    }
}

/* --- Messages ------------------------------------------------------------------------------------- */

char message[MENU_TEXT];
uint64_t messageAt;
bool hasMessage;

/* The game's help box may be taken for a moment, so it is tried again for some seconds. */
void showMessage() {
    if (hasMessage && (showHelp(message) || clockMicroseconds() - messageAt > 10 * second)) {
        hasMessage = false;
    }
}

/* --- Requests ------------------------------------------------------------------------------------- */

constexpr const char *notRunning =
    "The mission-replay program is not running. Start mission-replay in Payload Manager, then come back here.";

void ask(uint32_t what, uint32_t key) {
    if (!menu::addresses::replayLink.isKnown()) {
        say("This works in GTA VI 01.003.001 only.");
    } else if (!isRunning()) {
        say(notRunning);
    } else if (isWaiting) {
        say("Still busy with what you asked before.");
    } else {
        link.what = what;
        link.key = key;
        __atomic_store_n(&link.asked, link.asked + 1, __ATOMIC_RELEASE);
        isWaiting = true;
    }
}

void watchAnswer() {
    if (!isWaiting) {
        return;
    }
    if (load(link.answered) == link.asked) {
        isWaiting = false;
        char text[MENU_TEXT];
        copyText(text, link.answer);
        say(text);
    } else if (!isRunning()) {
        isWaiting = false;
        say(notRunning);
    }
}

/* --- State ---------------------------------------------------------------------------------------- */

/* In the order of Phase in the program's session.h. */
constexpr const char *phaseNames[] = {
    "Ready", "Opening it", "Coming up", "Go to the marker", "Playing", "Putting back", "Checking", "Switching",
};

void updateState() {
    if (!isRunning()) {
        TextWriter(replayStateText, MENU_TEXT).append(notRunning);
    } else {
        copyText(replayStateText, MENU_TEXT, link.state, textLength(link.state));
        if (!isWaiting) {
            switchesForYou = load(link.auto_switch) != 0;
        }
    }
}

/* --- Missions ------------------------------------------------------------------------------------- */

menu_mission missions[MENU_MISSIONS];
char notes[MENU_MISSIONS][120];
Item rows[MENU_MISSIONS];
int32_t missionCount;

constexpr int32_t chapterCount = 6; /* the last is for what is in none */
constexpr const char *chapterNames[chapterCount] = {
    "Chapter 1: Just Like Paradise", "Chapter 2: Paradise Lost",        "Chapter 3: Tits Ass Drug Money",
    "Chapter 4: Vice City, Baby",    "Chapter 5: Top of the World, Ma", "Other",
};
Page chapterPages[chapterCount];
Item chapterRows[chapterCount];
uint32_t missionList; /* the number of the list in `missions` */

void startReplay(const Item &item) {
    ask(MENU_REPLAY, item.context<menu_mission>().key);
}

Item rowOf(const menu_mission &mission, char (&note)[120]) {
    TextWriter out(note);
    if (mission.who != MENU_WHO_EITHER) {
        out.append("Played as ", mission.who == MENU_WHO_JASON ? "Jason" : "Lucia", ". ");
    }
    if (mission.area != 0) {
        out.append("Its marker comes only when you are near its place. ");
    }
    out.append("Cross opens it again.");
    const uint32_t icon = mission.who == MENU_WHO_JASON   ? icons::letterJ
                          : mission.who == MENU_WHO_LUCIA ? icons::letterL
                                                          : icons::lettersJl;
    return Action(mission.title, startReplay).with(&mission).about(note).icon(icon);
}

int32_t chapterOf(const menu_mission &mission) {
    return mission.chapter >= 1 && mission.chapter < chapterCount ? mission.chapter - 1 : chapterCount - 1;
}

void showRows() {
    if (missionCount == 0) {
        chapterRows[0] = Info("No missions to show yet", [](TextWriter & /*out*/) {}).about(replayStateText);
        missionsPage.items = {chapterRows, 1};
        return;
    }
    int32_t used = 0;
    int32_t chapters = 0;
    for (int32_t chapter = 0; chapter < chapterCount; chapter++) {
        const int32_t first = used;
        for (int32_t i = 0; i < missionCount; i++) {
            if (chapterOf(missions[i]) == chapter) {
                rows[used] = rowOf(missions[i], notes[i]);
                used++;
            }
        }
        Page &page = chapterPages[chapter];
        page.title = chapterNames[chapter];
        page.items = {rows + first, used - first};
        if (used > first) {
            chapterRows[chapters] = Submenu(chapterNames[chapter], page).icon(icons::raceFlag);
            chapters++;
        }
    }
    missionsPage.items = {chapterRows, chapters};
}

/* Takes over a new list, unless the program is writing it just now. */
void updateMissions() {
    const uint32_t list = load(link.list);
    const uint32_t size = load(link.count);
    if (list == 0 || list == missionList || size > MENU_MISSIONS) {
        return;
    }
    __builtin_memcpy(missions, link.missions, size * sizeof(menu_mission));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (load(link.list) != list) {
        missionList = 0; /* the rest of this frame has a mix, but the next one gets it whole */
        missionCount = 0;
    } else {
        missionList = list;
        missionCount = static_cast<int32_t>(size);
    }
    for (menu_mission &mission : missions) {
        mission.title[MENU_TITLE - 1] = '\0';
    }
    showRows();
}

/* --- Every frame ---------------------------------------------------------------------------------- */

/* The program can only write to pages that the game has used. */
void touchPages() {
    constexpr size_t page = 0x1000;
    const auto *const bytes = reinterpret_cast<const volatile uint8_t *>(&link);
    for (size_t at = 0; at < sizeof link; at += page) {
        static_cast<void>(bytes[at]);
    }
    static_cast<void>(bytes[sizeof link - 1]);
}

void start() {
    __builtin_memset(&link, 0, sizeof link);
    lastBeat = 0;
    lastBeatAt = 0;
    everSeen = false;
    isWaiting = false;
    hasMessage = false;
    missionCount = 0;
    missionList = 0;
    showRows();
    if (menu::addresses::replayLink.isKnown()) {
        __atomic_store_n(&link.magic, MENU_LINK_MAGIC, __ATOMIC_RELEASE);
        memory::write<uintptr_t>(menu::addresses::replayLink.get(), reinterpret_cast<uintptr_t>(&link));
    }
}

/* Also while the game loads: the program goes on then. */
void update() {
    touchPages();
    watchBeat();
    watchAnswer();
    updateState();
    /* The rows must not change under the player's cursor. */
    if (!isMenuOpen() || missionCount == 0) {
        updateMissions();
    }
}

} // namespace

char replayStateText[MENU_TEXT];
bool switchesForYou = true;

void setSwitchesForYou() {
    ask(MENU_AUTO_SWITCH, switchesForYou ? 1 : 0);
}

void writeReplayState(TextWriter &out) {
    const uint32_t phase = load(link.phase);
    if (!isRunning()) {
        out.append("Not running");
    } else if (isWaiting) {
        out.append("Working on it");
    } else if (load(link.world) == 0) {
        out.append("Waiting");
    } else if (phase < static_cast<uint32_t>(count(phaseNames))) {
        out.append(phaseNames[phase]);
    }
}

void say(const char *text) {
    copyText(message, text);
    messageAt = clockMicroseconds();
    hasMessage = true;
}

void cancelReplay() {
    ask(MENU_CANCEL, 0);
}

void unlockDoors() {
    ask(MENU_DOORS, 0);
}

void moveAhead() {
    ask(MENU_STEP, 0);
}

void bringPartner() {
    ask(MENU_PARTNER, 0);
}

void bringCar() {
    ask(MENU_CAR, 0);
}

const Feature replayFeature = {.init = start, .background = update, .frame = showMessage};

Page missionsPage = {
    .title = "Replay a mission",
    .items = {chapterRows, 1},
    .opened =
        [](const Page & /*page*/) {
            updateMissions();
            showRows();
        },
    .keepsRows = true,
};
