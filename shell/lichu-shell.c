/* lichu-shell: своя оболочка Lichu Linux в одном процессе.
 * Оконный менеджер, верхняя панель, меню «Пуск», обои и часы. Только Xlib и Xft. */
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <glob.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define BAR_H 30
#define TITLE_H 28
#define BORDER 2
#define MAX_CLIENTS 64
#define ITEM_H 26
#define MENU_W 210

enum { C_BAR, C_WIN, C_EDGE, C_EDGE_OFF, C_ORANGE, C_CREAM, C_DIM, C_LINE, C_RED, C_YELLOW,
       C_GREEN, C_HOVER, NCOLORS };
static const char *color_names[NCOLORS] = {"#15100d", "#1b1512", "#e07b25", "#5a4a40", "#f08a2c",
    "#f6ead7", "#8a7a6c", "#3b2f29", "#d9534f", "#e0b13a", "#8fd18a", "#3b2a1f"};

struct client {
    Window win, frame;
    int x, y, w, h;                /* рамка: положение; клиент: размер */
    int minimized, maximized, sx, sy, sw, sh, protocols_delete, takes_focus;
    char title[200];
};

static const struct app { const char *label, *menu, *cmd; } apps[] = {
    {"файлы", "Мои файлы", "lichu files"}, {"терминал", "Терминал", "xterm"},
    {"браузер", "Браузер", "lichu browser"}, {"блокнот", "Блокнот", "lichu notepad"},
    {"змейка", "Змейка", "lichu snake"}, {NULL, "Калькулятор", "lichu calc"},
    {NULL, "Читалка", "lichu reader"}, {NULL, "Корзина", "lichu trash"},
    {NULL, "Перезагрузка", "reboot"}, {NULL, "Выключение", "poweroff"},
};
#define NAPPS ((int)(sizeof apps / sizeof apps[0]))

static Display *dpy;
static Window root, panel, menu, clockwin;
static int screen, sw, sh;
static unsigned long px[NCOLORS];
static XftColor xc[NCOLORS];
static XftFont *font, *bold;
static GC gc;
static struct client clients[MAX_CLIENTS];
static int nclients;
static struct client *focused;
static int menu_open, menu_hover = -1;
static Atom wm_protocols, wm_delete, wm_take_focus, net_name, utf8, wm_state, net_active;
static Cursor arrow, move_cursor, size_cursor;

/* щелчки по панели: где что нарисовано */
static struct hit { int x, w, app; Window win; } hits[96];
static int nhits;

/* ------------------------------------------------------------ рисование */
static void box(Drawable d, int x, int y, int w, int h, int color) {
    if (w <= 0 || h <= 0) return;
    XSetForeground(dpy, gc, px[color]);
    XFillRectangle(dpy, d, gc, x, y, w, h);
}

static int text_width(XftFont *f, const char *s, int bytes) {
    XGlyphInfo g;
    XftTextExtentsUtf8(dpy, f, (const FcChar8 *)s, bytes, &g);
    return g.xOff;
}

/* рисует строку, обрезая по ширине на границе символа */
static int text(Drawable d, XftFont *f, int color, int x, int y, const char *s, int max) {
    int n = strlen(s);
    while (n > 0 && text_width(f, s, n) > max) {
        n--;
        while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
    }
    XftDraw *draw = XftDrawCreate(dpy, d, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen));
    XftDrawStringUtf8(draw, &xc[color], f, x, y, (const FcChar8 *)s, n);
    XftDrawDestroy(draw);
    return text_width(f, s, n);
}

/* ------------------------------------------------------------ обои */
static unsigned long rgb(int r, int g, int b) {
    XColor c = {.red = r * 257, .green = g * 257, .blue = b * 257};
    XAllocColor(dpy, DefaultColormap(dpy, screen), &c);
    return c.pixel;
}

static void fill(Drawable d, unsigned long pixel, int x, int y, int w, int h) {
    XSetForeground(dpy, gc, pixel);
    XFillRectangle(dpy, d, gc, x, y, w, h);
}

