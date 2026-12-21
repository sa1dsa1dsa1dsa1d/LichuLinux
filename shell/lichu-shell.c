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
#include <sys/stat.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define BAR_H 30
#define TITLE_H 28
#define BORDER 2
#define MAX_CLIENTS 64
#define ITEM_H 26
#define MENU_W 210
#define POP_W 200
#define NWALLS 3
#define NACC 3

enum { C_BAR, C_WIN, C_EDGE, C_EDGE_OFF, C_ORANGE, C_CREAM, C_DIM, C_LINE, C_RED, C_YELLOW,
       C_GREEN, C_HOVER, NCOLORS };
static const char *color_names[NCOLORS] = {"#15100d", "#1b1512", "#e07b25", "#5a4a40", "#f08a2c",
    "#f6ead7", "#8a7a6c", "#3b2f29", "#d9534f", "#e0b13a", "#8fd18a", "#3b2a1f"};

/* акцентный цвет: рамка и подсветка активного окна, «Пуск», цифры часов */
static const struct accent { const char *name, *edge, *bright, *hover; } accents[NACC] = {
    {"Оранжевый", "#e07b25", "#f08a2c", "#3b2a1f"},
    {"Красный личи", "#c9382b", "#ea5a49", "#3b2220"},
    {"Зелёный лист", "#4f9a45", "#7cc76f", "#1f3320"},
};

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
    {NULL, "Рисовалка", "lichu paint"}, {NULL, "Сапёр", "lichu mines"}, {NULL, "Часы", "lichu clock"},
    {NULL, "О системе", "lichu about"}, {NULL, "Звук", "lichu sound"}, {NULL, "Сеть", "lichu net"}, {NULL, "Время", "lichu time"}, {NULL, "Хранилище", "lichu storage"}, {NULL, "Пин-код", "lichu pin"}, {NULL, "Заблокировать", "lichu lock"},
    {NULL, "Перезагрузка", "doas reboot"}, {NULL, "Выключение", "doas poweroff"},
};
#define NAPPS ((int)(sizeof apps / sizeof apps[0]))

static Display *dpy;
static Window root, panel, menu, clockwin, popup;
#define NICONS 5
#define ICON_W 84
#define ICON_H 84
static Window iconwin[NICONS];
static int icon_sel = -1;
static int screen, sw, sh;
static unsigned long px[NCOLORS];
static XftColor xc[NCOLORS];
static XftFont *font, *bold;
static GC gc;
static struct client clients[MAX_CLIENTS];
static int nclients;
static struct client *focused;
static int menu_open, menu_hover = -1;
static volatile sig_atomic_t tz_changed;
static int popup_open, popup_hover = -1, wall_index, accent_index;
static Atom wm_protocols, wm_delete, wm_take_focus, net_name, utf8, wm_state, net_active;
static Cursor arrow, move_cursor, size_cursor;

/* щелчки по панели: где что нарисовано */
static struct hit { int x, w, app; Window win; } hits[96];
static int nhits;

static unsigned long rgb_of(const char *hex) {
    unsigned v = 0;
    sscanf(hex, "#%x", &v);
    XColor c = {.red = ((v >> 16) & 255) * 257, .green = ((v >> 8) & 255) * 257, .blue = (v & 255) * 257};
    XAllocColor(dpy, DefaultColormap(dpy, screen), &c);
    return c.pixel;
}

static void accent_colors(void) {
    color_names[C_EDGE] = accents[accent_index].edge;
    color_names[C_ORANGE] = accents[accent_index].bright;
    color_names[C_HOVER] = accents[accent_index].hover;
    static const int changed[3] = {C_EDGE, C_ORANGE, C_HOVER};
    for (int k = 0; k < 3; k++) {
        XftColorAllocName(dpy, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen),
                          color_names[changed[k]], &xc[changed[k]]);
        px[changed[k]] = xc[changed[k]].pixel;
    }
}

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

