// =============================================================================
//  t_qmap.c — разбор Quake .map (TrenchBroom) и сборка геометрии брашей
// =============================================================================
//  Две большие части:
//   1) разбор текста .map в структуры (браши, объекты, свойства);
//   2) превращение браша (набор плоскостей) в треугольники для видеокарты.
//
//  Вторая часть — самая хитрая, поэтому объясню по шагам:
//   a) каждая грань задана тремя точками; из них получаем нормаль плоскости
//      и смещение d (уравнение плоскости: dot(n, p) = d);
//   b) вершины браша — точки, где пересекаются ТРИ плоскости сразу.
//      Для каждого набора из трёх плоскостей считаем точку пересечения
//      (это решение системы 3x3) и проверяем, что она не выходит за
//      остальные плоскости браша. Так остаются только настоящие вершины;
//   c) для каждой грани берём вершины, которые на ней лежат, сортируем их
//      по кругу вокруг нормали и режем веером на треугольники.
//
//  Всё это школьная геометрия, но в коде много мелких проверок, потому что
//  три точки могут быть почти на одной прямой (вырожденная плоскость) —
//  делить на ноль нельзя.
// =============================================================================
#include "t_qmap.h"
#include "t_log.h"

#define QEPS 1e-4f        // "почти ноль" для координат
#define QEPS_PLANE 1e-3f

// -----------------------------------------------------------------------------
//  Мелкие помощники для текста
// -----------------------------------------------------------------------------

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

static const char *skip_space(const char *p)
{
    while (*p && is_space(*p)) p++;
    return p;
}

// Прочитать слово до пробела/скобки. Возвращает длину.
static int read_word(const char **pp, char *out, int cap)
{
    const char *p = skip_space(*pp);
    int n = 0;

    while (*p && !is_space(*p) && *p != '(' && *p != ')' && *p != '{' && *p != '}' && *p != '"')
    {
        if (n < cap - 1) out[n++] = *p;
        p++;
    }

    if (n < cap) out[n] = '\0';
    *pp = p;
    return n;
}

// Прочитать число. Возвращает false, если там не число.
static bool read_float(const char **pp, float *out)
{
    const char *p = skip_space(*pp);
    char *end = NULL;
    double v = strtod(p, &end);

    if (end == p) return false;

    *out = (float)v;
    *pp = end;
    return true;
}

// Прочитать слово в кавычках ("classname"). Кавычки внутри можно экранировать.
static bool read_quoted(const char **pp, char *out, int cap)
{
    const char *p = skip_space(*pp);

    if (*p != '"') return false;
    p++;

    int n = 0;
    while (*p && *p != '"')
    {
        if (*p == '\\' && p[1]) p++;      // \" -> "
        if (n < cap - 1) out[n++] = *p;
        p++;
    }

    if (*p == '"') p++;
    out[n] = '\0';
    *pp = p;
    return true;
}

// -----------------------------------------------------------------------------
//  Разбор .map
// -----------------------------------------------------------------------------
//  Разбираем "потоком": идём по тексту и реагируем на {, }, "ключ" "значение"
//  и строки граней. Так парсер не ломается от лишних пробелов и переводов
//  строк, а их в .map очень много.
// -----------------------------------------------------------------------------

