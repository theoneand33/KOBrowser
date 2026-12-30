#!/bin/sh
# kindle patch: content_shell with an e-reader toolbar (back, forward, address,
# reload, menu with bookmarks/history/settings, exit):
#   sh build/kindle-shell/apply.sh ~/chromium-kindle/src
# Safe to re-run.
set -eu
SRC=${1:?usage: apply.sh <chromium src>}
HERE=$(cd "$(dirname "$0")" && pwd)

(cd "$HERE" && find content -type f) | while read -r f; do
    cmp -s "$HERE/$f" "$SRC/$f" || cp "$HERE/$f" "$SRC/$f"
done
python3 "$HERE/../adblock/generate.py" "$HERE/../adblock/hosts.txt" \
    "$SRC/content/shell/common/ad_hosts_data.inc"

python3 - "$SRC/content/shell/BUILD.gn" <<'PY'
import sys
p = sys.argv[1]
s = open(p).read()
anchor = '        "browser/shell_platform_delegate_views.cc",\n'
assert s.count(anchor) == 1, "views delegate source not found"
for name in ("kindle_browser_data.cc", "kindle_browser_data.h", "memory_budget.h",
             "app_updater.cc", "app_updater.h", "release.h"):
    line = f'        "browser/{name}",\n'
    if line not in s:
        s = s.replace(anchor, line + anchor)
anchor = '        "//ui/color:color_headers",\n'
assert s.count(anchor) == 1, "views delegate deps not found"
for dep in ("//crypto", "//third_party/zlib/google:zip"):
    line = f'        "{dep}",\n'
    if line not in s:
        s = s.replace(anchor, line + anchor)
if s != open(p).read():
    open(p, "w").write(s)
PY

# Apply the Chromium changes to either a fresh or previously patched checkout.
for name in eink software_images software_compositor storage_in_process jit_without_madvise persistent_network ad_blocker; do
    patch=$HERE/../patches/$name.patch
    if ! git -C "$SRC" apply --reverse --check "$patch" 2>/dev/null; then
        git -C "$SRC" apply "$patch"
    fi
done