/* три обоев: город на закате, ночью и на рассвете */
static const char *wall_names[NWALLS] = {"Закат", "Ночь", "Рассвет"};
static const struct theme {
    int sky[4][4];                 /* где (в %), красный, зелёный, синий */
    int sun[3], sun_x, sun_y, sun_d;
    int walls[3][3], lights[3][3], lit[3];
} themes[NWALLS] = {
    {{{0, 38, 18, 20}, {45, 122, 45, 28}, {75, 224, 123, 37}, {100, 255, 190, 100}},
     {255, 208, 138}, 68, 55, 180,
     {{90, 36, 28}, {46, 21, 18}, {20, 11, 10}},
     {{255, 179, 71}, {255, 210, 122}, {224, 123, 37}}, {5, 9, 12}},
    {{{0, 8, 8, 26}, {45, 32, 20, 62}, {75, 92, 40, 88}, {100, 196, 96, 104}},
     {236, 232, 214}, 74, 14, 90,
     {{46, 28, 62}, {28, 18, 44}, {14, 10, 26}},
     {{255, 214, 120}, {255, 236, 170}, {150, 200, 255}}, {9, 15, 20}},
    {{{0, 70, 86, 140}, {45, 176, 130, 150}, {75, 244, 170, 120}, {100, 255, 222, 150}},
     {255, 240, 200}, 28, 58, 150,
     {{96, 70, 86}, {64, 48, 70}, {34, 28, 48}},
     {{255, 230, 170}, {255, 244, 200}, {255, 200, 130}}, {3, 5, 8}},
};

static void wallpaper(void) {
    const struct theme *t = &themes[wall_index];
    Pixmap p = XCreatePixmap(dpy, root, sw, sh, DefaultDepth(dpy, screen));
    for (int y = 0; y < sh; y += 3) {
        int at = y * 100 / sh, i = 0;
        while (at > t->sky[i + 1][0]) i++;
        int num = at - t->sky[i][0], den = t->sky[i + 1][0] - t->sky[i][0];
        int c[3];
        for (int k = 0; k < 3; k++)
            c[k] = t->sky[i][k + 1] + (t->sky[i + 1][k + 1] - t->sky[i][k + 1]) * num / den;
        fill(p, rgb(c[0], c[1], c[2]), 0, y, sw, 3);
    }
    XSetForeground(dpy, gc, rgb(t->sun[0], t->sun[1], t->sun[2]));
    XFillArc(dpy, p, gc, sw * t->sun_x / 100, sh * t->sun_y / 100, t->sun_d, t->sun_d, 0, 360 * 64);

    unsigned long walls[3], lights[3];
    for (int i = 0; i < 3; i++) {
        walls[i] = rgb(t->walls[i][0], t->walls[i][1], t->walls[i][2]);
        lights[i] = rgb(t->lights[i][0], t->lights[i][1], t->lights[i][2]);
    }
    static const int low[3] = {160, 100, 50}, high[3] = {330, 260, 180};
    srand(7);                      /* один и тот же город при каждом запуске */
    for (int layer = 0; layer < 3; layer++)
        for (int x = -10; x < sw;) {
            int w = 36 + rand() % 57;
            int h = (low[layer] + rand() % (high[layer] - low[layer])) * sh / 768;
            fill(p, walls[layer], x, sh - h, w, h);
            if (rand() % 10 < 3) fill(p, walls[layer], x + w / 2 - 1, sh - h - 24, 3, 24);
            for (int wx = x + 7; wx < x + w - 6; wx += 11)
                for (int wy = sh - h + 9; wy < sh - 8; wy += 15)
                    if (rand() % 100 < t->lit[layer]) fill(p, lights[rand() % 3], wx, wy, 4, 6);
            x += w + 2 + rand() % 13;
        }
    XSetWindowBackgroundPixmap(dpy, root, p);
    XClearWindow(dpy, root);
    XFreePixmap(dpy, p);
}

