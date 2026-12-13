/* The terminal layer's Windows half (docs/tui_design.md §7.1, §7.2): the
 * console's modes, its input, and giving the terminal back.
 *
 * `#include`d at the end of src/term.c in place of the POSIX half, behind the
 * same include/term.h. The decoder, the widths, the screen and its redraw
 * above it are shared: with virtual-terminal input on, both Windows Terminal
 * and the old console (conhost) deliver the sequences that decoder reads
 * (measured 2026-12-12 with a probe and real keys, in both).
 *
 * HOW INPUT REACHES THE LOOP. The loop waits in poll(), which here is WSAPoll
 * and takes sockets only, and a console handle is not one. So a thread reads
 * the console's records, turns them into the bytes a POSIX terminal would
 * have sent, and writes them into one end of a connected loopback pair; the
 * loop waits on the other end, term_input_fd(), and reads it with
 * term_read(). src/kernel.c's wake channel and src/modules/net.c's are the
 * same shape.
 *
 * FIVE THINGS THE RECORDS DO that a reading of the documentation would miss,
 * each measured:
 *   1. a character can come on a key's RELEASE: pasting an emoji into conhost
 *      sends each half of its surrogate pair on the release of Alt;
 *   2. a character of 0 can be a key: Ctrl+Space is a key down with no
 *      character and no scan code;
 *   3. conhost sends MOUSE_EVENT records BESIDE the SGR report of the same
 *      press, so the records are ignored or each press would count twice;
 *   4. the modes are set once, before the mouse sequences are written.
 *      Turning ENABLE_MOUSE_INPUT off and on again later stopped clicks in
 *      Windows Terminal;
 *   5. conhost announces a size when the alternate screen opens, and twice
 *      for one resize, so a size is a resize only when it is a new one. */

#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef DISABLE_NEWLINE_AUTO_RETURN
#define DISABLE_NEWLINE_AUTO_RETURN 0x0008
#endif

/* In the pair's byte stream, "the size changed": a byte UTF-8 never holds, so
 * no key or paste can be it. It only ends the wait; term_read drops it. */
#define TERM_WAKE_BYTE 0xFF

static DWORD saved_in_mode, saved_out_mode;
static UINT saved_in_cp, saved_out_cp;
static volatile LONG entered = 0;
static volatile LONG resized = 0;
static COORD seen_size;         /* the reader's, once it runs */
static int with_mouse = 0;
static int atexit_installed = 0;
static void (*old_abrt)(int) = SIG_DFL;

/* Held around every write and around the restoring. A console control event
 * arrives on a thread of its own while the program is still drawing: without
 * this a frame could land on the ordinary screen after it was given back. */
static HANDLE screen_lock = NULL;

static HANDLE reader_thread = NULL, reader_stop = NULL;
static SOCKET pair_read = INVALID_SOCKET, pair_write = INVALID_SOCKET;

static HANDLE fd_handle(int fd) {
    intptr_t h = _get_osfhandle(fd);
    return h == -1 || h == -2 ? INVALID_HANDLE_VALUE : (HANDLE)h;
}

static int is_console(int fd, DWORD *mode) {
    HANDLE h = fd_handle(fd);
    return h != INVALID_HANDLE_VALUE && GetConsoleMode(h, mode);
}

/* Asked of the console itself, not isatty(), which says yes to NUL. TERM is
 * not required: nothing sets it in an ordinary Windows console. */
const char *term_unusable(void) {
    DWORD mode;
    if (!is_console(0, &mode)) {
        return "standard input is not a terminal";
    }
    if (!is_console(1, &mode)) {
        return "standard output is not a terminal";
    }
    const char *t = getenv("TERM");
    if (t && strcmp(t, "dumb") == 0) {
        return "TERM is dumb: the terminal cannot position the cursor";
    }
    return NULL;
}

int term_scratch_file(void) {
    wchar_t dir[MAX_PATH + 1], path[MAX_PATH + 1];
    DWORD n = GetTempPathW(MAX_PATH + 1, dir);
    if (n == 0 || n > MAX_PATH || GetTempFileNameW(dir, L"gbt", 0, path) == 0) {
        errno = EIO;
        return -1;
    }
    /* an open file has no unlinking here: it goes when its handle does */
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DeleteFileW(path);
        errno = EIO;
        return -1;
    }
    int fd = _open_osfhandle((intptr_t)h, _O_RDWR | _O_BINARY);
    if (fd < 0) {
        CloseHandle(h);
    }
    return fd;
}

/* ---- writing ------------------------------------------------------------- */

