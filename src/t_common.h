// =============================================================================
//  t_common.h — общие включает/типы для всего движка
// =============================================================================
//  Правило проекта: каждый .c включает только этот заголовок (и свои модули).
//  Так проще: все базовые типы и математика raylib уже тут.
// =============================================================================
#ifndef T_COMMON_H
#define T_COMMON_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

// Проверки в рантайме (намотка граней, размеры буферов).
// Включается сборкой: make DEBUG=1
#if defined(TENGINE_DEBUG)
    #include <assert.h>
#endif

// raymath в проекте используем как "static inline": тогда математика
// живёт внутри каждого .o и не конфликтует ни с системной raylib, ни с вендорной.
#define RAYMATH_STATIC_INLINE
#include "raylib.h"
#include "raymath.h"

#if defined(__GNUC__)
    #define T_PRINTF(fmt, args) __attribute__((format(printf, fmt, args)))
#else
    #define T_PRINTF(fmt, args)
#endif

#define T_ARRAY_COUNT(a) ((int)(sizeof(a)/sizeof((a)[0])))
#define T_UNUSED(x) ((void)(x))

// Сравнение строк без учёта регистра, ASCII.
//
//  Зачем своя: strcasecmp — POSIX, а не C11, и на чужой платформе его может
//  не быть. До этого в проекте жили ТРИ разных сравнения: в настройках,
//  в поиске кости по имени и в отсечении расширений звуковых файлов. Все
//  три делали одно и то же, и все три можно было поправить по-разному.
//
//  Регистр — только латинский: имена ключей настроек, костей и расширений
//  файлов латинские. Для русских названий предметов регистр сравнивать не
//  нужно (там всё в нижнем регистре по таблице), а «А» и «а» в UTF-8 —
//  разные двухбайтовые последовательности, и tolower на них не работает.
static inline bool tstr_ieq(const char *a, const char *b)
{
    if (!a || !b) return a == b;

    while (*a && *b)
    {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return false;
        a++; b++;
    }

    return (*a == '\0') && (*b == '\0');
}

// То же, но сравниваются первые n символов (как strncasecmp для n).
static inline bool tstr_ineq(const char *a, const char *b, int n)
{
    if (!a || !b) return a == b;
    if (n <= 0) return true;

    for (int i = 0; i < n; i++)
    {
        char ca = (a[i] >= 'A' && a[i] <= 'Z') ? (char)(a[i] + 32) : a[i];
        char cb = (b[i] >= 'A' && b[i] <= 'Z') ? (char)(b[i] + 32) : b[i];
        if (ca != cb) return false;
        if (ca == '\0') return true;
    }

    return true;
}

// Копия строки не длиннее cap-1 байт, НЕ разрывая букву UTF-8.
//
//  Зачем: кириллица в UTF-8 — два байта, и «обрезать по длине» значит
//  разрезать букву пополам. На экране это чужой символ (или пустой
//  квадрат), а не половина буквы. То же правило уже было в
//  tdialog_greeting; теперь оно одно на весь движок.
//
//  Возвращает длину копии в байтах (без завершающего нуля).
static inline int tstr_utf8_copy(char *dst, int cap, const char *src)
{
    if (!dst || cap <= 0) return 0;
    if (!src) { dst[0] = '\0'; return 0; }

    int max = cap - 1;
    int n = (int)strlen(src);
    if (n > max)
    {
        n = max;
        // Отступаем назад, пока стоим на ПРОДОЛЖЕНИИ буквы (10xxxxxx):
        // значит, буква началась раньше и её нельзя оставить половинкой.
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }

    memcpy(dst, src, (size_t)n);
    dst[n] = '\0';
    return n;
}

// Единый "часовой пояс" мира: 1 единица = 1 метр.
#define T_TILE_SIZE      2.0f    // сторона клетки карты, м
#define T_WALL_HEIGHT    3.2f    // высота потолка, м
#define T_PLAYER_HEIGHT  1.8f    // рост игрока, м (для столкновений)
#define T_MAX_OCCLUDERS  64      // сколько стен учитывать при расчёте теней

#endif // T_COMMON_H