/* закатный город: небо, солнце и три ряда домов */
static void wallpaper(void) {
    Pixmap p = XCreatePixmap(dpy, root, sw, sh, DefaultDepth(dpy, screen));
    static const struct { int at, r, g, b; } sky[] = {
        {0, 38, 18, 20}, {45, 122, 45, 28}, {75, 224, 123, 37}, {100, 255, 190, 100}};
    for (int y = 0; y < sh; y += 3) {
        int t = y * 100 / sh, i = 0;
        while (t > sky[i + 1].at) i++;
        int num = t - sky[i].at, den = sky[i + 1].at - sky[i].at;
        fill(p, rgb(sky[i].r + (sky[i + 1].r - sky[i].r) * num / den,
                    sky[i].g + (sky[i + 1].g - sky[i].g) * num / den,
                    sky[i].b + (sky[i + 1].b - sky[i].b) * num / den), 0, y, sw, 3);
    }
    XSetForeground(dpy, gc, rgb(255, 208, 138));
    XFillArc(dpy, p, gc, sw * 68 / 100, sh * 55 / 100, 180, 180, 0, 360 * 64);

    unsigned long walls[3] = {rgb(90, 36, 28), rgb(46, 21, 18), rgb(20, 11, 10)};
    unsigned long lights[3] = {rgb(255, 179, 71), rgb(255, 210, 122), rgb(224, 123, 37)};
    static const int low[3] = {160, 100, 50}, high[3] = {330, 260, 180}, lit[3] = {5, 9, 12};
    srand(7);                      /* один и тот же город при каждом запуске */
    for (int layer = 0; layer < 3; layer++)
        for (int x = -10; x < sw;) {
            int w = 36 + rand() % 57;
            int h = (low[layer] + rand() % (high[layer] - low[layer])) * sh / 768;
            fill(p, walls[layer], x, sh - h, w, h);
            if (rand() % 10 < 3) fill(p, walls[layer], x + w / 2 - 1, sh - h - 24, 3, 24);
            for (int wx = x + 7; wx < x + w - 6; wx += 11)
                for (int wy = sh - h + 9; wy < sh - 8; wy += 15)
                    if (rand() % 100 < lit[layer]) fill(p, lights[rand() % 3], wx, wy, 4, 6);
            x += w + 2 + rand() % 13;
        }
    XSetWindowBackgroundPixmap(dpy, root, p);
    XClearWindow(dpy, root);
    XFreePixmap(dpy, p);
}

/* ------------------------------------------------------------ часы на столе */
static void draw_clock(void) {
    static const char *digits[11][5] = {
        {"####", "#  #", "#  #", "#  #", "####"}, {"  # ", " ## ", "  # ", "  # ", " ###"},
        {"### ", "   #", " ## ", "#   ", "####"}, {"### ", "   #", " ## ", "   #", "### "},
        {"#  #", "#  #", "####", "   #", "   #"}, {"####", "#   ", "### ", "   #", "### "},
        {" ## ", "#   ", "### ", "#  #", " ## "}, {"####", "   #", "  # ", " #  ", " #  "},
        {" ## ", "#  #", " ## ", "#  #", " ## "}, {" ## ", "#  #", " ###", "   #", " ## "},
        {"  ", " #", "  ", " #", "  "}};
    static const char *days[] = {"воскресенье", "понедельник", "вторник", "среда", "четверг",
                                 "пятница", "суббота"};
    static const char *months[] = {"января", "февраля", "марта", "апреля", "мая", "июня", "июля",
                                   "августа", "сентября", "октября", "ноября", "декабря"};
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    char s[80];
    box(clockwin, 0, 0, 330, 170, C_WIN);
    snprintf(s, sizeof s, "%02d:%02d", t->tm_hour, t->tm_min);
    int x = 38;
    for (const char *ch = s; *ch; ch++) {
        const char **g = digits[*ch == ':' ? 10 : *ch - '0'];
        for (int r = 0; r < 5; r++)
            for (int c = 0; g[r][c]; c++)
                if (g[r][c] == '#') box(clockwin, x + c * 13, 34 + r * 17, 12, 16, C_ORANGE);
        x += strlen(g[0]) * 13 + 9;
    }
    snprintf(s, sizeof s, "%s, %d %s", days[t->tm_wday], t->tm_mday, months[t->tm_mon]);
    text(clockwin, font, C_DIM, (330 - text_width(font, s, strlen(s))) / 2, 148, s, 320);
}

