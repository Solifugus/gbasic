# shellcheck shell=bash
# build_has MODULE -- is MODULE BUILT INTO the ./gbasic under test?
#
# Source this file, then:
#     if ! build_has sqlite; then printf 'SKIP ... (no sqlite in this build)\n'; exit 0; fi
#
# WHY THE BINARY IS ASKED AND NOT THE MACHINE. Suites used to ask pkg-config
# whether a library is INSTALLED, which is a different question from whether
# THIS gbasic was built with it -- and the two part company exactly where it
# matters. Measured 2026-10-03: MSYS2 carries sqlite3, libcrypto and libxml2 as
# other packages' dependencies while the Windows build deliberately leaves them
# out (they arrive milestone by milestone), so pkg-config said yes, the suites
# ran their tiers, and those tiers FAILED with "not available in this build" --
# a red gate reporting a correct build. On Linux the same split appears on any
# machine with a library's runtime but a build made without it (`make
# SQLITE3_AVAILABLE=0`). tests/run_finio_camt.sh already asked the binary; this
# is that answer, shared.
#
# NOT THE SAME QUESTION AS tests/premise.sh, and the two must not be
# merged. This file asks what THE BINARY can do; that one asks what THE MACHINE
# AND ITS FILESYSTEM can demonstrate -- whether `chmod` governs reading, whether
# there is a `mkfifo`, a peak-RSS meter or a real symlink -- which is a fact
# about neither the binary nor the language. A tier often needs both: one to
# know the feature exists, the other to know its premise can be built.
#
# THE RULE: run a probe that touches MODULE; it is ABSENT only when the binary
# answers with a BUILD REFUSAL -- "... not available in this build", or
# "... requires OpenSSL" for the libcrypto builtins, or the platform's own
# "... not available on Windows" for actors and listeners. Any other outcome means it
# is present, INCLUDING an ordinary error (the xlsx probe opens a file that does
# not exist, which a build WITH xlsx refuses for a different reason). Returns 0
# present, 1 absent, 2 when the probe could not run at all -- a missing binary
# must not read as "absent" and quietly skip a suite.
build_has() {
    local probe
    case "$1" in
        sqlite|pg|odbc|http|webclient|smtp|ldap|xml) probe="load $1" ;;
        # `qt` TAKES NO `load` -- a window block implies no import, so neither
        # does rendering one -- so the probe is a CALL. `ui.run` with nothing
        # open refuses for an ordinary reason on a build WITH Qt and with the
        # build refusal without it, and CONSTRUCTS NOTHING either way, which
        # matters more here than anywhere else in this file: with no display,
        # constructing a QApplication aborts the process uncatchably.
        qt)       probe='x = ui.run()' ;;
        crypto)   probe='x = sha256("build_has")' ;;
        password) probe='x = password_hash("build_has")' ;;
        xlsx)     probe='x = xlsx.open("build_has_no_such.xlsx")' ;;
        # PLATFORM capabilities, not modules: always compiled in, refused at run
        # time where the platform cannot provide them. `self()` opens the root
        # mailbox, which is where an actor refusal would live -- Windows has had
        # actors since 2026-10-03 (docs/windows_port_status.md §22), and the
        # probe stays so a platform that cannot open one is still skipped by
        # name rather than failed. Listeners are refused on Windows today. The listen
        # probe asks for a port that cannot exist, so a platform WITH listeners
        # refuses it for the ordinary reason and NOTHING IS EVER BOUND -- a probe
        # that really listened would leave the event loop serving after main.
        actors)   probe='x = self()' ;;
        listen)   probe=$'load webserver\ns = webserver.listen(70000)' ;;
        # the webserver's TLS (libssl): a certificate that does not exist is
        # refused for its path by a build with TLS, and by one without for that
        tls)      probe=$'load webserver\ns = webserver.listen(0, { tls: { cert: "/no/such/cert.pem", key: "/no/such/key.pem" } })' ;;
        # POSIX SIGNALS -- a child that DIES BY a signal, with no cleanup run.
        # Windows has none: process.stop ends a child with a console control
        # event it handles and exits through. Not a refusal, so asked of the
        # environment the binary runs in, which Windows names in OS=Windows_NT
        # for every process; answered as a refusal so the rule below holds.
        signals)  probe=$'if env("OS") = "Windows_NT" then\n    error "signals are not available on Windows"\nend if' ;;
        # THE PROMPT'S LINE EDITOR (arrows, history, Ctrl-A/K): src/lineedit.c's
        # raw mode is termios, and on Windows `raw_on` declines so the prompt
        # reads plain lines. A known gap, asked the same way as signals.
        lineedit) probe=$'if env("OS") = "Windows_NT" then\n    error "line editing is not available on Windows yet"\nend if' ;;
        # BECOMING THE COMMAND. process.exec replaces this process, so the probe
        # names a command that cannot exist: a platform WITH exec refuses it for
        # the ordinary reason ("could not execute '...': No such file or
        # directory") and NOTHING IS EVER REPLACED, while Windows answers its own
        # "not available on Windows yet". The refusal there comes after the
        # argument checks, so the probe must pass a VALID command -- an empty
        # options record is refused for its missing `command` on both.
        exec)     probe='x = process.exec({ command: "gb_build_has_no_such_command" })' ;;
        *) printf 'build_has: unknown module %s\n' "$1" >&2; return 2 ;;
    esac
    if [ ! -e ./gbasic ] && [ ! -e ./gbasic.exe ]; then
        printf 'build_has: no ./gbasic to ask about %s\n' "$1" >&2
        return 2
    fi
    local f out
    f="$(mktemp "${TMPDIR:-/tmp}/build_has.XXXXXX.bas")"
    printf '%s\n' "$probe" > "$f"
    out="$(./gbasic "$f" 2>&1)"
    rm -f "$f"
    if grep -qE 'not available in this build|requires OpenSSL|not available on Windows' <<<"$out"; then
        return 1
    fi
    return 0
}

# gb_no_display CMD... -- run CMD where Qt cannot reach a display.
#
# On X11 and Wayland that is every door shut: Qt's own detection reaches past
# DISPLAY (it found Wayland through XDG_RUNTIME_DIR with WAYLAND_DISPLAY unset;
# run_qt_loop.sh). WINDOWS HAS NO SUCH VARIABLE: a desktop session always has a
# display, so unsetting these opened the window anyway and every no-display
# tier failed (measured, 2026-11-14). There the platform is NAMED as one that
# does not exist, so Qt fails to start exactly as it does with no display --
# the abort gb_qt_can_display exists to turn into a sentence. What that does
# NOT reproduce is a real session without a desktop (a service in session 0).
gb_no_display() {
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*)
            env -u GBASIC_TUI_SCREEN QT_QPA_PLATFORM=gbasic-no-display "$@" ;;
        *)
            # GBASIC_TUI_SCREEN too: the terminal backend draws to it without
            # a terminal, so with it set a program still "has a display"
            env -u DISPLAY -u GBASIC_TUI_SCREEN -u WAYLAND_DISPLAY -u QT_QPA_PLATFORM \
                -u XDG_RUNTIME_DIR -u XDG_SESSION_TYPE "$@" ;;
    esac
}
