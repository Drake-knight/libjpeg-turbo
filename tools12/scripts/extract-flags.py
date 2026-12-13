# Extract the CMAKE_C_FLAGS of the linux-jpeg7 and linux-jpeg8 jobs from
# .github/workflows/build.yml into linux-jpeg7.flags and linux-jpeg8.flags.
# Usage: python3 extract-flags.py <ljt-source-dir> <output-dir>
import re, sys
t = open(sys.argv[1] + "/.github/workflows/build.yml").read()
for name in ("linux-jpeg7", "linux-jpeg8"):
    i = t.index("  %s:\n" % name)
    j = t.find("\n  linux-", i + 5)
    flags = re.search(r"-DCMAKE_C_FLAGS='([^']*)'", t[i:j if j > 0 else len(t)]).group(1)
    open("%s/%s.flags" % (sys.argv[2], name), "w").write(flags)
    print(name, len(flags.split()), "flags")
