# THE NETWORK A CONTAINER BUILD NEEDS, ASKED BEFORE THE CONTAINER.
#
# Sourced by tools/build-release-tarball.sh and tools/build-linux-package.sh,
# both of which start a fresh image and install packages into it. Without this
# they discover a dead network thirty lines into apt's own output, as
# `E: Unable to locate package build-essential` -- which reads like a broken
# build, or a broken base image, and is neither.
#
# MEASURED 2026-12-20, at a Barnes & Noble: a Meraki captive portal answers
# EVERY plain-http request with a 307 to its splash page
# (na.network-auth.com/splash/...), while https is untouched -- `git push` and
# every https check that evening went through. A bare ubuntu:22.04 ships no
# ca-certificates at all, so apt follows the redirect, cannot verify it, and
# cannot fetch the one package that would let it. Both release tarballs failed
# that way and reported nothing about a network.
#
# SO IT IS ASKED OF PLAIN HTTP, which is what apt in an old base image speaks.
# Asking https -- the obvious probe -- would have answered that the network was
# fine, which is the premise-of-the-doer mistake: the question belongs to the
# process that will do the work, not to the one asking.
#
# Controlled BOTH WAYS when it was written, since a check that cannot fail is
# no check: against the live portal, which it named; and against a plain 200
# from a loopback http server, which loopback does not intercept, which it
# passed.
gb_net_for_packages() {
    url="${1:-http://archive.ubuntu.com/ubuntu/dists/jammy/InRelease}"
    out="$(curl -sS -o /dev/null -w '%{http_code} %{redirect_url}' --max-time 20 "$url" 2>/dev/null)" || {
        printf 'no answer at all from %s\n' "$url"
        return 1
    }
    code="${out%% *}"
    redirect="${out#* }"
    case "$code" in
        000)
            printf 'plain http to %s got nowhere\n' "$url"
            return 1
            ;;
        200|30[12378])
            case "$redirect" in
                *network-auth*|*captive*|*splash*|*hotspot*|*login*)
                    printf 'a captive portal answers plain http (%s), so a container cannot install packages: %s\n' \
                        "$code" "${redirect%%\?*}"
                    return 1
                    ;;
            esac
            ;;
    esac
    return 0
}

# Refuse with one line, naming what to do about it.
gb_require_net_for_packages() {
    if ! why="$(gb_net_for_packages "$@")"; then
        printf 'FAIL: %s\n' "$why" >&2
        printf '      This build installs packages into a fresh image. Clear the portal in a\n' >&2
        printf '      browser, or build from a network that does not intercept http.\n' >&2
        return 1
    fi
    return 0
}
