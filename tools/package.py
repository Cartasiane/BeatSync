"""Build offline releases from the checked-in site without an SDK or network."""
# SPDX-License-Identifier: AGPL-3.0-or-later
import argparse
import base64
import hashlib
import io
import json
from pathlib import Path
import re
import struct
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = "0.8.2"
MODULE = "modules/tool/tak/beatsync/"
SOURCES = """
.gitattributes .gitignore LICENSE NOTICE NOTICE.digikit README.md VALIDATION.md BUILD.md
docs/.nojekyll docs/index.html docs/style.css docs/mark.svg docs/app.js
docs/device.js docs/digikit.js docs/digikit.js.map docs/install.js docs/transfer.js
docs/preview-engine.js docs/preview.js docs/profiles.js docs/player.js
checks/browser.py checks/card-fixture.cjs checks/compare.cjs checks/emulator.sh
checks/guide-source.cjs checks/slow-source.py checks/long-clock.cjs checks/offline-player.js checks/player.test.cjs
checks/preview-host.c checks/site.test.cjs checks/transfer.test.ts checks/run.sh
tools/build_preview.sh tools/build_profiles.py tools/preview.c tools/package.py
""".split() + [MODULE + f for f in """
README.md module.toml tests/beatsync.hostc.test.ts tests/beatsync-host.c
src/clock_dn2.h src/detector.c src/detector.h src/follow.h src/guard.h
src/live.h src/panel_dn2.h src/module.c src/music.h
""".split()]


def require(condition, msg):
    if not condition:
        raise ValueError(msg)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def profiles(files):
    raw = files["docs/profiles.js"].decode()
    entries = json.loads(raw.split("const BeatSyncPackages = ", 1)[1].split(";\n", 1)[0])
    keys = {a + "-" + b for a in ("smart", "club", "fast", "wide", "high")
            for b in ("auto", "fixed", "vinyl")}
    require(set(entries) == keys, "Incomplete profile set")
    major, minor, patch = map(int, VERSION.split("."))
    version = (major << 16) | (minor << 8) | patch
    checks, payloads = {}, {}
    for key, entry in entries.items():
        data = base64.b64decode(entry["bytes"], validate=True)
        require(len(data) == entry["size"] and digest(data) == entry["sha256"], key)
        require(data[:4] == b"DKMF" and data[64:77] == b"tak/beatsync\0", key)
        require(struct.unpack_from(">3I", data, 4) == (1, len(data), 160), key)
        require(struct.unpack_from(">3I", data, 48) == (0x1103, version, 0), key)
        require(digest(data[:16] + bytes(32) + data[48:]) == data[16:48].hex(), key)
        checks[key] = entry["sha256"]
        payloads[key] = data
    require(len(set(checks.values())) == 15, "Duplicate profiles")
    require(('REFERENCE = "' + checks["smart-auto"] + '"').encode() in files["tools/build_profiles.py"],
            "The default profile must match the tested release")
    require(('version = "' + VERSION + '"').encode() in files[MODULE + "module.toml"], "Version mismatch")
    return payloads["smart-auto"], checks