/* UTF-8 to the console as UTF-16, cut only between characters, so no code
 * page and no split write can garble one. */
static int write_console(const char *p, size_t n) {
    HANDLE out = fd_handle(1);
    wchar_t w[4096];
    while (n > 0) {
        size_t take = n < 4096 ? n : 4096;
        if (take < n) {
            size_t cut = take;
            while (cut > 0 && ((unsigned char)p[cut] & 0xC0) == 0x80) {
                cut--;
            }
            take = cut ? cut : take;
        }
        int wn = MultiByteToWideChar(CP_UTF8, 0, p, (int)take, w, 4096);
        for (int at = 0; at < wn;) {
            DWORD did = 0;
            if (!WriteConsoleW(out, w + at, (DWORD)(wn - at), &did, NULL) || did == 0) {
                errno = EIO;
                return -1;
            }
            at += (int)did;
        }
        p += take;
        n -= take;
    }
    return 0;
}

static int lock_screen(DWORD ms) {
    DWORD r = WaitForSingleObject(screen_lock, ms);
    return r == WAIT_OBJECT_0 || r == WAIT_ABANDONED;
}

int term_write(const char *p, size_t n) {
    if (!screen_lock || !lock_screen(INFINITE)) {
        return write_console(p, n);
    }
    /* the screen was given back by a control event: there is nothing to draw on */
    int rc = entered ? write_console(p, n) : 0;
    ReleaseMutex(screen_lock);
    return rc;
}

/* ---- reading --------------------------------------------------------------- */

static int make_pair(void) {
    SOCKET l = socket(AF_INET, SOCK_STREAM, 0), c = INVALID_SOCKET, a = INVALID_SOCKET;
    struct sockaddr_in in, peer, mine;
    int n = sizeof in;
    memset(&in, 0, sizeof in);
    in.sin_family = AF_INET;
    in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (l == INVALID_SOCKET || bind(l, (struct sockaddr *)&in, sizeof in) != 0 || listen(l, 1) != 0 ||
        getsockname(l, (struct sockaddr *)&in, &n) != 0) {
        goto fail;
    }
    c = socket(AF_INET, SOCK_STREAM, 0);
    if (c == INVALID_SOCKET || connect(c, (struct sockaddr *)&in, sizeof in) != 0) {
        goto fail;
    }
    n = sizeof peer;
    a = accept(l, (struct sockaddr *)&peer, &n);
    int mn = sizeof mine;
    /* another program on this machine could have connected first: the bytes
     * here are keys typed, so the peer must be the socket made above */
    if (a == INVALID_SOCKET || getsockname(c, (struct sockaddr *)&mine, &mn) != 0 ||
        peer.sin_port != mine.sin_port || peer.sin_addr.s_addr != mine.sin_addr.s_addr) {
        goto fail;
    }
    closesocket(l);
    u_long nb = 1;
    ioctlsocket(a, FIONBIO, &nb);
    /* a key must not wait for the last one's acknowledgement */
    BOOL on = TRUE;
    setsockopt(c, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on);
    /* a child that held the pair would keep it open past this program */
    SetHandleInformation((HANDLE)a, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation((HANDLE)c, HANDLE_FLAG_INHERIT, 0);
    pair_read = a;
    pair_write = c;
    return 1;
fail:
    if (a != INVALID_SOCKET) closesocket(a);
    if (c != INVALID_SOCKET) closesocket(c);
    if (l != INVALID_SOCKET) closesocket(l);
    return 0;
}

static int send_all(const char *p, size_t n) {
    while (n > 0) {
        int did = send(pair_write, p, (int)n, 0);
        if (did <= 0) {
            return 0;       /* the reading end closed: the screen is being left */
        }
        p += did;
        n -= (size_t)did;
    }
    return 1;
}

/* One UTF-16 unit as UTF-8; `high` keeps the first half of a pair, which
 * arrives in a record of its own. */
static size_t put_unit(char *out, wchar_t unit, wchar_t *high) {
    wchar_t w[2];
    int wn = 1;
    if (unit >= 0xD800 && unit <= 0xDBFF) {
        *high = unit;
        return 0;
    }
    if (unit >= 0xDC00 && unit <= 0xDFFF) {
        if (!*high) {
            return 0;       /* a second half alone is no character */
        }
        w[0] = *high;
        w[1] = unit;
        wn = 2;
    } else {
        w[0] = unit;
    }
    *high = 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, w, wn, out, 4, NULL, NULL);
    return n > 0 ? (size_t)n : 0;
}

/* Whether a key record carries a character (traps 1 and 2 above). A key down
 * with no character is a modifier or a key VT input has already turned into a
 * sequence, except Ctrl+Space, which has no scan code; a release carries one
 * only on Alt. */
