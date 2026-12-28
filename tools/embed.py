"""web.html and the assembled stub -> C arrays."""
import sys

page, stub, dst = sys.argv[1:4]
with open(dst, "w", encoding="ascii") as out:
    out.write("/* Made by tools/embed.py. */\n#include <stddef.h>\n#include <stdint.h>\n")
    for name, kind, data in (("g_page", "char", open(page, "rb").read() + b"\0"), ("g_stub", "uint8_t", open(stub, "rb").read())):
        out.write(f"extern const {kind} {name}[];\nconst {kind} {name}[] = {{")
        out.write(",".join(str(b) for b in data))
        out.write("};\n")
    out.write("extern const size_t g_stub_len;\nconst size_t g_stub_len = sizeof(g_stub);\n")