/* часовой пояс: ~/.config/lichu/timezone; окно «Время» присылает SIGUSR1 после смены */
static void tz_load(void) {
    const char *home = getenv("HOME");
    char path[300], zone[100];
    if (!home || snprintf(path, sizeof path, "%s/.config/lichu/timezone", home) >= (int)sizeof path)
        return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(zone, sizeof zone, f)) {
        zone[strcspn(zone, "\r\n")] = 0;
        if (zone[0] && !strstr(zone, "..") && zone[0] != '/') setenv("TZ", zone, 1);
    }
    fclose(f);
    tzset();
}

static void on_usr1(int sig) {
    (void)sig;
    tz_changed = 1;
}

/* настройки рабочего стола лежат в ~/.config/lichu/ВОЗМОЖНОСТЬ: одно число в файле */
static int cfg_path(const char *name, char *buf, size_t n) {
    const char *home = getenv("HOME");
    return home && snprintf(buf, n, "%s/.config/lichu/%s", home, name) < (int)n;
}

static int cfg_read(const char *name, int count) {
    char path[300];
    FILE *f = cfg_path(name, path, sizeof path) ? fopen(path, "r") : NULL;
    int v = 0;
    if (f) {
        if (fscanf(f, "%d", &v) != 1 || v < 0 || v >= count) v = 0;
        fclose(f);
    }
    return v;
}

