"""Each TEST(name) of the C tests has its RUN(name): a test that is only written never runs."""
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parents[1]
bad = 0
n = 0
for f in sorted(root.rglob("*.c")):
    s = f.read_text(errors="replace")
    names = re.findall(r"^TEST\((\w+)\)", s, re.M)
    n += len(names)
    run = set(re.findall(r"\bRUN\((\w+)\)", s))
    for t in names:
        if t not in run:
            print(f"{f.relative_to(root)}: TEST({t}) has no RUN")
            bad = 1
print(f"{n} tests written, all run" if not bad else "some tests never run")
sys.exit(bad or n == 0)
