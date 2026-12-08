// =============================================================================
//  t_jason.c
// =============================================================================
//  Схема владения: разобранное дерево — это несколько независимых блоков,
//  связанных указателями. Каждый узел владеет своими детьми; tj_free
//  освобождает всё рекурсивно. Никаких "копирований по значению" — именно
//  из-за них первая версия ломалась.
// =============================================================================
#include "t_jason.h"

typedef struct {
    const char *p;
    const char *start;
    char *err;
    int   err_cap;
    bool  failed;
} Parser;

static TJValue *parse_value(Parser *ps, int depth);

static void perr(Parser *ps, const char *msg)
{
    if (ps->failed) return;
    ps->failed = true;
    if (ps->err && ps->err_cap > 0)
        snprintf(ps->err, ps->err_cap, "%s (позиция %ld)", msg, (long)(ps->p - ps->start));
}

static void skip_ws(Parser *ps)
{
    for (;;)
    {
        char c = *ps->p;
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') { ps->p++; continue; }
        if (c == '/' && ps->p[1] == '/')
        {
            while (*ps->p && *ps->p != '\n') ps->p++;
            continue;
        }
        if (c == '/' && ps->p[1] == '*')
        {
            ps->p += 2;
            while (*ps->p && !(ps->p[0] == '*' && ps->p[1] == '/')) ps->p++;
            if (*ps->p) ps->p += 2;
            continue;
        }
        break;
    }
}

static TJValue *new_value(TJType t)
{
    TJValue *v = (TJValue *)calloc(1, sizeof(TJValue));
    if (v) v->type = t;
    return v;
}

// Строка в кавычках. Результат — malloc'нутая строка, владелец — вызывающий.
static char *parse_string_raw(Parser *ps)
{
    if (*ps->p != '"') { perr(ps, "ожидалась строка"); return NULL; }
    ps->p++;

    size_t cap = 16;
    size_t len = 0;
    char *out = (char *)malloc(cap);

    if (!out) { perr(ps, "нет памяти"); return NULL; }

    while (*ps->p && *ps->p != '"')
    {
        char c = *ps->p++;

        if (c == '\\' && *ps->p)
        {
            char e = *ps->p++;
            switch (e)
            {
                case 'n':  c = '\n'; break;
                case 't':  c = '\t'; break;
                case 'r':  c = '\r'; break;
                case 'b':  c = '\b'; break;
                case 'f':  c = '\f'; break;
                case '"':  c = '"';  break;
                case '\\': c = '\\'; break;
                case '/':  c = '/';  break;
                default:   c = e;    break;   // \uXXXX не поддерживаем
            }
        }

        if (len + 2 > cap)
        {
            cap *= 2;
            char *no = (char *)realloc(out, cap);
            if (!no) { free(out); perr(ps, "нет памяти"); return NULL; }
            out = no;
        }
        out[len++] = c;
    }

    if (*ps->p != '"') { free(out); perr(ps, "незакрытая строка"); return NULL; }
    ps->p++;

    out[len] = '\0';
    return out;
}

static TJValue *parse_array(Parser *ps, int depth)
{
    ps->p++;  // '['
    TJValue *arr = new_value(TJ_ARRAY);
    if (!arr) { perr(ps, "нет памяти"); return NULL; }

    int cap = 0;

    skip_ws(ps);
    if (*ps->p == ']') { ps->p++; return arr; }

    while (*ps->p)
    {
        if (arr->item_count >= cap)
        {
            cap = cap ? cap*2 : 8;
            TJValue **ni = (TJValue **)realloc(arr->items, sizeof(TJValue *)*(size_t)cap);
            if (!ni) { perr(ps, "нет памяти"); tj_free(arr); return NULL; }
            arr->items = ni;
        }

        TJValue *item = parse_value(ps, depth + 1);
        if (!item) { tj_free(arr); return NULL; }
        arr->items[arr->item_count++] = item;

        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == ']') { ps->p++; return arr; }

        perr(ps, "ожидалась ',' или ']'");
        tj_free(arr);
        return NULL;
    }

    perr(ps, "незакрытый массив");
    tj_free(arr);
    return NULL;
}

