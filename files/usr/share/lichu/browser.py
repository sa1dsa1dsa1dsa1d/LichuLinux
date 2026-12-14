"""Светлячок: маленький браузер Lichu. Только текст и ссылки, без JavaScript."""
import gzip
import os
import queue
import re
import threading
import tkinter as tk
import urllib.error
import urllib.parse
import urllib.request
from html.parser import HTMLParser

LIMIT = 2_000_000          # больше этого со страницы не читаем
SEARCH = "https://html.duckduckgo.com/html/?q="
HOME_URL = "lichu:home"
HOME_PAGE = """<title>Начало</title><h1>Светлячок</h1>
<p>Введите адрес или запрос для поиска и нажмите Enter.</p>
<ul><li><a href="https://ru.wikipedia.org/">Википедия</a></li>
<li><a href="https://wiki.alpinelinux.org/">Вики Alpine Linux</a></li>
<li><a href="https://github.com/sa1dsa1dsa1dsa1d/LichuLinux">Репозиторий Lichu</a></li></ul>
<p>Картинки и JavaScript не поддерживаются: так браузер ест мало памяти.</p>"""

SKIP = {"script", "style", "noscript", "svg", "template", "iframe", "select", "textarea"}
BLOCK = {"p", "div", "section", "article", "header", "footer", "nav", "main", "aside", "table",
         "tr", "ul", "ol", "pre", "blockquote", "form", "dl", "dt", "dd", "figure", "h4", "h5", "h6"}
STYLES = {"h1": "h1", "h2": "h2", "h3": "h3", "b": "bold", "strong": "bold", "h4": "bold",
          "i": "italic", "em": "italic", "pre": "mono", "code": "mono"}


class Page(HTMLParser):
    """Превращает HTML в куски (текст, стили, ссылка)."""

    def __init__(self, url):
        super().__init__(convert_charrefs=True)
        self.url, self.title = url, ""
        self.parts, self.styles = [], []
        self.href, self.skip, self.in_title, self.pre = None, 0, False, 0
        self.newlines, self.space = 2, False

    def emit(self, text):
        self.parts.append((text, tuple(self.styles), self.href))

    def newline(self, count=1):
        while self.newlines < count:
            self.parts.append(("\n", (), None))
            self.newlines += 1
        self.space = False

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag in SKIP:
            self.skip += 1
        if self.skip:
            return
        if tag == "title":
            self.in_title = True
        if tag in BLOCK:
            self.newline(1)
        if tag in ("p", "h1", "h2", "h3"):
            self.newline(2)
        if tag == "br":
            self.parts.append(("\n", (), None))
            self.newlines += 1
            self.space = False
        elif tag == "hr":
            self.newline(1)
            self.emit("─" * 40)
            self.newlines = 0
            self.newline(1)
        elif tag == "li":
            self.newline(1)
            self.emit("  • ")
            self.newlines = 0
        elif tag in ("td", "th"):
            self.space = True
        elif tag == "img" and (attrs.get("alt") or "").strip():
            self.text(f"[{attrs['alt'].strip()}]")
        elif tag == "a" and attrs.get("href"):
            target = urllib.parse.urljoin(self.url, attrs["href"].strip())
            # страница может вести только в сеть, не к файлам компьютера
            self.href = target if target.startswith(("http://", "https://")) else None
        if tag == "pre":
            self.pre += 1
        if tag in STYLES:
            self.styles.append(STYLES[tag])

    def handle_endtag(self, tag):
        if tag in SKIP:
            self.skip = max(0, self.skip - 1)
            return
        if self.skip:
            return
        if tag == "title":
            self.in_title = False
        if tag == "a":
            self.href = None
        if tag == "pre":
            self.pre = max(0, self.pre - 1)
        if tag in STYLES and STYLES[tag] in self.styles:
            self.styles.remove(STYLES[tag])
        if tag in ("p", "h1", "h2", "h3"):
            self.newline(2)
        elif tag in BLOCK:
            self.newline(1)

    def handle_data(self, data):
        if self.in_title:
            self.title += data
        elif not self.skip:
            self.text(data)

    def text(self, data):
        if self.pre:
            self.emit(data)
            self.newlines = len(data) - len(data.rstrip("\n"))
            return
        words = data.split()
        if not words:
            self.space = True
            return
        lead = " " if (self.space or data[0].isspace()) and not self.newlines else ""
        self.emit(lead + " ".join(words))
        self.newlines, self.space = 0, data[-1].isspace()


def parse(html, url):
    page = Page(url)
    page.feed(html)
    page.close()
    return page


def normalize(address):
    """Что набрал человек: адрес или поисковый запрос."""
    address = address.strip()
    if not address or address == HOME_URL:
        return HOME_URL
    if address.startswith(("http://", "https://")):
        return address
    if " " not in address and ("." in address or address.startswith("localhost")):
        return "https://" + address
    return SEARCH + urllib.parse.quote_plus(address)


def decode(body, charset):
    if not charset:
        found = re.search(rb"charset=[\"']?([\w-]+)", body[:4096])
        charset = found.group(1).decode() if found else None
    try:
        return body.decode(charset or "utf-8", "strict" if not charset else "replace")
    except (LookupError, UnicodeDecodeError):
        return body.decode("cp1251", "replace")


