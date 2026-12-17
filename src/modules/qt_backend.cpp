/* SPDX-License-Identifier: Apache-2.0
 * Copyright 2026 Matthew C. Tedder. See LICENSE and LICENSING.md.
 *
 * THE QT BACKEND. docs/qt_gui_design.md §0.2 shipped the declarative half with
 * no Qt -- a `window` block that parses, validates, refuses and binds an
 * introspectable record -- and said in as many words what was missing: "what
 * does not exist is anything that RENDERS it". This is that, and it is
 * assembled from pieces that were measured first rather than designed here.
 *
 * FOUR THINGS COME FROM MEASUREMENT AND ARE NOT RE-ARGUED:
 *
 * 1. QT OWNS THE LOOP (§5.1, direction A). gBASIC's own loop is one `poll()`
 *    and Qt's is the one that must wait, because Qt opens NESTED loops -- a
 *    modal dialog, QMessageBox, QMenu::exec(), drag-and-drop -- and under the
 *    other direction gBASIC's poll never runs for the dialog's whole life
 *    (measured: a 651 ms gap over a 600 ms dialog, a webserver answering
 *    nothing). So gBASIC's sources ride a Qt timer here, which is serviced
 *    inside a nested loop as a notifier is.
 *
 * 2. EVERY SOURCE MUST BE DRAINED. A `QSocketNotifier` is level-triggered and
 *    the probe that did not read its pipe fired 545,066 times for one byte.
 *    The tick below cannot have that defect by construction -- it runs
 *    gBASIC's real loop body, which reads -- and the contract is written down
 *    because the next source added here may not be a timer.
 *
 * 3. NO DISPLAY IS A SENTENCE, NEVER AN ABORT (§0.3). `gb_qt_can_display()`
 *    asks Qt in a forked child, because `qFatal` cannot be caught and the
 *    environment cannot be read instead. NOTHING IN THIS FILE MAY CONSTRUCT A
 *    QApplication WITHOUT THAT ANSWER FIRST -- `gb_qt_begin` is where the
 *    order is enforced.
 *
 * 4. CONSTRUCTION IS A TABLE; EVERYTHING ELSE IS BY NAME (§1). The 2026-10-14
 *    probe drove real widgets through `QMetaObject`: properties set and read
 *    by name with a misspelling refused, a signal connected by name to one
 *    generic relay. Only CONSTRUCTION needs a table, because a QWidget
 *    constructor is not Q_INVOKABLE -- and the table is eight words long,
 *    against the 75 properties QPushButton alone exposes. That ratio is the
 *    whole argument for the by-name route.
 *
 * WHAT IS DELIBERATELY NOT HERE, so nobody reads its absence as an oversight:
 * two-way binding (a `form to edit` currently populates and is read back on
 * demand -- the watcher pair is the next increment), `tabs`/`cells`/`table`
 * (not in the validated vocabulary either), and the data-driven builder (§4).
 */
#include "qt_backend.h"
#include "ui_backend.h"
#include <cstring>

#include <QApplication>
#include <cmath>
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include <QCheckBox>
#include <QEvent>
#include <QSplitter>
#include <QScrollArea>
#include <QDialog>
#include <QComboBox>
#include <QInputDialog>
#include <QFontDialog>
#include <QColorDialog>
#include <QDateTimeEdit>
#include <QCalendarWidget>
#include <QProgressBar>
#include <QDoubleSpinBox>
#include <QSlider>
#include <QTimeZone>
#include <QButtonGroup>
#include <QRadioButton>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QMenuBar>
#include <QMainWindow>
#include <QDockWidget>
#include <QStatusBar>
#include <QToolBar>
#include <QMenu>
#include <QAction>
#include <QGridLayout>
#include <QTabWidget>
#include <QTabBar>
#include <QToolTip>
#include <QHelpEvent>
#include <QClipboard>
#include <QMimeData>
#include <QTreeWidget>
#include <QTableWidget>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QMessageBox>
#include <QPointer>
#include <QKeyEvent>
#include <QKeySequence>
#include <QAbstractButton>
#include <QAbstractScrollArea>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QWheelEvent>
#include <QScrollBar>
#include <QAbstractTableModel>
#include <QTableView>
#include <QFrame>
#include <QMetaEnum>
#include <QStyle>
#include <QIcon>
#include <QSignalBlocker>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QPalette>
#include <QTextBlock>
#include <QCursor>
#include <QFileDialog>
#include <QFileInfo>
#include <QDialogButtonBox>
#if HAVE_KSYNTAX
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/SyntaxHighlighter>
#include <KSyntaxHighlighting/Theme>
#endif
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPlainTextDocumentLayout>
#include <QTextBrowser>
#include <QToolButton>
#include <QCryptographicHash>
#include <QFile>
#include <QSet>
#include <QMetaMethod>
#include <QMetaObject>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariant>
#include <QVector>
#include <QWidget>

#include <QGuiApplication>
#include <QBuffer>
#if HAVE_QT_SVG
#include <QSvgRenderer>
#endif
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------------ */
/* The display question. Separate from everything else, and callable
 * before any Qt object exists -- which is the requirement.            */
/* ------------------------------------------------------------------ */

extern "C" int gb_qt_can_display(void) {
    /* Cached: the answer cannot change inside one process, and the caller
     * would otherwise pay a fork for the refusal check and another for the
     * one `gb_qt_begin` makes on its own behalf. */
    static int answer = -1;
    if (answer >= 0) {
        return answer;
    }
#ifdef _WIN32
    /* WINDOWS HAS NO fork, so the child is this executable run again with
     * GBASIC_QT_PROBE=1 in its environment, which makes it do the one thing
     * the forked child does (qt_probe_child_if_asked, below) before its main
     * runs. Its stderr is NUL for the same reason as below, and NUL is the
     * only handle it inherits: a running program's sockets and pipes must not
     * leak into it. */
    wchar_t exe[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) {
        answer = 0;
        return 0;
    }
    /* this process's environment, plus the flag */
    std::wstring env;
    if (wchar_t *block = GetEnvironmentStringsW()) {
        for (const wchar_t *p = block; *p; p += wcslen(p) + 1) {
            if (_wcsnicmp(p, L"GBASIC_QT_PROBE=", 16) != 0) {
                env.append(p);
                env.push_back(L'\0');
            }
        }
        FreeEnvironmentStringsW(block);
    }
    env.append(L"GBASIC_QT_PROBE=1");
    env.push_back(L'\0');
    env.push_back(L'\0');
    SECURITY_ATTRIBUTES sa = { sizeof sa, nullptr, TRUE };
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                             OPEN_EXISTING, 0, nullptr);
    if (nul == INVALID_HANDLE_VALUE) {
        answer = 0;
        return 0;
    }
    SIZE_T attr_size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    std::vector<unsigned char> attr_buf(attr_size);
    LPPROC_THREAD_ATTRIBUTE_LIST attrs = (LPPROC_THREAD_ATTRIBUTE_LIST)attr_buf.data();
    BOOL ok = InitializeProcThreadAttributeList(attrs, 1, 0, &attr_size) &&
              UpdateProcThreadAttribute(attrs, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &nul,
                                        sizeof nul, nullptr, nullptr);
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
    STARTUPINFOEXW si;
    ZeroMemory(&si, sizeof si);
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul;
    si.StartupInfo.hStdOutput = nul;
    si.StartupInfo.hStdError = nul;
    si.lpAttributeList = attrs;
    PROCESS_INFORMATION pi;
    ok = ok && CreateProcessW(exe, &cmd[0], nullptr, nullptr, TRUE,
                              CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT |
                                  EXTENDED_STARTUPINFO_PRESENT,
                              &env[0], nullptr, &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(attrs);
    CloseHandle(nul);
    if (!ok) {
        answer = 0;
        return 0;
    }
    DWORD code = 1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    answer = code == 0 ? 1 : 0;
    return answer;
#else
    /* THE CHILD IS THE ONE THAT MAY DIE. It constructs a real
     * QGuiApplication -- the thing that would abort -- and exits 0 only if
     * that succeeded. The parent reads a status rather than sharing the fate,
     * so it survives to print one sentence. */
    pid_t pid = fork();
    if (pid < 0) {
        answer = 0;
        return 0;
    }
    if (pid == 0) {
        /* Qt's own complaint on the way down would reach the user's stderr,
         * and replacing it with a sentence of ours is the point. */
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, 2);
        }
        int argc = 1;
        static char arg0[] = "gbasic";
        char *argv[] = { arg0, nullptr };
        QGuiApplication probe(argc, argv);
        _exit(0);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        answer = 0;
        return 0;
    }
    answer = (WIFEXITED(status) && WEXITSTATUS(status) == 0) ? 1 : 0;
    return answer;
#endif
}

#ifdef _WIN32
/* The child half of the Windows display question. It runs while this object's
 * statics are constructed, before main, in WHATEVER executable links the
 * backend -- gbasic.exe, or a test probe under tests/qt, which has no
 * `--qt-probe` of its own. An argument for gbasic's main did not work for
 * those: the probe re-ran itself as a probe, which re-ran itself, until the
 * suite's timeout (measured, 2026-11-14). A platform that cannot start
 * aborts here, in this process, and the parent reads its exit status. */
static void qt_probe_child_messages(QtMsgType type, const QMessageLogContext &, const QString &) {
    if (type == QtFatalMsg) {
        ExitProcess(3);
    }
}

/* Every window this thread is about to create passes through here. A dialog
 * box (class #32770, which is what MessageBoxW makes) means Qt is about to
 * tell a person it could not start; the answer is "no", and the box is never
 * shown. A platform that starts creates no dialog while it does. */
static LRESULT CALLBACK qt_probe_child_windows(int code, WPARAM w, LPARAM l) {
    if (code == HCBT_CREATEWND) {
        const CBT_CREATEWNDW *c = (const CBT_CREATEWNDW *)l;
        LPCWSTR cls = c && c->lpcs ? c->lpcs->lpszClass : nullptr;
        if (cls && IS_INTRESOURCE(cls) && LOWORD((ULONG_PTR)cls) == 0x8002) {
            ExitProcess(3);
        }
    }
    return CallNextHookEx(nullptr, code, w, l);
}

static int qt_probe_child_if_asked(void) {
    char flag[4];
    DWORD n = GetEnvironmentVariableA("GBASIC_QT_PROBE", flag, sizeof flag);
    if (n != 1 || flag[0] != '1') {
        return 0;
    }
    /* QT SAYS "NO PLATFORM PLUGIN" WITH A MESSAGE BOX on Windows: Qt6Gui.dll
     * calls MessageBoxW itself, past any message handler. The box appeared on
     * the user's desktop, from a process nobody could see, and the child
     * waited on it for ever and so did its parent (measured, 2026-11-14, with
     * QT_QPA_PLATFORM naming no plugin: a message handler alone did not stop
     * it). So the window hook below ends the child before any dialog is
     * created; the message handler covers a fatal message that is only
     * printed; and Windows' own crash dialogs for an abort are switched off. */
    SetWindowsHookExW(WH_CBT, qt_probe_child_windows, nullptr, GetCurrentThreadId());
    qInstallMessageHandler(qt_probe_child_messages);
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    int argc = 1;
    static char arg0[] = "gbasic";
    char *argv[] = { arg0, nullptr };
    {
        QGuiApplication probe(argc, argv);
    }
    ExitProcess(0);
}
[[maybe_unused]] static int qt_probe_child_ran = qt_probe_child_if_asked();
#endif

/* ------------------------------------------------------------------ */

static GbUiInvokeFn g_invoke = nullptr;
/* ONE DOOR INTO gBASIC -- defined with the retire list it drains, below, and
 * declared here because the first of its four callers is a relay above it. */
static void invoke_handler(const char *handler);
static GbUiCellFn g_cell = nullptr;
static GbUiTickFn g_tick = nullptr;
static GbUiClosedFn g_closed = nullptr;

extern "C" void gb_qt_set_callbacks(GbUiInvokeFn invoke, GbUiTickFn tick,
                                    GbUiClosedFn closed, GbUiCellFn cell) {
    g_invoke = invoke;
    g_tick = tick;
    g_closed = closed;
    g_cell = cell;
}

/* ONE GENERIC RELAY per connection. A widget's signal reaches `fire()` and
 * `fire()` calls back into gBASIC with the handler's NAME -- which is what
 * `gi_signal_marshal` already does for GTK, so this is a shipped pattern in a
 * new translation unit rather than a new idea. */
class GbQtRelay : public QObject {
    Q_OBJECT
public:
    QByteArray handler;
public slots:
    void fire();
    /* A SIGNAL THAT CARRIES WHICH THING IT IS ABOUT, which `fire()` throws
     * away. Chosen by the signal's own parameter type in `gb_qt_connect`, and
     * only for an EXACT type match -- QMetaObject::connect by index does not
     * check argument types, so a `clicked(bool)` reaching `fireIndex(int)`
     * would read four bytes out of a one-byte bool. */
    void fireAt(QPoint at);
    void fireIndex(int index);
    void tick();
};

/* A SUBCLASS ONLY FOR THE FALLBACK. accept() and reject() are both PROTECTED
 * on QFileDialog -- a QMessageBox's buttons hid that, since a box can be
 * answered from outside by clicking the real one, where a chooser's buttons are
 * private children.
 *
 * BUT THE REAL BUTTONS ARE STILL THE ROUTE, measured: the chooser's name field
 * is `fileNameEdit` and its button box is `buttonBox`, so typing a path and
 * pressing the AcceptRole button (labelled Open, Save or Choose by mode) is
 * exactly what a person does -- the same rule `gb_qt_answer` already follows,
 * and it buys something a direct accept() does not. QT DISABLES THAT BUTTON
 * for a path that is not there, so the refusal comes from Qt's own rule rather
 * than from a reimplementation of it, and the warning box accept() would have
 * put up never appears. That box was a HANG rather than a failure: it opens a
 * second nested loop from inside the first one's pump tick, which Qt will not
 * re-enter, so nothing could reach either dialog.
 *
 * Declared here rather than beside the dialog code so moc's output, included a
 * few lines below, can see it. */
class GbQtChooser : public QFileDialog {
    Q_OBJECT
public:
    using QFileDialog::QFileDialog;
    void drive_reject() { reject(); }
};

void GbQtRelay::fire() {
    if (g_invoke) {
        invoke_handler(handler.constData());
    }
}

/* WHICH TAB AN EVENT IS ABOUT, held while one handler runs -- `ui.gutter_click`
 * and `ui.wheel`'s arrangement, reused rather than re-argued: a handler in this
 * backend takes no arguments, so the event is ASKED FOR instead.
 *
 * -1 MEANS NO TAB, which covers both "no handler is running" and "the click was
 * not over a tab" -- a right-click on a tab widget's PAGE propagates up to the
 * tab widget and emits the same signal, and `tabAt` answers -1 for it. Both are
 * `unknown` from gBASIC, which is the truthful answer to "which tab was this
 * about": none was.
 *
 * SAVED AND RESTORED around the handler rather than merely cleared, because a
 * handler may open a modal window whose own handler asks (§0.31 bounds the
 * nesting at 16 but does not forbid it), and a bare reset to -1 would leave the
 * outer handler unable to ask again after the inner one returned. */
static int g_tabclick = -1;

/* THE TAB BAR BEHIND A WIDGET, which is what `tabAt` has to be asked of -- a
 * QTabWidget is not one, it CONTAINS one. */
static QTabBar *tab_bar_of(QWidget *w) {
    if (!w) {
        return nullptr;
    }
    if (QTabBar *b = qobject_cast<QTabBar *>(w)) {
        return b;
    }
    if (QTabWidget *t = qobject_cast<QTabWidget *>(w)) {
        return t->tabBar();
    }
    return nullptr;
}

void GbQtRelay::fireAt(QPoint at) {
    /* THE POINT ARRIVES IN THE EMITTING WIDGET'S COORDINATES and the bar is
     * not at its origin, which is the whole of what this mapping is for.
     * MEASURED with `tabPosition: South`: a context event sent to the bar
     * propagates to the QTabWidget and arrives at 124,285 where the bar's own
     * y is 271, so an unmapped `tabAt` answers **-1** -- "no tab" for a click
     * that was squarely on one. With tabs at the top the bar IS at the origin
     * and the two agree, which is why the fixture puts them at the bottom:
     * comfortable test data would have hidden this exactly. */
    int tab = -1;
    QWidget *w = qobject_cast<QWidget *>(parent());
    QTabBar *bar = tab_bar_of(w);
    if (bar && w) {
        tab = bar->tabAt(bar == w ? at : bar->mapFrom(w, at));
    }
    int prev = g_tabclick;
    g_tabclick = tab;
    if (g_invoke) {
        invoke_handler(handler.constData());
    }
    g_tabclick = prev;
}

void GbQtRelay::fireIndex(int index) {
    /* ONLY A TAB WIDGET'S int IS A TAB INDEX. The slot is connected to any
     * single-int signal, because that is one rule rather than a list of signal
     * names a new Qt version silently falls off -- but what it RECORDS is
     * narrowed here, since `stateChanged(int)` on a check box -- which the
     * fixture declares as the over-correction guard -- is an int about
     * something else entirely, and answering it from `ui.which_tab` would be a
     * wrong answer wearing a plausible number. */
    int prev = g_tabclick;
    QWidget *w = qobject_cast<QWidget *>(parent());
    if (tab_bar_of(w)) {
        g_tabclick = index;
    }
    if (g_invoke) {
        invoke_handler(handler.constData());
    }
    g_tabclick = prev;
}

extern "C" int gb_qt_which_tab(void) { return g_tabclick; }

void GbQtRelay::tick() {
    /* ONE NON-BLOCKING ITERATION OF gBASIC'S LOOP. It drains by construction,
     * running the real loop body; see note 2 at the top of this file. */
    if (g_tick && !g_tick()) {
        /* `exit(0)` for the reason `gb_qt_stop` gives: `quit()` closes every
         * window, which is not what "gBASIC's loop has no more work" means. */
        QCoreApplication::exit(0);
    }
}

#include "qt_backend.moc"

/* A node is whatever a handle points at: a window, a container, or a part.
 * One struct for all three so the C side can pass any of them as a parent
 * without a second handle kind. `layout` is where children go and is null on
 * a part; `root` is the owning window, which is what makes a part findable by
 * name from a handler's target. */
struct GbQtNode {
    QWidget *widget = nullptr;
    QLayout *layout = nullptr;
    /* WHERE CHILDREN ARE PARENTED, when that is not `widget` itself. ROOT ONLY,
     * and only for a QMainWindow root (§0.30): a QMainWindow's own layout
     * belongs to Qt -- it places the dock areas, the status bar and the tool
     * bars around a CENTRAL WIDGET -- so the declaration's items are parented
     * to that central widget while `widget` stays the window, which is what
     * keeps `ui.read(win, "app", "windowTitle")`, `ui.close` and
     * `on app.closed` reaching the frame. Null everywhere else, and every
     * reader falls back to `widget`. */
    QWidget *host = nullptr;
    /* THE DECLARED WORD, kept because a RECONCILE has to know what a child IS:
     * `ui.refresh(win, name, items)` keeps a child whose name AND word are
     * unchanged, and a name alone is not enough -- a `field` replaced by a
     * `source` under one name is a different widget, and keeping the old one
     * would leave the window showing what the record no longer says. Set at
     * the doors that build from a declaration. */
    QByteArray word;
    /* A NODE THAT IS A QObject AND NOT A WIDGET -- a menu `item`, which is a
     * QAction. Kept in its own field rather than widening `widget`, so every
     * door that needs a real widget keeps a type that says so and cannot be
     * handed an action by accident. */
    QObject *object = nullptr;
    /* A `row` INSIDE `cells` IS NOT A WIDGET EITHER: it is a ROW OF THE GRID,
     * so it has no box of its own and its children go into the parent's
     * QGridLayout at (grid_row, grid_col++). `grid_row` is -1 on everything
     * that is not one, which is how a leaf written directly inside `cells` --
     * where there is no row to put it in -- is refused rather than placed at
     * some default position. `grid_next_row` belongs to the `cells` node and
     * is what makes each `row` the next one down. */
    int grid_row = -1;
    int grid_col = 0;
    int grid_next_row = 0;
    /* A `docks` BLOCK'S AREA, and the first pane put in it (§0.30). The block
     * is not a widget -- Qt has no object for a dock area, `addDockWidget`
     * taking it as an argument -- so the node carries the area itself, and
     * `dock_first` is what lets the second and later panes be TABBED onto the
     * first rather than stacked down the edge. -1 on everything that is not
     * one. */
    int dock_area = -1;
    QDockWidget *dock_first = nullptr;
    GbQtNode *root = nullptr;
    bool is_form = false;
    /* ROOT ONLY. `closed_handler` is the function `on app.closed` named, held
     * here rather than connected because A QWidget HAS NO `closed` SIGNAL --
     * closing is an EVENT, so the by-name signal route has nothing to find and
     * `gb_qt_connect` would refuse a handler that is perfectly well formed.
     *
     * `closing` is a RE-ENTRY GUARD and not bookkeeping: the handler runs while
     * the window is still registered (which is what makes reading the form in
     * it possible), so a handler that closes the window again would arrive back
     * here through `QWidget::close()`. One flag, set before the handler runs. */
    QByteArray closed_handler;
    bool closing = false;
    /* ADDRESSED BY NAME, AND NOT EVERY NAMED THING IS A WIDGET: a menu `item`
     * is a QAction, which descends from QObject and not from QWidget. Holding
     * QObject* is what lets one registry serve both -- properties, signals and
     * `ui.read` all work through QObject, so the three doors that genuinely
     * need a widget (`grow`, a view's edit triggers, a table's cells) cast
     * and refuse instead of there being a second registry to keep in step. */
    QHash<QString, QObject *> parts;   /* root only */
};

/* WHERE A CHILD OF THIS NODE GOES. One place, so the QMainWindow case cannot
 * be forgotten at one door out of several -- which is the drift this backend
 * tripwires against elsewhere. */
/* A DOCK AREA'S WORD. One place, so the declaration's vocabulary and Qt's
 * enum cannot drift -- and it answers -1 for a word it does not know rather
 * than defaulting to an area, since a pane that quietly appeared on the wrong
 * edge is the silent class this backend is tested against. */
static int dock_area_of(const char *word) {
    if (!word) {
        return -1;
    }
    if (strcmp(word, "left") == 0)   { return (int)Qt::LeftDockWidgetArea; }
    if (strcmp(word, "right") == 0)  { return (int)Qt::RightDockWidgetArea; }
    if (strcmp(word, "top") == 0)    { return (int)Qt::TopDockWidgetArea; }
    if (strcmp(word, "bottom") == 0) { return (int)Qt::BottomDockWidgetArea; }
    return -1;
}

static const char *dock_area_word(int area) {
    switch (area) {
    case (int)Qt::LeftDockWidgetArea:   return "left";
    case (int)Qt::RightDockWidgetArea:  return "right";
    case (int)Qt::TopDockWidgetArea:    return "top";
    case (int)Qt::BottomDockWidgetArea: return "bottom";
    default: break;
    }
    return "none";
}

/* A HANDLER IS RUNNING, AND HOW DEEP (§0.31). Four places call back into
 * gBASIC -- a relayed signal, a wheel, a gutter click and a close -- and what
 * they have in common is that the interpreter may do ANYTHING from inside a Qt
 * call that is still on the stack, including destroying the widgets or items
 * that call belongs to.
 *
 * REPORTED FROM THE STUDIO BENCH WITH VALGRIND NAMING BOTH ENDS: `ui.select`
 * on a tree emits `itemSelectionChanged`, the handler calls `ui.refresh`, a
 * tree refresh DELETES EVERY ITEM, and `QTreeWidgetItem::setSelected` then
 * runs on with `this` freed. Severity high -- it segfaulted about three runs
 * in five, and when it did not it answered `unknown` for a row just selected.
 *
 * A RE-LOOKUP CANNOT FIX IT, which is the measurement that produced this
 * counter: the first attempt looked the item up again after `setCurrentItem`,
 * and valgrind still objected INSIDE `setSelected` -- because that call emits
 * the signal ITSELF, so the handler frees the item while the call that is
 * freeing it is the one still executing. Nothing the caller does can help.
 *
 * SO THE DELETION WAITS, which is §0.17's own arrangement for a window closed
 * from inside its own event dispatch, reached here by the same reasoning:
 * while a handler is on the stack an item is TAKEN OUT of its widget -- so it
 * stops being found, which is what a refresh means -- and kept ALIVE until the
 * outermost handler returns. Measured: `setSelected` on an item with no model
 * returns at once, so a taken-out item makes the rest of the call a harmless
 * no-op rather than a crash. */
static int g_handler_depth = 0;
static int g_handler_max = 0;      /* measurement seam; see GB_QT_DEPTH_TRACE */
static QList<QTreeWidgetItem *> g_retired_items;

static void retired_items_drain(void) {
    while (!g_retired_items.isEmpty()) {
        delete g_retired_items.takeLast();
    }
}

/* ONE DOOR INTO gBASIC, so the depth cannot be tracked at three sites and
 * forgotten at the fourth -- the drift this backend tripwires against
 * elsewhere, and the reason `qt_fill_menu` serves a toolbar too. */
static void invoke_handler(const char *handler) {
    if (!g_invoke || !handler || !*handler) {
        return;
    }
    g_handler_depth++;
    if (g_handler_depth > g_handler_max) {
        g_handler_max = g_handler_depth;
    }
    g_invoke(handler);
    g_handler_depth--;
}

/* WHERE THE DRAIN HAPPENS, AND THE FIRST ANSWER WAS WRONG. Draining when the
 * handler depth returns to zero is NOT safe, which valgrind said plainly: the
 * call that emitted the signal is STILL ON THE STACK at depth zero, so
 * `setSelected` went on executing on an item the drain had just deleted --
 * the same crash moved a few instructions later.
 *
 * THE SAFE MOMENT IS A FRESH ENTRY FROM gBASIC, which is §0.17's arrangement
 * for a retired window reached by the same reasoning: at the top of a verb
 * dispatch, with no handler running, nothing of ours is on the stack at all.
 * `src/modules/ui.c` calls this there, and the depth test is here rather than
 * at the call site so a second caller cannot get it wrong. */
extern "C" int gb_qt_handler_depth(void) { return g_handler_depth; }

extern "C" int gb_qt_handler_max(void) { return g_handler_max; }

extern "C" void gb_qt_retire_drain(void) {
    if (g_handler_depth == 0) {
        retired_items_drain();
    }
}

static QWidget *host_of(GbQtNode *n) {
    if (!n) {
        return nullptr;
    }
    return n->host ? n->host : n->widget;
}

static QApplication *g_app = nullptr;
static QVector<GbQtNode *> g_nodes;
static int g_fake_argc = 1;
static char g_fake_arg0[] = "gbasic";
static char *g_fake_argv[] = { g_fake_arg0, nullptr };

static void say(char *err, size_t err_size, const QByteArray &text) {
    if (err && err_size) {
        snprintf(err, err_size, "%s", text.constData());
    }
}

static GbQtNode *node_new(void) {
    GbQtNode *n = new GbQtNode();
    g_nodes.append(n);
    return n;
}

/* EVERY ROOT WINDOW CARRIES ONE, whether or not a handler was declared -- and
 * that is the load-bearing half. The BOOKKEEPING is unconditional, because
 * gBASIC's registry has to stop reporting a dismissed window as open however
 * it was dismissed; the HANDLER is the optional part. A filter installed only
 * where `on app.closed` appears would leave a program that declared no handler
 * reading from a window nobody can see.
 *
 * NO Q_OBJECT: `eventFilter` is a virtual, so there is no signal or slot here
 * for moc to generate, and this class is declared after GbQtNode -- which is
 * below the moc include -- precisely because it needs one. */
class GbQtCloser : public QObject {
public:
    GbQtNode *node = nullptr;
protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
};

/* A TABLE THAT ASKS FOR ITS CELLS. The million-row path §0.6 deferred, and the
 * reason it is affordable is one measurement: a QTableView asks `data()` only
 * for what is VISIBLE -- 27 calls for 100 rows and 27 for a million, 87 for a
 * taller viewport, and `scrollToBottom` on a million cost 54 in total, jumping
 * straight to the last row rather than touching anything on the way. So the
 * cost is the viewport and not the table.
 *
 * `rowCount` IS WHAT IT WAS TOLD, not something it counts: the rows are
 * wherever the program keeps them and this side never sees them. Setting it
 * resets the model, which is how Qt is told to re-ask -- and is therefore also
 * how "the data changed" is said.
 *
 * A FAILED CALLBACK DRAWS AN EMPTY CELL rather than stopping the program, and
 * that is forced rather than chosen: `data()` is called during a PAINT, with
 * Qt's own frames between us and anything that could unwind, so there is
 * nowhere to raise to. The gBASIC side reports the raise through its own
 * channel instead. */
static int alignment_from_text(const char *align);

class GbQtAskModel : public QAbstractTableModel {
public:
    QByteArray cell_fn;
    /* THE BLOCK ASKING, given to an `ask` that takes it; empty for a table
       part */
    QByteArray block_id;
    /* A ROW'S NAME, asked as a cell is (a block's `ask_row_name`); empty,
       the row header numbers the rows from 1 as Qt's own does */
    QByteArray row_fn;
    /* ASKED COLUMNS (a block's `column_count` and `ask_column_name`): the
       count instead of `headers`, each heading asked as a row's name is;
       and a row's alignment asked (`ask_row_align`). Each answer is kept
       until the model is reset, since Qt asks a header and an alignment at
       every paint and a cell's alignment once a cell */
    QByteArray col_fn;
    QByteArray row_align_fn;
    int cols = -1;
    mutable QHash<int, QString> row_names, col_names;
    mutable QHash<int, int> row_aligns;
    QStringList headers;
    int rows = 0;
    /* A COLUMN'S DECLARED ALIGNMENT (`align:`), answered for
     * Qt::TextAlignmentRole. The model knew only DisplayRole, so a column of
     * numbers could not be right-aligned at all (asked for by gBASIC Studio):
     * the value's kind is gone before Qt sees the text. */
    QHash<int, int> aligns;
    int rowCount(const QModelIndex &parent) const override {
        return parent.isValid() ? 0 : rows;
    }
    int columnCount(const QModelIndex &parent) const override {
        return parent.isValid() ? 0 : (cols >= 0 ? cols : (int)headers.size());
    }
    /* one answer of a one-argument function (a name or an alignment),
       empty when the function is gone or raised */
    QString ask_one(const QByteArray &fn, int n) const {
        char *text = nullptr;
        if (!g_cell || !g_cell(fn.constData(), n, -1, block_id.isEmpty() ? nullptr : block_id.constData(), &text)) {
            return QString();
        }
        QString out = QString::fromUtf8(text ? text : "");
        free(text);
        return out;
    }
    QVariant headerData(int section, Qt::Orientation o,
                        int role) const override {
        if (role == Qt::DisplayRole && o == Qt::Vertical && !row_fn.isEmpty()) {
            auto it = row_names.constFind(section);
            if (it == row_names.constEnd()) {
                it = row_names.insert(section, ask_one(row_fn, section));
            }
            return it.value();
        }
        if (role == Qt::DisplayRole && o == Qt::Horizontal && !col_fn.isEmpty()) {
            auto it = col_names.constFind(section);
            if (it == col_names.constEnd()) {
                it = col_names.insert(section, ask_one(col_fn, section));
            }
            return it.value();
        }
        if (role != Qt::DisplayRole || o != Qt::Horizontal || cols >= 0) {
            return QAbstractTableModel::headerData(section, o, role);
        }
        if (section < 0 || section >= headers.size()) {
            return QVariant();
        }
        return headers.at(section);
    }
    QVariant data(const QModelIndex &ix, int role) const override {
        if (role == Qt::TextAlignmentRole && ix.isValid() && !row_align_fn.isEmpty()) {
            auto it = row_aligns.constFind(ix.row());
            if (it == row_aligns.constEnd()) {
                QByteArray a = ask_one(row_align_fn, ix.row()).toUtf8();
                it = row_aligns.insert(ix.row(), alignment_from_text(a.constData()));
            }
            return QVariant(it.value());
        }
        if (role == Qt::TextAlignmentRole && ix.isValid()) {
            auto it = aligns.constFind(ix.column());
            return it == aligns.constEnd() ? QVariant() : QVariant(it.value());
        }
        if (role != Qt::DisplayRole || !ix.isValid() || !g_cell ||
            cell_fn.isEmpty()) {
            return QVariant();
        }
        char *text = nullptr;
        if (!g_cell(cell_fn.constData(), ix.row(), ix.column(),
                    block_id.isEmpty() ? nullptr : block_id.constData(), &text)) {
            return QVariant();
        }
        QString out = QString::fromUtf8(text ? text : "");
        free(text);
        return out;
    }
    void set_rows(int n) {
        beginResetModel();
        rows = n < 0 ? 0 : n;
        row_names.clear();
        col_names.clear();
        row_aligns.clear();
        endResetModel();
    }
};

/* THE MODEL BEHIND A PART, or null where that part is not an asking table. */
static GbQtAskModel *ask_model_of(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name) {
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    QTableView *v = o ? qobject_cast<QTableView *>(o) : nullptr;
    /* `dynamic_cast` AND NOT `qobject_cast`, because this model carries no
     * Q_OBJECT: it declares no signals or slots of its own, so adding the
     * macro would mean another moc translation unit for nothing. RTTI answers
     * the only question being asked -- is this view's model OURS -- and
     * answers it safely for a model somebody else's code put there. */
    return v ? dynamic_cast<GbQtAskModel *>(v->model()) : nullptr;
}

/* THE WIDGET A MOUSE EVENT WOULD LAND ON. For a scroll area that is the
 * VIEWPORT and not the widget, which is a measurement rather than a guess: a
 * context-menu event delivered to a QTableWidget fired its signal 0 times and
 * propagated to the PARENT, and the same event delivered to that widget's
 * viewport fired 1. Used by the right-click verb, by the wheel filter and by
 * the wheel verb -- three callers, one rule, because a second copy is a second
 * thing that can be wrong about which widget a mouse touches.
 *
 * DECLARED HERE, beside the relay, rather than beside its first caller: it is
 * needed by `gb_qt_connect` five hundred lines above where it used to sit. */
static QWidget *mouse_target(QWidget *w) {
    QAbstractScrollArea *sa = qobject_cast<QAbstractScrollArea *>(w);
    return sa ? sa->viewport() : w;
}

/* THE WHEEL EVENT BEING HANDLED, held while one handler runs. A handler takes
 * no arguments -- the shape of every handler in this backend -- so the event
 * cannot be passed in and is asked for instead, the rule `principal()` and
 * `gb_qt_dialog` already follow.
 *
 * ONE SET OF GLOBALS AND NOT A STACK, deliberately: the only way to deliver a
 * second wheel event from inside the first is to re-enter the INTERPRETER,
 * which §0.15 measured cannot happen while a watcher body is on the stack. If
 * that ever changes this becomes a stack, and this comment is the warning. */
static bool g_wheel_live = false;
static int g_wheel_dy = 0, g_wheel_dx = 0;
/* THE SAME TURN UNROUNDED, in notches. The rounded value is right for a
 * program that reads only the sign; a program accumulating a trackpad's many
 * small deltas needs these, or one swipe climbs several steps. */
static double g_wheel_dy_exact = 0.0, g_wheel_dx_exact = 0.0;
static bool g_wheel_ctrl = false, g_wheel_shift = false, g_wheel_alt = false;
static bool g_wheel_claimed = false;
/* SEPARATE FROM `g_wheel_claimed`, which is cleared as the handler returns:
 * this is what `gb_qt_scroll` reads AFTERWARDS to answer whether anything took
 * the event. */
static bool g_wheel_claimed_last = false;

/* ONE FILTER PER DECLARED HANDLER, holding that handler's name -- the shape
 * GbQtRelay has for a signal. Installed on the widget a wheel event would LAND
 * on, which for a scroll area is the viewport.
 *
 * AND ONLY WHERE A HANDLER WAS DECLARED. One per window, or one on
 * QApplication, would see every wheel event in the program -- and a filter
 * that claims is a filter that costs a `source` or `table` its ordinary
 * scrolling, so its reach is the declaration's and nothing wider. */
/* DATE, TIME AND DATETIME ENTRY (docs/ui_widgets_1_0.md §3 #2): a `field`
 * whose `type:` is `{date}`, `{time}` or `{datetime}` is a QDateTimeEdit with
 * its calendar, reading and writing gBASIC's own text for the kind
 * (`2026-12-01`, `09:30:00`, `2026-12-01 09:30:00`), so a form's binding
 * converts it as it converts a typed field's text. A QDateTimeEdit has no
 * empty value, so its lowest date stands for one and is shown blank: `""`
 * reads back as `""` and writes as it. */
static const QDate gb_date_none(1752, 9, 14);
/* EVERY INSTANT IS UTC (Matthew, 2026-11-10), so a datetime edit holds UTC
   and never the machine's zone: in Asia/Kolkata 2026-12-01 read back as
   2026-11-30 through local midnight. Qt 6.7 has setTimeZone; before it,
   setTimeSpec (Ubuntu 22.04's Qt is 6.2). */
static void date_edit_utc(QDateTimeEdit *e) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    e->setTimeZone(QTimeZone(QTimeZone::UTC));
#else
    e->setTimeSpec(Qt::UTC);
#endif
}
static QDateTime date_utc(QDate d, QTime t) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return QDateTime(d, t, QTimeZone(QTimeZone::UTC));
#else
    return QDateTime(d, t, Qt::UTC);
#endif
}
static const char *date_format_of(QDateTimeEdit *e) {
    QDateTimeEdit::Sections s = e->displayedSections();
    bool has_date = s & QDateTimeEdit::DateSections_Mask;
    bool has_time = s & QDateTimeEdit::TimeSections_Mask;
    return has_date && has_time ? "yyyy-MM-dd HH:mm:ss" : has_date ? "yyyy-MM-dd" : "HH:mm:ss";
}
static QString date_text_of(QDateTimeEdit *e) {
    if (e->date() == gb_date_none && (e->displayedSections() & QDateTimeEdit::DateSections_Mask)) {
        return QString();
    }
    if (!(e->displayedSections() & QDateTimeEdit::DateSections_Mask) &&
        e->time() == e->minimumTime() && e->property("gb_none").toBool()) {
        return QString();
    }
    return e->dateTime().toString(QString::fromLatin1(date_format_of(e)));
}
static int date_text_set(QDateTimeEdit *e, const char *name, const char *text, char *err,
                         size_t err_size) {
    QString t = QString::fromUtf8(text).trimmed();
    bool has_date = e->displayedSections() & QDateTimeEdit::DateSections_Mask;
    if (t.isEmpty()) {
        if (has_date) {
            e->setDate(gb_date_none);
        } else {
            e->setProperty("gb_none", true);
            e->setTime(e->minimumTime());
        }
        return 1;
    }
    e->setProperty("gb_none", false);
    /* A TIME ALONE IS SET AS A TIME: through a QDateTime it took the local
       zone's offset and 09:30:00 read back 14:30:00 */
    if (!has_date) {
        QTime tm = QTime::fromString(t, "HH:mm:ss");
        if (!tm.isValid()) tm = QTime::fromString(t, "HH:mm");
        if (!tm.isValid()) {
            say(err, err_size, QByteArray("`") + name + "` takes a time, written 09:30:00, not `" +
                text + "`");
            return 0;
        }
        e->setTime(tm);
        return 1;
    }
    bool has_time = e->displayedSections() & QDateTimeEdit::TimeSections_Mask;
    /* A DATE ALONE IS SET AS A DATE, with no zone to move it */
    QDate d = QDate::fromString(t.left(10), "yyyy-MM-dd");
    if (!has_time) {
        if (d.isValid() && t.size() == 10) {
            e->setDate(d);
            return 1;
        }
        /* a date field holds a date: a time of day is not dropped quietly */
        say(err, err_size, QByteArray("`") + name + "` takes a date, written 2026-12-01, not `" +
            text + "`");
        return 0;
    }
    /* a datetime as gBASIC prints it, or with ISO's T, the seconds optional */
    QDateTime dt;
    if (d.isValid() && t.size() > 11 && (t[10] == ' ' || t[10] == 'T')) {
        QTime tm = QTime::fromString(t.mid(11), "HH:mm:ss");
        if (!tm.isValid()) tm = QTime::fromString(t.mid(11), "HH:mm");
        if (tm.isValid()) {
            dt = date_utc(d, tm);
        }
    } else if (d.isValid() && t.size() == 10) {
        dt = date_utc(d, QTime(0, 0));
    }
    if (!dt.isValid()) {
        say(err, err_size, QByteArray("`") + name + "` takes " +
            (has_date && (e->displayedSections() & QDateTimeEdit::TimeSections_Mask)
                 ? "a datetime, written 2026-12-01 09:30:00"
                 : has_date ? "a date, written 2026-12-01" : "a time, written 09:30:00") +
            ", not `" + text + "`");
        return 0;
    }
    e->setDateTime(dt);
    return 1;
}


/* THE EDITS OF A SOURCE OR MEMO (Studio, 2026-12-01; `edits: true`).
 * QTextDocument::contentsChange(position, removed, added) arrives AFTER the
 * change, the removed text gone, so the part keeps its own copy of the
 * document: a GAP BUFFER of UTF-16, the gap left where the last edit was, so
 * typing in one place moves nothing and a jump moves the distance jumped. Its
 * positions are the document's, which count each paragraph's end once and
 * the implicit last one too (characterCount), so the copy holds that too.
 *
 * A REPORTED SPAN CAN BE WIDER THAN THE CHANGE -- a change of format only
 * comes as the same text removed and added, and Qt widens some edits to the
 * whole block -- so each is cut to what differs, never inside a UTF-16 pair,
 * and one that differs in nothing is not logged. Positions are counted in
 * codepoints from the document's own blocks (unchanged before the edit). */
class GbQtEditLog : public QObject {
public:
    explicit GbQtEditLog(QPlainTextEdit *ed) : QObject(ed), doc(ed->document()) {
        QString all = doc->toRawText();
        all.append(QChar(0x2029));   /* the implicit last paragraph's end */
        buf.assign(all.utf16(), all.utf16() + all.size());
        gap_at = gap_end = buf.size();
        connect(doc, &QTextDocument::contentsChange, this,
                [this](int pos, int removed, int added) { change(pos, removed, added); });
    }
    std::vector<GbUiEdit> log;
    bool lost = false;

    void take(GbUiEdit **out, size_t *n, int *was_lost) {
        *n = log.size();
        *was_lost = lost;
        *out = (GbUiEdit *)malloc(sizeof(GbUiEdit) * (log.empty() ? 1 : log.size()));
        if (!*out) {
            abort();
        }
        for (size_t i = 0; i < log.size(); i++) {
            (*out)[i] = log[i];
        }
        log.clear();
        bytes = 0;
        lost = false;
    }
    ~GbQtEditLog() override {
        for (GbUiEdit &e : log) {
            free(e.removed);
            free(e.inserted);
        }
    }

private:
    QTextDocument *doc;
    std::vector<char16_t> buf;
    size_t gap_at, gap_end;   /* the gap is buf[gap_at, gap_end) */
    size_t bytes = 0;

    size_t length() const { return buf.size() - (gap_end - gap_at); }
    void move_gap(size_t to) {
        if (to < gap_at) {
            size_t k = gap_at - to;
            std::memmove(buf.data() + gap_end - k, buf.data() + to, k * sizeof(char16_t));
            gap_at -= k;
            gap_end -= k;
        } else if (to > gap_at) {
            size_t k = to - gap_at;
            std::memmove(buf.data() + gap_at, buf.data() + gap_end, k * sizeof(char16_t));
            gap_at += k;
            gap_end += k;
        }
    }
    QString cut(size_t pos, size_t n) {   /* the text at [pos, pos+n), taken out */
        move_gap(pos);
        if (gap_end + n > buf.size()) {
            n = buf.size() - gap_end;
        }
        QString out = QString::fromUtf16(buf.data() + gap_end, (qsizetype)n);
        gap_end += n;
        return out;
    }
    void put(size_t pos, const QString &s) {
        move_gap(pos);
        size_t need = (size_t)s.size();
        if (gap_end - gap_at < need) {
            size_t grow = need + buf.size() / 4 + 1024;
            buf.insert(buf.begin() + (long)gap_end, grow, u'\0');
            gap_end += grow;
        }
        std::memcpy(buf.data() + gap_at, s.utf16(), need * sizeof(char16_t));
        gap_at += need;
    }
    static QString plain(QString s) {
        s.replace(QChar(0x2029), QChar('\n'));
        return s;
    }
    static int codepoints(const QString &s) {
        int n = 0;
        for (int i = 0; i < s.size(); i++) {
            n += !s.at(i).isLowSurrogate();
        }
        return n;
    }
    void change(int pos, int removed, int added) {
        if (pos < 0 || (size_t)pos > length()) {
            return;
        }
        size_t before_len = length();
        QString gone = cut((size_t)pos, (size_t)removed);
        QTextCursor c(doc);
        c.setPosition(pos);
        c.setPosition(qMin(pos + added, doc->characterCount() - 1), QTextCursor::KeepAnchor);
        QString came = c.selectedText();
        /* the document's own end is not in a selection: what it reports
           added past that is the implicit end, which the copy keeps */
        while (came.size() < added) {
            came.append(QChar(0x2029));
        }
        put((size_t)pos, came);
        /* THE IMPLICIT LAST PARAGRAPH'S END IS NO ONE'S TEXT: Qt's whole-text
           changes take it out and put it back, which reported a line break
           nobody typed. What lies past the visible end, before and after, is
           left out of the report (the copy keeps it, as the document does). */
        size_t after_len = length();
        if ((size_t)pos + (size_t)removed > before_len - 1) {
            gone.chop((qsizetype)((size_t)pos + (size_t)removed - (before_len - 1)));
        }
        if ((size_t)pos + (size_t)added > after_len - 1) {
            came.chop((qsizetype)((size_t)pos + (size_t)added - (after_len - 1)));
        }
        /* cut to what differs, keeping UTF-16 pairs whole */
        int p = 0;
        while (p < gone.size() && p < came.size() && gone.at(p) == came.at(p)) p++;
        if (p > 0 && p < gone.size() && gone.at(p).isLowSurrogate()) p--;
        if (p > 0 && p < came.size() && came.at(p).isLowSurrogate()) p--;
        int q = 0;
        while (q < gone.size() - p && q < came.size() - p &&
               gone.at(gone.size() - 1 - q) == came.at(came.size() - 1 - q)) q++;
        if (q > 0 && gone.size() - q > p && gone.at(gone.size() - q).isLowSurrogate()) q--;
        if (q > 0 && came.size() - q > p && came.at(came.size() - q).isLowSurrogate()) q--;
        qsizetype gone_n = gone.size() - p - q, came_n = came.size() - p - q;
        if (gone_n == 0 && came_n == 0) {
            return;   /* a change of format, or of nothing */
        }
        /* AN EDIT THE LOG CANNOT HOLD IS NOT CONVERTED: a 193 MB text written
           whole was made into UTF-8 only to overflow the log, and that alone
           doubled the peak (measured, 2026-12-01). At least a byte a UTF-16
           unit, so this count is a floor on what it would add. */
        if (lost || log.size() >= GB_UI_EDITS_MAX ||
            bytes + (size_t)gone_n + (size_t)came_n > GB_UI_EDITS_BYTES) {
            for (GbUiEdit &old : log) {
                free(old.removed);
                free(old.inserted);
            }
            log.clear();
            lost = true;
            return;
        }
        QString out_gone = gone.mid(p, gone_n);
        QString out_came = came.mid(p, came_n);
        /* where: from the document's blocks, unchanged before the edit */
        int at = pos + p;
        QTextBlock b = doc->findBlock(at);
        GbUiEdit e;
        e.line = b.blockNumber() + 1;
        e.column = codepoints(b.text().left(at - b.position())) + 1;
        QString rp = plain(out_gone);
        int nl = rp.count(QChar('\n'));
        e.line2 = e.line + nl;
        e.column2 = nl ? codepoints(rp.mid(rp.lastIndexOf(QChar('\n')) + 1)) + 1
                       : e.column + codepoints(rp);
        QByteArray r8 = rp.toUtf8(), i8 = plain(out_came).toUtf8();
        bytes += (size_t)r8.size() + (size_t)i8.size();
        if (lost) {
            return;
        }
        if (log.size() >= GB_UI_EDITS_MAX || bytes > GB_UI_EDITS_BYTES) {
            for (GbUiEdit &old : log) {
                free(old.removed);
                free(old.inserted);
            }
            log.clear();
            lost = true;
            return;
        }
        e.removed = strdup(r8.constData());
        e.inserted = strdup(i8.constData());
        if (!e.removed || !e.inserted) {
            abort();
        }
        log.push_back(e);
    }
};

/* A NUMBER STEPPED OR SLID (docs/ui_widgets_1_0.md §3 #4, #5). A spin box
 * is a QDoubleSpinBox, with no decimals where the declaration wrote none. A
 * QSlider moves by whole places, so the slider keeps what makes a place a
 * number: min + place * step, to the declared decimals, as the terminal's. */
static double step_round(int decimals, double v) {
    return QString::number(v, 'f', decimals).toDouble();
}

/* as gBASIC writes the number: no trailing zeros, no "-0" */
static QString step_text(int decimals, double v) {
    QString t = QString::number(v, 'f', decimals);
    if (t.contains('.')) {
        while (t.endsWith('0')) {
            t.chop(1);
        }
        if (t.endsWith('.')) {
            t.chop(1);
        }
    }
    return t == QStringLiteral("-0") ? QStringLiteral("0") : t;
}

class GbQtSlider : public QSlider {
public:
    double vmin = 0, vmax = 100, vstep = 1;
    int decimals = 0;
    explicit GbQtSlider(QWidget *parent) : QSlider(Qt::Horizontal, parent) {
        setPageStep(10);
        reshape(0);
    }
    long places() const { return (long)std::floor((vmax - vmin) / vstep + 1e-9); }
    double number() const { return step_round(decimals, vmin + (double)value() * vstep); }
    void put(double v) {
        long at = std::lround((v - vmin) / vstep);
        setValue((int)(at < 0 ? 0 : at > places() ? places() : at));
    }
    /* the bounds or the step moved: the number kept, on the new places, and
       `changed` said when that made it another number -- which the place
       alone does not show: 40 by 5 from -50 is place 18, by 20 it is 50,
       place 5, and setRange's clamp to 5 says nothing */
    void reshape(double keep) {
        bool quiet = blockSignals(true);
        setRange(0, (int)places());
        put(keep);
        blockSignals(quiet);
        if (number() != keep) {
            emit valueChanged(value());
        }
    }
};

/* RADIO BUTTONS (docs/ui_widgets_1_0.md §3 #1; Studio's Find window): a
 * `choice` drawn as one radio per item, every item shown. A QComboBox
 * underneath, so every path a choice already takes -- `text` and `index`,
 * ui.options and a declared `options:`, the `changed` event, a form's
 * binding -- is the combo box's own, unchanged; only the drawing and the
 * presses are the radios'. The box draws nothing and opens no list; the
 * radios are rebuilt from its model whenever its items change, and kept to
 * its current index both ways. */
class GbQtRadioChoice : public QComboBox {
public:
    explicit GbQtRadioChoice(QWidget *parent) : QComboBox(parent) {
        box_ = new QBoxLayout(QBoxLayout::LeftToRight, this);
        box_->setContentsMargins(0, 0, 0, 0);
        group_ = new QButtonGroup(this);
        group_->setExclusive(true);
        QAbstractItemModel *m = model();
        connect(m, &QAbstractItemModel::rowsInserted, this, [this] { rebuild(); });
        connect(m, &QAbstractItemModel::rowsRemoved, this, [this] { rebuild(); });
        connect(m, &QAbstractItemModel::modelReset, this, [this] { rebuild(); });
        connect(m, &QAbstractItemModel::dataChanged, this, [this] { rebuild(); });
        connect(this, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this](int i) { sync(i); });
        connect(group_, &QButtonGroup::idClicked, this, [this](int id) {
            if (id != currentIndex()) {
                setCurrentIndex(id);
            }
        });
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    void setDown(bool down) {
        box_->setDirection(down ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        updateGeometry();
    }
    bool isDown() const { return box_->direction() == QBoxLayout::TopToBottom; }
    /* the items whose radio is checked, in order: one, or none before a pick */
    QStringList checkedItems() const {
        QStringList out;
        for (QAbstractButton *b : group_->buttons()) {
            if (b->isChecked()) {
                out << b->text();
            }
        }
        return out;
    }
    QSize sizeHint() const override { return box_->sizeHint(); }
    QSize minimumSizeHint() const override { return box_->minimumSize(); }
    void showPopup() override {}

protected:
    void paintEvent(QPaintEvent *) override {}
    /* a combo box steps its item on the wheel; a row of radios is scrolled past */
    void wheelEvent(QWheelEvent *e) override { e->ignore(); }
    /* the arrows along the radios move the pick, as the terminal's do: left
       and right across, up and down when they are stacked */
    void keyPressEvent(QKeyEvent *e) override {
        int k = e->key();
        bool down = isDown();
        int step = (k == (down ? Qt::Key_Down : Qt::Key_Right)) ? 1
                 : (k == (down ? Qt::Key_Up : Qt::Key_Left)) ? -1 : 0;
        if (step && currentIndex() + step >= 0 && currentIndex() + step < count()) {
            setCurrentIndex(currentIndex() + step);
            e->accept();
            return;
        }
        if (step) {
            e->accept();
            return;
        }
        e->ignore();
    }

private:
    void rebuild() {
        for (QAbstractButton *b : group_->buttons()) {
            group_->removeButton(b);
            delete b;
        }
        for (int i = 0; i < count(); i++) {
            QRadioButton *b = new QRadioButton(itemText(i), this);
            group_->addButton(b, i);
            box_->addWidget(b);
            b->show();
        }
        sync(currentIndex());
        updateGeometry();
    }
    void sync(int i) {
        QAbstractButton *b = group_->button(i);
        if (b) {
            if (!b->isChecked()) {
                b->setChecked(true);
            }
            return;
        }
        /* no current item: no radio checked (an exclusive group will not
           uncheck its last one, so it is let go for the moment) */
        group_->setExclusive(false);
        for (QAbstractButton *o : group_->buttons()) {
            o->setChecked(false);
        }
        group_->setExclusive(true);
    }
    QBoxLayout *box_;
    QButtonGroup *group_;
};

/* A SWITCH (docs/ui_widgets_1_0.md §3 #13): a QCheckBox drawn as a track
 * and a knob, the knob at the right and the track in the highlight colour
 * when on. Every path a check takes -- `checked`, `changed`, `pressed`, a
 * form's binding, Space -- is the check box's own; only the drawing is not,
 * and a press anywhere on it toggles it, as on its own box. */
class GbQtSwitch : public QCheckBox {
public:
    explicit GbQtSwitch(QWidget *parent) : QCheckBox(parent) {}
    QSize sizeHint() const override {
        QFontMetrics fm(font());
        int h = fm.height();
        int text = this->text().isEmpty() ? 0 : fm.horizontalAdvance(this->text()) + h / 2;
        return QSize(2 * h + 4 + text, h + 4);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette &pal = palette();
        int h = fontMetrics().height();
        QRectF track(2, (height() - h) / 2.0, 2.0 * h, h);
        QColor on = pal.color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Highlight);
        QColor off = pal.color(QPalette::Mid);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? on : off);
        p.drawRoundedRect(track, h / 2.0, h / 2.0);
        qreal d = h - 4;
        qreal x = isChecked() ? track.right() - 2 - d : track.left() + 2;
        p.setBrush(pal.color(QPalette::Base));
        p.drawEllipse(QRectF(x, track.top() + 2, d, d));
        if (hasFocus()) {
            p.setPen(QPen(on, 1, Qt::DotLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(track.adjusted(-1.5, -1.5, 1.5, 1.5), h / 2.0 + 1, h / 2.0 + 1);
        }
        if (!text().isEmpty()) {
            p.setPen(pal.color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::WindowText));
            p.drawText(QRectF(track.right() + h / 2.0, 0, width() - track.right() - h / 2.0, height()),
                       Qt::AlignVCenter | Qt::AlignLeft, text());
        }
    }
};

/* ESCAPE EMPTIES A CLEARABLE FIELD (docs/ui_widgets_1_0.md §3 #12), as the
 * terminal's does, and only one holding text: an empty one leaves Escape to
 * the window (a modal one is rejected by it). */
class GbQtEscapeClears : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            QLineEdit *e = qobject_cast<QLineEdit *>(obj);
            if (e && e->isClearButtonEnabled() && !e->text().isEmpty() && !e->isReadOnly()) {
                e->clear();
                return true;
            }
        }
        return QObject::eventFilter(obj, event);
    }
};

/* A PICTURE (docs/ui_widgets_1_0.md §3 #9): a label showing an image from a
 * file (anything QImage reads, or SVG) or SVG text, keeping which, so it
 * reads back as given. */
class GbQtPicture : public QLabel {
public:
    explicit GbQtPicture(QWidget *parent) : QLabel(parent) {
        setAlignment(Qt::AlignCenter);
    }
    QString file, svg;
};

class GbQtWheeler : public QObject {
public:
    QByteArray handler;
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::Wheel) {
            return QObject::eventFilter(obj, event);
        }
        QWheelEvent *we = static_cast<QWheelEvent *>(event);
        /* NOTCHES, NOT QT'S ANGLE DELTA: one click is 120 units by Qt's own
         * convention, and a program dividing by 120 would carry a Qt-ism no
         * other part of this vocabulary exposes. */
        g_wheel_dy = we->angleDelta().y() / 120;
        g_wheel_dx = we->angleDelta().x() / 120;
        g_wheel_dy_exact = we->angleDelta().y() / 120.0;
        g_wheel_dx_exact = we->angleDelta().x() / 120.0;
        /* A SUB-NOTCH TURN IS STILL A TURN. A high-resolution wheel or a
         * trackpad sends deltas smaller than 120, which integer division
         * reports as ZERO -- a handler told the wheel moved by nothing, in a
         * value whose SIGN is the whole of what Studio reads. Rounded away
         * from zero for that reason. */
        if (g_wheel_dy == 0 && we->angleDelta().y() != 0) {
            g_wheel_dy = we->angleDelta().y() > 0 ? 1 : -1;
        }
        if (g_wheel_dx == 0 && we->angleDelta().x() != 0) {
            g_wheel_dx = we->angleDelta().x() > 0 ? 1 : -1;
        }
        Qt::KeyboardModifiers m = we->modifiers();
        g_wheel_ctrl  = (m & Qt::ControlModifier) != 0;
        g_wheel_shift = (m & Qt::ShiftModifier) != 0;
        g_wheel_alt   = (m & Qt::AltModifier) != 0;
        g_wheel_claimed = false;
        g_wheel_live = true;
        if (!handler.isEmpty() && g_invoke) {
            invoke_handler(handler.constData());
        }
        g_wheel_live = false;
        g_wheel_claimed_last = g_wheel_claimed;
        return g_wheel_claimed;
    }
};

extern "C" int gb_qt_wheel_event(int *dy, int *dx, int *ctrl, int *shift,
                                 int *alt) {
    if (!g_wheel_live) {
        return 0;
    }
    if (dy)    { *dy = g_wheel_dy; }
    if (dx)    { *dx = g_wheel_dx; }
    if (ctrl)  { *ctrl = g_wheel_ctrl ? 1 : 0; }
    if (shift) { *shift = g_wheel_shift ? 1 : 0; }
    if (alt)   { *alt = g_wheel_alt ? 1 : 0; }
    return 1;
}

extern "C" int gb_qt_wheel_exact(double *dy, double *dx) {
    if (!g_wheel_live) {
        return 0;
    }
    if (dy) { *dy = g_wheel_dy_exact; }
    if (dx) { *dx = g_wheel_dx_exact; }
    return 1;
}

extern "C" int gb_qt_swallow(char *err, size_t err_size) {
    if (!g_wheel_live) {
        say(err, err_size, "no event is being handled");
        return 0;
    }
    g_wheel_claimed = true;
    return 1;
}

/* ------------------------------------------------------------------ */
/* THE MARGIN ON A `source`, AND A MARK PER LINE (§0.29).             */
/* ------------------------------------------------------------------ */

/* FIVE CATEGORIES, AND THE SET IS DERIVED RATHER THAN CHOSEN. Two were asked
 * for -- `section`, which is the whole run-a-cell affordance (a mark saying
 * "this is a thing you can Run and it starts here"), and `break`, which the
 * user named on reading the word "gutter": *"I was only thinking line numbers
 * and forgot about break points"*. The other three ARE gBASIC's own
 * diagnostic severities: `gb_severity` is exactly {error, warning, note}, so a
 * program showing diagnostics has one category per severity rather than
 * having to flatten three into one. Nothing here is invented.
 *
 * THE ENUM ORDER IS THE PRIORITY, so there is no second table to drift out of
 * step with this one -- the larger ordinal wins a line, which is what makes
 * "one glyph per line" decidable at all. The ordering is two rules:
 *
 *   A MARK THE PERSON PLACED OUTRANKS ONE THE PROGRAM COMPUTED, so `break`
 *   wins everything. A breakpoint is the one mark somebody set deliberately
 *   and must be able to see in order to remove, and hiding it behind a
 *   computed error would make it unclickable for a reason nothing explains.
 *
 *   AMONG COMPUTED MARKS THE MORE URGENT WINS -- error over warning over
 *   note -- with `section` lowest but ABOVE `note`, which preserves the
 *   priority Studio's own request states (section 1, error 2 "wins") and
 *   keeps the run affordance from being hidden by the least urgent thing
 *   there is. */
enum {
    GB_MARK_NOTE = 0,
    GB_MARK_SECTION,
    GB_MARK_WARNING,
    GB_MARK_ERROR,
    GB_MARK_BREAK,
    GB_MARK_COUNT
};

static const char *const g_mark_names[GB_MARK_COUNT] = {
    "note", "section", "warning", "error", "break"
};

static int mark_kind_of(const char *name) {
    for (int i = 0; i < GB_MARK_COUNT; i++) {
        if (strcmp(name, g_mark_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

class GbQtSourceEdit;

/* THE GUTTER IS A PLAIN CHILD QWidget AND NEEDS NO moc: `paintEvent` is a
 * virtual, and the two connections that drive it are functor connects that
 * reach a lambda. This file has no moc pass and this increment did not add
 * one -- measured before being relied on. */
class GbQtGutter : public QWidget {
public:
    explicit GbQtGutter(GbQtSourceEdit *owner);

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    GbQtSourceEdit *m_owner;
};

/* ---- BLOCKS BETWEEN THE LINES OF A `source`, AND FOLDS (§0.38 A, B2) ------
 *
 * Asked for by Studio: run results under the section that produced them, and
 * marked comments shown as prose, with the source file still the only thing
 * the author edits. THE HARD REQUIREMENT IS THAT NONE OF IT IS TEXT: plainText,
 * the caret, the undo stack, the modified flag and the line numbers must not
 * move when blocks are set, changed or cleared.
 *
 * SO A BLOCK IS LAYOUT, NOT DOCUMENT. The editor's document has a
 * QPlainTextDocumentLayout subclass (GbQtBlockLayout) whose blockBoundingRect
 * adds a block's height under its line, and the block itself is a child widget
 * of the viewport, placed in that gap. Measured first, with an offscreen probe
 * (29 checks): nothing in the document moves, a click and the Down key land on
 * the right line, copying across a block copies only code, and the scrollbar's
 * end still reaches the last line. QTextBlockFormat margins were not used:
 * they are formatting, and go through the undo stack.
 *
 * ANCHORED BY TWO CURSORS, one at the line's start and one at its end, which Qt
 * moves with every edit. Typing above moves a block with its line; joining its
 * line onto the one above (Backspace at its start) moves it with its text; and
 * deleting the line, or emptying it, makes the two cursors meet and DROPS the
 * block -- what it showed belonged to code that is gone. Studio re-sends the
 * whole set on every redraw, so a block that still applies comes back.
 *
 * A FOLD keeps its first line and hides the rest (QTextBlock::setVisible, which
 * is layout state: plainText, undo and the modified flag were measured
 * unchanged). Giving the gap to a HIDDEN line was measured first and fails --
 * Qt lays out and paints a hidden line at zero height whatever the layout
 * says -- so prose in place of a comment is a block that COVERS its own line
 * (`covers: true`), which also works for a fold at line 1. */


class GbQtSourceEdit;

struct GbQtBlock {
    QString id;
    QString kind;
    QString title;
    QByteArray key;          /* what the block shows; equal key, kept widget */
    QTextCursor start, end;  /* the line's start and end */
    bool wasEmpty = false;   /* an empty line's cursors meet from the start */
    bool covers = false;
    bool collapsed = false;
    bool headed = true;      /* `header: false` hides the title bar */
    QString tone = "plain";  /* how it is set apart from the code around it */
    int maxHeight = 240;
    QFrame *frame = nullptr;
    QWidget *body = nullptr;
    QToolButton *toggle = nullptr;
    QWidget *head = nullptr; /* the title bar: the collapse control and the title */
    QWidget *grip = nullptr; /* a resizable block's bottom edge, dragged */
    QLabel *titleLabel = nullptr;
    int height = 0;          /* as laid out, header included */
};

class GbQtBlockLayout : public QPlainTextDocumentLayout {
public:
    GbQtBlockLayout(QTextDocument *d, GbQtSourceEdit *e)
        : QPlainTextDocumentLayout(d), m_edit(e) {}
    QRectF blockBoundingRect(const QTextBlock &b) const override;
    QRectF baseRect(const QTextBlock &b) const {
        return QPlainTextDocumentLayout::blockBoundingRect(b);
    }
private:
    GbQtSourceEdit *m_edit;
};

/* A `source` IS THIS SUBCLASS RATHER THAN A BARE QPlainTextEdit, and that is
 * FORCED rather than preferred: everything the gutter has to know to paint a
 * line in the right place -- `firstVisibleBlock`, `blockBoundingGeometry`,
 * `blockBoundingRect`, `contentOffset` -- is PROTECTED, as is
 * `setViewportMargins`, which is what reserves the space. Qt's own Code Editor
 * example subclasses for exactly this reason.
 *
 * A `memo` IS STILL A BARE QPlainTextEdit, which is not an oversight but what
 * makes `ui.mark` on a memo a refusal rather than a silent no-op: the cast
 * fails, and the message names the word the author wrote. */
class GbQtSourceEdit : public QPlainTextEdit {
public:
    /* ITS OWN DOCUMENT, made with the block layout from the start (§0.38 A):
     * QPlainTextEdit connects to a document's layout when the document is
     * set, so the layout is chosen before, never swapped in after. */
    explicit GbQtSourceEdit(QWidget *parent) : QPlainTextEdit(parent) {
        QTextDocument *d = new QTextDocument(this);
        m_blockLayout = new GbQtBlockLayout(d, this);
        d->setDocumentLayout(m_blockLayout);
        setDocument(d);
    }
    ~GbQtSourceEdit() override { qDeleteAll(m_blocks); }

    /* §0.38's blocks and folds; the code is below, after source_edit_named. */
    struct Fold { QTextCursor from, to; };
    QVector<GbQtBlock *> m_blocks;
    QVector<Fold> m_folds;
    QByteArray m_blockHandler;
    GbQtBlockLayout *m_blockLayout = nullptr;
    bool m_blocksWired = false;
    qreal extraFor(const QTextBlock &b, qreal base) const;
    void fireBlock(const QString &id, const char *action, const QString &target);
    void paintBlockFrame(GbQtBlock *k);
    void measureBlock(GbQtBlock *k);
    void placeBlocks();
    void dropGoneBlocks();
    bool applyFolds();
    void relayoutBlocks();
    void wireBlocks();

    void enableGutter(bool numbers, bool marks) {
        m_numbers = numbers;
        m_marks = marks;
        if (!m_gutter) {
            m_gutter = new GbQtGutter(this);
            /* FUNCTOR CONNECTS, so no moc. `updateRequest` is the one that
             * matters: it fires on SCROLL as well as on an edit, and without
             * it the numbers stay where they were while the text moves --
             * measured, and the reason a `blockCountChanged`-only version
             * looks right until you touch the scrollbar. */
            connect(this, &QPlainTextEdit::blockCountChanged, this,
                    [this](int) { refreshGutter(); });
            connect(this, &QPlainTextEdit::updateRequest, this,
                    [this](const QRect &r, int dy) {
                        if (!m_gutter) { return; }
                        if (dy != 0) {
                            m_gutter->scroll(0, dy);
                        } else {
                            m_gutter->update(0, r.y(), m_gutter->width(),
                                             r.height());
                        }
                    });
        }
        refreshGutter();
        m_gutter->setVisible(m_numbers || m_marks);
    }

    bool hasGutter() const { return m_gutter != nullptr; }
    QWidget *gutterWidget() const { return m_gutter; }
    bool numbersOn() const { return m_numbers; }
    bool marksOn() const { return m_marks; }
    int gutterWidth() const {
        if (!m_numbers && !m_marks) {
            return 0;
        }
        int w = 4;
        if (m_marks) {
            w += markColumn();
        }
        if (m_numbers) {
            /* THE WIDTH FOLLOWS THE DIGIT COUNT, which is also the one thing
             * about the reservation a gBASIC check can observe: a thousand-line
             * document reserves more than a nine-line one, so a gutter that
             * ignored the count passes a presence check and fails that. */
            int digits = 1, lines = qMax(1, blockCount());
            while (lines >= 10) { lines /= 10; digits++; }
            w += QFontMetricsF(font()).horizontalAdvance(QLatin1Char('9')) *
                     digits + 8;
        }
        return w;
    }
    int markColumn() const {
        return (int)QFontMetricsF(font()).height();
    }

    void setMarks(int kind, const QVector<int> &lines) {
        m_marks_by_kind[kind] = lines;
        if (m_gutter) {
            m_gutter->update();
        }
    }
    const QVector<int> &marksOf(int kind) const {
        return m_marks_by_kind[kind];
    }

    /* WHICH CATEGORY OWNS A LINE, or -1. The priority rule lives here and
     * nowhere else, so the painter and anything that asks later cannot
     * disagree about which glyph a line carries. */
    int kindAt(int line) const {
        for (int k = GB_MARK_COUNT - 1; k >= 0; k--) {
            if (m_marks_by_kind[k].contains(line)) {
                return k;
            }
        }
        return -1;
    }

    void refreshGutter() {
        int w = gutterWidth();
        setViewportMargins(w, 0, 0, 0);
        if (m_gutter) {
            QRect cr = contentsRect();
            m_gutter->setGeometry(QRect(cr.left(), cr.top(), w, cr.height()));
        }
    }

    /* The gutter's own paint, written here because this is where the protected
     * block geometry is reachable. */
    void paintGutterOn(QWidget *g, QPaintEvent *ev);

    /* WHERE A LINE SITS, in the gutter's own coordinates, or -1 if it is not
     * on screen. Here for the same reason the paint is: `blockBoundingGeometry`
     * and `contentOffset` are protected. */
    int lineTop(int line) const {
        QTextBlock b = document()->findBlockByNumber(line - 1);
        if (!b.isValid() || !b.isVisible()) {
            return -1;
        }
        QRectF r = blockBoundingGeometry(b).translated(contentOffset());
        if (r.bottom() < 0 || r.top() > viewport()->height()) {
            return -1;
        }
        return (int)r.top();
    }

protected:
    void resizeEvent(QResizeEvent *ev) override {
        QPlainTextEdit::resizeEvent(ev);
        refreshGutter();
        /* a block's height follows the width (markdown wraps, an image
         * scales), so a resize measures them again */
        if (!m_blocks.isEmpty()) {
            for (GbQtBlock *k : m_blocks) {
                measureBlock(k);
            }
            relayoutBlocks();
        }
    }
    void changeEvent(QEvent *ev) override {
        QPlainTextEdit::changeEvent(ev);
        if (ev->type() == QEvent::PaletteChange) {
            for (GbQtBlock *k : m_blocks) {
                paintBlockFrame(k);
            }
        }
    }

private:
    GbQtGutter *m_gutter = nullptr;
    bool m_numbers = false;
    bool m_marks = false;
    QVector<int> m_marks_by_kind[GB_MARK_COUNT];
};

GbQtGutter::GbQtGutter(GbQtSourceEdit *owner)
    : QWidget(owner), m_owner(owner) {}

void GbQtGutter::paintEvent(QPaintEvent *ev) { m_owner->paintGutterOn(this, ev); }

/* HOW MANY LINES AND MARKS THE LAST PAINT DREW. Read by the C++ probe tier,
 * because a painted glyph is unobservable from gBASIC: `ui.marks` answers what
 * was SET, so a backend that stored a list and painted nothing would satisfy
 * it -- which is the green-perturbation shape this backend is tested against.
 * Kept here rather than in the probe so the probe measures the real painter. */
static int g_gutter_painted_lines = 0;
static int g_gutter_painted_marks = 0;
/* WHICH NUMBER THE LAST PAINT DREW FIRST, and it exists because TWO
 * perturbations went GREEN. With the `updateRequest` connect removed the
 * gutter never follows a SCROLL -- the numbers sit still while the text moves
 * under them, which is the whole reason that signal is the one that matters --
 * and with the display made 0-based every number in the margin is one out.
 * NOTHING in the suite could see either, because every other check is taken at
 * the top of the document, where a margin that never repaints still looks
 * right. The seventh and eighth time in this backend that asking "what would
 * be observable if this did nothing?" produced one.
 *
 * IT IS THE NUMBER THAT WAS DRAWN, not a recomputation: a capture taken from
 * `firstVisibleBlock()` at the end of the paint would agree with a 0-based
 * painter and say nothing about what is on screen. */
static int g_gutter_first_line = 0;
extern "C" void gb_qt_gutter_painted(int *lines, int *marks, int *first) {
    if (lines) { *lines = g_gutter_painted_lines; }
    if (marks) { *marks = g_gutter_painted_marks; }
    if (first) { *first = g_gutter_first_line; }
}

/* THE GLYPHS COME FROM QStyle, NOT FROM A THEME AND NOT FROM A FONT, and that
 * was measured rather than chosen (§0.23 took the same decision one increment
 * over). A theme name resolves to nothing on a machine with no icon theme --
 * measured, this one has none -- and a font glyph like U+25B6 needs a font
 * that happens to carry it, which Qt substitutes for in silence. A QStyle
 * standard pixmap comes from the built-in fusion style, which is part of Qt
 * Widgets and always there: all five used here measured non-null 16x16 with no
 * theme installed.
 *
 * `break` IS PAINTED RATHER THAN A PIXMAP because no standard pixmap is a
 * breakpoint, and a filled circle is what every debugger draws. It needs
 * neither style nor font, so it is the one glyph here with no dependency at
 * all. */
static void paint_mark(QPainter &p, int kind, const QRect &box) {
    if (kind == GB_MARK_BREAK) {
        int d = qMin(box.width(), box.height()) - 4;
        if (d < 4) { d = qMin(box.width(), box.height()); }
        QRect c(0, 0, d, d);
        c.moveCenter(box.center());
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(200, 40, 40));
        p.drawEllipse(c);
        p.restore();
        return;
    }
    QStyle::StandardPixmap sp = QStyle::SP_MessageBoxInformation;
    switch (kind) {
    case GB_MARK_SECTION: sp = QStyle::SP_MediaPlay;           break;
    case GB_MARK_WARNING: sp = QStyle::SP_MessageBoxWarning;   break;
    case GB_MARK_ERROR:   sp = QStyle::SP_MessageBoxCritical;  break;
    default:              sp = QStyle::SP_MessageBoxInformation; break;
    }
    QStyle *st = QApplication::style();
    if (!st) { return; }
    int d = qMin(box.width(), box.height());
    if (d > 16) { d = 16; }
    if (d < 1) { return; }
    QPixmap pm = st->standardIcon(sp).pixmap(d, d);
    if (pm.isNull()) { return; }
    QRect c(0, 0, pm.width(), pm.height());
    c.moveCenter(box.center());
    p.drawPixmap(c.topLeft(), pm);
}

void GbQtSourceEdit::paintGutterOn(QWidget *g, QPaintEvent *ev) {
    QPainter p(g);
    p.fillRect(ev->rect(), palette().color(QPalette::Window));

    QTextBlock block = firstVisibleBlock();
    int line = block.blockNumber() + 1;   /* 1-BASED -- see gb_qt_mark */
    int top = (int)(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + (int)blockBoundingRect(block).height();
    int mw = m_marks ? markColumn() : 0;
    int fh = (int)QFontMetricsF(font()).height();
    int drew_lines = 0, drew_marks = 0, drew_first = 0;

    while (block.isValid() && top <= ev->rect().bottom()) {
        if (block.isVisible() && bottom >= ev->rect().top()) {
            if (m_marks) {
                int k = kindAt(line);
                if (k >= 0) {
                    paint_mark(p, k, QRect(2, top, mw - 2, fh));
                    drew_marks++;
                }
            }
            if (m_numbers) {
                p.setPen(palette().color(QPalette::WindowText));
                p.drawText(mw, top, g->width() - mw - 4, fh,
                           Qt::AlignRight | Qt::AlignVCenter,
                           QString::number(line));
                if (drew_lines == 0) {
                    drew_first = line;
                }
                drew_lines++;
            }
        }
        block = block.next();
        top = bottom;
        bottom = top + (int)blockBoundingRect(block).height();
        line++;
    }
    g_gutter_painted_lines = drew_lines;
    g_gutter_painted_marks = drew_marks;
    g_gutter_first_line = drew_first;
}

/* THE GUTTER CLICK, held while one handler runs -- §0.21's arrangement exactly,
 * and reused rather than re-argued: a handler in this backend takes no
 * arguments, so the event is ASKED FOR instead (`ui.gutter_click`). A
 * breakpoint you cannot click to set is decorative, which is why this is in the
 * same increment as the `break` category rather than after it. */
/* THE LINK BEING HANDLED in a `markdown` part (§0.38 B4), held while its
 * `link` handler runs, as the gutter click is. */
static bool g_link_live = false;
static QString g_link_target;
static bool g_gclick_live = false;
static int g_gclick_line = 0;

class GbQtGutterClicker : public QObject {
public:
    QByteArray handler;
    GbQtSourceEdit *edit = nullptr;
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::MouseButtonPress || !edit) {
            return QObject::eventFilter(obj, event);
        }
        QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (me->button() != Qt::LeftButton) {
            return QObject::eventFilter(obj, event);
        }
        /* THE LINE IS ASKED OF THE DOCUMENT, not computed from the y
         * coordinate and a line height: a wrapped or hidden block makes those
         * two disagree, and `cursorForPosition` is the widget's own answer.
         * The x is pushed into the text area because the click arrived on the
         * gutter, which is OUTSIDE the viewport -- at the gutter's own x the
         * cursor would clamp to the first line whatever was clicked. */
        QPoint vp(1, me->position().toPoint().y());
        g_gclick_line = edit->cursorForPosition(vp).blockNumber() + 1;
        g_gclick_live = true;
        if (!handler.isEmpty() && g_invoke) {
            invoke_handler(handler.constData());
        }
        g_gclick_live = false;
        return true;
    }
};

/* ---- HOVER (Studio's ask, 2026-12-06) -------------------------------------
 *
 * Matthew wants to rest the pointer on a variable and see its value from the
 * last run. Qt says the pointer has rested with a ToolTip event to the
 * widget under it, after its own delay; an editor's text is its viewport, so
 * the filter is there. The handler reads where with ui.event() (line and
 * column 1-based in codepoints, as the caret is, and the word there) and may
 * show a tip at that point with ui.tip; with none shown, none stays. */
static void text_line_column(QPlainTextEdit *e, int at, int *line, int *column);
static bool g_hover_live = false;
static int g_hover_line = 0, g_hover_column = 0;
static QString g_hover_word;
static QPoint g_hover_global;
static QPlainTextEdit *g_hover_edit = nullptr;
static bool g_hover_tipped = false;
static QString g_hover_tip;

class GbQtHoverer : public QObject {
public:
    QByteArray handler;
    QPlainTextEdit *edit = nullptr;
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::ToolTip || !edit || g_hover_live) {
            return QObject::eventFilter(obj, event);
        }
        QHelpEvent *he = static_cast<QHelpEvent *>(event);
        QTextCursor c = edit->cursorForPosition(he->pos());
        text_line_column(edit, c.position(), &g_hover_line, &g_hover_column);
        QTextCursor w = c;
        w.select(QTextCursor::WordUnderCursor);
        g_hover_word = w.selectedText();
        g_hover_global = he->globalPos();
        g_hover_edit = edit;
        g_hover_tipped = false;
        g_hover_tip.clear();
        g_hover_live = true;
        if (!handler.isEmpty() && g_invoke) {
            invoke_handler(handler.constData());
        }
        g_hover_live = false;
        if (!g_hover_tipped) {
            QToolTip::hideText();
        }
        return true;
    }
};

extern "C" int gb_qt_hover_event(int *line, int *column, char **word) {
    if (!g_hover_live) {
        return 0;
    }
    if (line) { *line = g_hover_line; }
    if (column) { *column = g_hover_column; }
    if (word) { *word = strdup(g_hover_word.toUtf8().constData()); }
    return 1;
}

extern "C" int gb_qt_tip(void *window, const char *name, const char *text, char *err,
                         size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name ? name : ""), nullptr) : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + (name ? name : "") + "` in this window");
        return 0;
    }
    if (!g_hover_live) {
        say(err, err_size, "a tip is shown from inside an `on <part>.hover` handler, at the point the "
                           "pointer rests on; a part's own tip is its `tip` option");
        return 0;
    }
    if (o != g_hover_edit) {
        say(err, err_size, QByteArray("the pointer is resting over another part, not `") + name + "`");
        return 0;
    }
    g_hover_tip = QString::fromUtf8(text ? text : "");
    g_hover_tipped = true;
    QToolTip::showText(g_hover_global, g_hover_tip, g_hover_edit->viewport());
    return 1;
}

extern "C" int gb_qt_gutter_click(int *line) {
    if (!g_gclick_live) {
        return 0;
    }
    if (line) { *line = g_gclick_line; }
    return 1;
}


/* DROP A WINDOW'S NODES. Reopening was impossible before this increment (a
 * second `ui.open` met "already open"), so repeated open/close is a new shape
 * and would otherwise grow `g_nodes` by one entry per part per open, for ever.
 * Deleting the node structs is safe because nothing outside holds one: the
 * caller's handle is the registry entry, which has already been forgotten, and
 * the build pass holds parents only within a single call. */
static void node_retire(GbQtNode *root) {
    for (int i = g_nodes.size() - 1; i >= 0; i--) {
        if (g_nodes[i]->root == root) {
            delete g_nodes[i];
            g_nodes.remove(i);
        }
    }
}

/* A WINDOW CLOSED BY SOMETHING OTHER THAN `gb_qt_close` cannot be deleted
 * where it is noticed: the filter runs inside that widget's own event
 * dispatch, and `QWidget::close()` goes on to hide it afterwards. So it waits
 * here and is deleted at the next `gb_qt_window`, which is both a safe moment
 * -- a fresh call from gBASIC, inside nobody's dispatch -- and the one that
 * matters, since reopening is what would otherwise accumulate.
 *
 * `deleteLater()` WAS THE OBVIOUS ANSWER AND IS NOT RELIED ON: a deferred
 * delete needs an event loop to spin, and the commonest shape here closes the
 * LAST window, which RETURNS from exec() -- so the queue may never be
 * processed. Draining it ourselves asks nothing about whether a loop is
 * running. Anything still waiting at teardown is deleted by `gb_qt_end`,
 * which is why a program that never opens another window leaks nothing. */
static QVector<GbQtNode *> g_retired;

static void retired_drain(void) {
    QVector<GbQtNode *> list = g_retired;
    g_retired.clear();
    for (int i = 0; i < list.size(); i++) {
        QWidget *w = list[i]->widget;
        list[i]->widget = nullptr;
        delete w;
        node_retire(list[i]);
    }
}

/* THE WINDOW HAS ENDED. ONE COPY, CALLED FROM TWO PLACES, AND IDEMPOTENT --
 * which is what `closing` is for.
 *
 * IT IS A FUNCTION RATHER THAN THE FILTER'S BODY BECAUSE QT DOES NOT ALWAYS
 * DELIVER THE EVENT, measured 2026-10-19 and finer than the guess that
 * prompted the measurement: `close()` delivers a QEvent::Close on a visible
 * widget AND on a merely hidden one, and delivers NOTHING on a QDialog that
 * has already been accepted or rejected -- `done()` marks it closed, so a
 * later `close()` is a no-op. A modal window therefore ends without an event
 * on the path that matters most, and bookkeeping hung off the filter alone
 * would silently not happen: `ui.is_open` would go on answering true for a
 * window the program had finished with.
 *
 * THE HANDLER RUNS FIRST, WHILE THE WINDOW IS STILL REGISTERED, and that
 * ordering is the whole of what makes `on app.closed` useful: it is the one
 * place a program can still read what the person typed, because the next line
 * is what stops every verb finding the window. */
/* ONE GUARD, HERE, AND IT ANSWERS WHETHER IT DID THE WORK -- which a
 * perturbation forced. Written with the same `closing` test in BOTH this
 * function and the filter below, NEITHER COPY WAS LOAD-BEARING: removing the
 * one here changed nothing, because the filter guarded itself, so the suite
 * stayed GREEN on a build whose ending was no longer idempotent. The invariant
 * belongs to this function, so it lives in exactly one place and the filter
 * asks. */
static bool node_closed(GbQtNode *node) {
    if (!node || node->closing) {
        return false;
    }
    node->closing = true;
    if (!node->closed_handler.isEmpty() && g_invoke) {
        invoke_handler(node->closed_handler.constData());
    }
    if (g_closed) {
        g_closed(node);
    }
    return true;
}

bool GbQtCloser::eventFilter(QObject *obj, QEvent *event) {
    if (event->type() == QEvent::Close && node_closed(node)) {
        /* STILL HOLDING A WIDGET means we did not arrive through
         * `gb_qt_close`, which clears it -- so this is the window manager's
         * button or an invoked `close`, and the widget is ours to retire. It is
         * inside the guard because appending twice would retire the node twice. */
        if (node->widget) {
            g_retired.append(node);
        }
    }
    return QObject::eventFilter(obj, event);
}

/* THE THEME IS REMEMBERED UNTIL THERE IS A QApplication TO PUT IT ON. A
 * program sets a theme before it opens anything, which is also when there is
 * no QApplication -- so holding it here is what lets the first window appear
 * already themed instead of appearing plain and then changing. */
static QString g_theme;
static QPalette g_theme_palette;
static QString g_accent = QStringLiteral("#d08770");
/* whether a theme record named an accent, and its `error` colour: a block's
 * tone takes them when set, and the platform palette's otherwise */
static bool g_accent_set = false;
static QString g_error;
static bool g_theme_palette_set = false;

static void theme_font_apply(void);
static double g_theme_font_pt;

extern "C" int gb_qt_theme_set(const char *css, char *err, size_t err_size) {
    (void)err;
    (void)err_size;
    g_theme = QString::fromUtf8(css ? css : "");
    g_theme_font_pt = 0;   /* a sheet or a clear: the platform's text size */
    if (g_app) {
        /* the platform's size put back UNDER THE OLD SHEET, which then
           carries it to every part: taken away first, the sheet left each
           part's font as it had set it (18 after a clear, measured) */
        theme_font_apply();
        if (g_theme_palette_set) {
            /* A STYLESHEET REPLACES A THEME RECORD, palette and all. */
            g_app->setPalette(g_app->style()->standardPalette());
        }
        g_app->setStyleSheet(g_theme);
    }
    g_theme_palette_set = false;
    return 1;
}

/* THE THEME RECORD (docs/ui_design.md §7): every backend's way to theme, as
 * plain values -- Studio's palette record, adopted. Qt draws it TWO ways at
 * once, and both are needed: the rules below are Studio's stylesheet, each one
 * found by a capture, and the PALETTE is set too, because a stylesheet does not
 * move Qt's palette and the content Qt paints from the palette (an item view's
 * rows, a check box's box) otherwise stays light inside a dark frame. */

static QPalette palette_from(const QHash<QString, QString> &t) {
    QPalette p;
    auto c = [&](const char *k) { return QColor(t.value(QString::fromUtf8(k))); };
    for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive}) {
        p.setColor(g, QPalette::Window, c("bg"));
        p.setColor(g, QPalette::WindowText, c("fg"));
        p.setColor(g, QPalette::Base, c("base"));
        p.setColor(g, QPalette::AlternateBase, c("ctl"));
        p.setColor(g, QPalette::Text, c("fg"));
        p.setColor(g, QPalette::Button, c("ctl"));
        p.setColor(g, QPalette::ButtonText, c("fg"));
        p.setColor(g, QPalette::Midlight, c("hi"));
        p.setColor(g, QPalette::Mid, c("line"));
        p.setColor(g, QPalette::PlaceholderText, c("faint"));
        p.setColor(g, QPalette::Highlight, c("sel"));
        p.setColor(g, QPalette::HighlightedText, c("on_sel"));
        p.setColor(g, QPalette::ToolTipBase, c("ctl"));
        p.setColor(g, QPalette::ToolTipText, c("fg"));
    }
    p.setColor(QPalette::Disabled, QPalette::Text, c("faint"));
    p.setColor(QPalette::Disabled, QPalette::WindowText, c("faint"));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, c("faint"));
    return p;
}

static QString sheet_from(const QHash<QString, QString> &t) {
    QString bg = t["bg"], base = t["base"], ctl = t["ctl"], hi = t["hi"],
            fg = t["fg"], faint = t["faint"], line = t["line"], sel = t["sel"],
            onsel = t["on_sel"];
    QStringList l;
    /* NO BARE `QWidget` RULE: it darkened surfaces whose content Qt paints
     * from the palette, which then vanished (Studio, measured). */
    l << "QMainWindow { background: " + bg + "; }"
      << "QMainWindow::separator { background: " + line + "; width: 4px; height: 4px; }"
      << "QFrame[frameShape=\"4\"] { border: none; background: " + line + "; max-height: 1px; min-height: 1px; }"
      << "QFrame[frameShape=\"5\"] { border: none; background: " + line + "; max-width: 1px; min-width: 1px; }"
      << "QDialog { background: " + bg + "; }"
      << ".QWidget { background: " + bg + "; }"
      << "QAbstractScrollArea > .QWidget { background: transparent; }"
      << "QLabel { color: " + fg + "; background: transparent; }"
      << "QPlainTextEdit, QTextEdit, QLineEdit { background: " + base + "; color: " + fg +
             "; border: 1px solid " + line + "; selection-background-color: " + sel +
             "; selection-color: " + onsel + "; }"
      << "QTreeView, QTableView, QListView { background: " + base + "; color: " + fg +
             "; border: 1px solid " + line + "; outline: 0; gridline-color: " + line +
             "; selection-background-color: " + sel + "; selection-color: " + onsel + "; }"
      << "QTreeView::item, QTableView::item, QListView::item { color: " + fg +
             "; background: transparent; padding: 2px; }"
      << "QTreeView::item:selected, QTableView::item:selected, QListView::item:selected { background: " +
             sel + "; color: " + onsel + "; }"
      << "QTreeView::item:hover, QTableView::item:hover, QListView::item:hover { background: " +
             hi + "; color: " + fg + "; }"
      << "QHeaderView { background: " + ctl + "; }"
      << "QHeaderView::section { background: " + ctl + "; color: " + fg +
             "; padding: 4px; border: 0px; border-bottom: 1px solid " + line + "; }"
      << "QTableCornerButton::section { background: " + ctl + "; border: 0px; border-bottom: 1px solid " + line + "; }"
      << "QMenuBar { background: " + bg + "; color: " + fg + "; border-bottom: 1px solid " + line + "; }"
      << "QMenuBar::item { background: transparent; color: " + fg + "; padding: 4px 8px; }"
      << "QMenuBar::item:selected { background: " + hi + "; }"
      << "QMenu { background: " + ctl + "; color: " + fg + "; border: 1px solid " + line + "; }"
      << "QMenu::item { color: " + fg + "; padding: 4px 24px 4px 24px; }"
      << "QMenu::item:selected { background: " + sel + "; color: " + onsel + "; }"
      << "QMenu::item:disabled { color: " + faint + "; }"
      << "QMenu::separator { height: 1px; background: " + line + "; margin: 4px 8px; }"
      << "QToolBar { background: " + bg + "; border: 0px; spacing: 2px; padding: 2px; }"
      << "QToolBar::separator { background: " + line + "; width: 1px; margin: 4px 4px; }"
      << "QToolButton { background: transparent; color: " + fg +
             "; border: 1px solid transparent; padding: 4px 8px; border-radius: 3px; }"
      << "QToolButton:hover { background: " + hi + "; border: 1px solid " + line + "; }"
      << "QToolButton:pressed { background: " + sel + "; color: " + onsel + "; }"
      << "QToolButton:checked { background: " + hi + "; border: 1px solid " + faint + "; }"
      << "QToolButton:disabled { color: " + faint + "; }"
      << "QStatusBar { background: " + bg + "; color: " + faint + "; border-top: 1px solid " + line + "; }"
      << "QStatusBar QLabel { color: " + fg + "; }"
      << "QDockWidget { color: " + fg + "; }";
    if (!t.value("dock_close").isEmpty() && !t.value("dock_float").isEmpty()) {
        l << "QDockWidget { titlebar-close-icon: url(" + t["dock_close"] +
                 "); titlebar-normal-icon: url(" + t["dock_float"] + "); }";
    }
    l << "QDockWidget::title { background: " + ctl + "; color: " + fg +
             "; padding: 4px 6px; border-bottom: 1px solid " + line + "; }"
      << "QTabWidget::pane { border: 1px solid " + line + "; background: " + bg + "; }"
      << "QTabBar { background: " + bg + "; }"
      << "QTabBar::tab { background: " + ctl + "; color: " + faint +
             "; padding: 5px 10px; border: 1px solid " + line + "; border-bottom: 0px; }"
      << "QTabBar::tab:selected { background: " + base + "; color: " + fg + "; }"
      << "QTabBar::tab:hover { background: " + hi + "; color: " + fg + "; }"
      << "QPushButton { background: " + ctl + "; color: " + fg + "; border: 1px solid " +
             line + "; padding: 4px 12px; border-radius: 3px; }"
      << "QPushButton:hover { background: " + hi + "; }"
      << "QPushButton:pressed { background: " + sel + "; color: " + onsel + "; }"
      << "QPushButton:disabled { color: " + faint + "; }"
      << "QCheckBox, QRadioButton { color: " + fg + "; background: transparent; }"
      /* a radio's ring from the theme's colours, needing no icon as the check
         box's tick does: left to the palette, it was not seen against a dark
         base (Studio, 2026-12-07) */
      << "QRadioButton::indicator { width: 13px; height: 13px; background: " + base +
             "; border: 1px solid " + faint + "; border-radius: 7px; }"
      << "QRadioButton::indicator:hover { border: 1px solid " + fg + "; }"
      << "QRadioButton::indicator:checked { background: qradialgradient(cx: 0.5, cy: 0.5, "
             "radius: 0.5, fx: 0.5, fy: 0.5, stop: 0 " + fg + ", stop: 0.45 " + fg +
             ", stop: 0.55 " + base + ", stop: 1 " + base + "); }"
      << "QGroupBox { color: " + fg + "; border: 1px solid " + line +
             "; margin-top: 8px; padding-top: 6px; }"
      << "QGroupBox::title { color: " + fg +
             "; subcontrol-origin: margin; left: 8px; padding: 0px 4px; }"
      << "QSplitter::handle { background: " + line + "; }"
      << "QToolTip { background: " + ctl + "; color: " + fg + "; border: 1px solid " + line + "; }"
      << "QScrollArea { background: " + bg + "; border: 0px; }";
    if (!t.value("arrow").isEmpty()) {
        l << "QComboBox { background: " + ctl + "; color: " + fg + "; border: 1px solid " +
                 line + "; border-radius: 3px; padding: 3px 8px; }"
          << "QComboBox:hover { background: " + hi + "; }"
          << "QComboBox::drop-down { border: 0px; width: 22px; }"
          << "QComboBox::down-arrow { image: url(" + t["arrow"] + "); width: 12px; height: 12px; }";
    }
    if (!t.value("tick").isEmpty()) {
        l << "QCheckBox::indicator { width: 13px; height: 13px; background: " + base +
                 "; border: 1px solid " + faint + "; border-radius: 2px; }"
          << "QCheckBox::indicator:hover { border: 1px solid " + fg + "; }"
          << "QCheckBox::indicator:checked { image: url(" + t["tick"] + "); }";
    }
    l << "QComboBox QAbstractItemView { background: " + ctl + "; color: " + fg +
             "; selection-background-color: " + sel + "; selection-color: " + onsel + "; }"
      << "QScrollBar:vertical { background: " + bg + "; width: 12px; margin: 0px; }"
      << "QScrollBar:horizontal { background: " + bg + "; height: 12px; margin: 0px; }"
      << "QScrollBar::handle { background: " + hi +
             "; border-radius: 4px; min-height: 24px; min-width: 24px; }"
      << "QScrollBar::handle:hover { background: " + faint + "; }"
      << "QScrollBar::add-line, QScrollBar::sub-line { height: 0px; width: 0px; }"
      << "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }";
    return l.join(QChar('\n'));
}

/* `names`/`values` are the record's fields; the front has already checked
 * which names may appear and that the nine colours are there. A colour Qt
 * cannot read is refused by name here. */
/* THE APPLICATION'S TEXT SIZE (a theme record's font_size, Studio,
 * 2026-12-08): measured in a 20-line Qt 6 program, a window's font stops at
 * the window under a stylesheet and menus (windows of their own) never
 * follow it; the application's font, THEN the sheet set again, reaches the
 * menu bar, menus, popups and every part, and a widget with a font of its
 * own (an editor's zoom) keeps it. 0 is the platform's size. */
static QFont g_platform_font;
static bool g_platform_font_kept = false;

static void theme_font_apply(void) {
    if (!g_app) {
        return;
    }
    if (!g_platform_font_kept) {
        g_platform_font = g_app->font();
        g_platform_font_kept = true;
    }
    QFont f = g_platform_font;
    if (g_theme_font_pt > 0) {
        f.setPointSizeF(g_theme_font_pt);
    }
    g_app->setFont(f);
    QString sheet = g_app->styleSheet();
    g_app->setStyleSheet(QString());
    g_app->setStyleSheet(sheet);
}

extern "C" int gb_qt_theme_record(const char *const *names,
                                  const char *const *values, size_t n,
                                  char *err, size_t err_size) {
    QHash<QString, QString> t;
    static const char *colours[] = {"bg", "base", "ctl", "hi", "fg", "faint",
                                    "line", "sel", "on_sel", "accent", "error", nullptr};
    for (size_t i = 0; i < n; i++) {
        QString k = QString::fromUtf8(names[i]);
        QString v = QString::fromUtf8(values[i]);
        for (size_t c = 0; colours[c]; c++) {
            if (k == colours[c] && !QColor::isValidColorName(v)) {
                say(err, err_size,
                    QByteArray("`") + names[i] + "` is not a colour: write it "
                    "like \"#2e3440\"");
                return 0;
            }
        }
        t.insert(k, v);
    }
    g_theme_font_pt = t.contains("font_size") ? t.value("font_size").toDouble() : 0;
    g_accent = t.value("accent", QStringLiteral("#d08770"));
    g_accent_set = t.contains("accent");
    g_error = t.value("error");
    g_theme = sheet_from(t);
    g_theme_palette = palette_from(t);
    g_theme_palette_set = true;
    if (g_app) {
        g_app->setPalette(g_theme_palette);
        g_app->setStyleSheet(g_theme);
        theme_font_apply();
    }
    return 1;
}

extern "C" char *gb_qt_theme_get(void) {
    /* ASKED OF QT where there is a QApplication, and of the remembered copy
     * only where there is not -- so this is a round trip through Qt's own
     * state rather than a variable answering with what it was handed. */
    QByteArray bytes = (g_app ? g_app->styleSheet() : g_theme).toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

/* A SHORTCUT A WINDOW DECLARES WINS OVER AN EDITOR'S OWN USE OF THE KEY
 * (Studio's ask, 2026-12-01: Shift+Enter, "run this section and go to the
 * next", typed a line break into a `source` and its item never ran). Qt
 * offers a key to the focused widget first, as a ShortcutOverride, and a
 * text editor claims every key it would type with, Shift+Return among them.
 * Here a key that is an enabled item's shortcut in the focused widget's own
 * window is kept from the editor, so the shortcut map takes it -- except the
 * keys of editing itself (undo, redo, cut, copy, paste, select all), which
 * stay the editor's even when an Edit menu names them, as they always have. */
class GbQtShortcutsWin : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() != QEvent::ShortcutOverride || !obj->isWidgetType()) {
            return false;
        }
        QKeyEvent *ke = static_cast<QKeyEvent *>(event);
        static const QKeySequence::StandardKey editing[] = {
            QKeySequence::Undo, QKeySequence::Redo, QKeySequence::Cut,
            QKeySequence::Copy, QKeySequence::Paste, QKeySequence::SelectAll};
        for (QKeySequence::StandardKey k : editing) {
            if (ke->matches(k)) {
                return false;
            }
        }
        /* a clearable field holding text keeps Escape, which empties it
           (GbQtEscapeClears); an empty one leaves Escape to the window. A
           QLineEdit does not claim Escape itself, so a window's Esc item took
           it from a field holding text too, until it was claimed here */
        if (ke->key() == Qt::Key_Escape) {
            QLineEdit *e = qobject_cast<QLineEdit *>(obj);
            if (e && e->isClearButtonEnabled() && !e->text().isEmpty() && !e->isReadOnly()) {
                ke->accept();
                return true;
            }
        }
        const QKeySequence pressed(ke->keyCombination());
        QWidget *win = static_cast<QWidget *>(obj)->window();
        for (QAction *a : win->findChildren<QAction *>()) {
            if (!a->isEnabled()) {
                continue;
            }
            for (const QKeySequence &s : a->shortcuts()) {
                if (s == pressed) {
                    ke->ignore();
                    return true;
                }
            }
        }
        return false;
    }
};

extern "C" int gb_qt_begin(char *err, size_t err_size) {
    if (g_app) {
        return 1;
    }
    /* THE ORDER IS THE REQUIREMENT, not a defensive check: constructing a
     * QApplication with no display aborts the process, uncatchably, so the
     * answer has to be in hand before this line. Asked here as well as by the
     * caller, because this is the one place that cannot be reached any other
     * way. */
    if (!gb_qt_can_display()) {
        say(err, err_size,
            "no display is available, so no window can be opened");
        return 0;
    }
    g_app = new QApplication(g_fake_argc, g_fake_argv);
    g_app->installEventFilter(new GbQtShortcutsWin(g_app));
    /* THE REMEMBERED THEME, APPLIED BEFORE ANY WINDOW EXISTS, which is the
     * whole point of remembering it: the first window is then built already
     * themed rather than appearing plain and changing. */
    if (g_theme_palette_set) {
        g_app->setPalette(g_theme_palette);
    }
    if (!g_theme.isEmpty()) {
        g_app->setStyleSheet(g_theme);
    }
    theme_font_apply();
    return 1;
}

/* ---- THE CLIPBOARD (docs/qt_gui_design.md §0.33) ---------------------------
 *
 * REPORTED FROM THE STUDIO BENCH as one of two gaps that stopped STU-21 being
 * ported at all: its tab menu offers `Close` and `Copy file path`, and the
 * second is the item the user volunteered an opinion about. There was no
 * clipboard verb in this module at all, and Studio's GTK route (a
 * `Gtk.TextBuffer` filled, selected and `copy_clipboard`ed into the window's
 * clipboard) has no Qt counterpart.
 *
 * IT TAKES NO WINDOW, which is a measured fact rather than a convenience:
 * `QGuiApplication::clipboard()` is a class static, there is ONE clipboard per
 * application, and a verb taking a window would imply one per window.
 *
 * BUT IT DOES NEED A QApplication, so it begins Qt -- which needs a display,
 * because constructing one without aborts the process uncatchably (§0.3). So
 * there is no clipboard on a text-only machine, and the refusal says so rather
 * than naming a window.
 *
 * THE TRAP STUDIO WARNED ABOUT DOES NOT EXIST HERE, and that was the one
 * measurement worth making before writing a line: under GTK `set_text` HANGS
 * and the working route installs a provider that reads a buffer AT PASTE TIME,
 * so a buffer going out of scope gives a successful-looking copy and an empty
 * paste with nothing raised at any layer. Measured, Qt copies EAGERLY -- a
 * QString local to a function that has already returned reads back intact
 * ("hello from a dead frame"), across a turn of the event loop, with no hang.
 *
 * A NUL IS CONTENT, which is PLAT-NUL's rule applied to a new door by asking
 * what the FAR SIDE can hold: measured, `setText` takes a counted QString and
 * `a\0b` round-trips as exactly 61 00 62, so the answer here is CARRY rather
 * than refuse -- and the naive `QString::fromUtf8(text)` would have truncated
 * at the NUL and reported success, which is the silent class. WHAT IS NOT
 * MEASURED, and is said rather than implied: the offscreen clipboard is
 * in-process, so whether a real compositor and the application pasting into
 * preserve an interior NUL is somebody else's business. What this door
 * promises is that it does not shorten the text itself. */
extern "C" int gb_qt_copy(const char *text, long len, char *err,
                          size_t err_size) {
    if (!gb_qt_begin(err, err_size)) {
        return 0;
    }
    QClipboard *c = QGuiApplication::clipboard();
    if (!c) {
        say(err, err_size, "this platform offers no clipboard");
        return 0;
    }
    c->setText(QString::fromUtf8(text ? text : "", (qsizetype)len));
    return 1;
}

/* 1 with text (the caller frees `*text`), 0 nothing on the clipboard, -1
 * refused with `err` set.
 *
 * NOTHING AND EMPTY ARE DIFFERENT ANSWERS and the distinction is Qt's, not a
 * guess: measured, a fresh clipboard reports `hasText()` false while one
 * explicitly set to "" reports true, so `unknown` for "there is no text on the
 * clipboard" and "" for "somebody copied an empty string" are both honest --
 * the §0.16 rule, where a cancelled chooser answers `unknown` and never "". */
extern "C" int gb_qt_clipboard(char **text, long *len, char *err,
                               size_t err_size) {
    if (!gb_qt_begin(err, err_size)) {
        return -1;
    }
    QClipboard *c = QGuiApplication::clipboard();
    if (!c) {
        say(err, err_size, "this platform offers no clipboard");
        return -1;
    }
    const QMimeData *m = c->mimeData();
    if (!m || !m->hasText()) {
        return 0;
    }
    QByteArray u = c->text().toUtf8();
    char *copy = (char *)malloc((size_t)u.size() + 1);
    if (!copy) {
        say(err, err_size, "the clipboard text would not fit in memory");
        return -1;
    }
    memcpy(copy, u.constData(), (size_t)u.size());
    copy[u.size()] = '\0';
    if (text) { *text = copy; } else { free(copy); }
    if (len) { *len = (long)u.size(); }
    return 1;
}

/* A PART IS REGISTERED BY ITS NAME, and Qt is told the same name as the
 * object's own -- so a Qt stylesheet (the `stylesheet` capability, Qt's
 * alone) can select one part as `#name`, and a program never needs a per-part
 * stylesheet property to do it. One door, so a part added later cannot be
 * registered without its name. A name Qt already holds (a dock's, a
 * toolbar's, which saveState keys on) is left as it is. */
static void register_part(GbQtNode *root, const char *name, QObject *o) {
    if (!root || !o) {
        return;
    }
    if (o->objectName().isEmpty()) {
        o->setObjectName(QString::fromUtf8(name));
    }
    root->parts.insert(QString::fromUtf8(name), o);
}

extern "C" void *gb_qt_window(const char *name, const char *title, int width,
                              int height, int kind) {
    /* A WINDOW CLOSED EARLIER IS DELETED HERE -- see `retired_drain`. Done
     * before the new one is built so a program that opens, closes and reopens
     * holds at most one retired window at a time. */
    retired_drain();
    GbQtNode *n = node_new();
    /* A QDialog WHEN THE WINDOW WILL BE SHOWN MODALLY, and a plain QWidget
     * otherwise. That one choice is all construction has to know: a QDialog IS
     * a QWidget, so every container, part, menu and property below is reached
     * by exactly the same code -- measured on a real one before relying on it.
     * What it adds is `exec()`, `accept()` and `reject()`, and what it costs is
     * nothing, because a QDialog shown with `show()` is an ordinary window
     * (`isModal` is false until `exec()` runs). */
    /* A THIRD ROOT KIND (§0.30). `kind` is 0 plain, 1 modal, 2 main -- ONE
     * value rather than two booleans, because a window cannot be both and two
     * flags would let a caller ask for it.
     *
     * A QMainWindow IS WHAT THE REMAINING THREE ASKS ALL NEED, which is the
     * finding that made them one increment: dock panes, a status bar and a
     * toolbar are every one of them a QMainWindow feature. MEASURED BEFORE
     * CHOOSING IT, the §0.18 question asked again: everything this backend
     * builds works inside one -- a form, a table, tabs, a splitter, a
     * `source`, a menu bar -- so nothing below had to change for the root.
     *
     * ONLY WHEN THE DECLARATION ASKS, deliberately, which is §0.18's own rule:
     * making every root a QMainWindow would have worked and would have been a
     * wider change for nothing, and a plain QWidget root genuinely HAS no dock
     * areas, so a `dock` on an ordinary window is refused by the load-time
     * pass rather than by a policy here.
     *
     * ITS CENTRAL WIDGET CARRIES THE LAYOUT, because a QMainWindow's own
     * layout belongs to Qt -- it places the dock areas, the status bar and the
     * tool bars around a central widget, and a box layout set on the window
     * itself is refused by Qt. So the declaration's items go in the centre and
     * the furniture hangs off the frame. */
    QWidget *w;
    QMainWindow *frame = nullptr;
    if (kind == 2) {
        frame = new QMainWindow();
        w = frame;
    } else if (kind == 1) {
        w = new QDialog();
    } else {
        w = new QWidget();
    }
    if (title && *title) {
        w->setWindowTitle(QString::fromUtf8(title));
    }
    if (width > 0 && height > 0) {
        w->resize(width, height);
    } else if (width > 0) {
        w->resize(width, w->sizeHint().height());
    } else if (height > 0) {
        w->resize(w->sizeHint().width(), height);
    }
    n->widget = w;
    n->root = n;
    /* A window needs a layout of its own or a single child sits at its
     * natural size in the corner. A column is the declaration's own default
     * shape and costs nothing when the block supplies one. */
    QVBoxLayout *box;
    if (frame) {
        QWidget *central = new QWidget(frame);
        box = new QVBoxLayout(central);
        frame->setCentralWidget(central);
        /* THE NODE'S WIDGET STAYS THE WINDOW so `ui.read(win, "app",
         * "windowTitle")`, `ui.close` and `on app.closed` all reach the frame
         * -- what moves is only where children are PARENTED, which is the
         * central widget. Kept here so every `gb_qt_*` call below can ask one
         * node for both. */
        n->host = central;
    } else {
        box = new QVBoxLayout(w);
    }
    n->layout = box;
    /* THE WINDOW IS A PART OF ITSELF, in the only table that matters: one
     * insert and `ui.read`, `ui.set`, `ui.invoke` and `on <name>.<signal>`
     * all reach it, none of them knowing anything new. The load-time pass
     * refuses a part that shares the name, so this cannot shadow one. */
    if (name && *name) {
        register_part(n, name, w);
    }
    GbQtCloser *closer = new GbQtCloser();
    closer->node = n;
    closer->setParent(w);
    w->installEventFilter(closer);
    return n;
}

/* The container table. Four words, each deciding its own layout -- which is
 * the one thing a table is genuinely needed for (see note 4). */
extern "C" void *gb_qt_container(void *parent, const char *word,
                                 const char *name, const char *title,
                                 char *err, size_t err_size) {
    GbQtNode *p = (GbQtNode *)parent;
    if (!p) {
        say(err, err_size, "that container cannot hold anything");
        return nullptr;
    }
    /* A `tab` IS THE ONE CONTAINER WHOSE PARENT HAS NO LAYOUT, because a
     * QTabWidget's children are PAGES rather than things in a box -- so the
     * layout requirement is asked of every other word and not of this one.
     * Found by running it: with the guard first, `tab "General"` inside
     * `tabs` was refused with "that container cannot hold anything", a true
     * sentence about the wrong thing. */
    /* A SPLITTER PARENT HAS NO LAYOUT EITHER, and unlike a QTabWidget it needs
     * nothing else: MEASURED, simply PARENTING a widget to a QSplitter enrols
     * it as a pane -- `count()` went to 2 from two `new QLabel(..., sp)` calls
     * with no `addWidget` anywhere. So the only change a splitter needs on this
     * side is for the layout requirement not to be asked of its children. */
    /* A `dock` IS THE THIRD CONTAINER WHOSE PARENT HAS NO LAYOUT (§0.30),
     * after `tab` and a splitter's panes -- and for a reason of its own: a
     * `docks` block is an AREA rather than a widget, Qt having no object for
     * one (`addDockWidget` takes it as an argument), so the block carries the
     * area and nothing else. Found by running it, exactly as the `tab` case
     * was: with the guard first, `dock branches "Branches"` was refused with
     * "that container cannot hold anything" -- a true sentence about the wrong
     * thing. */
    if (!p->layout && strcmp(word, "tab") != 0 &&
        strcmp(word, "dock") != 0 &&
        !qobject_cast<QSplitter *>(p->widget)) {
        say(err, err_size, "that container cannot hold anything");
        return nullptr;
    }
    GbQtNode *n = node_new();
    n->root = p->root;
    n->word = word ? word : "";

    QGridLayout *parent_grid = qobject_cast<QGridLayout *>(p->layout);
    if (parent_grid && strcmp(word, "row") == 0 && p->grid_row < 0) {
        /* A ROW OF THE GRID, not a box. It is NOT a widget: its children are
         * placed straight into the parent's QGridLayout, which is the whole
         * point -- a row of boxes would not align its columns with the row
         * above, which is the one thing `cells` exists to do. The grid is
         * shared as this node's `layout` so `gb_qt_part` finds it, and
         * `grid_row` is what says which row it is. */
        n->layout = parent_grid;
        n->grid_row = p->grid_next_row++;
        n->grid_col = 0;
        return n;
    }
    if (strcmp(word, "row") == 0 || strcmp(word, "column") == 0) {
        QWidget *host = new QWidget(host_of(p));
        QLayout *box = (strcmp(word, "row") == 0)
                           ? (QLayout *)new QHBoxLayout(host)
                           : (QLayout *)new QVBoxLayout(host);
        box->setContentsMargins(0, 0, 0, 0);
        n->widget = host;
        n->layout = box;
    } else if (strcmp(word, "form") == 0) {
        QWidget *host = new QWidget(host_of(p));
        QFormLayout *form = new QFormLayout(host);
        form->setContentsMargins(0, 0, 0, 0);
        n->widget = host;
        n->layout = form;
        n->is_form = true;
    } else if (strcmp(word, "group") == 0) {
        QGroupBox *box = new QGroupBox(host_of(p));
        if (title && *title) {
            box->setTitle(QString::fromUtf8(title));
        }
        QVBoxLayout *inner = new QVBoxLayout(box);
        n->widget = box;
        n->layout = inner;
    } else if (strcmp(word, "cells") == 0) {
        /* TABULAR PLACEMENT WITH SPANS (§2.5), and it holds `row`s -- which is
         * the decision worth naming: a grid IS rows of cells, so reusing `row`
         * costs no vocabulary and reads as what it does. The refinement is
         * that inside `cells` a row's columns ALIGN with the rows above it,
         * where a `row` elsewhere is a box that does not. */
        QWidget *host = new QWidget(host_of(p));
        QGridLayout *grid = new QGridLayout(host);
        grid->setContentsMargins(0, 0, 0, 0);
        n->widget = host;
        n->layout = grid;
    } else if (strcmp(word, "split") == 0) {
        /* A ROW OR COLUMN YOU CAN DRAG. `title` carries the DIRECTION here --
         * the declaration has one free slot and spends it on that (§0.8), so
         * the C side is handed the word rather than a name.
         *
         * `orientation` IS A Q_PROPERTY (measured, index 67, Horizontal=1
         * Vertical=2, and it accepts the string "Vertical" too), so the
         * direction costs one setProperty and nothing had to be plumbed.
         *
         * NO LAYOUT, deliberately: a QSplitter's children are PANES, and
         * leaving `layout` null is what makes the guard above the one place
         * that decides what may hold what. */
        QSplitter *sp = new QSplitter(host_of(p));
        sp->setOrientation((title && strcmp(title, "down") == 0)
                               ? Qt::Vertical
                               : Qt::Horizontal);
        n->widget = sp;
    } else if (strcmp(word, "scroll") == 0) {
        /* A SCROLLED REGION, which is what a long list of ordinary widgets
         * needs -- `source`, `memo` and `table` scroll themselves, so this is
         * for everything else.
         *
         * `widgetResizable` DEFAULTS TO FALSE AND THAT IS THE TRAP: left alone,
         * the inner widget keeps its original size for ever, so content never
         * reflows to the viewport's width and a window that is resized shows a
         * stripe of widgets beside a grey expanse. Measured true: 40 rows give
         * an inner height of 932 against a 258 viewport, and the scrollbar
         * appears.
         *
         * IT HOLDS MANY THINGS THROUGH AN INNER COLUMN, the choice a `tab`
         * already makes: a QScrollArea takes exactly ONE widget, so a bare one
         * would force every author to open a `column` first. */
        QScrollArea *area = new QScrollArea(host_of(p));
        QWidget *inner = new QWidget(area);
        QVBoxLayout *box = new QVBoxLayout(inner);
        box->setContentsMargins(0, 0, 0, 0);
        area->setWidget(inner);
        area->setWidgetResizable(true);
        n->widget = area;
        n->layout = box;
    } else if (strcmp(word, "tabs") == 0) {
        /* A QTabWidget HAS NO LAYOUT OF ITS OWN -- its children are PAGES,
         * added with addTab. So the node carries no `layout`, which is what
         * makes anything but a `tab` inside it refuse rather than being
         * silently dropped: `gb_qt_part` and `gb_qt_container` both begin by
         * asking the parent for a layout. The load-time pass refuses it first;
         * this is the floor under that. */
        n->widget = new QTabWidget(host_of(p));
    } else if (strcmp(word, "tab") == 0) {
        QTabWidget *book = qobject_cast<QTabWidget *>(p->widget);
        if (!book) {
            say(err, err_size, "a `tab` needs `tabs` around it");
            return nullptr;
        }
        /* A PAGE IS A COLUMN, which is the choice worth naming: a tab holds
         * several things stacked, so giving it a QVBoxLayout means `field`,
         * `row`, `group` and `table` all work inside one with no further
         * vocabulary -- a page that was a bare QWidget would need every
         * author to open a `column` first. */
        QWidget *page = new QWidget(book);
        QVBoxLayout *inner = new QVBoxLayout(page);
        n->widget = page;
        n->layout = inner;
        book->addTab(page, QString::fromUtf8(title ? title : ""));
        /* ADDED BY addTab, so it must NOT also be added to a parent layout
         * below -- a page belongs to the book, not to the box the book sits
         * in. Returning here is what keeps it out of that path.
         *
         * AND THAT EARLY RETURN SKIPPED THE NAME REGISTRATION, which was
         * invisible until §0.27 asked a container for a child BY NAME: a named
         * `tab` never reached `parts`, so the reconcile could not recognise one
         * and rebuilt every page -- the editor came back holding the record's
         * text instead of what had been typed into it, which is precisely the
         * defect the verb exists to prevent, arriving from the one door that
         * returns before the common path. */
        if (name && *name && n->root) {
            register_part(n->root, name, page);
        }
        return n;
    } else if (strcmp(word, "docks") == 0) {
        /* NOT A WIDGET AT ALL -- a `docks` block is an AREA, and Qt has no
         * object for one: `addDockWidget(area, dock)` takes the area as an
         * argument. So this node carries no widget and no layout; what it
         * carries is the area, in `word`'s sibling slot, and each `dock` child
         * reads it back. That is also what makes anything but a `dock` inside
         * one refuse here as well as at load time.
         *
         * THE AREA IS THE DECLARATION'S ONE FREE SLOT, handed over in `title`
         * the way a `split`'s direction is (§0.19) -- a container carries a
         * name or options and not both (§0.8), and an area whose only correct
         * values are four known words has no business being a string. */
        QMainWindow *frame = qobject_cast<QMainWindow *>(p->root->widget);
        if (!frame) {
            say(err, err_size,
                "dock panes need a window that has them, and this one is not a "
                "main window");
            return nullptr;
        }
        n->object = frame;
        n->dock_area = dock_area_of(title);
        if (n->dock_area < 0) {
            say(err, err_size,
                QByteArray("`") + (title ? title : "?") +
                    "` is not a dock area");
            return nullptr;
        }
        return n;
    } else if (strcmp(word, "dock") == 0) {
        /* A PANE OF THE BLOCK ABOVE IT. `title` is the caption and `name` is
         * the name, which is the one place in this vocabulary carrying both --
         * measured at zero bison conflicts, so it cost nothing.
         *
         * THE NAME BECOMES THE objectName, AND THAT IS NOT DECORATION:
         * measured, `QMainWindow::saveState()` WARNS on a dock with no
         * objectName ("'objectName' not set for QDockWidget") and omits it
         * from the saved state -- so "restore my layout" would come back
         * silently partial, and every suite in this tree checks stderr. */
        QMainWindow *frame = p->object ? qobject_cast<QMainWindow *>(p->object)
                                       : nullptr;
        if (!frame || p->dock_area < 0) {
            say(err, err_size, "a `dock` needs a `docks` block around it");
            return nullptr;
        }
        QDockWidget *dw = new QDockWidget(frame);
        dw->setWindowTitle(QString::fromUtf8(title ? title : ""));
        if (name && *name) {
            dw->setObjectName(QString::fromUtf8(name));
        }
        /* A PANE IS A COLUMN, the choice a `tab` and a `scroll` already make:
         * a QDockWidget takes exactly ONE widget, so a bare one would force
         * every author to open a `column` first. */
        QWidget *body = new QWidget(dw);
        QVBoxLayout *inner = new QVBoxLayout(body);
        dw->setWidget(body);
        frame->addDockWidget((Qt::DockWidgetArea)p->dock_area, dw);
        /* TABBED WHEN THE BLOCK ALREADY HOLDS ONE, which is the ask's own
         * point -- *"five panes become five tabs along one edge, which is what
         * every professional IDE does with exactly this content"* -- and it is
         * what makes a `docks` block a block rather than a loop: stacking five
         * panes down an edge is what Studio has now and what it is trying to
         * get away from. Qt raises one of a tab group and hides the rest,
         * measured, which is the behaviour a tab group IS. */
        if (p->dock_first) {
            frame->tabifyDockWidget(p->dock_first, dw);
        } else {
            p->dock_first = dw;
        }
        n->widget = dw;
        n->layout = inner;
        n->host = body;
        if (name && *name && n->root) {
            register_part(n->root, name, dw);
        }
        return n;
    } else if (strcmp(word, "toolbar") == 0) {
        /* ITS ENTRIES ARE QActions -- the same objects a `menu` is built from,
         * which is why a toolbar needed no new part kind: measured, a QAction
         * in a QToolBar carries its text, its `checkable:` and its `icon:`
         * exactly as it does in a menu. So `item` and `separator` are admitted
         * inside one and the existing doors serve them.
         *
         * NO LAYOUT, like a QTabWidget and a QSplitter, which is what makes a
         * `field` or a `row` inside a toolbar refuse rather than be dropped. */
        QMainWindow *frame = qobject_cast<QMainWindow *>(p->root->widget);
        if (!frame) {
            say(err, err_size,
                "a toolbar needs a window that has one, and this one is not a "
                "main window");
            return nullptr;
        }
        QToolBar *tb = new QToolBar(frame);
        if (name && *name) {
            /* THE objectName AGAIN, for saveState -- measured to warn and drop
             * a toolbar without one, the same as a dock. */
            tb->setObjectName(QString::fromUtf8(name));
            tb->setWindowTitle(QString::fromUtf8(name));
        }
        frame->addToolBar(tb);
        n->widget = tb;
        if (name && *name && n->root) {
            register_part(n->root, name, tb);
        }
        return n;
    } else if (strcmp(word, "status") == 0) {
        /* ONE PER WINDOW, which is Qt's own answer rather than a rule here:
         * `statusBar()` creates one on demand and returns THE one, so a second
         * `status` block would add its parts to the same bar -- which is why
         * the load-time pass refuses a second rather than letting two
         * declarations silently merge.
         *
         * WHAT IT HOLDS WAS DECIDED BY A MEASUREMENT: a QStatusBar has NO
         * property for its text -- `message` and `currentMessage` are both
         * absent, and `showMessage(QString)` takes an argument `ui.invoke`
         * cannot pass -- while a QLabel INSIDE it carries `text` as an
         * ordinary Q_PROPERTY. So the bar holds named `text` parts and
         * `ui.set(win, "msg", "text", ...)` reaches them through the route
         * that already exists, which is §1's by-name argument paying off
         * rather than a verb of its own. */
        QMainWindow *frame = qobject_cast<QMainWindow *>(p->root->widget);
        if (!frame) {
            say(err, err_size,
                "a status bar needs a window that has one, and this one is not "
                "a main window");
            return nullptr;
        }
        n->widget = frame->statusBar();
        return n;
    } else {
        say(err, err_size,
            QByteArray("no Qt container is wired for `") + word + "`");
        return nullptr;
    }

    if (name && *name && n->root && n->widget) {
        n->root->parts.insert(QString::fromUtf8(name), n->widget);
    }

    QBoxLayout *pb = qobject_cast<QBoxLayout *>(p->layout);
    QFormLayout *pf = qobject_cast<QFormLayout *>(p->layout);
    QGridLayout *pg = qobject_cast<QGridLayout *>(p->layout);
    if (pb) {
        pb->addWidget(n->widget);
    } else if (pf) {
        pf->addRow(n->widget);
    } else if (pg && p->grid_row >= 0 && n->widget) {
        /* A BOX IN A CELL, as a part is placed (Studio, 2026-12-01): a
         * container in a `cells` row takes the row's next column, so a
         * stretch inside it can right-justify a caption or centre a pair of
         * buttons under a column. It was created and never added: accepted,
         * then not drawn, and the part after it took its column. */
        n->grid_row = p->grid_row;
        n->grid_col = p->grid_col;
        pg->addWidget(n->widget, p->grid_row, p->grid_col++);
    }
    return n;
}

/* THE TWO WORDS WHOSE `label:` THE PARENT PLACES (§0.19, §0.36): every other
 * leaf consumes its label as its own text at construction. ONE PREDICATE for the
 * pane refusal and all three placements, because the placements once tested
 * `field` alone while the refusal named both, and a `choice` in a form showed
 * no label at all. */
static bool label_placed_by_parent(const char *word, bool in_form) {
    /* a typed date/time field and a choice drawn as radios are a field and
       a choice, which ui.c asks for by their own words */
    if (strcmp(word, "field") == 0 || strcmp(word, "choice") == 0 ||
        strcmp(word, "date") == 0 || strcmp(word, "time") == 0 ||
        strcmp(word, "datetime") == 0 || strcmp(word, "radios") == 0 || strcmp(word, "combo") == 0 ||
        strcmp(word, "calendar") == 0 || strcmp(word, "progress") == 0 || strcmp(word, "picture") == 0 ||
        strcmp(word, "spin") == 0 || strcmp(word, "slider") == 0) {
        return true;
    }
    /* IN A FORM, A `memo` OR A `source` IS A ROW TOO, and its label is the
     * row's caption rather than its first text: `memo description( label:
     * "Description" )` in BAG's editor and in the choice fixture put the word
     * INSIDE the memo, where the bound data then replaced it, so it showed
     * nowhere. Outside a form the label stays the text, which is how
     * `memo log( label: "You are in the cellar." )` is written. A `button`, a
     * `check` and a `text` keep theirs as their own text everywhere: it is
     * what they show. */
    return in_form && (strcmp(word, "memo") == 0 || strcmp(word, "source") == 0);
}

/* A caption placed beside `w` in a grid or a box, with `w` as its BUDDY -- as
 * QFormLayout::addRow makes its own -- so `ui.label` finds every caption the one
 * way, from Qt. */
static QLabel *caption_for(const char *label, QWidget *w, GbQtNode *p) {
    QLabel *l = new QLabel(QString::fromUtf8(label), host_of(p));
    l->setBuddy(w);
    return l;
}

extern "C" void *gb_qt_part(void *parent, const char *word, const char *name,
                            const char *label, char *err, size_t err_size) {
    GbQtNode *p = (GbQtNode *)parent;
    /* A SPLITTER PARENT HAS NO LAYOUT and still holds things -- see
     * `gb_qt_container`: parenting a widget to a QSplitter enrols it as a
     * pane, measured. So a `field` or a `source` can be a pane directly,
     * which is the common case (Studio's editor is one). */
    QSplitter *psplit = p ? qobject_cast<QSplitter *>(p->widget) : nullptr;
    /* A STATUS BAR HAS NO LAYOUT EITHER and still holds things (§0.30) -- this
     * is the SIXTH door that asks a parent for a layout, and the fifth was
     * found by run_ui_split.sh's guard tripwire rather than by reading, which
     * is why that tripwire exists. A QStatusBar places its own children with
     * `addWidget`, so what it needs here is for the layout requirement not to
     * be asked of them. */
    QStatusBar *pstatus = p ? qobject_cast<QStatusBar *>(p->widget) : nullptr;
    if (!p || (!p->layout && !psplit && !pstatus)) {
        say(err, err_size, "that container cannot hold anything");
        return nullptr;
    }
    /* WHAT A STATUS BAR MAY HOLD, refused here as well as at load time: the
     * load-time pass is necessary and not sufficient, since a BUILT record
     * (§0.9) reaches this door too. `text` becomes a QLabel whose `text` is an
     * ordinary Q_PROPERTY -- which is the whole reason a status bar needs no
     * verb of its own -- and `stretch` becomes a spacer, so a message on the
     * left and a position on the right is written the way a `row` would be. */
    if (pstatus) {
        if (strcmp(word, "text") == 0) {
            QLabel *l = new QLabel(pstatus);
            if (label && *label) {
                l->setText(QString::fromUtf8(label));
            }
            pstatus->addWidget(l, 0);
            GbQtNode *sn = node_new();
            sn->root = p->root;
            sn->word = word;
            sn->widget = l;
            if (name && *name && sn->root) {
                register_part(sn->root, name, l);
            }
            return sn;
        }
        if (strcmp(word, "stretch") == 0) {
            QWidget *spacer = new QWidget(pstatus);
            pstatus->addWidget(spacer, 1);
            GbQtNode *sn = node_new();
            sn->root = p->root;
            sn->word = word;
            sn->widget = spacer;
            return sn;
        }
        say(err, err_size,
            QByteArray("a status bar holds `text` and `stretch`, and `") +
                word + "` is neither");
        return nullptr;
    }
    /* A PANE HAS NOWHERE TO PUT A LABEL, and this is the silent-discard class
     * rather than a tidiness rule. Most leaves consume their own caption at
     * construction -- a `button`, a `check`, a `text`, a `memo` and a `source`
     * all call setText or setPlainText below -- but a `field` and a `choice`
     * have theirs placed by the PARENT LAYOUT, and a splitter has none. So
     * `field who( label: "Name" )` as a direct pane renders the field and
     * DROPS THE WORD, with nothing raised: exactly how a leaf's `label:`
     * reached no widget at all for four increments (§0.8).
     *
     * NARROW, AND DERIVED FROM THE CONSTRUCTION BELOW rather than guessed --
     * the two words whose label the parent places are the two that are
     * refused, and the suite asserts a `check` keeps its caption as a pane so
     * the rule cannot widen into one that fires on correct declarations. */
    if (!p->layout && psplit && label && *label && label_placed_by_parent(word, false)) {
        say(err, err_size,
            QByteArray("a pane has nowhere to put a label, so `") + word +
                "` cannot carry one here -- put it in a `form` or a `column`");
        return nullptr;
    }
    QBoxLayout *pb = qobject_cast<QBoxLayout *>(p->layout);
    QFormLayout *pf = qobject_cast<QFormLayout *>(p->layout);
    QGridLayout *pg = qobject_cast<QGridLayout *>(p->layout);
    /* A GRID PARENT MUST BE A ROW OF ONE. A leaf written directly inside
     * `cells`, where there is no row to put it in, would otherwise be placed
     * at whatever position happened to be current -- a widget appearing
     * somewhere nobody asked for. The load-time pass refuses it first; this is
     * the floor under that, and says the same thing. */
    if (pg && p->grid_row < 0) {
        say(err, err_size,
            QByteArray("`") + word + "` needs a `row` inside `cells`");
        return nullptr;
    }

    if (strcmp(word, "separator") == 0) {
        /* A RULE IN A LAYOUT, which is the SAME WORD a menu uses and the same
         * meaning -- a line that divides -- over a different widget. The
         * validator already carries the parent's word, so one word covers
         * both and the backend picks the widget.
         *
         * THE ORIENTATION COMES FROM THE PARENT, exactly as `stretch` takes
         * its axis from one, and that is load-bearing rather than tidy:
         * measured, the wrong way round is VISIBLY wrong -- an HLine in a row
         * renders 119x3, a stubby stub taking a share of the width, where a
         * VLine renders 3x78. A `separator( orientation: ... )` would be an
         * option whose only correct value is the one the parent already knows.
         *
         * REFUSED WHERE THERE IS NO BOX, naming what a rule needs: a splitter
         * pane has its own draggable divider and a grid cell has no direction,
         * so a rule there would be a line at an orientation nobody chose. */
        if (!pb) {
            say(err, err_size,
                "`separator` needs a `row` or a `column` to divide -- a "
                "splitter already has a handle between its panes");
            return nullptr;
        }
        QFrame *rule = new QFrame(host_of(p));
        /* A COLUMN IS DIVIDED BY A HORIZONTAL LINE and a row by a vertical
         * one, which is the opposite of what the direction's name suggests
         * until you picture it. */
        bool vertical_box = pb->direction() == QBoxLayout::TopToBottom ||
                            pb->direction() == QBoxLayout::BottomToTop;
        rule->setFrameShape(vertical_box ? QFrame::HLine : QFrame::VLine);
        rule->setFrameShadow(QFrame::Sunken);
        pb->addWidget(rule);
        GbQtNode *n = node_new();
        n->root = p->root;
        n->widget = rule;
        /* REGISTERED IF NAMED, which is the whole point of letting a rule have
         * a name: it is how Studio themes its own and the only way to observe
         * the orientation, which is the one thing that can be built wrong. */
        if (name && *name && n->root) {
            register_part(n->root, name, rule);
        }
        /* NAMED NOTHING, like a menu's separator and for the same reason: it
         * is a line. The validator refuses a name on it either way, and this
         * is the floor under that. */
        return n;
    }

    if (strcmp(word, "stretch") == 0) {
        /* A spacer absorbs the leftover space and is the reason the
         * vocabulary carries no alignment properties at all (§2.5). It is not
         * a widget, so it has no node and nothing can be set on it. */
        if (pb) {
            pb->addStretch(1);
            /* A NODE WITH NO WIDGET, deliberately, rather than the parent
             * handed back: a stretch is not a widget, so anything set on it
             * must be refused rather than quietly applied to the row it sits
             * in -- which is what returning the parent would do. */
            GbQtNode *s = node_new();
            s->root = p->root;
            return s;
        }
        say(err, err_size, "`stretch` needs a `row` or a `column` around it");
        return nullptr;
    }

    GbQtNode *n = node_new();
    n->root = p->root;
    n->word = word ? word : "";
    QWidget *w = nullptr;
    if (strcmp(word, "field") == 0) {
        w = new QLineEdit(host_of(p));
    } else if (strcmp(word, "button") == 0) {
        QPushButton *b = new QPushButton(host_of(p));
        if (label && *label) {
            b->setText(QString::fromUtf8(label));
        }
        w = b;
    } else if (strcmp(word, "check") == 0 || strcmp(word, "switch") == 0) {
        /* a `switch` is a `check` declaring `switch: true` (§3 #13) */
        QCheckBox *c = strcmp(word, "switch") == 0 ? new GbQtSwitch(host_of(p))
                                                   : new QCheckBox(host_of(p));
        if (label && *label) {
            c->setText(QString::fromUtf8(label));
        }
        w = c;
    } else if (strcmp(word, "text") == 0) {
        /* A SENTENCE ON A WINDOW, which nothing could display: the leaf
         * vocabulary reached QLineEdit, QPushButton and QCheckBox and no
         * more, so a heading, an instruction or a room description had
         * nowhere to go. MEASURED before adding it -- the nearest substitute
         * is a read-only frameless QLineEdit, which cannot WRAP and is still
         * a text entry, so a paragraph was not expressible at all.
         *
         * IT WRAPS BY DEFAULT, deliberately: a label that does not wrap
         * silently truncates the thing it exists to show, and the author who
         * wants one line has `wordWrap: false` through the by-name route.
         * Selectable, because text a person cannot copy is a nuisance and the
         * widget is read-only either way. */
        QLabel *l = new QLabel(host_of(p));
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextBrowserInteraction |
                                   Qt::TextSelectableByKeyboard);
        if (label && *label) {
            l->setText(QString::fromUtf8(label));
        }
        w = l;
    } else if (strcmp(word, "choice") == 0) {
        /* ONE OF A LIST, which had no substitute at all: a `field` means
         * typing the thing's id and a `table` is a grid rather than a
         * dropdown. MEASURED against a real program -- BAG's area editor,
         * where each of six exits names another area -- rather than chosen
         * from Qt's catalogue, which is why `list` was NOT added: a
         * one-column `table` already answers a picker and `ui.selected`
         * addresses it.
         *
         * ITS ITEMS COME FROM DATA, so they are filled by `ui.options` rather
         * than guessed here; a declared `options:` literal is handled above in
         * ui.c, for the fixed case where typing them out is the honest thing. */
        w = new QComboBox(host_of(p));
    } else if (strcmp(word, "date") == 0 || strcmp(word, "time") == 0 ||
               strcmp(word, "datetime") == 0) {
        /* a `field` typed {date}, {time} or {datetime} (ui.c asks for this
           word): the toolkit's own entry, with a calendar for a date */
        QDateTimeEdit *e = strcmp(word, "date") == 0 ? new QDateEdit(host_of(p))
                         : strcmp(word, "time") == 0 ? new QTimeEdit(host_of(p))
                                                     : new QDateTimeEdit(host_of(p));
        e->setDisplayFormat(QString::fromLatin1(strcmp(word, "date") == 0 ? "yyyy-MM-dd"
                                                : strcmp(word, "time") == 0 ? "HH:mm:ss"
                                                : "yyyy-MM-dd HH:mm:ss"));
        date_edit_utc(e);
        if (strcmp(word, "time") != 0) {
            e->setCalendarPopup(true);
            e->setMinimumDate(gb_date_none);
            e->setSpecialValueText(QStringLiteral(" "));
            e->setDate(gb_date_none);
        } else {
            e->setSpecialValueText(QStringLiteral(" "));
            e->setProperty("gb_none", true);
            e->setTime(e->minimumTime());
        }
        w = e;
    } else if (strcmp(word, "calendar") == 0) {
        /* A MONTH ALWAYS SHOWN (docs/ui_widgets_1_0.md §3 #3), holding a date
           as a date field does: `2026-12-01` read and written, `changed`
           when it moves, bound by a form as a date */
        QCalendarWidget *cal = new QCalendarWidget(host_of(p));
        cal->setGridVisible(true);
        cal->setFirstDayOfWeek(Qt::Monday);
        /* today as gBASIC's today is, in UTC (Matthew, 2026-11-10), not the
           machine's: the two backends start on the same day */
        cal->setSelectedDate(QDateTime::currentDateTimeUtc().date());
        w = cal;
    } else if (strcmp(word, "spin") == 0) {
        /* any number until told, as the terminal's: Qt's own is 0 to 99.99 */
        QDoubleSpinBox *sb = new QDoubleSpinBox(host_of(p));
        sb->setDecimals(0);
        sb->setRange(-2147483647.0, 2147483647.0);
        sb->setValue(0);
        w = sb;
    } else if (strcmp(word, "slider") == 0) {
        w = new GbQtSlider(host_of(p));
    } else if (strcmp(word, "picture") == 0) {
        w = new GbQtPicture(host_of(p));
    } else if (strcmp(word, "progress") == 0) {
        /* HOW FAR A PIECE OF WORK HAS GONE (docs/ui_widgets_1_0.md §3 #6):
           a number of steps out of `max`; no `max` (or 0) is work of a
           length not known, Qt's busy bar. At 0, not Qt's reset -1, which
           shows nothing and reads back as no value */
        QProgressBar *b = new QProgressBar(host_of(p));
        b->setRange(0, 0);
        b->setValue(0);
        w = b;
    } else if (strcmp(word, "radios") == 0) {
        /* a `choice` declaring `radios:` (ui.c asks for this word, then
           sets its direction with set_text "radios") */
        w = new GbQtRadioChoice(host_of(p));
    } else if (strcmp(word, "combo") == 0) {
        /* a `choice` declaring `editable: true` (§3 #8): typed into as well
           as picked from; Enter adds nothing to the list, which is data */
        QComboBox *cb = new QComboBox(host_of(p));
        cb->setEditable(true);
        cb->setInsertPolicy(QComboBox::NoInsert);
        w = cb;
    } else if (strcmp(word, "markdown") == 0) {
        /* RENDERED PROSE, read-only (§0.38 B4): Studio's preview pane. A
         * QTextBrowser so `ui.set(win, part, "markdown", text)` reaches
         * QTextEdit's own `markdown` property (CommonMark and GitHub's
         * tables, lists and task lists), and a link does NOT navigate: it is
         * the `link` event, carrying its target (`ui.link()`). */
        QTextBrowser *b = new QTextBrowser(host_of(p));
        b->setOpenLinks(false);
        b->setOpenExternalLinks(false);
        if (label && *label && !label_placed_by_parent(word, pf != nullptr)) {
            b->setMarkdown(QString::fromUtf8(label));
        }
        w = b;
    } else if (strcmp(word, "memo") == 0) {
        /* MANY LINES, which `field` is not: a QLineEdit holds one, so a
         * description, a note or a game's output log had nowhere to go
         * either. QPlainTextEdit rather than QTextEdit because the subject is
         * TEXT -- rich text would make `ui.read` answer markup for something
         * a program put in as a string, and nothing in this vocabulary asks
         * for formatting. */
        QPlainTextEdit *m = new QPlainTextEdit(host_of(p));
        if (label && *label && !label_placed_by_parent(word, pf != nullptr)) {
            m->setPlainText(QString::fromUtf8(label));
        }
        w = m;
    } else if (strcmp(word, "source") == 0) {
        /* CODE, which a `memo` is not -- and the difference is four things a
         * person editing a program notices within a minute, none of them
         * reachable through the by-name property route because each is a
         * fact about the WIDGET'S SETUP rather than a Q_PROPERTY:
         *
         *   a MONOSPACED font, asked of the system rather than named, since
         *   "Courier" is not installed everywhere and a hardcoded family is
         *   how a port gets a fallback nobody chose;
         *
         *   NO WRAPPING, because a wrapped line of code makes the line
         *   numbers stop matching the file -- the opposite default from
         *   `text`, where wrapping is what stops a paragraph truncating;
         *
         *   A TAB THAT IS FOUR COLUMNS WIDE rather than eight, which is the
         *   width every gBASIC file in this tree is written at;
         *
         *   and the HIGHLIGHTER, attached separately because it is an object
         *   rather than a property (see gb_qt_highlight).
         *
         * IT IS A QPlainTextEdit LIKE `memo`, deliberately, so `ui.read` and
         * `ui.write` reach it through the `plainText` branch that already
         * exists and a form can bind it with nothing new. Rich text would
         * make a program that put source in as a string read markup back. */
        GbQtSourceEdit *se = new GbQtSourceEdit(host_of(p));
        QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        se->setFont(mono);
        se->setLineWrapMode(QPlainTextEdit::NoWrap);
        se->setTabStopDistance(4 * QFontMetricsF(mono).horizontalAdvance(QLatin1Char(' ')));
        if (label && *label && !label_placed_by_parent(word, pf != nullptr)) {
            se->setPlainText(QString::fromUtf8(label));
        }
        w = se;
    } else {
        say(err, err_size,
            QByteArray("no Qt widget is wired for `") + word + "`");
        return nullptr;
    }
    n->widget = w;

    /* WHERE THE LABEL GOES IS DECIDED BY THE PARENT, not by the word. In a
     * `form` it is the row's label, which is the whole of what QFormLayout
     * does; anywhere else a `field` would otherwise lose its caption
     * silently, so one is placed beside it. */
    if (pg) {
        /* ONE CELL, AND THE LABEL GOES IN ITS OWN CELL BEFORE IT -- which is
         * what a form does with a QFormLayout and what an author writing a
         * labelled grid expects. It costs a column, which is why a `field`
         * with no label takes one cell and one with a label takes two. */
        if (label_placed_by_parent(word, false) && label && *label) {
            pg->addWidget(caption_for(label, w, p), p->grid_row, p->grid_col++);
        }
        /* THE GRID AND THE POSITION ARE KEPT ON THE PART, because that is
         * what `across:`/`down:` need to re-add it -- and a part whose
         * `grid_row` is -1 is one that is not in a grid at all, which is how
         * those options are refused outside `cells` rather than ignored. */
        n->layout = pg;
        n->grid_row = p->grid_row;
        n->grid_col = p->grid_col;
        pg->addWidget(w, p->grid_row, p->grid_col++);
    } else if (label_placed_by_parent(word, true) && pf) {
        /* addRow(text, w) makes the QLabel and makes `w` its buddy, which is
         * what `ui.label` reads */
        pf->addRow(label && *label ? QString::fromUtf8(label) : QString(), w);
    } else if (pf) {
        pf->addRow(w);
    } else if (pb) {
        if (label_placed_by_parent(word, false) && label && *label) {
            pb->addWidget(caption_for(label, w, p));
        }
        pb->addWidget(w);
    }

    if (name && *name && n->root) {
        register_part(n->root, name, w);
    }
    return n;
}

/* PROPERTIES BY NAME -- AND THE METAOBJECT LOOKUP IS ABOUT THE MESSAGE, which
 * is a correction to what this comment first claimed.
 *
 * It said `setProperty` on an undeclared name would SUCCEED, storing a dynamic
 * property nothing reads. Measured, it does not: Qt returns false for a
 * property the metaobject does not declare, so the `!setProperty` branch below
 * refuses it either way -- and says "would not take that value for `texx`",
 * which is FALSE. The value was fine; the name was not. That is the
 * reports-the-wrong-cause class this tree has named repeatedly, so the lookup
 * stays and the SUITE ASSERTS THE WORDING, because with the lookup removed and
 * only the refusal asserted every check stayed green. */
/* AN ICON FROM TEXT, which the by-name route CANNOT do by itself: measured,
 * `setProperty("icon", QString(...))` returns FALSE for both a theme name and
 * a file path and the icon stays null, because QVariant will not convert a
 * string to a QIcon. So `icon` is the one property with a branch of its own --
 * and it is HERE, in the single door the declaration's options and `ui.set`
 * both go through, rather than in either of them.
 *
 * THREE SOURCES, TOLD APART BY FACTS RATHER THAN BY GUESSES:
 *
 *   `SP_...`              one of QStyle's 81 StandardPixmap keys. Qt's OWN
 *                         namespace, so this is not a heuristic -- and
 *                         measured, these work with NO icon theme installed,
 *                         which is the only source that always does
 *   an existing FILE      asked of the filesystem, so it is a fact and not a
 *                         shape. What an application shipping its own icons
 *                         uses
 *   anything else         a freedesktop theme name
 *
 * AND THE TWO FAILURES ARE DIFFERENT IN KIND, which is why they are answered
 * differently. A path that is not there is a fact we can check and an intent
 * that is unambiguous, so it is REFUSED, naming the path. A theme name that
 * resolves to nothing is a fact about THE MACHINE: measured, this one has no
 * icon theme at all (`themeName()` empty, `hasThemeIcon("document-save")`
 * false), so refusing would make `icon: "document-save"` fail on exactly the
 * headless machines the release targets. It WARNS instead -- the position
 * §0.14 takes for a missing syntax definition and for the same reason, that
 * the program is perfectly usable without it and the failure is otherwise
 * INVISIBLE, a button with no picture looking exactly like one that was never
 * meant to have a picture.
 *
 * ANSWERS 2 FOR "SET, BUT NOT FOUND", which is truthy -- so no caller of
 * `set_property` had to change, and the two that can carry an icon check for
 * it and warn. */
static int icon_from_text(const QString &text, QIcon *out, char *err,
                          size_t err_size) {
    if (text.isEmpty()) {
        /* CLEARING IS LEGAL AND SILENT. A program that swaps a play icon for a
         * pause one has to be able to take one away, and an empty string is
         * the obvious way to say so -- where falling through would ask the
         * theme for an icon called "" and warn about a name nobody wrote. */
        *out = QIcon();
        return 1;
    }
    if (text.startsWith(QStringLiteral("SP_"))) {
        const QMetaObject *smo = &QStyle::staticMetaObject;
        int ei = smo->indexOfEnumerator("StandardPixmap");
        if (ei >= 0) {
            QMetaEnum me = smo->enumerator(ei);
            bool known = false;
            int val = me.keyToValue(text.toUtf8().constData(), &known);
            if (known && QApplication::style()) {
                *out = QApplication::style()->standardIcon(
                    (QStyle::StandardPixmap)val);
                return 1;
            }
        }
        /* REFUSED RATHER THAN WARNED, because `SP_` is Qt's own namespace: a
         * name in it that Qt does not know is a misspelling, not a machine
         * without a theme. */
        say(err, err_size,
            QByteArray("`") + text.toUtf8() +
                "` is not one of Qt's standard icon names");
        return 0;
    }
    QFileInfo info(text);
    if (info.isFile()) {
        *out = QIcon(text);
        /* ASKED OF THE FILE'S CONTENTS, not only of the icon: QIcon loads a
         * file lazily, and whether isNull() says so of one that is not an
         * image is Qt's version's business -- 6.10 says null, 6.4 does not
         * (measured on riscv64's Ubuntu 24.04, 2026-11-11). QImageReader reads
         * the bytes and answered alike on both. */
        if (out->isNull() || !QImageReader(text).canRead()) {
            /* THE FILE IS THERE AND IS NOT AN IMAGE, which is a fact about the
             * file and so a refusal like a missing one. */
            say(err, err_size,
                QByteArray("`") + text.toUtf8() +
                    "` is not an image Qt can read");
            return 0;
        }
        return 1;
    }
    if (text.contains(QLatin1Char('/'))) {
        say(err, err_size,
            QByteArray("there is no icon file at `") + text.toUtf8() + "`");
        return 0;
    }
    *out = QIcon::fromTheme(text);
    if (out->isNull()) {
        say(err, err_size,
            QByteArray("no icon named `") + text.toUtf8() +
                "` in this machine's icon theme");
        return 2;
    }
    return 1;
}

/* A SHORTCUT IS PARSED, NOT PASSED THROUGH. Measured: QKeySequence turns a
 * misspelling (`Ctlr+S`, `Ctrl+Bogus`) into Qt's Key_unknown and setProperty
 * still succeeds, so a typo was a shortcut that could never fire, with
 * nothing raised. Every key in the sequence must be one Qt knows. An empty
 * text is legal and clears the shortcut. */
static int parse_shortcut(const QString &text, QKeySequence *out, char *err,
                          size_t err_size) {
    QKeySequence k = QKeySequence::fromString(text, QKeySequence::PortableText);
    for (int i = 0; i < k.count(); i++) {
        if (k[i].key() == Qt::Key_unknown) {
            say(err, err_size,
                QByteArray("`") + text.toUtf8() +
                    "` is not a key Qt recognises (modifiers are Ctrl, Shift, "
                    "Alt and Meta, written like Ctrl+S)");
            return 0;
        }
    }
    *out = k;
    return 1;
}

/* THE PART'S gBASIC WORD, for a refusal (docs/ui_design.md Q4): a program
 * wrote `button`, so it is told about a `button`, never a QPushButton. Read
 * from the class because a part is reached as a QObject; most specific first,
 * since a `source` is a QPlainTextEdit and a `memo` is one too. */
static const char *word_of(const QObject *o) {
    if (!o) {
        return "part";
    }
    if (dynamic_cast<const GbQtSourceEdit *>(o)) { return "source"; }
    if (dynamic_cast<const GbQtPicture *>(o)) { return "picture"; }
    if (o->inherits("QTextBrowser"))   { return "markdown"; }
    if (o->inherits("QPlainTextEdit")) { return "memo"; }
    if (o->inherits("QLineEdit"))      { return "field"; }
    if (o->inherits("QDateTimeEdit"))  { return "field"; }   /* a typed date, time or datetime */
    if (o->inherits("QDoubleSpinBox")) { return "field"; }   /* a field stepped */
    if (o->inherits("QSlider"))        { return "field"; }   /* a field slid */
    if (o->inherits("QCalendarWidget")) { return "calendar"; }
    if (o->inherits("QProgressBar"))   { return "progress"; }
    if (o->inherits("QCheckBox"))      { return "check"; }
    if (o->inherits("QPushButton"))    { return "button"; }
    if (o->inherits("QComboBox"))      { return "choice"; }
    if (o->inherits("QLabel"))         { return "text"; }
    if (o->inherits("QTreeWidget"))    { return "tree"; }
    if (o->inherits("QTableWidget"))   { return "table"; }
    if (o->inherits("QTableView"))     { return "table"; }   /* an asking table */
    if (o->inherits("QTabWidget"))     { return "tabs"; }
    if (o->inherits("QAction"))        { return "item"; }
    if (o->inherits("QDockWidget"))    { return "dock"; }
    if (o->inherits("QToolBar"))       { return "toolbar"; }
    if (o->inherits("QGroupBox"))      { return "group"; }
    if (o->inherits("QScrollArea"))    { return "scroll"; }
    if (o->inherits("QFrame") && !o->inherits("QAbstractScrollArea")) {
        return "separator";
    }
    if (o->isWidgetType() && static_cast<const QWidget *>(o)->isWindow()) {
        return "window";
    }
    return "part";
}

/* "a `button`", "an `item`": the word with its article, for a refusal */
static QByteArray a_word(const QObject *o) {
    const char *w = word_of(o);
    return QByteArray(strchr("aeiou", w[0]) ? "an `" : "a `") + w + "`";
}

/* SHORTCUTS, ONE OR SEVERAL (asked for by gBASIC Studio). The `shortcut`
 * property holds ONE sequence and refuses a list, measured, while a QAction
 * takes several through setShortcuts -- which is how an editor binds zoom-in
 * to both Ctrl++ and Ctrl+=, since on a US layout plain Ctrl+= delivers
 * Key_Equal and matches no "Ctrl++". So a LIST is alternatives. A comma
 * INSIDE one text is something else entirely, a chord pressed in turn
 * ("Ctrl+K, Ctrl+C"), and stays one sequence. */
static int set_shortcuts(QObject *o, const QStringList &texts, char *err,
                         size_t err_size) {
    QList<QKeySequence> seqs;
    for (const QString &t : texts) {
        QKeySequence k;
        if (!parse_shortcut(t, &k, err, err_size)) {
            return 0;
        }
        if (!k.isEmpty()) {
            seqs.append(k);
        }
    }
    if (QAction *a = qobject_cast<QAction *>(o)) {
        a->setShortcuts(seqs);
        return 1;
    }
    if (seqs.size() > 1) {
        say(err, err_size,
            a_word(o) +
                " takes one shortcut; only a menu or toolbar `item` takes "
                "several");
        return 0;
    }
    QVariant one = QVariant::fromValue(seqs.isEmpty() ? QKeySequence()
                                                      : seqs.first());
    if (!o->setProperty("shortcut", one)) {
        say(err, err_size,
            a_word(o) +
                " would not take that shortcut");
        return 0;
    }
    return 1;
}

/* FOLLOWING THE END, a state a text part keeps (Studio, 2026-12-08). Setting
 * the range right once, at an append (markdown_settle), was not enough in
 * Studio's window: a part on a tab not showing, a window changing width, or
 * Qt's lazy layout moved the range again later, and the view was left short
 * (73 of a range that grew to 193). So a view at its end stays there when the
 * range moves, until it is moved up: `valueChanged` says whether it is at the
 * end, `rangeChanged` puts one that is back there. Wired on a part's first
 * ui.append, so a part that never appends behaves as it always did. A whole
 * write puts the view at the top and is held: its passing states (an empty
 * range, then the new one) must not start following. */
static void follow_wire(QAbstractScrollArea *a) {
    if (a->property("_gb_follow_wired").toBool()) {
        return;
    }
    a->setProperty("_gb_follow_wired", true);
    QScrollBar *b = a->verticalScrollBar();
    QObject::connect(b, &QScrollBar::rangeChanged, a, [a, b](int, int max) {
        if (!a->property("_gb_follow_hold").toBool() && a->property("_gb_follow").toBool() &&
            b->value() != max) {
            b->setValue(max);
        }
    });
    /* A PERSON'S MOVE, not every change of value: a QTextEdit shown or
       resized sets its own value to keep its place, which is not a person
       scrolling up, and read as one it ended following (Studio's Assistant
       on a tab shown after an append, 2026-12-08). actionTriggered is the
       wheel, a drag, the arrows and pages, with the position already moved;
       a program's scroll_to sets the state itself */
    QObject::connect(b, &QScrollBar::actionTriggered, a, [a, b](int) {
        a->setProperty("_gb_follow", b->sliderPosition() >= b->maximum());
    });
    /* and a move Qt makes itself while following is undone: a QTextEdit
       shown on its tab put its view back near its cursor, at 4 of 9444, with
       no change of range to answer (traced, 2026-12-08). A person's move has
       already ended following by now (actionTriggered comes first), and a
       program's scroll_to sets the state before it moves */
    QObject::connect(b, &QScrollBar::valueChanged, a, [a, b](int v) {
        if (!a->property("_gb_follow_hold").toBool() && a->property("_gb_follow").toBool() &&
            v < b->maximum()) {
            b->setValue(b->maximum());
        }
    });
}

/* a whole write: held while it passes, then not following (the view is at
   the top, where a write puts it) */
static void follow_hold(QObject *o, bool on) {
    if (!o->property("_gb_follow_wired").toBool()) {
        return;
    }
    o->setProperty("_gb_follow_hold", on);
    if (!on) {
        o->setProperty("_gb_follow", false);
    }
}

static int set_qt_property(QObject *widget, const char *prop, const QVariant &v,
                        char *err, size_t err_size) {
    if (!widget) {
        say(err, err_size, "there is no widget to set that on");
        return 0;
    }
    const QMetaObject *mo = widget->metaObject();
    if (mo->indexOfProperty(prop) < 0) {
        say(err, err_size,
            a_word(widget) + " has no `" + prop +
                "` option");
        return 0;
    }
    /* THE ONE PROPERTY THAT NEEDS A CONVERSION, done here so the declaration
     * and `ui.set` cannot disagree about what an icon source is. */
    if (strcmp(prop, "icon") == 0 && v.typeId() == QMetaType::QString) {
        QIcon icon;
        int how = icon_from_text(v.toString(), &icon, err, err_size);
        if (how == 0) {
            return 0;
        }
        if (!widget->setProperty(prop, QVariant::fromValue(icon))) {
            say(err, err_size,
                a_word(widget) + " would not take an icon");
            return 0;
        }
        return how;   /* 1, or 2 for "set, but the theme has no such name" */
    }
    if (strcmp(prop, "shortcut") == 0 &&
        (v.typeId() == QMetaType::QString ||
         v.typeId() == QMetaType::QStringList)) {
        QStringList texts = v.typeId() == QMetaType::QString
                                ? QStringList{v.toString()}
                                : v.toStringList();
        return set_shortcuts(widget, texts, err, err_size);
    }
    if (v.typeId() == QMetaType::QStringList) {
        say(err, err_size,
            QByteArray("`") + prop + "` takes one value, not a list; only "
                                     "`shortcut` takes several");
        return 0;
    }
    const bool whole_text = strcmp(prop, "plainText") == 0;
    if (whole_text) {
        follow_hold(widget, true);
    }
    const bool took = widget->setProperty(prop, v);
    if (whole_text) {
        follow_hold(widget, false);
    }
    if (!took) {
        say(err, err_size,
            a_word(widget) + " would not take that value for `" +
                prop + "`");
        return 0;
    }
    return 1;
}

/* ===== THE WORD LAYER (docs/ui_design.md §3) ============================
 *
 * A program says gBASIC's words -- `text`, `press`, `pressed` -- and THIS is
 * where each becomes Qt's: by the part's class, because one word means
 * `plainText` on a memo and `text` on a field. The by-name route is still how
 * a word is implemented here; it is no longer what a program says. The front
 * (window_check.c) has already refused any name that is not a word, so what
 * arrives is a word, and the only refusal left is a word this part does not
 * carry -- named in the part's word, never its class.
 *
 * A plain rename is one table row; a word whose value Qt holds in another
 * shape (`wrap` is an enum, `font_size` a field of a QFont) is a converter
 * below the table. */
struct UiName { const char *word; const char *cls; const char *qt; };

static const UiName ui_property_names[] = {
    {"text", "QTextBrowser", "markdown"},
    {"text", "QPlainTextEdit", "plainText"},
    {"text", "QComboBox", "currentText"},
    {"text", "*", "text"},
    {"title", "QGroupBox", "title"},
    {"title", "*", "windowTitle"},
    {"index", "*", "currentIndex"},
    {"count", "QTableWidget", "rowCount"},
    {"count", "QTreeWidget", "topLevelItemCount"},
    {"count", "*", "count"},
    {"columns", "*", "columnCount"},
    {"read_only", "*", "readOnly"},
    {"hint", "*", "placeholderText"},
    {"max_length", "*", "maxLength"},
    {"clearable", "QLineEdit", "clearButtonEnabled"},
    {"mask", "QLineEdit", "inputMask"},
    {"max", "*", "maximum"},
    {"min", "*", "minimum"},
    {"step", "*", "singleStep"},
    {"tab_width", "*", "tabStopDistance"},
    {"min_width", "*", "minimumWidth"},
    {"max_width", "*", "maximumWidth"},
    {"min_height", "*", "minimumHeight"},
    {"max_height", "*", "maximumHeight"},
    {"tip", "*", "toolTip"},
    {"striped", "*", "alternatingRowColors"},
    {"sortable", "*", "sortingEnabled"},
    {"indent", "*", "indentation"},
    {"movable", "*", "movable"},
    {"closable", "*", "tabsClosable"},
    {"floating", "*", "floating"},
    {"visible", "*", "visible"},
    {"enabled", "*", "enabled"},
    {"checked", "*", "checked"},
    {"checkable", "*", "checkable"},
    {"icon", "*", "icon"},
    {"shortcut", "*", "shortcut"},
    {"default", "*", "default"},
    {"focused", "*", "focus"},
    /* WHAT A `markdown` PART SHOWS once rendered, where `text` is what was
     * written. Read only: Qt's plainText of the document. */
    {"shown_text", "QTextBrowser", "plainText"},
    {"x", "*", "x"},
    {"y", "*", "y"},
    {"width", "*", "width"},
    {"height", "*", "height"},
    {nullptr, nullptr, nullptr}};

static const UiName ui_method_names[] = {
    {"press", "QAction", "trigger"},
    {"press", "*", "click"},
    {"focus", "*", "setFocus"},
    {"select_all", "*", "selectAll"},
    {"fit_columns", "*", "resizeColumnsToContents"},
    {"clear", "QTableWidget", "clearContents"},
    {"clear", "*", "clear"},
    {"undo", "*", "undo"},
    {"redo", "*", "redo"},
    {"hide", "*", "hide"},
    {"raise", "*", "raise"},
    {"close", "*", "close"},
    {nullptr, nullptr, nullptr}};

/* `closed`, `wheel`, `gutter`, `block` and `link` are events gBASIC made and
 * gb_qt_connect answers them itself; they map to themselves. */
static const UiName ui_event_names[] = {
    {"pressed", "QAction", "triggered"},
    {"pressed", "*", "clicked"},
    {"changed", "QLineEdit", "textChanged"},
    {"changed", "QPlainTextEdit", "textChanged"},
    {"changed", "QComboBox", "currentIndexChanged"},
    {"changed", "QDateTimeEdit", "dateTimeChanged"},
    {"changed", "QCalendarWidget", "selectionChanged"},
    {"changed", "QDoubleSpinBox", "valueChanged"},
    {"changed", "QAbstractSlider", "valueChanged"},
    {"changed", "QTabWidget", "currentChanged"},
    {"changed", "QTableWidget", "itemChanged"},
    {"changed", "*", "toggled"},
    {"chosen", "*", "itemSelectionChanged"},
    {"activated", "QTreeWidget", "itemClicked"},
    {"activated", "QTableWidget", "cellClicked"},
    {"activated", "QListWidget", "itemClicked"},
    {"activated", "QComboBox", "activated"},
    {"entered", "*", "returnPressed"},
    {"context", "*", "customContextMenuRequested"},
    {"closed", "*", "closed"},
    {"wheel", "*", "wheel"},
    {"gutter", "*", "gutter"},
    {"hover", "*", "hover"},
    {"block", "*", "block"},
    {"link", "*", "link"},
    {nullptr, nullptr, nullptr}};

/* The Qt name a word has ON THIS PART, or empty when the part has no such
 * thing. The first row whose class the part inherits wins, so a specific row
 * sits above the `*` row it refines. A `*` row still has to be real on this
 * class -- `checked` names a property a button lacks -- which the caller's
 * own lookup (property, method or signal) then decides. */
static QByteArray qt_name_of(const UiName *table, const QObject *o,
                             const char *word) {
    for (size_t i = 0; table[i].word; i++) {
        if (strcmp(table[i].word, word) != 0) {
            continue;
        }
        if (strcmp(table[i].cls, "*") == 0 || o->inherits(table[i].cls)) {
            return QByteArray(table[i].qt);
        }
    }
    return QByteArray();
}

static void say_no_word(char *err, size_t err_size, const QObject *o,
                        const char *word, const char *what) {
    say(err, err_size,
        a_word(o) + " has no `" + word + "`" + what);
}

/* THE WORDS A QT PROPERTY CANNOT HOLD AS ONE VALUE, as converters: each takes
 * the gBASIC value and answers 1 set, 0 refused, -1 not mine. One function for
 * setting and one for reading, so the two halves of a word cannot disagree. */
static const char *tab_side_word(QTabWidget::TabPosition p) {
    switch (p) {
    case QTabWidget::South: return "bottom";
    case QTabWidget::West:  return "left";
    case QTabWidget::East:  return "right";
    default:                return "top";
    }
}

static const char *toolbar_shows_word(Qt::ToolButtonStyle s) {
    switch (s) {
    case Qt::ToolButtonIconOnly:       return "icons";
    case Qt::ToolButtonTextOnly:       return "text";
    case Qt::ToolButtonTextUnderIcon:  return "under";
    default:                           return "both";
    }
}

static void apply_emphasis(QWidget *w, const QString &how) {
    /* THE CUE IS DRAWN ON THIS ONE WIDGET, selected by its own object name,
     * so it cascades into nothing else. */
    if (w->objectName().isEmpty()) {
        w->setObjectName(QStringLiteral("gb_emph_%1").arg((quintptr)w, 0, 16));
    }
    QString sel = "#" + w->objectName();
    if (how == "outline") {
        w->setStyleSheet(sel + " { border: 2px solid " + g_accent + "; }");
    } else if (how == "strong") {
        QColor c(g_accent);
        c.setAlpha(38);
        w->setStyleSheet(sel + " { border: 3px solid " + g_accent +
                         "; background-color: " +
                         c.name(QColor::HexArgb) + "; }");
    } else {
        w->setStyleSheet(QString());
    }
    w->setProperty("gb_emphasis", how);
}

static int set_whitespace(QObject *o, const char *name, bool on, char *err,
                          size_t err_size);
static int whitespace_of(QObject *o, const char *name, int *on, char *err,
                         size_t err_size);

static QList<int> chosen_rows(QAbstractItemView *v);
static void table_checks_follow(QTableWidget *t);
static QLabel *notice_of(QWidget *top);

/* AN EDITABLE CHOICE TAKES ANY TEXT (§3 #8): an item of its list becomes
 * the one chosen, anything else is shown with none chosen. Said once, and
 * not at all when the text is what it already shows. */
static QImage block_image(const QByteArray &bytes, const char *format, const char *path);

/* A PICTURE'S IMAGE PUT (§3 #9): from a file -- refused when there is none,
 * or it is not one Qt reads -- or from SVG text; "" empties it. */
static int picture_put(GbQtPicture *pic, bool svg, const QString &value, char *err, size_t err_size) {
    if (value.isEmpty()) {
        pic->file.clear();
        pic->svg.clear();
        pic->setPixmap(QPixmap());
        return 1;
    }
    QByteArray bytes;
    if (svg) {
        bytes = value.toUtf8();
    } else {
        QFile f(value);
        if (!f.exists()) {
            say(err, err_size, QByteArray("there is no file `") + value.toUtf8() + "` to show");
            return 0;
        }
        if (!f.open(QIODevice::ReadOnly)) {
            say(err, err_size, QByteArray("`") + value.toUtf8() + "` cannot be read");
            return 0;
        }
        bytes = f.readAll();
    }
    QByteArray path = value.toUtf8();
    QImage img = block_image(bytes, svg ? "svg" : nullptr, svg ? nullptr : path.constData());
    if (img.isNull()) {
        say(err, err_size, svg ? QByteArray("the text is not an SVG this build can draw")
                               : QByteArray("`") + path + "` is not a picture this build can read");
        return 0;
    }
    pic->setPixmap(QPixmap::fromImage(img));
    pic->file = svg ? QString() : value;
    pic->svg = svg ? value : QString();
    return 1;
}

static int combo_put(QComboBox *box, const QString &text) {
    if (box->currentText() == text) {
        return 1;
    }
    int at = box->findText(text);
    if (at >= 0) {
        box->setCurrentIndex(at);
        return 1;
    }
    const QString was = box->currentText();
    {
        QSignalBlocker quiet(box);
        box->setCurrentIndex(-1);
        box->setEditText(text);
    }
    if (box->currentText() != was) {
        emit box->currentTextChanged(box->currentText());
    }
    return 1;
}

/* A `markdown` PART'S TEXT IS WHAT WAS WRITTEN. Qt's own `markdown`
 * property answers its re-serialisation of the document (scifi-writer's
 * findings, 2026-11-28: `* * *` came back `- - -`, a blank line after it
 * dropped, two newlines added), so the text given is kept beside it and
 * answered; ui.write, ui.set and the declaration's `text:` all come here. */
/* THE SCROLL RANGE OF THE TEXT AS IT WILL BE, NOW. After setMarkdown the
 * vertical range is an estimate, put right only when Qt's layout timer fires
 * on a later tick: a view put at its end then stops short or is moved
 * (Studio, 2026-12-07, measured 332 of a range of 391; here 300 paragraphs
 * read 40890 and settled at 34012). Asking for the last block's rectangle
 * lays the document out to its end, but tells the scrollbar nothing (flushing
 * posted events did not either), so the range is set from the height laid
 * out, as QTextEdit's own adjustment sets it: the document's height less the
 * viewport's -- 34202 - 190, the 34012 it settled at. */
static void markdown_settle(QTextBrowser *tb) {
    QTextDocument *d = tb->document();
    d->documentLayout()->blockBoundingRect(d->lastBlock());
    const int height = (int)std::ceil(d->documentLayout()->documentSize().height());
    QScrollBar *b = tb->verticalScrollBar();
    b->setRange(0, std::max(0, height - tb->viewport()->height()));
}

static void markdown_put(QTextBrowser *tb, const QString &text) {
    tb->setProperty("_gb_markdown", text);
    follow_hold(tb, true);
    tb->setMarkdown(text);
    markdown_settle(tb);
    follow_hold(tb, false);
}

static QString markdown_held(QTextBrowser *tb) {
    QVariant held = tb->property("_gb_markdown");
    return held.isValid() ? held.toString() : tb->toMarkdown();
}

static int set_converted(QObject *o, const char *word, const QVariant &v,
                         char *err, size_t err_size) {
    QWidget *w = qobject_cast<QWidget *>(o);
    if (QTextBrowser *tb = qobject_cast<QTextBrowser *>(o); tb && strcmp(word, "text") == 0) {
        if (v.typeId() != QMetaType::QString) {
            say(err, err_size, "a `markdown` part's `text` is text");
            return 0;
        }
        markdown_put(tb, v.toString());
        return 1;
    }
    QDoubleSpinBox *sb = qobject_cast<QDoubleSpinBox *>(o);
    GbQtSlider *sl = dynamic_cast<GbQtSlider *>(o);
    if ((sb || sl) && (strcmp(word, "min") == 0 || strcmp(word, "max") == 0 ||
                       strcmp(word, "step") == 0 || strcmp(word, "decimals") == 0)) {
        bool number = v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Int;
        double x = v.toDouble();
        if (!number || !std::isfinite(x)) {
            say(err, err_size, QByteArray("`") + word + "` is a number");
            return 0;
        }
        if (strcmp(word, "step") == 0 && !(x > 0)) {
            say(err, err_size, "`step` is a number above 0");
            return 0;
        }
        if (sb) {
            if (word[0] == 'd') sb->setDecimals((int)x);
            else if (word[0] == 's') sb->setSingleStep(x);
            else if (word[1] == 'i') sb->setMinimum(x);
            else sb->setMaximum(x);
            return 1;
        }
        double keep = sl->number();
        if (word[0] == 'd') {
            sl->decimals = (int)x;
        } else if (word[0] == 's') {
            sl->vstep = step_round(sl->decimals, x);
        } else if (word[1] == 'i') {
            /* as QDoubleSpinBox's setMinimum: a max below moves up to it */
            sl->vmin = step_round(sl->decimals, x);
            sl->vmax = sl->vmax < sl->vmin ? sl->vmin : sl->vmax;
        } else {
            sl->vmax = step_round(sl->decimals, x);
            sl->vmin = sl->vmin > sl->vmax ? sl->vmax : sl->vmin;
        }
        sl->reshape(keep);
        return 1;
    }
    if (strcmp(word, "max") == 0) {
        if (QProgressBar *b = qobject_cast<QProgressBar *>(o)) {
            /* a number, never text read as one: "ten" was 0, a busy bar */
            bool number = v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Int;
            double m = number ? v.toDouble() : -1;
            if (!(m >= 0) || m != std::floor(m) || m > 2147483647.0) {
                say(err, err_size, "`max` is a whole number of steps, 0 or more (0: the length is unknown)");
                return 0;
            }
            /* setRange resets a value outside the new range to -1, which
               shows nothing: the value is kept, at the new end if past it */
            int was = b->value() < 0 ? 0 : b->value();
            b->setRange(0, (int)m);
            b->setValue(was > (int)m ? (int)m : was);
            return 1;
        }
    }
    if (strcmp(word, "whitespace") == 0) {
        return set_whitespace(o, word_of(o), v.toBool(), err, err_size);
    }
    if (strcmp(word, "font_size") == 0 || strcmp(word, "bold") == 0) {
        if (!w) { say_no_word(err, err_size, o, word, ""); return 0; }
        QFont f = w->font();
        if (word[0] == 'f') {
            double pts = v.toDouble();
            if (!(pts > 0)) {
                say(err, err_size, "`font_size` is a number of points above 0");
                return 0;
            }
            f.setPointSizeF(pts);
        } else {
            f.setBold(v.toBool());
        }
        w->setFont(f);
        return 1;
    }
    if (strcmp(word, "wrap") == 0) {
        if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o)) {
            e->setLineWrapMode(v.toBool() ? QPlainTextEdit::WidgetWidth
                                          : QPlainTextEdit::NoWrap);
            return 1;
        }
        if (QLabel *l = qobject_cast<QLabel *>(o)) {
            l->setWordWrap(v.toBool());
            return 1;
        }
        say_no_word(err, err_size, o, word, "");
        return 0;
    }
    if (strcmp(word, "secret") == 0) {
        QLineEdit *e = qobject_cast<QLineEdit *>(o);
        if (!e) { say_no_word(err, err_size, o, word, ""); return 0; }
        e->setEchoMode(v.toBool() ? QLineEdit::Password : QLineEdit::Normal);
        return 1;
    }
    if (strcmp(word, "headings") == 0) {
        if (QTreeView *t = qobject_cast<QTreeView *>(o)) {
            t->setHeaderHidden(!v.toBool());
            return 1;
        }
        if (QTableView *t = qobject_cast<QTableView *>(o)) {
            t->horizontalHeader()->setVisible(v.toBool());
            return 1;
        }
        say_no_word(err, err_size, o, word, "");
        return 0;
    }
    if (strcmp(word, "read_only") == 0) {
        if (QAbstractItemView *t = qobject_cast<QAbstractItemView *>(o)) {
            t->setEditTriggers(v.toBool()
                                   ? QAbstractItemView::NoEditTriggers
                                   : (QAbstractItemView::DoubleClicked |
                                      QAbstractItemView::EditKeyPressed |
                                      QAbstractItemView::AnyKeyPressed));
            if (QTableWidget *tw = qobject_cast<QTableWidget *>(t)) {
                table_checks_follow(tw);
            }
            return 1;
        }
        return -1;   /* a field, memo or source: the table's `readOnly` */
    }
    /* A PICTURE'S FILE OR SVG (§3 #9) */
    if (strcmp(word, "file") == 0 || strcmp(word, "svg") == 0) {
        GbQtPicture *pic = dynamic_cast<GbQtPicture *>(o);
        if (!pic) {
            say_no_word(err, err_size, o, word, "");
            return 0;
        }
        return picture_put(pic, strcmp(word, "svg") == 0, v.toString(), err, err_size);
    }
    /* A MASKED FIELD (§3 #11): QLineEdit's own inputMask, by the map; a
     * stepped, slid or dated field says why it has none */
    if (strcmp(word, "mask") == 0 && !qobject_cast<QLineEdit *>(o) &&
        (qobject_cast<QAbstractSpinBox *>(o) || qobject_cast<QAbstractSlider *>(o))) {
        say(err, err_size, "`mask` shapes a text field's typing, and a stepped, slid or dated field is not one");
        return 0;
    }
    if (strcmp(word, "complete") == 0) {
        say(err, err_size, "`complete` is read only: it says whether every place a mask needs is filled");
        return 0;
    }
    if (strcmp(word, "notice") == 0) {
        say(err, err_size, "`notice` is read only: ui.notify shows one");
        return 0;
    }
    /* A SEARCH FIELD (§3 #12): Qt's clear button, and Escape emptying it */
    if (strcmp(word, "clearable") == 0) {
        QLineEdit *e = qobject_cast<QLineEdit *>(o);
        if (!e && (qobject_cast<QAbstractSpinBox *>(o) || qobject_cast<QAbstractSlider *>(o))) {
            say(err, err_size, "`clearable` gives a text field a clear button, and a stepped, slid "
                               "or dated field is not one");
            return 0;
        }
        if (!e) {
            say_no_word(err, err_size, o, word, "");
            return 0;
        }
        e->setClearButtonEnabled(v.toBool());
        if (v.toBool() && !e->property("_gb_escape_clears").toBool()) {
            e->installEventFilter(new GbQtEscapeClears(e));
            e->setProperty("_gb_escape_clears", true);
        }
        return 1;
    }
    /* A COLLAPSIBLE GROUP (§3 #10): a checkable group box, checked while open;
     * shut, the parts it shows are hidden (and only those, so a part hidden
     * by the program stays hidden when it opens), and it is as small as its
     * title. `changed` is the box's own `toggled`. */
    if (strcmp(word, "collapsible") == 0 || strcmp(word, "collapsed") == 0) {
        QGroupBox *box = qobject_cast<QGroupBox *>(o);
        if (!box) {
            say_no_word(err, err_size, o, word, "");
            return 0;
        }
        if (strcmp(word, "collapsible") == 0) {
            if (!box->isCheckable()) {
                box->setCheckable(true);
                box->setChecked(true);
                QObject::connect(box, &QGroupBox::toggled, box, [box](bool open) {
                    for (QWidget *c : box->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
                        if (!open && c->isVisibleTo(box)) {
                            c->setProperty("_gb_shut", true);
                            c->hide();
                        } else if (open && c->property("_gb_shut").toBool()) {
                            c->setProperty("_gb_shut", QVariant());
                            c->show();
                        }
                    }
                    box->setSizePolicy(box->sizePolicy().horizontalPolicy(),
                                       open ? QSizePolicy::Preferred : QSizePolicy::Fixed);
                    box->updateGeometry();
                    /* laid out now, not at the next pass of the loop, so a
                       size read straight after is the shut one */
                    for (QWidget *up = box; up; up = up->parentWidget()) {
                        if (up->layout()) {
                            up->layout()->activate();
                        }
                    }
                });
            }
            return 1;
        }
        if (!box->isCheckable()) {
            say(err, err_size, "`collapsed` opens and shuts a group declared `collapsible: true`");
            return 0;
        }
        box->setChecked(!v.toBool());
        return 1;
    }
    /* MANY CHOSEN (§3 #7): Qt's MultiSelection on a table, held or asking.
     * Turned off, the first row chosen stays chosen, as one row may. */
    if (strcmp(word, "multi") == 0) {
        QTableView *t = qobject_cast<QTableView *>(o);
        if (!t) {
            say_no_word(err, err_size, o, word, "");
            return 0;
        }
        if (v.toBool()) {
            t->setSelectionMode(QAbstractItemView::MultiSelection);
            return 1;
        }
        QList<int> had = chosen_rows(t);
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        if (had.size() > 1 && t->selectionModel() && t->model()) {
            t->selectionModel()->select(
                QItemSelection(t->model()->index(had.first(), 0),
                               t->model()->index(had.first(), t->model()->columnCount() - 1)),
                QItemSelectionModel::ClearAndSelect);
        }
        return 1;
    }
    if (strcmp(word, "expanders") == 0) {
        QTreeView *t = qobject_cast<QTreeView *>(o);
        if (!t) { say_no_word(err, err_size, o, word, ""); return 0; }
        bool on = v.toBool();
        t->setRootIsDecorated(on);
        t->setItemsExpandable(on);
        /* WITH NONE, NO BRANCH GLYPHS EITHER -- the rule Studio set as its own
         * stylesheet, because a program drawing its own expanders gets Qt's
         * arrows beside them otherwise. */
        t->setStyleSheet(on ? QString()
                            : QStringLiteral("QTreeView::branch { image: none;"
                                             " border-image: none; }"));
        return 1;
    }
    if (strcmp(word, "tab_side") == 0) {
        QTabWidget *t = qobject_cast<QTabWidget *>(o);
        if (!t) { say_no_word(err, err_size, o, word, ""); return 0; }
        QString s = v.toString();
        if (s == "top")         { t->setTabPosition(QTabWidget::North); }
        else if (s == "bottom") { t->setTabPosition(QTabWidget::South); }
        else if (s == "left")   { t->setTabPosition(QTabWidget::West); }
        else if (s == "right")  { t->setTabPosition(QTabWidget::East); }
        else {
            say(err, err_size,
                "`tab_side` is \"top\", \"bottom\", \"left\" or \"right\"");
            return 0;
        }
        return 1;
    }
    if (strcmp(word, "toolbar_shows") == 0) {
        QToolBar *t = qobject_cast<QToolBar *>(o);
        QMainWindow *m = qobject_cast<QMainWindow *>(o);
        if (!t && !m) { say_no_word(err, err_size, o, word, ""); return 0; }
        QString s = v.toString();
        Qt::ToolButtonStyle st;
        if (s == "icons")      { st = Qt::ToolButtonIconOnly; }
        else if (s == "text")  { st = Qt::ToolButtonTextOnly; }
        else if (s == "both")  { st = Qt::ToolButtonTextBesideIcon; }
        else if (s == "under") { st = Qt::ToolButtonTextUnderIcon; }
        else {
            say(err, err_size,
                "`toolbar_shows` is \"icons\", \"text\", \"both\" or \"under\"");
            return 0;
        }
        if (t) { t->setToolButtonStyle(st); } else { m->setToolButtonStyle(st); }
        return 1;
    }
    if (strcmp(word, "emphasis") == 0) {
        if (!w) { say_no_word(err, err_size, o, word, ""); return 0; }
        QString s = v.toString();
        if (s != "none" && s != "outline" && s != "strong") {
            say(err, err_size,
                "`emphasis` is \"none\", \"outline\" or \"strong\"");
            return 0;
        }
        apply_emphasis(w, s);
        return 1;
    }
    if (strcmp(word, "colors") == 0) {
        say(err, err_size, "`colors` is read only: it says what a part is "
                           "drawn in; ui.theme sets it");
        return 0;
    }
    if (strcmp(word, "fixed_width") == 0) {
        say(err, err_size, "`fixed_width` is read only: it says whether the "
                           "font a part is drawn in has one width");
        return 0;
    }
    if (strcmp(word, "direction") == 0) {
        say(err, err_size, "`direction` is read only: a separator's comes "
                           "from where it sits");
        return 0;
    }
    if (strcmp(word, "text") == 0) {
        if (QComboBox *box = qobject_cast<QComboBox *>(o)) {
            if (box->isEditable()) {
                return combo_put(box, v.toString());
            }
            int at = box->findText(v.toString());
            if (at < 0) {
                say(err, err_size,
                    QByteArray("that `choice` has no `") +
                        v.toString().toUtf8() + "` -- fill its list with "
                        "ui.options first");
                return 0;
            }
            box->setCurrentIndex(at);
            return 1;
        }
    }
    return -1;
}

/* SET A WORD ON A PART: the one door every declaration option and `ui.set`
 * go through. */
static int set_word(QObject *o, const char *word, const QVariant &v, char *err,
                    size_t err_size) {
    if (!o) {
        say(err, err_size, "there is no part to set that on");
        return 0;
    }
    int done = set_converted(o, word, v, err, err_size);
    if (done >= 0) {
        return done;
    }
    QByteArray qt = qt_name_of(ui_property_names, o, word);
    if (qt.isEmpty() || o->metaObject()->indexOfProperty(qt.constData()) < 0) {
        say_no_word(err, err_size, o, word, "");
        return 0;
    }
    int ok = set_qt_property(o, qt.constData(), v, err, err_size);
    if (!ok && err && strstr(err, "would not take")) {
        say(err, err_size,
            a_word(o) + " would not take that value "
            "for `" + word + "`");
    }
    return ok;
}

/* THE THING AN OPTION IS SET ON: the widget where there is one, the QObject
 * where there is not. A menu `item` is a QAction, so `shortcut:`, `enabled:`
 * and `checkable:` reach it through exactly the same by-name door every widget
 * property goes through -- which is the whole saving of that design, since a
 * QAction's properties were never anticipated anywhere. */
static QObject *settable(GbQtNode *n) {
    if (!n) {
        return nullptr;
    }
    return n->widget ? (QObject *)n->widget : n->object;
}

extern "C" int gb_qt_set_text(void *widget, const char *prop,
                              const char *value, char *err, size_t err_size) {
    if (strcmp(prop, "radios") == 0) {
        GbQtNode *n = (GbQtNode *)widget;
        GbQtRadioChoice *r = n ? dynamic_cast<GbQtRadioChoice *>(n->widget) : nullptr;
        if (!r) {
            say(err, err_size, "`radios` belongs to a choice drawn as radios");
            return 0;
        }
        r->setDown(strcmp(value, "down") == 0);
        return 1;
    }
    return set_word(settable((GbQtNode *)widget), prop,
                    QVariant(QString::fromUtf8(value)), err, err_size);
}

extern "C" int gb_qt_set_number(void *widget, const char *prop, double value,
                                char *err, size_t err_size) {
    return set_word(settable((GbQtNode *)widget), prop, QVariant(value), err,
                    err_size);
}

extern "C" int gb_qt_set_bool(void *widget, const char *prop, int value,
                              char *err, size_t err_size) {
    if (strcmp(prop, "edits") == 0) {
        GbQtNode *n = (GbQtNode *)widget;
        QPlainTextEdit *ed = n ? qobject_cast<QPlainTextEdit *>(n->widget) : nullptr;
        if (!ed) {
            say(err, err_size, "`edits` belongs to a source or a memo");
            return 0;
        }
        if (value && !ed->findChild<QObject *>(QStringLiteral("gb_edit_log"), Qt::FindDirectChildrenOnly)) {
            GbQtEditLog *log = new GbQtEditLog(ed);
            log->setObjectName(QStringLiteral("gb_edit_log"));
        }
        return 1;
    }
    return set_word(settable((GbQtNode *)widget), prop, QVariant(value != 0),
                    err, err_size);
}

extern "C" int gb_qt_layout_number(void *container, const char *prop,
                                   long value, char *err, size_t err_size) {
    GbQtNode *n = (GbQtNode *)container;
    if (!n || !n->layout) {
        say(err, err_size,
            QByteArray("`") + prop + "` belongs to a layout, and that is not one");
        return 0;
    }
    if (strcmp(prop, "margin") == 0) {
        n->layout->setContentsMargins((int)value, (int)value, (int)value,
                                      (int)value);
        return 1;
    }
    if (strcmp(prop, "spacing") == 0) {
        n->layout->setSpacing((int)value);
        return 1;
    }
    say(err, err_size, QByteArray("no layout setting is named `") + prop + "`");
    return 0;
}

extern "C" int gb_qt_grow(void *widget, long weight, char *err,
                          size_t err_size) {
    GbQtNode *n = (GbQtNode *)widget;
    if (!n || !n->widget) {
        say(err, err_size, "there is nothing for `grow` to apply to");
        return 0;
    }
    /* A STRETCH FACTOR IS HELD BY THE PARENT LAYOUT, not by the widget, which
     * is why this cannot go through the property door. */
    QWidget *parent = n->widget->parentWidget();
    QBoxLayout *box = parent ? qobject_cast<QBoxLayout *>(parent->layout())
                             : nullptr;
    if (!box) {
        say(err, err_size,
            "`grow` needs a `row` or a `column` around it");
        return 0;
    }
    int at = box->indexOf(n->widget);
    if (at < 0) {
        say(err, err_size, "`grow` could not find that part in its layout");
        return 0;
    }
    box->setStretch(at, (int)weight);
    return 1;
}

/* A SIGNAL BY NAME, through one generic relay. The signal is looked up in the
 * widget's own QMetaObject by NAME rather than by full signature, because
 * `clicked` on a QPushButton is really `clicked(bool)` with a default -- so a
 * signature-exact lookup for `clicked()` finds nothing, which is a wrong
 * answer about a real signal. A name that is not a signal at all is still
 * refused, naming the class. */
extern "C" int gb_qt_span(void *widget, long across, long down, char *err,
                          size_t err_size) {
    GbQtNode *n = (GbQtNode *)widget;
    if (!n || !n->widget) {
        say(err, err_size, "there is nothing there to span");
        return 0;
    }
    QGridLayout *g = qobject_cast<QGridLayout *>(n->layout);
    if (!g || n->grid_row < 0) {
        say(err, err_size,
            "`across:` and `down:` only mean something inside `cells`");
        return 0;
    }
    if (across < 1 || down < 1) {
        say(err, err_size, "a span covers at least one cell");
        return 0;
    }
    /* RE-ADDED AT THE POSITION IT ALREADY HAS. QGridLayout has no way to
     * change an existing item's span, so the widget is removed and put back
     * with one -- which is safe because nothing else has been added to those
     * cells yet: options are applied immediately after the part is built. */
    g->removeWidget(n->widget);
    g->addWidget(n->widget, n->grid_row, n->grid_col, (int)down, (int)across);
    return 1;
}

extern "C" int gb_qt_cell_of(void *window, const char *name, int *row,
                             int *col, int *across, int *down) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        return 0;
    }
    /* ASKED OF THE LAYOUT THE WIDGET IS ACTUALLY IN, found by walking up from
     * the widget rather than from our own record of where we put it -- which
     * is what makes this an oracle: a position we remembered would agree with
     * a placement that was wrong. */
    QWidget *host = w->parentWidget();
    QGridLayout *g = host ? qobject_cast<QGridLayout *>(host->layout())
                          : nullptr;
    if (!g) {
        return 0;
    }
    for (int i = 0; i < g->count(); i++) {
        if (g->itemAt(i)->widget() != w) {
            continue;
        }
        int r = 0, c = 0, rs = 0, cs = 0;
        g->getItemPosition(i, &r, &c, &rs, &cs);
        *row = r;
        *col = c;
        *down = rs;
        *across = cs;
        return 1;
    }
    return 0;
}

/* Returned to the C side as malloc'd text, the convention every other reader
 * here follows. */
static char *dup_utf8(const QString &text) {
    QByteArray bytes = text.toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

extern "C" int gb_qt_pane_of(void *window, const char *name, char **kind,
                             char **direction, int *panes, int *index,
                             int *resizable) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        return 0;
    }
    /* WALK UP FROM THE WIDGET, not from any record of where we put it -- which
     * is what makes this an oracle rather than an echo. A pane may be a
     * container, so the thing the splitter holds is an ANCESTOR of the named
     * part rather than the part itself: the walk keeps the last widget it came
     * through, and that one is the pane. */
    QWidget *child = w;
    for (QWidget *up = w->parentWidget(); up; up = up->parentWidget()) {
        if (QSplitter *sp = qobject_cast<QSplitter *>(up)) {
            if (kind) { *kind = dup_utf8(QStringLiteral("split")); }
            if (direction) {
                *direction = dup_utf8(sp->orientation() == Qt::Vertical
                                          ? QStringLiteral("down")
                                          : QStringLiteral("across"));
            }
            if (panes) { *panes = sp->count(); }
            if (index) { *index = sp->indexOf(child); }
            if (resizable) { *resizable = 0; }
            return 1;
        }
        if (QScrollArea *sc = qobject_cast<QScrollArea *>(up)) {
            if (kind) { *kind = dup_utf8(QStringLiteral("scroll")); }
            if (direction) { *direction = nullptr; }
            if (panes) { *panes = 0; }
            if (index) { *index = -1; }
            if (resizable) { *resizable = sc->widgetResizable() ? 1 : 0; }
            return 1;
        }
        child = up;
    }
    return 0;
}

extern "C" int gb_qt_connect(void *window, const char *target,
                             const char *signal, const char *handler,
                             char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to connect that to");
        return 0;
    }
    QObject *w = root->parts.value(QString::fromUtf8(target), nullptr);
    if (!w) {
        /* UNREACHABLE FROM A DECLARATION and kept anyway: the load-time pass
         * already refuses `on cancel.clicked` with no `cancel` (§0.2), so
         * arriving here means the record and the build disagree. */
        say(err, err_size,
            QByteArray("this window has no `") + target + "` to connect to");
        return 0;
    }
    const char *word = signal;
    /* AN ASKING TABLE'S `chosen` (Studio's data view, 2026-12-01): a
     * QTableView, which has no itemSelectionChanged of its own, so the map
     * below found nothing and `on data.chosen` was refused -- the one table
     * Studio's million-row view is. Its selection model says it: a row's
     * move by selectionChanged, a move along the row by currentChanged. */
    if (strcmp(word, "chosen") == 0 && qobject_cast<QTableView *>(w) &&
        !qobject_cast<QTableWidget *>(w)) {
        QTableView *view = qobject_cast<QTableView *>(w);
        QItemSelectionModel *sel = view->selectionModel();
        if (!sel) {
            say(err, err_size, QByteArray("`") + target + "` has no selection to choose from");
            return 0;
        }
        QByteArray h(handler);
        QObject::connect(sel, &QItemSelectionModel::selectionChanged, view,
                         [h](const QItemSelection &, const QItemSelection &) {
            if (g_invoke) {
                invoke_handler(h.constData());
            }
        });
        QObject::connect(sel, &QItemSelectionModel::currentChanged, view,
                         [h](const QModelIndex &now, const QModelIndex &was) {
            if (g_invoke && now.isValid() && was.isValid() && now.row() == was.row() &&
                now.column() != was.column()) {
                invoke_handler(h.constData());
            }
        });
        return 1;
    }
    QByteArray qtsignal = qt_name_of(ui_event_names, w, word);
    if (qtsignal.isEmpty()) {
        say_no_word(err, err_size, w, word, " event");
        return 0;
    }
    signal = qtsignal.constData();
    /* `closed` IS AN EVENT, NOT A SIGNAL, and that is a fact about Qt rather
     * than a choice here: a QWidget emits nothing when it closes, it RECEIVES
     * a QCloseEvent -- so the by-name signal route below has nothing to find
     * and would refuse `on app.closed` with "a QWidget emits no `closed`
     * signal", which is true and useless. It is answered here instead, and
     * only for the window itself: a `button` has no close worth reporting, so
     * `on save.closed` falls through and gets that refusal, correctly. */
    if (w == (QObject *)root->widget && strcmp(signal, "closed") == 0) {
        root->closed_handler = QByteArray(handler);
        return 1;
    }
    /* `wheel` IS AN EVENT TOO, the second after `closed`, and for the same
     * reason: a QWidget has no wheel SIGNAL, it receives a QWheelEvent -- so
     * the by-name route below would refuse `on code.wheel` with "a
     * QPlainTextEdit emits no `wheel` signal", true and useless.
     *
     * THE FILTER GOES ON THE VIEWPORT where there is one, because that is
     * where the event is delivered and an event filter sees only what reaches
     * the object it sits on -- one installed on the QPlainTextEdit itself
     * would never fire, which is the measurement `gb_qt_right_click` already
     * rests on, load-bearing here for a second reason. */
    if (strcmp(signal, "wheel") == 0) {
        QWidget *ww = qobject_cast<QWidget *>(w);
        if (!ww) {
            say(err, err_size,
                QByteArray("`") + target + "` is " +
                    a_word(w) +
                    ", which has no wheel");
            return 0;
        }
        GbQtWheeler *turner = new GbQtWheeler();
        turner->handler = QByteArray(handler);
        QWidget *on = mouse_target(ww);
        turner->setParent(on);
        on->installEventFilter(turner);
        return 1;
    }
    /* `gutter` IS AN EVENT, the third after `closed` and `wheel`, and it is
     * here for the same reason: the gutter is a plain child QWidget that emits
     * nothing, so the by-name route would refuse `on code.gutter` with "a
     * QPlainTextEdit emits no `gutter` signal".
     *
     * THE FILTER GOES ON THE GUTTER ITSELF, which is the whole point -- a
     * press inside the text area is an ordinary caret move and must stay one,
     * so the reach of this is the margin and nothing wider. The gutter is
     * found through the editor's own accessor rather than `findChild`, which
     * could not work: with no Q_OBJECT its metaobject is QWidget's, so a
     * search by type would match any child widget. */
    /* `link` (§0.38 B4): a link pressed in a `markdown` part, which never
     * navigates. The target is held while the handler runs (`ui.link()`). */
    if (strcmp(signal, "link") == 0) {
        QTextBrowser *tb = qobject_cast<QTextBrowser *>(w);
        if (!tb) {
            say(err, err_size,
                QByteArray("`") + target + "` is not a `markdown` part, so it "
                "has no links to press");
            return 0;
        }
        QByteArray h(handler);
        QObject::connect(tb, &QTextBrowser::anchorClicked, tb, [h](const QUrl &u) {
            if (!g_invoke) {
                return;
            }
            bool was = g_link_live;
            QString prev = g_link_target;
            g_link_live = true;
            g_link_target = u.toString();
            invoke_handler(h.constData());
            g_link_live = was;
            g_link_target = prev;
        });
        return 1;
    }

    /* `block` (§0.38 A): a click on a block, its collapse control or a link
     * in it. The editor holds the handler; the blocks call it. */
    if (strcmp(signal, "block") == 0) {
        GbQtSourceEdit *se = dynamic_cast<GbQtSourceEdit *>(w);
        if (!se) {
            say(err, err_size,
                QByteArray("`") + target + "` is not a `source`, so it has no "
                "blocks to click");
            return 0;
        }
        se->m_blockHandler = QByteArray(handler);
        return 1;
    }
    if (strcmp(signal, "hover") == 0) {
        QPlainTextEdit *pe = qobject_cast<QPlainTextEdit *>(w);
        if (!pe) {
            say(err, err_size,
                QByteArray("`") + target + "` is not a `source` or a `memo`, so it has no "
                "text to rest the pointer on");
            return 0;
        }
        GbQtHoverer *h = new GbQtHoverer();
        h->handler = QByteArray(handler);
        h->edit = pe;
        h->setParent(pe->viewport());
        pe->viewport()->installEventFilter(h);
        pe->viewport()->setProperty("_gb_hover", true);
        return 1;
    }
    if (strcmp(signal, "gutter") == 0) {
        GbQtSourceEdit *se = dynamic_cast<GbQtSourceEdit *>(w);
        if (!se || !se->gutterWidget()) {
            say(err, err_size,
                QByteArray("`") + target + "` has no margin to click; a "
                "`gutter` handler needs `source " + target +
                "( line_numbers: true )` or `( marks: true )`");
            return 0;
        }
        GbQtGutterClicker *gc = new GbQtGutterClicker();
        gc->handler = QByteArray(handler);
        gc->edit = se;
        gc->setParent(se->gutterWidget());
        se->gutterWidget()->installEventFilter(gc);
        return 1;
    }
    const QMetaObject *mo = w->metaObject();
    int si = -1;
    for (int i = 0; i < mo->methodCount(); i++) {
        QMetaMethod m = mo->method(i);
        if (m.methodType() == QMetaMethod::Signal &&
            m.name() == QByteArray(signal)) {
            si = i;
            break;
        }
    }
    if (si < 0) {
        say_no_word(err, err_size, w, word, " event");
        return 0;
    }
    /* DECLARING THE HANDLER IS WHAT ASKS FOR A CUSTOM CONTEXT MENU. Measured,
     * every widget kind starts at `DefaultContextMenu`, and under that policy
     * `customContextMenuRequested` IS NEVER EMITTED -- so a handler written
     * for it without a second line setting the policy is a handler connected
     * to a signal nothing emits, which raises nothing and looks exactly like a
     * right-click that did not happen. That is the silent class this backend
     * is tested against, arriving from a Qt default.
     *
     * SET HERE AND NOT ASKED FOR IN THE DECLARATION'S OPTIONS, because the
     * author has already said what they want by naming the handler, and a
     * vocabulary where the request takes two lines is one where it gets
     * written as one. The cost is stated rather than hidden: this REPLACES the
     * menu Qt would have put up itself, so a `memo` or `field` with a context
     * handler loses its own cut/copy/paste -- which is why the policy is
     * touched only where a handler exists, and a part with none keeps Qt's. */
    if (strcmp(signal, "customContextMenuRequested") == 0) {
        if (QWidget *cw = qobject_cast<QWidget *>(w)) {
            cw->setContextMenuPolicy(Qt::CustomContextMenu);
        }
    }
    /* A LINE EDIT IS CHANGED WHEN ITS TEXT MOVES. With an input mask (§3 #11)
     * Qt says textChanged for a key it refused and for a separator typed over
     * its own, the text the same before and after; the terminal says nothing
     * then, and neither does this. */
    if (strcmp(word, "changed") == 0) {
        if (QLineEdit *le = qobject_cast<QLineEdit *>(w)) {
            QByteArray h(handler);
            /* kept per handler: two handlers on one field each say it */
            auto said = std::make_shared<QString>(le->text());
            QObject::connect(le, &QLineEdit::textChanged, le, [h, said](const QString &now) {
                if (now == *said) {
                    return;
                }
                *said = now;
                if (g_invoke) {
                    invoke_handler(h.constData());
                }
            });
            return 1;
        }
    }
    /* AN EDITABLE CHOICE IS CHANGED BY TYPING TOO (§3 #8), which moves no
     * index: its text is what it holds, so `changed` follows the text. */
    if (strcmp(word, "changed") == 0) {
        if (QComboBox *cb = qobject_cast<QComboBox *>(w)) {
            if (cb->isEditable()) {
                QByteArray h(handler);
                QObject::connect(cb, &QComboBox::currentTextChanged, cb, [h](const QString &) {
                    if (g_invoke) {
                        invoke_handler(h.constData());
                    }
                });
                return 1;
            }
        }
    }
    /* THE CURRENT CELL MOVING ALONG ITS ROW is a `chosen` too (Studio's data
     * view, 2026-12-01: "deep down in the rows, I cannot easily tell what
     * column my cursor is on"): a table selects whole rows, so a move to
     * another column of the same row changes no selection and the signal
     * below never says it. A row's own move still comes by that signal. */
    if (strcmp(word, "chosen") == 0) {
        if (QAbstractItemView *view = qobject_cast<QAbstractItemView *>(w)) {
            if (QItemSelectionModel *sel = view->selectionModel()) {
                QByteArray h(handler);
                QObject::connect(sel, &QItemSelectionModel::currentChanged, view,
                                 [h](const QModelIndex &now, const QModelIndex &was) {
                    if (g_invoke && now.isValid() && was.isValid() && now.row() == was.row() &&
                        now.column() != was.column()) {
                        invoke_handler(h.constData());
                    }
                });
            }
        }
    }
    GbQtRelay *relay = new GbQtRelay();
    relay->setParent(w);
    relay->handler = QByteArray(handler);
    /* WHICH SLOT, decided by the SIGNAL'S OWN PARAMETER TYPE (§0.33). A
     * handler takes no arguments, so `fire()` has always thrown the signal's
     * arguments away -- which is right for `clicked()` and loses the answer
     * for the two signals that carry WHICH THING THEY ARE ABOUT:
     * `customContextMenuRequested(QPoint)` and `tabCloseRequested(int)`.
     *
     * AN EXACT TYPE MATCH OR NOTHING. QMetaObject::connect by index does NOT
     * check argument types -- it passes a void* the slot reinterprets -- so
     * `clicked(bool)` reaching `fireIndex(int)` would read four bytes out of
     * one, which is why this tests the type name rather than the count. */
    const char *slot = "fire()";
    QMetaMethod sm = mo->method(si);
    if (sm.parameterCount() == 1) {
        QByteArray pt = sm.parameterTypeName(0);
        if (pt == "QPoint") {
            slot = "fireAt(QPoint)";
        } else if (pt == "int") {
            slot = "fireIndex(int)";
        }
    }
    int ri = relay->metaObject()->indexOfSlot(slot);
    if (ri < 0 || !QMetaObject::connect(w, si, relay, ri)) {
        say(err, err_size,
            QByteArray("Qt would not connect `") + target + "." + word + "`");
        return 0;
    }
    return 1;
}

extern "C" int gb_qt_invoke(void *window, const char *target,
                            const char *method, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *w = root ? root->parts.value(QString::fromUtf8(target), nullptr)
                      : nullptr;
    if (!w) {
        say(err, err_size,
            QByteArray("this window has no `") + target + "`");
        return 0;
    }
    const QMetaObject *mo = w->metaObject();
    const char *word = method;
    QByteArray qtmethod = qt_name_of(ui_method_names, w, word);
    if (qtmethod.isEmpty()) {
        say_no_word(err, err_size, w, word, " to invoke");
        return 0;
    }
    method = qtmethod.constData();
    /* BY NAME, not by signature, for the reason gb_qt_connect gives: a Qt
     * method commonly carries defaulted arguments, so a signature-exact
     * lookup answers "no such method" about a method that is there. Only the
     * no-argument form is invoked, which is what a declaration can express. */
    for (int i = 0; i < mo->methodCount(); i++) {
        QMetaMethod m = mo->method(i);
        if (m.name() != QByteArray(method)) {
            continue;
        }
        if (m.methodType() != QMetaMethod::Method &&
            m.methodType() != QMetaMethod::Slot) {
            continue;
        }
        if (m.parameterCount() != 0) {
            continue;
        }
        if (m.invoke(w, Qt::DirectConnection)) {
            return 1;
        }
        say(err, err_size,
            QByteArray("Qt would not invoke `") + target + "." + word + "`");
        return 0;
    }
    say_no_word(err, err_size, w, word, " to invoke");
    return 0;
}

/* NULL MEANS TWO THINGS HERE AND TODAY THAT IS SAFE -- a note for whoever adds
 * the next widget kind. The caller turns NULL into "this window has no part
 * named X", which is true for an absent part and would be FALSE for a part
 * that is there and carries no readable property. It cannot happen yet because
 * every one of the three leaf words maps to a widget with `text` or `checked`.
 * A widget without either needs the two answers separated, or the message
 * becomes a lie about a part the author can see on the screen -- the
 * reports-the-wrong-cause class. */
extern "C" char *gb_qt_read(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        return nullptr;
    }
    QObject *w = root->parts.value(QString::fromUtf8(name), nullptr);
    if (!w) {
        return nullptr;
    }
    QVariant v;
    if (QDoubleSpinBox *sb = qobject_cast<QDoubleSpinBox *>(w)) {
        v = step_text(sb->decimals(), sb->value());
    } else if (GbQtSlider *sl = dynamic_cast<GbQtSlider *>(w)) {
        v = step_text(sl->decimals, sl->number());
    } else if (QProgressBar *b = qobject_cast<QProgressBar *>(w)) {
        /* how far, as gBASIC writes a number; nothing while busy */
        v = b->maximum() > 0 ? QString::number(b->value()) : QString();
    } else if (GbQtPicture *pic = dynamic_cast<GbQtPicture *>(w)) {
        v = pic->file;   /* what it shows, as it was named */
    } else if (QCalendarWidget *cal = qobject_cast<QCalendarWidget *>(w)) {
        v = cal->selectedDate().toString(QStringLiteral("yyyy-MM-dd"));
    } else if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w)) {
        v = date_text_of(de);
    } else if (qobject_cast<QLineEdit *>(w)) {
        v = w->property("text");
    } else if (qobject_cast<QCheckBox *>(w)) {
        v = w->property("checked");
    } else if (qobject_cast<QComboBox *>(w)) {
        /* THE CHOSEN TEXT, which is what a program asked "which one?" wants.
         * A QComboBox has no `text` property either, so the fallthrough would
         * have reported a real `choice` as an absent part -- the same defect a
         * `memo` had, one widget along. The INDEX is reachable through the
         * by-name route as `currentIndex`. */
        v = w->property("currentText");
    } else if (QTextBrowser *tb = qobject_cast<QTextBrowser *>(w)) {
        v = markdown_held(tb);   /* a `markdown` part: what was written */
    } else if (qobject_cast<QPlainTextEdit *>(w)) {
        /* A QPlainTextEdit HAS NO `text` PROPERTY -- it is `plainText` -- and
         * the fallthrough below would have answered an INVALID QVariant,
         * which this function reports as an absent part. So `ui.read` on a
         * perfectly real `memo` would have said the window has no such thing.
         * Named here rather than left to the fallthrough for that reason. */
        v = w->property("plainText");
    } else {
        v = w->property("text");
    }
    if (!v.isValid()) {
        return nullptr;
    }
    QByteArray bytes = v.toString().toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

extern "C" int gb_qt_write(void *window, const char *name, const char *text,
                           char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *w = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!w) {
        say(err, err_size,
            QByteArray("this window has no `") + name + "`");
        return 0;
    }
    if (QDateTimeEdit *de = qobject_cast<QDateTimeEdit *>(w)) {
        return date_text_set(de, name, text, err, err_size);
    }
    if (QTextBrowser *tb = qobject_cast<QTextBrowser *>(w)) {
        /* `write`, the verb every other text part takes: it was refused as
           "has no `text` option", the option `set` takes */
        markdown_put(tb, QString::fromUtf8(text));
        return 1;
    }
    if (qobject_cast<QDoubleSpinBox *>(w) || dynamic_cast<GbQtSlider *>(w)) {
        /* a number, held within min and max (a slider's on its places);
           nothing, as a form shows it, leaves the number shown, as a
           calendar's date */
        if (!*text) {
            return 1;
        }
        char *end = nullptr;
        double v = strtod(text, &end);
        while (end && *end == ' ') {
            end++;
        }
        if (!*text || !end || *end || !std::isfinite(v)) {
            say(err, err_size, QByteArray("`") + name + "` takes a number, not `" + text + "`");
            return 0;
        }
        if (QDoubleSpinBox *sb = qobject_cast<QDoubleSpinBox *>(w)) {
            sb->setValue(v);
        } else {
            dynamic_cast<GbQtSlider *>(w)->put(v);
        }
        return 1;
    }
    if (QProgressBar *b = qobject_cast<QProgressBar *>(w)) {
        /* a number of steps done: a fraction dropped towards zero, and
           below 0 or past `max` the bar's end, as a count that overshoots
           is shown full (Qt's setValue would ignore it); while busy there
           is nothing to move */
        char *end = nullptr;
        double v = strtod(text, &end);
        while (end && *end == ' ') {
            end++;
        }
        if (!*text || !end || *end || !std::isfinite(v)) {
            say(err, err_size, QByteArray("`") + name + "` takes a number of steps done, not `" + text + "`");
            return 0;
        }
        v = std::trunc(v);
        b->setValue(v < 0 ? 0 : v > b->maximum() ? b->maximum() : (int)v);
        return 1;
    }
    if (QCalendarWidget *cal = qobject_cast<QCalendarWidget *>(w)) {
        /* a date, as gBASIC writes one; "" leaves today's, a calendar
           always showing one */
        QString t = QString::fromUtf8(text).trimmed();
        if (t.isEmpty()) {
            return 1;
        }
        QDate d = QDate::fromString(t, QStringLiteral("yyyy-MM-dd"));
        if (!d.isValid() || t.size() != 10) {
            say(err, err_size, QByteArray("`") + name + "` takes a date, written 2026-12-01, not `" + text + "`");
            return 0;
        }
        cal->setSelectedDate(d);
        return 1;
    }
    if (qobject_cast<QCheckBox *>(w)) {
        QString s = QString::fromUtf8(text);
        return set_qt_property(w, "checked",
                            QVariant(s == "true" || s == "1"), err, err_size);
    }
    if (GbQtPicture *pic = dynamic_cast<GbQtPicture *>(w)) {
        return picture_put(pic, false, QString::fromUtf8(text), err, err_size);   /* a file */
    }
    if (QComboBox *box = qobject_cast<QComboBox *>(w)) {
        if (box->isEditable()) {
            return combo_put(box, QString::fromUtf8(text));
        }
        /* CHOOSE AN EXISTING ITEM BY ITS TEXT, and REFUSE one that is not
         * there. `setCurrentText` on an uneditable box silently does NOTHING
         * in Qt, so a program setting a value that is not in the list would
         * read back the old one and nothing would say so -- a plausible wrong
         * answer, which is this backend's whole failure class. */
        int at = box->findText(QString::fromUtf8(text));
        if (at < 0) {
            say(err, err_size,
                QByteArray("`") + name + "` has no choice `" + text +
                "` -- fill its list with ui.options first");
            return 0;
        }
        box->setCurrentIndex(at);
        return 1;
    }
    if (qobject_cast<QPlainTextEdit *>(w)) {
        /* THE WRITE HALF OF THE SAME FACT. `set_qt_property(w, "text", ...)` is
         * refused by the QMetaObject door, so a `ui.write` to a memo would
         * have reported an unknown property for the one thing a memo is for. */
        return set_qt_property(w, "plainText",
                            QVariant(QString::fromUtf8(text)), err, err_size);
    }
    return set_qt_property(w, "text", QVariant(QString::fromUtf8(text)), err,
                        err_size);
}

/* THE PART A NAME REFERS TO, for the run-time property doors. One helper so
 * the refusal for an absent part is one sentence rather than three. */
static QObject *part_named(void *window, const char *name, char *err,
                           size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("this window has no `") + name + "`");
    }
    return o;
}

extern "C" int gb_qt_set_part_text(void *window, const char *name,
                                   const char *prop, const char *value,
                                   char *err, size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    return o ? set_word(o, prop, QVariant(QString::fromUtf8(value)), err,
                        err_size)
             : 0;
}

static QStringList text_list(const char *const *values, size_t count) {
    QStringList out;
    for (size_t i = 0; i < count; i++) {
        out.append(QString::fromUtf8(values[i]));
    }
    return out;
}

extern "C" int gb_qt_set_text_list(void *widget, const char *prop,
                                   const char *const *values, size_t count,
                                   char *err, size_t err_size) {
    return set_word(settable((GbQtNode *)widget), prop,
                    QVariant(text_list(values, count)), err, err_size);
}

extern "C" int gb_qt_set_part_text_list(void *window, const char *name,
                                        const char *prop,
                                        const char *const *values, size_t count,
                                        char *err, size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    return o ? set_word(o, prop, QVariant(text_list(values, count)), err,
                        err_size)
             : 0;
}

/* EVERY SHORTCUT A PART ANSWERS TO, joined by newlines (no key sequence can
 * contain one), malloc'd for the caller. The `shortcut` property reports
 * only the FIRST of an item's shortcuts, measured, so a program asserting
 * that both Ctrl++ and Ctrl+= are bound needs this. */
extern "C" char *gb_qt_shortcuts(void *window, const char *name, char *err,
                                 size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    if (!o) {
        return nullptr;
    }
    QList<QKeySequence> seqs;
    if (QAction *a = qobject_cast<QAction *>(o)) {
        seqs = a->shortcuts();
    } else if (o->metaObject()->indexOfProperty("shortcut") >= 0) {
        QKeySequence k = o->property("shortcut").value<QKeySequence>();
        if (!k.isEmpty()) {
            seqs.append(k);
        }
    } else {
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` is " +
                a_word(o) +
                ", which has no shortcut");
        return nullptr;
    }
    QStringList texts;
    for (const QKeySequence &k : seqs) {
        texts.append(k.toString(QKeySequence::PortableText));
    }
    return strdup(texts.join(QChar('\n')).toUtf8().constData());
}

/* PRESS A KEY, as `ui.right_click` and `ui.scroll` do for the mouse (asked
 * for by gBASIC Studio, whose every accelerator was untestable). A real
 * QKeyEvent pair sent to the part, with the part focused and its window
 * active, so Qt's shortcut map sees it -- measured: in Qt 6 a sendEvent'd
 * KeyPress reaches the map, triggers a QAction's shortcut and inserts
 * nothing, with no Qt Test dependency.
 *
 * THE LIMIT, stated: this is the key Qt DELIVERS, not the physical keys. On a
 * real US keyboard Ctrl+Shift+= reaches a "Ctrl++" shortcut because the
 * platform key mapper also offers the combination without Shift; a
 * synthesized event has no layout behind it, so "Ctrl++" tests that route
 * and "Ctrl+Shift+=" does not reproduce it.
 *
 * ONE COMBINATION, because a chord is two presses and two calls say so. */
extern "C" int gb_qt_key(void *window, const char *name, const char *keys,
                         int *handled, char *err, size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    if (!o) {
        return 0;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` is " +
                a_word(o) +
                ", which cannot take a key press -- press the key on a widget "
                "and its shortcut reaches the item");
        return 0;
    }
    QString text = QString::fromUtf8(keys ? keys : "");
    QKeySequence k;
    if (!parse_shortcut(text, &k, err, err_size)) {
        return 0;
    }
    if (k.count() != 1) {
        say(err, err_size,
            k.isEmpty() ? QByteArray("ui.key needs a key to press")
                        : QByteArray("`") + text.toUtf8() +
                              "` is a chord of several presses; send each "
                              "with its own ui.key");
        return 0;
    }
    Qt::Key key = k[0].key();
    Qt::KeyboardModifiers mods = k[0].keyboardModifiers();
    QString typed;
    if (!(mods & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
        key >= 0x20 && key < 0x7f) {
        QChar c((ushort)key);
        typed = (mods & Qt::ShiftModifier) ? QString(c) : QString(c.toLower());
    }
    /* THE WINDOW MUST BE ACTIVE, or a window-wide shortcut matches nothing,
     * and activation is ASYNCHRONOUS: measured, activateWindow() leaves
     * isActiveWindow() false until window-system events are processed. That
     * processing would also fire timers, including the pump that runs
     * gBASIC's own sources, re-entering the interpreter in the middle of this
     * call. QApplication::setActiveWindow makes the window active
     * synchronously and processes nothing. It is deprecated since Qt 6.5 and
     * still present in 6.10; if a later Qt removes it, this is the line. */
    w->window()->activateWindow();
    if (!w->window()->isActiveWindow()) {
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QApplication::setActiveWindow(w->window());
        QT_WARNING_POP
    }
    w->setFocus(Qt::OtherFocusReason);
    /* A CALENDAR'S KEYS ARE ITS MONTH VIEW'S, its focus proxy: sent to the
       QCalendarWidget itself, an arrow moved nothing */
    if (qobject_cast<QCalendarWidget *>(w) && w->focusProxy()) {
        w = w->focusProxy();
    }
    QPointer<QWidget> guard(w);
    QKeyEvent press(QEvent::KeyPress, key, mods, typed);
    QApplication::sendEvent(w, &press);
    bool took = press.isAccepted();
    /* A HANDLER RUN BY THE PRESS MAY HAVE RECONCILED THIS WIDGET AWAY
     * (§0.31), so the release goes only to a widget that still exists. */
    if (guard) {
        QKeyEvent release(QEvent::KeyRelease, key, mods, typed);
        QApplication::sendEvent(guard, &release);
    }
    if (handled) {
        *handled = took ? 1 : 0;
    }
    return 1;
}

extern "C" int gb_qt_set_part_number(void *window, const char *name,
                                     const char *prop, double value,
                                     char *err, size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    return o ? set_word(o, prop, QVariant(value), err, err_size) : 0;
}

/* SHOWING WHITESPACE (§0.36): a flag on the document's default text option,
 * which is not a property, so `ui.set`/`ui.read` reach it by this name. Read
 * back from the option itself, never from a stored flag. */
static const QTextOption::Flags WHITESPACE_FLAGS =
    QTextOption::ShowTabsAndSpaces | QTextOption::ShowLineAndParagraphSeparators;

static QPlainTextEdit *whitespace_editor(QObject *o, const char *name,
                                         char *err, size_t err_size) {
    QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o);
    if (!e) {
        say(err, err_size,
            QByteArray("`whitespace` is a setting of a `source` or a `memo`, "
                       "and `") + name + "` is neither");
    }
    return e;
}

static int set_whitespace(QObject *o, const char *name, bool on, char *err,
                          size_t err_size) {
    QPlainTextEdit *e = whitespace_editor(o, name, err, err_size);
    if (!e) {
        return 0;
    }
    QTextOption opt = e->document()->defaultTextOption();
    QTextOption::Flags f = opt.flags();
    opt.setFlags(on ? (f | WHITESPACE_FLAGS) : (f & ~WHITESPACE_FLAGS));
    e->document()->setDefaultTextOption(opt);
    return 1;
}

static int whitespace_of(QObject *o, const char *name, int *on, char *err,
                         size_t err_size) {
    QPlainTextEdit *e = whitespace_editor(o, name, err, err_size);
    if (!e) {
        return 0;
    }
    QTextOption::Flags f = e->document()->defaultTextOption().flags();
    *on = (f & WHITESPACE_FLAGS) == WHITESPACE_FLAGS;
    return 1;
}

extern "C" int gb_qt_set_part_bool(void *window, const char *name,
                                   const char *prop, int value, char *err,
                                   size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    if (o && strcmp(prop, "whitespace") == 0) {
        return set_whitespace(o, name, value != 0, err, err_size);
    }
    return o ? set_word(o, prop, QVariant(value != 0), err, err_size) : 0;
}

/* READ A PROPERTY BY NAME. The same QMetaObject door `set_property` goes
 * through, so a misspelling is refused HERE TOO -- which matters more than it
 * looks: the setters refuse an unknown name, and a reader that answered
 * `unknown` for one instead would let a typo'd probe report an absence rather
 * than a mistake, so the two halves of one route would disagree about what a
 * property name is.
 *
 * THE KIND COMES FROM THE QVariant, not from the caller. A bool answered as the
 * text "false" would be TRUE in gBASIC, every non-empty string being true, so
 * the one property most likely to be read in an `if` would read backwards. */
extern "C" int gb_qt_get(void *window, const char *name, const char *prop,
                         char *kind, double *num, char **text, char *err,
                         size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *w = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!w) {
        say(err, err_size, QByteArray("this window has no `") + name + "`");
        return 0;
    }
    if (GbQtSlider *sl = dynamic_cast<GbQtSlider *>(w)) {
        /* a slider's bounds and step as numbers, not its places; its max
           the last place it reaches */
        if (strcmp(prop, "min") == 0 || strcmp(prop, "max") == 0 || strcmp(prop, "step") == 0) {
            *kind = 'n';
            *num = prop[0] == 's' ? sl->vstep : prop[1] == 'i' ? sl->vmin
                 : step_round(sl->decimals, sl->vmin + (double)sl->places() * sl->vstep);
            return 1;
        }
    }
    if (strcmp(prop, "whitespace") == 0) {
        int on = 0;
        if (!whitespace_of(w, name, &on, err, err_size)) {
            return 0;
        }
        *kind = 'b';
        *num = on ? 1.0 : 0.0;
        return 1;
    }
    /* A RADIO CHOICE: which items are checked (one, or none before a pick,
       a line each) and which way they run */
    if (GbQtRadioChoice *rc = dynamic_cast<GbQtRadioChoice *>(w)) {
        if (strcmp(prop, "checked") == 0 || strcmp(prop, "direction") == 0) {
            QByteArray t = strcmp(prop, "checked") == 0
                         ? rc->checkedItems().join("\n").toUtf8()
                         : QByteArray(rc->isDown() ? "down" : "across");
            *kind = 't';
            *text = strdup(t.constData());
            return *text ? 1 : 0;
        }
    }
    /* THE CONVERTED WORDS, read back in the shape they are set in. */
    {
        QWidget *ww = qobject_cast<QWidget *>(w);
        auto yes = [&](bool b) { *kind = 'b'; *num = b ? 1.0 : 0.0; return 1; };
        auto says = [&](const QString &t) {
            *kind = 't';
            *text = strdup(t.toUtf8().constData());
            return *text ? 1 : 0;
        };
        if (strcmp(prop, "text") == 0) {
            if (QTextBrowser *tb = qobject_cast<QTextBrowser *>(w)) {
                return says(markdown_held(tb));
            }
        }
        /* WHERE A PART IS, from the window's own corner, on every backend
           (the terminal's reading): Qt's own `x` is from its parent, a box a
           program cannot name, so two backends answered two different
           things. A window's own x and y stay its place on the screen. */
        if ((strcmp(prop, "x") == 0 || strcmp(prop, "y") == 0) && ww && !ww->isWindow()) {
            QPoint at = ww->mapTo(ww->window(), QPoint(0, 0));
            *kind = 'n';
            *num = strcmp(prop, "x") == 0 ? at.x() : at.y();
            return 1;
        }
        if (strcmp(prop, "font_size") == 0 && ww) {
            *kind = 'n';
            *num = ww->font().pointSizeF();
            return 1;
        }
        if (strcmp(prop, "bold") == 0 && ww) {
            return yes(ww->font().bold());
        }
        /* WHETHER EVERY CHARACTER IS ONE WIDTH, asked of the font Qt
         * resolved -- not of the family asked for, which may be substituted. */
        if (strcmp(prop, "fixed_width") == 0 && ww) {
            return yes(QFontInfo(ww->font()).fixedPitch());
        }
        if (strcmp(prop, "wrap") == 0) {
            if (QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(w)) {
                return yes(e->lineWrapMode() != QPlainTextEdit::NoWrap);
            }
            if (QLabel *l = qobject_cast<QLabel *>(w)) {
                return yes(l->wordWrap());
            }
        }
        if (strcmp(prop, "secret") == 0) {
            if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) {
                return yes(e->echoMode() == QLineEdit::Password);
            }
        }
        if (strcmp(prop, "headings") == 0) {
            if (QTreeView *t = qobject_cast<QTreeView *>(w)) {
                return yes(!t->isHeaderHidden());
            }
            if (QTableView *t = qobject_cast<QTableView *>(w)) {
                return yes(!t->horizontalHeader()->isHidden());
            }
        }
        if (strcmp(prop, "read_only") == 0) {
            if (QAbstractItemView *t = qobject_cast<QAbstractItemView *>(w)) {
                return yes(t->editTriggers() == QAbstractItemView::NoEditTriggers);
            }
        }
        if (strcmp(prop, "file") == 0 || strcmp(prop, "svg") == 0) {
            if (GbQtPicture *pic = dynamic_cast<GbQtPicture *>(w)) {
                return says(strcmp(prop, "file") == 0 ? pic->file : pic->svg);
            }
        }
        if (strcmp(prop, "notice") == 0 && ww && ww->isWindow()) {
            QLabel *l = notice_of(ww);
            return says(l && l->isVisible() ? l->text() : QString());
        }
        if (strcmp(prop, "complete") == 0) {
            if (QLineEdit *e = qobject_cast<QLineEdit *>(w)) {
                return yes(e->hasAcceptableInput());
            }
        }
        if (strcmp(prop, "collapsed") == 0) {
            if (QGroupBox *box = qobject_cast<QGroupBox *>(w)) {
                return yes(box->isCheckable() && !box->isChecked());
            }
        }
        if (strcmp(prop, "multi") == 0) {
            if (QTableView *t = qobject_cast<QTableView *>(w)) {
                return yes(t->selectionMode() == QAbstractItemView::MultiSelection);
            }
        }
        if (strcmp(prop, "expanders") == 0) {
            if (QTreeView *t = qobject_cast<QTreeView *>(w)) {
                return yes(t->rootIsDecorated() && t->itemsExpandable());
            }
        }
        if (strcmp(prop, "tab_side") == 0) {
            if (QTabWidget *t = qobject_cast<QTabWidget *>(w)) {
                return says(QString::fromUtf8(tab_side_word(t->tabPosition())));
            }
        }
        if (strcmp(prop, "toolbar_shows") == 0) {
            if (QToolBar *t = qobject_cast<QToolBar *>(w)) {
                return says(QString::fromUtf8(
                    toolbar_shows_word(t->toolButtonStyle())));
            }
            if (QMainWindow *m = qobject_cast<QMainWindow *>(w)) {
                return says(QString::fromUtf8(
                    toolbar_shows_word(m->toolButtonStyle())));
            }
        }
        /* WHICH WAY A SEPARATOR OR A SPLIT RUNS, in the words a `split` is
         * declared with: a line across the window, or one down it. */
        if (strcmp(prop, "direction") == 0) {
            if (QSplitter *sp = qobject_cast<QSplitter *>(w)) {
                return says(sp->orientation() == Qt::Horizontal
                                ? QStringLiteral("across")
                                : QStringLiteral("down"));
            }
            QFrame *f = qobject_cast<QFrame *>(w);
            if (f && (f->frameShape() == QFrame::HLine ||
                      f->frameShape() == QFrame::VLine)) {
                return says(f->frameShape() == QFrame::HLine
                                ? QStringLiteral("across")
                                : QStringLiteral("down"));
            }
        }
        if (strcmp(prop, "emphasis") == 0 && ww) {
            QString how = ww->property("gb_emphasis").toString();
            return says(how.isEmpty() ? QStringLiteral("none") : how);
        }
        /* WHAT THE PART IS DRAWN IN, in the theme record's own field names,
         * as `name=#rrggbb;...` -- the front makes it a record. Read from the
         * palette Qt paints with, never from the theme that was asked for. */
        if (strcmp(prop, "colors") == 0 && ww) {
            QPalette p = ww->palette();
            QString t = "bg=" + p.color(QPalette::Window).name() +
                        ";base=" + p.color(QPalette::Base).name() +
                        ";ctl=" + p.color(QPalette::Button).name() +
                        ";fg=" + p.color(QPalette::Text).name() +
                        ";faint=" + p.color(QPalette::PlaceholderText).name() +
                        ";line=" + p.color(QPalette::Mid).name() +
                        ";sel=" + p.color(QPalette::Highlight).name() +
                        ";on_sel=" + p.color(QPalette::HighlightedText).name();
            *kind = 'c';
            *text = strdup(t.toUtf8().constData());
            return *text ? 1 : 0;
        }
        if (strcmp(prop, "font_size") == 0 || strcmp(prop, "bold") == 0 ||
            strcmp(prop, "wrap") == 0 || strcmp(prop, "secret") == 0 ||
            strcmp(prop, "headings") == 0 || strcmp(prop, "expanders") == 0 ||
            strcmp(prop, "tab_side") == 0 || strcmp(prop, "toolbar_shows") == 0 ||
            strcmp(prop, "emphasis") == 0 || strcmp(prop, "colors") == 0 ||
            strcmp(prop, "direction") == 0 || strcmp(prop, "fixed_width") == 0 ||
            strcmp(prop, "multi") == 0 || strcmp(prop, "collapsed") == 0 ||
            strcmp(prop, "complete") == 0 || strcmp(prop, "notice") == 0 ||
            strcmp(prop, "file") == 0 || strcmp(prop, "svg") == 0) {
            say_no_word(err, err_size, w, prop, "");
            return 0;
        }
    }
    QByteArray qtname = qt_name_of(ui_property_names, w, prop);
    const QMetaObject *mo = w->metaObject();
    if (qtname.isEmpty() || mo->indexOfProperty(qtname.constData()) < 0) {
        say_no_word(err, err_size, w, prop, "");
        return 0;
    }
    const char *word = prop;
    prop = qtname.constData();
    QVariant v = w->property(prop);
    if (!v.isValid()) {
        say(err, err_size,
            a_word(w) + " gave no value for `" + word +
                "`");
        return 0;
    }
    /* AN ICON IS REFUSED RATHER THAN RENDERED, and that is not fussiness: a
     * QIcon's `toString` is EMPTY whether or not there is an icon -- measured,
     * a button carrying a real PNG and one carrying nothing both answered "",
     * so the text route cannot tell them apart. An empty answer for a property
     * that IS set is a wrong answer, which is worse than no answer, so it says
     * what to ask instead. */
    if (v.typeId() == QMetaType::QIcon) {
        say(err, err_size,
            "an icon has no text form; ask `ui.has_icon(win, part)` whether "
            "there is one");
        return 0;
    }
    switch (v.typeId()) {
    case QMetaType::Bool:
        *kind = 'b';
        *num = v.toBool() ? 1.0 : 0.0;
        return 1;
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
    case QMetaType::Double:
    case QMetaType::Float:
        *kind = 'n';
        *num = v.toDouble();
        return 1;
    default:
        break;
    }
    /* EVERYTHING ELSE AS TEXT, deliberately rather than a kind per Qt type: a
     * QFont, a QSize and an enum all render through QVariant::toString, and
     * growing a case per Qt type would be a second vocabulary; a word whose
     * Qt value has another shape is converted above, by name. */
    {
        QByteArray bytes = v.toString().toUtf8();
        char *out = (char *)malloc((size_t)bytes.size() + 1);
        if (!out) {
            say(err, err_size, "out of memory reading that property");
            return 0;
        }
        memcpy(out, bytes.constData(), (size_t)bytes.size());
        out[bytes.size()] = '\0';
        *kind = 't';
        *text = out;
    }
    return 1;
}

/* ONE TABLE, BUILT FROM ITS WHOLE COLUMN LIST. QTableWidget is the item-based
 * view, chosen for a first increment because a business list is hundreds of
 * rows and it needs no model class -- THE COST IS STATED: it materialises
 * every row, so this is not the path for the million-row case run_datagrid.sh
 * proves with a native row model, and that path is a model behind
 * QTableView rather than a bigger version of this.
 *
 * ROWS ARE NOT SORTABLE BY CLICKING, deliberately: sorting the VIEW while the
 * subject keeps its own order would make `ui.selected`'s row index mean a
 * different row in each, and an index that silently means two things is worse
 * than no sorting. */
/* THE WINDOW'S MENU BAR, made once and kept as a child of the window. A plain
 * QWidget has no `menuBar()` the way a QMainWindow does, so it is created on
 * demand and added to the TOP of the window's own layout -- which is where a
 * menu bar goes and is also why a menu is placed by nothing in the
 * declaration: it does not sit in the `row`/`column` tree at all. */
static QMenuBar *menu_bar_of(GbQtNode *root) {
    if (!root || !root->widget) {
        return nullptr;
    }
    QMenuBar *bar = root->widget->findChild<QMenuBar *>(
        QString(), Qt::FindDirectChildrenOnly);
    if (bar) {
        return bar;
    }
    bar = new QMenuBar(root->widget);
    /* A QMainWindow PLACES ITS OWN MENU BAR (§0.30), and the difference is
     * visible rather than tidy: MEASURED, a QMenuBar added to the CENTRAL
     * widget's box layout stays in that layout and renders INSIDE the central
     * area -- a bar in the middle of the window, under the toolbar and above
     * the content -- where `setMenuBar` puts it along the top of the frame
     * where a person looks for it. */
    if (QMainWindow *frame = qobject_cast<QMainWindow *>(root->widget)) {
        frame->setMenuBar(bar);
        return bar;
    }
    if (QBoxLayout *b = qobject_cast<QBoxLayout *>(root->layout)) {
        b->insertWidget(0, bar);
    }
    return bar;
}

extern "C" void *gb_qt_menu(void *window, void *parent_menu, const char *title,
                            char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to put a menu on");
        return nullptr;
    }
    QMenu *made = nullptr;
    if (parent_menu) {
        GbQtNode *pm = (GbQtNode *)parent_menu;
        QMenu *outer = qobject_cast<QMenu *>(pm->widget);
        if (!outer) {
            say(err, err_size, "a submenu needs a menu around it");
            return nullptr;
        }
        made = outer->addMenu(QString::fromUtf8(title ? title : ""));
    } else {
        QMenuBar *bar = menu_bar_of(root);
        if (!bar) {
            say(err, err_size, "this window cannot hold a menu bar");
            return nullptr;
        }
        made = bar->addMenu(QString::fromUtf8(title ? title : ""));
    }
    GbQtNode *n = node_new();
    n->root = root;
    n->widget = made;
    return n;
}

/* WHAT AN `item` CAN BE ADDED TO. A QMenu and a QToolBar both take one and
 * neither shares a base class that does, so the branch is here -- in ONE place,
 * widened rather than copied, because two doors deciding what an item is would
 * be two things that can disagree. (§0.30: a toolbar's entries ARE the QActions
 * §0.7 already builds, measured, which is why no new part kind was needed.) */
static QAction *add_action_to(QWidget *w, const QString &text) {
    if (QMenu *m = qobject_cast<QMenu *>(w)) {
        return m->addAction(text);
    }
    if (QToolBar *t = qobject_cast<QToolBar *>(w)) {
        return t->addAction(text);
    }
    return nullptr;
}

static bool add_separator_to(QWidget *w) {
    if (QMenu *m = qobject_cast<QMenu *>(w)) {
        m->addSeparator();
        return true;
    }
    if (QToolBar *t = qobject_cast<QToolBar *>(w)) {
        t->addSeparator();
        return true;
    }
    return false;
}

extern "C" void *gb_qt_menu_item(void *window, void *menu, const char *name,
                                 const char *label, char *err,
                                 size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    GbQtNode *m = (GbQtNode *)menu;
    QAction *act = m ? add_action_to(m->widget,
                                    QString::fromUtf8(label ? label : ""))
                     : nullptr;
    if (!act) {
        say(err, err_size, "an item needs a menu or a toolbar around it");
        return nullptr;
    }
    GbQtNode *n = node_new();
    n->root = root;
    /* NO `widget`, BECAUSE IT IS NOT ONE. A QAction is a QObject, so anything
     * that genuinely needs a widget -- `grow:`, a view's edit triggers --
     * refuses on this node rather than quietly applying to the menu it sits
     * in, which is the rule `stretch` already follows for the same reason. */
    n->object = act;
    if (name && *name && root) {
        register_part(root, name, act);
    }
    return n;
}

extern "C" int gb_qt_menu_separator(void *menu, char *err, size_t err_size) {
    GbQtNode *m = (GbQtNode *)menu;
    if (!m || !add_separator_to(m->widget)) {
        say(err, err_size, "a separator needs a menu or a toolbar around it");
        return 0;
    }
    return 1;
}

/* A TOP-LEVEL POPUP MENU -- parented to the window and registered by NAME, so
 * `ui.popup` can find it and `ui.set(win, "row_actions", ...)` reaches it like
 * anything else named.
 *
 * NOT ADDED TO THE BAR, which is the whole difference, and the layout does not
 * take it: measured, parenting a QMenu to a widget that has a layout left that
 * layout's count unchanged. So a popup is placed by nothing -- the same
 * property the bar has, reached by a different route. */
extern "C" void *gb_qt_popup_menu(void *window, const char *name, char *err,
                                  size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        say(err, err_size, "there is no window to put a popup menu on");
        return nullptr;
    }
    QMenu *made = new QMenu(root->widget);
    GbQtNode *n = node_new();
    n->root = root;
    n->widget = made;
    if (name && *name) {
        register_part(root, name, made);
    }
    return n;
}

/* HOW MANY OF A MENU'S ENTRIES A PERSON WOULD SEE, ASKED OF THE WHOLE TREE. A
 * separator is furniture, so a menu holding nothing but separators shows
 * nothing -- and asking it this way, rather than looking at the menu after it
 * was popped, means the answer does not depend on whether it has been shown.
 *
 * IT RECURSES, AND THAT WAS FOUND BY THE BROWSER EXAMPLE RATHER THAN REASONED.
 * Hiding every item INSIDE a submenu does not hide the submenu: measured, with
 * one all-hidden submenu left, Qt reports `isEmpty()` FALSE and SHOWS a 120x25
 * menu holding nothing but an arrow leading nowhere -- which is "reads as a
 * control that failed" one level in, and is exactly what the boolean exists to
 * prevent. Qt's own test cannot see it; it declines only once the submenu's
 * own action is hidden too.
 *
 * A SUBMENU IS TOLD BY `menu()` BEING NON-NULL, measured against a plain
 * item's nil, so this needs nothing remembered on our side. */
static int menu_visible_entries(QMenu *m) {
    int shown = 0;
    for (QAction *a : m->actions()) {
        if (!a->isVisible() || a->isSeparator()) {
            continue;
        }
        if (QMenu *sub = a->menu()) {
            /* A SUBMENU COUNTS FOR WHAT IT LEADS TO, not for itself. */
            shown += menu_visible_entries(sub);
            continue;
        }
        shown++;
    }
    return shown;
}

extern "C" int gb_qt_popup(void *window, const char *name, const char *under,
                           int *shown, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (shown) {
        *shown = 0;
    }
    if (!root || !root->widget) {
        say(err, err_size, "there is no window to pop a menu up on");
        return 0;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name ? name : ""), nullptr);
    if (!o) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    QMenu *m = qobject_cast<QMenu *>(o);
    if (!m) {
        /* NAMES THE KIND IT FOUND, because the mistake this catches is naming
         * a button or a table where a `popup` was meant, and "no such thing"
         * would be false about a name that is right there. */
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` is " +
                a_word(o) +
                ", not a popup menu");
        return 0;
    }
    if (menu_visible_entries(m) == 0) {
        /* NOT A REFUSAL. A row that offers nothing is ordinary, and Qt itself
         * declines to show the menu, so the truthful report is `false` rather
         * than an error about a program that did nothing wrong. */
        return 1;
    }
    QPoint at = QCursor::pos();
    if (under && *under) {
        QObject *uo = root->parts.value(QString::fromUtf8(under), nullptr);
        QWidget *uw = uo ? qobject_cast<QWidget *>(uo) : nullptr;
        if (!uw) {
            /* NAMES WHAT IT LOOKED FOR, because popping at the pointer
             * instead would put a menu button's menu wherever the mouse is --
             * which looks like a bug in the program rather than a name that
             * was wrong. */
            say(err, err_size,
                QByteArray("there is nothing called `") + under +
                    "` to pop under");
            return 0;
        }
        /* THE BOTTOM-LEFT, which is where a menu hangs from the thing that
         * opened it -- measured to land exactly there. */
        at = uw->mapToGlobal(QPoint(0, uw->height()));
    }
    m->popup(at);
    if (shown) {
        *shown = 1;
    }
    return 1;
}

static QTreeWidget *tree_of(void *window, const char *name);
static QTreeWidgetItem *tree_item_at(QTreeWidget *t, int index);
static int tree_index_of(QTreeWidget *t, QTreeWidgetItem *want);

/* WHERE A MOUSE WOULD LAND on a part, a table or tree row, or a tab: shared by
 * `ui.right_click` and `ui.click` (§0.36), so the two buttons aim the same
 * way. */
static int click_aim(void *window, const char *name, int row, QWidget **aimed,
                     QPoint *aimed_at, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to click in");
        return 0;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name ? name : ""), nullptr);
    if (!o) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        /* A menu `item` is a QAction, so there is nothing to click AT. Named
         * rather than silently doing nothing, which is what a cast to
         * QWidget* and a NULL check further down would have produced. */
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` is " +
                a_word(o) +
                ", which has nothing to click");
        return 0;
    }
    QWidget *target = mouse_target(w);
    QPoint at(4, 4);
    if (row >= 0) {
        /* A TREE ROW AIMS THE SAME WAY A TABLE ROW DOES (§0.33), and it had to
         * learn to: §0.20 justified the row argument with *"right-click the
         * third file"*, and the browser that sentence is about was a `table`
         * for one increment and has been a `tree` since §0.28 -- so the
         * sentence outlived the widget and the one shape it was written for
         * could not be driven. `visualItemRect` is spelled the same on both,
         * and a tree's rect is in VIEWPORT coordinates, which is where
         * `mouse_target` already aims. */
        QTableWidget *t = qobject_cast<QTableWidget *>(w);
        QTreeWidget *tr = t ? nullptr : qobject_cast<QTreeWidget *>(w);
        QTabBar *bar = (t || tr) ? nullptr : tab_bar_of(w);
        if (!t && !tr && !bar) {
            say(err, err_size,
                QByteArray("`") + (name ? name : "") +
                    "` is not a table, a tree or a `tabs`, so it has no row "
                    "or tab to click");
            return 0;
        }
        if (bar) {
            /* A TAB IS AIMED AT THROUGH THE BAR, AND THE TARGET MOVES WITH IT,
             * which is the one place this verb changes where it delivers --
             * because that is where a real right-click lands. Measured: a
             * context event sent to the bar PROPAGATES to the QTabWidget and
             * arrives in the tab widget's own coordinates, which is the path
             * `GbQtRelay::fireAt` maps back through; delivering straight to
             * the tab widget would reach the same handler by a route no mouse
             * takes, and would make the mapping untested.
             *
             * THE PRESS IS THE POINT, not an incidental part of the gesture:
             * on a table or a tree it MOVES the current row, and measured, on
             * a tab bar it does NOT -- which is the whole reason this verb's
             * tab form needs `ui.which_tab` where the row form needs nothing.
             */
            if (row >= bar->count()) {
                say(err, err_size, "that has no such tab");
                return 0;
            }
            QRect r = bar->tabRect(row);
            if (r.isEmpty()) {
                say(err, err_size,
                    "that tab is not on screen, so a mouse could not reach it");
                return 0;
            }
            at = r.center();
            target = bar;
        } else if (tr) {
            QTreeWidgetItem *it = tree_item_at(tr, row);
            if (!it) {
                say(err, err_size, "that tree has no such row");
                return 0;
            }
            QRect r = tr->visualItemRect(it);
            if (r.isEmpty()) {
                say(err, err_size,
                    "that row is not on screen, so a mouse could not reach it");
                return 0;
            }
            at = r.center();
        } else {
            if (row >= t->rowCount()) {
                say(err, err_size, "that table has no such row");
                return 0;
            }
            QTableWidgetItem *it = t->item(row, 0);
            if (!it) {
                say(err, err_size, "that row is empty");
                return 0;
            }
            at = t->visualItemRect(it).center();
        }
    } else if (target->width() > 8 && target->height() > 8) {
        at = QPoint(target->width() / 2, target->height() / 2);
    }
    *aimed = target;
    *aimed_at = at;
    return 1;
}

extern "C" int gb_qt_right_click(void *window, const char *name, int row,
                                 char *err, size_t err_size) {
    QWidget *target = nullptr;
    QPoint at;
    if (!click_aim(window, name, row, &target, &at, err, err_size)) {
        return 0;
    }
    QPoint global = target->mapToGlobal(at);
    /* A PRESS AND A RELEASE, THEN THE CONTEXT EVENT, in the order a mouse
     * produces them -- the press is what MOVES THE SELECTION (measured: Qt
     * sets `currentRow()` to the row under a right-press), which is what lets
     * `ui.selected` answer "which row was right-clicked" with no new verb. A
     * bare context event would fire the handler over a stale selection. */
    QMouseEvent press(QEvent::MouseButtonPress, at, global, Qt::RightButton,
                      Qt::RightButton, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, global, Qt::RightButton,
                        Qt::RightButton, Qt::NoModifier);
    QApplication::sendEvent(target, &release);
    QContextMenuEvent ctx(QContextMenuEvent::Mouse, at, global);
    QApplication::sendEvent(target, &ctx);
    return 1;
}

/* A LEFT CLICK (§0.36), asked for by gBASIC Studio, whose single-click-opens
 * path had no test: nothing could fire `itemClicked`. A press and a release
 * where a mouse would land, aimed as `ui.right_click` aims, so QT emits
 * `clicked`, `itemClicked` and the selection change itself; no handler is
 * called directly. */
extern "C" int gb_qt_click(void *window, const char *name, int row, char *err,
                           size_t err_size) {
    QWidget *target = nullptr;
    QPoint at;
    if (!click_aim(window, name, row, &target, &at, err, err_size)) {
        return 0;
    }
    /* TO WHAT IS DRAWN THERE, as a person's press reaches it: a part made of
       children (a choice drawn as radios) is pressed on the child at the
       point, not on itself, which would press nothing */
    if (QWidget *hit = target->childAt(at)) {
        at = hit->mapFrom(target, at);
        target = hit;
    }
    QPoint global = target->mapToGlobal(at);
    QMouseEvent press(QEvent::MouseButtonPress, at, global, Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, at, global, Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(target, &release);
    return 1;
}

/* THE SPLITTER A PART IS IN, found the way `gb_qt_pane_of` finds it: by
 * walking UP from the widget, because a `split` cannot be named and so cannot
 * be looked up. Shared by the reader and the writer, since two walks would be
 * two things that can disagree about which split a part is in -- and the check
 * that catches a walk finding the WRONG one is that resizing the inner split
 * leaves the outer alone. */
static QSplitter *splitter_of(void *window, const char *name, char *err,
                              size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to look in");
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name ? name : ""), nullptr);
    if (!o) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return nullptr;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    QWidget *at = w;
    while (at) {
        if (QSplitter *sp = qobject_cast<QSplitter *>(at->parentWidget())) {
            return sp;
        }
        /* STOPS AT THE NEAREST REGION, like `gb_qt_pane_of`: a part inside a
         * `scroll` that is itself a pane reports the scroll, not the split,
         * because the scroll is what immediately holds it. */
        if (qobject_cast<QAbstractScrollArea *>(at->parentWidget())) {
            break;
        }
        at = at->parentWidget();
    }
    say(err, err_size,
        QByteArray("`") + (name ? name : "") + "` is not in a split");
    return nullptr;
}

extern "C" int gb_qt_pane_sizes(void *window, const char *name, int *out,
                                int *count, char *err, size_t err_size) {
    QSplitter *sp = splitter_of(window, name, err, err_size);
    if (!sp) {
        return 0;
    }
    QList<int> s = sp->sizes();
    int have = (int)s.size();
    if (!count) {
        return 0;
    }
    if (*count <= 0 || !out) {
        *count = have;
        return 1;
    }
    int n = have < *count ? have : *count;
    for (int i = 0; i < n; i++) {
        out[i] = s[i];
    }
    *count = n;
    return 1;
}

extern "C" int gb_qt_resize_panes(void *window, const char *name,
                                  const int *sizes, int count, char *err,
                                  size_t err_size) {
    QSplitter *sp = splitter_of(window, name, err, err_size);
    if (!sp) {
        return 0;
    }
    int have = (int)sp->sizes().size();
    if (count != have) {
        /* NAMES BOTH NUMBERS, because the author has to know which way they
         * were wrong -- and the consequence of not refusing is measured: one
         * size on a two-pane split collapses the second, three honour none. */
        char line[160];
        snprintf(line, sizeof(line),
                 "that split has %d panes and %d %s given", have, count,
                 count == 1 ? "size was" : "sizes were");
        say(err, err_size, QByteArray(line));
        return 0;
    }
    QList<int> want;
    for (int i = 0; i < count; i++) {
        if (sizes[i] < 0) {
            /* REFUSED RATHER THAN CLAMPED: a negative width means nothing, and
             * Qt would quietly treat it as a collapse -- a layout that looks
             * deliberate and is not. */
            char line[160];
            snprintf(line, sizeof(line), "a pane cannot be %d wide", sizes[i]);
            say(err, err_size, QByteArray(line));
            return 0;
        }
        want.append(sizes[i]);
    }
    sp->setSizes(want);
    return 1;
}

/* THE SCROLLBAR OF A PART, or null where there is none. A QAbstractScrollArea
 * reaches its bars by a METHOD rather than a property, which is why the
 * ordinary by-name route cannot see a scroll position at all. */
static QScrollBar *bar_of(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name) {
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    QWidget *w = o ? qobject_cast<QWidget *>(o) : nullptr;
    QAbstractScrollArea *sa = w ? qobject_cast<QAbstractScrollArea *>(w)
                                : nullptr;
    return sa ? sa->verticalScrollBar() : nullptr;
}

/* 0 IS A REFUSAL, 1 IS "FOUND BUT IT DOES NOT SCROLL", 2 IS A POSITION. Three
 * answers because the middle one is not an error: a `button` legitimately has
 * no scroll position, and the caller turns that into `unknown` -- a different
 * claim from a `source` sitting at position 0. */
/* WHETHER A PART HAS AN ICON. THE ORACLE, and this one was not foreseen -- it
 * came from asking what a check could observe, which is the discipline §0.8
 * arrived at by getting it wrong. A QIcon has no text form, so without this a
 * declared `icon:` is UNOBSERVABLE and every check would pass on a backend
 * that resolved nothing.
 *
 * IT IS ALSO WHAT A PROGRAM NEEDS. An icon that the machine's theme does not
 * have is a WARNING rather than a refusal, so a program that wants to fall
 * back to a text-only button has to be able to ask. */
extern "C" int gb_qt_has_icon(void *window, const char *name, int *has,
                              char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name ? name : ""),
                                          nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    if (o->metaObject()->indexOfProperty("icon") < 0) {
        /* NAMES THE KIND, because a `text` or a `table` simply cannot carry
         * one and "no icon" would read as an answer rather than as a category
         * mistake. */
        say(err, err_size,
            a_word(o) +
                " cannot carry an icon");
        return 0;
    }
    QIcon icon = o->property("icon").value<QIcon>();
    if (has) {
        *has = icon.isNull() ? 0 : 1;
    }
    return 1;
}

/* A WINDOW'S PIXELS, as PNG bytes (docs/qt_gui_design.md §0.37). The figure
 * a book prints is the reason: every other verb reads or sets something a
 * window HOLDS, and nothing could save what it SHOWS, so a figure of Studio
 * was a screenshot taken by hand that nothing checked and nobody retook.
 *
 * RENDERED, NOT GRABBED FROM A SCREEN. `QWidget::render` paints the widget and
 * its children into an image, so it works offscreen and needs no compositor;
 * `QScreen::grabWindow` would need a real screen and would capture whatever
 * overlapped the window.
 *
 * THE SCALE IS THE IMAGE'S DEVICE PIXEL RATIO, so text and lines are drawn at
 * that resolution rather than an image drawn at 1 and stretched -- a figure
 * printed at 300 dpi needs the glyphs drawn for it.
 *
 * THE BACKGROUND IS THE WINDOW'S OWN COLOUR, painted first. A part that does
 * not fill its background (most of them) would otherwise come out on
 * transparency, and a book page or a viewer shows that as black or as a
 * checkerboard -- neither of which is what the window looked like. The PNG
 * carries no alpha for the same reason.
 *
 * THE BYTES COME BACK rather than being written here, so the file is written
 * by the same code as `write` and fails with the same sentence. */
/* AN SVG AS A PNG (§0.38 C), for a figure a book prints: Studio writes the
 * author's Markdown for their publisher, and a chart.bas figure is SVG.
 *
 * DETERMINISTIC WITHIN A MACHINE, measured: one SVG drawn in two processes
 * gave byte-identical PNGs. Across machines it is not promised, for the reason
 * ui.capture's is not: text is drawn with whatever fonts are installed.
 *
 * ON WHITE, NO ALPHA, as ui.capture's image is: a page shows transparency as
 * black or a checkerboard. The SVG's own size is its viewBox (QSvgRenderer's
 * defaultSize) when no size is given; asking for one size alone keeps the
 * aspect ratio. */
extern "C" int gb_qt_render_svg(const char *svg, long svg_len, int width,
                                int height, double scale, char **png,
                                long *len, int *out_width, int *out_height,
                                char *err, size_t err_size) {
#if HAVE_QT_SVG
    if (!gb_qt_begin(err, err_size)) {
        return 0;
    }
    QSvgRenderer r(QByteArray(svg, (int)svg_len));
    if (!r.isValid()) {
        say(err, err_size, "the text is not an SVG that QtSvg can draw");
        return 0;
    }
    QSize own = r.defaultSize();
    if (own.isEmpty()) {
        QRectF vb = r.viewBoxF();
        own = QSize(qRound(vb.width()), qRound(vb.height()));
    }
    if (width <= 0 && height <= 0) {
        width = own.width();
        height = own.height();
    } else if (width <= 0) {
        width = own.height() > 0 ? qRound((double)height * own.width() / own.height()) : height;
    } else if (height <= 0) {
        height = own.width() > 0 ? qRound((double)width * own.height() / own.width()) : width;
    }
    QSize px(qRound(width * scale), qRound(height * scale));
    if (px.width() <= 0 || px.height() <= 0) {
        say(err, err_size, "the SVG has no size; give width and height");
        return 0;
    }
    if ((long long)px.width() * px.height() > 100000000LL) {
        say(err, err_size, "that is more than 100 million pixels; ask for a smaller width, height or scale");
        return 0;
    }
    QImage img(px, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    r.render(&p, QRectF(0, 0, px.width(), px.height()));
    p.end();
    QByteArray bytes;
    QBuffer buf(&bytes);
    buf.open(QIODevice::WriteOnly);
    if (!img.save(&buf, "PNG")) {
        say(err, err_size, "the image could not be encoded as PNG");
        return 0;
    }
    *png = (char *)malloc((size_t)bytes.size());
    if (!*png) {
        abort();
    }
    memcpy(*png, bytes.constData(), (size_t)bytes.size());
    *len = bytes.size();
    *out_width = px.width();
    *out_height = px.height();
    return 1;
#else
    (void)svg; (void)svg_len; (void)width; (void)height; (void)scale;
    (void)png; (void)len; (void)out_width; (void)out_height;
    say(err, err_size, "this gBASIC was built without QtSvg (Qt6Svg), which draws SVG");
    return 0;
#endif
}

extern "C" int gb_qt_capture(void *window, const char *name, double scale,
                             char **png, long *len, int *width, int *height,
                             char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        say(err, err_size, "there is no window to capture");
        return 0;
    }
    QWidget *w = root->widget;
    if (name) {
        QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
        if (!o) {
            /* NAMES THE PARTS THERE ARE, sorted so the sentence is the same
             * every run -- a figure script is written against names, and the
             * one it got wrong is easiest fixed from the list. */
            QStringList names = root->parts.keys();
            names.sort();
            QByteArray text = QByteArray("this window has no `") + name +
                              "`; its parts are " +
                              names.join(", ").toUtf8();
            say(err, err_size, text);
            return 0;
        }
        w = qobject_cast<QWidget *>(o);
        if (!w) {
            say(err, err_size,
                QByteArray("`") + name + "` is " +
                    a_word(o) +
                    ", which is not drawn on its own; capture the part "
                    "that shows it");
            return 0;
        }
    }
    /* A LAYOUT CHANGE IS A POSTED EVENT, so a `ui.set` just before a capture
     * has not moved anything yet. Only layout requests are delivered here,
     * never the whole queue, because the queue can hold a click whose handler
     * is gBASIC code -- and a capture that ran a handler would be a verb that
     * changes what it is taking a picture of. */
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    if (!w->isVisible()) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "the window") +
                "` is not showing (a tab that is not selected, a closed "
                "dock or a hidden part), so it has nothing to draw");
        return 0;
    }
    QSize logical = w->size();
    QSize px(qRound(logical.width() * scale), qRound(logical.height() * scale));
    if (px.width() <= 0 || px.height() <= 0) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "the window") +
                "` has no size yet, so it has nothing to draw");
        return 0;
    }
    int flash = QApplication::cursorFlashTime();
    QApplication::setCursorFlashTime(0);
    QImage img(px, QImage::Format_RGB32);
    img.setDevicePixelRatio(scale);
    img.fill(w->palette().color(QPalette::Window));
    w->render(&img, QPoint(), QRegion(),
              QWidget::DrawWindowBackground | QWidget::DrawChildren);
    QApplication::setCursorFlashTime(flash);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "png");
    if (!writer.write(img)) {
        say(err, err_size,
            QByteArray("the picture could not be encoded as PNG (") +
                writer.errorString().toUtf8() + ")");
        return 0;
    }
    char *copy = (char *)malloc((size_t)bytes.size() + 1);
    if (!copy) {
        say(err, err_size, "the picture would not fit in memory");
        return 0;
    }
    memcpy(copy, bytes.constData(), (size_t)bytes.size());
    copy[bytes.size()] = '\0';
    if (png) { *png = copy; } else { free(copy); }
    if (len) { *len = (long)bytes.size(); }
    if (width) { *width = px.width(); }
    if (height) { *height = px.height(); }
    return 1;
}

extern "C" int gb_qt_scrolled(void *window, const char *name, double *at,
                              char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to read that in");
        return 0;
    }
    if (!root->parts.contains(QString::fromUtf8(name ? name : ""))) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    QScrollBar *b = bar_of(window, name);
    if (!b) {
        return 1;
    }
    if (at) {
        *at = (double)b->value();
    }
    return 2;
}

extern "C" int gb_qt_scroll_to(void *window, const char *name, double at,
                               char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        say(err, err_size, "there is no window to scroll");
        return 0;
    }
    if (!root->parts.contains(QString::fromUtf8(name ? name : ""))) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    QScrollBar *b = bar_of(window, name);
    if (!b) {
        /* NAMED RATHER THAN IGNORED: a program restoring a remembered position
         * onto the wrong part would otherwise succeed and do nothing. */
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` does not scroll");
        return 0;
    }
    /* CLAMPED BY QT ITSELF, which is why nothing here checks the range: a
     * QScrollBar refuses a value outside its own minimum and maximum, and that
     * maximum moves with the content. */
    /* a program's move sets following as a person's does -- at the end it
       follows, anywhere else it stays -- and before the move, which a
       following view would otherwise undo */
    QObject *part = ((GbQtNode *)window)->parts.value(QString::fromUtf8(name), nullptr);
    /* a text part's scroll_to wires following too, so a whole write then a
       scroll to the end follows the end (Studio, 2026-12-08: with only an
       append wiring it, a part only ever written stayed at Qt's estimate,
       349 of a range that grew to 1706) */
    QAbstractScrollArea *area = qobject_cast<QPlainTextEdit *>(part) ? static_cast<QAbstractScrollArea *>(qobject_cast<QPlainTextEdit *>(part))
                              : qobject_cast<QTextBrowser *>(part) ? static_cast<QAbstractScrollArea *>(qobject_cast<QTextBrowser *>(part))
                              : nullptr;
    if (area) {
        follow_wire(area);
    }
    if (part && part->property("_gb_follow_wired").toBool()) {
        part->setProperty("_gb_follow", at >= b->maximum());
    }
    b->setValue((int)at);
    return 1;
}

/* TEXT ADDED TO THE END, the view kept: at the end it follows, scrolled away
 * it stays (ui_backend.h's append_text). The insert is the document's own,
 * through a cursor of its own, so the caret and selection are left where the
 * person put them and the step is one undo. */
extern "C" int gb_qt_append_text(void *window, const char *name, const char *text,
                                 char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QString key = QString::fromUtf8(name ? name : "");
    QObject *o = root ? root->parts.value(key, nullptr) : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    /* A `markdown` PART: what was written and what is added, rendered again
     * (a Markdown document has no end to insert at: a list or a fence open
     * at the end takes what follows into it), laid out to its end before
     * the view is put back (Studio's streamed replies, 2026-12-07); the range
     * is settled first, so "at the end" is judged against the real end */
    if (QTextBrowser *tb = qobject_cast<QTextBrowser *>(o)) {
        follow_wire(tb);
        markdown_settle(tb);
        QScrollBar *b = tb->verticalScrollBar();
        const bool following = b->value() >= b->maximum();
        const int was = b->value();
        markdown_put(tb, markdown_held(tb) + QString::fromUtf8(text ? text : ""));
        b->setValue(following ? b->maximum() : was);
        tb->setProperty("_gb_follow", following);
        return 1;
    }
    QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o);
    if (!e) {
        say(err, err_size, a_word(o) + " has no `append` -- write its whole text");
        return 0;
    }
    follow_wire(e);
    QScrollBar *b = e->verticalScrollBar();
    const bool following = b->value() >= b->maximum();
    const int was = b->value();
    QTextCursor c(e->document());
    c.movePosition(QTextCursor::End);
    c.insertText(QString::fromUtf8(text ? text : ""));
    /* RE-ENTRY: `changed` ran inside the insert, and its handler may have
     * rebuilt this window's children, so the editor is found again by name */
    e = qobject_cast<QPlainTextEdit *>(root->parts.value(key, nullptr));
    if (e) {
        b = e->verticalScrollBar();
        b->setValue(following ? b->maximum() : was);
        e->setProperty("_gb_follow", following);
    }
    return 1;
}

/* `notches` IS FRACTIONAL, because a trackpad is real: Qt's convention is 120
 * units to a notch and a high-resolution device sends less, which is exactly
 * the case the filter's round-away-from-zero exists for -- and with a whole
 * number here that rounding could not be driven at all, so a perturbation
 * removing it went GREEN. */
extern "C" int gb_qt_scroll(void *window, const char *name, double notches,
                            int mods, int *claimed, char *err,
                            size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (claimed) {
        *claimed = 0;
    }
    if (!root) {
        say(err, err_size, "there is no window to scroll in");
        return 0;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name ? name : ""), nullptr);
    if (!o) {
        say(err, err_size,
            QByteArray("this window has no `") + (name ? name : "") + "`");
        return 0;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "") + "` is " +
                a_word(o) +
                ", which has no wheel");
        return 0;
    }
    QWidget *target = mouse_target(w);
    Qt::KeyboardModifiers m = Qt::NoModifier;
    if (mods & GB_UI_MOD_CTRL)  { m |= Qt::ControlModifier; }
    if (mods & GB_UI_MOD_SHIFT) { m |= Qt::ShiftModifier; }
    if (mods & GB_UI_MOD_ALT)   { m |= Qt::AltModifier; }
    QPoint at(4, 4);
    if (target->width() > 8 && target->height() > 8) {
        at = QPoint(target->width() / 2, target->height() / 2);
    }
    g_wheel_claimed_last = false;
    QWheelEvent ev(QPointF(at), QPointF(target->mapToGlobal(at)), QPoint(0, 0),
                   QPoint(0, (int)(notches * 120)), Qt::NoButton, m,
                   Qt::NoScrollPhase, false);
    QApplication::sendEvent(target, &ev);
    if (claimed) {
        *claimed = g_wheel_claimed_last ? 1 : 0;
    }
    return 1;
}

extern "C" int gb_qt_menu_count(void *window) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        return -1;
    }
    QMenuBar *bar = root->widget->findChild<QMenuBar *>(
        QString(), Qt::FindDirectChildrenOnly);
    if (!bar) {
        return 0;   /* a window with no menus has a bar with none, not an error */
    }
    return (int)bar->actions().size();
}

extern "C" char *gb_qt_menu_title(void *window, int index) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        return nullptr;
    }
    QMenuBar *bar = root->widget->findChild<QMenuBar *>(
        QString(), Qt::FindDirectChildrenOnly);
    if (!bar || index < 0 || index >= bar->actions().size()) {
        return nullptr;
    }
    QByteArray bytes = bar->actions().at(index)->text().toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

/* THE MENU AT ONE POSITION ON THE BAR. Its own QMenu hangs off the bar's
 * action, which is how a top-level entry is both an action and a menu. */
static QMenu *bar_menu_at(void *window, int index) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        return nullptr;
    }
    QMenuBar *bar = root->widget->findChild<QMenuBar *>(
        QString(), Qt::FindDirectChildrenOnly);
    if (!bar || index < 0 || index >= bar->actions().size()) {
        return nullptr;
    }
    return bar->actions().at(index)->menu();
}

/* ONE ENTRY'S CAPTION, from a QMenu however it was found -- off the bar by
 * position, or by NAME for a `popup`. Shared rather than copied, because the
 * two would drift in exactly the way that matters: a separator reported as a
 * line by one route and as an empty caption by the other. */
static char *menu_entry_title(QMenu *m, int entry, int *is_separator) {
    if (is_separator) {
        *is_separator = 0;
    }
    if (!m || entry < 0 || entry >= m->actions().size()) {
        return nullptr;
    }
    /* ASKED OF QT WHETHER IT IS A LINE, rather than inferred from an empty
     * caption. Those are different things: a separator HAS no caption where
     * `item x( label: "" )` has an empty one -- and a perturbation that let a
     * separator fall through and be added as an empty-texted ACTION was
     * invisible to a caption check, which is how this was found. */
    if (is_separator && m->actions().at(entry)->isSeparator()) {
        *is_separator = 1;
    }
    QByteArray bytes = m->actions().at(entry)->text().toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

extern "C" int gb_qt_menu_entry_count(void *window, int index) {
    QMenu *m = bar_menu_at(window, index);
    return m ? (int)m->actions().size() : -1;
}

extern "C" char *gb_qt_menu_entry_title(void *window, int index, int entry,
                                        int *is_separator) {
    return menu_entry_title(bar_menu_at(window, index), entry, is_separator);
}

/* A POPUP MENU BY NAME. THE ORACLE, and the hole it fills is the one a flat
 * by-name registry always leaves: an `item` keeps its name wherever its menu
 * ends up, so an item declared in the WRONG popup of two is invisible to every
 * check there is -- the same measurement the submenu oracle rests on, where
 * that perturbation produced ZERO mismatches. The captions are the only thing
 * that can say which popup an item landed in, and they pin the order. */
static QMenu *named_menu(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name) {
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    return o ? qobject_cast<QMenu *>(o) : nullptr;
}

extern "C" int gb_qt_popup_entry_count(void *window, const char *name) {
    QMenu *m = named_menu(window, name);
    return m ? (int)m->actions().size() : -1;
}

extern "C" char *gb_qt_popup_entry_title(void *window, const char *name,
                                         int entry, int *is_separator) {
    return menu_entry_title(named_menu(window, name), entry, is_separator);
}

extern "C" void *gb_qt_table(void *parent, const char *name,
                             const char *const *headers, int columns,
                             char *err, size_t err_size) {
    GbQtNode *p = (GbQtNode *)parent;
    /* A SPLITTER PARENT, which has no layout and still holds things -- a table
     * as a direct pane is the ordinary shape (a result grid beside an editor),
     * and the add below does nothing in that case because parenting already
     * enrolled it. Third guard to learn this; they are counted in the suite so
     * a FOURTH door cannot be added without one. */
    if (!p || (!p->layout && !qobject_cast<QSplitter *>(p->widget))) {
        say(err, err_size, "that container cannot hold a table");
        return nullptr;
    }
    QTableWidget *t = new QTableWidget(0, columns, p->widget);
    /* ONE WORD FOR BOTH TABLE DOORS: a reconcile keys on the DECLARED word,
     * and `to show` and `to ask` are two DIRECTIONS of `table` rather than two
     * words -- so a table that changed direction is a change of options, not
     * of identity, and the declaration is still the only place that can decide
     * which widget it is (a QTableWidget IS its own model). */
    QStringList caps;
    for (int i = 0; i < columns; i++) {
        caps << QString::fromUtf8(headers[i] ? headers[i] : "");
    }
    t->setHorizontalHeaderLabels(caps);
    t->verticalHeader()->setVisible(false);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setStretchLastSection(true);

    GbQtNode *n = node_new();
    n->root = p->root;
    n->word = "table";
    n->widget = t;
    if (QFormLayout *pf = qobject_cast<QFormLayout *>(p->layout)) {
        pf->addRow(t);
    } else if (QBoxLayout *pb = qobject_cast<QBoxLayout *>(p->layout)) {
        pb->addWidget(t);
    }
    if (name && *name && n->root) {
        register_part(n->root, name, t);
    }
    return n;
}

/* ---- HIGHLIGHTING -----------------------------------------------------------
 *
 * ONE REPOSITORY FOR THE PROCESS, which is what KSyntaxHighlighting's own
 * header asks for ("keep it for the lifetime of your application"): it reads
 * several hundred definitions and every theme, so one per editor would pay for
 * that per widget. Constructed lazily, because a program with no `source` in
 * it must not pay at all -- and search paths added before the first use are
 * remembered until then.
 */
#if HAVE_KSYNTAX
static KSyntaxHighlighting::Repository *g_repo = nullptr;
static QStringList g_syntax_paths;

static KSyntaxHighlighting::Repository *repo(void) {
    if (!g_repo) {
        g_repo = new KSyntaxHighlighting::Repository();
        for (const QString &p : g_syntax_paths) {
            g_repo->addCustomSearchPath(p);
        }
    }
    return g_repo;
}
#endif

extern "C" int gb_qt_has_highlighting(void) {
#if HAVE_KSYNTAX
    return 1;
#else
    return 0;
#endif
}

extern "C" void gb_qt_syntax_path(const char *dir) {
#if HAVE_KSYNTAX
    if (!dir || !*dir) {
        return;
    }
    QString p = QString::fromUtf8(dir);
    if (g_syntax_paths.contains(p)) {
        return;
    }
    g_syntax_paths.append(p);
    /* ADDED NOW IF THE REPOSITORY IS ALREADY BUILT, remembered otherwise --
     * so the order in which a program opens a window and sets a path cannot
     * decide whether the path takes effect. */
    if (g_repo) {
        g_repo->addCustomSearchPath(p);
    }
#else
    (void)dir;
#endif
}

/* OUTSIDE EVERY `#if`, AND THAT IS THIS PROJECT'S CONVENTION READ THE OTHER
 * WAY. CLAUDE.md states both halves: code that IS optional must stay inside its
 * guard, and code that is NOT must stay out -- and the second is the one that is
 * easy to get wrong, because the ordinary build hides it. §0.18 records `with
 * principal` written next to `http_multi` inside `#if HAVE_LIBCURL`, so the
 * whole feature vanished from a build without libcurl; this block was first
 * written next to `applied_definition`, inside `#if HAVE_KSYNTAX`, so dock panes
 * vanished from a build without KSyntaxHighlighting -- which has nothing to do
 * with them. Caught by run_platform.sh, which builds lean; every one of the
 * eleven Qt suites passed, because they all run on a full build.
 *
 * `dup_qbytes` MOVED OUT WITH IT, for the same reason: a malloc'd copy of some
 * bytes is not a highlighting function. */
static char *dup_qbytes(const QByteArray &bytes) {
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = 0;
    return out;
}

/* ------------------------------------------------------------------ */
/* THE DOCK ORACLE AND THE SAVED LAYOUT (§0.30).                      */
/* ------------------------------------------------------------------ */

/* WHERE A DOCK IS, AND WHAT IT IS DOING -- the oracle, built before the
 * fixture (the discipline §0.8 arrived at by getting it wrong). Without it a
 * pane put in the WRONG AREA is invisible: every part inside it reads back by
 * name regardless of which edge it ended up on, and `visible` is true either
 * way, so a backend that ignored the area entirely would pass every check the
 * language can otherwise make. It is asked of THE WINDOW (`dockWidgetArea`)
 * rather than of anything we remembered, which is `ui.at`'s and `ui.pane`'s
 * own justification: a remembered position agrees with a placement that was
 * wrong.
 *
 * 1 described, 0 not a dock, -1 refused (err set). */
/* IN FRONT OF ITS TAB GROUP (Studio's ask, 2026-12-01): `visible` answered
 * true for both of two tabbed panes, so which one a person sees could not be
 * asked. The main window draws a tab group as a QTabBar of its own whose
 * tabs carry their dock's address as data (Qt's QDockAreaLayoutInfo::tabId),
 * so the pane in front is the one at the bar's current index. A pane alone
 * on its edge, or floating, is in front when it is visible. */
static int dock_in_front(QMainWindow *frame, QDockWidget *dw) {
    if (dw->isFloating() || frame->tabifiedDockWidgets(dw).isEmpty()) {
        return dw->isVisible() ? 1 : 0;
    }
    const quintptr me = reinterpret_cast<quintptr>(dw);
    for (QTabBar *bar : frame->findChildren<QTabBar *>(QString(), Qt::FindDirectChildrenOnly)) {
        for (int i = 0; i < bar->count(); i++) {
            if (bar->tabData(i).value<quintptr>() == me) {
                return i == bar->currentIndex() ? 1 : 0;
            }
        }
    }
    return dw->isVisible() ? 1 : 0;
}

extern "C" int gb_qt_dock_info(void *window, const char *name, char *area,
                               size_t area_size, int *floating, int *tabbed,
                               int *visible, int *front, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return -1;
    }
    QDockWidget *dw = qobject_cast<QDockWidget *>(o);
    if (!dw) {
        return 0;
    }
    /* NO FRAME MEANS NOT A DOCK OF OURS, answered as the same absence rather
     * than as a refusal -- and that is a correction the fixture forced. A
     * sentence here ("this window has no dock areas") was UNREACHABLE BY
     * CONSTRUCTION: a QDockWidget can only be built on a QMainWindow, so a
     * name that casts to one implies the frame, and no program could produce
     * the message. An unexercised refusal rots, which is how §0.27 found a
     * use-after-free in `ui.read`'s. */
    QMainWindow *frame = qobject_cast<QMainWindow *>(root->widget);
    if (!frame) {
        return 0;
    }
    if (area && area_size) {
        snprintf(area, area_size, "%s",
                 dock_area_word((int)frame->dockWidgetArea(dw)));
    }
    if (floating) { *floating = dw->isFloating() ? 1 : 0; }
    if (visible)  { *visible = dw->isVisible() ? 1 : 0; }
    /* TABBED WITH SOMETHING ELSE, which is the ask's own point and is NOT
     * readable from the dock: `tabifiedDockWidgets` is a QMainWindow call. A
     * count rather than a list, because what a program wants to know is
     * whether this pane shares its edge -- and Qt raises one of a tab group
     * and hides the rest, so a hidden pane with tab siblings is ORDINARY
     * rather than a fault. */
    if (tabbed) { *tabbed = (int)frame->tabifiedDockWidgets(dw).size(); }
    if (front) { *front = dock_in_front(frame, dw); }
    return 1;
}

/* THE WINDOW'S OWN LAYOUT, AS TEXT -- which is how "put my panes back where I
 * left them" is written, and the same question §0.22 answered for a splitter
 * one increment along. A dock layout is richer than pane sizes (which area,
 * which order, which tab is raised, what is floating and how big), and Qt's
 * `saveState` is the only thing that knows all of it.
 *
 * BASE64 RATHER THAN THE RAW BYTES, AND THAT IS A MEASUREMENT: `saveState`
 * answers an opaque binary blob -- measured, 143 bytes of which 95 ARE NUL and
 * 16 are above 127 -- so it is not valid UTF-8, and the obvious thing a
 * program does with it is STORE it. `encode` and `persist` both write JSON,
 * whose strings must be valid UTF-8, so raw bytes would be corrupted or
 * refused at the one door every caller reaches for. gBASIC strings are
 * binary-safe (PLAT-NUL), so returning the bytes would be defensible and
 * useless. Base64 round-trips exactly, measured.
 *
 * AND IT IS QT'S FORMAT, NOT OURS: a program must not read it, only keep it,
 * which is why it is one opaque string rather than a record. */
extern "C" char *gb_qt_layout_save(void *window, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QMainWindow *frame = root ? qobject_cast<QMainWindow *>(root->widget)
                              : nullptr;
    if (!frame) {
        say(err, err_size,
            "only a window with dock panes, a toolbar or a status bar has a "
            "layout to save");
        return nullptr;
    }
    QByteArray b64 = frame->saveState().toBase64();
    return dup_qbytes(b64);
}

extern "C" int gb_qt_layout_restore(void *window, const char *text, char *err,
                                    size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QMainWindow *frame = root ? qobject_cast<QMainWindow *>(root->widget)
                              : nullptr;
    if (!frame) {
        say(err, err_size,
            "only a window with dock panes, a toolbar or a status bar has a "
            "layout to restore");
        return 0;
    }
    QByteArray raw = QByteArray::fromBase64(QByteArray(text ? text : ""));
    if (raw.isEmpty()) {
        say(err, err_size,
            "that is not a layout this window saved -- `ui.layout` answers the "
            "text to keep");
        return 0;
    }
    /* QT'S OWN ANSWER IS THE REPORT. `restoreState` returns false for a blob
     * it does not recognise, which is exactly the case a program hits after a
     * window's declaration has changed -- so it is reported rather than
     * raised: an old saved layout is an ORDINARY thing to find, and losing it
     * is not a failure worth stopping a program for. */
    if (!frame->restoreState(raw)) {
        say(err, err_size,
            "this window did not recognise that layout, so its panes are "
            "where the declaration put them");
        return 0;
    }
    return 1;
}

/* A `source` WIDGET'S DOCUMENT. It must really BE one: attaching a highlighter
 * to a `memo` would work (both are QPlainTextEdit) and attaching one to a
 * `field` would silently do nothing, so the kind is checked rather than
 * assumed from the caller's word. */
static QPlainTextEdit *source_named(void *window, const char *name, char *err,
                                    size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return nullptr;
    }
    QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o);
    if (!e) {
        say(err, err_size, QByteArray("`") + name +
                               "` is not a text editor, so it cannot be "
                               "highlighted");
        return nullptr;
    }
    return e;
}

/* A `source`'S EDITOR, as the subclass. SEPARATE FROM `source_named` because
 * the two answer different questions and the difference is the point: that one
 * accepts any QPlainTextEdit, so it admits a `memo`, which is right for
 * highlighting (a memo CAN be highlighted) and wrong for a margin -- a `memo`
 * has no gutter and never will, so `ui.mark` on one is a refusal naming the
 * word the author wrote rather than a call that quietly does nothing. */
static GbQtSourceEdit *source_edit_named(void *window, const char *name,
                                         char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return nullptr;
    }
    /* `dynamic_cast` AND NOT `qobject_cast`, and the reason is NARROWER THAN
     * THE ONE FIRST WRITTEN HERE, which a perturbation corrected: this class
     * declares no Q_OBJECT -- it needs none, its connects being the functor
     * form and `paintEvent` a virtual -- and the first version of this comment
     * claimed `qobject_cast<GbQtSourceEdit *>` would therefore SUCCEED for a
     * `memo` as well, silently. MEASURED, IT DOES NOT COMPILE: Qt 6 answers
     * with a static assertion, "qobject_cast requires the type to have a
     * Q_OBJECT macro". So the wrong code cannot ship, which is a better state
     * of the world than the one that was written down -- and RTTI is simply
     * the cast that is available, knowing the real type without a metaobject.
     *
     * THE REFUSAL ITSELF IS STILL LOAD-BEARING: a `memo` and a `source` are
     * both QPlainTextEdits, so an implementation that took the parts entry at
     * face value would accept a memo and quietly do nothing to it -- proven
     * by the perturbation that drops the check, which reddens the memo
     * refusal and valgrind together. */
    GbQtSourceEdit *e = dynamic_cast<GbQtSourceEdit *>(o);
    if (!e) {
        say(err, err_size,
            QByteArray("only a `source` has a margin, and `") + name +
                "` is not one");
        return nullptr;
    }
    return e;
}

/* ---- the blocks' own code (§0.38 A, B2): after GbQtSourceEdit ----------- */

QRectF GbQtBlockLayout::blockBoundingRect(const QTextBlock &b) const {
    QRectF r = QPlainTextDocumentLayout::blockBoundingRect(b);
    if (m_edit) {
        r.setHeight(r.height() + m_edit->extraFor(b, r.height()));
    }
    return r;
}

/* A press on a block's body is a `click`; on a markdown block's link it is the
 * link's (`anchorClicked` reports it), so a press on an anchor is left to it.
 * On its title bar, outside the collapse control (a button, which takes its
 * own press), it is a `title` (Studio's ask, 2026-11-26: to pop a table out). */
class GbQtBlockClicker : public QObject {
public:
    GbQtSourceEdit *edit = nullptr;
    QString id;
    const char *action = "click";
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::MouseButtonPress && edit) {
            QMouseEvent *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                QTextBrowser *tb = qobject_cast<QTextBrowser *>(obj->parent());
                if (tb && !tb->anchorAt(me->position().toPoint()).isEmpty()) {
                    return QObject::eventFilter(obj, event);
                }
                edit->fireBlock(id, action, QString());
            }
        }
        return QObject::eventFilter(obj, event);
    }
};

/* A RESIZABLE BLOCK'S BOTTOM EDGE (Studio's ask, 2026-11-26): dragged, it sets
 * the block's max_height (20 to 2000, as `max_height:` is), and on release the
 * block event says `resize`; ui.blocks then reports the height chosen, for the
 * program to keep and send again. */
class GbQtBlockGrip : public QWidget {
public:
    GbQtSourceEdit *edit = nullptr;
    GbQtBlock *block = nullptr;
    int startY = 0, startMax = 0;
    bool dragging = false;
    explicit GbQtBlockGrip(QWidget *parent) : QWidget(parent) {
        setFixedHeight(5);
        setCursor(Qt::SizeVerCursor);
    }
protected:
    void mousePressEvent(QMouseEvent *ev) override {
        if (ev->button() == Qt::LeftButton) {
            dragging = true;
            startY = (int)ev->globalPosition().y();
            startMax = block->maxHeight;
        }
    }
    void mouseMoveEvent(QMouseEvent *ev) override {
        if (!dragging) {
            return;
        }
        block->maxHeight = qBound(20, startMax + (int)ev->globalPosition().y() - startY, 2000);
        edit->measureBlock(block);
        edit->relayoutBlocks();
    }
    void mouseReleaseEvent(QMouseEvent *ev) override {
        if (dragging && ev->button() == Qt::LeftButton) {
            dragging = false;
            edit->fireBlock(block->id, "resize", QString());
        }
    }
};

/* THE EVENT BEING HANDLED, held while one `block` handler runs: the shape
 * `ui.gutter_click` has, since a handler takes no arguments. */
extern "C" char *gb_qt_link_event(void) {
    return g_link_live ? dup_qbytes(g_link_target.toUtf8()) : nullptr;
}

static bool g_bevent_live = false;
static QString g_bevent_id, g_bevent_action, g_bevent_target;

void GbQtSourceEdit::fireBlock(const QString &id, const char *action,
                               const QString &target) {
    if (m_blockHandler.isEmpty() || !g_invoke) {
        return;
    }
    bool was = g_bevent_live;
    QString pid = g_bevent_id, pact = g_bevent_action, ptgt = g_bevent_target;
    g_bevent_live = true;
    g_bevent_id = id;
    g_bevent_action = QString::fromLatin1(action);
    g_bevent_target = target;
    invoke_handler(m_blockHandler.constData());
    g_bevent_live = was;
    g_bevent_id = pid;
    g_bevent_action = pact;
    g_bevent_target = ptgt;
}

extern "C" int gb_qt_block_event(char **id, char **action, char **target) {
    if (!g_bevent_live) {
        return 0;
    }
    *id = dup_qbytes(g_bevent_id.toUtf8());
    *action = dup_qbytes(g_bevent_action.toUtf8());
    *target = g_bevent_target.isEmpty() ? nullptr : dup_qbytes(g_bevent_target.toUtf8());
    return 1;
}

/* The extra height under line `b`: every block anchored there, stacked; a
 * block that covers its line needs only what the line does not give it. */
qreal GbQtSourceEdit::extraFor(const QTextBlock &b, qreal base) const {
    if (m_blocks.isEmpty() || !b.isVisible()) {
        return 0;
    }
    qreal sum = 0;
    bool covered = false;
    for (const GbQtBlock *k : m_blocks) {
        if (k->end.block() != b) {
            continue;
        }
        if (k->covers && !covered) {
            covered = true;
            sum += qMax<qreal>(0, k->height - base);
        } else {
            sum += k->height;
        }
    }
    return sum;
}

/* The header's colour, from the editor's own base so a dark theme gets a dark
 * header: a little lighter on a dark base, a little darker on a light one. */
static QColor block_header_colour(const QPalette &pal) {
    QColor base = pal.color(QPalette::Base);
    return base.lightness() < 128 ? base.lighter(135) : base.darker(107);
}

/* A block's frame, with a bar down its left edge (in the frame's own margin)
 * in its tone's colour; no bar for a plain block. */
class GbQtBlockFrame : public QFrame {
public:
    using QFrame::QFrame;
    QColor bar;
protected:
    void paintEvent(QPaintEvent *ev) override {
        QFrame::paintEvent(ev);
        if (bar.isValid()) {
            QPainter p(this);
            p.fillRect(0, 0, 3, height(), bar);
        }
    }
};

static QColor colour_mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

/* A tone's colour (Studio's ask, 2026-11-30): output the theme's accent,
 * error its `error`, note the text half-way to the base, each from the
 * platform palette when no theme names it. Invalid for "plain". */
static QColor block_tone_colour(const QString &tone, const QPalette &pal) {
    if (tone == "output") {
        return g_accent_set ? QColor(g_accent) : pal.color(QPalette::Highlight);
    }
    if (tone == "error") {
        return !g_error.isEmpty() ? QColor(g_error) : QColor(QStringLiteral("#c94f4f"));
    }
    if (tone == "note") {
        return colour_mix(pal.color(QPalette::Base), pal.color(QPalette::Text), 0.5);
    }
    return QColor();
}

void GbQtSourceEdit::paintBlockFrame(GbQtBlock *k) {
    QPalette pal = palette();
    QColor header = block_header_colour(pal);
    QColor bar = block_tone_colour(k->tone, pal);
    if (bar.isValid()) {
        /* quiet: the base moved a tenth of the way to the tone's colour on a
           dark editor, a fourteenth on a light one, the header a little more */
        QColor base = pal.color(QPalette::Base);
        double t = base.lightness() < 128 ? 0.10 : 0.07;
        QColor tint = colour_mix(base, bar, t);
        header = colour_mix(header, bar, t * 1.5);
        /* A stylesheet, not the palette: a theme's own sheet sets every
           editor's and table's background, and a widget's sheet is the one
           thing it does not overrule. */
        k->body->setStyleSheet(QString::fromLatin1("%1 { background: %2; }")
                                   .arg(QString::fromLatin1(k->body->metaObject()->className()),
                                        tint.name()));
    }
    static_cast<GbQtBlockFrame *>(k->frame)->bar = bar;
    pal.setColor(QPalette::Window, header);
    pal.setColor(QPalette::WindowText, pal.color(QPalette::Text));
    pal.setColor(QPalette::ButtonText, pal.color(QPalette::Text));
    k->frame->setPalette(pal);
    k->frame->setAutoFillBackground(true);
}

/* How tall the block is at the viewport's width: its header, and its body at
 * its natural height up to `max_height`, past which the body scrolls (text,
 * markdown, a table) or is scaled down (an image). */
void GbQtSourceEdit::measureBlock(GbQtBlock *k) {
    int width = qMax(80, viewport()->width());
    int header = k->toggle && k->headed ? k->toggle->sizeHint().height() + 2 : 0;
    int grip = k->grip && !k->collapsed ? k->grip->height() : 0;
    int room = qMax(header + grip + 10, k->maxHeight) - header - grip;
    int natural = 0;
    if (k->kind == "text") {
        QPlainTextEdit *t = static_cast<QPlainTextEdit *>(k->body);
        QFontMetrics fm(t->font());
        natural = t->document()->blockCount() * fm.lineSpacing() +
                  2 * (int)t->document()->documentMargin() + 6;
    } else if (k->kind == "markdown") {
        QTextBrowser *b = static_cast<QTextBrowser *>(k->body);
        b->document()->setTextWidth(width - 8);
        natural = (int)b->document()->size().height() + 6;
    } else if (k->kind == "table") {
        QTableView *t = static_cast<QTableView *>(k->body);
        natural = t->horizontalHeader()->sizeHint().height() + 4;
        int nrows = t->model() ? t->model()->rowCount() : 0;
        if (dynamic_cast<GbQtAskModel *>(t->model())) {
            /* rows all of one height, counted rather than walked: an asking
               table may say a million */
            natural += (int)qMin<long long>((long long)nrows * t->verticalHeader()->defaultSectionSize(), 100000);
        } else {
            for (int r = 0; r < nrows; r++) {
                natural += t->rowHeight(r);
            }
        }
        if (t->horizontalScrollBar()->maximum() > 0) {
            natural += t->horizontalScrollBar()->sizeHint().height();
        }
    } else if (k->kind == "image") {
        QLabel *l = static_cast<QLabel *>(k->body);
        QSize own = l->property("gb_image_size").toSize();
        QPixmap px;
        if (own.isValid() && own.width() > 0) {
            double s = qMin(1.0, (double)(width - 8) / own.width());
            s = qMin(s, (double)room / qMax(1, own.height()));
            natural = qMax(1, (int)(own.height() * s));
        }
    }
    int body = qMin(natural, room);
    k->body->setVisible(!k->collapsed);
    if (!k->collapsed) {
        k->body->setFixedHeight(body);
    }
    if (k->grip) {
        k->grip->setVisible(!k->collapsed);
    }
    k->height = header + (k->collapsed ? 0 : body + grip);
    k->frame->setFixedSize(width, k->height);
    if (k->kind == "image") {
        QLabel *l = static_cast<QLabel *>(k->body);
        QVariant src = l->property("gb_image");
        QImage img = src.value<QImage>();
        if (!img.isNull()) {
            l->setPixmap(QPixmap::fromImage(img.scaled(width - 8, qMax(1, body),
                                                       Qt::KeepAspectRatio,
                                                       Qt::SmoothTransformation)));
        }
    }
}

/* Where every block sits now. Only the first visible line's geometry is
 * trustworthy in a QPlainTextEdit (it lays out lazily and by lines); the rest
 * is accumulated from there, which is how its own gutter example paints. */
void GbQtSourceEdit::placeBlocks() {
    if (m_blocks.isEmpty()) {
        return;
    }
    for (GbQtBlock *k : m_blocks) {
        k->frame->setProperty("gb_placed", false);
    }
    int vh = viewport()->height();
    int vw = viewport()->width();
    QTextBlock b = firstVisibleBlock();
    qreal top = b.isValid() ? blockBoundingGeometry(b).translated(contentOffset()).top() : 0;
    while (b.isValid() && top <= vh) {
        qreal h = blockBoundingRect(b).height();
        if (b.isVisible()) {
            qreal base = m_blockLayout->baseRect(b).height();
            qreal y = top + base;
            bool covered = false;
            for (GbQtBlock *k : m_blocks) {
                if (k->end.block() != b) {
                    continue;
                }
                qreal at;
                if (k->covers && !covered) {
                    covered = true;
                    at = top;
                    y = qMax(y, top + (qreal)k->height);
                } else {
                    at = y;
                    y += k->height;
                }
                k->frame->setGeometry(0, (int)at, vw, k->height);
                k->frame->setProperty("gb_placed", true);
            }
        }
        top += h;
        b = b.next();
    }
    for (GbQtBlock *k : m_blocks) {
        bool placed = k->frame->property("gb_placed").toBool();
        QRect g = k->frame->geometry();
        k->frame->setVisible(placed && g.bottom() >= 0 && g.top() < vh);
        if (k->covers && placed) {
            k->frame->raise();
        }
    }
}

/* A block whose line was deleted, or emptied, has its two cursors meet. */
void GbQtSourceEdit::dropGoneBlocks() {
    for (int i = m_blocks.size() - 1; i >= 0; i--) {
        GbQtBlock *k = m_blocks[i];
        if (!k->wasEmpty && k->start.position() == k->end.position()) {
            k->frame->hide();
            k->frame->deleteLater();   /* its handler may be running */
            delete k;
            m_blocks.remove(i);
        }
    }
}

/* Hide what the folds say, and nothing else. Returns whether a line's
 * visibility changed, which is the only time the layout must be told. */
bool GbQtSourceEdit::applyFolds() {
    QTextDocument *d = document();
    QSet<int> hide;
    for (const Fold &f : m_folds) {
        int from = f.from.blockNumber(), to = f.to.blockNumber();
        for (int n = from + 1; n <= to; n++) {
            hide.insert(n);
        }
    }
    bool changed = false;
    for (QTextBlock b = d->begin(); b.isValid(); b = b.next()) {
        bool want = !hide.contains(b.blockNumber());
        if (b.isVisible() != want) {
            b.setVisible(want);
            changed = true;
        }
    }
    if (changed) {
        /* A caret on a line that is now hidden would be typed into unseen:
         * it moves to the start of its fold's first line. Measured to leave
         * the undo stack alone, as any caret move does. */
        QTextCursor c = textCursor();
        if (!c.block().isVisible()) {
            for (const Fold &f : m_folds) {
                int n = c.blockNumber();
                if (n > f.from.blockNumber() && n <= f.to.blockNumber()) {
                    QTextCursor m(f.from.block());
                    setTextCursor(m);
                    break;
                }
            }
        }
    }
    return changed;
}

void GbQtSourceEdit::relayoutBlocks() {
    QTextDocument *d = document();
    d->markContentsDirty(0, d->characterCount());
    /* THE SCROLLBAR'S RANGE IS RECOMPUTED ONLY WHEN THE LAYOUT SAYS ITS SIZE
     * CHANGED, which QPlainTextDocumentLayout says only when the line count
     * does -- and a block adds height, not lines. Measured: with blocks under
     * lines 2-10, caret_to(40) scrolled six lines and line 40 was below the
     * view, unreachable. Saying so here makes QPlainTextEdit walk the heights
     * again (they include the blocks). */
    emit m_blockLayout->documentSizeChanged(m_blockLayout->documentSize());
    viewport()->update();
    placeBlocks();
}

void GbQtSourceEdit::wireBlocks() {
    if (m_blocksWired) {
        return;
    }
    m_blocksWired = true;
    connect(this, &QPlainTextEdit::updateRequest, this,
            [this](const QRect &, int) { placeBlocks(); });
    connect(document(), &QTextDocument::contentsChange, this,
            [this](int, int, int) {
                int before = m_blocks.size();
                dropGoneBlocks();
                bool folds = !m_folds.isEmpty() && applyFolds();
                if (folds || before != m_blocks.size()) {
                    relayoutBlocks();
                } else {
                    placeBlocks();
                }
            });
}

static int alignment_from_text(const char *align);
static const char *alignment_text(int flags);

/* What a block shows, as bytes: two items with the same key show the same
 * thing, so a replace keeps the widget (no flicker, and no cost). An image
 * named by path is keyed by its file's bytes, so a rerun that rewrote the
 * same file is a change. */
static QByteArray block_key(const GbUiBlockItem *it, QByteArray *image_bytes) {
    QByteArray key;
    key += it->kind; key += '\x1f';
    key += it->title ? it->title : ""; key += '\x1f';
    key += QByteArray::number(it->max_height); key += '\x1f';
    key += it->no_header ? "h0" : "h1"; key += '\x1f';
    key += it->tone ? it->tone : "plain"; key += '\x1f';
    key += it->resizable ? "r1" : "r0"; key += '\x1f';
    for (int a = 0; a < it->action_count; a++) {
        key += it->action_ids[a]; key += '\x1e'; key += it->action_labels[a]; key += '\x1e';
    }
    key += '\x1f';
    if (it->aligns) {
        for (int c = 0; c < it->columns; c++) {
            key += it->aligns[c]; key += ',';
        }
    }
    key += '\x1f';
    if (strcmp(it->kind, "table") == 0 && it->ask) {
        /* the function and the columns, not the count: a new count keeps the
           widget (and where it is scrolled) and asks again */
        key += "ask:"; key += it->ask; key += '\x1f';
        key += "rowask:"; key += it->ask_row_name ? it->ask_row_name : ""; key += '\x1f';
        key += "colask:"; key += it->ask_column_name ? it->ask_column_name : ""; key += '\x1f';
        key += "alignask:"; key += it->ask_row_align ? it->ask_row_align : ""; key += '\x1f';
        if (it->cells) {
            for (int c = 0; c < it->columns; c++) {
                key += it->cells[c]; key += '\x1e';
            }
        } else {
            /* asked columns: a new count is a new widget, as columns are */
            key += "cols:"; key += QByteArray::number(it->columns);
        }
    } else if (strcmp(it->kind, "table") == 0) {
        key += QByteArray::number(it->columns); key += '\x1f';
        key += QByteArray::number(it->rows); key += '\x1f';
        key += QByteArray::number(it->more_rows); key += '\x1f';
        int n = it->columns * (it->rows + 1);
        for (int i = 0; i < n; i++) {
            key += it->cells[i]; key += '\x1e';
        }
        key += '\x1f';
        for (int r = 0; it->row_names && r < it->rows; r++) {
            key += it->row_names[r]; key += '\x1e';
        }
        key += '\x1f';
        for (int r = 0; it->row_aligns && r < it->rows; r++) {
            key += it->row_aligns[r]; key += ',';
        }
    } else if (strcmp(it->kind, "image") == 0 && !it->image_bytes) {
        QFile f(QString::fromUtf8(it->text));
        if (f.open(QIODevice::ReadOnly)) {
            *image_bytes = f.readAll();
        }
        key += QByteArray(it->text);
        key += '\x1f';
        key += QCryptographicHash::hash(*image_bytes, QCryptographicHash::Sha256);
    } else {
        QByteArray content(it->text ? it->text : "", (int)it->text_len);
        if (strcmp(it->kind, "image") == 0) {
            *image_bytes = content;
        }
        key += content;
    }
    return key;
}

/* An image from its bytes: SVG drawn by QtSvg at its own size, anything else
 * by QImage. A null image means the bytes are not one. */
static QImage block_image(const QByteArray &bytes, const char *format,
                          const char *path) {
    bool svg = (format && strcmp(format, "svg") == 0) ||
               (!format && path && QByteArray(path).toLower().endsWith(".svg")) ||
               (!format && !path && (bytes.trimmed().startsWith("<svg") ||
                                     bytes.trimmed().startsWith("<?xml")));
    if (svg) {
#if HAVE_QT_SVG
        QSvgRenderer r(bytes);
        if (!r.isValid()) {
            return QImage();
        }
        QSize own = r.defaultSize();
        if (own.isEmpty()) {
            return QImage();
        }
        /* drawn at twice its size, so scaling it down to the block stays sharp */
        QImage img(own * 2, QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        r.render(&p);
        p.end();
        img.setDevicePixelRatio(2);
        return img;
#else
        return QImage();
#endif
    }
    QImage img;
    img.loadFromData(bytes);
    return img;
}

/* A TABLE BLOCK'S ROW HEADER AND CORNER (Studio's ask, 2026-11-30, Matthew's
 * choice (a)): the rows numbered, or named, down the left, and the button
 * where the two headers meet raising the block event as "corner" -- Studio
 * turns a table between wide and tall with it, transposing it itself. Qt's
 * corner selects everything; that is taken off, since a press now means the
 * other thing. The button is the view's one QAbstractButton (Qt's private
 * QTableCornerButton): found by that rather than by its class name. */
static void block_table_corner(GbQtSourceEdit *e, GbQtBlock *k, QTableView *t) {
    t->verticalHeader()->setVisible(true);
    t->setCornerButtonEnabled(true);
    QAbstractButton *corner = t->findChild<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly);
    if (!corner) {
        return;
    }
    QObject::disconnect(corner, nullptr, t, nullptr);
    QObject::connect(corner, &QAbstractButton::clicked, e,
                     [e, id = k->id]() { e->fireBlock(id, "corner", QString()); });
    corner->setObjectName("gb_block_corner");
}

/* One block's widget: a header (the collapse control and the title) over a
 * body of its kind. Children of the viewport, so they inherit its palette. */
static bool block_build(GbQtSourceEdit *e, GbQtBlock *k, const GbUiBlockItem *it,
                        const QByteArray &image_bytes, char *err, size_t err_size) {
    GbQtBlockFrame *frame = new GbQtBlockFrame(e->viewport());
    frame->setFrameShape(QFrame::NoFrame);
    QVBoxLayout *lay = new QVBoxLayout(frame);
    lay->setContentsMargins(4, 0, 4, 0);
    lay->setSpacing(0);
    QWidget *head = new QWidget(frame);
    QHBoxLayout *hl = new QHBoxLayout(head);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(4);
    QToolButton *toggle = new QToolButton(head);
    toggle->setAutoRaise(true);
    toggle->setArrowType(k->collapsed ? Qt::RightArrow : Qt::DownArrow);
    toggle->setFocusPolicy(Qt::NoFocus);
    QLabel *title = new QLabel(QString::fromUtf8(it->title ? it->title : ""), head);
    hl->addWidget(toggle);
    hl->addWidget(title, 1);
    /* ITS ACTIONS, buttons at the right of the header (Studio, 2026-12-08:
     * an "Open Table" on a table under its section): each press is the
     * block event `act` with the action's id as its target */
    for (int a = 0; a < it->action_count; a++) {
        QToolButton *act = new QToolButton(head);
        act->setText(QString::fromUtf8(it->action_labels[a]));
        act->setAutoRaise(true);
        act->setFocusPolicy(Qt::NoFocus);
        act->setObjectName(QStringLiteral("gb_block_act:") + QString::fromUtf8(it->action_ids[a]));
        QObject::connect(act, &QToolButton::clicked, e,
                         [e, id = k->id, target = QString::fromUtf8(it->action_ids[a])]() {
                             e->fireBlock(id, "act", target);
                         });
        hl->addWidget(act);
    }
    lay->addWidget(head);
    k->headed = !it->no_header;
    head->setVisible(k->headed);
    k->head = head;
    k->titleLabel = title;
    GbQtBlockClicker *hc = new GbQtBlockClicker();
    hc->edit = e;
    hc->id = k->id;
    hc->action = "title";
    hc->setParent(head);
    head->installEventFilter(hc);
    QWidget *body = nullptr;
    QFont mono = e->font();
    if (strcmp(it->kind, "text") == 0) {
        QPlainTextEdit *t = new QPlainTextEdit(frame);
        t->setReadOnly(true);
        t->setLineWrapMode(QPlainTextEdit::NoWrap);
        t->setFont(mono);
        t->setFrameShape(QFrame::NoFrame);
        t->setPlainText(QString::fromUtf8(it->text ? it->text : "", (int)it->text_len));
        body = t;
    } else if (strcmp(it->kind, "markdown") == 0) {
        QTextBrowser *b = new QTextBrowser(frame);
        b->setOpenLinks(false);
        b->setOpenExternalLinks(false);
        b->setFrameShape(QFrame::NoFrame);
        b->setMarkdown(QString::fromUtf8(it->text ? it->text : "", (int)it->text_len));
        QObject::connect(b, &QTextBrowser::anchorClicked, e,
                         [e, id = k->id](const QUrl &u) {
                             e->fireBlock(id, "link", u.toString());
                         });
        body = b;
    } else if (strcmp(it->kind, "table") == 0 && it->ask) {
        /* the asking model a `table x to ask` part has: Qt asks for the cells
           it shows, so the cost is the viewport and not the table */
        QTableView *t = new QTableView(frame);
        GbQtAskModel *m = new GbQtAskModel();
        m->setParent(t);
        m->cell_fn = QByteArray(it->ask);
        m->block_id = k->id.toUtf8();
        if (it->cells) {
            for (int c = 0; c < it->columns; c++) {
                m->headers << QString::fromUtf8(it->cells[c]);
                if (it->aligns) {
                    m->aligns.insert(c, alignment_from_text(it->aligns[c]));
                }
            }
        } else {
            m->cols = it->columns;
            if (it->ask_column_name) {
                m->col_fn = QByteArray(it->ask_column_name);
            }
        }
        m->rows = it->rows;
        if (it->ask_row_name) {
            m->row_fn = QByteArray(it->ask_row_name);
        }
        if (it->ask_row_align) {
            m->row_align_fn = QByteArray(it->ask_row_align);
        }
        t->setModel(m);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setSortingEnabled(false);
        t->setFrameShape(QFrame::NoFrame);
        block_table_corner(e, k, t);
        body = t;
    } else if (strcmp(it->kind, "table") == 0) {
        QTableWidget *t = new QTableWidget(it->rows + (it->more_rows > 0 ? 1 : 0),
                                           it->columns, frame);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setFrameShape(QFrame::NoFrame);
        block_table_corner(e, k, t);
        QStringList heads;
        for (int c = 0; c < it->columns; c++) {
            heads << QString::fromUtf8(it->cells[c]);
        }
        t->setHorizontalHeaderLabels(heads);
        for (int r = 0; r < it->rows; r++) {
            for (int c = 0; c < it->columns; c++) {
                t->setItem(r, c, new QTableWidgetItem(
                                     QString::fromUtf8(it->cells[(r + 1) * it->columns + c])));
            }
        }
        if (it->row_names) {
            QStringList names;
            for (int r = 0; r < it->rows; r++) {
                names << QString::fromUtf8(it->row_names[r]);
            }
            t->setVerticalHeaderLabels(names);
        }
        if (it->more_rows > 0) {
            /* the note is not a row, so it has no number or name */
            t->setVerticalHeaderItem(it->rows, new QTableWidgetItem(QString()));
            if (it->columns > 1) {   /* Qt warns on a span of one cell */
                t->setSpan(it->rows, 0, 1, it->columns);
            }
            t->setItem(it->rows, 0, new QTableWidgetItem(
                QString("%1 more row%2 not shown").arg(it->more_rows).arg(it->more_rows == 1 ? "" : "s")));
        }
        if (it->aligns) {
            for (int c = 0; c < it->columns; c++) {
                Qt::Alignment flags = Qt::Alignment(alignment_from_text(it->aligns[c]));
                if (QTableWidgetItem *h = t->horizontalHeaderItem(c)) {
                    h->setTextAlignment(flags);
                }
                for (int r = 0; r < it->rows; r++) {
                    t->item(r, c)->setTextAlignment(flags);
                }
            }
        }
        if (it->row_aligns) {
            /* by row: the tall view, where a row is one field */
            for (int r = 0; r < it->rows; r++) {
                Qt::Alignment flags = Qt::Alignment(alignment_from_text(it->row_aligns[r]));
                for (int c = 0; c < it->columns; c++) {
                    t->item(r, c)->setTextAlignment(flags);
                }
            }
        }
        t->resizeColumnsToContents();
        body = t;
    } else if (strcmp(it->kind, "image") == 0) {
        QImage img = block_image(image_bytes, it->format, it->image_bytes ? nullptr : it->text);
        if (img.isNull()) {
            delete frame;
            say(err, err_size,
                QByteArray("block `") + it->id + "`: " +
                    (image_bytes.isEmpty() && !it->image_bytes
                         ? QByteArray("the image file `") + it->text + "` could not be read"
                         : QByteArray("its bytes are not an image Qt can read (PNG, JPEG or SVG)")));
            return false;
        }
        QLabel *l = new QLabel(frame);
        l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        l->setProperty("gb_image", img);
        l->setProperty("gb_image_size", img.size() / img.devicePixelRatio());
        body = l;
    }
    lay->addWidget(body);
    if (it->resizable) {
        GbQtBlockGrip *grip = new GbQtBlockGrip(frame);
        grip->edit = e;
        grip->block = k;
        lay->addWidget(grip);
        k->grip = grip;
    }
    k->frame = frame;
    k->body = body;
    k->toggle = toggle;
    GbQtBlockClicker *cl = new GbQtBlockClicker();
    cl->edit = e;
    cl->id = k->id;
    QAbstractScrollArea *sa = qobject_cast<QAbstractScrollArea *>(body);
    QWidget *target = sa ? sa->viewport() : body;
    cl->setParent(target);
    target->installEventFilter(cl);
    QObject::connect(toggle, &QToolButton::clicked, e,
                     [e, id = k->id]() { e->fireBlock(id, "collapse", QString()); });
    e->paintBlockFrame(k);
    frame->show();
    return true;
}

extern "C" int gb_qt_blocks_set(void *window, const char *name,
                                const GbUiBlockItem *items, int count,
                                char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    QTextDocument *d = e->document();
    /* checked whole before anything changes, so a refusal leaves the old set.
     * Ids are unique here as well as in ui.c: two blocks under one id would
     * be one widget freed twice (a perturbation that let them through
     * crashed with SIGSEGV). */
    QSet<QString> seen;
    for (int i = 0; i < count; i++) {
        QString id = QString::fromUtf8(items[i].id ? items[i].id : "");
        if (id.isEmpty() || seen.contains(id)) {
            say(err, err_size, QByteArray("two blocks are called `") +
                                   (items[i].id ? items[i].id : "") +
                                   "`; an id names one block");
            return 0;
        }
        seen.insert(id);
    }
    for (int i = 0; i < count; i++) {
        if (items[i].line < 1 || items[i].line > d->blockCount()) {
            say(err, err_size,
                QByteArray("block `") + items[i].id + "` is on line " +
                    QByteArray::number(items[i].line) + ", and `" + name + "` has " +
                    QByteArray::number(d->blockCount()) + " line" +
                    (d->blockCount() == 1 ? "" : "s"));
            return 0;
        }
    }
    e->wireBlocks();
    QHash<QString, GbQtBlock *> old;
    for (GbQtBlock *k : e->m_blocks) {
        old.insert(k->id, k);
    }
    QVector<GbQtBlock *> next;
    for (int i = 0; i < count; i++) {
        const GbUiBlockItem *it = &items[i];
        QByteArray image_bytes;
        QByteArray key = block_key(it, &image_bytes);
        QString id = QString::fromUtf8(it->id);
        GbQtBlock *k = old.value(id, nullptr);
        if (k && k->key != key) {
            /* OUT OF m_blocks BEFORE IT IS FREED: the cursor moves below make
             * the document lay itself out again, which asks extraFor for every
             * block in m_blocks, so a replaced block left there was read after
             * its delete. Windows' heap made that a crash in 21 runs of 30
             * (tests/qt/blocks_probe.cpp, 2026-11-14); glibc's had hidden it. */
            e->m_blocks.removeOne(k);
            k->frame->hide();
            k->frame->deleteLater();
            delete k;
            old.remove(id);
            k = nullptr;
        }
        if (!k) {
            k = new GbQtBlock();
            k->id = id;
            k->kind = QString::fromUtf8(it->kind);
            k->key = key;
            k->collapsed = it->collapsed != 0;
            k->maxHeight = it->max_height;
            k->tone = QString::fromUtf8(it->tone ? it->tone : "plain");
            if (!block_build(e, k, it, image_bytes, err, err_size)) {
                delete k;
                /* what was built in this call goes; the rest stays as it was */
                for (GbQtBlock *n : next) {
                    if (!old.contains(n->id)) {
                        n->frame->deleteLater();
                        delete n;
                    }
                }
                return 0;
            }
        } else {
            old.remove(id);
            /* kept, but painted again: the theme may have changed since */
            e->paintBlockFrame(k);
            /* and an asking table asks again, at its new count: sending the
               block is how "the data changed" is said */
            if (k->kind == "table") {
                QTableView *tv = static_cast<QTableView *>(k->body);
                if (GbQtAskModel *m = dynamic_cast<GbQtAskModel *>(tv->model())) {
                    m->set_rows(it->rows);
                }
            }
        }
        QTextBlock b = d->findBlockByNumber(it->line - 1);
        k->start = QTextCursor(b);
        k->end = QTextCursor(b);
        k->end.setPosition(b.position() + b.length() - 1);
        k->wasEmpty = b.length() <= 1;
        k->covers = it->covers != 0;
        k->collapsed = it->collapsed != 0;
        k->toggle->setArrowType(k->collapsed ? Qt::RightArrow : Qt::DownArrow);
        e->measureBlock(k);
        next.append(k);
    }
    /* the new set first, so no layout between here and the end can reach a
     * block about to be freed */
    e->m_blocks = next;
    for (GbQtBlock *k : old) {   /* ids no longer sent */
        k->frame->hide();
        k->frame->deleteLater();
        delete k;
    }
    e->relayoutBlocks();
    return 1;
}

extern "C" int gb_qt_blocks_get(void *window, const char *name,
                                GbUiBlockInfo *out, int max, char *err,
                                size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return -1;
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    e->placeBlocks();
    int n = 0;
    for (GbQtBlock *k : e->m_blocks) {
        if (n >= max) {
            break;
        }
        out[n].id = dup_qbytes(k->id.toUtf8());
        out[n].kind = dup_qbytes(k->kind.toUtf8());
        out[n].line = k->end.blockNumber() + 1;
        out[n].height = k->height;
        out[n].visible = k->frame->isVisible() ? 1 : 0;
        out[n].collapsed = k->collapsed ? 1 : 0;
        out[n].tone = dup_qbytes(k->tone.toUtf8());
        if (k->kind == "table") {
            /* each column as Qt draws its first row's cell, as ui.alignment
               asks of Qt rather than of what was sent */
            QTableView *tv = static_cast<QTableView *>(k->body);
            QAbstractItemModel *m = tv->model();
            QByteArray al;
            /* at most 200, a held table's most: an asking table's columns
               may be a million (measured: the whole list was 106 MB) */
            for (int c = 0; m && c < m->columnCount() && c < 200; c++) {
                /* the model's own answer for the first row's cell, which is
                   what Qt draws, whichever model it is */
                QVariant v = m->rowCount() ? m->data(m->index(0, c), Qt::TextAlignmentRole) : QVariant();
                if (!v.isValid()) {
                    if (QTableWidget *tw = qobject_cast<QTableWidget *>(tv)) {
                        QTableWidgetItem *h = tw->horizontalHeaderItem(c);
                        v = h ? QVariant(h->textAlignment()) : QVariant();
                    }
                }
                al += c ? "," : "";
                al += alignment_text(v.isValid() ? v.toInt() : 0);
            }
            out[n].align = dup_qbytes(al);
            /* the column headings and the rows' alignment as Qt draws them */
            QByteArray cn, ra;
            for (int c = 0; m && c < m->columnCount() && c < 20; c++) {
                cn += m->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString().toUtf8();
                cn += '\x1f';
            }
            for (int r = 0; m && r < m->rowCount() && r < 20 && m->columnCount() > 0; r++) {
                QVariant v = m->data(m->index(r, 0), Qt::TextAlignmentRole);
                ra += alignment_text(v.isValid() ? v.toInt() : 0);
                ra += '\x1f';
            }
            out[n].column_names = dup_qbytes(cn);
            out[n].row_align = dup_qbytes(ra);
            out[n].column_count = m ? m->columnCount() : 0;
            /* the row header as Qt draws it: what its model answers, and
               nothing where the header is hidden */
            if (!tv->verticalHeader()->isHidden()) {
                QByteArray rn;
                for (int r = 0; m && r < m->rowCount() && r < 20; r++) {
                    rn += m->headerData(r, Qt::Vertical, Qt::DisplayRole).toString().toUtf8();
                    rn += '\x1f';
                }
                out[n].row_names = dup_qbytes(rn);
            }
        }
        out[n].covers = k->covers ? 1 : 0;
        out[n].max_height = k->maxHeight;
        n++;
    }
    return e->m_blocks.size();
}

extern "C" int gb_qt_fold_set(void *window, const char *name, const int *from,
                              const int *to, int count, char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    QTextDocument *d = e->document();
    for (int i = 0; i < count; i++) {
        if (from[i] < 1 || to[i] < from[i] || to[i] > d->blockCount()) {
            say(err, err_size,
                QByteArray("the fold ") + QByteArray::number(from[i]) + " to " +
                    QByteArray::number(to[i]) + " is not a range of `" + name +
                    "`'s " + QByteArray::number(d->blockCount()) + " lines");
            return 0;
        }
    }
    e->wireBlocks();
    e->m_folds.clear();
    for (int i = 0; i < count; i++) {
        GbQtSourceEdit::Fold f;
        QTextBlock a = d->findBlockByNumber(from[i] - 1);
        QTextBlock z = d->findBlockByNumber(to[i] - 1);
        f.from = QTextCursor(a);
        f.to = QTextCursor(z);
        f.to.setPosition(z.position() + z.length() - 1);
        e->m_folds.append(f);
    }
    e->applyFolds();
    e->relayoutBlocks();
    return 1;
}

extern "C" int gb_qt_fold_get(void *window, const char *name, int *from, int *to,
                              int max, char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return -1;
    }
    int n = 0;
    for (const GbQtSourceEdit::Fold &f : e->m_folds) {
        if (n < max) {
            from[n] = f.from.blockNumber() + 1;
            to[n] = f.to.blockNumber() + 1;
        }
        n++;
    }
    return n;
}

/* A real press and release on the text of the link to `target` in `tb`, so
 * QTextBrowser itself decides it was a link (anchorClicked). 0 when there is
 * no such link. */
static bool press_link(QTextBrowser *tb, const char *target) {
    QTextDocument *doc = tb->document();
    QPoint at;
    bool found = false;
    for (QTextBlock b = doc->begin(); b.isValid() && !found; b = b.next()) {
        for (QTextBlock::iterator f = b.begin(); !f.atEnd(); ++f) {
            QTextFragment fr = f.fragment();
            if (fr.charFormat().isAnchor() &&
                fr.charFormat().anchorHref() == QString::fromUtf8(target ? target : "")) {
                QTextCursor c(doc);
                c.setPosition(fr.position() + qMax(0, fr.length() / 2));
                at = tb->cursorRect(c).center();
                found = true;
                break;
            }
        }
    }
    if (!found) {
        return false;
    }
    QWidget *on = tb->viewport();
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), on->mapToGlobal(QPointF(at)),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), on->mapToGlobal(QPointF(at)),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(on, &press);
    QApplication::sendEvent(on, &release);
    return true;
}

extern "C" int gb_qt_link_press(void *window, const char *name, const char *target,
                                char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr) : nullptr;
    QTextBrowser *tb = qobject_cast<QTextBrowser *>(o);
    if (!tb) {
        say(err, err_size, QByteArray("`") + name + "` is not a `markdown` part");
        return 0;
    }
    if (!press_link(tb, target)) {
        say(err, err_size, QByteArray("`") + name + "` has no link to `" +
                               (target ? target : "") + "`");
        return 0;
    }
    return 1;
}

/* DRIVING A BLOCK, for a fixture: a real press on its body, a real click on
 * its collapse control, or a real press and release on a link's own text. */
extern "C" int gb_qt_block_press(void *window, const char *name, const char *id,
                                 const char *action, const char *target,
                                 char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    GbQtBlock *k = nullptr;
    for (GbQtBlock *b : e->m_blocks) {
        if (b->id == QString::fromUtf8(id)) {
            k = b;
        }
    }
    if (!k) {
        say(err, err_size, QByteArray("`") + name + "` has no block `" + id + "`");
        return 0;
    }
    if (strcmp(action, "collapse") == 0) {
        k->toggle->click();
        return 1;
    }
    QAbstractScrollArea *sa = qobject_cast<QAbstractScrollArea *>(k->body);
    QWidget *on = sa ? sa->viewport() : k->body;
    QPoint at(4, 4);
    if (strcmp(action, "resize") == 0) {
        /* a real drag on the grip, by `target` pixels (negative is shorter) */
        if (!k->grip) {
            say(err, err_size, QByteArray("block `") + id + "` is not `resizable`");
            return 0;
        }
        bool okn = false;
        int dy = QByteArray(target ? target : "").toInt(&okn);
        if (!okn) {
            say(err, err_size, QByteArray("a resize is pressed with the pixels to drag, as text: \"120\" or \"-40\""));
            return 0;
        }
        /* EACH EVENT MADE JUST BEFORE IT IS SENT: Qt 6 keeps a pointer's
           point per device, so a move made before the press was sent moved
           the press too, and the drag measured nothing (measured) */
        QWidget *g = k->grip;
        QPointF a(2, 2), b(2, 2 + dy);
        {
            QMouseEvent press(QEvent::MouseButtonPress, a, g->mapToGlobal(a), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(g, &press);
        }
        {
            QMouseEvent move(QEvent::MouseMove, b, g->mapToGlobal(b), Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QApplication::sendEvent(g, &move);
        }
        {
            QMouseEvent release(QEvent::MouseButtonRelease, b, g->mapToGlobal(b), Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(g, &release);
        }
        return 1;
    }
    if (strcmp(action, "corner") == 0) {
        QAbstractButton *corner = k->body ? k->body->findChild<QAbstractButton *>("gb_block_corner") : nullptr;
        if (!corner) {
            say(err, err_size, QByteArray("block `") + id + "` is not a table, so it has no corner");
            return 0;
        }
        on = corner;
        at = corner->rect().center();
    } else if (strcmp(action, "act") == 0) {
        QToolButton *act = k->head ? k->head->findChild<QToolButton *>(
                                         QStringLiteral("gb_block_act:") + QString::fromUtf8(target ? target : ""))
                                   : nullptr;
        if (!act) {
            say(err, err_size, QByteArray("block `") + id + "` has no action `" + (target ? target : "") + "`");
            return 0;
        }
        on = act;
        at = act->rect().center();
    } else if (strcmp(action, "title") == 0) {
        if (!k->headed) {
            say(err, err_size, QByteArray("block `") + id + "` has `header: false`, so it has no title bar");
            return 0;
        }
        /* on the title's own text: a label takes no press, so it reaches the bar */
        on = k->titleLabel;
    } else if (strcmp(action, "link") == 0) {
        QTextBrowser *tb = qobject_cast<QTextBrowser *>(k->body);
        if (!tb) {
            say(err, err_size, QByteArray("block `") + id + "` is not markdown, so it has no links");
            return 0;
        }
        if (!press_link(tb, target)) {
            say(err, err_size, QByteArray("block `") + id + "` has no link to `" +
                                   (target ? target : "") + "`");
            return 0;
        }
        return 1;
    } else if (strcmp(action, "click") != 0) {
        say(err, err_size, QByteArray("`") + action + "` is not a block action; "
                           "the actions are click, collapse, link, title, resize, corner and act");
        return 0;
    }
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), on->mapToGlobal(QPointF(at)),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), on->mapToGlobal(QPointF(at)),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(on, &press);
    QApplication::sendEvent(on, &release);
    return 1;
}

/* ---- POSITIONS IN A TEXT EDITOR (§0.32, §0.36) ----------------------------
 *
 * COLUMNS COUNT CODEPOINTS, as `len`, `mid` and `regex` do, so a match found in
 * gBASIC goes straight into `ui.select_text`. Qt counts UTF-16 units, which
 * differ after an astral character (an emoji is two), so the conversion lives
 * here, once. */
static int codepoints_before(const QString &text, int units) {
    int n = 0;
    for (int i = 0; i < units && i < text.size(); i++) {
        if (!(text.at(i).isLowSurrogate() && i > 0 && text.at(i - 1).isHighSurrogate())) {
            n++;
        }
    }
    return n;
}

static int units_for(const QString &text, int codepoints) {
    int i = 0;
    for (int n = 0; n < codepoints && i < text.size(); n++) {
        i += (text.at(i).isHighSurrogate() && i + 1 < text.size() &&
              text.at(i + 1).isLowSurrogate()) ? 2 : 1;
    }
    return i;
}

/* A 1-BASED (line, column) TO A DOCUMENT POSITION, the one resolver `ui.caret_to`,
 * `ui.select_text`, `ui.replace_text` and `ui.highlight_text` share.
 *
 * A LINE PAST THE END IS REFUSED, not clamped: a program working from a stale
 * model of the document should be told so, and clamping would land on the
 * wrong line looking right. The message carries the real length.
 *
 * A COLUMN PAST ITS LINE CLAMPS to the line's end, where a person pressing End
 * would land: a position just past the last character is ordinary. The clamp
 * is ours -- measured (§0.32), `movePosition(Right, n)` walks across lines. */
static bool text_position(QPlainTextEdit *e, int line, int column, int *at,
                          char *err, size_t err_size) {
    if (line < 1 || column < 1) {
        say(err, err_size,
            "a line and a column both start at 1 -- the same numbering a "
            "diagnostic and `ui.mark` use");
        return false;
    }
    QTextBlock block = e->document()->findBlockByNumber(line - 1);
    if (!block.isValid()) {
        char buf[128];
        snprintf(buf, sizeof(buf),
                 "that line is past the end -- this editor holds %d",
                 e->document()->blockCount());
        say(err, err_size, buf);
        return false;
    }
    QString text = block.text();
    int units = units_for(text, column - 1);
    *at = block.position() + units;
    return true;
}

/* A DOCUMENT POSITION BACK TO (line, column), for every reader. */
static void text_line_column(QPlainTextEdit *e, int at, int *line, int *column) {
    QTextBlock block = e->document()->findBlock(at);
    *line = block.blockNumber() + 1;
    *column = codepoints_before(block.text(), at - block.position()) + 1;
}

static QPlainTextEdit *text_editor_named(void *window, const char *name,
                                         const char *what, char *err,
                                         size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return nullptr;
    }
    QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o);
    if (!e) {
        say(err, err_size,
            QByteArray("only a `source` or a `memo` ") + what + ", and `" +
                name + "` is neither");
        return nullptr;
    }
    return e;
}

/* THE POINTER RESTED ON A LINE AND COLUMN, for a program driving itself:
 * the ToolTip event Qt sends after its delay, sent at once, a pixel or two
 * into the character there. Answers the tip the hover handler showed, ""
 * for none. */
extern "C" char *gb_qt_hover(void *window, const char *name, int line, int column, char *err,
                             size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "has text to hover", err, err_size);
    if (!e) {
        return nullptr;
    }
    if (!e->viewport()->property("_gb_hover").toBool()) {
        say(err, err_size, QByteArray("`") + name + "` has no `on " + name + ".hover` handler");
        return nullptr;
    }
    int at = 0;
    if (!text_position(e, line, column, &at, err, err_size)) {
        return nullptr;
    }
    QTextCursor c(e->document());
    c.setPosition(at);
    QRect r = e->cursorRect(c);
    /* MIDWAY TO THE NEXT CHARACTER, not a fixed two pixels in from the left.
     * Qt maps a point back to a cursor with CursorBetweenCharacters -- the
     * NEAREST boundary -- so the target must be in the left half of the cell
     * it names. `left() + 2` is in that half for a wide font and past the
     * middle of a narrow one: measured on win11 2026-12-16, where the system
     * fixed font is Courier New, `ui.hover(w, "ed", 1, 3)` reported column 4,
     * while on Linux's wider DejaVu Sans Mono the same code reports 3. A verb
     * that is given a column and answers a different one is wrong on both
     * platforms; it simply could not be seen on one.
     *
     * The next character's own rect gives the width, whatever the font and
     * whatever the character -- an emoji's cell is not the font's advance, and
     * this fixture hovers past one deliberately. Where there is no next
     * position on this line, two pixels is still inside the last cell. */
    int x = r.left() + 2;
    QTextCursor nxt(e->document());
    nxt.setPosition(at);
    if (!nxt.atBlockEnd()) {
        nxt.movePosition(QTextCursor::NextCharacter);
        QRect r2 = e->cursorRect(nxt);
        if (r2.top() == r.top() && r2.left() > r.left()) {
            /* A QUARTER IN, NOT THE MIDDLE. The middle is the one point Qt has
             * to break a tie at -- it is equidistant from both boundaries --
             * and it rounded the other way for a wide cell: with `/ 2` the
             * emoji check went from 14 to 15 on Linux while fixing Windows's
             * column 3. A quarter is unambiguously in the left half for every
             * cell width, down to a cell so narrow the quarter is zero, where
             * the left edge is the right answer anyway. */
            x = r.left() + (r2.left() - r.left()) / 4;
        }
    }
    QPoint p(x, r.center().y());
    QHelpEvent ev(QEvent::ToolTip, p, e->viewport()->mapToGlobal(p));
    g_hover_tip.clear();
    g_hover_tipped = false;
    QApplication::sendEvent(e->viewport(), &ev);
    return strdup(g_hover_tipped ? g_hover_tip.toUtf8().constData() : "");
}

/* WHERE THE CARET IS, AND PUTTING IT SOMEWHERE (§0.32) -- asked for by the
 * gBASIC Studio session with the use that justifies it: *"stopped at line 7 --
 * put the caret there to see why"*, which is the difference between an editor
 * you can look at and one you can use.
 *
 * IT NEEDS A VERB, measured, which is the question §0.23 and §0.29 both had to
 * ask: `textCursor` is NOT a Q_PROPERTY and `textCursor()` is NOT invokable by
 * name (both -1), because it answers a QTextCursor and the by-name route moves
 * QVariants. So this is one of the genuinely unreachable things, like the
 * highlighter and the margin, rather than something a `ui.set` already does.
 *
 * 1-BASED, WHICH IS §0.29's RULE AND NOT A FRESH CHOICE: `blockNumber` and
 * `positionInBlock` are both 0-based, and gBASIC's own diagnostics,
 * `source_outline` and a mark list are all 1-based -- so the +1 lives here,
 * once, and a diagnostic's `line:column` goes straight into `ui.caret_to`
 * with no arithmetic at the call site. That is the whole use.
 *
 * 1 answered, 0 not a text editor, -1 refused (err set). */
extern "C" int gb_qt_caret(void *window, const char *name, int *line,
                           int *column, int *selecting, char *err,
                           size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return -1;
    }
    QPlainTextEdit *e = qobject_cast<QPlainTextEdit *>(o);
    if (!e) {
        return 0;
    }
    QTextCursor c = e->textCursor();
    if (line)   { *line = c.blockNumber() + 1; }
    if (column) { *column = codepoints_before(c.block().text(), c.positionInBlock()) + 1; }
    /* A CARET INSIDE A SELECTION IS ONE END OF A RANGE, so saying so is what
     * keeps the reading unambiguous -- the `principal()` and `ui.dialog`
     * discipline, where an answer that could mean two things is worse than a
     * narrower one. The ANCHOR is deliberately not reported: nobody has asked
     * for it, and a verb answering five numbers when two were wanted is a
     * surface to regret. */
    if (selecting) { *selecting = c.hasSelection() ? 1 : 0; }
    return 1;
}

extern "C" int gb_qt_caret_to(void *window, const char *name, int line,
                              int column, char *err, size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "has a caret", err, err_size);
    if (!e) {
        return 0;
    }
    int at = 0;
    if (!text_position(e, line, column, &at, err, err_size)) {
        return 0;
    }
    QTextCursor c(e->document());
    c.setPosition(at);
    e->setTextCursor(c);
    /* RE-ENTRY (§0.31): MEASURED, `setTextCursor` emits
     * `cursorPositionChanged` exactly once, so a handler may run here and may
     * have reconciled this very editor away. Nothing is touched afterwards --
     * which is the cheapest form of the §0.31 discipline, and is why this
     * function ends on the call rather than reading anything back. */
    return 1;
}

/* ---- SELECTING, REPLACING AND MARKING MATCHES (§0.36) -------------------
 * Asked for by gBASIC Studio's find and replace. Every position goes through
 * `text_position`, so a range and the caret mean the same thing by a column. */

/* Two positions, resolved and ordered; false (err set) when either refuses. */
static bool text_range(QPlainTextEdit *e, const int *span, int *from, int *to,
                       char *err, size_t err_size) {
    if (!text_position(e, span[0], span[1], from, err, err_size) ||
        !text_position(e, span[2], span[3], to, err, err_size)) {
        return false;
    }
    if (*to < *from) {
        say(err, err_size,
            "a range ends before it starts -- give the earlier position first");
        return false;
    }
    return true;
}

extern "C" int gb_qt_select_text(void *window, const char *name, int line,
                                 int column, int line2, int column2, char *err,
                                 size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "holds text to select",
                                          err, err_size);
    if (!e) {
        return 0;
    }
    int from = 0, to = 0;
    int span[4] = {line, column, line2, column2};
    if (!text_range(e, span, &from, &to, err, err_size)) {
        return 0;
    }
    QTextCursor c(e->document());
    c.setPosition(from);
    c.setPosition(to, QTextCursor::KeepAnchor);
    e->setTextCursor(c);
    /* re-entry (§0.31): a handler may run on cursorPositionChanged, so nothing
     * is touched after the call */
    return 1;
}

/* 1 a selection (all six written; *text malloc'd), 0 nothing selected, -1
 * refused. */
extern "C" int gb_qt_selection(void *window, const char *name, int *span,
                               char **text, char *err, size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "holds a selection",
                                          err, err_size);
    if (!e) {
        return -1;
    }
    QTextCursor c = e->textCursor();
    if (!c.hasSelection()) {
        return 0;
    }
    text_line_column(e, c.selectionStart(), &span[0], &span[1]);
    text_line_column(e, c.selectionEnd(), &span[2], &span[3]);
    /* selectedText() writes U+2029 between lines; the document's own text has
     * a line feed, which is what `ui.read` answers */
    QString t = c.selectedText();
    t.replace(QChar(0x2029), QChar('\n'));
    *text = dup_utf8(t);
    return *text ? 1 : -1;
}

/* EDITS AS ONE UNDO STEP. Every span names a range in the text BEFORE this
 * call; they are resolved first, refused if any overlaps another, and applied
 * from last to first so an earlier edit never moves a later one. All inside one
 * beginEditBlock/endEditBlock, so Replace All is undone by one undo. */
extern "C" int gb_qt_replace_text(void *window, const char *name,
                                  const int *spans, const char *const *texts,
                                  size_t n, char *err, size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "holds text to replace",
                                          err, err_size);
    if (!e) {
        return 0;
    }
    if (e->isReadOnly()) {
        say(err, err_size,
            QByteArray("`") + name + "` is read-only, so its text cannot be "
                                     "replaced as an edit");
        return 0;
    }
    std::vector<std::pair<std::pair<int, int>, size_t>> at;
    for (size_t i = 0; i < n; i++) {
        int from = 0, to = 0;
        char why[256];
        why[0] = '\0';
        if (!text_range(e, spans + 4 * i, &from, &to, why, sizeof why)) {
            char buf[320];
            snprintf(buf, sizeof buf, "edit %zu: %s", i + 1, why);
            say(err, err_size, buf);
            return 0;
        }
        at.push_back({{from, to}, i});
    }
    std::sort(at.begin(), at.end());
    for (size_t k = 1; k < at.size(); k++) {
        if (at[k].first.first < at[k - 1].first.second ||
            (at[k].first.first == at[k - 1].first.first)) {
            char buf[160];
            snprintf(buf, sizeof buf,
                     "edits %zu and %zu overlap, so the result would depend on "
                     "their order -- nothing was changed",
                     at[k - 1].second + 1, at[k].second + 1);
            say(err, err_size, buf);
            return 0;
        }
    }
    QTextCursor c(e->document());
    c.beginEditBlock();
    for (size_t k = at.size(); k-- > 0;) {
        c.setPosition(at[k].first.first);
        c.setPosition(at[k].first.second, QTextCursor::KeepAnchor);
        c.insertText(QString::fromUtf8(texts[at[k].second] ? texts[at[k].second] : ""));
    }
    c.endEditBlock();
    return 1;
}

/* EVERY MATCH MARKED, as Qt's extra selections: the whole list replaced per
 * call, as `ui.mark` replaces a category, and [] clears it. */
extern "C" int gb_qt_highlight_text(void *window, const char *name,
                                    const int *spans, size_t n, char *err,
                                    size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "can mark text", err,
                                          err_size);
    if (!e) {
        return 0;
    }
    QList<QTextEdit::ExtraSelection> list;
    QColor shade = e->palette().color(QPalette::Highlight);
    shade.setAlpha(90);
    for (size_t i = 0; i < n; i++) {
        int from = 0, to = 0;
        char why[256];
        why[0] = '\0';
        if (!text_range(e, spans + 4 * i, &from, &to, why, sizeof why)) {
            char buf[320];
            snprintf(buf, sizeof buf, "range %zu: %s", i + 1, why);
            say(err, err_size, buf);
            return 0;
        }
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(e->document());
        sel.cursor.setPosition(from);
        sel.cursor.setPosition(to, QTextCursor::KeepAnchor);
        sel.format.setBackground(shade);
        list.append(sel);
    }
    e->setExtraSelections(list);
    return 1;
}

/* The marked ranges as Qt holds them, 4 ints each (malloc'd), read from the
 * editor's extra selections rather than from what was asked for. */
extern "C" int gb_qt_highlights(void *window, const char *name, int **spans,
                                size_t *n, char *err, size_t err_size) {
    QPlainTextEdit *e = text_editor_named(window, name, "can mark text", err,
                                          err_size);
    if (!e) {
        return 0;
    }
    QList<QTextEdit::ExtraSelection> list = e->extraSelections();
    *n = (size_t)list.size();
    *spans = (int *)malloc(sizeof(int) * 4 * (list.size() ? list.size() : 1));
    if (!*spans) {
        say(err, err_size, "out of memory reading the marked text");
        return 0;
    }
    for (int i = 0; i < list.size(); i++) {
        int *s = *spans + 4 * i;
        text_line_column(e, list[i].cursor.selectionStart(), &s[0], &s[1]);
        text_line_column(e, list[i].cursor.selectionEnd(), &s[2], &s[3]);
    }
    return 1;
}

/* THE CAPTION SHOWN BESIDE A PART (§0.36), read from Qt: the QLabel whose
 * buddy is the part, which QFormLayout::addRow makes and `caption_for` makes
 * in a grid or a box. 1 found (*text malloc'd), 0 none, -1 refused. */
extern "C" int gb_qt_label(void *window, const char *name, char **text,
                           char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!o) {
        say(err, err_size, QByteArray("there is nothing called `") + name +
                               "` in this window");
        return -1;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w || !root->widget) {
        return 0;
    }
    for (QLabel *l : root->widget->findChildren<QLabel *>()) {
        if (l->buddy() == w) {
            *text = dup_utf8(l->text());
            return *text ? 1 : -1;
        }
    }
    return 0;
}

extern "C" int gb_qt_gutter_enable(void *window, const char *name, int numbers,
                                   int marks, char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    e->enableGutter(numbers != 0, marks != 0);
    return 1;
}

/* { line_numbers, marks, width } OR NOTHING AT ALL, which is the distinction
 * `ui.pane`, `ui.dialog` and `principal()` all make for the same reason: a
 * record reading `width: 0` would say a gutter exists and is empty, where the
 * truth is that this `source` has none. */
extern "C" int gb_qt_gutter_info(void *window, const char *name, int *numbers,
                                 int *marks, int *width, char *err,
                                 size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return -1;
    }
    if (!e->hasGutter() || (!e->numbersOn() && !e->marksOn())) {
        return 0;
    }
    if (numbers) { *numbers = e->numbersOn() ? 1 : 0; }
    if (marks)   { *marks = e->marksOn() ? 1 : 0; }
    if (width)   { *width = e->gutterWidth(); }
    return 1;
}

/* PRESS THE MARGIN BESIDE A LINE, which is what makes the click path drivable
 * at all -- the same argument `ui.right_click` (§0.20) and `ui.scroll` (§0.21)
 * rest on, and §0.18's rule that a claim nobody has run is not a claim. It is
 * a product verb rather than a test hook for the reason §0.21 records: Studio's
 * own notes list its scroll and key controllers as the controls it has no way
 * to exercise, and this closes that exception rather than sanctioning another.
 *
 * THE Y COMES FROM THE DOCUMENT, not from a line height: a real press lands at
 * a pixel and the block geometry is what says which pixel a line occupies, so
 * asking the widget is the only answer that stays right when a block is hidden
 * or the font changes. */
extern "C" int gb_qt_gutter_press(void *window, const char *name, int line,
                                  char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    QWidget *g = e->gutterWidget();
    if (!g || !g->isVisible()) {
        say(err, err_size, QByteArray("`source ") + name +
                               "` has no margin to press");
        return 0;
    }
    if (line < 1) {
        say(err, err_size, "line numbers start at 1");
        return 0;
    }
    int y = e->lineTop(line);
    if (y < 0) {
        say(err, err_size, QByteArray("`source ") + name +
                               "` has no such line on screen");
        return 0;
    }
    QPointF p(2.0, (double)y + 1.0);
    QMouseEvent press(QEvent::MouseButtonPress, p, g->mapToGlobal(p.toPoint()),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(g, &press);
    return 1;
}

extern "C" int gb_qt_mark_kind(const char *category) {
    return category ? mark_kind_of(category) : -1;
}

extern "C" const char *gb_qt_mark_name(int kind) {
    return (kind >= 0 && kind < GB_MARK_COUNT) ? g_mark_names[kind] : NULL;
}

extern "C" int gb_qt_mark_count(void) { return GB_MARK_COUNT; }

extern "C" int gb_qt_mark_set(void *window, const char *name, int kind,
                              const int *lines, int count, char *err,
                              size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
    if (!e->marksOn()) {
        /* REFUSED RATHER THAN TURNED ON HERE, and the reason is visible:
         * the margin RESERVES its width at construction, so enabling it on
         * the first mark would shift the text sideways while somebody is
         * reading it. The declaration is where the space is claimed. */
        say(err, err_size,
            QByteArray("`source ") + name + "` does not carry marks; declare "
            "it `source " + name + "( marks: true )` so the margin reserves "
            "its space before the window is shown");
        return 0;
    }
    QVector<int> v;
    v.reserve(count);
    for (int i = 0; i < count; i++) {
        v.append(lines[i]);
    }
    e->setMarks(kind, v);
    return 1;
}

/* WHAT WAS SET, UNFILTERED -- never what is currently drawable. A program may
 * mark line 40 and then shorten the document, and a read that answered only
 * the lines still in the file would disagree with the write for a reason the
 * caller cannot see, making `ui.mark` then `ui.marks` non-idempotent. The
 * drawing is the widget's business; the list is the program's. */
extern "C" int gb_qt_mark_get(void *window, const char *name, int kind,
                              int *out, int max, char *err, size_t err_size) {
    GbQtSourceEdit *e = source_edit_named(window, name, err, err_size);
    if (!e) {
        return -1;
    }
    const QVector<int> &v = e->marksOf(kind);
    int n = v.size();
    for (int i = 0; i < n && i < max; i++) {
        out[i] = v[i];
    }
    return n;
}

#if HAVE_KSYNTAX
static KSyntaxHighlighting::Theme theme_named(QPlainTextEdit *e, const char *theme) {
    if (theme && strcmp(theme, "dark") == 0) {
        return repo()->defaultTheme(KSyntaxHighlighting::Repository::DarkTheme);
    }
    if (theme && strcmp(theme, "light") == 0) {
        return repo()->defaultTheme(KSyntaxHighlighting::Repository::LightTheme);
    }
    /* A THEME BY ITS NAME (§0.38 D1): "Breeze Light", "Printing", or one in
     * <syntax path>/themes/NAME.theme. ui.c has already refused a name the
     * repository does not know, so an invalid one here is not reached. */
    if (theme && *theme) {
        KSyntaxHighlighting::Theme t = repo()->theme(QString::fromUtf8(theme));
        if (t.isValid()) {
            return t;
        }
    }
    return repo()->themeForPalette(e->palette());
}
#endif

extern "C" int gb_qt_theme_known(const char *name) {
#if HAVE_KSYNTAX
    return repo()->theme(QString::fromUtf8(name ? name : "")).isValid() ? 1 : 0;
#else
    (void)name;
    return -1;
#endif
}

extern "C" char *gb_qt_theme_names(void) {
#if HAVE_KSYNTAX
    QStringList names;
    for (const KSyntaxHighlighting::Theme &t : repo()->themes()) {
        names << t.name();
    }
    names.sort();
    QByteArray bytes = names.join("\n").toUtf8();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        abort();
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
#else
    return nullptr;
#endif
}

#if HAVE_KSYNTAX

/* THE EDITOR'S OWN COLOURS MUST FOLLOW THE THEME, or a dark theme paints dark
 * text on the widget's light background and the result is less readable than
 * no highlighting at all -- the one case where doing half the job is worse
 * than doing none. Shared by a highlighted `source` and a themed plain one, so
 * the two cannot disagree about what a theme's colours are. */
static void apply_theme_colours(QPlainTextEdit *e,
                                const KSyntaxHighlighting::Theme &th) {
    if (!th.isValid()) {
        return;
    }
    QColor bg(QRgb(th.editorColor(KSyntaxHighlighting::Theme::BackgroundColor)));
    QColor fg(QRgb(th.textColor(KSyntaxHighlighting::Theme::Normal)));
    QPalette pal = e->palette();
    pal.setColor(QPalette::Base, bg);
    pal.setColor(QPalette::Text, fg);
    e->setPalette(pal);
}
#endif

/* A THEMED PLAIN EDITOR: a `source` with `theme:` and no `language:` (asked for
 * by gBASIC Studio, whose editor for an unknown file was the one light pane in
 * a dark window). It takes the theme's background and text colours and no
 * highlighter, which is exactly what a theme means for text with no syntax. */
extern "C" int gb_qt_theme_plain(void *window, const char *name,
                                 const char *theme, char *err, size_t err_size) {
    QPlainTextEdit *e = source_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
#if HAVE_KSYNTAX
    apply_theme_colours(e, theme_named(e, theme));
    return 1;
#else
    (void)theme;
    say(err, err_size,
        QByteArray("`source ") + name +
            "` cannot take a theme's colours: this gBASIC was built without "
            "KSyntaxHighlighting, which is where themes come from");
    return 0;
#endif
}

extern "C" int gb_qt_highlight(void *window, const char *name,
                               const char *language, const char *theme,
                               char *err, size_t err_size) {
    QPlainTextEdit *e = source_named(window, name, err, err_size);
    if (!e) {
        return 0;
    }
#if HAVE_KSYNTAX
    KSyntaxHighlighting::Definition def =
        repo()->definitionForName(QString::fromUtf8(language ? language : ""));
    if (!def.isValid()) {
        /* THE MESSAGE CARRIES THE PART'S NAME because its POSITION cannot:
         * a window record holds no line, so this warning is reported at
         * `ui.open` rather than at the declaration that named the language.
         * Naming the part is what makes the site not matter. */
        say(err, err_size,
            QByteArray("`source ") + name + "` asked for the `" +
                (language ? language : "") +
                "` syntax definition and none is installed, so it will work "
                "as a plain editor");
        return 0;
    }
    /* ONE HIGHLIGHTER PER DOCUMENT. Re-pointing an existing one rather than
     * adding a second, because two QSyntaxHighlighters on one document both
     * run and the later one wins per block -- which looks like the first
     * language having been ignored. */
    KSyntaxHighlighting::SyntaxHighlighter *hl =
        e->findChild<KSyntaxHighlighting::SyntaxHighlighter *>(
            QString(), Qt::FindDirectChildrenOnly);
    if (!hl) {
        hl = new KSyntaxHighlighting::SyntaxHighlighter(e->document());
        hl->setParent(e);
    }
    hl->setDefinition(def);
    KSyntaxHighlighting::Theme th = theme_named(e, theme);
    hl->setTheme(th);
    apply_theme_colours(e, th);
    return 1;
#else
    (void)language;
    (void)theme;
    say(err, err_size,
        QByteArray("`source ") + name +
            "` cannot be highlighted: this gBASIC was built without "
            "KSyntaxHighlighting, so it will work as a plain editor");
    return 0;
#endif
}

#if HAVE_KSYNTAX
static KSyntaxHighlighting::Definition applied_definition(void *window,
                                                          const char *name) {
    QPlainTextEdit *e = source_named(window, name, nullptr, 0);
    if (!e) {
        return KSyntaxHighlighting::Definition();
    }
    KSyntaxHighlighting::SyntaxHighlighter *hl =
        e->findChild<KSyntaxHighlighting::SyntaxHighlighter *>(
            QString(), Qt::FindDirectChildrenOnly);
    return hl ? hl->definition() : KSyntaxHighlighting::Definition();
}
#endif

extern "C" char *gb_qt_highlight_language(void *window, const char *name) {
#if HAVE_KSYNTAX
    KSyntaxHighlighting::Definition def = applied_definition(window, name);
    return def.isValid() ? dup_qbytes(def.name().toUtf8()) : nullptr;
#else
    (void)window;
    (void)name;
    return nullptr;
#endif
}

extern "C" char *gb_qt_highlight_file(void *window, const char *name) {
#if HAVE_KSYNTAX
    KSyntaxHighlighting::Definition def = applied_definition(window, name);
    return def.isValid() ? dup_qbytes(def.filePath().toUtf8()) : nullptr;
#else
    (void)window;
    (void)name;
    return nullptr;
#endif
}

extern "C" char *gb_qt_highlight_theme(void *window, const char *name) {
#if HAVE_KSYNTAX
    QPlainTextEdit *e = source_named(window, name, nullptr, 0);
    if (!e) {
        return nullptr;
    }
    KSyntaxHighlighting::SyntaxHighlighter *hl =
        e->findChild<KSyntaxHighlighting::SyntaxHighlighter *>(
            QString(), Qt::FindDirectChildrenOnly);
    if (!hl || !hl->theme().isValid()) {
        return nullptr;
    }
    return dup_qbytes(hl->theme().name().toUtf8());
#else
    (void)window;
    (void)name;
    return nullptr;
#endif
}

/* A TREE ANSWERS THE SAME FIVE QUESTIONS A TABLE DOES -- a cell, a heading,
 * the row count, what is chosen and choosing one -- so each is answered in ONE
 * function that knows three widget kinds, rather than five more verbs. That is
 * the rule §0.6 set when an asking table joined a held one: a program should
 * not have to know which kind it declared to read a cell. The three helpers
 * they share are declared further up, above `gb_qt_right_click`, which since
 * §0.33 aims at a tree row and so reaches them first. */

static QTableWidget *table_of(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        return nullptr;
    }
    return qobject_cast<QTableWidget *>(
        root->parts.value(QString::fromUtf8(name), nullptr));
}

/* A `choice`'S LIST, filled from data. The part must really BE one: a program
 * that put items into a QLineEdit by mistake would get no error from Qt and a
 * widget that looks untouched. */
static QComboBox *choice_named(void *window, const char *name, char *err,
                               size_t err_size) {
    QObject *o = part_named(window, name, err, err_size);
    if (!o) {
        return nullptr;
    }
    QComboBox *box = qobject_cast<QComboBox *>(o);
    if (!box) {
        say(err, err_size,
            QByteArray("`") + name + "` is not a `choice`, so it holds no list");
    }
    return box;
}

extern "C" int gb_qt_choice_clear(void *window, const char *name, char *err,
                                  size_t err_size) {
    QComboBox *box = choice_named(window, name, err, err_size);
    if (!box) {
        return 0;
    }
    box->clear();
    return 1;
}

extern "C" int gb_qt_choice_add(void *window, const char *name,
                                const char *item, char *err, size_t err_size) {
    QComboBox *box = choice_named(window, name, err, err_size);
    if (!box) {
        return 0;
    }
    box->addItem(QString::fromUtf8(item));
    return 1;
}

extern "C" void *gb_qt_virtual_table(void *parent, const char *name,
                                     const char *const *headers, int ncols,
                                     const char *cell_fn, char *err,
                                     size_t err_size) {
    GbQtNode *p = (GbQtNode *)parent;
    if (!p || !p->widget) {
        say(err, err_size, "there is nowhere to put that table");
        return nullptr;
    }
    QTableView *v = new QTableView(p->widget);
    GbQtAskModel *m = new GbQtAskModel();
    m->setParent(v);
    m->cell_fn = QByteArray(cell_fn ? cell_fn : "");
    for (int i = 0; i < ncols; i++) {
        m->headers << QString::fromUtf8(headers && headers[i] ? headers[i] : "");
    }
    v->setModel(m);
    /* THE SAME THREE DECISIONS A `table` MAKES, for the same reasons recorded
     * there: whole rows are selected because a cell is not a record; one at a
     * time, because `ui.selected` answers ONE index; and CLICK-TO-SORT IS OFF,
     * since a sorted view would make that index mean a different row in the
     * view than in the data -- which here would be worse, the data being
     * somewhere this side never sees. */
    v->setSelectionBehavior(QAbstractItemView::SelectRows);
    v->setSelectionMode(QAbstractItemView::SingleSelection);
    v->setSortingEnabled(false);
    v->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (QBoxLayout *b = qobject_cast<QBoxLayout *>(p->layout)) {
        b->addWidget(v);
    } else if (QSplitter *sp = qobject_cast<QSplitter *>(p->widget)) {
        (void)sp;   /* parenting enrolled it as a pane already (§0.19) */
    } else if (QGridLayout *g = qobject_cast<QGridLayout *>(p->layout)) {
        g->addWidget(v, p->grid_row < 0 ? 0 : p->grid_row,
                     p->grid_col < 0 ? 0 : p->grid_col);
    } else if (!p->layout) {
        /* a tab page or a splitter pane: parenting is enrolment */
    } else {
        say(err, err_size, "that container cannot hold a table");
        delete v;
        return nullptr;
    }
    GbQtNode *n = node_new();
    n->root = p->root;
    n->word = "table";
    n->widget = v;
    if (name && *name && n->root) {
        register_part(n->root, name, v);
    }
    return n;
}

extern "C" int gb_qt_virtual_rows(void *window, const char *name, int rows,
                                  char *err, size_t err_size) {
    GbQtAskModel *m = ask_model_of(window, name);
    if (!m) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "") +
                "` is not a table that asks for its rows");
        return 0;
    }
    m->set_rows(rows);
    return 1;
}

extern "C" int gb_qt_virtual_row_count(void *window, const char *name,
                                       int *rows, char *err,
                                       size_t err_size) {
    GbQtAskModel *m = ask_model_of(window, name);
    if (!m) {
        say(err, err_size,
            QByteArray("`") + (name ? name : "") +
                "` is not a table that asks for its rows");
        return 0;
    }
    if (rows) {
        *rows = m->rows;
    }
    return 1;
}

extern "C" int gb_qt_table_size(void *window, const char *name, int rows,
                                char *err, size_t err_size) {
    QTableWidget *t = table_of(window, name);
    if (!t) {
        say(err, err_size, QByteArray("`") + name + "` is not a table here");
        return 0;
    }
    /* A TABLE SHRINKING UNDER ITS SELECTED ROW, the tree's case again (see
     * gb_qt_tree_clear): Qt announces the deselection from inside the rows'
     * removal, a selection handler that refreshes changed the table in the
     * middle of it, and setRowCount crashed when it went on -- on x86's Qt
     * 6.10 as well as riscv64's 6.4, every run (found 2026-11-11 from the
     * riscv64 port; no suite shrank a table under a handler). So the change
     * is announced once the rows are gone. */
    QItemSelectionModel *sm = t->selectionModel();
    const bool shrinking = sm && rows < t->rowCount();
    /* rows, not indexes: an index into a removed row is not comparable after */
    QList<int> before;
    int current_before = -1;
    if (shrinking) {
        for (const QModelIndex &i : sm->selectedIndexes()) {
            before.append(i.row());
        }
        current_before = sm->currentIndex().isValid() ? sm->currentIndex().row() : -1;
    }
    {
        QSignalBlocker quiet(shrinking ? sm : nullptr);
        QSignalBlocker quiet_view(shrinking ? (QObject *)t : nullptr);
        t->setRowCount(rows);
    }
    if (shrinking) {
        QList<int> after;
        for (const QModelIndex &i : sm->selectedIndexes()) {
            after.append(i.row());
        }
        const int current_after = sm->currentIndex().isValid() ? sm->currentIndex().row() : -1;
        /* announced only when it changed, as Qt would have */
        if (current_after != current_before) {
            emit sm->currentChanged(sm->currentIndex(), QModelIndex());
        }
        if (after != before) {
            emit sm->selectionChanged(sm->selection(), QItemSelection());
        }
    }
    return 1;
}

/* A HELD TABLE'S OR TREE'S COLUMN ALIGNMENT, kept on the view as a dynamic
 * property per column and applied to every cell as it is created, so a
 * refresh keeps it. 0 means "not declared", which leaves Qt's default. */
static int stored_alignment(QObject *view, int col) {
    QVariant v = view->property(QByteArray("_gb_align_") + QByteArray::number(col));
    return v.isValid() ? v.toInt() : 0;
}

static int alignment_from_text(const char *align) {
    if (!align) {
        return -1;
    }
    if (strcmp(align, "left") == 0) {
        return (int)(Qt::AlignLeft | Qt::AlignVCenter);
    }
    if (strcmp(align, "right") == 0) {
        return (int)(Qt::AlignRight | Qt::AlignVCenter);
    }
    if (strcmp(align, "center") == 0) {
        return (int)(Qt::AlignHCenter | Qt::AlignVCenter);
    }
    return -1;
}

static const char *alignment_text(int flags) {
    if (flags & Qt::AlignRight) {
        return "right";
    }
    if (flags & Qt::AlignHCenter) {
        return "center";
    }
    return "left";
}

extern "C" int gb_qt_column_align(void *table_node, int col, const char *align,
                                  char *err, size_t err_size) {
    GbQtNode *n = (GbQtNode *)table_node;
    QWidget *w = n ? n->widget : nullptr;
    int flags = alignment_from_text(align);
    if (!w || flags < 0) {
        say(err, err_size, "`align:` is \"left\", \"right\" or \"center\"");
        return 0;
    }
    if (QTableView *v = qobject_cast<QTableView *>(w)) {
        if (GbQtAskModel *m = dynamic_cast<GbQtAskModel *>(v->model())) {
            m->aligns.insert(col, flags);
            return 1;
        }
    }
    w->setProperty(QByteArray("_gb_align_") + QByteArray::number(col), flags);
    return 1;
}

/* WHERE A CELL'S TEXT SITS, asked of what Qt itself would paint with: the
 * model's TextAlignmentRole for an asking table, the item's own alignment for
 * a held table or a tree. Asked of the cell rather than of what was declared,
 * so a backend that stored the alignment and never applied it is caught. */
extern "C" const char *gb_qt_cell_alignment(void *window, const char *name,
                                            int row, int col) {
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        if (row < 0 || row >= m->rows || col < 0 ||
            col >= (int)m->headers.size()) {
            return nullptr;
        }
        QVariant v = m->data(m->index(row, col), Qt::TextAlignmentRole);
        return alignment_text(v.isValid() ? v.toInt() : 0);
    }
    if (QTreeWidget *tr = tree_of(window, name)) {
        QTreeWidgetItem *item = tree_item_at(tr, row);
        if (!item || col < 0 || col >= tr->columnCount()) {
            return nullptr;
        }
        return alignment_text(item->textAlignment(col));
    }
    QTableWidget *t = table_of(window, name);
    if (!t || row < 0 || row >= t->rowCount() || col < 0 ||
        col >= t->columnCount()) {
        return nullptr;
    }
    QTableWidgetItem *cell = t->item(row, col);
    return alignment_text(cell ? cell->textAlignment()
                               : stored_alignment(t, col));
}

extern "C" int gb_qt_table_set(void *window, const char *name, int row,
                               int col, const char *text, char *err,
                               size_t err_size) {
    QTableWidget *t = table_of(window, name);
    if (!t) {
        say(err, err_size, QByteArray("`") + name + "` is not a table here");
        return 0;
    }
    if (row < 0 || row >= t->rowCount() || col < 0 || col >= t->columnCount()) {
        say(err, err_size, "that cell is outside the table");
        return 0;
    }
    QTableWidgetItem *item = new QTableWidgetItem(QString::fromUtf8(text));
    if (int flags = stored_alignment(t, col)) {
        item->setTextAlignment(Qt::Alignment(flags));
    }
    /* SAID BY NOBODY: an open or a refresh fills every cell, and a table's
     * `changed` is a person's edit or a program's ui.cell (table_put). */
    QSignalBlocker quiet(t);
    t->setItem(row, col, item);
    return 1;
}

extern "C" char *gb_qt_table_get(void *window, const char *name, int row,
                                 int col) {
    /* AN ASKING TABLE ANSWERS THROUGH ITS MODEL, so `ui.cell` reads one the
     * same way it reads a held table -- which matters twice over: a program
     * should not have to know which kind it declared to read a cell, and this
     * is the route a check uses to observe that the callback is wired at all,
     * since a cell asked for is a cell the callback was called for. */
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        if (row < 0 || row >= m->rows || col < 0 ||
            col >= (int)m->headers.size()) {
            return nullptr;
        }
        QVariant v = m->data(m->index(row, col), Qt::DisplayRole);
        QByteArray bytes = v.toString().toUtf8();
        char *out = (char *)malloc((size_t)bytes.size() + 1);
        if (!out) {
            return nullptr;
        }
        memcpy(out, bytes.constData(), (size_t)bytes.size());
        out[bytes.size()] = '\0';
        return out;
    }
    if (QTreeWidget *tr = tree_of(window, name)) {
        QTreeWidgetItem *item = tree_item_at(tr, row);
        if (!item || col < 0 || col >= tr->columnCount()) {
            return nullptr;
        }
        return strdup(item->text(col).toUtf8().constData());
    }
    QTableWidget *t = table_of(window, name);
    if (!t || row < 0 || row >= t->rowCount() || col < 0 ||
        col >= t->columnCount()) {
        return nullptr;
    }
    /* AN EMPTY CELL HAS NO ITEM AT ALL in QTableWidget, so "" is built here
     * rather than returned as NULL: absent and empty are different answers,
     * and NULL is reserved for a cell that is not in the table. */
    QTableWidgetItem *cell = t->item(row, col);
    if (cell && cell->data(Qt::CheckStateRole).isValid()) {
        return strdup(cell->checkState() == Qt::Checked ? "true" : "false");
    }
    QByteArray bytes = cell ? cell->text().toUtf8() : QByteArray();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

/* HOW MANY ROWS A TABLE OF EITHER KIND HAS, or -1 for a part that is not a
 * table at all -- which is the distinction `ui.selected` rests on, since it
 * answers `unknown` for "nobody has chosen" and must not use the same answer
 * for "that is a field". An asking table answers from its MODEL, so a program
 * does not have to know which kind it declared. */
extern "C" int gb_qt_table_rows(void *window, const char *name) {
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        return m->rows;
    }
    if (QTreeWidget *tr = tree_of(window, name)) {
        int n = 0;
        QTreeWidgetItemIterator it(tr);
        while (*it) { n++; ++it; }
        return n;
    }
    QTableWidget *t = table_of(window, name);
    return t ? t->rowCount() : -1;
}

extern "C" int gb_qt_table_selected(void *window, const char *name) {
    if (QTreeWidget *tr = tree_of(window, name)) {
        QList<QTreeWidgetItem *> chosen = tr->selectedItems();
        if (!chosen.isEmpty()) {
            return tree_index_of(tr, chosen.first());
        }
        return tr->currentItem() ? tree_index_of(tr, tr->currentItem()) : -1;
    }
    /* THE SAME QUESTION OF AN ASKING TABLE, and asked the same way: of the
     * SELECTION rather than the cursor, for the reason the comment below
     * gives. A QTableView's selection model is reached directly. */
    if (ask_model_of(window, name)) {
        GbQtNode *root = (GbQtNode *)window;
        QTableView *v = qobject_cast<QTableView *>(
            root->parts.value(QString::fromUtf8(name), nullptr));
        if (!v || !v->selectionModel()) {
            return -1;
        }
        QModelIndexList rows = v->selectionModel()->selectedRows();
        if (!rows.isEmpty()) {
            return rows.first().row();
        }
        return v->currentIndex().isValid() ? v->currentIndex().row() : -1;
    }
    QTableWidget *t = table_of(window, name);
    if (!t) {
        return -1;
    }
    /* THE SELECTION MODEL FIRST, `currentRow` second, and the order was
     * decided by trying it: with SelectRows + SingleSelection a click sets
     * BOTH, so in ordinary use either answers -- but a selection made any
     * other way (a program's `selectAll`, a keyboard range) sets the selection
     * and leaves `currentRow` at -1, so asking only the current row reports
     * "nobody has chosen" about a visibly highlighted row. Asking what is
     * SELECTED is also the more faithful reading of the question. */
    if (QItemSelectionModel *sel = t->selectionModel()) {
        QModelIndexList rows = sel->selectedRows();
        if (!rows.isEmpty()) {
            return rows.first().row();
        }
    }
    return t->currentRow();
}

/* HOW MANY COLUMNS, or -1 for a part that is neither a table nor a tree. It
 * exists so a heading's refusal can tell "there is no such column" from "that
 * column carries no caption", which `gb_qt_table_heading` answers with the
 * same NULL: §0.28's fixture asked for a column past the end -- to pin that a
 * tree's DEPTH column is declared and NOT DRAWN -- and was told the column had
 * no caption, which names the one thing that is not wrong with it. */
extern "C" int gb_qt_column_count(void *window, const char *name) {
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        return (int)m->headers.size();
    }
    if (QTreeWidget *tr = tree_of(window, name)) {
        return tr->columnCount();
    }
    QTableWidget *t = table_of(window, name);
    return t ? t->columnCount() : -1;
}

extern "C" char *gb_qt_table_heading(void *window, const char *name,
                                     int col) {
    /* AN ASKING TABLE'S CAPTIONS LIVE IN ITS MODEL, and they are the ORACLE
     * here for the same reason they are for a held table: a cell's data and
     * its heading come from different places (the callback and the
     * declaration), so a column mapped wrongly shows the right values under
     * the wrong headings, and only the captions can say so. */
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        if (col < 0 || col >= (int)m->headers.size()) {
            return nullptr;
        }
        QByteArray bytes = m->headers.at(col).toUtf8();
        char *out = (char *)malloc((size_t)bytes.size() + 1);
        if (!out) {
            return nullptr;
        }
        memcpy(out, bytes.constData(), (size_t)bytes.size());
        out[bytes.size()] = '\0';
        return out;
    }
    if (QTreeWidget *tr = tree_of(window, name)) {
        if (col < 0 || col >= tr->columnCount() || !tr->headerItem()) {
            return nullptr;
        }
        return strdup(tr->headerItem()->text(col).toUtf8().constData());
    }
    QTableWidget *t = table_of(window, name);
    if (!t || col < 0 || col >= t->columnCount()) {
        return nullptr;
    }
    QTableWidgetItem *h = t->horizontalHeaderItem(col);
    QByteArray bytes = h ? h->text().toUtf8() : QByteArray();
    char *out = (char *)malloc((size_t)bytes.size() + 1);
    if (!out) {
        return nullptr;
    }
    memcpy(out, bytes.constData(), (size_t)bytes.size());
    out[bytes.size()] = '\0';
    return out;
}

/* A SELECTION CHANGE RE-ENTERS THE INTERPRETER, so nothing may be held across
 * one. Reported by the gBASIC Studio session with valgrind naming both ends:
 * `setCurrentItem` emits `itemSelectionChanged`, whose handler is gBASIC code,
 * which may call `ui.refresh` -- and a tree's refresh DELETES EVERY ITEM. The
 * pointer fetched before the call is then freed, and the next line writes
 * through it. Severity high: it segfaulted about three runs in five, and when
 * it did not it answered `unknown` for a row that had just been selected --
 * the failure class this backend is tested against, with the crash as the
 * merciful case.
 *
 * SO THE ITEM IS LOOKED UP AGAIN, BY NAME, after every call that can re-enter.
 * Looking up by NAME is what makes that safe rather than hopeful: §0.27's
 * reconcile purges a deleted child's name from the registry, which is exactly
 * why that purge is load-bearing -- a stale pointer cannot come back out of
 * `parts`, so a re-lookup either finds a live widget or finds nothing.
 *
 * DROPPING THE SECOND CALL WOULD ALSO HAVE WORKED AND WAS MEASURED: with
 * `setSelected` removed all 18 tree checks still pass, because
 * `setCurrentItem` selects as well in the DEFAULT selection mode. It is kept
 * because that is only true of the default -- a program that sets
 * `selectionMode` with `ui.set` would get a current row with no highlight --
 * so the fix preserves every mode rather than the one the fixture uses.
 *
 * THE GENERAL RULE, worth more than the fix: a path that only exists once
 * something CALLS BACK INTO the backend from inside it is invisible to a
 * fixture that drives the verbs in sequence. This is the third such defect in
 * a row (§0.22's own use-after-free, §0.27's reconcile never connecting a
 * built child's handlers, and this), and run_ui_reentry.sh is the answer to
 * the class rather than to the instance. */
/* THE CURRENT CELL, the row and the column the cursor is on (Studio, for
 * Matthew's data view): 0 when there is none. A tree's column is the one its
 * cursor is in, as a table's. */
extern "C" int gb_qt_table_current(void *window, const char *name, int *row, int *col) {
    GbQtNode *root = (GbQtNode *)window;
    QAbstractItemView *v = root ? qobject_cast<QAbstractItemView *>(
                                      root->parts.value(QString::fromUtf8(name ? name : ""), nullptr))
                                : nullptr;
    if (!v || !v->currentIndex().isValid()) {
        return 0;
    }
    QModelIndex at = v->currentIndex();
    if (QTreeWidget *tr = qobject_cast<QTreeWidget *>(v)) {
        *row = tree_index_of(tr, tr->currentItem());
    } else {
        *row = at.row();
    }
    *col = at.column();
    return 1;
}

/* MOVE THE CURRENT CELL: the row chosen as ui.select chooses it, then the
 * cursor put in that row's column -- which says `chosen` once for the row and,
 * where the row is unchanged, once for the column (the hook in
 * gb_qt_connect). */
extern "C" int gb_qt_table_select_cell(void *window, const char *name, int row, int col,
                                      char *err, size_t err_size);

static QAbstractItemView *grid_view_of(void *window, const char *name);

extern "C" int gb_qt_table_select(void *window, const char *name, int row,
                                 char *err, size_t err_size) {
    if (QTreeWidget *tr = tree_of(window, name)) {
        /* `unknown` CHOOSES NOTHING, as the reference says of a table and a
         * tree alike (scifi-writer's findings: a tree refused it as "no such
         * row"). Cleared quietly, then said, as below. */
        if (row < 0) {
            QItemSelectionModel *sm = tr->selectionModel();
            const bool had = sm && sm->hasSelection();
            {
                QSignalBlocker quiet(sm);
                QSignalBlocker quiet_view(tr);
                tr->clearSelection();
                tr->setCurrentItem(nullptr);
            }
            if (had && sm) {
                emit sm->selectionChanged(QItemSelection(), sm->selection());
            }
            return 1;
        }
        QTreeWidgetItem *item = tree_item_at(tr, row);
        if (!item) {
            say(err, err_size, "that tree has no such row");
            return 0;
        }
        /* THE SELECTION IS MADE QUIETLY AND ANNOUNCED AFTERWARDS. A handler
         * run from inside setCurrentItem that refreshed this tree removed the
         * row Qt was making current, from inside Qt's own selection change,
         * and Qt 6.4 crashed in it (riscv64, 19 of 20 runs, 2026-11-11; no
         * blocker inside the refresh helps, the crash is in Qt's handling).
         * So Qt finishes selecting first, and the changes are then announced
         * as Qt would have announced them: the handler still runs before
         * ui.select returns, just never inside Qt. */
        QItemSelectionModel *sm = tr->selectionModel();
        const QModelIndex was_current = sm ? QModelIndex(sm->currentIndex()) : QModelIndex();
        const QItemSelection was_selected = sm ? sm->selection() : QItemSelection();
        {
            QSignalBlocker quiet(sm);
            QSignalBlocker quiet_view(tr);
            tr->setCurrentItem(item);
            item->setSelected(true);
        }
        if (sm) {
            const QModelIndex now_current = sm->currentIndex();
            const QItemSelection now_selected = sm->selection();
            if (now_current != was_current) {
                emit sm->currentChanged(now_current, was_current);
            }
            /* RE-ENTRY: the handler that runs here may have refreshed the
             * tree, so nothing below holds `item` or the selection model. */
            if (now_selected != was_selected) {
                tr = tree_of(window, name);
                if (tr && tr->selectionModel() == sm) {
                    emit sm->selectionChanged(now_selected, was_selected);
                }
            }
        }
        return 1;
    }
    /* A TABLE CHOOSING MANY: `selectRow` TOGGLES under MultiSelection, so the
     * row is made the only one chosen and the cursor put on it. */
    if (QAbstractItemView *mv = grid_view_of(window, name)) {
        if (mv->selectionMode() == QAbstractItemView::MultiSelection) {
            if (row >= 0 && (!mv->model() || row >= mv->model()->rowCount())) {
                say(err, err_size, "that row is outside the table");
                return 0;
            }
            if (!gb_qt_table_choose(window, name, &row, row < 0 ? 0 : 1, err, err_size)) {
                return 0;
            }
            mv = grid_view_of(window, name);
            if (mv && mv->selectionModel() && mv->model()) {
                mv->selectionModel()->setCurrentIndex(
                    row < 0 ? QModelIndex() : mv->model()->index(row, 0),
                    QItemSelectionModel::NoUpdate);
            }
            return 1;
        }
    }
    /* AN ASKING TABLE HAS A SELECTION TOO, and a program must not have to know
     * which kind of table it declared in order to choose a row -- which is the
     * whole point of `to ask` being a direction on `table` rather than a word
     * of its own. A QTableView keeps its selection in a model, so this goes
     * through that rather than through QTableWidget's cell cursor. */
    if (GbQtAskModel *m = ask_model_of(window, name)) {
        GbQtNode *root = (GbQtNode *)window;
        QTableView *v = qobject_cast<QTableView *>(
            root->parts.value(QString::fromUtf8(name), nullptr));
        if (!v) {
            say(err, err_size, QByteArray("`") + name + "` is not a table here");
            return 0;
        }
        if (row < 0) {
            v->clearSelection();
            v->setCurrentIndex(QModelIndex());
            return 1;
        }
        if (row >= m->rows) {
            say(err, err_size, "that row is outside the table");
            return 0;
        }
        v->selectRow(row);
        /* RE-ENTRY, the same hazard one table kind along: `selectRow` emits
         * `selectionChanged`, and a handler may have rebuilt this window's
         * children (§0.27) and deleted the view. Both the view AND the model
         * are looked up again, because the model is owned by the view. */
        m = ask_model_of(window, name);
        v = qobject_cast<QTableView *>(
            root->parts.value(QString::fromUtf8(name), nullptr));
        if (v && m && row < m->rows) {
            v->setCurrentIndex(m->index(row, 0));
        }
        return 1;
    }
    QTableWidget *t = table_of(window, name);
    if (!t) {
        say(err, err_size, QByteArray("`") + name + "` is not a table here");
        return 0;
    }
    if (row < 0) {
        t->clearSelection();
        t->setCurrentCell(-1, -1);
        return 1;
    }
    if (row >= t->rowCount()) {
        say(err, err_size, "that row is outside the table");
        return 0;
    }
    /* BOTH, deliberately. `selectRow` highlights and `setCurrentCell` moves
     * the current index, and a click does both -- setting only one leaves the
     * table in a state no person could have put it in, which is exactly the
     * state that made `selectAll` useless for this (SingleSelection ignores
     * it, so the first attempt at this tier reported "nobody has chosen"
     * about a table it had just told to select everything). */
    t->selectRow(row);
    /* RE-ENTRY, the third of the three table kinds. */
    t = table_of(window, name);
    if (t && row < t->rowCount()) {
        t->setCurrentCell(row, 0);
    }
    return 1;
}

/* ---- many chosen, and a cell put with its kind (docs/ui_widgets_1_0.md §3 #7) ----
 *
 * A TABLE DECLARED `multi: true` IS QT'S MultiSelection, not the desktop's
 * ExtendedSelection: a click or Space toggles a row and the arrows move the
 * cursor without choosing, which is what the terminal does (Space marks a
 * row) and what a checklist wants -- ExtendedSelection's plain click throws
 * away every other row chosen. A tree chooses one row. */
static QAbstractItemView *grid_view_of(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *o = root ? root->parts.value(QString::fromUtf8(name ? name : ""), nullptr) : nullptr;
    QTableView *v = qobject_cast<QTableView *>(o);
    return v;
}

static QList<int> chosen_rows(QAbstractItemView *v) {
    QList<int> rows;
    if (QItemSelectionModel *sm = v ? v->selectionModel() : nullptr) {
        for (const QModelIndex &i : sm->selectedRows()) {
            rows << i.row();
        }
    }
    std::sort(rows.begin(), rows.end());
    return rows;
}

extern "C" int gb_qt_table_chosen(void *window, const char *name, int *rows, int cap) {
    QAbstractItemView *v = grid_view_of(window, name);
    if (!v) {
        return -1;
    }
    QList<int> got = chosen_rows(v);
    for (int i = 0; i < got.size() && i < cap; i++) {
        rows[i] = got.at(i);
    }
    return (int)got.size();
}

extern "C" int gb_qt_table_choose(void *window, const char *name, const int *rows, int n,
                                  char *err, size_t err_size) {
    QAbstractItemView *v = grid_view_of(window, name);
    QAbstractItemModel *m = v ? v->model() : nullptr;
    QItemSelectionModel *sm = v ? v->selectionModel() : nullptr;
    if (!v || !m || !sm) {
        say(err, err_size, QByteArray("`") + name + "` is not a table here");
        return 0;
    }
    int last = m->columnCount() - 1;
    QItemSelection want;
    for (int i = 0; i < n; i++) {
        if (rows[i] < 0 || rows[i] >= m->rowCount()) {
            say(err, err_size, "that row is outside the table");
            return 0;
        }
        want.select(m->index(rows[i], 0), m->index(rows[i], last < 0 ? 0 : last));
    }
    /* QUIETLY, THEN SAID ONCE: the rule gb_qt_table_select follows for a
     * tree, since the handler may refresh this table. Compared as rows, as a
     * selection's ranges may be merged differently for the same rows. */
    QList<int> was = chosen_rows(v);
    const QItemSelection was_sel = sm->selection();
    {
        QSignalBlocker quiet(sm);
        QSignalBlocker quiet_view(v);
        sm->select(want, QItemSelectionModel::ClearAndSelect);
    }
    if (chosen_rows(v) != was) {
        emit sm->selectionChanged(sm->selection(), was_sel);
    }
    return 1;
}

/* A check cell takes a tick only where the table takes editing, so it follows
 * `read_only` (and a `to show` table) as a text cell does. */
static void table_checks_follow(QTableWidget *t) {
    bool editable = t->editTriggers() != QAbstractItemView::NoEditTriggers;
    QSignalBlocker quiet(t);
    for (int r = 0; r < t->rowCount(); r++) {
        for (int c = 0; c < t->columnCount(); c++) {
            QTableWidgetItem *it = t->item(r, c);
            if (it && it->data(Qt::CheckStateRole).isValid()) {
                Qt::ItemFlags f = it->flags() & ~(Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
                it->setFlags(editable ? f | Qt::ItemIsUserCheckable : f);
            }
        }
    }
}

extern "C" int gb_qt_table_put(void *window, const char *name, int row, int col,
                               const char *text, int check, int announce, char *err,
                               size_t err_size) {
    if (ask_model_of(window, name)) {
        say(err, err_size, QByteArray("`") + name + "` asks its function for its cells, so "
                           "a cell cannot be put -- change what the function answers");
        return 0;
    }
    if (tree_of(window, name)) {
        say(err, err_size, QByteArray("`") + name + "` is a tree, whose cells are its rows' -- "
                           "change the rows and refresh it");
        return 0;
    }
    QTableWidget *t = table_of(window, name);
    if (!t) {
        say(err, err_size, QByteArray("`") + name + "` is not a table here");
        return 0;
    }
    if (row < 0 || row >= t->rowCount() || col < 0 || col >= t->columnCount()) {
        say(err, err_size, "that cell is outside the table");
        return 0;
    }
    char *before = gb_qt_table_get(window, name, row, col);
    QTableWidgetItem *item;
    if (check >= 0) {
        item = new QTableWidgetItem();
        item->setData(Qt::CheckStateRole, check ? Qt::Checked : Qt::Unchecked);
        Qt::ItemFlags f = item->flags() & ~(Qt::ItemIsEditable | Qt::ItemIsUserCheckable);
        bool editable = t->editTriggers() != QAbstractItemView::NoEditTriggers;
        item->setFlags(editable ? f | Qt::ItemIsUserCheckable : f);
    } else {
        item = new QTableWidgetItem(QString::fromUtf8(text ? text : ""));
    }
    if (int flags = stored_alignment(t, col)) {
        item->setTextAlignment(Qt::Alignment(flags));
    }
    {
        QSignalBlocker quiet(t);
        t->setItem(row, col, item);
    }
    char *after = gb_qt_table_get(window, name, row, col);
    bool moved = !before || !after || strcmp(before, after) != 0;
    free(before);
    free(after);
    if (announce && moved) {
        emit t->itemChanged(item);
    }
    return 1;
}

extern "C" int gb_qt_set_display_only(void *window, const char *name, int on,
                                      char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *w = root ? root->parts.value(QString::fromUtf8(name), nullptr)
                      : nullptr;
    if (!w) {
        say(err, err_size, QByteArray("this window has no `") + name + "`");
        return 0;
    }
    /* A VIEW IS A THIRD ANSWER and it has to come first: a QTableWidget has no
     * `readOnly`, and DISABLING it would also stop SELECTION -- which a
     * display-only table still needs, since choosing a row is reading and not
     * editing. `editTriggers` is the property that says exactly what is meant. */
    if (QAbstractItemView *v = qobject_cast<QAbstractItemView *>(w)) {
        v->setEditTriggers(on ? QAbstractItemView::NoEditTriggers
                              : QAbstractItemView::DoubleClicked |
                                    QAbstractItemView::EditKeyPressed |
                                    QAbstractItemView::AnyKeyPressed);
        if (QTableWidget *t = qobject_cast<QTableWidget *>(v)) {
            table_checks_follow(t);
        }
        return 1;
    }
    /* `readOnly` WHERE IT EXISTS, because it leaves the text selectable and
     * copyable, which is what a display form is for; `enabled` otherwise,
     * since a QCheckBox has no readOnly and a disabled box is the honest
     * rendering of "you cannot change this". Asked of the metaobject rather
     * than of the declaration's word, so a widget kind added later gets the
     * better of the two without a second table. */
    if (w->metaObject()->indexOfProperty("readOnly") >= 0) {
        return set_qt_property(w, "readOnly", QVariant(on != 0), err, err_size);
    }
    return set_qt_property(w, "enabled", QVariant(on == 0), err, err_size);
}

/* ---- DIALOGS ---------------------------------------------------------------
 *
 * ONE STACK, because a dialog can legitimately open over another: a handler
 * fired from a timer during the first one may ask its own question. Refusing
 * the second would be a rule about this backend rather than about dialogs.
 */
/* QDialog RATHER THAN QMessageBox, because a file chooser is one too and
 * `ui.answer` has to be able to tell them apart: the answer to a message box
 * is yes or no and the answer to a chooser is a PATH, so handing one the
 * other's answer must be a sentence rather than a guess. */
static QVector<QDialog *> g_dialogs;      /* innermost last */

/* Defined with `gb_qt_run`, which is the other caller. Declared here because a
 * dialog arms the same pump and sits above it in the file. */
static void pump_arm(int tick_ms);
static void pump_disarm(void);

extern "C" int gb_qt_dialog_depth(void) { return g_dialogs.size(); }

/* The window a box hangs off, or null for an application-level one. Checked
 * rather than assumed: a caller that passed something else gets a sentence
 * instead of a box parented to nothing. */
static QWidget *dialog_parent(void *window, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !root->widget) {
        say(err, err_size, "that is not an open window");
        return nullptr;
    }
    return root->widget;
}

static int show_box(void *window, const char *text, bool ask, int *answer,
                    char *err, size_t err_size) {
    QWidget *parent = dialog_parent(window, err, err_size);
    if (!parent) {
        return 0;
    }
    /* ON THE HEAP AND HELD BY A QPointer, not on the stack. A stack-allocated
     * QObject GIVEN A PARENT is a double free waiting to happen: the parent
     * deletes its children, and then the stack unwinds and destroys it again.
     * The parent is wanted (Qt centres the box on it and makes it modal to
     * that window), so the ownership has to be the other way round -- and the
     * QPointer is how we find out whether the parent took it while `exec()`
     * was running, rather than assuming it did not. */
    QPointer<QMessageBox> box = new QMessageBox(
        ask ? QMessageBox::Question : QMessageBox::Information,
        parent->windowTitle(), QString::fromUtf8(text ? text : ""),
        ask ? (QMessageBox::Yes | QMessageBox::No) : QMessageBox::Ok,
        parent);
    if (ask) {
        /* THE SAFE ONE IS THE DEFAULT. A question reached by pressing Return
         * without reading should not be the destructive answer. */
        box->setDefaultButton(QMessageBox::No);
    }
    g_dialogs.append(box.data());
    /* 50ms IS gBASIC'S OWN POLL TIMEOUT, not a number chosen here: a source
     * serviced on this timer is serviced exactly as often as it would be with
     * Qt out of the picture. Harmless when `ui.run()` already armed one -- the
     * count simply goes deeper. */
    pump_arm(50);
    int rc = box->exec();                   /* NESTED EVENT LOOP */
    pump_disarm();
    g_dialogs.removeAll(box.data());
    if (answer) {
        *answer = (rc == QMessageBox::Yes) ? 1 : 0;
    }
    /* ONLY IF IT IS STILL THERE. */
    if (box) {
        delete box;
    }
    return 1;
}

extern "C" int gb_qt_inform(void *window, const char *text, char *err,
                            size_t err_size) {
    return show_box(window, text, false, nullptr, err, err_size);
}

extern "C" int gb_qt_confirm(void *window, const char *text, int *answer,
                             char *err, size_t err_size) {
    return show_box(window, text, true, answer, err, err_size);
}

/* ---- A FILE CHOOSER (§0.16) ------------------------------------------------
 *
 * accept() AND done() ARE BOTH PROTECTED ON QFileDialog, which a QMessageBox's
 * buttons hid: there a box can be answered from outside by clicking the real
 * button. A chooser's Open button is a private child, so the only honest route
 * is a subclass -- and we own the construction, so that costs nothing.
 *
 * accept() IS KEPT RATHER THAN done(), deliberately: it is the one that
 * VALIDATES, so an ExistingFile chooser still refuses a path that is not there
 * instead of handing back a name nothing can read. The cost is the hang
 * `gb_qt_answer_path` guards against, which is a better trade than a chooser
 * whose promise ("this file exists") is only true when a person used it. */

static GbQtChooser *innermost_chooser(void) {
    if (g_dialogs.isEmpty()) {
        return nullptr;
    }
    return qobject_cast<GbQtChooser *>(g_dialogs.last());
}

/* A NOTICE (§3 #17): a label over the window's foot, in the tooltip's
 * colours, hidden after its time by a timer that knows which notice it was
 * for, so a second notice is not cut short by the first one's timer. */
static QLabel *notice_of(QWidget *top) {
    return top ? top->findChild<QLabel *>(QStringLiteral("_gb_notice"), Qt::FindDirectChildrenOnly)
               : nullptr;
}

extern "C" int gb_qt_notify(void *window, const char *text, double seconds, char *err,
                            size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QWidget *top = root ? root->widget : nullptr;
    if (!top) {
        say(err, err_size, "that is not an open window");
        return 0;
    }
    QLabel *l = notice_of(top);
    if (!l) {
        l = new QLabel(top);
        l->setObjectName(QStringLiteral("_gb_notice"));
        l->setAutoFillBackground(true);
        QPalette p = l->palette();
        p.setColor(QPalette::Window, p.color(QPalette::ToolTipBase));
        p.setColor(QPalette::WindowText, p.color(QPalette::ToolTipText));
        l->setPalette(p);
        l->setFrameShape(QFrame::Box);
        l->setMargin(6);
    }
    l->setText(QString::fromUtf8(text ? text : ""));
    l->adjustSize();
    if (l->width() > top->width() - 16) {
        l->setWordWrap(true);
        l->setFixedWidth(top->width() - 16 > 40 ? top->width() - 16 : 40);
        l->adjustSize();
    }
    l->move((top->width() - l->width()) / 2, top->height() - l->height() - 8);
    l->raise();
    l->show();
    int gen = l->property("_gb_gen").toInt() + 1;
    l->setProperty("_gb_gen", gen);
    QPointer<QLabel> held(l);
    QTimer::singleShot((int)(seconds * 1000.0), l, [held, gen] {
        if (held && held->property("_gb_gen").toInt() == gen) {
            held->hide();
        }
    });
    return 1;
}

/* THE PICKERS (§3 #15, #16): Qt's own colour and font dialogs, not the
 * platform's (which cannot be driven, §0.16), on the dialog stack so
 * `ui.answer` reaches them, the result code deciding. */
extern "C" char *gb_qt_choose_color(void *window, const char *start, int *cancelled, char *err,
                                    size_t err_size) {
    if (cancelled) {
        *cancelled = 0;
    }
    QWidget *parent = dialog_parent(window, err, err_size);
    if (!parent) {
        return nullptr;
    }
    QPointer<QColorDialog> dlg = new QColorDialog(parent);
    dlg->setOption(QColorDialog::DontUseNativeDialog, true);
    dlg->setWindowTitle(parent->windowTitle());
    if (start && *start) {
        dlg->setCurrentColor(QColor(QString::fromUtf8(start)));
    }
    g_dialogs.append(dlg.data());
    pump_arm(50);
    int rc = dlg->exec();                   /* NESTED EVENT LOOP */
    pump_disarm();
    g_dialogs.removeAll(dlg.data());
    char *out = nullptr;
    if (rc == QDialog::Accepted && dlg) {
        out = strdup(dlg->selectedColor().name().toUtf8().constData());
    } else if (cancelled) {
        *cancelled = 1;
    }
    if (dlg) {
        delete dlg;
    }
    return out;
}

extern "C" int gb_qt_choose_font(void *window, const char *family, double size, int bold,
                                 int italic, char **family_out, double *size_out,
                                 int *bold_out, int *italic_out, int *cancelled,
                                 char *err, size_t err_size) {
    if (cancelled) {
        *cancelled = 0;
    }
    QWidget *parent = dialog_parent(window, err, err_size);
    if (!parent) {
        return 0;
    }
    QPointer<QFontDialog> dlg = new QFontDialog(parent);
    dlg->setOption(QFontDialog::DontUseNativeDialog, true);
    dlg->setWindowTitle(parent->windowTitle());
    QFont f = parent->font();
    if (family && *family) {
        f.setFamily(QString::fromUtf8(family));
    }
    if (size > 0) {
        f.setPointSizeF(size);
    }
    f.setBold(bold > 0);
    f.setItalic(italic > 0);
    dlg->setCurrentFont(f);
    g_dialogs.append(dlg.data());
    pump_arm(50);
    int rc = dlg->exec();                   /* NESTED EVENT LOOP */
    pump_disarm();
    g_dialogs.removeAll(dlg.data());
    int got = 0;
    if (rc == QDialog::Accepted && dlg) {
        /* A PROGRAM'S ANSWER IS THE FONT IT GAVE. The dialog reads a font
         * back through its style list, by the style's name, so a bold italic
         * DejaVu Sans ("Bold Oblique") came back plain -- measured. A
         * person's choice is the dialog's own. */
        QVariant given = dlg->property("_gb_answer");
        QFont s = given.isValid() ? given.value<QFont>() : dlg->selectedFont();
        *family_out = strdup(s.family().toUtf8().constData());
        *size_out = s.pointSizeF();
        *bold_out = s.bold();
        *italic_out = s.italic();
        got = 1;
    } else if (cancelled) {
        *cancelled = 1;
    }
    if (dlg) {
        delete dlg;
    }
    return got;
}

extern "C" int gb_qt_answer_font(const char *family, double size, int bold, int italic,
                                 char *err, size_t err_size) {
    QFontDialog *fd = g_dialogs.isEmpty() ? nullptr : qobject_cast<QFontDialog *>(g_dialogs.last());
    if (!fd) {
        say(err, err_size, g_dialogs.isEmpty() ? "no dialog is open"
                                               : "the open dialog is not a font chooser, so a font does not answer it");
        return 0;
    }
    QFont f = fd->currentFont();
    if (family && *family) {
        f.setFamily(QString::fromUtf8(family));
    }
    if (size > 0) {
        f.setPointSizeF(size);
    }
    if (bold >= 0) {
        f.setBold(bold);
    }
    if (italic >= 0) {
        f.setItalic(italic);
    }
    fd->setCurrentFont(f);
    fd->setProperty("_gb_answer", QVariant::fromValue(f));
    fd->accept();
    return 1;
}

/* ASK FOR A TEXT (§3 #14): Qt's own input dialog, on the dialog stack so
 * `ui.answer` reaches it, the result code deciding as a chooser's does */
extern "C" char *gb_qt_ask(void *window, const char *prompt, const char *value,
                           int *cancelled, char *err, size_t err_size) {
    if (cancelled) {
        *cancelled = 0;
    }
    QWidget *parent = dialog_parent(window, err, err_size);
    if (!parent) {
        return nullptr;
    }
    QPointer<QInputDialog> dlg = new QInputDialog(parent);
    dlg->setInputMode(QInputDialog::TextInput);
    dlg->setWindowTitle(parent->windowTitle());
    dlg->setLabelText(QString::fromUtf8(prompt ? prompt : ""));
    dlg->setTextValue(QString::fromUtf8(value ? value : ""));
    g_dialogs.append(dlg.data());
    pump_arm(50);
    int rc = dlg->exec();                   /* NESTED EVENT LOOP */
    pump_disarm();
    g_dialogs.removeAll(dlg.data());
    char *out = nullptr;
    if (rc == QDialog::Accepted && dlg) {
        out = strdup(dlg->textValue().toUtf8().constData());
    } else if (cancelled) {
        *cancelled = 1;
    }
    if (dlg) {
        delete dlg;
    }
    return out;
}

extern "C" int gb_qt_answer(int value, char *err, size_t err_size) {
    if (g_dialogs.isEmpty()) {
        say(err, err_size, "no dialog is open");
        return 0;
    }
    /* A PICKER: true takes what it shows, false cancels */
    if (qobject_cast<QColorDialog *>(g_dialogs.last()) || qobject_cast<QFontDialog *>(g_dialogs.last())) {
        if (value) {
            g_dialogs.last()->accept();
        } else {
            g_dialogs.last()->reject();
        }
        return 1;
    }
    /* AN ASKED TEXT: true takes what is in its line, false cancels */
    if (QInputDialog *in = qobject_cast<QInputDialog *>(g_dialogs.last())) {
        if (value) {
            in->accept();
        } else {
            in->reject();
        }
        return 1;
    }
    /* A CHOOSER'S ANSWER IS A PATH, so `true` has no meaning here -- accept
     * WHAT? -- while `false` does: it is a cancel, which is what a timeout or
     * a program giving up actually wants to say. Refusing the one and honouring
     * the other is the difference between a verb that reads clearly and one
     * that guesses which file you meant. */
    if (GbQtChooser *ch = innermost_chooser()) {
        if (!value) {
            /* THE REAL CANCEL BUTTON, for the reason just below: it is what a
             * person presses. `reject()` is the fallback for a layout that has
             * none, rather than the route. */
            QDialogButtonBox *bb =
                ch->findChild<QDialogButtonBox *>(QStringLiteral("buttonBox"));
            QAbstractButton *no = nullptr;
            if (bb) {
                const QList<QAbstractButton *> buttons = bb->buttons();
                for (QAbstractButton *b : buttons) {
                    if (bb->buttonRole(b) == QDialogButtonBox::RejectRole) {
                        no = b;
                        break;
                    }
                }
            }
            if (no) {
                no->click();
            } else {
                ch->drive_reject();
            }
            return 1;
        }
        say(err, err_size,
            "the open dialog is a file chooser, so `true` does not say which "
            "file -- give ui.answer the path instead");
        return 0;
    }
    QMessageBox *box = qobject_cast<QMessageBox *>(g_dialogs.last());
    if (!box) {
        say(err, err_size, "the open dialog cannot be answered");
        return 0;
    }
    /* CLICK THE REAL BUTTON rather than calling done() with a code: the button
     * is what a person presses, so pressing it exercises the same path and
     * cannot drift from what the box actually offers. A box with no such
     * button (an `inform` answered `false`) falls back to its only one, since
     * "answer it" is the request either way. */
    QAbstractButton *b = box->button(value ? QMessageBox::Yes : QMessageBox::No);
    if (!b) {
        b = box->button(QMessageBox::Ok);
    }
    if (!b) {
        say(err, err_size, "the open dialog has no button to press");
        return 0;
    }
    b->click();
    return 1;
}

/* The button a person presses to say yes, whatever this mode calls it: Open,
 * Save or Choose. Found BY ROLE rather than by label, because the label is
 * translated and the role is not. */
static QAbstractButton *chooser_accept_button(GbQtChooser *ch) {
    QDialogButtonBox *bb =
        ch->findChild<QDialogButtonBox *>(QStringLiteral("buttonBox"));
    if (!bb) {
        return nullptr;
    }
    const QList<QAbstractButton *> buttons = bb->buttons();
    for (QAbstractButton *b : buttons) {
        if (bb->buttonRole(b) == QDialogButtonBox::AcceptRole) {
            return b;
        }
    }
    return nullptr;
}

extern "C" int gb_qt_answer_path(const char *path, char *err,
                                 size_t err_size) {
    if (g_dialogs.isEmpty()) {
        say(err, err_size, "no dialog is open");
        return 0;
    }
    /* A COLOUR PICKER is answered with a colour's text, `#rrggbb` */
    if (QColorDialog *cd = qobject_cast<QColorDialog *>(g_dialogs.last())) {
        QColor c(QString::fromUtf8(path ? path : ""));
        if (!c.isValid()) {
            say(err, err_size, QByteArray("`") + (path ? path : "") +
                               "` is not a colour -- a colour chooser is answered with #rrggbb");
            return 0;
        }
        cd->setCurrentColor(c);
        cd->accept();
        return 1;
    }
    if (qobject_cast<QFontDialog *>(g_dialogs.last())) {
        say(err, err_size, "the open dialog is a font chooser, answered with a font record "
                           "({ family, size, bold, italic }) rather than a text");
        return 0;
    }
    /* AN ASKED TEXT is answered with the text, put in its line and accepted */
    if (QInputDialog *in = qobject_cast<QInputDialog *>(g_dialogs.last())) {
        in->setTextValue(QString::fromUtf8(path ? path : ""));
        in->accept();
        return 1;
    }
    GbQtChooser *ch = innermost_chooser();
    if (!ch) {
        say(err, err_size,
            "the open dialog is a message box, which is answered with true or "
            "false rather than with a path");
        return 0;
    }
    QString p = QString::fromUtf8(path ? path : "");
    if (p.isEmpty()) {
        say(err, err_size, "ui.answer needs a path, or false to cancel");
        return 0;
    }
    /* TYPED IN, NOT selectFile()'d, and that was measured rather than chosen:
     * `selectFile` is IGNORED while the dialog is visible and its name field
     * has focus -- deliberately, so Qt never overwrites what somebody is
     * typing -- so the obvious implementation left the selection EMPTY and the
     * accept silently refused. Writing the field is what selectFile does
     * internally when it is allowed to. */
    QLineEdit *field = ch->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
    QAbstractButton *go = chooser_accept_button(ch);
    if (!field || !go) {
        /* A LAYOUT WE DO NOT RECOGNISE SAYS SO rather than doing nothing: a
         * silent no-op here leaves a program waiting for a person who is not
         * there, and a hang is not a failure. */
        say(err, err_size,
            "this chooser does not have the name field and button Qt usually "
            "gives it, so it cannot be answered from the program");
        return 0;
    }
    field->setText(p);
    /* QT'S OWN RULE DECIDES, not ours. It disables the button for a path this
     * mode cannot accept -- measured, an absent file in an `ExistingFile`
     * chooser -- so the refusal is the chooser's own and cannot drift from what
     * it would do for a person. The message asks QFileInfo only to say WHY. */
    if (!go->isEnabled()) {
        QFileInfo info(p);
        if (!info.exists()) {
            say(err, err_size,
                QByteArray("this chooser will not take `") + p.toUtf8()
                    + "`, which is not there");
        } else {
            say(err, err_size,
                QByteArray("this chooser will not take `") + p.toUtf8() + "`");
        }
        return 0;
    }
    go->click();
    if (ch->result() != QDialog::Accepted) {
        say(err, err_size,
            QByteArray("the chooser did not accept `") + p.toUtf8() + "`");
        return 0;
    }
    return 1;
}

extern "C" char *gb_qt_choose(void *window, int kind, const char *title,
                              const char *folder, const char *name,
                              const char *filter, int *cancelled, char *err,
                              size_t err_size) {
    if (cancelled) {
        *cancelled = 0;
    }
    QWidget *parent = dialog_parent(window, err, err_size);
    if (!parent) {
        return nullptr;
    }
    /* ON THE HEAP BEHIND A QPointer, for the reason `show_box` records: a
     * stack-allocated QObject GIVEN A PARENT is a double free, and the parent
     * is wanted so Qt centres the chooser on the window and makes it modal to
     * it. */
    QPointer<GbQtChooser> dlg = new GbQtChooser(parent);
    dlg->setOption(QFileDialog::DontUseNativeDialog, true);   /* measured; §0.16 */
    switch (kind) {
    case GB_UI_PICK_SAVE:
        dlg->setFileMode(QFileDialog::AnyFile);
        dlg->setAcceptMode(QFileDialog::AcceptSave);
        break;
    case GB_UI_PICK_FOLDER:
        dlg->setFileMode(QFileDialog::Directory);
        dlg->setOption(QFileDialog::ShowDirsOnly, true);
        break;
    default:
        dlg->setFileMode(QFileDialog::ExistingFile);
        dlg->setAcceptMode(QFileDialog::AcceptOpen);
        break;
    }
    /* THE WINDOW'S OWN TITLE WHEN NONE IS GIVEN, which is what `show_box`
     * already does: a dialog belonging to no named thing is a dialog a person
     * cannot place. */
    dlg->setWindowTitle(title && *title ? QString::fromUtf8(title)
                                        : parent->windowTitle());
    if (folder && *folder) {
        dlg->setDirectory(QString::fromUtf8(folder));
    }
    if (filter && *filter) {
        /* `;;` IS QT'S OWN SEPARATOR and splitting here is what lets the
         * gBASIC side take a LIST -- a caller should not have to know that
         * two semicolons mean "or". A single string passes through unchanged,
         * so somebody who does know Qt's spelling loses nothing. */
        dlg->setNameFilters(QString::fromUtf8(filter).split(QStringLiteral(";;"),
                                                            Qt::SkipEmptyParts));
    }
    if (name && *name) {
        dlg->selectFile(QString::fromUtf8(name));
    }
    g_dialogs.append(dlg.data());
    pump_arm(50);
    int rc = dlg->exec();                   /* NESTED EVENT LOOP */
    pump_disarm();
    g_dialogs.removeAll(dlg.data());
    char *out = nullptr;
    /* THE RESULT CODE DECIDES, NOT THE SELECTION. Measured: a REJECTED
     * QFileDialog still reports selectedFiles(), so reading the list without
     * asking whether it was accepted hands back a path for a dialog the person
     * cancelled -- an ordinary-looking answer that is simply not true. */
    if (rc == QDialog::Accepted && dlg) {
        QStringList chosen = dlg->selectedFiles();
        if (!chosen.isEmpty()) {
            out = strdup(chosen.first().toUtf8().constData());
        }
    }
    if (!out && cancelled) {
        *cancelled = 1;
    }
    if (dlg) {
        delete dlg;
    }
    return out;
}

/* WHAT IS OPEN. Built before the fixture, because `title:` and `filter:` are
 * otherwise accepted and unobservable -- the hole a leaf's `label:` sat in for
 * four increments (§0.8). */
extern "C" int gb_qt_dialog_info(char **kind, char **title, char **text,
                                 char **folder, char **filter) {
    if (kind)   { *kind = nullptr; }
    if (title)  { *title = nullptr; }
    if (text)   { *text = nullptr; }
    if (folder) { *folder = nullptr; }
    if (filter) { *filter = nullptr; }
    if (g_dialogs.isEmpty()) {
        return 0;
    }
    QDialog *d = g_dialogs.last();
    if (title) {
        *title = strdup(d->windowTitle().toUtf8().constData());
    }
    if (GbQtChooser *ch = qobject_cast<GbQtChooser *>(d)) {
        if (kind) {
            *kind = strdup("chooser");
        }
        if (folder) {
            *folder = strdup(ch->directory().absolutePath().toUtf8().constData());
        }
        if (filter) {
            *filter = strdup(ch->nameFilters().join(QStringLiteral(";;"))
                                 .toUtf8().constData());
        }
        return 1;
    }
    if (qobject_cast<QColorDialog *>(d) || qobject_cast<QFontDialog *>(d)) {
        if (kind) {
            *kind = strdup(qobject_cast<QColorDialog *>(d) ? "color" : "font");
        }
        return 1;
    }
    if (QInputDialog *in = qobject_cast<QInputDialog *>(d)) {
        if (kind) {
            *kind = strdup("ask");
        }
        if (text) {
            *text = strdup(in->labelText().toUtf8().constData());
        }
        return 1;
    }
    if (QMessageBox *box = qobject_cast<QMessageBox *>(d)) {
        if (kind) {
            *kind = strdup("message");
        }
        if (text) {
            *text = strdup(box->text().toUtf8().constData());
        }
        return 1;
    }
    if (kind) {
        *kind = strdup("dialog");
    }
    return 1;
}

extern "C" int gb_qt_close(void *window, char *err, size_t err_size) {
    GbQtNode *n = (GbQtNode *)window;
    /* A CLOSE ALREADY IN FLIGHT MAY NOT BE FINISHED FROM INSIDE ITSELF, and
     * that is the whole reason `closing` exists. A `closed` handler runs while
     * the window is still registered -- which is what makes it useful -- so it
     * can reach this function again, and on the path that did NOT come through
     * here (the window manager's button, or an invoked `close`) the widget is
     * still ours to delete. Deleting it there destroys the event filter
     * currently executing, the node the outer frame is about to hand to
     * `g_closed`, and the widget both are parented to.
     *
     * MEASURED, AND BY PERTURBATION RATHER THAN BY READING: with this guard
     * written as `!n->widget` alone it caught only the `ui.close` path, where
     * nulling the widget below already stops a second entry -- so removing the
     * flag left the suite GREEN and the event-driven case segfaulted with no
     * output at all, block-buffered stdout going with the crash. Both
     * conditions are checked, and they answer in the same words because from
     * the caller's side they are the same situation. */
    if (!n || !n->widget || n->closing) {
        say(err, err_size, "that window is already closing");
        return 0;
    }
    QWidget *w = n->widget;
    /* THE BOOKKEEPING FIRST AND DIRECTLY, not through the event. `node_closed`
     * sets `closing`, so the filter below becomes a no-op and the handler sees
     * exactly what it sees on the window manager's path -- a window still
     * registered and still whole. Doing it here rather than relying on
     * `close()` is what makes the accepted-modal case work at all, since Qt
     * delivers no event for it. */
    (void)node_closed(n);
    /* CLEARED BEFORE CLOSING, and that order is the guard: a handler can reach
     * this function again, and `w` is held locally so only one call owns the
     * delete. */
    n->widget = nullptr;
    w->close();          /* Qt's own hide and cleanup; the filter is spent */
    delete w;            /* measured safe: close() has returned */
    node_retire(n);
    return 1;
}

extern "C" int gb_qt_show_modal(void *window, int *accepted, char *err,
                                size_t err_size) {
    GbQtNode *n = (GbQtNode *)window;
    QDialog *d = n ? qobject_cast<QDialog *>(n->widget) : nullptr;
    if (!d) {
        say(err, err_size, "that window was not opened modally");
        return 0;
    }
    /* 50ms IS gBASIC'S OWN POLL TIMEOUT, the same number and the same reason
     * `show_box` gives: a source serviced on this timer is serviced exactly as
     * often as it would be with Qt out of the picture. The count simply goes
     * deeper when `ui.run()` already armed one. */
    pump_arm(50);
    int rc = d->exec();                     /* NESTED EVENT LOOP */
    pump_disarm();
    if (accepted) {
        *accepted = (rc == QDialog::Accepted) ? 1 : 0;
    }
    return 1;
}

extern "C" int gb_qt_answer_modal(void *window, int accept, char *err,
                                  size_t err_size) {
    GbQtNode *n = (GbQtNode *)window;
    QDialog *d = n ? qobject_cast<QDialog *>(n->widget) : nullptr;
    if (!d) {
        /* NAMED HERE RATHER THAN LEFT TO QT, although Qt would also refuse:
         * a QWidget has no `accept` at all, so the by-name route would answer
         * "a QWidget emits no..." about a method, which names the wrong thing.
         * What the author needs to hear is that this window was not opened
         * modally. */
        say(err, err_size, "that window was not opened modally");
        return 0;
    }
    /* `done()` RATHER THAN accept()/reject(), which are the same call with the
     * code baked in -- one path, so the two answers cannot diverge. */
    d->done(accept ? QDialog::Accepted : QDialog::Rejected);
    return 1;
}

extern "C" void gb_qt_show(void *window) {
    GbQtNode *n = (GbQtNode *)window;
    if (n && n->widget) {
        n->widget->show();
    }
}

/* gBASIC'S SOURCES RIDE A QT TIMER. Qt owns the wait, so they cannot have a
 * poll of their own; a Qt timer is serviced inside a NESTED Qt loop exactly as
 * a QSocketNotifier is, which is the property that makes direction A survive a
 * modal dialog. Only armed when there is something to service.
 *
 * REFERENCE-COUNTED, AND THAT IS NOT TIDINESS -- it is what makes the promise
 * UNIFORM. The pump used to live inside `gb_qt_run`, so a dialog opened
 * BEFORE the program handed over the thread had no pump at all: `exec()`
 * opened a nested loop with nothing servicing gBASIC, so a timer could not
 * fire and a program could not answer its own dialog. MEASURED -- the first
 * `ui.confirm` written outside `ui.run()` hung until a 30s timeout. A dialog
 * arms it too now, so "gBASIC's own work keeps running while a box is up" is
 * true wherever the box was opened from, rather than only in the arrangement
 * the pump happened to be written for. */
static GbQtRelay *g_pump = nullptr;
static int g_pump_depth = 0;

static void pump_arm(int tick_ms) {
    if (g_pump_depth++ > 0) {
        return;                      /* already running, inner loop or dialog */
    }
    if (!g_tick || tick_ms <= 0 || !g_app) {
        return;
    }
    g_pump = new GbQtRelay();
    g_pump->setParent(g_app);
    QTimer *t = new QTimer(g_pump);
    QObject::connect(t, &QTimer::timeout, g_pump, &GbQtRelay::tick);
    t->start(tick_ms);
}

static void pump_disarm(void) {
    if (--g_pump_depth > 0) {
        return;
    }
    if (g_pump) {
        delete g_pump;
        g_pump = nullptr;
    }
}

extern "C" int gb_qt_run(int tick_ms) {
    if (!g_app) {
        return -1;
    }
    pump_arm(tick_ms);
    int rc = g_app->exec();
    pump_disarm();
    return rc;
}

/* `exit(0)` AND NOT `quit()`, WHICH IS A CORRECTION RATHER THAN A PREFERENCE.
 * MEASURED on Qt 6.10.2: `QCoreApplication::quit()` CLOSES EVERY TOP-LEVEL
 * WINDOW (it calls closeAllWindows), where `exit(0)` ends the loop and leaves
 * them alone -- the widget is still visible afterwards.
 *
 * SO `ui.stop()` WAS DISMISSING THE PROGRAM'S WINDOWS as a side effect of
 * asking for the thread back, and nothing could see it: the windows were
 * merely HIDDEN, every part stayed readable, and no fixture asked whether the
 * window was still up. It surfaced only once a close became bookkeeping, when
 * a program that reads its window after `ui.run()` returned started being
 * told it was not open (measured: eight read one textually after `ui.run()`,
 * exactly one actually broke).
 *
 * `ui.stop()` MEANS "GIVE ME THE THREAD BACK" and nothing more. A program that
 * wants its window gone says `ui.close`, and the person who wants it gone
 * presses the button; neither is what `stop` asks for, and firing `on
 * <win>.closed` on an orderly shutdown would make that handler mean two
 * different things. */
extern "C" void gb_qt_stop(void) {
    if (g_app) {
        QCoreApplication::exit(0);
    }
}

extern "C" void gb_qt_end(void) {
    if (getenv("GB_QT_DEPTH_TRACE")) {
        fprintf(stderr, "GB_QT_DEPTH_MAX=%d\n", g_handler_max);
    }
    /* ANY ITEM STILL WAITING GOES HERE, so a program that never calls another
     * verb after a refresh leaks nothing. */
    retired_items_drain();
    /* A WINDOW WAITING TO BE RETIRED is deleted by the loop below like any
     * other -- its node still holds the widget -- so the list is only cleared,
     * never drained, because draining it would delete the same widget twice. */
    g_retired.clear();
    /* A WINDOW IS THE ONE WIDGET WITH NO QT PARENT, so it is the one this has
     * to delete; everything else goes with it, Qt owning its children. The
     * nodes themselves are ours either way. */
    for (int i = 0; i < g_nodes.size(); i++) {
        if (g_nodes[i]->root == g_nodes[i] && g_nodes[i]->widget) {
            delete g_nodes[i]->widget;
            g_nodes[i]->widget = nullptr;
        }
    }
    for (int i = 0; i < g_nodes.size(); i++) {
        delete g_nodes[i];
    }
    g_nodes.clear();
    delete g_app;
    g_app = nullptr;
}

/* ===========================================================================
 * A CONTAINER WHOSE CHILDREN CHANGE (§0.27)
 *
 * `ui.refresh(win, name, items)` reconciles a named container's children
 * against the record, keeping what has not changed. The C side drives the
 * walk; these are the four things it cannot do for itself.
 *
 * WHY A RECONCILE RATHER THAN A REBUILD, measured in C++ before any of it was
 * written: a QPlainTextEdit taken out of a QTabWidget and put back keeps its
 * text AND its undo stack (`isUndoAvailable` 1), and so does one removed from
 * a box layout and re-inserted -- it is even visible again with no `show()`.
 * A rebuild loses both, which for an editor is the whole of what a person had.
 *
 * AND WHY "ABSENT" MEANS DELETED: also measured, a child dropped from a box
 * layout and NOT deleted stays PARENTED AND VISIBLE, floating at its old
 * geometry. So unhooking is not enough -- the widget goes, and its name goes
 * out of the registry with it, or `ui.read` answers from something nobody can
 * see. That is §0.17's rule for a dismissed window one level in.
 * ========================================================================= */

/* The children a container holds, in the order the user sees them. Asked of
 * QT rather than of any list of ours, for the reason `ui.at` and `ui.pane`
 * are: a remembered order would agree with an order that was never applied. */
/* A PART'S CAPTION IN A BOX: the QLabel `caption_for` placed before it, found
 * the one way `ui.label` finds it, by its buddy. A caption is its own layout
 * item, so everything that walks, moves or drops a box's children has to treat
 * the pair as one: until 2026-11-03 nothing did, and a reorder left every
 * caption piled at the end of the box, a drop left the dropped part's caption
 * on screen, and ui.children listed each caption as a nameless child. */
static QLabel *box_caption_of(QBoxLayout *b, QWidget *w) {
    for (int i = 0; b && w && i < b->count(); i++) {
        QLabel *l = qobject_cast<QLabel *>(b->itemAt(i)->widget());
        if (l && l->buddy() == w) {
            return l;
        }
    }
    return nullptr;
}

static int box_is_caption(QBoxLayout *b, QWidget *w) {
    QLabel *l = qobject_cast<QLabel *>(w);
    return l && l->buddy() && b->indexOf(l->buddy()) >= 0;
}

static QVector<QWidget *> container_children(GbQtNode *c) {
    QVector<QWidget *> out;
    if (!c || !c->widget) {
        return out;
    }
    if (QTabWidget *tw = qobject_cast<QTabWidget *>(c->widget)) {
        for (int i = 0; i < tw->count(); i++) {
            out.append(tw->widget(i));
        }
        return out;
    }
    if (QBoxLayout *b = qobject_cast<QBoxLayout *>(c->layout)) {
        for (int i = 0; i < b->count(); i++) {
            QWidget *w = b->itemAt(i)->widget();
            if (w && !box_is_caption(b, w)) {
                out.append(w);
            }
        }
    }
    return out;
}

static GbQtNode *node_for_widget(GbQtNode *root, QWidget *w) {
    if (!w) {
        return nullptr;
    }
    for (int i = 0; i < g_nodes.size(); i++) {
        if (g_nodes[i]->widget == w && g_nodes[i]->root == root) {
            return g_nodes[i];
        }
    }
    return nullptr;
}

/* RESOLVE A NAMED CONTAINER, and refuse anything a reconcile cannot order.
 * NAMED BY NAME AND NOT BY POSITION, because a position is the one thing that
 * changes when the record is reordered -- which is the very operation this
 * verb performs. */
extern "C" void *gb_qt_container_node(void *window, const char *name,
                                      char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name || !*name) {
        say(err, err_size, "that window is not open");
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    if (!o) {
        say(err, err_size, QByteArray("this window has no container named `")
                               + name + "`");
        return nullptr;
    }
    QWidget *w = qobject_cast<QWidget *>(o);
    GbQtNode *n = w ? node_for_widget(root, w) : nullptr;
    if (!n) {
        say(err, err_size, QByteArray("`") + name + "` is not a container");
        return nullptr;
    }
    /* THE ADMITTED SET IS SMALL AND SAID SO. A QTabWidget orders by tab index
     * and a box layout by position; a SPLITTER cannot be named at all (§0.19,
     * its one slot is the direction) and a `cells` GRID has declared
     * positions, so reconciling one would have to invent them. Refused by
     * name rather than quietly doing nothing. */
    if (qobject_cast<QTabWidget *>(n->widget)) {
        return n;
    }
    if (qobject_cast<QBoxLayout *>(n->layout)) {
        return n;
    }
    say(err, err_size,
        QByteArray("`") + name + "` holds its children in a way that cannot be "
        "reconciled; a `tabs`, a `column`, a `row` and a `group` can");
    return nullptr;
}

extern "C" const char *gb_qt_node_word(void *node) {
    GbQtNode *n = (GbQtNode *)node;
    return n ? n->word.constData() : "";
}

/* A CHILD OF THIS CONTAINER, BY NAME. The registry is flat, so a name alone
 * would find a widget anywhere in the window -- the same hazard the menu
 * oracle records -- hence the containment test, which is what makes this
 * answer "a child of THIS container" rather than "a part with that name". */
extern "C" void *gb_qt_child_named(void *container, const char *name) {
    GbQtNode *c = (GbQtNode *)container;
    if (!c || !c->root || !name || !*name) {
        return nullptr;
    }
    QObject *o = c->root->parts.value(QString::fromUtf8(name), nullptr);
    QWidget *w = qobject_cast<QWidget *>(o);
    if (!w) {
        return nullptr;
    }
    QVector<QWidget *> kids = container_children(c);
    for (int i = 0; i < kids.size(); i++) {
        if (kids[i] == w) {
            return node_for_widget(c->root, w);
        }
    }
    return nullptr;
}

extern "C" int gb_qt_child_count(void *container) {
    return container_children((GbQtNode *)container).size();
}

extern "C" void *gb_qt_child_at(void *container, int index) {
    GbQtNode *c = (GbQtNode *)container;
    QVector<QWidget *> kids = container_children(c);
    if (index < 0 || index >= kids.size()) {
        return nullptr;
    }
    return node_for_widget(c->root, kids[index]);
}

/* PUT A CHILD AT A POSITION. A move, never a rebuild: `moveTab` for a tab and
 * removeWidget/insertWidget for a box, both of which measured as keeping the
 * widget's text and undo stack. */
extern "C" int gb_qt_child_place(void *container, void *child, int position,
                                 char *err, size_t err_size) {
    GbQtNode *c = (GbQtNode *)container;
    GbQtNode *k = (GbQtNode *)child;
    if (!c || !k || !k->widget) {
        say(err, err_size, "that child cannot be placed");
        return 0;
    }
    if (QTabWidget *tw = qobject_cast<QTabWidget *>(c->widget)) {
        int at = tw->indexOf(k->widget);
        if (at < 0) {
            say(err, err_size, "that child is not in this tab set");
            return 0;
        }
        if (at != position && position >= 0 && position < tw->count()) {
            tw->tabBar()->moveTab(at, position);
        }
        return 1;
    }
    if (QBoxLayout *b = qobject_cast<QBoxLayout *>(c->layout)) {
        /* POSITIONS COUNT PARTS, NOT LAYOUT ITEMS: a captioned part is two
         * items, its caption and itself, and moves as the pair. */
        QVector<QWidget *> parts = container_children(c);
        int at = parts.indexOf(k->widget);
        if (at < 0) {
            say(err, err_size, "that child is not in this box");
            return 0;
        }
        if (at == position) {
            return 1;
        }
        QLabel *cap = box_caption_of(b, k->widget);
        if (cap) {
            b->removeWidget(cap);
        }
        b->removeWidget(k->widget);
        parts.remove(at);
        int index;
        if (position >= 0 && position < parts.size()) {
            QLabel *before = box_caption_of(b, parts[position]);
            index = b->indexOf(before ? (QWidget *)before : parts[position]);
        } else if (!parts.isEmpty()) {
            index = b->indexOf(parts.last()) + 1;
        } else {
            index = 0;
        }
        if (cap) {
            b->insertWidget(index++, cap);
            cap->setVisible(true);
        }
        b->insertWidget(index, k->widget);
        k->widget->setVisible(true);
        /* LAID OUT NOW, as a drop is (below): Qt 6.10 had the moved part in
         * place when it was read straight after, Qt 6.4 still had it where it
         * was (y 356 where a fresh box says 100; riscv64's Ubuntu 24.04,
         * 2026-11-11), so the answer was the Qt version's rather than ours. */
        b->activate();
        return 1;
    }
    say(err, err_size, "that container cannot order its children");
    return 0;
}

/* A TAB'S CAPTION, re-read from the record. The one thing `setTabText` is
 * needed for, and the reason a reconcile cannot key on the caption: it is
 * exactly what changes. */
extern "C" int gb_qt_child_caption(void *container, void *child,
                                   const char *text, char *err,
                                   size_t err_size) {
    GbQtNode *c = (GbQtNode *)container;
    GbQtNode *k = (GbQtNode *)child;
    if (!c || !k || !k->widget) {
        say(err, err_size, "that child has no caption");
        return 0;
    }
    QTabWidget *tw = qobject_cast<QTabWidget *>(c->widget);
    if (!tw) {
        return 1;       /* only a tab set has captions; nothing to do */
    }
    int at = tw->indexOf(k->widget);
    if (at < 0) {
        say(err, err_size, "that child is not in this tab set");
        return 0;
    }
    tw->setTabText(at, QString::fromUtf8(text ? text : ""));
    return 1;
}

/* THE NAME OF A CHILD AT A POSITION, which is the ORDER ORACLE and was built
 * because the claim had nothing to check it with: `ui.tabs` answers a tab
 * set's captions, and a `column`'s order is observable through NOTHING --
 * `ui.at` answers coordinates for a `cells` grid only (§0.8 says so), so the
 * first draft of the fixture asked it and was told `a` is not in a `cells`.
 *
 * ASKED OF THE REGISTRY BY WIDGET, because a node carries its word and not its
 * name; the reverse lookup is a walk over the window's own parts, which is
 * small and is the only place that knows what a thing is called. */
extern "C" char *gb_qt_child_name(void *container, int index) {
    GbQtNode *c = (GbQtNode *)container;
    if (!c || !c->root) {
        return nullptr;
    }
    QVector<QWidget *> kids = container_children(c);
    if (index < 0 || index >= kids.size()) {
        return nullptr;
    }
    for (QHash<QString, QObject *>::const_iterator it = c->root->parts.begin();
         it != c->root->parts.end(); ++it) {
        if (it.value() == kids[index]) {
            return strdup(it.key().toUtf8().constData());
        }
    }
    return strdup("");      /* a child nobody named: present, and anonymous */
}

extern "C" int gb_qt_tab_count(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name) {
        return -1;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    QTabWidget *tw = qobject_cast<QTabWidget *>(o);
    return tw ? tw->count() : -1;
}

extern "C" char *gb_qt_tab_caption(void *window, const char *name, int index) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root || !name) {
        return nullptr;
    }
    QObject *o = root->parts.value(QString::fromUtf8(name), nullptr);
    QTabWidget *tw = qobject_cast<QTabWidget *>(o);
    if (!tw || index < 0 || index >= tw->count()) {
        return nullptr;
    }
    return strdup(tw->tabText(index).toUtf8().constData());
}

/* DROP A CHILD: out of the container, out of the registry, and deleted.
 * EVERY NAME IN THE SUBTREE GOES, not just the child's own -- a tab page holds
 * an editor with a name of its own, and leaving that behind would leave the
 * registry pointing at freed memory, which is a use-after-free a correct
 * answer would not reveal. The nodes are ours, so their widget pointers are
 * nulled before the delete rather than left dangling for `node_for_widget`. */
extern "C" int gb_qt_child_drop(void *container, void *child, char *err,
                                size_t err_size) {
    GbQtNode *c = (GbQtNode *)container;
    GbQtNode *k = (GbQtNode *)child;
    if (!c || !k || !k->widget || !c->root) {
        say(err, err_size, "that child cannot be dropped");
        return 0;
    }
    QWidget *w = k->widget;
    /* the names first, while the widget tree is still intact to be asked */
    QVector<QString> doomed;
    for (QHash<QString, QObject *>::const_iterator it = c->root->parts.begin();
         it != c->root->parts.end(); ++it) {
        QObject *o = it.value();
        if (o == w) {
            doomed.append(it.key());
            continue;
        }
        QWidget *ow = qobject_cast<QWidget *>(o);
        if (ow && w->isAncestorOf(ow)) {
            doomed.append(it.key());
            continue;
        }
        /* A QAction IS NOT A WIDGET and its parent chain is QObject's, so it
         * is walked rather than asked -- a menu built inside a dropped page
         * would otherwise keep its name. */
        for (QObject *p = o ? o->parent() : nullptr; p; p = p->parent()) {
            if (p == w) {
                doomed.append(it.key());
                break;
            }
        }
    }
    for (int i = 0; i < doomed.size(); i++) {
        c->root->parts.remove(doomed[i]);
    }
    for (int i = 0; i < g_nodes.size(); i++) {
        if (g_nodes[i]->widget && (g_nodes[i]->widget == w ||
                                   w->isAncestorOf(g_nodes[i]->widget))) {
            g_nodes[i]->widget = nullptr;
            g_nodes[i]->layout = nullptr;
        }
    }
    if (QTabWidget *tw = qobject_cast<QTabWidget *>(c->widget)) {
        int at = tw->indexOf(w);
        if (at >= 0) {
            tw->removeTab(at);
        }
    } else if (QBoxLayout *b = qobject_cast<QBoxLayout *>(c->layout)) {
        /* the caption goes with its part, or it stays on screen naming nothing */
        if (QLabel *cap = box_caption_of(b, w)) {
            b->removeWidget(cap);
            cap->setParent(nullptr);
            delete cap;
        }
        b->removeWidget(w);
        w->setParent(nullptr);
        delete w;
        /* LAID OUT NOW, not at the next event: measured, without this a part
         * read straight after the refresh still reported the position it had
         * beside the dropped one (y 97 where a fresh box says 161). */
        b->activate();
        return 1;
    }
    w->setParent(nullptr);
    delete w;
    return 1;
}

/* ===========================================================================
 * A `tree` (§0.28) -- rows with a DEPTH, drawn as a tree.
 *
 * ASKED FOR BY NAME ("a better looking tree view on the left"). What it adds
 * is the WIDGET and the DEPTH: measured, ten of the things the request calls
 * missing chrome -- headerHidden, rootIsDecorated, itemsExpandable,
 * indentation, animated, alternatingRowColors, uniformRowHeights,
 * allColumnsShowFocus, expandsOnDoubleClick, sortingEnabled -- are already
 * Q_PROPERTYs that the by-name route reaches, and `showGrid` does not exist on
 * a tree at all, so there are no grid lines to turn off.
 *
 * AN INDEX IS INTO THE DECLARED ROWS, NEVER INTO WHAT IS ON SCREEN, which is
 * measured rather than chosen: a collapsed child is NOT `isHidden()`, so Qt's
 * own NotHidden iterator still counts every row and there is no free "visible
 * index". A PRE-ORDER WALK reproduces the order the rows were given in, by
 * construction -- each row is added under the last row one level shallower --
 * so the index needs no bookkeeping of ours to stay meaningful.
 * ========================================================================= */

static QTreeWidget *tree_of(void *window, const char *name) {
    GbQtNode *root = (GbQtNode *)window;
    if (!root) {
        return nullptr;
    }
    return qobject_cast<QTreeWidget *>(
        root->parts.value(QString::fromUtf8(name), nullptr));
}

/* THE ITEM AT A DECLARED INDEX, by pre-order walk. `QTreeWidgetItemIterator`
 * walks in exactly that order, which is why nothing has to be remembered. */
static QTreeWidgetItem *tree_item_at(QTreeWidget *t, int index) {
    if (!t || index < 0) {
        return nullptr;
    }
    int at = 0;
    QTreeWidgetItemIterator it(t);
    while (*it) {
        if (at == index) {
            return *it;
        }
        at++;
        ++it;
    }
    return nullptr;
}

static int tree_index_of(QTreeWidget *t, QTreeWidgetItem *want) {
    if (!t || !want) {
        return -1;
    }
    int at = 0;
    QTreeWidgetItemIterator it(t);
    while (*it) {
        if (*it == want) {
            return at;
        }
        at++;
        ++it;
    }
    return -1;
}

extern "C" void *gb_qt_tree(void *parent, const char *name,
                            const char *const *headers, int columns,
                            char *err, size_t err_size) {
    GbQtNode *p = (GbQtNode *)parent;
    /* A SPLITTER PARENT HAS NO LAYOUT and still holds things -- the fourth
     * door to learn it, and the one the guard tier in run_ui_split.sh counts
     * so a fifth cannot be added without one. A file tree beside an editor is
     * the ordinary shape, so this is the parent it will usually have. */
    if (!p || (!p->layout && !qobject_cast<QSplitter *>(p->widget))) {
        say(err, err_size, "that container cannot hold a tree");
        return nullptr;
    }
    QTreeWidget *t = new QTreeWidget(p->widget);
    t->setColumnCount(columns > 0 ? columns : 1);
    QStringList caps;
    for (int i = 0; i < columns; i++) {
        caps << QString::fromUtf8(headers && headers[i] ? headers[i] : "");
    }
    t->setHeaderLabels(caps);
    /* THE SAME THREE DECISIONS A `table` MAKES, for the reasons recorded
     * there: whole rows are selected, one at a time because `ui.selected`
     * answers ONE index, and CLICK-TO-SORT IS OFF -- a sorted view would make
     * an index mean a different row in the view than in the data, which for a
     * tree would also destroy the nesting the depths describe. */
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setSortingEnabled(false);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    if (QBoxLayout *b = qobject_cast<QBoxLayout *>(p->layout)) {
        b->addWidget(t);
    } else if (QSplitter *sp = qobject_cast<QSplitter *>(p->widget)) {
        (void)sp;   /* parenting enrolled it as a pane already (§0.19) */
    } else if (QGridLayout *g = qobject_cast<QGridLayout *>(p->layout)) {
        g->addWidget(t, p->grid_row < 0 ? 0 : p->grid_row,
                     p->grid_col < 0 ? 0 : p->grid_col);
    } else if (!p->layout) {
        /* a tab page or a splitter pane: parenting is enrolment */
    } else {
        say(err, err_size, "that container cannot hold a tree");
        delete t;
        return nullptr;
    }
    GbQtNode *n = node_new();
    n->root = p->root;
    n->word = "tree";
    n->widget = t;
    if (name && *name && n->root) {
        register_part(n->root, name, t);
    }
    return n;
}

extern "C" int gb_qt_tree_clear(void *window, const char *name) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        return 0;
    }
    /* THE SELECTION'S CHANGE IS ANNOUNCED AFTER THE ROWS ARE GONE, NOT FROM
     * INSIDE THEIR REMOVAL. Qt 6.4 emits selectionChanged from within
     * takeTopLevelItem's beginRemoveRows when a selected row goes, so a
     * selection handler that refreshes this tree removed rows from inside
     * that removal, and Qt crashed in it (riscv64's Ubuntu 24.04, 6 of 10 runs
     * of run_ui_reentry, 2026-11-11). Qt 6.10 announces it once the removal is
     * over. So the selection model is held quiet while the rows go, and the
     * change -- the selection and the current item emptied -- is announced
     * afterwards, as 6.10 does: a handler still hears it (run_ui_reentry's
     * 2117 depends on that), just never mid-removal. */
    QItemSelectionModel *sm = t->selectionModel();
    const bool had_selection = sm && sm->hasSelection();
    const bool had_current = sm && sm->currentIndex().isValid();
    {
        /* the view too: Qt 6.4 also reached a handler through the tree's own
         * signals from inside takeChild's removal, with the selection model
         * already quiet (measured on the riscv64 VM, 9 of 10 runs) */
        QSignalBlocker quiet(sm);
        QSignalBlocker quiet_view(t);
        if (g_handler_depth == 0) {
            /* THE ORDINARY PATH IS UNCHANGED, which is what keeps this fix
             * from being a behaviour change: with no handler on the stack
             * there is no Qt call to outlive, so the items are deleted now as
             * they always were. */
            t->clear();
        } else {
            /* INSIDE A HANDLER: taken out rather than deleted.
             * `takeTopLevelItem` removes the row and hands us the item,
             * children and all, so the tree is empty -- which is what a
             * refresh means -- while every item stays ALIVE until the
             * outermost handler returns. See the note on `invoke_handler`. */
            while (t->topLevelItemCount() > 0) {
                g_retired_items.append(t->takeTopLevelItem(0));
            }
        }
    }
    if (sm && had_current) {
        emit sm->currentChanged(QModelIndex(), QModelIndex());
    }
    if (sm && had_selection) {
        emit sm->selectionChanged(QItemSelection(), QItemSelection());
    }
    return 1;
}

/* ONE ROW, AT A DEPTH. A row deeper than the last one by more than one level
 * is attached to the deepest ancestor there is rather than refused, because
 * the rows come from a program's own walk and a gap means "as deep as it can
 * go" -- refusing would turn an ordinary filtered listing into an error. */
extern "C" int gb_qt_tree_add(void *window, const char *name, int depth,
                              const char *const *cells, int columns) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        return 0;
    }
    QTreeWidgetItem *item = new QTreeWidgetItem();
    for (int i = 0; i < columns; i++) {
        item->setText(i, QString::fromUtf8(cells && cells[i] ? cells[i] : ""));
        if (int flags = stored_alignment(t, i)) {
            item->setTextAlignment(i, Qt::Alignment(flags));
        }
    }
    if (depth <= 0) {
        t->addTopLevelItem(item);
        t->expandItem(item);
        return 1;
    }
    /* THE PARENT IS THE LAST ROW ONE LEVEL SHALLOWER, which is what makes the
     * pre-order index equal the declared order. Found by walking back from the
     * last row rather than kept in a variable, so a reconcile or a refresh
     * needs no state carried between calls. */
    QTreeWidgetItem *prev = nullptr;
    int at = 0;
    QTreeWidgetItemIterator it(t);
    while (*it) {
        prev = *it;
        at++;
        ++it;
    }
    (void)at;
    QTreeWidgetItem *parent = prev;
    while (parent) {
        int d = 0;
        for (QTreeWidgetItem *up = parent->parent(); up; up = up->parent()) {
            d++;
        }
        if (d == depth - 1) {
            break;
        }
        parent = parent->parent();
    }
    if (!parent) {
        t->addTopLevelItem(item);
    } else {
        parent->addChild(item);
        parent->setExpanded(true);
    }
    return 1;
}

extern "C" int gb_qt_tree_depth(void *window, const char *name, int row) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        return -2;          /* not a tree at all: a different answer */
    }
    QTreeWidgetItem *item = tree_item_at(t, row);
    if (!item) {
        return -1;          /* no such row */
    }
    int d = 0;
    for (QTreeWidgetItem *up = item->parent(); up; up = up->parent()) {
        d++;
    }
    return d;
}

extern "C" int gb_qt_tree_rows(void *window, const char *name) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        return -1;
    }
    int n = 0;
    QTreeWidgetItemIterator it(t);
    while (*it) {
        n++;
        ++it;
    }
    return n;
}

extern "C" char *gb_qt_tree_get(void *window, const char *name, int row,
                                int col) {
    QTreeWidget *t = tree_of(window, name);
    QTreeWidgetItem *item = tree_item_at(t, row);
    if (!item || col < 0 || col >= t->columnCount()) {
        return nullptr;
    }
    return strdup(item->text(col).toUtf8().constData());
}

extern "C" char *gb_qt_tree_heading(void *window, const char *name, int col) {
    QTreeWidget *t = tree_of(window, name);
    if (!t || col < 0 || col >= t->columnCount()) {
        return nullptr;
    }
    return strdup(t->headerItem()->text(col).toUtf8().constData());
}

extern "C" int gb_qt_tree_selected(void *window, const char *name) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        return -2;          /* not a tree: distinct from "nobody has chosen" */
    }
    QList<QTreeWidgetItem *> chosen = t->selectedItems();
    if (!chosen.isEmpty()) {
        return tree_index_of(t, chosen.first());
    }
    return t->currentItem() ? tree_index_of(t, t->currentItem()) : -1;
}

extern "C" int gb_qt_tree_select(void *window, const char *name, int row,
                                 char *err, size_t err_size) {
    QTreeWidget *t = tree_of(window, name);
    if (!t) {
        say(err, err_size, "that part is not a tree");
        return 0;
    }
    QTreeWidgetItem *item = tree_item_at(t, row);
    if (!item) {
        say(err, err_size, "that tree has no such row");
        return 0;
    }
    t->setCurrentItem(item);
    item->setSelected(true);
    return 1;
}

/* PIXELS PER COLUMN AND PER ROW (docs/tui_design.md §8.1, Q3): what `40
 * columns` and `12 rows` become here, read from the application font, so a
 * size in characters holds that many of them whatever the font. The average
 * advance of a digit, as the gutter measures one (above), and the line
 * height. Before a QApplication exists the default font is still answered. */
extern "C" int gb_qt_cell_size(int *width, int *height) {
    QFont f = g_app ? QApplication::font() : QFont();
    QFontMetricsF m(f);
    *width = (int)std::ceil(m.horizontalAdvance(QLatin1Char('9')));
    *height = (int)std::ceil(m.height());
    if (*width < 1) {
        *width = 8;
    }
    if (*height < 1) {
        *height = 16;
    }
    return 1;
}


extern "C" int gb_qt_table_select_cell(void *window, const char *name, int row, int col,
                                      char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QAbstractItemView *v = root ? qobject_cast<QAbstractItemView *>(
                                      root->parts.value(QString::fromUtf8(name ? name : ""), nullptr))
                                : nullptr;
    if (!v || !v->model()) {
        say(err, err_size, QByteArray("`") + (name ? name : "") + "` is not a table or a tree");
        return 0;
    }
    if (col < 0 || col >= v->model()->columnCount()) {
        say(err, err_size, QByteArray("`") + name + "` has no column " + QByteArray::number(col));
        return 0;
    }
    int had_row = -1, had_col = -1;
    gb_qt_table_current(window, name, &had_row, &had_col);
    /* ONE MOVE, ONE `chosen`, the cell already right when it is said (the
       terminal's order). A table's row is selected and its cursor put in the
       column QUIETLY, then the selection's change announced once, as the
       tree's ui.select announces it (a handler run inside Qt's own change
       may refresh the table under it); a row select alone put the cursor in
       column 0 and said `chosen` twice more. */
    if (row != had_row && row >= 0 && !qobject_cast<QTreeWidget *>(v) && v->selectionModel()) {
        QItemSelectionModel *sm = v->selectionModel();
        if (row >= v->model()->rowCount()) {
            say(err, err_size, "that row is outside the table");
            return 0;
        }
        const QItemSelection was = sm->selection();
        {
            QSignalBlocker quiet(sm);
            QModelIndex to = v->model()->index(row, col);
            sm->select(to, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            sm->setCurrentIndex(to, QItemSelectionModel::NoUpdate);
        }
        v->viewport()->update();
        emit sm->selectionChanged(sm->selection(), was);
        return 1;
    }
    if (row != had_row && !gb_qt_table_select(window, name, row, err, err_size)) {
        return 0;
    }
    /* the handler run by the row's move may have refreshed the table */
    v = qobject_cast<QAbstractItemView *>(root->parts.value(QString::fromUtf8(name), nullptr));
    if (!v || !v->selectionModel()) {
        return 1;
    }
    QModelIndex at = v->currentIndex();
    QModelIndex to = at.isValid() ? at.sibling(at.row(), col) : QModelIndex();
    if (QTreeWidget *tr = qobject_cast<QTreeWidget *>(v)) {
        QTreeWidgetItem *item = tr->currentItem();
        if (item) {
            tr->setCurrentItem(item, col);
        }
        return 1;
    }
    if (to.isValid()) {
        v->selectionModel()->setCurrentIndex(to, QItemSelectionModel::NoUpdate);
    }
    return 1;
}


extern "C" int gb_qt_edits_take(void *window, const char *name, struct GbUiEdit **edits, size_t *count,
                               int *lost, char *err, size_t err_size) {
    GbQtNode *root = (GbQtNode *)window;
    QObject *w = root ? root->parts.value(QString::fromUtf8(name ? name : ""), nullptr) : nullptr;
    QPlainTextEdit *ed = qobject_cast<QPlainTextEdit *>(w);
    if (!ed) {
        say(err, err_size, QByteArray("`") + (name ? name : "") + "` is not a source or a memo");
        return 0;
    }
    GbQtEditLog *log = static_cast<GbQtEditLog *>(
        ed->findChild<QObject *>(QStringLiteral("gb_edit_log"), Qt::FindDirectChildrenOnly));
    if (!log) {
        say(err, err_size, QByteArray("`") + name + "` keeps no edits: declare it with `edits: true`");
        return 0;
    }
    log->take(edits, count, lost);
    return 1;
}
