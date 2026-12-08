#!/bin/sh
# =============================================================================
#  tools/fetch_raylib_sources.sh
# =============================================================================
#  Что делает: скачивает исходники raylib в third_party/raylib/src.
#  Нужен только если сборка идёт БЕЗ системной raylib (pkg-config не находит).
#
#  Зачем отдельный скрипт, а не "git submodule": сабмодуль требует, чтобы
#  репозиторий raylib был подключён как зависимость, а так — просто
#  копируются файлы, и сборка не зависит от сети в момент make.
#
#  Использование:  sh tools/fetch_raylib_sources.sh [версия]
# =============================================================================
set -e

VERSION="${1:-6.2}"
DEST="$(dirname "$0")/../third_party/raylib"
TMP="$(mktemp -d)"

echo "==> скачиваю raylib $VERSION"
git clone --depth 1 --branch "$VERSION" --recursive --shallow-submodules \
    https://github.com/raysan5/raylib.git "$TMP/raylib"

echo "==> копирую src/"
rm -rf "$DEST/src"
mkdir -p "$DEST/src"
cp -r "$TMP"/raylib/src/. "$DEST/src/"

echo "==> копирую заголовки"
mkdir -p "$DEST/include"
for h in raylib.h raymath.h rlgl.h rcamera.h rgestures.h; do
    cp "$DEST/src/$h" "$DEST/include/$h"
done
cp "$TMP"/raylib/LICENSE "$DEST/LICENSE"

rm -rf "$TMP"
echo "==> готово: $DEST/src"
