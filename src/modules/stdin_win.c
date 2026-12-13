/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * Standard input in the event loop on Windows: whether a read would wait, and
 * the read. `#include`d by src/eval.c before the stdin.lines source.
 *
 * The loop's poll() is WSAPoll, which takes sockets only, and standard input
 * is a pipe, a file or a console. So it is not polled: the loop asks
 * stdin_win_ready() each time round, and shortens its wait while nothing is
 * there (STDIN_WIN_TICK_MS).
 *
 * A PIPE IS ASKED AND NOT READ AHEAD (PeekNamedPipe). A thread blocked in
 * ReadFile would wake the loop sooner, at a cost: Windows makes every other
 * call on that pipe wait for the read, so a child given the same standard
 * input can hang as it starts, asking what kind of handle it has (measured:
 * python3 does, gbasic does not). It would also take input the program had not
 * asked for.
 *
 * A CONSOLE IS READ BY A THREAD, a line at a time and only while lines are
 * watched, since the console echoes and edits a line only while a read is
 * waiting for it. Anything that is neither a pipe nor a file goes the same
 * way: NUL, whose read says end of input at once, among them. */

#define STDIN_WIN_TICK_MS 10
#define STDIN_WIN_UNITS 8192

static HANDLE stdin_win_reader = NULL;
static char stdin_win_bytes[STDIN_WIN_UNITS * 3 + 4];   /* UTF-8 of one read */
static int stdin_win_got = 0;       /* bytes; 0 end of input; -1 nothing, read again */
static wchar_t stdin_win_high = 0;  /* half a surrogate pair the last read ended in */

static HANDLE stdin_win_handle(void) {
    intptr_t h = _get_osfhandle(0);
    return h == -1 || h == -2 ? NULL : (HANDLE)h;
}

static unsigned __stdcall stdin_win_main(void *arg) {
    HANDLE in = arg;
    DWORD mode, got = 0;
    if (!GetConsoleMode(in, &mode)) {
        stdin_win_got = ReadFile(in, stdin_win_bytes, sizeof stdin_win_bytes, &got, NULL) ? (int)got : 0;
        return 0;
    }
    wchar_t w[STDIN_WIN_UNITS + 1];
    int at = 0;
    if (stdin_win_high) {
        w[at++] = stdin_win_high;
    }
    SetLastError(0);
    BOOL ok = ReadConsoleW(in, w + at, STDIN_WIN_UNITS, &got, NULL);
    if (!ok || got == 0) {
        /* Ctrl-C ends a read with nothing in it, which is not the end of input */
        stdin_win_got = GetLastError() == ERROR_OPERATION_ABORTED ? -1 : 0;
        return 0;
    }
    if (w[at] == 0x1A) {            /* Ctrl-Z at the start of a line, then Enter */
        stdin_win_got = 0;
        return 0;
    }
    int n = at + (int)got;
    stdin_win_high = w[n - 1] >= 0xD800 && w[n - 1] <= 0xDBFF ? w[--n] : 0;
    stdin_win_got = n ? WideCharToMultiByte(CP_UTF8, 0, w, n, stdin_win_bytes, sizeof stdin_win_bytes, NULL, NULL) : -1;
    return 0;
}

/* Whether stdin_win_read() would answer without waiting. */
static int stdin_win_ready(void) {
    HANDLE in = stdin_win_handle();
    if (!in) {
        return 1;                   /* no standard input: the read says it is over */
    }
    if (!stdin_win_reader) {
        DWORD type = GetFileType(in), there = 0;
        if (type == FILE_TYPE_DISK) {
            return 1;
        }
        if (type == FILE_TYPE_PIPE) {
            if (PeekNamedPipe(in, NULL, 0, NULL, &there, NULL)) {
                return there > 0;
            }
            if (GetLastError() == ERROR_BROKEN_PIPE) {
                return 1;           /* every writer gone, all of it read */
            }
        }
        stdin_win_reader = (HANDLE)_beginthreadex(NULL, 0, stdin_win_main, in, 0, NULL);
        if (!stdin_win_reader) {
            return 0;               /* asked again next time round */
        }
    }
    return WaitForSingleObject(stdin_win_reader, 0) == WAIT_OBJECT_0;
}

/* read()'s answers, after stdin_win_ready() said yes. `size` is at least
 * sizeof stdin_win_bytes. */
static ssize_t stdin_win_read(char *buffer, size_t size) {
    if (stdin_win_reader) {
        CloseHandle(stdin_win_reader);
        stdin_win_reader = NULL;
        if (stdin_win_got < 0) {
            errno = EAGAIN;
            return -1;
        }
        memcpy(buffer, stdin_win_bytes, (size_t)stdin_win_got);
        return stdin_win_got;
    }
    HANDLE in = stdin_win_handle();
    DWORD got = 0;
    return in && ReadFile(in, buffer, (DWORD)size, &got, NULL) ? (ssize_t)got : 0;
}

/* A READ ONCE BEGUN AT A CONSOLE CANNOT BE TAKEN BACK. CancelSynchronousIo
 * says it did, and the thread returns, but the console host keeps its half and
 * swallows the next line typed (measured 2026-12-13). So when the watch is over
 * a read still waiting goes to whoever reads next: */

/* input()'s fgetc: the line that read is collecting first, if there is one. */
static int stdin_win_getc(void) {
    static int at = 0;
    while (stdin_win_reader) {
        WaitForSingleObject(stdin_win_reader, INFINITE);
        if (at < stdin_win_got) {
            return (unsigned char)stdin_win_bytes[at++];
        }
        int over = stdin_win_got == 0;
        at = 0;
        CloseHandle(stdin_win_reader);
        stdin_win_reader = NULL;
        if (over) {
            return EOF;
        }
    }
    return fgetc(stdin);
}

/* term.open's: no line is wanted, only the keys after it, so the read is ended
 * with an Enter of its own and what it had collected is dropped. A line that
 * was already finished is kept for the next watch. */
static void stdin_win_end_read(void) {
    if (!stdin_win_reader || WaitForSingleObject(stdin_win_reader, 0) == WAIT_OBJECT_0) {
        return;
    }
    INPUT_RECORD enter;
    DWORD did = 0;
    memset(&enter, 0, sizeof enter);
    enter.EventType = KEY_EVENT;
    enter.Event.KeyEvent.bKeyDown = TRUE;
    enter.Event.KeyEvent.wRepeatCount = 1;
    enter.Event.KeyEvent.wVirtualKeyCode = VK_RETURN;
    enter.Event.KeyEvent.wVirtualScanCode = 0x1C;
    enter.Event.KeyEvent.uChar.UnicodeChar = L'\r';
    if (WriteConsoleInputW(stdin_win_handle(), &enter, 1, &did) && did == 1 &&
        WaitForSingleObject(stdin_win_reader, 2000) == WAIT_OBJECT_0) {
        CloseHandle(stdin_win_reader);
        stdin_win_reader = NULL;
    }
}
