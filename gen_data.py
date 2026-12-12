#!/usr/bin/env python3
"""Turn lexicon.tsv (or grammar.tsv) into a .inc (a byte array that any C++ compiler accepts)."""
import sys
src = sys.argv[1] if len(sys.argv) > 1 else "lexicon.tsv"
dst = sys.argv[2] if len(sys.argv) > 2 else "walon_data.inc"
name = sys.argv[3] if len(sys.argv) > 3 else "kWalonData"
data = open(src, "rb").read()
with open(dst, "w") as f:
    f.write("// Generated from %s by gen_data.py. Do not edit.\n" % src)
    f.write("static const unsigned char %s[] = {\n" % name)
    for i in range(0, len(data), 24):
        f.write(",".join(str(b) for b in data[i:i + 24]) + ",\n")
    f.write("0};\nstatic const size_t %sLen = %d;\n" % (name, len(data)))
print(dst, len(data), "bytes")
