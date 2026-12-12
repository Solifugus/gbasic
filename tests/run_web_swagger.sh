#!/usr/bin/env bash
# Swagger UI, bundled and served (docs/web_openapi_console_design.md §3.2,
# increment 2): `openapi: { ui: "/docs" }` serves the pinned swagger-ui-dist
# under stdlib/web/swagger-ui/ from memory, pointed at the server's document,
# with nothing loaded from elsewhere.
#
# Tiers:
#   files     the vendored files are the release's, by SHA256SUMS; VERSION and
#             SOURCE name the same release
#   refusals  a ui path that could never be served, at load time; a library
#             directory without the files, when the server starts
#   served    each asset byte for byte, its type and cache headers (the
#             bundle's path carries the version, so it is kept for good; the
#             page and start-up script are not), HEAD, a POST left to the
#             routes, and no outside URL in what we write
#   branded   branding: the header above Swagger's layout, the title escaped,
#             the accent; the document at a path of its own
#   installed `make install` into a scratch DESTDIR carries the files, and a
#             server loading that web.bas serves the bundle from beside it
#   render    headless Chrome, with every name but 127.0.0.1 unresolvable,
#             renders the billing document: its title, version, every route
#             and the summaries; then the branded server's page, which must
#             draw its own one route and none of billing's (so the DOM is
#             Swagger's reading of the document, not something fixed)
# GATE-LANE: exclusive -- the installed tier puts a whole stdlib under /tmp, and a probe in /tmp that loads a library finds it BELOW itself and warns (2103): in lane 1 of 2026-12-01 run_soap skipped as "soap does not load in this build" beside such a copy
. "$(dirname "$0")/portable.sh"
set -euo pipefail
cd "$(dirname "$0")/.."

make >/dev/null
export GBASIC_PATH=stdlib
scratch="$(mktemp -d)"
srv=""
trap '[ -n "$srv" ] && kill "$srv" 2>/dev/null; rm -rf "$scratch"' EXIT
fail() { printf 'FAIL %s\n' "$1"; exit 1; }
ui=stdlib/web/swagger-ui
dir=tests/web_swagger

# ---------------------------------------------------------------- files
printf 'TIER files\n'
(cd $ui && sha256sum -c --quiet SHA256SUMS) >"$scratch/sums" 2>&1 || fail "files ($(cat "$scratch/sums"))"
[ "$(wc -l <$ui/SHA256SUMS | tr -d ' ')" = 5 ] || fail "files (SHA256SUMS should list the five files taken)"
version="$(cat $ui/VERSION)"
grep -qF "swagger-ui-dist $version " $ui/SOURCE || fail "files (SOURCE does not name release $version)"
grep -qF "swagger-ui-dist-$version.tgz" $ui/SOURCE || fail "files (SOURCE does not name the $version tarball)"
grep -q 'Apache License' $ui/LICENSE || fail "files (LICENSE is not Apache-2.0)"
printf 'PASS files (swagger-ui-dist %s, five files as SHA256SUMS says)\n' "$version"

# ---------------------------------------------------------------- refusals
printf 'TIER refusals\n'
if ./gbasic $dir/refuse.bas >/dev/null 2>"$scratch/r.err"; then
    fail "refusals (refuse.bas ran)"
fi
for want in \
    "server 'a': openapi's ui is where Swagger UI is served, a path of its own such as \"/docs\", not \"docs\"" \
    "server 'b': openapi's ui is where Swagger UI is served, a path of its own such as \"/docs\", not \"/\"" \
    "server 'c': openapi's ui is where Swagger UI is served, a path of its own such as \"/docs\", not \"/docs/\"" \
    "server 'd': openapi's ui is where Swagger UI is served, a path of its own such as \"/docs\", not \"/spec\"" \
    "server 'e': openapi's ui must be a string literal"; do
    grep -qF "$want" "$scratch/r.err" || fail "refusals (missing: $want; got: $(cat "$scratch/r.err"))"