// Одна строка грани:
//   ( x y z ) ( x y z ) ( x y z ) MATERIAL  uoffset voffset rotation uscale vscale
// Поддерживаем и вариант Valve 220, где вместо смещений стоят [оси]:
//   ( ... ) ( ... ) ( ... ) MATERIAL [ x y z off ] [ x y z off ] rotation uscale vscale
// Для нас важны только материал и приблизительный масштаб — остальное
// используется как есть или игнорируется.
static bool parse_face(const char **pp, TQFace *face)
{
    const char *p = *pp;

    for (int i = 0; i < 3; i++)
    {
        p = skip_space(p);
        if (*p != '(') return false;
        p++;

        if (!read_float(&p, &face->p[i].x)) return false;
        if (!read_float(&p, &face->p[i].y)) return false;
        if (!read_float(&p, &face->p[i].z)) return false;

        p = skip_space(p);
        if (*p != ')') return false;
        p++;
    }

    if (read_word(&p, face->material, sizeof(face->material)) == 0) return false;

    // Дальше идут параметры текстуры. Их формат бывает разный, поэтому
    // читаем "как получится": если встретили '[', проглатываем до ']'.
    float nums[8] = { 0 };
    int   num_count = 0;

    int guard = 0;
    while (guard++ < 16)
    {
        const char *save = p;
        p = skip_space(p);

        if (*p == '[')
        {
            // Valve 220: две группы осей — пропускаем целиком, но запомним
            // масштаб из последних чисел (он там же, в конце).
            while (*p && *p != ']') p++;
            if (*p == ']') p++;
            continue;
        }

        float v = 0.0f;
        const char *before = p;
        if (!read_float(&p, &v)) { p = before; break; }

        if (num_count < 8) nums[num_count++] = v;

        // Если после числа идёт что-то не числовое и не '[' — параметры кончились
        const char *peek = skip_space(p);
        if (*peek != '[' && *peek != '-' && *peek != '+' && *peek != '.' &&
            !(*peek >= '0' && *peek <= '9'))
        {
            p = peek;
            break;
        }
        (void)save;
    }

    // Стандартный формат: offset_u offset_v rotation scale_u scale_v
    if (num_count >= 5)
    {
        face->u_offset = nums[0];
        face->v_offset = nums[1];
        face->rotation = nums[2];
        face->u_scale  = (nums[3] != 0.0f) ? nums[3] : 1.0f;
        face->v_scale  = (nums[4] != 0.0f) ? nums[4] : 1.0f;
    }
    else
    {
        face->u_offset = 0.0f;
        face->v_offset = 0.0f;
        face->rotation = 0.0f;
        face->u_scale = 1.0f;
        face->v_scale = 1.0f;
    }

    // Защита от деления на ноль в UV
    if (fabsf(face->u_scale) < 1e-4f) face->u_scale = 1.0f;
    if (fabsf(face->v_scale) < 1e-4f) face->v_scale = 1.0f;

    *pp = p;
    return true;
}

// Добавить браш в карту, при необходимости расширив массив.
static bool tqmap_push_brush(TQMap *map, const TQBrush *brush)
{
    if (map->brush_count >= map->brush_cap)
    {
        int cap = map->brush_cap ? map->brush_cap*2 : 256;
        TQBrush *grown = (TQBrush *)realloc(map->brushes, (size_t)cap*sizeof(TQBrush));
        if (!grown) return false;
        map->brushes = grown;
        map->brush_cap = cap;
    }

    map->brushes[map->brush_count++] = *brush;
    return true;
}

// То же для точечных объектов.
static bool tqmap_push_entity(TQMap *map, const TQEntity *ent)
{
    if (map->entity_count >= map->entity_cap)
    {
        int cap = map->entity_cap ? map->entity_cap*2 : 32;
        TQEntity *grown = (TQEntity *)realloc(map->entities, (size_t)cap*sizeof(TQEntity));
        if (!grown) return false;
        map->entities = grown;
        map->entity_cap = cap;
    }

    map->entities[map->entity_count++] = *ent;
    return true;
}

