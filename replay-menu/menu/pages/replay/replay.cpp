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
    "The GTA Replay program is not running. Start GTA Replay in Payload Manager, then come back here.";

/* False when it could not be asked for. */
bool ask(uint32_t what, uint32_t key) {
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
        return true;
    }
    return false;
}

/* Takes the mark back when the program did not. */
void endFavorite(bool isDone);

void watchAnswer() {
    if (!isWaiting) {
        return;
    }
    if (load(link.answered) == link.asked) {
        isWaiting = false;
        endFavorite(load(link.ok) != 0);
        char text[MENU_TEXT];
        copyText(text, link.answer);
        say(text);
    } else if (!isRunning()) {
        isWaiting = false;
        endFavorite(false);
        say(notRunning);
    }
}

/* --- State ---------------------------------------------------------------------------------------- */

/* In the order of Phase in the program's session.h. */
constexpr const char *phaseNames[] = {
    "Ready", "Opening it", "Coming up", "Go to the marker", "Playing", "Putting back", "Checking", "Switching",
};

constexpr uint32_t playingPhase = 4;
constexpr size_t longestStatusName = 24;

void updateState() {
    if (!isRunning()) {
        TextWriter(replayStateText, MENU_TEXT).append(notRunning);
    } else {
        copyText(replayStateText, MENU_TEXT, link.state, textLength(link.state));
        if (!isWaiting) {
            switchesForYou = load(link.auto_switch) != 0;
            showsUnfinished = load(link.unfinished) != 0;
        }
    }
}

/* --- Missions ------------------------------------------------------------------------------------- */

menu_mission missions[MENU_MISSIONS];
char notes[MENU_MISSIONS][120];
int32_t favorites[MENU_MISSIONS]; /* an index into favoriteNames for each */
Item rows[MENU_MISSIONS];
constexpr const char *favoriteNames[] = {"-", "Favorite", nullptr};
int32_t asksFavorite = -1; /* the mission whose mark was asked for, until the answer */
int32_t missionCount;

constexpr int32_t chapterCount = 7; /* the last is for what is in none */
constexpr const char *chapterNames[chapterCount] = {
    "Chapter 1: Just Like Paradise",
    "Chapter 2: Paradise Lost",
    "Chapter 3: Tits Ass Drug Money",
    "Chapter 4: Vice City, Baby",
    "Chapter 5: Top of the World, Ma",
    "Strangers and side jobs",
    "Other",
};
Page chapterPages[chapterCount];
Item chapterRows[chapterCount + 2];                    /* and the favorites and the unfinished ones */
Item unfinishedRows[MENU_MISSIONS + chapterCount + 1]; /* with headings */
Item favoriteRows[MENU_MISSIONS + chapterCount];       /* with a heading for each chapter */
uint32_t missionList;                                  /* the number of the list in `missions` */

void endFavorite(bool isDone) {
    if (asksFavorite >= 0 && !isDone) {
        favorites[asksFavorite] = favorites[asksFavorite] != 0 ? 0 : 1;
    }
    asksFavorite = -1;
}

void startReplay(const Item &item) {
    ask(MENU_REPLAY, item.context<menu_mission>().key);
}

void writeNoReplay(TextWriter &out) {
    out.append("No replay");
}

/* The icons of a row without and with the mark, for each of MENU_WHO_ and for one that is not finished. */
constexpr Icon rowIcons[][2] = {
    {{.texture = icons::lettersJl}, {.texture = icons::star}},
    {{.texture = icons::letterJ}, {.texture = icons::star}},
    {{.texture = icons::letterL}, {.texture = icons::star}},
    {{.texture = icons::starOutline}, {.texture = icons::star}},
};
constexpr int32_t unfinishedIcons = 3;

void changeFavorite(const Item &item) {
    const auto &mission = item.context<menu_mission>();
    const auto i = static_cast<int32_t>(&mission - missions);
    if (ask(favorites[i] != 0 ? MENU_FAVORITE : MENU_NO_FAVORITE, mission.key)) {
        asksFavorite = i;
    } else {
        favorites[i] = favorites[i] != 0 ? 0 : 1;
    }
}

Item markable(const menu_mission &mission, const char *note, int32_t look) {
    return Choice(mission.title, favorites[&mission - missions], favoriteNames)
        .onChange(changeFavorite)
        .onConfirm(startReplay)
        .withoutPosition()
        .with(&mission)
        .about(note)
        .icons(rowIcons[look]);
}

