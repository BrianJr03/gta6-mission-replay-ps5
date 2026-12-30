"""data/missions.tsv and data/side.tsv -> the C table of missions (core/missions.h)."""
import csv
import re
import sys

# The game lets anyone start these, but only this one can finish them.
PLAYED_AS = {
    "2c9251ad": "Jason",  # Coffee Break: he walks with Lucia. As Lucia the doors of the room stayed locked.
}

src, side, dst = sys.argv[1:4]
rows = list(csv.DictReader(open(src, encoding="utf-8"), delimiter="\t", quoting=csv.QUOTE_NONE))
more = list(csv.DictReader(open(side, encoding="utf-8"), delimiter="\t", quoting=csv.QUOTE_NONE))
known = {r["key"] for r in rows}


def joaat(name):
    """The game's hash of a name: a mission's key is that of its id."""
    h = 0
    for c in name.encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


with open(dst, "w", encoding="utf-8") as out:
    out.write('/* Made by tools/gen_missions.py from data/missions.tsv. */\n#include "missions.h"\n\nMissionInfo g_missions[] = {\n')
    for r in rows:
        if not re.fullmatch(r"[ -~]+", r["title"]) or re.search(r'["\\]', r["title"]):
            sys.exit(f"title {r['title']!r}")
        cid = "" if r["content_id"] == "-" else r["content_id"]
        ident = ", ".join("0x" + cid[i:i + 2] for i in range(0, len(cid), 2)) or "0"
        digest = "0x" + r["id_hash"] if cid else "0"
        node = r["location_nodes"]
        in_engine = node != "NOT_IN_ENGINE_TABLE"
        own = not in_engine or node == r["key"] + "(own)"
        if not own and not re.fullmatch(r"[0-9a-f]{8}", node):
            sys.exit(f"{r['key']}: location nodes {node!r}")
        who = r["character"] if r["character"] in ("Jason", "Lucia") else PLAYED_AS.get(r["key"], "")
        if not re.fullmatch(r"[0-5]", r["chapter"]):
            sys.exit(f"{r['key']}: chapter {r['chapter']!r}")
        where = "0, 0, 0" if r["start_pos"] == "-" else ", ".join(f"{float(v)!r}f" for v in r["start_pos"].split(";")[0].split(","))
        out.write(f'  {{"{r["title"]}", 0x{r["key"]}u, "{who}", {{{ident}}}, {digest}ull, {int(in_engine)}, '
                  f'{"0" if own else "0x" + node}u, {{{where}}}, {r["chapter"]}}},\n')
    # What the game's own tables say about these is looked up while it runs (missions_find).
    for r in more:
        if not re.fullmatch(r"[ !#-\[\]-~]{1,47}", r["title"]) or not re.fullmatch(r"[0-9a-f]{8}", r["key"]) or r["key"] in known:
            sys.exit(f"side mission {r}")
        if r["id"] != "-" and joaat(r["id"]) != int(r["key"], 16):
            sys.exit(f"{r['title']}: {r['id']} is not {r['key']}")
        if not re.fullmatch(r"[1-6]", r["chapter"]):
            sys.exit(f"{r['title']}: chapter {r['chapter']!r}")
        known.add(r["key"])
        out.write(f'  {{"{r["title"]}", 0x{r["key"]}u, "", {{0}}, 0, 0, 0u, {{0, 0, 0}}, {r["chapter"]}}},\n')
    out.write(f"}};\nconst int g_known_count = {len(rows)};\n")
    out.write("const int g_mission_count = sizeof(g_missions) / sizeof(g_missions[0]);\n")