static int key_has_character(const KEY_EVENT_RECORD *k) {
    wchar_t c = k->uChar.UnicodeChar;
    if (!k->bKeyDown) {
        return k->wVirtualKeyCode == VK_MENU && c;
    }
    return c || !k->wVirtualKeyCode ||
           (!k->wVirtualScanCode && (k->dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)));
}

#define TERM_RECORDS 128

static unsigned __stdcall reader_main(void *arg) {
    HANDLE in = arg;
    HANDLE waits[2] = { reader_stop, in };
    INPUT_RECORD rec[TERM_RECORDS];
    char out[4096];
    wchar_t high = 0;
    for (;;) {
        DWORD got = 0;
        if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1 ||
            !ReadConsoleInputW(in, rec, TERM_RECORDS, &got)) {
            break;
        }
        size_t n = 0;
        for (DWORD i = 0; i < got; i++) {
            if (rec[i].EventType == WINDOW_BUFFER_SIZE_EVENT) {
                /* the record's own size, not the console's now: there and
                 * back again is two changes, and the screen needs redrawing */
                COORD now = rec[i].Event.WindowBufferSizeEvent.dwSize;
                if (now.X != seen_size.X || now.Y != seen_size.Y) {
                    seen_size = now;
                    InterlockedExchange(&resized, 1);
                    out[n++] = (char)TERM_WAKE_BYTE;
                }
            } else if (rec[i].EventType == KEY_EVENT && key_has_character(&rec[i].Event.KeyEvent)) {
                const KEY_EVENT_RECORD *k = &rec[i].Event.KeyEvent;
                if (k->uChar.UnicodeChar == 3) {
                    /* CTRL-C STILL INTERRUPTS, as with ISIG left on in the
                     * POSIX half. With processed input off the console hands
                     * it over as a character, so the event it would have
                     * raised is raised here, for this console's processes. */
                    GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
                    continue;
                }
                for (int r = 0; r < (k->wRepeatCount ? k->wRepeatCount : 1); r++) {
                    if (n > sizeof out - 8) {
                        if (!send_all(out, n)) {
                            return 0;
                        }
                        n = 0;
                    }
                    n += put_unit(out + n, k->uChar.UnicodeChar, &high);
                }
            }
            if (n > sizeof out - 8) {
                if (!send_all(out, n)) {
                    return 0;
                }
                n = 0;
            }
        }
        /* a batch at a time, so a sequence's characters arrive together */
        if (n && !send_all(out, n)) {
            return 0;
        }
    }
    /* stopped, or the console went away: the program reads end of input */
    shutdown(pair_write, SD_SEND);
    return 0;
}

static void stop_reader(void) {
    if (reader_stop) {
        SetEvent(reader_stop);
    }
    if (pair_read != INVALID_SOCKET) {
        closesocket(pair_read);     /* a thread blocked in send() ends too */
        pair_read = INVALID_SOCKET;
    }
    if (reader_thread) {
        WaitForSingleObject(reader_thread, 2000);
        CloseHandle(reader_thread);
        reader_thread = NULL;
    }
    if (pair_write != INVALID_SOCKET) {
        closesocket(pair_write);
        pair_write = INVALID_SOCKET;
    }
    if (reader_stop) {
        CloseHandle(reader_stop);
        reader_stop = NULL;
    }
}

static int start_reader(void) {
    reader_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (reader_stop && make_pair()) {
        reader_thread = (HANDLE)_beginthreadex(NULL, 0, reader_main, fd_handle(0), 0, NULL);
    }
    if (!reader_thread) {
        stop_reader();
        return 0;
    }
    return 1;
}

int term_input_fd(void) {
    return pair_read == INVALID_SOCKET ? -1 : (int)pair_read;
}

ssize_t term_read(void *buf, size_t n) {
    int got = recv(pair_read, buf, (int)n, 0);
    if (got < 0) {
        errno = WSAGetLastError() == WSAEWOULDBLOCK ? EAGAIN : EIO;
        return -1;
    }
    unsigned char *p = buf;
    int kept = 0;
    for (int i = 0; i < got; i++) {
        if (p[i] != TERM_WAKE_BYTE) {
            p[kept++] = p[i];
        }
    }
    if (got > 0 && kept == 0) {
        errno = EAGAIN;     /* a resize alone: no input, and not its end */
        return -1;
    }
    return kept;
}

/* ---- giving it back ---------------------------------------------------------- */

/* The modes and the ordinary screen, once: whichever of the program's thread
 * and a control event's comes first does it. */