/* ------------------------------------------------------------ панель */
static long mem_used_mb(void) {
    FILE *f = fopen("/proc/meminfo", "r");
    long total = 0, avail = 0, v;
    char line[128];
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "MemTotal: %ld", &v) == 1) total = v;
        if (sscanf(line, "MemAvailable: %ld", &v) == 1) avail = v;
    }
    fclose(f);
    return (total - avail) / 1024;
}

static int battery(void) {
    glob_t g;
    int percent = -1;
    if (glob("/sys/class/power_supply/BAT*/capacity", 0, NULL, &g) == 0) {
        FILE *f = fopen(g.gl_pathv[0], "r");
        if (f) {
            if (fscanf(f, "%d", &percent) != 1) percent = -1;
            fclose(f);
        }
        globfree(&g);
    }
    return percent;
}

static void hit(int x, int w, int app, Window win) {
    if (nhits < (int)(sizeof hits / sizeof hits[0])) hits[nhits++] = (struct hit){x, w, app, win};
}

static void draw_panel(void) {
    /* рисуем в невидимую картинку, чтобы панель не мигала */
    Pixmap p = XCreatePixmap(dpy, panel, sw, BAR_H, DefaultDepth(dpy, screen));
    nhits = 0;
    box(p, 0, 0, sw, BAR_H, C_BAR);
    box(p, 0, BAR_H - 1, sw, 1, C_EDGE);

    box(p, 6, 4, 78, 22, menu_open ? C_CREAM : C_ORANGE);
    XSetForeground(dpy, gc, rgb(216, 67, 43));
    XFillArc(dpy, p, gc, 12, 9, 14, 14, 0, 360 * 64);
    XSetForeground(dpy, gc, rgb(79, 154, 69));
    XFillArc(dpy, p, gc, 19, 6, 9, 5, 0, 360 * 64);
    text(p, bold, C_BAR, 33, 20, "Пуск", 50);
    hit(6, 78, -1, None);

    int x = 100;
    for (int i = 0; i < NAPPS && apps[i].label; i++) {
        int w = text(p, font, C_CREAM, x, 20, apps[i].label, 100);
        hit(x - 6, w + 12, i, None);
        x += w + 18;
    }

    char right[96], clock[8];
    XkbStateRec kb;
    XkbGetState(dpy, XkbUseCoreKbd, &kb);
    int bat = battery(), n;
    n = snprintf(right, sizeof right, "%s   память %ld МБ", kb.group ? "РУ" : "EN", mem_used_mb());
    if (bat >= 0) snprintf(right + n, sizeof right - n, "   заряд %d%%", bat);
    time_t now = time(NULL);
    strftime(clock, sizeof clock, "%H:%M", localtime(&now));
    int cw = text_width(bold, clock, strlen(clock)), rw = text_width(font, right, strlen(right));
    int right_x = sw - cw - rw - 34;
    text(p, font, C_CREAM, right_x, 20, right, rw);
    text(p, bold, C_ORANGE, sw - cw - 12, 20, clock, cw);

    /* открытые окна: делят между собой оставшееся место */
    box(p, x, 7, 1, 16, C_LINE);
    x += 12;
    if (nclients) {
        int each = (right_x - x - 16) / nclients;
        if (each > 170) each = 170;
        for (int i = 0; i < nclients && each > 24; i++) {
            struct client *c = &clients[i];
            if (c == focused && !c->minimized) box(p, x, 4, each - 6, 22, C_HOVER);
            text(p, font, c->minimized ? C_DIM : c == focused ? C_ORANGE : C_CREAM,
                 x + 8, 20, c->title, each - 22);
            hit(x, each - 6, -2, c->win);
            x += each;
        }
    }
    XCopyArea(dpy, p, panel, gc, 0, 0, sw, BAR_H, 0, 0);
    XFreePixmap(dpy, p);
}

/* ------------------------------------------------------------ окна */
static struct client *find(Window w) {
    for (int i = 0; i < nclients; i++)
        if (clients[i].win == w || clients[i].frame == w) return &clients[i];
    return NULL;
}

