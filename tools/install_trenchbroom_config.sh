#!/bin/sh
# =============================================================================
#  Установка конфигурации testengine в TrenchBroom
# =============================================================================
#  Зачем: чтобы в редакторе были наши текстуры, наши объекты (факелы,
#  точка старта) и правильная сетка, и чтобы карта сохранялась в то, что
#  движок умеет читать.
#
#  Запуск:  sh tools/install_trenchbroom_config.sh
#  Убрать:  sh tools/install_trenchbroom_config.sh --remove
# =============================================================================
set -e

GAME_NAME="testengine"

find_target() {
    # TrenchBroom ищет игры в ~/.TrenchBroom/games и в своём каталоге games/
    for d in "$HOME/.TrenchBroom/games" "$HOME/.local/share/TrenchBroom/games"; do
        if [ -d "$(dirname "$d")" ]; then
            echo "$d"
            return 0
        fi
    done
    # По умолчанию — первый вариант (TrenchBroom создаст сам)
    echo "$HOME/.TrenchBroom/games"
}

TARGET_DIR="$(find_target)"

if [ "$1" = "--remove" ]; then
    rm -rf "$TARGET_DIR/$GAME_NAME"
    echo "удалено: $TARGET_DIR/$GAME_NAME"
    exit 0
fi

# Корень проекта = папка, где лежит этот скрипт, на уровень выше
ROOT="$(cd "$(dirname "$0")/.." && pwd)"

mkdir -p "$TARGET_DIR/$GAME_NAME"

# Игра должна знать, где лежат .map и текстуры. TrenchBroom принимает
# абсолютный путь — подставляем текущий каталог проекта.
cat > "$TARGET_DIR/$GAME_NAME/GameConfig.cfg" <<CFG
{
    "version": 9,
    "name": "$GAME_NAME",
    "icon": "Icon.png",
    "fileformats": [ { "format": "Quake" } ],
    "filesystem": {
        "searchpath": "$ROOT/assets",
        "packageformat": { "extension": "pak", "format": "idpak" }
    },
    "textures": {
        "package": { "type": "directory", "attribute": "wad", "path": "textures" },
        "format": { "extension": "png", "format": "image" },
        "default": { "scale": 1.0 }
    },
    "entities": {
        "definitions": [ "testengine.fgd" ],
        "defaultcolor": "0.6 0.6 0.6 1.0",
        "mods": []
    },
    "tags": {
        "surface":  { "attributepattern": "*_tex", "attributename": "surface" },
        "content":  { "attributepattern": "*_c",   "attributename": "content" },
        "flags":    { "attributepattern": "spawnflags" }
    }
}
CFG

# Определения объектов: что можно ставить мышкой на карте
cat > "$TARGET_DIR/$GAME_NAME/testengine.fgd" <<FGD
// =============================================================================
//  testengine — что можно ставить на карте
// =============================================================================

@BaseClass = Targetname
[
    targetname(target_source) : "Имя" : : "Как объект называется для скриптов"
]

@PointClass size(-8 -8 -8, 8 8 8) color(255 200 120)
    = light_torch : "Факел"
[
    light(integer) : "Яркость" : 200 : "Сила света"
    message(string) : "Подпись" : "" : "Необязательно"
]

@PointClass size(-8 -8 -8, 8 8 8) color(120 255 140)
    = info_player_start : "Старт игрока"
[
    angle(integer) : "Поворот" : 0 : "0/90/180/270 — куда смотрит игрок"
]

@PointClass size(-8 -8 -8, 8 8 8) color(180 180 255)
    = light : "Свет без модели"
[
    light(integer) : "Яркость" : 200 : "Сила света"
    _color(string) : "Цвет" : "255 158 71" : "RGB через пробел"
]

@PointClass size(-16 -16 0, 16 16 32) color(190 130 70)
    = item_chest : "Сундук"
[
    item(string) : "Что внутри" : "монеты" : "Имя предмета"
    count(integer) : "Сколько" : 5 : "Количество"
]

@PointClass size(-16 -16 0, 16 16 40) color(150 110 70)
    = prop_cabinet : "Шкаф"
[
    item(string) : "Что внутри" : "бинт" : "Имя предмета"
    count(integer) : "Сколько" : 2 : "Количество"
]

@PointClass size(-12 -12 0, 12 12 16) color(90 160 70)
    = plant_herb : "Растение (сорвать)"
[
    item(string) : "Что даёт" : "трава" : "Имя предмета"
    count(integer) : "Сколько" : 1 : "Количество"
]

@PointClass size(-8 -8 0, 8 8 8) color(220 210 180)
    = item_note : "Записка"
[
]

@PointClass size(-24 -6 0, 24 6 80) color(160 160 160)
    = prop_door : "Дверь"
[
]

@PointClass size(-16 -16 0, 16 16 88) color(230 180 140)
    = npc_talker : "Человек (поговорить)"
[
    name(string) : "Как звать" : "Незнакомец" : "Имя на экране"
    dialog(string) : "Разговор" : "травница" : "id из assets/dialogs/npc.txt"
    angle(integer) : "Поворот" : 0 : "Куда смотрит, градусы"
]

@PointClass size(-16 -16 0, 16 16 32) color(200 160 255)
    = prop_static : "Модель (проп)"
[
    model(string) : "Файл модели" : : "Например models/statue.glb"
    scale(string) : "Масштаб" : "1" : "Например 1 или 0.5"
    angle(integer) : "Поворот" : 0 : "0..359"
]
FGD

# Иконка (TrenchBroom показывает её в списке игр).
# Лежит готовой в tools/, чтобы ничего дополнительно не ставить.
cp "$ROOT/tools/trenchbroom_icon.png" "$TARGET_DIR/$GAME_NAME/Icon.png" 2>/dev/null || true

cat <<EOF

Готово.

  Конфигурация: $TARGET_DIR/$GAME_NAME
  Текстуры:     $ROOT/assets/textures
  Карты:        $ROOT/assets/levels

Что делать дальше:
  1. Открой TrenchBroom
  2. File -> Open  и выбери  $ROOT/assets/levels/level1.map
  3. Если редактор спросит игру — выбери  $GAME_NAME

Проверить карту в игре:  make run
EOF
