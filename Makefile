# =============================================================================
#  testengine — небольшой движок в духе ранних 2000-х на raylib
#
#  Быстрое использование:
#      make run          — собрать и запустить демо
#      make              — только собрать (build/testengine)
#      make clean        — удалить артефакты сборки
#      make check        — автотесты без окна и GPU (3442 проверок)
#      make syntax       — синтаксис против НАСТОЯЩИХ заголовков raylib
#      make editor-setup — подключить уровень к TrenchBroom
#      make check-asan   — то же с проверкой памяти
#      make setup        — скачать исходники raylib, если системной нет
#      make map          — пересобрать карту кода docs/MAP.md
#      make demo         — автопрогон: сценарий + снимки кадров в shots/
#      make assets       — аудит данных: иконки, спрайты, модели, звук
#
#  Вся сборка — ОДНА команда и ОДИН исполняемый файл.
# =============================================================================

# --- Компилятор и флаги -----------------------------------------------------
CC      ?= cc
CSTD    := -std=c11
WARN    := -Wall -Wextra -Wno-unused-parameter
OPT     ?= -O2
# -MMD -MP: каждый .o получает файл зависимостей .d со списком заголовков,
# которые он включил. Без этого правка в .h НЕ пересобирала те .o, которые
# её включают — и получалась сборка «из разных версий»: t_hud.o думал, что
# тайл атласа 100 точек и 5 в ряд, а t_textures.o уже собирал 170 и 6.
# Именно так картинки в сумке порезались на куски. Теперь .h тянет за собой
# всех, кто его включает.
CFLAGS  += $(CSTD) $(WARN) $(OPT) -MMD -MP -Isrc -Ithird_party/raylib/include

# make DEBUG=1 — добавляет внутренние проверки (намотка граней и т.п.)
ifeq ($(DEBUG),1)
    OPT     := -O0 -g
    CFLAGS  += -DTENGINE_DEBUG
    LDFLAGS += -fsanitize=address,undefined
    CFLAGS  += -fsanitize=address,undefined
endif

# libm нужна всегда: llround/floorf/sinf живут там, а pkg-config для raylib
# на Arch отдаёт только "-lraylib" — без неё линковка падает.
LDFLAGS += -lm

# --- raylib: системная (pacman -S raylib) или вендорная из third_party ------
#  По умолчанию берём системную, если pkg-config её видит: сборка быстрее и
#  не нужно тащить X11/GL-заголовки. Иначе собираем raylib из third_party.
#
#  Принудительно выбрать вариант:
#      make RAYLIB=system   — только системная (упадёт, если её нет)
#      make RAYLIB=source   — только вендорная (не зависит от пакета raylib)
RAYLIB ?= auto

RAYLIB_LIB :=

ifeq ($(RAYLIB),source)
    RAYLIB_USE_SYSTEM :=
else ifeq ($(RAYLIB),system)
    RAYLIB_USE_SYSTEM := yes
    ifeq ($(shell pkg-config --exists raylib 2>/dev/null && echo yes),)
        $(error RAYLIB=system, но pkg-config не видит raylib. Установи: sudo pacman -S raylib)
    endif
else
    RAYLIB_USE_SYSTEM := $(shell pkg-config --exists raylib 2>/dev/null && echo yes)
endif

ifneq ($(RAYLIB_USE_SYSTEM),)
    # Системная библиотека. ВАЖНО: её pkg-config отдаёт только "-lraylib",
    # а libm (-lm) raylib не тянет — поэтому -lm добавляем сами (см. LDFLAGS).
    CFLAGS     += $(shell pkg-config --cflags raylib)
    RAYLIB_LIB := $(shell pkg-config --libs raylib)
    RAYLIB_SRC :=
    RAYLIB_NAME := системная (pkg-config)
else
    RAYLIB_SRC := third_party/raylib/src/rcore.c \
                  third_party/raylib/src/rglfw.c \
                  third_party/raylib/src/rmodels.c \
                  third_party/raylib/src/rshapes.c \
                  third_party/raylib/src/rtext.c \
                  third_party/raylib/src/rtextures.c \
                  third_party/raylib/src/raudio.c
    CFLAGS     += -DPLATFORM_DESKTOP -Ithird_party/raylib/src/external/glfw/include
    # -lasound нужен, потому что мы собираем raudio.c (звук) из исходников.
    RAYLIB_LIB := -lGL -lpthread -ldl -lrt -lX11 -lXrandr -lXinerama -lXcursor -lXi -lasound
    RAYLIB_NAME := вендорная (third_party/raylib)
endif