static TJValue *parse_object(Parser *ps, int depth)
{
    ps->p++;  // '{'
    TJValue *obj = new_value(TJ_OBJECT);
    if (!obj) { perr(ps, "нет памяти"); return NULL; }

    int cap = 0;

    skip_ws(ps);
    if (*ps->p == '}') { ps->p++; return obj; }

    while (*ps->p)
    {
        skip_ws(ps);
        char *key = parse_string_raw(ps);
        if (!key) { tj_free(obj); return NULL; }

        skip_ws(ps);
        if (*ps->p != ':') { perr(ps, "ожидалось ':'"); free(key); tj_free(obj); return NULL; }
        ps->p++;

        TJValue *val = parse_value(ps, depth + 1);
        if (!val) { free(key); tj_free(obj); return NULL; }

        if (obj->pair_count >= cap)
        {
            cap = cap ? cap*2 : 8;

            char **nk = (char **)realloc(obj->keys, sizeof(char *)*(size_t)cap);
            if (!nk) { perr(ps, "нет памяти"); free(key); tj_free(val); tj_free(obj); return NULL; }
            obj->keys = nk;

            TJValue **nv = (TJValue **)realloc(obj->values, sizeof(TJValue *)*(size_t)cap);
            if (!nv) { perr(ps, "нет памяти"); free(key); tj_free(val); tj_free(obj); return NULL; }
            obj->values = nv;
        }

        obj->keys[obj->pair_count] = key;
        obj->values[obj->pair_count] = val;
        obj->pair_count++;

        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == '}') { ps->p++; return obj; }

        perr(ps, "ожидалась ',' или '}'");
        tj_free(obj);
        return NULL;
    }

    perr(ps, "незакрытый объект");
    tj_free(obj);
    return NULL;
}

static TJValue *parse_value(Parser *ps, int depth)
{
    if (depth > TJ_MAX_DEPTH)
    {
        perr(ps, "слишком глубокая вложенность");
        return NULL;
    }

    skip_ws(ps);

    char c = *ps->p;
    if (!c) { perr(ps, "неожиданный конец файла"); return NULL; }

    if (c == '{') return parse_object(ps, depth);
    if (c == '[') return parse_array(ps, depth);

    if (c == '"')
    {
        char *s = parse_string_raw(ps);
        if (!s) return NULL;
        TJValue *v = new_value(TJ_STRING);
        if (!v) { free(s); perr(ps, "нет памяти"); return NULL; }
        v->str = s;
        return v;
    }

    if (!strncmp(ps->p, "true", 4))  { ps->p += 4; TJValue *v = new_value(TJ_BOOL); if (v) v->b = true;  return v; }
    if (!strncmp(ps->p, "false", 5)) { ps->p += 5; TJValue *v = new_value(TJ_BOOL); if (v) v->b = false; return v; }
    if (!strncmp(ps->p, "null", 4))  { ps->p += 4; return new_value(TJ_NULL); }

    char *end = NULL;
    double d = strtod(ps->p, &end);
    if (end == ps->p) { perr(ps, "не смог разобрать значение"); return NULL; }
    ps->p = end;

    TJValue *v = new_value(TJ_NUMBER);
    if (v) v->num = d;
    return v;
}

TJValue *tj_parse(const char *text, char *err, int err_cap)
{
    if (err && err_cap > 0) err[0] = '\0';
    if (!text) { if (err) snprintf(err, err_cap, "пустой текст"); return NULL; }

    Parser ps = { 0 };
    ps.p = text;
    ps.start = text;
    ps.err = err;
    ps.err_cap = err_cap;

    TJValue *root = parse_value(&ps, 0);
    if (!root) return NULL;

    skip_ws(&ps);
    if (*ps.p)
    {
        perr(&ps, "лишние данные после конца JSON");
        tj_free(root);
        return NULL;
    }
    return root;
}

void tj_free(TJValue *v)
{
    if (!v) return;

    if (v->type == TJ_STRING) free(v->str);

    if (v->type == TJ_ARRAY)
    {
        for (int i = 0; i < v->item_count; i++) tj_free(v->items[i]);
        free(v->items);
    }

    if (v->type == TJ_OBJECT)
    {
        for (int i = 0; i < v->pair_count; i++)
        {
            free(v->keys[i]);
            tj_free(v->values[i]);
        }
        free(v->keys);
        free(v->values);
    }

    free(v);
}

const TJValue *tj_get(const TJValue *obj, const char *key)
{
    if (!obj || obj->type != TJ_OBJECT || !key) return NULL;
    for (int i = 0; i < obj->pair_count; i++)
    {
        if (!strcmp(obj->keys[i], key)) return obj->values[i];
    }
    return NULL;
}