Item rowOf(const menu_mission &mission, char (&note)[120]) {
    TextWriter out(note);
    if (mission.state == MENU_NO_DATA) {
        out.append("The game has no data to open this one with.");
        return Info(mission.title, writeNoReplay).about(note).icon(icons::lock);
    }
    if (mission.state == MENU_NOT_FINISHED) {
        out.append("NOT FINISHED: finishing it can change your story. Cross starts it. Right: favorite.");
        return markable(mission, note, unfinishedIcons);
    }
    if (mission.who != MENU_WHO_EITHER) {
        out.append("Played as ", mission.who == MENU_WHO_JASON ? "Jason" : "Lucia", ". ");
    }
    if ((mission.marks & MENU_MARK_AREA) != 0) {
        out.append("Marker shows only near its place. ");
    }
    out.append("Cross replays it. Right: favorite.");
    return markable(mission, note, mission.who <= MENU_WHO_LUCIA ? mission.who : MENU_WHO_EITHER);
}

int32_t chapterOf(const menu_mission &mission) {
    return mission.chapter >= 1 && mission.chapter < chapterCount ? mission.chapter - 1 : chapterCount - 1;
}

/* The marked ones, under a heading for each chapter. */
void showFavorites(const Page & /*page*/);

constexpr const char *favoritesTitle = "Favorites";
Page favoritesPage = {.title = favoritesTitle, .items = {favoriteRows, 1}, .opened = showFavorites, .keepsRows = true};

void showFavorites(const Page & /*page*/) {
    int32_t used = 0;
    for (int32_t chapter = 0; chapter < chapterCount; chapter++) {
        bool hasHeading = false;
        for (int32_t i = 0; i < missionCount; i++) {
            if (favorites[i] == 0 || chapterOf(missions[i]) != chapter) {
                continue;
            }
            if (!hasHeading) {
                favoriteRows[used++] = Section(chapterNames[chapter]);
                hasHeading = true;
            }
            favoriteRows[used++] = rowOf(missions[i], notes[i]);
        }
    }
    if (used == 0) {
        favoriteRows[used++] = Info("No favorites yet", [](TextWriter & /*out*/) {
                               }).about("Press right on a mission in its chapter to mark it");
    }
    favoritesPage.items = {favoriteRows, used};
}

constexpr const char *unfinishedTitle = "Unfinished missions";
Page unfinishedPage = {.title = unfinishedTitle, .items = {unfinishedRows, 1}, .keepsRows = true};

/* Those that can be started under their chapters, then those that can't. False when there are none. */
bool showUnfinished() {
    int32_t used = 0;
    const auto add = [&](const char *heading, uint8_t state, int32_t chapter) {
        bool hasHeading = false;
        for (int32_t i = 0; i < missionCount; i++) {
            if (missions[i].state != state || (chapter >= 0 && chapterOf(missions[i]) != chapter)) {
                continue;
            }
            if (!hasHeading) {
                unfinishedRows[used++] = Section(heading);
                hasHeading = true;
            }
            unfinishedRows[used++] = rowOf(missions[i], notes[i]);
        }
    };
    for (int32_t chapter = 0; chapter < chapterCount; chapter++) {
        add(chapterNames[chapter], MENU_NOT_FINISHED, chapter);
    }
    add("No replay", MENU_NO_DATA, -1);
    unfinishedPage.items = {unfinishedRows, used};
    return used > 0;
}

void showRows() {
    if (missionCount == 0) {
        chapterRows[0] = Info("No missions to show yet", [](TextWriter & /*out*/) {}).about(replayStateText);
        missionsPage.items = {chapterRows, 1};
        return;
    }
    showFavorites(favoritesPage);
    chapterRows[0] = Submenu(favoritesTitle, favoritesPage).icon(icons::star);
    int32_t used = 0;
    int32_t chapters = 1;
    for (int32_t chapter = 0; chapter < chapterCount; chapter++) {
        const int32_t first = used;
        for (int32_t i = 0; i < missionCount; i++) {
            if (missions[i].state == MENU_CAN_REPLAY && chapterOf(missions[i]) == chapter) {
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
    if (showUnfinished()) {
        chapterRows[chapters] = Submenu(unfinishedTitle, unfinishedPage).icon(icons::starOutline);
        chapters++;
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
    for (int32_t i = 0; i < MENU_MISSIONS; i++) {
        missions[i].title[MENU_TITLE - 1] = '\0';
        favorites[i] = (missions[i].marks & MENU_MARK_FAVORITE) != 0 ? 1 : 0;
    }
    asksFavorite = -1;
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
    asksFavorite = -1;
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
bool showsUnfinished = false;

void setSwitchesForYou() {
    ask(MENU_AUTO_SWITCH, switchesForYou ? 1 : 0);
}

void setShowsUnfinished() {
    ask(MENU_UNFINISHED, showsUnfinished ? 1 : 0);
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
        char name[MENU_TITLE];
        copyText(name, link.mission);
        /* A longer one would run into the row's label. The text below the menu has it in any case. */
        if (phase == playingPhase && textLength(name) <= longestStatusName) {
            out.append(" ", name);
        }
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

void findRandomEvent() {
    ask(MENU_EVENT, 0);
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
