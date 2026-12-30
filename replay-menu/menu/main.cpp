#include "about/about.hpp"
#include "car/car.hpp"
#include "replay/replay.hpp"
#include "settings/settings.hpp"

#include "ol/ol.hpp"

/* The first page and the features in use. */

using namespace ol;

namespace {

constexpr Item items[] = {
    Info("Status", writeReplayState).about(replayStateText).icon(icons::clock),
    Submenu("Replay a mission", missionsPage).icon(icons::raceFlag),
    Action("Cancel the replay", cancelReplay)
        .about("Puts your story back. If the mission is over but still counts as playing, choose it twice")
        .icon(icons::cross),
    Toggle("Switch character for me", switchesForYou)
        .onChange(setSwitchesForYou)
        .about("A mission for Lucia while you are Jason, or the other way: switches first, then opens it")
        .icon(icons::people),
    Toggle("Show unfinished missions", showsUnfinished)
        .onChange(setShowsUnfinished)
        .about("Lists every mission, also those you have not finished. Their names can spoil the story")
        .icon(icons::raceFlag),
    Action("Waypoint to a random event", findRandomEvent)
        .about("The nearest place where one can happen now. The game decides if it does. Again for another")
        .icon(icons::star),
    Section("When you are stuck"),
    Action("Unlock doors near me", unlockDoors)
        .about("Takes the lock off the doors around you, also those the story keeps shut")
        .icon(icons::lock),
    Action("Move me 2 m ahead", moveAhead)
        .about("Puts you a step ahead, through a door or a wall. Your partner comes along when close by")
        .icon(icons::person),
    Action("Bring my partner to me", bringPartner)
        .about("Puts Jason or Lucia, whoever is with you, in front of you")
        .icon(icons::people),
    Choice("Give me a car", carChoice, carNames)
        .onConfirm(giveCar)
        .about("Left and right pick one, Cross puts you at its wheel. For when your cars are impounded")
        .icon(icons::carKey)
        .needs(carNeeds),
    Action("Bring my car to me", bringCar)
        .about("Puts the car you drove last in front of you, or a new one like it. Needs open space")
        .icon(icons::car),
    Section("Menu"),
    Submenu("Settings", settingsPage).icon(icons::toolbox),
    Submenu("About", aboutPage).icon(icons::starWrench),
};

constexpr Page mainPage = {.title = "GTA Replay", .items = items};

const Feature *const features[] = {
    &replayFeature,
    &carFeature,
    &openButtonsFeature,
};

} // namespace

const MenuDefinition ol::menuDefinition = {.firstPage = mainPage, .features = features};