static void restore_now(DWORD lock_ms) {
    int locked = lock_screen(lock_ms);
    if (InterlockedExchange(&entered, 0)) {
        if (with_mouse) {
            write_console(mouse_off_seq, sizeof mouse_off_seq - 1);
        }
        write_console(leave_seq, sizeof leave_seq - 1);
        HANDLE in = fd_handle(0);
        FlushConsoleInputBuffer(in);    /* as TCSAFLUSH: half a sequence is nobody's line */
        SetConsoleMode(in, saved_in_mode);
        SetConsoleMode(fd_handle(1), saved_out_mode);
        SetConsoleCP(saved_in_cp);
        SetConsoleOutputCP(saved_out_cp);
    }
    if (locked) {
        ReleaseMutex(screen_lock);
    }
}

static void restore_and_replay(void) {
    if (!entered) {
        return;
    }
    /* not for ever: a frame being written is held up for as long as a person
     * is selecting text in conhost, and Windows ends a closing program soon */
    restore_now(1000);
    if (stderr_saved >= 0) {
        dup2(stderr_saved, 2);
        term_stderr_replay();
    }
}

/* Ctrl-C, Ctrl-Break, the window closed, logging off, shutting down. Answers
 * FALSE, so what would have happened still does: a handler gBASIC had
 * installed runs, or the program ends with the status Windows gives it. */
static BOOL WINAPI on_control(DWORD event) {
    (void)event;
    restore_and_replay();
    return FALSE;
}

static void on_abort(int sig) {
    restore_and_replay();
    signal(sig, old_abrt);
    raise(sig);
}

static void at_exit_restore(void) {
    term_leave();
}

int term_enter(int mouse) {
    if (entered) {
        return 0;
    }
    HANDLE in = fd_handle(0), out = fd_handle(1);
    if (!is_console(0, &saved_in_mode) || !is_console(1, &saved_out_mode)) {
        return ENOTTY;
    }
    saved_in_cp = GetConsoleCP();
    saved_out_cp = GetConsoleOutputCP();
    if (!screen_lock && !(screen_lock = CreateMutexW(NULL, FALSE, NULL))) {
        return ENOMEM;
    }
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return EIO;
    }
    DWORD raw = saved_in_mode & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT);
    raw |= ENABLE_WINDOW_INPUT | ENABLE_VIRTUAL_TERMINAL_INPUT;
    if (mouse) {
        /* conhost would keep a press for its own selecting */
        raw = (raw & ~(DWORD)ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS | ENABLE_MOUSE_INPUT;
    }
    int columns = 0, rows = 0;
    term_size(&columns, &rows);
    seen_size.X = (SHORT)columns;
    seen_size.Y = (SHORT)rows;
    if (!SetConsoleMode(out, saved_out_mode | ENABLE_PROCESSED_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING |
                                 DISABLE_NEWLINE_AUTO_RETURN) ||
        !SetConsoleMode(in, raw) || !start_reader()) {
        SetConsoleMode(in, saved_in_mode);
        SetConsoleMode(out, saved_out_mode);
        WSACleanup();
        return EIO;
    }
    SetConsoleCP(CP_UTF8);
    SetConsoleOutputCP(CP_UTF8);
    if (!atexit_installed) {
        atexit(at_exit_restore);
        atexit_installed = 1;
    }
    with_mouse = mouse;
    InterlockedExchange(&resized, 0);
    InterlockedExchange(&entered, 1);
    SetConsoleCtrlHandler(on_control, TRUE);
    old_abrt = signal(SIGABRT, on_abort);
    term_write(enter_seq, sizeof enter_seq - 1);
    if (mouse) {
        term_write(mouse_on_seq, sizeof mouse_on_seq - 1);
    }
    return 0;
}

void term_leave(void) {
    if (!reader_thread) {
        return;     /* never entered, or left already */
    }
    stop_reader();
    restore_now(INFINITE);
    SetConsoleCtrlHandler(on_control, FALSE);
    signal(SIGABRT, old_abrt);
    WSACleanup();
}

int term_active(void) {
    return entered != 0;
}

int term_size(int *columns, int *rows) {
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(fd_handle(1), &info)) {
        return -1;
    }
    int c = info.srWindow.Right - info.srWindow.Left + 1;
    int r = info.srWindow.Bottom - info.srWindow.Top + 1;
    if (c <= 0 || r <= 0) {
        return -1;
    }
    *columns = c;
    *rows = r;
    return 0;
}

int term_take_resized(void) {
    return (int)InterlockedExchange(&resized, 0);
}
