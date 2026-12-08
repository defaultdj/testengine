#!/usr/bin/env python3
# =============================================================================
#  tools/verify_task.py — собрать письмо для внешней проверки из шаблона
# =============================================================================
#  Зачем отдельный скрипт, а не sed в Makefile: в ссылке Google Drive есть
#  «&» (export=download), а в sed «&» в строке замены означает «весь
#  найденный текст». На этом ссылка один раз превратилась в мусор.
#  Питон подставляет как есть, и такой ошибки здесь быть не может.
#
#  Запуск: make verify-task LINK=... DOWNLOAD=... SHA256=...
# =============================================================================
import sys

if len(sys.argv) != 4:
    print("нужно: verify_task.py <ссылка> <ссылка на скачивание> <sha256>")
    sys.exit(2)

link, download, sha = sys.argv[1:4]

# Ссылку на скачивание можно не задавать: из обычной ссылки Drive
# («/file/d/<id>/view») она выводится сама. Ошибиться в формате руками
# проще, чем кажется, а проверяющему нужна ссылка, которая скачивает архив,
# а не открывает страницу просмотра.
if not download:
    import re
    m = re.search(r"/file/d/([A-Za-z0-9_-]+)", link)
    if not m:
        print("не понял ссылку на архив: %s" % link)
        sys.exit(1)
    download = "https://drive.google.com/uc?id=%s&export=download" % m.group(1)

if download.startswith("http") and "drive.google.com/file/d/" in download:
    import re
    m = re.search(r"/file/d/([A-Za-z0-9_-]+)", download)
    if m:
        download = "https://drive.google.com/uc?id=%s&export=download" % m.group(1)

tpl = open("docs/verify-task.template.md", encoding="utf-8").read()

for marker in ("{{LINK}}", "{{DOWNLOAD}}", "{{SHA256}}"):
    if marker not in tpl:
        print("шаблон испорчен: нет %s" % marker)
        sys.exit(1)

tpl = tpl.replace("{{LINK}}", link)
tpl = tpl.replace("{{DOWNLOAD}}", download)
tpl = tpl.replace("{{SHA256}}", sha)

# Не оставляем невыполненных меток: лучше упасть, чем отдать письмо
# с {{...}} посреди текста.
left = [m for m in ("{{LINK}}", "{{DOWNLOAD}}", "{{SHA256}}") if m in tpl]
if left:
    print("остались метки: %s" % ", ".join(left))
    sys.exit(1)

# Кладём в корень, а не в build/: build/ не сохраняется между сессиями,
# а письмо нужно открыть и скопировать. Файл в .gitignore и в списке
# исключений архива — у него внутри ссылка на сам архив, так что внутрь
# архива он попадать не должен.
open("verify-task.md", "w", encoding="utf-8").write(tpl)
print("готово: verify-task.md (копировать целиком в другую ИИ)")
print("ссылка:   %s" % link)
print("скачать:  %s" % download)
print("sha256:   %s" % sha)