done
# the libraries without web/swagger-ui beside them: refused at start, by file
mkdir "$scratch/lib"
cp stdlib/*.bas "$scratch/lib/"
if GBASIC_PATH="$scratch/lib" timeout 20 ./gbasic tests/web_openapi/billing.bas serve >"$scratch/m.out" 2>"$scratch/m.err"; then
    fail "refusals (served without Swagger UI's files: $(cat "$scratch/m.out"))"
fi
grep -qF "server 'billing': openapi's ui needs Swagger UI's VERSION in $scratch/lib/web/swagger-ui, which cannot be read" "$scratch/m.err" \
    || fail "refusals (missing files: $(cat "$scratch/m.err"))"
grep -q '^PORT' "$scratch/m.out" && fail "refusals (listened before refusing the missing files)"
printf 'PASS refusals (5 at load time, missing files when the server starts)\n'

. tests/build_has.sh
if ! build_has listen || ! command -v curl >/dev/null 2>&1; then
    printf 'SKIP served, branded, render (this platform cannot listen, or curl is not installed)\n'
    printf 'run_web_swagger: all tiers passed\n'
    exit 0
fi
start() { # fixture name -> sets srv, port
    ./gbasic --line-buffered "$1" serve >"$scratch/$2.log" 2>"$scratch/$2.err" &
    srv=$!
    port=""
    for _ in $(seq 1 200); do
        port="$(sed -n 's/^PORT //p' "$scratch/$2.log" | head -1)"
        [ -n "$port" ] && return 0
        sleep 0.05
    done
    fail "$2 (no port announced: $(cat "$scratch/$2.err"))"
}
stop() { kill "$srv" 2>/dev/null || true; wait "$srv" 2>/dev/null || true; srv=""; }
get() { : >"$scratch/h"; : >"$scratch/b"; curl -s -m 10 -D "$scratch/h" -o "$scratch/b" "$@" || true; }
status_is() { head -1 "$scratch/h" | grep -q "^HTTP/1.1 $1 " || fail "$2 (status: $(head -1 "$scratch/h"))"; }
header_is() { grep -qi "^$1: $2"$'\r'"\?$" "$scratch/h" || fail "$3 ($1: $(grep -i "^$1:" "$scratch/h"))"; }

# ---------------------------------------------------------------- served
printf 'TIER served\n'
start tests/web_openapi/billing.bas billing
base="http://127.0.0.1:$port"
for f in swagger-ui-bundle.js swagger-ui.css; do
    get "$base/docs/$version/$f"
    status_is 200 "served $f"
    cmp -s "$scratch/b" "$ui/$f" || fail "served ($f is not the vendored file byte for byte)"
    header_is cache-control 'public, max-age=31536000, immutable' "served $f"
    header_is x-content-type-options nosniff "served $f"
done
header_is content-type 'text/css; charset=utf-8' "served swagger-ui.css"
get "$base/docs/$version/swagger-ui-bundle.js"
header_is content-type 'text/javascript; charset=utf-8' "served the bundle"
for p in /docs /docs/; do
    get "$base$p"
    status_is 200 "served $p"
    header_is content-type 'text/html; charset=utf-8' "served $p"
    header_is cache-control no-cache "served $p"
    grep -qF "<script src=\"/docs/$version/swagger-ui-bundle.js\"></script>" "$scratch/b" \
        || fail "served ($p does not load the bundle: $(cat "$scratch/b"))"
    grep -qF '<title>Billing API</title>' "$scratch/b" || fail "served ($p's title)"
done
cp "$scratch/b" "$scratch/page.html"
grep -qF 'gb-brand' "$scratch/page.html" && fail "served (a header drawn for a server with no branding)"
get "$base/docs/init.js"
status_is 200 "served init.js"; header_is cache-control no-cache "served init.js"
cp "$scratch/b" "$scratch/init.js"
grep -qF 'url: "/openapi.json",' "$scratch/init.js" || fail "served (init.js is not pointed at the document: $(cat "$scratch/init.js"))"
grep -qF 'validatorUrl: null,' "$scratch/init.js" || fail "served (the online validator is not off)"
get "$base/docs/branding.css"
status_is 200 "served branding.css"; cp "$scratch/b" "$scratch/branding.css"
if grep -E 'https?://|//[a-z]' "$scratch/page.html" "$scratch/init.js" "$scratch/branding.css"; then
    fail "served (an outside URL in what web.bas writes)"
fi
get -I "$base/docs/$version/swagger-ui.css"
status_is 200 "served HEAD"
# THE LENGTH IN ITS OWN VARIABLE, and the CR taken off by `tr` rather than
# written into the pattern. The one-word form -- a command substitution with
# $'\r' glued to it -- is a bash parse error under MSYS2 (bash 5.3.20, cygwin):
# "unexpected EOF while looking for matching `)'", so the tier died there and
# the suite stopped with no verdict (win11, 2026-12-11). Reproduced on its own
# and fixed by taking the two apart.
want_len=$(wc -c <"$ui/swagger-ui.css" | tr -d ' ')
tr -d '\r' <"$scratch/h" | grep -qi "^content-length: $want_len$" \
    || fail "served (HEAD's length: $(cat "$scratch/h"))"
get -X POST "$base/docs"
status_is 404 "served (a POST to the page is the routes', which have none)"
get "$base/docs/5.0.0/swagger-ui.css"
status_is 404 "served (another version's path)"
get "$base/count/4"
[ "$(cat "$scratch/b")" = 8 ] || fail "served (the routes still answer: $(cat "$scratch/b"))"
stop
printf 'PASS served (bundle and style byte for byte and kept for good; page, init.js, branding.css not; HEAD; no outside URL)\n'

# ---------------------------------------------------------------- branded
printf 'TIER branded\n'
start $dir/branded.bas branded
base="http://127.0.0.1:$port"
get "$base/api/docs"
status_is 200 "branded page"
grep -qF '<header class="gb-brand"><img src="/logo.png" alt=""><strong>Acme &lt;b&gt;&amp;&lt;/b&gt; Co</strong></header>' "$scratch/b" \
    || fail "branded (header: $(cat "$scratch/b"))"
grep -qF '<title>Ledger</title>' "$scratch/b" || fail "branded (title)"
get "$base/api/docs/init.js"
grep -qF 'url: "/api/spec.json",' "$scratch/b" || fail "branded (init.js: $(cat "$scratch/b"))"
get "$base/api/docs/branding.css"
grep -qF 'border-top:4px solid #c0392b' "$scratch/b" || fail "branded (accent: $(cat "$scratch/b"))"
get "$base/docs"
status_is 404 "branded (nothing at the default path)"
get "$base/api/spec.json"
grep -qF '"title":"Ledger"' "$scratch/b" || fail "branded (the document: $(head -c 200 "$scratch/b"))"
stop
printf 'PASS branded (header escaped, accent, the document and the page at their own paths)\n'

# ---------------------------------------------------------------- installed
printf 'TIER installed\n'
make install DESTDIR="$scratch/inst" >/dev/null
lib="$(find "$scratch/inst" -path '*/share/gbasic/stdlib' -type d | head -1)"
[ -n "$lib" ] && [ -f "$lib/web.bas" ] || fail "installed (no stdlib under $scratch/inst)"
(cd "$lib/web/swagger-ui" && sha256sum -c --quiet SHA256SUMS) >"$scratch/isums" 2>&1 \
    || fail "installed (the files did not arrive intact: $(cat "$scratch/isums"))"
