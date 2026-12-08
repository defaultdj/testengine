// =============================================================================
//  t_jason.h — маленький JSON-парсер для сцен и сохранений
// =============================================================================
//  Полноценный JSON-библиотеки не тянем: нужны только объекты, массивы,
//  строки, числа и bool. Парсер рекурсивный, с ограничением глубины,
//  чтобы битый файл не уронил движок стеком.
//
//  ВАЖНО: это не "правильный" JSON для обмена с сервисами, а внутренний
//  формат. Он намеренно снисходителен: разрешает комментарии // и /* */.
// =============================================================================
#ifndef T_JASON_H
#define T_JASON_H

#include "t_common.h"

typedef enum {
    TJ_NULL = 0,
    TJ_BOOL,
    TJ_NUMBER,
    TJ_STRING,
    TJ_ARRAY,
    TJ_OBJECT,
} TJType;

typedef struct TJValue TJValue;

struct TJValue {
    TJType type;

    bool     b;
    double   num;
    char    *str;          // владелец: освобождается в tj_free

    TJValue **items;       // массив: указатели на элементы
    int       item_count;

    char    **keys;        // объект: ключи
    TJValue **values;      // объект: значения
    int       pair_count;
};

#define TJ_MAX_DEPTH 32

// Разбор строки. Возвращает корень или NULL; в err пишет позицию и причину.
TJValue *tj_parse(const char *text, char *err, int err_cap);
void     tj_free(TJValue *v);

// Доступ к полям
const TJValue *tj_get(const TJValue *obj, const char *key);
int      tj_get_int(const TJValue *obj, const char *key, int def);
double   tj_get_num(const TJValue *obj, const char *key, double def);
bool     tj_get_bool(const TJValue *obj, const char *key, bool def);
const char *tj_get_str(const TJValue *obj, const char *key, const char *def);

const TJValue *tj_at(const TJValue *arr, int index);
int      tj_count(const TJValue *v);

// Запись (простая, без форматирования "в столбик")
// Возвращает длину или -1, если не влезло.
int tj_write(const TJValue *v, char *buf, int cap);

#endif // T_JASON_H
