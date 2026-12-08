// =============================================================================
//  t_config.h — настройки движка, читаются из config.ini
// =============================================================================
//  Идея: у каждой настройки есть значение по умолчанию, тип и имя вида
//  "секция.ключ". Если в config.ini ключа нет — остаётся значение по умолчанию.
//  Если в файле есть неизвестный ключ — движок предупредит в консоли.
// =============================================================================
#ifndef T_CONFIG_H
#define T_CONFIG_H

#include "t_common.h"

typedef struct TConfig {
    // window
    int   window_width;
    int   window_height;
    bool  fullscreen;
    bool  vsync;
    float fov;                  // вертикальный угол обзора, градусы
    float mouse_sensitivity;    // радиан на пиксель

    // player
    float move_speed;           // м/с
    float run_multiplier;
    float eye_height;
    float player_radius;
    float head_bob;             // амплитуда покачивания головы, м

    // render
    bool  fog_enabled;
    float fog_start;
    float fog_end;
    float fog_color[3];         // r,g,b 0..255
    float ambient;              // 0..1, общий уровень засветки
    float specular;             // сила блика
    bool  textures_hidef;       // true — HD-текстуры (если есть), false — низкое разрешение
    float tex_tile_meters;      // сколько метров занимает один повтор текстуры
    float gamma;                // >1 — картинка светлее, <1 — темнее

    // debug
    bool  debug_camera_start;
    bool  show_stats;

    // Служебное: откуда читали файл (для вывода в консоль)
    char  source_path[512];
    int   keys_loaded;          // сколько ключей реально пришло из файла
    int   keys_default;         // сколько осталось по умолчанию
} TConfig;

// Заполнить значениями по умолчанию.
void tconfig_set_defaults(TConfig *cfg);

// Прочитать config.ini. Если файла нет — конфиг остаётся дефолтным,
// функция возвращает false (это НЕ ошибка, так и задумано).
bool tconfig_load(TConfig *cfg, const char *path);

// Разобрать одну строку "key = value". true, если ключ известен и применён.
bool tconfig_apply_line(TConfig *cfg, const char *line);

// Записать шаблон конфига (с комментариями) в буфер.
// Возвращает длину записи без нуля. Если cap мало — обрезает и возвращает cap-1.
int  tconfig_write_template(char *buf, int cap);

// Проверка значений на разумность (зажимает в допустимые рамки).
void tconfig_sanitize(TConfig *cfg);

#endif // T_CONFIG_H
