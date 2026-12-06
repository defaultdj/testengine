# =============================================================================
#  testengine — небольшой движок в духе ранних 2000-х на raylib
#
#  Быстрое использование:
#      make run          — собрать и запустить демо
#      make              — только собрать (build/testengine)
#      make clean        — удалить артефакты сборки
#      make check        — автотесты без окна и GPU (130 проверок)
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
LDFLAGS +=

# --- raylib: ищем системную (pacman -S raylib), иначе собираем вендорную ----
#  На Arch проще всего:  sudo pacman -S raylib
#  Если системной нет — Makefile соберёт вендорную копию из third_party/raylib.
#  Для неё нужны dev-пакеты X11/GL (в Arch они приходят с libx11/glu/mesa).
RAYLIB_PKG := $(shell pkg-config --exists raylib 2>/dev/null && echo yes)
RAYLIB_LIB :=
ifeq ($(RAYLIB_PKG),yes)
    CFLAGS  += $(shell pkg-config --cflags raylib)
    RAYLIB_LIB := $(shell pkg-config --libs raylib)
    RAYLIB_SRC :=
else
    RAYLIB_SRC := third_party/raylib/src/rcore.c \
                  third_party/raylib/src/rglfw.c \
                  third_party/raylib/src/rmodels.c \
                  third_party/raylib/src/rshapes.c \
                  third_party/raylib/src/rtext.c \
                  third_party/raylib/src/rtextures.c
    CFLAGS  += -DPLATFORM_DESKTOP -Ithird_party/raylib/src/external/glfw/include
    RAYLIB_LIB := -lGL -lm -lpthread -ldl -lrt -lX11 -lXrandr -lXinerama -lXcursor -lXi
endif

# --- Наши исходники ---------------------------------------------------------
SRC := $(wildcard src/*.c)
OBJ := $(patsubst src/%.c, build/obj/%.o, $(SRC))
RAYLIB_OBJ := $(patsubst third_party/raylib/src/%.c, build/raylib/%.o, $(RAYLIB_SRC))

TARGET := build/testengine

.PHONY: all run clean check check-asan setup dirs

all: $(TARGET)

$(TARGET): $(OBJ) $(RAYLIB_OBJ) | dirs
	$(CC) $(OBJ) $(RAYLIB_OBJ) -o $@ $(LDFLAGS) $(RAYLIB_LIB)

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

# Подтянуть исходники raylib (нужно, только если системной библиотеки нет)
setup:
	sh tools/fetch_raylib_sources.sh

clean:
	rm -rf build
