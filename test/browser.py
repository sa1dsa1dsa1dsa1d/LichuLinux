# Проверка разбора страниц без окна и сети: python3 test/browser.py
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, "files/usr/share/lichu")
import browser as b

page = b.parse("<title>T</title><script>x()</script><h1>Заголовок</h1><p>Раз   <b>два</b>\n три</p>"
               "<a href='/a'>ссылка</a> <a href='file:///etc/passwd'>файл</a>"
               "<a href='javascript:x()'>js</a><ul><li>пункт</li></ul><pre>a  b</pre>", "https://ex.org/d/")
text = "".join(part[0] for part in page.parts)
links = [part[2] for part in page.parts if part[2]]
assert page.title == "T" and "x()" not in text.replace("js", "")
assert "Заголовок\n\nРаз два три" in text, repr(text)
assert links == ["https://ex.org/a"], links
assert "• пункт" in text and "a  b" in text
assert b.normalize("alpinelinux.org") == "https://alpinelinux.org"
assert b.normalize("как дела").startswith(b.SEARCH)
assert b.decode("привет".encode("cp1251"), None) == "привет"
b.parse(b.HOME_PAGE, b.HOME_URL)
print("браузер: ok")
