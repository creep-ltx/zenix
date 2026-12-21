#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# debugfs commands that put Zenith Web on a test image (DESIGN D120, docs/d120-js-module.md 9): /bin/zenith-web,
# its parts (/lib/zenith-web/svg, ttf, js; the FPU build of js in /usr/lib/fpu/zenith-web), the old name
# /bin/zenith-web-js, the symbols font and the resources, as the packages zenith-web, zenith-web-js and
# zenith-web-js-fpu install them. usage: tools/zweb-files.sh BUILD [nojs] >> debugfs.cmd   (nojs: no JavaScript part:
# the package zenith-web alone). The make targets: BUILD/zenith-web.zx, zenith-web-js.zx, zenith-web-svg,
# zenith-web-ttf, zenith-web-js-part, zenith-web-js-fpu-part.
B=$1 NOJS=$2
[ -n "$B" ] || { echo "usage: tools/zweb-files.sh BUILD [nojs]" >&2; exit 2; }
put() { echo "rm $2"; echo "write $1 $2"; echo "sif $2 mode $3"; }
R=ports/netsurf/upstream/netsurf/resources
put "${ZWEB_WEB_ZX:-$B/zenith-web.zx}" /bin/zenith-web 0100755
echo "mkdir /lib/zenith-web"
put "$B/zenith-web-svg" /lib/zenith-web/svg 0100644
put "$B/zenith-web-ttf" /lib/zenith-web/ttf 0100644
put display/ttf/zenix-symbols.ttf /usr/share/fonts/truetype/zenix-symbols.ttf 0100644
if [ "$NOJS" != nojs ]; then
    put "$B/zenith-web-js-part" /lib/zenith-web/js 0100644
    echo "mkdir /usr/lib"; echo "mkdir /usr/lib/fpu"; echo "mkdir /usr/lib/fpu/zenith-web"
    put "$B/zenith-web-js-fpu-part" /usr/lib/fpu/zenith-web/js 0100644
    put "$B/zenith-web-js.zx" /bin/zenith-web-js 0100755
else
    echo "rm /lib/zenith-web/js"; echo "rm /bin/zenith-web-js"; echo "rm /usr/lib/fpu/zenith-web/js"
fi
echo "mkdir /usr/share/zenith-web"
for f in default.css adblock.css quirks.css internal.css welcome.html credits.html licence.html; do
    put "$R/$f" "/usr/share/zenith-web/$f" 0100644
done
put ports/netsurf/gen/Messages /usr/share/zenith-web/Messages 0100644
