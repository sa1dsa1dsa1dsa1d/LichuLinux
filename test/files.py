# Проверка файловых операций без окна: python3 test/files.py
import importlib.machinery, importlib.util, os, sys, tempfile

home = tempfile.mkdtemp()
os.environ["HOME"] = home
loader = importlib.machinery.SourceFileLoader("lichu", "files/usr/local/bin/lichu")
m = importlib.util.module_from_spec(importlib.util.spec_from_loader("lichu", loader))
sys.dont_write_bytecode = True
loader.exec_module(m)


def fails(action):
    try:
        action()
    except OSError:
        return True
    return False


os.makedirs(m.DOCS)
a, sub = os.path.join(m.DOCS, "a.txt"), os.path.join(m.DOCS, "sub")
open(a, "w").write("x")
os.mkdir(sub)
m.paste([a], m.DOCS, False)
assert open(os.path.join(m.DOCS, "a (2).txt")).read() == "x"      # не перезаписывает
m.paste([a], sub, True)
assert not os.path.exists(a) and os.path.exists(os.path.join(sub, "a.txt"))
assert fails(lambda: m.paste([sub], sub, False))                   # папка в себя
assert all(m.protected(p) for p in ("/", "/usr", home, m.DOCS, os.path.dirname(home)))
assert not m.protected(sub)
assert fails(lambda: m.paste(["/usr"], sub, True))
assert m.human(10) == "10 Б" and m.human(2048) == "2.0 КБ"
print("файловые операции: ok")
