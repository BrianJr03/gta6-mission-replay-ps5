# Third-party notices

GTA Replay is GPL-3.0-or-later, see [LICENSE](LICENSE). These projects are in it or helped to make it.

## Code in this repository

| Project | Licence | Where |
|---|---|---|
| [gta6-mission-replay](https://github.com/PhialsBasement/gta6-mission-replay) by PhialsBasement | GPL-3.0 | the mission list, the way missions are opened, the story table code |
| CheatRunner and True-GTA, by way of gta6-mission-replay | GPL-3.0 | `ps5/kmem.c` |
| [OpenLeonidaMenu](https://github.com/jamesst20/OpenLeonidaMenu) 0.5.1, commit 209a4a3, by James St-Pierre | MIT | `replay-menu/`, only `menu/` was changed, and the title line in `base/core/src/view.cpp`; licence in [replay-menu/LICENSE](replay-menu/LICENSE) |
| dr_flac, dr_mp3, stb_vorbis | public domain or MIT, as written in the files | `replay-menu/base/third_party/`, part of OpenLeonidaMenu |

## Facts only, no code

- [Malice Menu and QoL Enhancements](https://github.com/Bryce4643/Malice-Menu-and-QoL-Enhancements) by Bryce4643 and
  [Leonida Enhanced Edition](https://github.com/lowbit/leonida-enhanced-edition): where things are in 01.003.001. Neither had a
  licence file on 2026-12-28, so nothing was copied from them.
- [VISE](https://github.com/letilav0/VISE) (MIT) and, in it, [ViceHook](https://github.com/0x000NULL/vicehook) (MIT): what the waypoint and character switch
  functions take, and which chapter a mission is in.

There are no game files in this repository.
