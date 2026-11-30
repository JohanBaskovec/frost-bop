#!/usr/bin/env python3
"""Write the web build's data script: every file under data/ (and any extra files),
base64-encoded in a plain JavaScript file that the page loads with a
<script> tag (which browsers allow even for a page opened from disk, unlike
fetching a .data file). Before main, it writes them into the in-memory file
system at /fb/data/... (extra files at /fb/<name>).

    python3 -I web/web_data.py OUT.js DATA_DIR [EXTRA_FILE ...]
"""
import base64
import json
import os
import sys


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out, data = sys.argv[1], sys.argv[2]
    files = []
    for d, dirs, names in os.walk(data):
        dirs.sort()
        for n in sorted(names):
            path = os.path.join(d, n)
            files.append(("/fb/data/" + os.path.relpath(path, data).replace(os.sep, "/"), path))
    files += [("/fb/" + os.path.basename(t), t) for t in sys.argv[3:]]
    with open(out + ".part", "w") as f:
        f.write("// Frost Bop game data\n"
                "Module.preRun.push(function () {\n"
                "  var FS = Module.FS;\n"
                "  function put(path, b64) {\n"
                "    var dir = path.slice(0, path.lastIndexOf('/'));\n"
                "    FS.mkdirTree(dir);\n"
                "    var s = atob(b64), bytes = new Uint8Array(s.length);\n"
                "    for (var i = 0; i < s.length; i++) bytes[i] = s.charCodeAt(i);\n"
                "    FS.writeFile(path, bytes);\n"
                "  }\n")
        for name, path in files:
            with open(path, "rb") as src:
                f.write(f"  put({json.dumps(name)}, \"{base64.b64encode(src.read()).decode()}\");\n")
        f.write("});\nModule.dataLoaded = true;\n")
    os.replace(out + ".part", out)
    print(f"{out}: {len(files)} files")


if __name__ == "__main__":
    main()