# --- Наши исходники ---------------------------------------------------------
SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c, build/obj/%.o, $(SRC))
RAYLIB_OBJ := $(patsubst third_party/raylib/src/%.c, build/raylib/%.o, $(RAYLIB_SRC))

# Файлы зависимостей: их создаёт компилятор (-MMD), мы их только подключаем.
# ВАЖНО: подключать надо ПОСЛЕ объявления OBJ, и «-include» (с минусом),
# чтобы первый запуск без собранных .d не падал.
DEP := $(OBJ:.o=.d)

TARGET := build/testengine

.PHONY: all run clean check check-asan setup dirs syntax map map-check demo demo-linkcheck assets pack verify-task

all: $(TARGET)

$(TARGET): $(OBJ) $(RAYLIB_OBJ) | dirs
	@echo "==> raylib: $(RAYLIB_NAME)"
	$(CC) $(OBJ) $(RAYLIB_OBJ) -o $@ $(LDFLAGS) $(RAYLIB_LIB) -lm


# Зависимость от собственного .d: если файла зависимостей нет (сборка шла
# ещё без -MMD), объект обязан пересобраться — иначе останется старый .o,
# собранный по другим числам (так и порезало иконки в сумке).
build/obj/%.o: src/%.c build/obj/%.d | dirs
	$(CC) $(CFLAGS) -c $< -o $@

# Заготовка для .d: создаём пустой, чтобы «старый» объект стал устаревшим.
# Всё содержимое всё равно перезапишет компилятор своим -MMD.
build/obj/%.d: | dirs
	@touch $@

# У rglfw нужен выбранный оконный бэкенд: на Linux берём X11
# (на Wayland-сессиях GLFW всё равно работает через XWayland).
build/raylib/rglfw.o: third_party/raylib/src/rglfw.c | dirs
	@mkdir -p build/raylib
	$(CC) $(CFLAGS) -D_GLFW_X11 -U_GNU_SOURCE -c $< -o $@

build/raylib/%.o: third_party/raylib/src/%.c | dirs
	@mkdir -p build/raylib
	$(CC) $(CFLAGS) -c $< -o $@

dirs:
	@mkdir -p build/obj build/raylib

# Если правили заголовок — пересобираются все, кто его включает (см. -MMD).
-include $(DEP)

run: $(TARGET)
	cd . && ./$(TARGET)

