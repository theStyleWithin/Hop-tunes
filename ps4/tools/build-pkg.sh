#!/usr/bin/env bash
# Builds the Hop-tunes PS4 package: the OrbisWeb browser (GPL-2.0, iHaiDeeZ/OrbisWeb v1.10) opening ps4/web on start.
#   ps4/tools/fetch-toolchain.sh --orbisweb      (once)
#   ps4/tools/build-pkg.sh [outdir]              (default: ./out)
# What it changes in the OrbisWeb package (nothing else is touched):
#   - adds the web app as hop/ and a settings.txt as wisp/settings.txt
#   - eboot.bin and the three wisp-*.bin: the settings path /data/Wisp/settings.txt becomes /app0/wisp/settings.txt
#     (same length), so the home page can be shipped inside the package
#   - param.sfo: title, title id, content id; icon0.png / pic1.png
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"; PS4="$(dirname "$HERE")"
OUT="$(realpath -m "${1:-./out}")"
TITLE_ID="HOPT00001"; CONTENT_ID="IV0000-HOPT00001_00-HOPTUNESPS400000"; VER="${HOPTUNES_PKG_VER:-00.01}"
(
  . "$HERE/env.sh"
  BASE="$HT_CACHE/dl/OrbisWeb-v01.10.pkg"
  [ -f "$BASE" ] || { echo "missing $BASE - run ps4/tools/fetch-toolchain.sh --orbisweb" >&2; exit 1; }
  W="$OUT/work"; rm -rf "$W"; mkdir -p "$W" "$OUT"
  PkgTool.Core pkg_makegp4 "$BASE" "$W" >/dev/null
  # 1. the web app and the start settings
  mkdir -p "$W/hop"; cp -r "$PS4/web/." "$W/hop/"
  printf 'home=file:///app0/hop/index.html\nnewtab_page=0\nrestore_tabs=never\nrendering=hybrid\nautoplay=1\n' > "$W/wisp/settings.txt"
  # 2. same-length path patch
  python3 -I - "$W" <<'PY'
import sys
w=sys.argv[1]; a=b'/data/Wisp/settings.txt\0'; b=b'/app0/wisp/settings.txt\0'
assert len(a)==len(b)
for n in ('eboot.bin','wisp-web.bin','wisp-web-gpu.bin','wisp-net.bin'):
    p=f'{w}/{n}'; d=open(p,'rb').read(); c=d.count(a)
    assert c==1,(n,c)
    open(p,'wb').write(d.replace(a,b)); print('patched',n)
PY
  # 3. identity and art
  S="$W/sce_sys/param.sfo"
  PkgTool.Core sfo_setentry "$S" TITLE --type Utf8 --maxsize 128 --value "Hop-tunes" >/dev/null
  PkgTool.Core sfo_setentry "$S" TITLE_ID --type Utf8 --maxsize 12 --value "$TITLE_ID" >/dev/null
  PkgTool.Core sfo_setentry "$S" CONTENT_ID --type Utf8 --maxsize 48 --value "$CONTENT_ID" >/dev/null
  PkgTool.Core sfo_setentry "$S" APP_VER --type Utf8 --maxsize 8 --value "$VER" >/dev/null
  PkgTool.Core sfo_setentry "$S" VERSION --type Utf8 --maxsize 8 --value "$VER" >/dev/null
  cp "$PS4/pkg/icon0.png" "$W/sce_sys/icon0.png"; [ -f "$PS4/pkg/pic1.png" ] && cp "$PS4/pkg/pic1.png" "$W/sce_sys/pic1.png"
  # 4. project file: new content id, new files
  G="$W/Project.gp4"
  sed -i "s/IV0000-WISP00001_00-WISPBROWSER00000/$CONTENT_ID/" "$G"
  python3 -I - "$W" <<'PY'
import os,sys
w=sys.argv[1]; add=[]
for root,_,fs in os.walk(os.path.join(w,'hop')):
    for f in fs:
        r=os.path.relpath(os.path.join(root,f),w).replace(os.sep,'/'); add.append(f'    <file targ_path="{r}" orig_path="{r}" />\n')
add.append('    <file targ_path="wisp/settings.txt" orig_path="wisp/settings.txt" />\n')
def tree(d,ind):
    out=''
    for n in sorted(os.listdir(d)):
        q=os.path.join(d,n)
        if os.path.isdir(q):
            sub=tree(q,ind+'  ')
            out+=f'{ind}<dir targ_name="{n}"'+(f'>\n{sub}{ind}</dir>\n' if sub else ' />\n')
    return out
g=open(f'{w}/Project.gp4').read(); i=g.index('</files>')
g=g[:i]+''.join(sorted(add))+g[i:]
j=g.index('</rootdir>')
g=g[:j]+'    <dir targ_name="hop">\n'+tree(os.path.join(w,'hop'),'      ')+'    </dir>\n'+g[j:]
open(f'{w}/Project.gp4','w').write(g)
PY
  (cd "$OUT" && rm -f ./*.pkg && PkgTool.Core pkg_build "$W/Project.gp4" "$OUT")
)
ls -l "$OUT"/*.pkg