# a VERSION only the installed copy has, so what is served is read from there
printf '9.9.9-installed\n' >"$lib/web/swagger-ui/VERSION"
GBASIC_PATH="$lib" start tests/web_openapi/billing.bas installed
get "http://127.0.0.1:$port/docs/9.9.9-installed/swagger-ui-bundle.js"
cmp -s "$scratch/b" "$ui/swagger-ui-bundle.js" || fail "installed (the bundle served from the installed stdlib)"
stop
printf 'PASS installed (make install carries the files; served from beside the installed web.bas)\n'

# ---------------------------------------------------------------- render
printf 'TIER render\n'
chrome=""
for c in google-chrome chromium chromium-browser; do
    command -v "$c" >/dev/null 2>&1 && { chrome="$c"; break; }
done
if [ -z "$chrome" ]; then
    printf 'SKIP render (no Chrome or Chromium: that Swagger UI draws the document was not seen)\n'
else
    render() { # url -> $scratch/dom.html
        timeout 90 "$chrome" --headless=new --disable-gpu --no-first-run --no-default-browser-check \
            --user-data-dir="$scratch/chrome" \
            --host-resolver-rules='MAP * ~NOTFOUND, EXCLUDE 127.0.0.1' \
            --virtual-time-budget=15000 --dump-dom "$1" >"$scratch/dom.html" 2>"$scratch/chrome.err" || true
    }
    start tests/web_openapi/billing.bas billing
    render "http://127.0.0.1:$port/docs"
    for want in 'Billing API' '1.4.0' 'Create an invoice' 'One invoice by its number' 'Every kind, echoed.'; do
        grep -qF "$want" "$scratch/dom.html" || fail "render (missing \"$want\"; $(wc -c <"$scratch/dom.html") bytes of DOM)"
    done
    n="$(grep -o 'class="opblock-summary-path" data-path="[^"]*"' "$scratch/dom.html" | sort -u | wc -l | tr -d ' ')"
    [ "$n" = 9 ] || fail "render (want the 9 routes drawn, got $n)"
    grep -qF 'data-path="/files/{rest}"' "$scratch/dom.html" || fail "render (a {rest...} route as {rest})"
    stop
    # the control: another server's page draws its document, not billing's
    start $dir/branded.bas branded
    render "http://127.0.0.1:$port/api/docs"
    grep -qF 'data-path="/accounts/{id}"' "$scratch/dom.html" || fail "render control (the branded page drew no route)"
    grep -qF 'Acme &lt;b&gt;&amp;&lt;/b&gt; Co' "$scratch/dom.html" || fail "render control (no branded header)"
    grep -qF 'The balance of one account.' "$scratch/dom.html" || fail "render control (no summary)"
    grep -qF '/invoices' "$scratch/dom.html" && fail "render control (billing's routes on another server's page)"
    stop
    printf 'PASS render (%s drew the billing document: title, version, 9 routes, summaries; the branded one too)\n' "$chrome"
fi

printf 'run_web_swagger: all tiers passed\n'