static void draw_frame(struct client *c) {
    int fw = c->w + 2 * BORDER, fh = c->h + TITLE_H + BORDER;
    int active = c == focused;
    box(c->frame, 0, 0, fw, fh, active ? C_EDGE : C_EDGE_OFF);
    box(c->frame, BORDER, BORDER, c->w, TITLE_H - BORDER, C_WIN);
    box(c->frame, BORDER, TITLE_H - 1, c->w, 1, C_LINE);
    text(c->frame, bold, active ? C_ORANGE : C_DIM, 12, 19, c->title, fw - 90);
    static const int colors[3] = {C_RED, C_YELLOW, C_GREEN};    /* закрыть, развернуть, свернуть */
    for (int i = 0; i < 3; i++) {
        XSetForeground(dpy, gc, px[colors[i]]);
        XFillArc(dpy, c->frame, gc, fw - 24 - i * 20, 8, 13, 13, 0, 360 * 64);
    }
}

static void read_title(struct client *c) {
    Atom type;
    int format;
    unsigned long count, rest;
    unsigned char *data = NULL;
    c->title[0] = 0;
    if (XGetWindowProperty(dpy, c->win, net_name, 0, 64, False, utf8, &type, &format, &count,
                           &rest, &data) == Success && data && count)
        snprintf(c->title, sizeof c->title, "%s", (char *)data);
    if (data) XFree(data);
    if (!c->title[0]) {
        XTextProperty prop;
        char **list = NULL;
        int n = 0;
        if (XGetWMName(dpy, c->win, &prop) && prop.value) {
            if (Xutf8TextPropertyToTextList(dpy, &prop, &list, &n) >= Success && n)
                snprintf(c->title, sizeof c->title, "%s", list[0]);
            if (list) XFreeStringList(list);
            XFree(prop.value);
        }
    }
    if (!c->title[0]) strcpy(c->title, "окно");
}

static void read_protocols(struct client *c) {
    Atom *list;
    int n;
    c->protocols_delete = c->takes_focus = 0;
    if (!XGetWMProtocols(dpy, c->win, &list, &n)) return;
    for (int i = 0; i < n; i++) {
        if (list[i] == wm_delete) c->protocols_delete = 1;
        if (list[i] == wm_take_focus) c->takes_focus = 1;
    }
    XFree(list);
}

static void send_protocol(Window w, Atom protocol) {
    XEvent e = {0};
    e.type = ClientMessage;
    e.xclient.window = w;
    e.xclient.message_type = wm_protocols;
    e.xclient.format = 32;
    e.xclient.data.l[0] = protocol;
    e.xclient.data.l[1] = CurrentTime;
    XSendEvent(dpy, w, False, NoEventMask, &e);
}

/* программа должна знать, где она на экране, иначе её меню всплывают не там */
static void notify_position(struct client *c) {
    XConfigureEvent e = {.type = ConfigureNotify, .display = dpy, .event = c->win,
        .window = c->win, .x = c->x + BORDER, .y = c->y + TITLE_H, .width = c->w, .height = c->h};
    XSendEvent(dpy, c->win, False, StructureNotifyMask, (XEvent *)&e);
}

static void place(struct client *c) {
    XMoveResizeWindow(dpy, c->frame, c->x, c->y, c->w + 2 * BORDER, c->h + TITLE_H + BORDER);
    XMoveResizeWindow(dpy, c->win, BORDER, TITLE_H, c->w, c->h);
    notify_position(c);
    draw_frame(c);
}

