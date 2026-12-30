# Changelog

## 26

- The menu's banner says "GTA Replay". The name is no longer repeated on the line below it, between the version and the row number.
- The version on that line is the real one now. It had stayed at v12.0.0.

## 25

- A finished story mission could go on as "Playing", as strangers did before 20, and be offered a second time. Seen with an unfinished one, "Play Nurse". The log of a PS5 shows how the game tells a mission that is on from one that is only ready to start, so the end is noticed for all of them now.
- Cancel needs only one press when the mission is not really on, such as when you are only standing at its start.

## 24

- Says "Playing" and the mission's name when a replay starts: on the screen, in the menu and on the page.

## 23

- Unfinished missions have a section of their own, "Unfinished missions", after the chapters. The chapters have only what you can replay. In it, those you can start are under their chapters, and "No replay" comes last.

## 22

- Favorites. In the menu, right on a mission marks it and left takes the mark off; Cross still starts it. "Favorites" at the top of the missions shows the marked ones under their chapters. The page has a star for each mission and "Show only my favorites".
- They are kept in `/data/mission-replay/favorites`, so they stay after a restart and with a newer version.

## 21

- The menu's list follows "Show unfinished missions" while a replay is open, too. Before, it changed only once the replay was over.
- After a side mission: no more advice to load a save at once. On a PS5 every mark in the story was back; only the game's own count of what runs still had the mission. Loading a save is needed only to replay the same one again.

## 20

- Side missions: on a PS5 two of them still counted as "running" after they were over, so the replay never ended. It now also ends when the game sets its done mark. Whether the game does that for these is not known yet.
- Cancel works during a mission as well, for when the end was missed: asked for twice, it puts the story back.
- The log has what the game says about a mission while it is played.

## 19

- An unfinished mission with "Not finished" can be started early, after a warning. Quitting or failing it puts everything back. Finishing it counts, and only a manual save from before takes that back.
- One that the story has open already gets a waypoint instead.
- The parts of a mission that start in different places have a row each.

## 18

- New choice "Show unfinished missions", off at first: the lists then have every mission, marked "Not finished" or "No replay". These are only shown and can't be started.
- New "Waypoint to a random event": goes to the nearest place where the game allows one now, and to the next one when asked again.
- The menu and the program have to be of the same version, as always: they are one file.

## 17

- New group "Strangers and side jobs", and three story missions that were not listed. They are only named here (`data/side.tsv`): what is needed to open them is looked up in the game's own tables, and one that is not there, or not finished yet, is not listed.
- `start_replay.py <address> --story` saves everything in the game's story tables as `story-list.txt`, for finding out how random events are kept.

## 16

- With many VIModLoader mods, VIModLoader was often not done yet, or had not even begun, when the save was loaded. Then this refused ("another mod, or an older GTA Replay, uses the same place"), or was in VIModLoader's way. It now waits for VIModLoader while that runs, and tries again for 20 seconds before it gives up.

## 15

- New name: GTA Replay. Its file and its folder on the PS5 keep the old one, so settings and logs stay.

## 14

- Waits until VIModLoader is done loading: with a save that loads quickly it was too early and refused.

## 13

- Works with VIModLoader in the game (its "datos" way): goes in front of it on the script slot and calls it in turn.

## 12

- Says so when the loaded save was made in the middle of a mission: load your manual save then.

## 11

- The missions are listed by chapter, in the menu and on the web page.
- A mission for Lucia while you play as Jason, or the other way around, switches the character first. It can be turned off.

## 10

The first version in this repository.

- One file has both the replay and the menu in the game (L1 + R3). It can be started with only Payload Manager.
- Give me a car: a new car or motorcycle, with you at its wheel.
- Move me 2 m ahead takes the partner along when they are close by.
