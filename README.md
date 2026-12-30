# GTA Replay

Plays finished missions of GTA VI again on a jailbroken PS5, then puts your story progress back. One payload, no
other mod needed.

![The GTA Replay menu](docs/menu.png)

*This picture is a drawing of the menu, not a screenshot.*

- Replay finished story missions, strangers and side jobs, listed by chapter.
- Mark favorites, and list only those.
- Start missions you have not finished yet, after a warning. Off at first.
- Switches to Jason or Lucia when a mission needs the other one.
- Help when you are stuck: doors, your partner, a car.
- A menu in the game and a page for your phone, both from the one file.

**Only for PPSA38500, version 01.003.001.** It checks the game before it writes anything and refuses any other one.
It was made on firmware 14.42, with a backup copy of the game.

> For your own console and your own copy, in single player only. Make a manual save in a separate slot first.

## Do I need this?

It is a small, standalone option: only mission replay and a few helpers, without a big mod menu and without ps5debug.

- With [Leonida Enhanced Edition](https://github.com/lowbit/leonida-enhanced-edition): made to run beside it. Load Leonida first, before the game starts.
- With [Malice Menu](https://github.com/Bryce4643/Malice-Menu-and-QoL-Enhancements): only with a build made to run beside other mods, loaded after GTA Replay. Its own mission list stays off then.
- With VIModLoader: waits until it has loaded its mods, then runs beside it.
- With other menus made with OpenLeonidaMenu: not together.

## What you need

- A jailbroken PS5 with an ELF loader. These steps use Payload Manager.
- GTA VI, PPSA38500, version 01.003.001.
- Nothing else for the menu in the game. For the web page, a phone or computer on the same network. For the script, Python 3.

## What has been tried on a real PS5

| Part | State |
|---|---|
| Replaying a story mission, its marker, putting the story back | works |
| Move me 2 m ahead | works |
| The same with the partner coming along | only tested in a simulated game |
| Bring my car to me, Give me a car | only tested in a simulated game |
| The menu in the game, started from the one file | works |
| Switching to Jason or Lucia for a mission | works |
| Strangers and side jobs | works with those tried |
| Starting and finishing an unfinished mission | works with those tried |
| Waypoint to a random event | only tested in a simulated game |

`make test` plays every mission that can be replayed through in that simulated game.

Not every mission has been tried on a PS5.

## Use

1. Start GTA VI, load your save and make a new manual save in a separate slot.
2. Keep `mission-replay.elf` and `start_replay.py` in one folder. With Payload Manager open on the PS5 once, run
   `python start_replay.py <PS5 address>`. That also keeps it in Payload Manager: see below to do without the script.
3. Open `http://<PS5 address>:9896` on your phone or computer, on the same network. Press **Replay** at a mission.
4. Go to the mission's marker on the map and play. Some missions get no marker until you are at their place: GTA Replay
   puts a mark of its own on the map there. The page also says how far it is and in which direction.
   Your waypoint is set to the start, in place of one you may have set, and is taken off again when the mission starts.
5. When it starts, GTA Replay says "Playing" and the mission's name: on the screen, in the menu and on the page.
6. When the mission is over, stay in the game until the page says that your story progress is back.

Don't save by hand between 3 and 6. **Cancel** on the page puts everything back while the mission has not started.
If the mission is over but GTA Replay still says that you are playing, press Cancel, wait for the message, and press it again
within a minute.
If the PS5 or the program stops in the middle, start it again with the same save loaded: it puts back what was open.
A save made in the middle of a mission still has that mission running, and nothing can be replayed in it. You get a message
about that after loading: load your manual save then.

![The page: a replay that is open, missions with favorites, unfinished missions](docs/page.png)

*The page in a browser, with the simulated game behind it: a replay that is open, two favorites in Chapter 1, and the
unfinished missions.*

## Only with Payload Manager

Once `mission-replay.elf` is in Payload Manager's list, no computer is needed: launch it there, before or after GTA VI starts.
To have it start by itself, add it to the list in the **Autoload** tab, after Leonida Enhanced if you use that. It waits for
the game, and goes on when you close GTA VI and start it again. The page is optional then: the menu has it all.

## The menu in the game

The one file has both: once you are in story mode, GTA Replay starts the menu too, in every run of the game. **L1 + R3**
(press the right stick) opens it. It has the missions by chapter, your favorites, strangers and side jobs, Cancel, and the same help as the page. **Give me a car** makes a new
car or motorcycle and puts you at its wheel, for when yours are impounded and you can't steal one yet.

It is made to run beside Leonida Enhanced, which has to be loaded before GTA VI starts. Leonida uses R3 with D-pad
Right, Left and Up, so the menu leaves those alone. Other buttons and the look are under Settings in the menu. Don't run it
beside another menu made with OpenLeonidaMenu, or the original Malice Menu. It stays until the game closes; to load a newer one, restart
the game. Its log is `/data/replay-menu/loader.log`. To leave the menu out, put
an empty file named `no-menu` into `/data/mission-replay`.

## Jason or Lucia

When a mission needs the one you don't play, GTA Replay switches to them first and then opens it. When they are more than
10 m away they are brought to you before the switch, so stand on foot with a clear spot in front of you. You stay that character
after the replay. When they are not in the world at all, for example while the story keeps the two apart, it says so: switch
in the game then. **Switch character for me**, in the menu and on the page, turns this off.

## Strangers and side jobs

They have a group of their own. A few that belong to the story's data from the start, such as Island Dreams or Mami Knows Best, are in
their chapters. A stranger's mission shows only when you have finished it and the game's tables have it. The log says how many
were found.

**Show unfinished missions**, in the menu and on the page, adds a section for the others, "Unfinished missions". It is off at first, because the names can spoil
the story. "No replay" has nothing in the game's tables to open it with, whether you did it or not. Other versions of a mission
you have finished are left out.

An unfinished mission can be started early. The first press only shows a warning; press again within 5 minutes to start it.

- Quit it or fail it, and everything is put back, as with a replay.
- Finish it, and it counts as finished. Your story can move on with it, out of order: later missions can open, be skipped or get stuck.
  GTA Replay can't take that back. Only loading a manual save from before does, so make one in a separate slot first.
  The game saves by itself after a mission, so its autosave has the change too.
- One that counts on something earlier in the story can fail to start or get stuck. Quit it then, or load your manual save.
- One that your story has open right now is not started from here: you get a waypoint to it, and play it as normal.

## Favorites

In the menu, press right on a mission to mark it as a favorite, and left to take that back. Cross still starts it. **Favorites**, the
first row under "Replay a mission", has the marked ones under a heading for each chapter, and they stay in their chapters, too. On the
page, press the star beside a mission; **Show only my favorites** keeps the chapters. They stay after a restart and with a newer version.

## Random events

**Waypoint to a random event** sets your waypoint to the nearest place, at least 150 m away, where the game allows one now.
Press it again for the next place. It can't make one happen: the game still decides, by time, chance and what you did last.
Nothing in your story is changed. The waypoint has only been tested in a simulated game.

## Limits

- Missions the game starts by itself, and 16 entries without a story record, can't be opened again.
- Some missions are only offered at some hours of the day. The page says so.
- Money and items you earn or lose in a replay stay as they are.
- The page has no password. Anyone on your network can use it while it runs.
- Doors the story has locked since are unlocked near a mission's start and in its first minute, and locked again once you
  are 80 m away. Doors that the map or a running script keeps locked are left alone. **Unlock doors near me** on the page
  opens those too and swings open the ones within 6 m, so use it only when you are stuck: a mission can lock a door on
  purpose. If a door still won't open, face it up close and press **Move me 2 m ahead** to go through it.
  Jason or Lucia comes along when they are within 6 m and on the same floor.
  **Bring my partner to me** puts Jason or Lucia, whoever is with you and within 60 m, right in front of you.
- **Bring my car to me** puts the car you drove last 6 m in front of you. When it is wrecked or no longer in the world, you
  get a new one of the same model, without your paint and parts.
- The game's data doesn't say for every mission who it is played as. If one gets stuck, try it as the other character.

## How it works

The game keeps marks for every mission: may be offered, finished, hidden. A replay has the game's own functions switch
the mission's content on and take its finished mark away. After the mission every change is taken back in reverse order.
The changes are on disk (`/data/mission-replay/replay.state`) from before the first one is made until all are undone.

To have the game run those functions, one pointer in the game's data is changed: scripts go through a small piece of code
in unused space, which runs a waiting request and goes on to the game's function. **Stop** on the page takes it all out.
The log is `/data/mission-replay/replay.log`; `python start_replay.py <address> --log` saves it on your computer.
`--story` instead of `--log` saves what the game's story tables have.

## Build

First build the menu: `make -C replay-menu release RELEASE_FILE=build/release/replay-menu.elf`.
Then `make` here puts it into `mission-replay.elf`. It needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (from 2026-12-17 or later for firmware 14.42),
clang, lld and Python 3. `make test` runs everything against a made-up game on your computer.

## Credits and licence

The menu in the game is a fork of [OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) by James St-Pierre
(commit 209a4a3, MIT licence, in `replay-menu/`). The rest is GPL-3.0-or-later, built on [gta6-mission-replay](https://github.com/PhialsBasement/gta6-mission-replay) by PhialsBasement,
which did this for 01.002.001: the mission list, the way missions are opened and the story table code are from there.
The 01.003.001 addresses were found with the help of Malice Menu and Leonida Enhanced Edition. What the waypoint function takes is from [VISE](https://github.com/letilav0/VISE).
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) has the details.

Not affiliated with Rockstar Games or Take-Two Interactive.
