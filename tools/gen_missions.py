"""data/missions.tsv -> the C table of story missions (core/missions.h)."""
import csv
import re
import sys

# The game lets anyone start these, but only this one can finish them.
PLAYED_AS = {
    "2c9251ad": "Jason",  # Coffee Break: he walks with Lucia. As Lucia the doors of the room stayed locked.
}

src, dst = sys.argv[1:3]
rows = list(csv.DictReader(open(src, encoding="utf-8"), delimiter="\t", quoting=csv.QUOTE_NONE))
with open(dst, "w", encoding="utf-8") as out:
    out.write('/* Made by tools/gen_missions.py from data/missions.tsv. */\n#include "missions.h"\n\nconst MissionInfo g_missions[] = {\n')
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
    out.write("};\nconst int g_mission_count = sizeof(g_missions) / sizeof(g_missions[0]);\n")