static void focus(struct client *c) {
    struct client *old = focused;
    focused = c;
    if (old && old != c) draw_frame(old);
    if (c) {
        if (c->minimized) c->minimized = 0;
        XMapWindow(dpy, c->frame);
        XRaiseWindow(dpy, c->frame);
        XSetInputFocus(dpy, c->win, RevertToPointerRoot, CurrentTime);
        if (c->takes_focus) send_protocol(c->win, wm_take_focus);
        XChangeProperty(dpy, root, net_active, XA_WINDOW, 32, PropModeReplace,
                        (unsigned char *)&c->win, 1);
        draw_frame(c);
    } else {
        XSetInputFocus(dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
    }
    XRaiseWindow(dpy, panel);
    if (menu_open) XRaiseWindow(dpy, menu);
    draw_panel();
}

static void focus_topmost(void) {
    Window r, parent, *list = NULL;
    unsigned int n = 0;
    struct client *next = NULL;
    XQueryTree(dpy, root, &r, &parent, &list, &n);
    for (int i = (int)n - 1; i >= 0 && !next; i--) {
        struct client *c = find(list[i]);
        if (c && !c->minimized) next = c;
    }
    if (list) XFree(list);
    focus(next);
}

static void manage(Window w) {
    XWindowAttributes a;
    if (find(w) || nclients == MAX_CLIENTS || !XGetWindowAttributes(dpy, w, &a) ||
        a.override_redirect) {
        XMapWindow(dpy, w);
        return;
    }
    static int cascade;
    struct client *c = &clients[nclients];
    Window keep = focused ? focused->win : None;
    memset(c, 0, sizeof *c);
    c->win = w;
    c->w = a.width < sw - 8 ? a.width : sw - 8;
    c->h = a.height < sh - BAR_H - TITLE_H - 8 ? a.height : sh - BAR_H - TITLE_H - 8;
    read_title(c);
    read_protocols(c);

    Window parent_win;
    XWindowAttributes pa;
    if (XGetTransientForHint(dpy, w, &parent_win) && find(parent_win) &&
        XGetWindowAttributes(dpy, find(parent_win)->frame, &pa)) {
        c->x = pa.x + (pa.width - c->w) / 2;          /* диалог по центру родителя */
        c->y = pa.y + (pa.height - c->h) / 2;
    } else {
        c->x = (sw - c->w) / 2 - 90 + (cascade % 6) * 36;
        c->y = (sh - c->h) / 2 - 70 + (cascade % 6) * 30;
        cascade++;
    }
    if (c->x < 0) c->x = 0;
    if (c->y < BAR_H + 2) c->y = BAR_H + 2;

    c->frame = XCreateSimpleWindow(dpy, root, c->x, c->y, c->w + 2 * BORDER,
                                   c->h + TITLE_H + BORDER, 0, 0, px[C_WIN]);
    XSelectInput(dpy, c->frame, ExposureMask | ButtonPressMask | ButtonReleaseMask |
                 PointerMotionMask | SubstructureRedirectMask | SubstructureNotifyMask);
    XSelectInput(dpy, w, PropertyChangeMask);
    XAddToSaveSet(dpy, w);              /* если оболочка упадёт, окно не пропадёт */
    XSetWindowBorderWidth(dpy, w, 0);
    XReparentWindow(dpy, w, c->frame, BORDER, TITLE_H);
    XGrabButton(dpy, Button1, AnyModifier, w, False, ButtonPressMask, GrabModeSync,
                GrabModeAsync, None, None);
    XSetWindowAttributes sa = {.cursor = arrow};
    XChangeWindowAttributes(dpy, c->frame, CWCursor, &sa);
    nclients++;
    focused = keep ? find(keep) : NULL;
    XMapWindow(dpy, w);
    place(c);
    focus(c);
}

static void unmanage(struct client *c, int destroyed) {
    int index = c - clients;
    Window keep = focused && focused != c ? focused->win : None;
    if (!destroyed) {
        XReparentWindow(dpy, c->win, root, c->x, c->y);
        XRemoveFromSaveSet(dpy, c->win);
        XUngrabButton(dpy, AnyButton, AnyModifier, c->win);
    }
    XDestroyWindow(dpy, c->frame);
    memmove(c, c + 1, (nclients - index - 1) * sizeof *c);
    nclients--;
    focused = keep ? find(keep) : NULL;
    if (keep) draw_panel(); else focus_topmost();
}

static void close_client(struct client *c) {
    if (c->protocols_delete) send_protocol(c->win, wm_delete);
    else XKillClient(dpy, c->win);
}

static void minimize(struct client *c) {
    c->minimized = 1;
    XUnmapWindow(dpy, c->frame);
    focus_topmost();
}

static void maximize(struct client *c) {
    if (c->maximized) {
        c->x = c->sx, c->y = c->sy, c->w = c->sw, c->h = c->sh;
    } else {
        c->sx = c->x, c->sy = c->y, c->sw = c->w, c->sh = c->h;
        c->x = 0, c->y = BAR_H, c->w = sw - 2 * BORDER, c->h = sh - BAR_H - TITLE_H - BORDER;
    }
    c->maximized = !c->maximized;
    place(c);
}

/* перетаскивание за заголовок или изменение размера за угол */
static void drag(struct client *c, int resize, int start_x, int start_y) {
    int x = c->x, y = c->y, w = c->w, h = c->h;
    if (XGrabPointer(dpy, root, False, PointerMotionMask | ButtonReleaseMask, GrabModeAsync,
                     GrabModeAsync, None, resize ? size_cursor : move_cursor,
                     CurrentTime) != GrabSuccess)
        return;
    /* кнопку могли отпустить ещё до захвата указателя: тогда тащить нечего,
       иначе окно «прилипло» бы к курсору */
    Window from, under;
    int rx, ry, wx, wy;
    unsigned buttons = 0;
    XQueryPointer(dpy, root, &from, &under, &rx, &ry, &wx, &wy, &buttons);
    for (XEvent e; buttons & Button1Mask;) {
        XMaskEvent(dpy, PointerMotionMask | ButtonReleaseMask | ExposureMask, &e);
        if (e.type == ButtonRelease) break;
        if (e.type == Expose) {
            struct client *o = find(e.xexpose.window);
            if (o) draw_frame(o);
            continue;
        }
        if (e.type != MotionNotify) continue;
        while (XCheckTypedEvent(dpy, MotionNotify, &e));      /* только последнее положение */
        int dx = e.xmotion.x_root - start_x, dy = e.xmotion.y_root - start_y;
        if (resize) {
            c->w = w + dx < 160 ? 160 : w + dx;
            c->h = h + dy < 80 ? 80 : h + dy;
        } else {
            c->x = x + dx;
            c->y = y + dy < BAR_H ? BAR_H : y + dy;
            if (c->y > sh - TITLE_H) c->y = sh - TITLE_H;
        }
        c->maximized = 0;
        place(c);
    }
    XUngrabPointer(dpy, CurrentTime);
}

/* ------------------------------------------------------------ меню «Пуск» */
static void draw_menu(void) {
    box(menu, 0, 0, MENU_W, NAPPS * ITEM_H + 8, C_EDGE);
    box(menu, BORDER, BORDER, MENU_W - 2 * BORDER, NAPPS * ITEM_H + 8 - 2 * BORDER, C_BAR);
    for (int i = 0; i < NAPPS; i++) {
        int y = 4 + i * ITEM_H;
        if (i == menu_hover) box(menu, 4, y, MENU_W - 8, ITEM_H, C_ORANGE);
        if (i == NAPPS - 2) box(menu, 10, y, MENU_W - 20, 1, C_LINE);
        text(menu, font, i == menu_hover ? C_BAR : C_CREAM, 16, y + 18, apps[i].menu, MENU_W - 24);
    }
}

static void show_menu(int open) {
    menu_open = open;
    menu_hover = -1;
    if (open) {
        XMapRaised(dpy, menu);
        XGrabKeyboard(dpy, menu, False, GrabModeAsync, GrabModeAsync, CurrentTime);
        XGrabPointer(dpy, menu, True, ButtonPressMask | PointerMotionMask, GrabModeAsync,
                     GrabModeAsync, None, arrow, CurrentTime);
        draw_menu();
    } else {
        XUngrabKeyboard(dpy, CurrentTime);
        XUngrabPointer(dpy, CurrentTime);
        XUnmapWindow(dpy, menu);
    }
    draw_panel();
}

static void spawn(const char *cmd) {
    if (fork() == 0) {
        close(ConnectionNumber(dpy));
        setsid();
        signal(SIGCHLD, SIG_DFL);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

/* ------------------------------------------------------------ события */
static void button(XButtonEvent *e) {
    if (menu_open) {
        int i = (e->y_root - BAR_H - 4) / ITEM_H;
        int inside = e->x_root < MENU_W && e->y_root >= BAR_H + 4 && i < NAPPS;
        show_menu(0);
        if (inside) spawn(apps[i].cmd);
        return;
    }
    if (e->window == panel) {
        for (int i = 0; i < nhits; i++) {
            if (e->x < hits[i].x || e->x >= hits[i].x + hits[i].w) continue;
            if (hits[i].app == -1) show_menu(1);
            else if (hits[i].app >= 0) spawn(apps[hits[i].app].cmd);
            else {
                struct client *c = find(hits[i].win);
                if (c && c == focused && !c->minimized) minimize(c);
                else if (c) focus(c);
            }
            return;
        }
        return;
    }
    struct client *c = find(e->window);
    if (!c) return;
    focus(c);
    if (e->window == c->win) {                 /* щелчок внутри программы: отдаём его ей */
        XAllowEvents(dpy, ReplayPointer, CurrentTime);
        return;
    }
    if (e->button != Button1) return;
    int fw = c->w + 2 * BORDER;
    static Time last_click;
    static Window last_window;
    if (e->y < TITLE_H) {
        for (int i = 0; i < 3; i++) {
            int bx = fw - 24 - i * 20;
            if (e->x >= bx - 3 && e->x < bx + 16) {
                if (i == 0) close_client(c);
                else if (i == 1) maximize(c);
                else minimize(c);
                return;
            }
        }
        if (last_window == c->frame && e->time - last_click < 350) maximize(c);
        else drag(c, 0, e->x_root, e->y_root);
        last_window = c ? c->frame : None;
        last_click = e->time;
    } else if (e->x >= fw - BORDER - 2 || e->y >= c->h + TITLE_H - 2) {
        drag(c, 1, e->x_root, e->y_root);      /* правый или нижний край */
    }
}

static void key(XKeyEvent *e) {
    KeySym sym = XkbKeycodeToKeysym(dpy, e->keycode, 0, 0);
    if (sym == XK_Super_L || (menu_open && sym == XK_Escape)) show_menu(!menu_open);
    else if (menu_open) return;
    else if (sym == XK_F4 && focused) close_client(focused);
    else if (sym == XK_Tab && nclients) {
        int i = focused ? (int)(focused - clients) : -1;
        focus(&clients[(i + 1) % nclients]);
    }
}

static void handle(XEvent *e) {
    struct client *c;
    switch (e->type) {
    case MapRequest:
        c = find(e->xmaprequest.window);
        if (c) focus(c); else manage(e->xmaprequest.window);
        break;
    case ConfigureRequest: {
        XConfigureRequestEvent *r = &e->xconfigurerequest;
        c = find(r->window);
        if (c) {
            if (r->value_mask & CWWidth) c->w = r->width;
            if (r->value_mask & CWHeight) c->h = r->height;
            place(c);
        } else {
            XWindowChanges wc = {r->x, r->y, r->width, r->height, r->border_width, r->above,
                                 r->detail};
            XConfigureWindow(dpy, r->window, r->value_mask, &wc);
        }
        break;
    }
    case UnmapNotify:
        c = find(e->xunmap.window);
        /* событие от самого переноса в рамку приходит с другого окна, его пропускаем */
        if (c && e->xunmap.window == c->win && e->xunmap.event == c->frame) unmanage(c, 0);
        break;
    case DestroyNotify:
        c = find(e->xdestroywindow.window);
        if (c && e->xdestroywindow.window == c->win) unmanage(c, 1);
        break;
    case PropertyNotify:
        c = find(e->xproperty.window);
        if (c && (e->xproperty.atom == net_name || e->xproperty.atom == XA_WM_NAME)) {
            read_title(c);
            draw_frame(c);
            draw_panel();
        } else if (c && e->xproperty.atom == wm_protocols) read_protocols(c);
        break;
    case ClientMessage:
        c = find(e->xclient.window);
        if (c && e->xclient.message_type == net_active) focus(c);
        break;
    case Expose:
        if (e->xexpose.count) break;
        if (e->xexpose.window == panel) draw_panel();
        else if (e->xexpose.window == menu) draw_menu();
        else if (e->xexpose.window == clockwin) draw_clock();
        else if ((c = find(e->xexpose.window))) draw_frame(c);
        break;
    case MotionNotify:
        if (menu_open) {
            int i = (e->xmotion.y_root - BAR_H - 4) / ITEM_H;
            if (e->xmotion.x_root >= MENU_W || e->xmotion.y_root < BAR_H + 4 || i >= NAPPS) i = -1;
            if (i != menu_hover) menu_hover = i, draw_menu();
        }
        break;
    case ButtonPress:
        button(&e->xbutton);
        break;
    case KeyPress:
        key(&e->xkey);
        break;
    }
}

static int ignore_errors(Display *d, XErrorEvent *e) {
    (void)d;
    (void)e;                  /* окно могло закрыться, пока мы с ним работали */
    return 0;
}

static int another_wm;
static int detect_wm(Display *d, XErrorEvent *e) {
    (void)d;
    (void)e;
    another_wm = 1;
    return 0;
}

static Window bar_window(int x, int y, int w, int h) {
    XSetWindowAttributes a = {.override_redirect = True, .background_pixel = px[C_BAR],
                              .border_pixel = px[C_EDGE_OFF],
                              .event_mask = ExposureMask | ButtonPressMask};
    return XCreateWindow(dpy, root, x, y, w, h, 0, CopyFromParent, InputOutput, CopyFromParent,
                         CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWEventMask, &a);
}

int main(void) {
    dpy = XOpenDisplay(NULL);
    if (!dpy) return fprintf(stderr, "lichu-shell: нет X-сервера\n"), 1;
    screen = DefaultScreen(dpy);
    root = RootWindow(dpy, screen);
    sw = DisplayWidth(dpy, screen);
    sh = DisplayHeight(dpy, screen);
    signal(SIGCHLD, SIG_IGN);

    XSetErrorHandler(detect_wm);
    XSelectInput(dpy, root, SubstructureRedirectMask | SubstructureNotifyMask);
    XSync(dpy, False);
    if (another_wm) return fprintf(stderr, "lichu-shell: уже есть другой оконный менеджер\n"), 1;
    XSetErrorHandler(ignore_errors);

    gc = XCreateGC(dpy, root, 0, NULL);
    for (int i = 0; i < NCOLORS; i++) {
        XftColorAllocName(dpy, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen),
                          color_names[i], &xc[i]);
        px[i] = xc[i].pixel;
    }
    font = XftFontOpenName(dpy, screen, "DejaVu Sans Mono:pixelsize=12");
    bold = XftFontOpenName(dpy, screen, "DejaVu Sans Mono:pixelsize=12:bold");
    wm_protocols = XInternAtom(dpy, "WM_PROTOCOLS", False);
    wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    wm_take_focus = XInternAtom(dpy, "WM_TAKE_FOCUS", False);
    wm_state = XInternAtom(dpy, "WM_STATE", False);
    net_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    net_active = XInternAtom(dpy, "_NET_ACTIVE_WINDOW", False);
    utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    arrow = XCreateFontCursor(dpy, XC_left_ptr);
    move_cursor = XCreateFontCursor(dpy, XC_fleur);
    size_cursor = XCreateFontCursor(dpy, XC_bottom_right_corner);
    XDefineCursor(dpy, root, arrow);

    wallpaper();
    clockwin = bar_window(sw / 15, BAR_H + 40, 330, 170);
    XSetWindowBorderWidth(dpy, clockwin, 2);
    XMapWindow(dpy, clockwin);
    XLowerWindow(dpy, clockwin);
    panel = bar_window(0, 0, sw, BAR_H);
    XMapRaised(dpy, panel);
    menu = bar_window(0, BAR_H, MENU_W, NAPPS * ITEM_H + 8);

    static const KeySym keys[][2] = {{XK_Super_L, AnyModifier}, {XK_F4, Mod1Mask},
                                     {XK_Tab, Mod1Mask}};
    for (int i = 0; i < 3; i++) {
        KeyCode code = XKeysymToKeycode(dpy, keys[i][0]);
        unsigned int mods = keys[i][1];
        if (mods == AnyModifier) XGrabKey(dpy, code, mods, root, True, GrabModeAsync, GrabModeAsync);
        else
            for (int lock = 0; lock < 4; lock++)       /* с Caps Lock и Num Lock тоже */
                XGrabKey(dpy, code, mods | (lock & 1 ? LockMask : 0) | (lock & 2 ? Mod2Mask : 0),
                         root, True, GrabModeAsync, GrabModeAsync);
    }
    draw_panel();

    int fd = ConnectionNumber(dpy), minute = -1;
    for (;;) {
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            handle(&e);
        }
        time_t now = time(NULL);
        if (localtime(&now)->tm_min != minute) {
            minute = localtime(&now)->tm_min;
            draw_clock();
        }
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        struct timeval wait = {1, 0};
        XFlush(dpy);
        if (select(fd + 1, &set, NULL, NULL, &wait) == 0) draw_panel();   /* раз в секунду */
    }
}