bool tqmap_parse(TQMap *out, char *text, char *err, int err_cap)
{
    if (err && err_cap > 0) err[0] = '\0';
    if (!out) return false;
    memset(out, 0, sizeof(*out));

    if (!text) { if (err) snprintf(err, err_cap, "пустой текст карты"); return false; }

    const char *p = text;

    // Глубина вложенности {}: 0 — вне карты, 1 — браш или объект,
    // 2 — браш внутри объекта worldspawn.
    int depth = 0;

    TQEntity current;        // объект, который сейчас набираем
    memset(&current, 0, sizeof(current));
    bool in_entity = false;

    TQBrush brush;
    memset(&brush, 0, sizeof(brush));
    bool in_brush = false;

    int guard = 0;
    while (*p && guard++ < 2000000)
    {
        p = skip_space(p);
        if (!*p) break;

        if (*p == '{')
        {
            depth++;
            p++;

            if (depth == 1 && !in_entity)
            {
                memset(&current, 0, sizeof(current));
                in_entity = true;
            }
            else if (in_entity)
            {
                // Второй уровень — это всегда браш внутри объекта
                memset(&brush, 0, sizeof(brush));
                in_brush = true;
            }
            continue;
        }

        if (*p == '}')
        {
            depth--;
            p++;

            if (in_brush)
            {
                if (brush.face_count > 0) tqmap_push_brush(out, &brush);

                in_brush = false;
                continue;
            }

            if (in_entity)
            {
                // Закрылся объект. Если у него есть classname и origin —
                // это точечный объект: факел, старт, проп.
                const char *cls = NULL;
                for (int i = 0; i < current.prop_count; i++)
                    if (!strcmp(current.props[i].key, "classname"))
                        cls = current.props[i].value;

                bool is_worldspawn = cls && !strcmp(cls, "worldspawn");

                if (cls && !is_worldspawn) tqmap_push_entity(out, &current);

                // У worldspawn забираем "message" как имя уровня
                if (is_worldspawn)
                {
                    for (int i = 0; i < current.prop_count; i++)
                    {
                        if (!strcmp(current.props[i].key, "message"))
                            snprintf(out->message, sizeof(out->message), "%s", current.props[i].value);
                    }
                }

                memset(&current, 0, sizeof(current));
                in_entity = false;
            }

            if (depth < 0) depth = 0;
            continue;
        }

        if (*p == '"')
        {
            char key[32], value[TQMAP_NAME];
            if (!read_quoted(&p, key, sizeof(key))) { p++; continue; }
            if (!read_quoted(&p, value, sizeof(value))) { p++; continue; }

            if (current.prop_count < TQMAP_MAX_PROPS)
            {
                TQProp *pr = &current.props[current.prop_count++];
                snprintf(pr->key, sizeof(pr->key), "%s", key);
                snprintf(pr->value, sizeof(pr->value), "%s", value);

                if (!strcmp(key, "origin"))
                {
                    int got = sscanf(value, "%f %f %f",
                                     &current.origin.x, &current.origin.y, &current.origin.z);
                    current.has_origin = (got == 3);
                }
            }
            continue;
        }

        if (*p == '(')
        {
            if (in_brush && brush.face_count < TQMAP_MAX_FACES)
            {
                TQFace face;
                memset(&face, 0, sizeof(face));

                if (parse_face(&p, &face))
                {
                    brush.faces[brush.face_count++] = face;
                }
                else
                {
                    // Не смогли разобрать грань — пропускаем строку целиком,
                    // чтобы не зациклиться на одном месте.
                    while (*p && *p != '\n') p++;
                }
            }
            else
            {
                while (*p && *p != '\n') p++;
            }
            continue;
        }

        // Всё остальное (мусор, комментарии //) — до конца строки
        while (*p && *p != '\n') p++;
    }

    if (out->brush_count == 0 && out->entity_count == 0)
    {
        if (err) snprintf(err, err_cap, "в файле не нашлось ни одного браша");
        return false;
    }

    TLOG_INFO("карта .map разобрана: брашей %d, объектов %d%s%s",
              out->brush_count, out->entity_count,
              out->message[0] ? ", имя: " : "", out->message);

    return true;
}

bool tqmap_load(TQMap *out, const char *path, char *err, int err_cap)
{
    if (err && err_cap > 0) err[0] = '\0';

    FILE *f = fopen(path, "rb");
    if (!f)
    {
        if (err) snprintf(err, err_cap, "не открывается файл '%s'", path ? path : "?");
        return false;
    }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > 64*1024*1024)
    {
        fclose(f);
        if (err) snprintf(err, err_cap, "файл карты пустой или слишком большой");
        return false;
    }

    char *buf = (char *)malloc((size_t)size + 1);
    if (!buf)
    {
        fclose(f);
        if (err) snprintf(err, err_cap, "не хватило памяти на файл карты");
        return false;
    }

    size_t got = fread(buf, 1, (size_t)size, f);
    fclose(f);
    buf[got] = '\0';

    bool ok = tqmap_parse(out, buf, err, err_cap);
    free(buf);
    return ok;
}

void tqmap_free(TQMap *map)
{
    if (!map) return;

    free(map->brushes);
    free(map->entities);
    memset(map, 0, sizeof(*map));
}

// -----------------------------------------------------------------------------
//  Геометрия браша
// -----------------------------------------------------------------------------