def fetch(url):
    """Возвращает (итоговый адрес, тип, текст)."""
    # русские буквы в адресе надо закодировать
    url = urllib.parse.quote(url, safe=":/?#[]@!$&'()*+,;=%~")
    request = urllib.request.Request(url, headers={"User-Agent": "Lichu-Svetlyachok/0.1",
                                                   "Accept-Encoding": "gzip"})
    try:
        response = urllib.request.urlopen(request, timeout=20)
    except urllib.error.HTTPError as error:
        response = error                     # страницу ошибки тоже показываем
    with response:
        kind = response.headers.get_content_type()
        if not (kind.startswith("text/") or kind.endswith(("xml", "json"))):
            return response.url, "text/plain", f"Такой файл не открывается: {kind}"
        body = response.read(LIMIT)
        if response.headers.get("Content-Encoding") == "gzip":
            body = gzip.GzipFile(fileobj=__import__("io").BytesIO(body)).read(LIMIT)
        return response.url, kind, decode(body, response.headers.get_content_charset())


def run(window, toolbar, start=None):
    root = window("Светлячок", "760x500+130+50")
    address = tk.StringVar()
    back, ahead, results = [], [], queue.Queue()
    state = {"url": None, "request": 0}

    view = tk.Text(root, wrap="word", font=("DejaVu Sans", 11), padx=18, pady=10, bd=2,
                   relief="sunken", cursor="arrow", spacing3=2)

    def show(url, kind, content):
        view.configure(state="normal")
        view.delete("1.0", "end")
        for tag in view.tag_names():
            if tag.startswith("link") and tag != "link":
                view.tag_delete(tag)
        if kind == "text/html" or kind.endswith("xml"):
            page = parse(content, url)
            parts, title = page.parts, page.title.strip()
        else:
            parts, title = [(content, ("mono",), None)], ""
        links = 0
        for text, styles, href in parts:
            # старый Tk спотыкается на эмодзи
            text = "".join(c if ord(c) < 0x10000 else "□" for c in text)
            if href:
                links += 1
                tag = f"link{links}"
                view.insert("end", text, styles + ("link", tag))
                view.tag_bind(tag, "<Button-1>", lambda e, target=href: go(target))
            else:
                view.insert("end", text, styles)
        view.configure(state="disabled")
        root.title(f"{title or url} - Светлячок")

    def load(url):
        state["url"] = url
        state["request"] += 1
        number = state["request"]
        address.set("" if url == HOME_URL else url)
        if url == HOME_URL:
            status.configure(text="Готово")
            show(url, "text/html", HOME_PAGE)
            return
        status.configure(text=f"Загружаю {url} ...")

        def work():
            try:
                results.put((number, fetch(url), None))
            except Exception as error:       # любая ошибка сети должна дойти до окна
                results.put((number, None, error))

        threading.Thread(target=work, daemon=True).start()

    def poll():
        while not results.empty():
            number, page, error = results.get()
            if number != state["request"]:
                continue                     # пользователь уже ушёл на другую страницу
            if error:
                show(state["url"], "text/plain",
                     f"Не получилось открыть страницу.\n\n{getattr(error, 'reason', error)}\n\n"
                     "Проверьте кабель и адрес. Wi-Fi в Lichu пока не поддерживается.")
                status.configure(text="Ошибка")
            else:
                state["url"] = page[0]
                address.set(page[0])
                show(*page)
                status.configure(text="Готово")
        root.after(100, poll)

    def go(target):
        url = normalize(target)
        if state["url"]:
            back.append(state["url"])
        ahead.clear()
        load(url)

    def step(source, target):
        if source:
            target.append(state["url"])
            load(source.pop())

    toolbar(root, [("◀", lambda: step(back, ahead)), ("▶", lambda: step(ahead, back)),
                   ("Обновить", lambda: load(state["url"])), ("Начало", lambda: go(HOME_URL))])
    line = tk.Frame(root)
    line.pack(fill="x", padx=2, pady=2)
    tk.Label(line, text="Адрес:").pack(side="left")
    entry = tk.Entry(line, textvariable=address, bd=2, relief="sunken")
    entry.pack(side="left", fill="x", expand=True, padx=4)
    entry.bind("<Return>", lambda e: go(address.get()))
    tk.Button(line, text="Перейти", command=lambda: go(address.get())).pack(side="left")
    status = tk.Label(root, anchor="w", bd=1, relief="sunken", padx=6)
    status.pack(side="bottom", fill="x")
    scroll = tk.Scrollbar(root, command=view.yview)
    scroll.pack(side="right", fill="y")
    view.configure(yscrollcommand=scroll.set)
    view.pack(fill="both", expand=True)

    for name, size in (("h1", 18), ("h2", 15), ("h3", 13)):
        view.tag_configure(name, font=("DejaVu Sans", size, "bold"))
    view.tag_configure("bold", font=("DejaVu Sans", 11, "bold"))
    view.tag_configure("italic", font=("DejaVu Sans", 11, "italic"))
    view.tag_configure("mono", font=("DejaVu Sans Mono", 10))
    view.tag_configure("link", foreground="#f08a2c", underline=True)
    view.tag_bind("link", "<Enter>", lambda e: view.configure(cursor="hand2"))
    view.tag_bind("link", "<Leave>", lambda e: view.configure(cursor="arrow"))
    root.bind("<Alt-Left>", lambda e: step(back, ahead))
    root.bind("<Alt-Right>", lambda e: step(ahead, back))
    root.bind("<F5>", lambda e: load(state["url"]))
    root.bind("<Control-l>", lambda e: (entry.focus_set(), entry.select_range(0, "end")))
    go(start or HOME_URL)
    poll()
    entry.focus_set()
    root.mainloop()
