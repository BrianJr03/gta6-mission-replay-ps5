#pragma once

#include "ol/ol.hpp"

/* The menu's side of Mission Replay. The program mission-replay.elf does the work, and this asks it to: see
 * menu_link.h, which both are built with. */

extern const ol::Feature replayFeature;
extern ol::Page missionsPage; /* has a row for each mission that can be replayed */

/* What goes on: a word or two, and a sentence. */
void writeReplayState(ol::TextWriter &out);
extern char replayStateText[];

/* Shows a text in the game's help box, as soon as that is free. */
void say(const char *text);

void cancelReplay();
void unlockDoors();
void moveAhead();
void bringPartner();
void bringCar();
