#pragma once

#include "ol/ol.hpp"

/* The menu's side of GTA Replay. The program mission-replay.elf does the work, and this asks it to: see
 * menu_link.h, which both are built with. */

extern const ol::Feature replayFeature;
extern ol::Page missionsPage; /* has a row for each chapter with a mission in the list */

/* What goes on: a word or two, and a sentence. */
void writeReplayState(ol::TextWriter &out);
extern char replayStateText[];

/* Shows a text in the game's help box, as soon as that is free. */
void say(const char *text);

/* Whether a replay switches to Jason or Lucia by itself. The program keeps the choice. */
extern bool switchesForYou;
void setSwitchesForYou();

/* Whether the missions page has those that are not finished, too. The program keeps this choice as well. */
extern bool showsUnfinished;
void setShowsUnfinished();

void cancelReplay();
void unlockDoors();
void moveAhead();
void bringPartner();
void bringCar();
void findRandomEvent();