// Плоскость грани: нормаль и смещение. Нормаль смотрит НАРУЖУ браша
// (в Quake-формате порядок точек такой, что это верно).
static bool face_plane(const TQFace *f, Vector3 *n_out, float *d_out)
{
    // В Quake-формате нормаль = cross(p3-p1, p2-p1) — именно в таком
    // порядке, иначе плоскость смотрит внутрь браша и вся геометрия
    // окажется вывернутой наизнанку.
    Vector3 v1 = Vector3Subtract(f->p[2], f->p[0]);   // p3 - p1
    Vector3 v2 = Vector3Subtract(f->p[1], f->p[0]);   // p2 - p1

    Vector3 n = Vector3CrossProduct(v1, v2);

    float len = Vector3Length(n);
    if (len < QEPS) return false;              // три точки на одной прямой

    n = Vector3Scale(n, 1.0f/len);

    *n_out = n;
    *d_out = Vector3DotProduct(n, f->p[0]);
    return true;
}

int tqmap_brush_points(const TQBrush *brush, Vector3 *out_points)
{
    if (!brush || brush->face_count < 4 || !out_points) return 0;

    Vector3 planes[TQMAP_MAX_FACES];
    float   dist[TQMAP_MAX_FACES];
    int     plane_count = 0;

    for (int i = 0; i < brush->face_count; i++)
    {
        Vector3 n;
        float d;
        if (face_plane(&brush->faces[i], &n, &d))
        {
            planes[plane_count] = n;
            dist[plane_count] = d;
            plane_count++;
        }
    }

    if (plane_count < 4) return 0;

    int point_count = 0;

    // Перебираем все тройки плоскостей
    for (int a = 0; a < plane_count && point_count < TQMAP_MAX_POINTS; a++)
    {
        for (int b = a + 1; b < plane_count && point_count < TQMAP_MAX_POINTS; b++)
        {
            for (int c = b + 1; c < plane_count && point_count < TQMAP_MAX_POINTS; c++)
            {
                // Решаем систему: dot(n_i, p) = d_i для трёх плоскостей
                Vector3 n1 = planes[a], n2 = planes[b], n3 = planes[c];
                Vector3 c23 = Vector3CrossProduct(n2, n3);

                float det = Vector3DotProduct(n1, c23);
                if (fabsf(det) < 1e-6f) continue;      // плоскости параллельны

                Vector3 pnt = Vector3Add(
                    Vector3Add(Vector3Scale(c23, dist[a]),
                               Vector3Scale(Vector3CrossProduct(n3, n1), dist[b])),
                    Vector3Scale(Vector3CrossProduct(n1, n2), dist[c]));

                pnt = Vector3Scale(pnt, 1.0f/det);

                // Точка должна лежать ВНУТРИ всех плоскостей браша.
                // Здесь проверяем только 5 мм допуска, чтобы не терять
                // вершины из-за погрешности float.
                bool inside = true;
                for (int k = 0; k < plane_count; k++)
                {
                    if (Vector3DotProduct(planes[k], pnt) > dist[k] + 5e-3f)
                    {
                        inside = false;
                        break;
                    }
                }
                if (!inside) continue;

                // Дубликаты: три плоскости могут дать ту же точку, что и
                // другая тройка (например, в углу).
                bool dup = false;
                for (int k = 0; k < point_count; k++)
                {
                    if (Vector3DistanceSqr(out_points[k], pnt) < (1e-3f*1e-3f))
                    {
                        dup = true;
                        break;
                    }
                }
                if (dup) continue;

                out_points[point_count++] = pnt;
            }
        }
    }

    return point_count;
}

int tqmap_brush_triangle_count(const TQBrush *brush)
{
    if (!brush) return 0;

    Vector3 pts[TQMAP_MAX_POINTS];
    int n = tqmap_brush_points(brush, pts);

    if (n < 4) return 0;

    int tris = 0;

    for (int f = 0; f < brush->face_count; f++)
    {
        Vector3 nrm;
        float d;
        if (!face_plane(&brush->faces[f], &nrm, &d)) continue;

        int on_face = 0;
        for (int i = 0; i < n; i++)
            if (fabsf(Vector3DotProduct(nrm, pts[i]) - d) < 1e-2f) on_face++;

        if (on_face >= 3) tris += on_face - 2;
    }

    return tris;
}

