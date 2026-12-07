# =============================================================================
#  testengine — небольшой движок в духе ранних 2000-х на raylib
#
#  Быстрое использование:
#      make run          — собрать и запустить демо
#      make              — только собрать (build/testengine)
#      make clean        — удалить артефакты сборки
#      make check        — автотесты без окна и GPU (165 проверок)
#      make editor-setup — подключить уровень к TrenchBroom
#      make check-asan   — то же с проверкой памяти
#      make setup        — скачать исходники raylib, если системной нет
#
#  Вся сборка — ОДНА команда и ОДИН исполняемый файл.
# =============================================================================

# --- Компилятор и флаги -----------------------------------------------------
CC      ?= cc
CSTD    := -std=c11
WARN    := -Wall -Wextra -Wno-unused-parameter
OPT     ?= -O2
CFLAGS  += $(CSTD) $(WARN) $(OPT) -Isrc -Ithird_party/raylib/include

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

TARGET := build/testengine

.PHONY: all run clean check check-asan setup dirs

all: $(TARGET)

$(TARGET): $(OBJ) $(RAYLIB_OBJ) | dirs
	@echo "==> raylib: $(RAYLIB_NAME)"
	$(CC) $(OBJ) $(RAYLIB_OBJ) -o $@ $(LDFLAGS) $(RAYLIB_LIB) -lm


build/obj/%.o: src/%.c | dirs
	$(CC) $(CFLAGS) -c $< -o $@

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

run: $(TARGET)
	cd . && ./$(TARGET)

# --- Автотесты --------------------------------------------------------------
# Собираются ПРОТИВ ЗАГЛУШКИ raylib (tests/stubs), поэтому не требуют
# ни окна, ни видеокарты. Математика при этом настоящая (из third_party).
# Это то, что можно гонять в CI и просто на сервере без монитора.
TEST_SRC  := $(wildcard tests/*.c)
ENGINE_SRC := $(wildcard src/*.c)

check: | dirs
	@mkdir -p build/tests
	$(CC) $(CSTD) $(WARN) -O1 -g -DTENGINE_NO_MAIN \
	    -Isrc -Itests/stubs -Ithird_party/raylib/include \
	    $(TEST_SRC) $(ENGINE_SRC) tests/stubs/raylib_stub.c \
	    -o build/tests/run_tests -lm
	@mkdir -p assets/levels
	./build/tests/run_tests

# То же, но с проверкой памяти (нужен gcc/clang с ASan)
check-asan: | dirs
	@mkdir -p build/tests
	$(CC) $(CSTD) $(WARN) -O1 -g -DTENGINE_NO_MAIN -fsanitize=address,undefined \
	    -Isrc -Itests/stubs -Ithird_party/raylib/include \
	    $(TEST_SRC) $(ENGINE_SRC) tests/stubs/raylib_stub.c \
	    -o build/tests/run_tests_asan -lm
	./build/tests/run_tests_asan

# Подключить карты и текстуры к TrenchBroom (редактор уровней)
editor-setup:
	sh tools/install_trenchbroom_config.sh

# Подтянуть исходники raylib (нужно, только если системной библиотеки нет)
setup:
	sh tools/fetch_raylib_sources.sh

clean:
	rm -rf build