# --- Автотесты --------------------------------------------------------------
# Собираются ПРОТИВ ЗАГЛУШКИ raylib (tests/stubs), поэтому не требуют
# ни окна, ни видеокарты. Математика при этом настоящая (из third_party).
# Это то, что можно гонять в CI и просто на сервере без монитора.
TEST_SRC  := $(wildcard tests/*.c)
ENGINE_SRC := $(wildcard src/*.c)

# --- Проверка синтаксиса против НАСТОЯЩЕГО raylib ---------------------------
# Зачем отдельная цель: автотесты собираются с заглушкой tests/stubs, и
# заглушка объявляет функции, которых в настоящем raylib.h нет (например
# rlSetUniform — он живёт в rlgl.h). Пропущенный include поэтому не виден
# тестам и всплывает только тогда, когда игру собирает человек.
#
# Эта цель компилирует каждый .c без объектников, против настоящих
# заголовков third_party. Ни GPU, ни X11 для этого не нужны.
#  -Werror=implicit-function-declaration НЕ придирка. В C11 вызов функции без
#  объявления — формально предупреждение, и именно так main.c ушёл без
#  <time.h>: тесты и syntax были зелёными, а у игрока `make run` падал на
#  «неявная декларация функции time». Теперь это ошибка на этапе проверки.
syntax:
	@fail=0; \
	for f in $(ENGINE_SRC); do \
	    $(CC) $(CSTD) $(WARN) -Werror=implicit-function-declaration -O0 -fsyntax-only -Isrc -Ithird_party/raylib/include $$f \
	        || fail=1; \
	done; \
	echo "==> режим автопрогона (make demo): та же проверка"; \
	for f in $(ENGINE_SRC) tests/demo.c; do \
	    $(CC) $(CSTD) $(WARN) -Werror=implicit-function-declaration -O0 -fsyntax-only -DTENGINE_DEMO -DTENGINE_NO_MAIN \
	        -Isrc -Ithird_party/raylib/include $$f \
	        || fail=1; \
	done; \
	if [ $$fail -ne 0 ]; then echo "СИНТАКСИС: есть ошибки (см. выше)"; exit 1; fi; \
	echo "СИНТАКСИС: чисто (настоящие заголовки raylib, обычная сборка и автопрогон)"

check: | dirs
	@mkdir -p build/tests
	$(CC) $(CSTD) $(WARN) -O1 -g -DTENGINE_NO_MAIN \
	    -Isrc -Itests/stubs -Ithird_party/raylib/include \
	    $(TEST_SRC) $(ENGINE_SRC) tests/stubs/raylib_stub.c \
	    -o build/tests/run_tests -lm
	@mkdir -p assets/levels
	./build/tests/run_tests
	@$(MAKE) --no-print-directory demo-linkcheck
	@echo "==> автопрогон сценария (без окна: проверяется, что он работает)"
	@./build/shots/demo_linkcheck > /dev/null 2>&1 \
	    || { echo "АВТОПРОГОН УПАЛ (смотри shots/demo_report.txt)"; exit 1; }
	@if [ ! -f shots/demo_report.txt ]; then \
	    echo "АВТОПРОГОН: отчёта нет — сценарий не писал shots/demo_report.txt"; \
	    exit 1; \
	fi
	@if grep -q "ЦЕЛЬ НЕ НАЙДЕНА" shots/demo_report.txt; then \
	    echo "АВТОПРОГОН: цель не найдена — мир разошёлся со сценарием:"; \
	    grep -B2 "ЦЕЛЬ НЕ НАЙДЕНА" shots/demo_report.txt; exit 1; \
	fi
	@if grep -q "в тестах кадры не пишутся" shots/demo_report.txt; then \
	    echo "АВТОПРОГОН: отчёт есть, шагов: $$(grep -c '^== ' shots/demo_report.txt) (PNG в тестовой сборке не пишутся)"; \
	elif grep -q "снимок:" shots/demo_report.txt; then \
	    echo "АВТОПРОГОН: отчёт есть, шагов: $$(grep -c '^== ' shots/demo_report.txt)"; \
	fi

# То же, но с проверкой памяти (нужен gcc/clang с ASan)
#
#  rc цели = rc прогона, поэтому утечка или ошибка памяти краснит make (было
#  так и раньше — ошибка в последней строке recipe и есть ошибка цели).
#  Почему это стоит помнить: однажды тест «карта игры» держал мир и карту
#  (tinter_set_world) и не освобождал их — 18 блоков из tqmap_parse и
#  tworld_build_from_map, ~1.1 МБ. Тесты были «0 провалов», а цель — красная.
#  Утечка была в тесте, а не в движке; освобождение — в tests/run_tests.c.
check-asan: | dirs
	@mkdir -p build/tests
	$(CC) $(CSTD) $(WARN) -O1 -g -DTENGINE_NO_MAIN -fsanitize=address,undefined \
	    -Isrc -Itests/stubs -Ithird_party/raylib/include \
	    $(TEST_SRC) $(ENGINE_SRC) tests/stubs/raylib_stub.c \
	    -o build/tests/run_tests_asan -lm
	./build/tests/run_tests_asan

# --- Автопрогон визуальных проверок -----------------------------------------
#  Проходит по сценарию (tests/demo.c), снимает кадры в shots/ и пишет
#  рядом shots/demo_report.txt: что проверяли и что об этом говорит движок.
#  Кадры смотрит человек — автоматического сравнения картинок пока нет.
#
#  Требует окна и видеокарты: в песочнице без X11 не запустится (это
#  нормально, весь остальной код проверяется через make check).
#
#  Почему отдельная сборка, а не флаг у основного бинарника:
#    * tests/demo.c содержит main() и не должен попадать в make check;
#    * мостик tdemo_* в main.c включается только здесь (-DTENGINE_DEMO),
#      поэтому в игре его нет вовсе.
DEMO_TARGET := build/demo

#  Собирается одной командой из всех исходников, как check: так гарантированно
#  нет «старых .o», собранных без -DTENGINE_DEMO.
#    TENGINE_DEMO     — включает мостик tdemo_* в main.c и прогон в demo.c
#    TENGINE_NO_MAIN  — у main.c не свой main(), а у demo.c он есть
#  Сначала проверка СБОРКИ прогона: линкуем его с заглушкой raylib (как
#  тесты). Это ловит «мостик вызван криво» на любой машине — даже там, где
#  нет X11 и raylib вообще не собирается. Только потом — настоящая сборка.
demo-linkcheck: | dirs
	@mkdir -p build/shots
	@echo "==> проверка сборки автопрогона (заглушка raylib)"
	$(CC) $(CSTD) -O1 -DTENGINE_DEMO -DTENGINE_NO_MAIN \
	    -Isrc -Itests/stubs -Ithird_party/raylib/include \
	    $(ENGINE_SRC) tests/demo.c tests/stubs/raylib_stub.c \
	    -o build/shots/demo_linkcheck -lm

demo: demo-linkcheck $(RAYLIB_OBJ) | dirs
	@mkdir -p build/tools shots
	@echo "==> сборка автопрогона"
	$(CC) $(CSTD) $(WARN) -O2 -DTENGINE_DEMO -DTENGINE_NO_MAIN \
	    -Isrc -Ithird_party/raylib/include \
	    $(ENGINE_SRC) tests/demo.c $(RAYLIB_OBJ) \
	    -o $(DEMO_TARGET) $(LDFLAGS) $(RAYLIB_LIB) -lm
	@echo "==> прогон"
	./$(DEMO_TARGET)
	@echo "==> кадры: shots/  отчёт: shots/demo_report.txt"

# --- Аудит данных -----------------------------------------------------------
#  Проверяет то, что не проверяют тесты: совпадают ли имена файлов с
#  таблицей предметов, не потерялись ли иконки, какого размера спрайты
#  травы, есть ли модели на все роли, читаемы ли звуки.
#
#  Это «для художника»: сначала положил файл — потом одна команда сказала,
#  подхватился ли он и как он выглядит в числах.
assets:
	@python3 tools/asset_audit.py

# --- Задание для внешней проверки -------------------------------------------
#  Собирает готовое письмо для другой ИИ из шаблона docs/verify-task.template.md:
#  подставляет ссылку на архив и его sha256. Нужно потому, что эти два
#  значения меняются при каждой заливке архива, а письмо должно быть
#  скопировано как есть — без правки руками.
#
#  Пример:
#    make pack
#    make verify-task LINK="https://drive.google.com/file/d/XXX/view" \
#         DOWNLOAD="https://drive.google.com/uc?id=XXX&export=download" \
#         SHA256=$$(sha256sum build/testengine.zip | cut -d" " -f1)
verify-task:
	@set -e; \
	LINK="$(LINK)"; DOWNLOAD="$(DOWNLOAD)"; SHA="$(SHA256)"; \
	if [ -z "$$LINK" ] || [ -z "$$SHA" ]; then \
	    echo "нужно: make verify-task LINK=<ссылка> SHA256=<сумма> [DOWNLOAD=<ссылка на скачивание>]"; \
	    echo "прим.: LINK=\"https://drive.google.com/file/d/XXXX/view\" SHA256=$$(sha256sum build/testengine.zip | cut -d' ' -f1)"; \
	    exit 1; \
	fi; \
	python3 tools/verify_task.py "$$LINK" "$$DOWNLOAD" "$$SHA"

# --- Упаковка для внешней проверки ------------------------------------------
#  Архив без build/, logs/, shots/ и .git: чужие исходники raylib внутри,
#  интернет для сборки проверяющему не нужен.
pack:
	@mkdir -p build
	@rm -f build/testengine.zip
	@zip -qr build/testengine.zip . \
	     -x 'build/*' 'logs/*' 'shots/*' '*.o' '*__pycache__*' '.git/*' \
	     -x 'verify-task.md'
	@echo "готово: build/testengine.zip ($$(du -h build/testengine.zip | cut -f1))"
	@sha256sum build/testengine.zip

# --- Карта кода -------------------------------------------------------------
#  docs/MAP.md собирается ИЗ ИСХОДНИКОВ: модули, публичный API с номерами
#  строк, разделы тестов, шейдеры, объём данных. Это дешёвый способ понять,
#  где что лежит, не читая 16 тысяч строк.
#
#  map-check нужен в паре с тестами: переехала функция в другой модуль, а
#  карту забыли обновить — цель скажет об этом прямо.
map:
	@python3 tools/gen_map.py

map-check:
	@python3 tools/gen_map.py --check

# Подключить карты и текстуры к TrenchBroom (редактор уровней)
editor-setup:
	sh tools/install_trenchbroom_config.sh

# Подтянуть исходники raylib (нужно, только если системной библиотеки нет)
setup:
	sh tools/fetch_raylib_sources.sh

clean:
	rm -rf build

# --- Проверка модели без запуска игры ----------------------------------------
# Что в .glb: рост, треугольники, скелет, анимации, куда смотрит лицо.
# Нужно потому, что игру без монитора не запустить, а «модель нормальная?» —
# вопрос, который возникает постоянно. Только cgltf, без raylib и OpenGL.
model-info: build/tools/glb_info
	@for f in assets/models/*.glb; do ./build/tools/glb_info $$f; echo; done

build/tools/glb_info: tools/glb_info.c | dirs
	@mkdir -p build/tools
	$(CC) $(CSTD) -O1 -g -Ithird_party/raylib/src/external \
	    tools/glb_info.c -o $@ -lm