def archive(files, folder):
    output = io.BytesIO()
    with zipfile.ZipFile(output, "w") as z:
        for name, data in sorted(files.items()):
            item = zipfile.ZipInfo(folder + "/" + name, (2026, 12, 22, 0, 0, 0))
            item.create_system = 3
            item.external_attr = (0o100755 if name.endswith(".sh") else 0o100644) << 16
            z.writestr(item, data, zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(output) as z:
        require(z.testzip() is None, "Archive integrity")
    return output.getvalue()


def b64(data):
    return base64.b64encode(data).decode("ascii")


def standalone(files, downloads):
    # Keep classic scripts separate, in deferred order. Inline after the DOM
    # so that this works from file:// even with cross-file requests disabled.
    html = files["docs/index.html"].decode()
    html = html.replace('href="./index.html"', 'href="#main"')
    html = html.replace('href="mark.svg"', 'href="data:image/svg+xml;base64,' +
                        b64(files["docs/mark.svg"]) + '"')
    style = files["docs/style.css"].decode()
    require("</style" not in style.lower(), "Unexpected style terminator")
    html = html.replace('<link rel="stylesheet" href="style.css" />', '<style>\n' + style + '\n</style>')
    pattern = r'<script defer src="([a-z0-9-]+\.js)"></script>'
    scripts = []
    for name in re.findall(pattern, html):
        source = files["docs/" + name].decode()
        source = re.sub(r"^//# sourceMappingURL=.*$", "", source, flags=re.M)
        require("</script" not in source.lower(), "Unexpected script terminator in " + name)
        scripts.append("<script>\n" + source + "\n</script>")
    html = re.sub(r"[ \t]*" + pattern + r"\n?", "", html)
    require(len(scripts) == 9 and 'src="' not in html and 'href="style.css"' not in html,
            "Review the standalone file dependencies")
    # Releasing the document releases the object URLs for its downloads.
    encoded = {}
    for path, data in downloads.items():
        label = Path(path).name
        encoded[label] = b64(data)
        tag = r'href="' + re.escape(label) + r'"(?: download)?'
        html, count = re.subn(tag, 'data-local="' + label + '" download="' + label + '"', html)
        require(count > 0, "Missing download link for " + label)
    scripts.append("""<script>
(() => {
  const files = """ + json.dumps(encoded, separators=(",", ":")) + """;
  for (const [name, data] of Object.entries(files)) {
    const bytes = Uint8Array.from(atob(data), c => c.charCodeAt(0));
    const type = name.endsWith('.zip') ? 'application/zip' : 'text/plain;charset=utf-8';
    const url = URL.createObjectURL(new Blob([bytes], { type }));
    for (const a of document.querySelectorAll('[data-local]')) if (a.dataset.local === name) a.href = url;
  }
})();
</script>""")
    require(html.count("</body>") == 1, "Invalid document")
    return html.replace("</body>", "\n".join(scripts) + "\n</body>").encode()


def build():
    paths = [ROOT / name for name in SOURCES]
    for path in paths:
        require(path.resolve() == path and path.is_file(), "Missing or external file " + str(path))
    files = {name: path.read_bytes() for name, path in zip(SOURCES, paths)}
    require(len(files) == len(SOURCES), "Duplicate source entries")
    require(("BeatSync " + VERSION + " ·").encode() in files["docs/index.html"], "Wrong site version")
    for name, data in files.items():
        require(not re.search(rb"/(?:Users|home|private/tmp)/[A-Za-z0-9._-]+/", data),
                "Local path in " + name)
    binary, hashes = profiles(files)
    notices = files["NOTICE"].rstrip() + b"\n\n" + files["NOTICE.digikit"]
    docs = {"docs/LICENSE.txt": files["LICENSE"], "docs/NOTICE.txt": notices,
            "docs/BeatSync-source.zip": archive(files, "BeatSync-source")}
    package = {"BeatSync.html": standalone(files, docs), "packages/beatsync-dn2.dkm": binary}
    # On file: pages WebKit can open a link to a local ZIP as plain text.
    # A Blob download stays in the page and preserves unsaved listener state.
    local_source = ('// Generated by tools/package.py for the offline folder.\n'
                    '(() => {\n  const source = "' + b64(docs["docs/BeatSync-source.zip"]) + '";\n'
                    '  const data = Uint8Array.from(atob(source), c => c.charCodeAt(0));\n'
                    '  const url = URL.createObjectURL(new Blob([data], {type:"application/zip"}));\n'
                    '  for (const a of document.querySelectorAll(\'a[href="BeatSync-source.zip"]\')) {\n'
                    '    a.download = "BeatSync-source.zip";\n    a.href = url;\n  }\n})();\n')
    docs["docs/local-source.js"] = local_source.encode()
    generated = {**docs, **package}
    manifest = {"version": VERSION, "status": "release candidate", "default": "smart-auto",
                "sha256": {name: digest(data) for name, data in generated.items()},
                "profiles": hashes}
    package["packages/checksums.json"] = (json.dumps(manifest, indent=2, sort_keys=True) + "\n").encode()
    for name in ("README.md", "BUILD.md", "VALIDATION.md", "LICENSE", "NOTICE", "NOTICE.digikit",
                 MODULE + "README.md"):
        package[name] = files[name]
    package.update({name: data for name, data in files.items() if name.startswith("docs/")})
    package.update(docs)
    release = "BeatSync-" + VERSION
    return {**generated, "packages/checksums.json": package["packages/checksums.json"],
            release + ".zip": archive(package, release)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="compare without updating files")
    args = parser.parse_args()
    for name, data in build().items():
        path = ROOT / name
        require(path.resolve() == path, "Refuse to follow symlinks")
        if args.check:
            require(path.is_file() and path.read_bytes() == data, "Out of date " + name)
        elif not path.is_file() or path.read_bytes() != data:
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(data)
        print(digest(data), name, len(data), "bytes")


if __name__ == "__main__":
    main()