// Сортировка вершин по кругу вокруг нормали грани: нужно, чтобы
// треугольники не выворачивались "бантом".
static void sort_ring(Vector3 *pts, int n, Vector3 normal)
{
    // Строим базис в плоскости грани
    Vector3 ref = (fabsf(normal.x) > 0.9f) ? (Vector3){ 0, 1, 0 } : (Vector3){ 1, 0, 0 };
    Vector3 u = Vector3CrossProduct(normal, ref);
    float ul = Vector3Length(u);
    if (ul < QEPS) return;
    u = Vector3Scale(u, 1.0f/ul);

    Vector3 v = Vector3CrossProduct(normal, u);

    Vector3 center = { 0 };
    for (int i = 0; i < n; i++) center = Vector3Add(center, pts[i]);
    center = Vector3Scale(center, 1.0f/(float)n);

    // Угол каждой вершины относительно центра
    float angles[TQMAP_MAX_POINTS];
    for (int i = 0; i < n; i++)
    {
        Vector3 r = Vector3Subtract(pts[i], center);
        angles[i] = atan2f(Vector3DotProduct(r, v), Vector3DotProduct(r, u));
    }

    // Простая вставка (вершин мало: максимум 8 у куба)
    for (int i = 1; i < n; i++)
    {
        float ka = angles[i];
        Vector3 kp = pts[i];
        int j = i - 1;
        while (j >= 0 && angles[j] > ka)
        {
            angles[j+1] = angles[j];
            pts[j+1] = pts[j];
            j--;
        }
        angles[j+1] = ka;
        pts[j+1] = kp;
    }
}

int tqmap_brush_build(const TQBrush *brush, float *positions, float *normals,
                      float *uvs, unsigned short *indices,
                      int max_vertices, int max_indices, float tex_tile_meters)
{
    if (!brush || !positions || !normals || !uvs || !indices) return -1;
    if (tex_tile_meters <= 0.01f) tex_tile_meters = 1.0f;

    Vector3 pts[TQMAP_MAX_POINTS];
    int total_points = tqmap_brush_points(brush, pts);
    if (total_points < 4) return 0;

    int vcount = 0;
    int icount = 0;

    for (int f = 0; f < brush->face_count; f++)
    {
        const TQFace *face = &brush->faces[f];

        Vector3 nrm;
        float d;
        if (!face_plane(face, &nrm, &d)) continue;

        // Вершины этой грани
        Vector3 ring[TQMAP_MAX_POINTS];
        int rn = 0;
        for (int i = 0; i < total_points; i++)
        {
            if (fabsf(Vector3DotProduct(nrm, pts[i]) - d) < 1e-2f)
                ring[rn++] = pts[i];
        }
        if (rn < 3) continue;

        sort_ring(ring, rn, nrm);

        // UV: проецируем на две оси, перпендикулярные нормали. Это даёт
        // ровные квадратные плитки на стенах без "растяжки".
        Vector3 uaxis, vaxis;
        if (fabsf(nrm.y) > 0.85f)
        {
            // Пол/потолок: текстурные оси — X и Z мира
            uaxis = (Vector3){ 1, 0, 0 };
            vaxis = (Vector3){ 0, 0, 1 };
        }
        else if (fabsf(nrm.x) > fabsf(nrm.z))
        {
            // Стена вдоль X: оси Z и Y
            uaxis = (Vector3){ 0, 0, 1 };
            vaxis = (Vector3){ 0, 1, 0 };
        }
        else
        {
            // Стена вдоль Z: оси X и Y
            uaxis = (Vector3){ 1, 0, 0 };
            vaxis = (Vector3){ 0, 1, 0 };
        }

        int base = vcount;

        for (int i = 0; i < rn; i++)
        {
            if (vcount + 1 > max_vertices) return -1;

            positions[vcount*3+0] = ring[i].x;
            positions[vcount*3+1] = ring[i].y;
            positions[vcount*3+2] = ring[i].z;

            normals[vcount*3+0] = nrm.x;
            normals[vcount*3+1] = nrm.y;
            normals[vcount*3+2] = nrm.z;

            uvs[vcount*2+0] = Vector3DotProduct(ring[i], uaxis)/tex_tile_meters;
            uvs[vcount*2+1] = Vector3DotProduct(ring[i], vaxis)/tex_tile_meters;

            vcount++;
        }

        // Веер треугольников
        for (int i = 1; i + 1 < rn; i++)
        {
            if (icount + 3 > max_indices) return -1;

            indices[icount++] = (unsigned short)(base);
            indices[icount++] = (unsigned short)(base + i);
            indices[icount++] = (unsigned short)(base + i + 1);
        }
    }

    return vcount;
}