int tj_get_int(const TJValue *obj, const char *key, int def)
{
    const TJValue *v = tj_get(obj, key);
    if (!v || v->type != TJ_NUMBER) return def;
    return (int)llround(v->num);
}

double tj_get_num(const TJValue *obj, const char *key, double def)
{
    const TJValue *v = tj_get(obj, key);
    if (!v || v->type != TJ_NUMBER) return def;
    return v->num;
}

bool tj_get_bool(const TJValue *obj, const char *key, bool def)
{
    const TJValue *v = tj_get(obj, key);
    if (!v) return def;
    if (v->type == TJ_BOOL) return v->b;
    if (v->type == TJ_NUMBER) return v->num != 0.0;
    return def;
}

const char *tj_get_str(const TJValue *obj, const char *key, const char *def)
{
    const TJValue *v = tj_get(obj, key);
    if (!v || v->type != TJ_STRING) return def;
    return v->str;
}

const TJValue *tj_at(const TJValue *arr, int index)
{
    if (!arr || arr->type != TJ_ARRAY) return NULL;
    if (index < 0 || index >= arr->item_count) return NULL;
    return arr->items[index];
}

int tj_count(const TJValue *v)
{
    if (!v) return 0;
    if (v->type == TJ_ARRAY) return v->item_count;
    if (v->type == TJ_OBJECT) return v->pair_count;
    return 0;
}

// --- Запись ------------------------------------------------------------------

static int put(char *buf, int cap, int n, const char *s)
{
    int len = (int)strlen(s);
    if (n + len >= cap) return -1;
    memcpy(buf + n, s, (size_t)len);
    return n + len;
}

static int write_value(const TJValue *v, char *buf, int cap, int n)
{
    if (!v) return put(buf, cap, n, "null");

    switch (v->type)
    {
        case TJ_NULL: return put(buf, cap, n, "null");
        case TJ_BOOL: return put(buf, cap, n, v->b ? "true" : "false");

        case TJ_NUMBER:
        {
            char tmp[64];
            snprintf(tmp, sizeof(tmp), "%.6g", v->num);
            return put(buf, cap, n, tmp);
        }

        case TJ_STRING:
        {
            n = put(buf, cap, n, "\"");
            if (n < 0) return -1;
            for (const char *s = v->str; s && *s; s++)
            {
                char tmp[8];
                unsigned char c = (unsigned char)*s;
                if (c == '"')       { tmp[0]='\\'; tmp[1]='"';  tmp[2]='\0'; }
                else if (c == '\\') { tmp[0]='\\'; tmp[1]='\\'; tmp[2]='\0'; }
                else if (c == '\n') { tmp[0]='\\'; tmp[1]='n';  tmp[2]='\0'; }
                else if (c == '\r') { tmp[0]='\\'; tmp[1]='r';  tmp[2]='\0'; }
                else if (c == '\t') { tmp[0]='\\'; tmp[1]='t';  tmp[2]='\0'; }
                else { tmp[0] = (char)c; tmp[1] = '\0'; }
                n = put(buf, cap, n, tmp);
                if (n < 0) return -1;
            }
            return put(buf, cap, n, "\"");
        }

        case TJ_ARRAY:
        {
            n = put(buf, cap, n, "[");
            if (n < 0) return -1;
            for (int i = 0; i < v->item_count; i++)
            {
                if (i) { n = put(buf, cap, n, ","); if (n < 0) return -1; }
                n = write_value(v->items[i], buf, cap, n);
                if (n < 0) return -1;
            }
            return put(buf, cap, n, "]");
        }

        case TJ_OBJECT:
        {
            n = put(buf, cap, n, "{");
            if (n < 0) return -1;
            for (int i = 0; i < v->pair_count; i++)
            {
                if (i) { n = put(buf, cap, n, ","); if (n < 0) return -1; }
                n = put(buf, cap, n, "\"");
                if (n < 0) return -1;
                n = put(buf, cap, n, v->keys[i]);
                if (n < 0) return -1;
                n = put(buf, cap, n, "\":");
                if (n < 0) return -1;
                n = write_value(v->values[i], buf, cap, n);
                if (n < 0) return -1;
            }
            return put(buf, cap, n, "}");
        }

        default: return put(buf, cap, n, "null");
    }
}

int tj_write(const TJValue *v, char *buf, int cap)
{
    if (!buf || cap <= 0) return -1;
    int n = write_value(v, buf, cap, 0);
    if (n < 0) { buf[cap - 1] = '\0'; return -1; }
    buf[n] = '\0';
    return n;
}