static void cfg_write(const char *name, int value) {
    char path[300], dir[300];
    if (!cfg_path(name, path, sizeof path)) return;
    snprintf(dir, sizeof dir, "%s", path);
    for (char *slash = strchr(dir + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = 0;
        mkdir(dir, 0755);
        *slash = '/';
        if (!strchr(slash + 1, '/')) break;
    }
    FILE *f = fopen(path, "w");
    if (f) fprintf(f, "%d\n", value), fclose(f);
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

/* ------------------------------------------------------------ значки на столе */
static const struct icon { const char *label, *cmd; } icons[NICONS] = {
    {"Файлы", "lichu files"}, {"Терминал", "xterm"}, {"Браузер", "lichu browser"},
    {"Блокнот", "lichu notepad"}, {"Корзина", "lichu trash"}};

static void spawn(const char *cmd);
static void draw_icon(int i) {
    Window w = iconwin[i];
    int x = (ICON_W - 40) / 2, y = 10;
    box(w, 0, 0, ICON_W, ICON_H, i == icon_sel ? C_HOVER : C_BAR);
    if (i == icon_sel) {
        XSetForeground(dpy, gc, px[C_ORANGE]);
        XDrawRectangle(dpy, w, gc, 0, 0, ICON_W - 1, ICON_H - 1);
    }
    switch (i) {
    case 0:                                     /* папка */
        box(w, x, y + 6, 18, 6, C_YELLOW);
        box(w, x, y + 11, 40, 26, C_YELLOW);
        box(w, x, y + 18, 40, 2, C_ORANGE);
        break;
    case 1:                                     /* терминал */
        box(w, x, y + 4, 40, 32, C_LINE);
        box(w, x + 2, y + 6, 36, 28, C_WIN);
        text(w, bold, C_GREEN, x + 6, y + 27, ">_", 30);
        break;
    case 2:                                     /* браузер: глобус */
        XSetForeground(dpy, gc, px[C_ORANGE]);
        XFillArc(dpy, w, gc, x + 2, y + 2, 36, 36, 0, 360 * 64);
        XSetForeground(dpy, gc, px[C_BAR]);
        XDrawArc(dpy, w, gc, x + 12, y + 2, 16, 36, 0, 360 * 64);
        XDrawLine(dpy, w, gc, x + 2, y + 20, x + 38, y + 20);
        XDrawArc(dpy, w, gc, x + 2, y + 10, 36, 20, 0, 360 * 64);
        break;
    case 3:                                     /* блокнот */
        box(w, x + 6, y + 2, 28, 36, C_CREAM);
        box(w, x + 6, y + 2, 28, 5, C_ORANGE);
        for (int r = 0; r < 4; r++) box(w, x + 10, y + 13 + r * 6, 20, 2, C_DIM);
        break;
    case 4:                                     /* корзина */
        box(w, x + 6, y + 6, 28, 4, C_DIM);
        box(w, x + 15, y + 2, 10, 4, C_DIM);
        box(w, x + 9, y + 12, 22, 26, C_DIM);
        for (int r = 0; r < 3; r++) box(w, x + 14 + r * 6, y + 16, 2, 18, C_LINE);
        break;
    }
    int n = strlen(icons[i].label);
    text(w, font, C_CREAM, (ICON_W - text_width(font, icons[i].label, n)) / 2, 70, icons[i].label,
         ICON_W - 4);
}

static int icon_of(Window w) {
    for (int i = 0; i < NICONS; i++)
        if (iconwin[i] == w) return i;
    return -1;
}

static void icon_click(int i, Time t) {
    static Time last;
    static int last_i = -1;
    int old = icon_sel;
    icon_sel = i;
    if (old >= 0 && old != i) draw_icon(old);
    draw_icon(i);
    if (last_i == i && t - last < 400) {
        spawn(icons[i].cmd);
        last_i = -1;
        return;
    }
    last_i = i, last = t;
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
    for (XEvent e;;) {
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

/* ------------------------------------------------------------ меню по правому щелчку */
#define POP_ROWS (NWALLS + NACC + 2)     /* заголовок, обои, заголовок, цвета */
#define POP_H (POP_ROWS * ITEM_H + 8)

static void draw_popup(void) {
    box(popup, 0, 0, POP_W, POP_H, C_EDGE);
    box(popup, BORDER, BORDER, POP_W - 2 * BORDER, POP_H - 2 * BORDER, C_BAR);
    for (int row = 0; row < POP_ROWS; row++) {
        int y = 4 + row * ITEM_H, head = row == 0 || row == NWALLS + 1;
        if (head) {
            text(popup, font, C_DIM, 16, y + 18, row ? "Цвет окон и панели" : "Обои рабочего стола",
                 POP_W - 24);
            box(popup, 10, y + ITEM_H - 1, POP_W - 20, 1, C_LINE);
            continue;
        }
        int accent = row > NWALLS + 1, i = accent ? row - NWALLS - 2 : row - 1;
        int chosen = accent ? i == accent_index : i == wall_index;
        char line[64];
        snprintf(line, sizeof line, "%s %s", chosen ? "\xe2\x97\x8f" : " ",
                 accent ? accents[i].name : wall_names[i]);
        if (row == popup_hover) box(popup, 4, y, POP_W - 8, ITEM_H, C_ORANGE);
        text(popup, font, row == popup_hover ? C_BAR : C_CREAM, 16, y + 18, line, POP_W - 50);
        if (accent) {
            XSetForeground(dpy, gc, rgb_of(accents[i].bright));
            XFillRectangle(dpy, popup, gc, POP_W - 34, y + 7, 14, 12);
        }
    }
}

static void show_popup(int open, int x, int y) {
    popup_open = open;
    popup_hover = -1;
    if (open) {
        if (x + POP_W > sw) x = sw - POP_W;
        if (y + POP_H > sh) y = sh - POP_H;
        if (y < BAR_H) y = BAR_H;
        XMoveWindow(dpy, popup, x, y);
        XMapRaised(dpy, popup);
        XGrabKeyboard(dpy, popup, False, GrabModeAsync, GrabModeAsync, CurrentTime);
        XGrabPointer(dpy, popup, True, ButtonPressMask | PointerMotionMask, GrabModeAsync,
                     GrabModeAsync, None, arrow, CurrentTime);
        draw_popup();
    } else {
        XUngrabKeyboard(dpy, CurrentTime);
        XUngrabPointer(dpy, CurrentTime);
        XUnmapWindow(dpy, popup);
    }
}

/* номер строки меню под указателем; заголовки и пустое место дают -1 */
static int popup_item(int x_root, int y_root) {
    XWindowAttributes a;
    XGetWindowAttributes(dpy, popup, &a);
    int row = (y_root - a.y - 4) / ITEM_H;
    if (x_root < a.x || x_root >= a.x + POP_W || y_root < a.y + 4 || row < 0 || row >= POP_ROWS ||
        row == 0 || row == NWALLS + 1)
        return -1;
    return row;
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

/* после смены акцента перерисовываем всё, что им окрашено */
static void redraw_all(void) {
    draw_panel();
    draw_clock();
    for (int i = 0; i < NICONS; i++) draw_icon(i);
    for (int i = 0; i < nclients; i++) draw_frame(&clients[i]);
}

/* ------------------------------------------------------------ события */
static void button(XButtonEvent *e) {
    if (popup_open) {
        int row = popup_item(e->x_root, e->y_root);
        show_popup(0, 0, 0);
        if (row > 0 && row <= NWALLS && row - 1 != wall_index) {
            wall_index = row - 1;
            wallpaper();
            cfg_write("wallpaper", wall_index);
        } else if (row > NWALLS + 1 && row - NWALLS - 2 != accent_index) {
            accent_index = row - NWALLS - 2;
            accent_colors();
            cfg_write("accent", accent_index);
            redraw_all();
        }
        return;
    }
    for (int i = 0; i < NICONS; i++)
        if (e->window == iconwin[i] && e->button == Button1 && !menu_open) {
            icon_click(i, e->time);
            return;
        }
    if (icon_sel >= 0 && e->window != panel && !find(e->window)) {
        int old = icon_sel;
        icon_sel = -1;
        draw_icon(old);
    }
    if (e->button == Button3 && (e->window == root || e->window == clockwin || icon_of(e->window) >= 0)) {
        if (menu_open) show_menu(0);
        show_popup(1, e->x_root, e->y_root);
        return;
    }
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
    if (popup_open) {
        if (sym == XK_Escape) show_popup(0, 0, 0);
        return;
    }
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
    int i;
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
        else if (e->xexpose.window == popup) draw_popup();
        else if (e->xexpose.window == clockwin) draw_clock();
        else if ((i = icon_of(e->xexpose.window)) >= 0) draw_icon(i);
        else if ((c = find(e->xexpose.window))) draw_frame(c);
        break;
    case MotionNotify:
        if (popup_open) {
            int i = popup_item(e->xmotion.x_root, e->xmotion.y_root);
            if (i != popup_hover) popup_hover = i, draw_popup();
        } else if (menu_open) {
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
    signal(SIGUSR1, on_usr1);
    tz_load();

    XSetErrorHandler(detect_wm);
    XSelectInput(dpy, root, SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask);
    XSync(dpy, False);
    if (another_wm) return fprintf(stderr, "lichu-shell: уже есть другой оконный менеджер\n"), 1;
    XSetErrorHandler(ignore_errors);

    gc = XCreateGC(dpy, root, 0, NULL);
    for (int i = 0; i < NCOLORS; i++) {
        XftColorAllocName(dpy, DefaultVisual(dpy, screen), DefaultColormap(dpy, screen),
                          color_names[i], &xc[i]);
        px[i] = xc[i].pixel;
    }
    accent_index = cfg_read("accent", NACC);
    accent_colors();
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

    wall_index = cfg_read("wallpaper", NWALLS);
    wallpaper();
    for (int i = 0; i < NICONS; i++) {
        iconwin[i] = bar_window(14, BAR_H + 20 + i * (ICON_H + 10), ICON_W, ICON_H);
        XMapWindow(dpy, iconwin[i]);
        XLowerWindow(dpy, iconwin[i]);
    }
    clockwin = bar_window(sw / 15 + 100, BAR_H + 40, 330, 170);
    XSetWindowBorderWidth(dpy, clockwin, 2);
    XMapWindow(dpy, clockwin);
    XLowerWindow(dpy, clockwin);
    panel = bar_window(0, 0, sw, BAR_H);
    XMapRaised(dpy, panel);
    menu = bar_window(0, BAR_H, MENU_W, NAPPS * ITEM_H + 8);
    popup = bar_window(0, BAR_H, POP_W, POP_H);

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
        if (tz_changed) {
            tz_changed = 0;
            tz_load();
            minute = -1;
            draw_panel();
        }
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
