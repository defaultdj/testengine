// =============================================================================
//  t_npc.c — модели людей: загрузка, стойка на полу, поворот к игроку
// =============================================================================
#include "t_npc.h"
#include "t_log.h"
#include "t_math.h"
#include "t_render.h"
#include "rlgl.h"

#include <string.h>

// -----------------------------------------------------------------------------
//  Роли -> имена файлов
// -----------------------------------------------------------------------------
//  Имя файла — это РОЛЬ, а не конкретный человек: две травницы в разных
//  комнатах рисуются одной моделью. Добавили третьего торговца в карту —
//  ничего не грузится заново.
static const struct { const char *id; const char *file; } g_roles[] = {
    { "травница", "npc_herbalist" },
    { "торговец", "npc_merchant"  },
    { "стражник", "npc_guard"     },
};

static const int g_role_count = (int)(sizeof(g_roles)/sizeof(g_roles[0]));

// -----------------------------------------------------------------------------
//  Мелочи
// -----------------------------------------------------------------------------
static bool file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

// Проверка «похоже на glTF-контейнер»: первые четыре байта — "glTF".
// Настоящий raylib на битом файле вернёт пустую модель и напишет в лог; нам
// достаточно не звать его вовсе, чтобы лог не пугался зря.
static bool looks_like_glb(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    unsigned char magic[4] = { 0 };
    size_t got = fread(magic, 1, 4, f);
    fclose(f);

    return got == 4 && magic[0] == 'g' && magic[1] == 'l' && magic[2] == 'T' && magic[3] == 'F';
}

// -----------------------------------------------------------------------------
//  Рост по телу, а не по шляпе
// -----------------------------------------------------------------------------
//  Зачем это нужно. Модель может быть выше головы из-за шляпы, короны,
//  рогов или гребня: тело 1.8 м, а габариты 2.7. Если масштаб считать по
//  полной высоте, до человеческого роста сжимается шляпа, а тело
//  становится 1.2 м — на экране гном.
//
//  Поэтому делим модель на горизонтальные слои по 10 см и ищем верхний
//  слой, где модель ещё ШИРОКАЯ. Всё, что выше и при этом узкое, — шляпа,
//  корона, рога. Это эвристика, но она не требует правки файлов и работает
//  для любой модели: у обычного человека последний широкий слой и есть
//  макушка, и результат совпадает с полной высотой.
float tnpc_body_height(const Mesh *meshes, int mesh_count, float fallback)
{
    if (!meshes || mesh_count <= 0) return fallback;

    const float step = 0.10f;
    const int   max_layers = 512;

    float top = 0.0f;

    for (int m = 0; m < mesh_count; m++)
        if (meshes[m].vertexCount > 0 && meshes[m].vertices)
            for (int v = 0; v < meshes[m].vertexCount; v++)
            {
                float y = meshes[m].vertices[v*3 + 1];
                if (y > top) top = y;
            }

    if (top < 0.2f) return fallback;

    int layers = (int)(top/step) + 1;
    if (layers > max_layers) layers = max_layers;

    // Ширина каждого слоя по X и Z: шляпа узкая в обеих осях, плечи — нет.
    typedef struct { float minx, maxx, minz, maxz; bool any; } Layer;

    Layer *ls = (Layer *)calloc((size_t)layers, sizeof(Layer));
    if (!ls) return fallback;

    for (int m = 0; m < mesh_count; m++)
    {
        if (!meshes[m].vertices) continue;

        for (int v = 0; v < meshes[m].vertexCount; v++)
        {
            float x = meshes[m].vertices[v*3 + 0];
            float y = meshes[m].vertices[v*3 + 1];
            float z = meshes[m].vertices[v*3 + 2];

            int l = (int)(y/step);
            if (l < 0) l = 0;
            if (l >= layers) l = layers - 1;
            if (y < 0.0f) continue;

            Layer *L = &ls[l];
            if (!L->any) { L->minx = L->maxx = x; L->minz = L->maxz = z; L->any = true; }
            else
            {
                if (x < L->minx) L->minx = x;
                if (x > L->maxx) L->maxx = x;
                if (z < L->minz) L->minz = z;
                if (z > L->maxz) L->maxz = z;
            }
        }
    }

    // Самая широкая точка модели — обычно плечи или подол халата.
    float widest = 0.0f;
    for (int l = 0; l < layers; l++)
        if (ls[l].any)
        {
            float w = (ls[l].maxx - ls[l].minx) + (ls[l].maxz - ls[l].minz);
            if (w > widest) widest = w;
        }

    if (widest < 0.05f) { free(ls); return fallback; }

    // Идём сверху вниз: первый слой, который ещё широкий, и есть тело.
    float body = fallback;
    for (int l = layers - 1; l >= 0; l--)
    {
        if (!ls[l].any) continue;

        float w = (ls[l].maxx - ls[l].minx) + (ls[l].maxz - ls[l].minz);
        if (w >= widest*TNPC_BODY_WIDTH_RATIO) { body = (float)(l + 1)*step; break; }
    }

    free(ls);

    if (body < 0.8f) body = fallback;      // защита от вырожденных моделей
    if (body > top)  body = top;

    return body;
}

// -----------------------------------------------------------------------------
//  Загрузка одной роли
// -----------------------------------------------------------------------------
// -----------------------------------------------------------------------------
//  Без текстуры — не белый
// -----------------------------------------------------------------------------
//  Модели Quaternius раскрашены МАТЕРИАЛАМИ (кожа, ткань, волосы), а
//  текстуры в файле нет вовсе. Наш шейдер умножает цвет на текстуру, и с
//  «нет текстуры» человек становится белым прямоугольником — именно это и
//  случалось с пропами (см. t_asset.c и серую заглушку там).
//
//  Для человека серая заглушка тоже плоха: получится статуя. Поэтому если
//  материалам нечем показать цвет, подставляем МЯГКУЮ ТКАНЕВУЮ заглушку
//  (лёгкое плетение, почти белое). Цвет материала умножится на неё — и
//  человек будет в своей одежде, только чуть «шершавой», как в старых
//  играх. Никаких файлов: текстура генерируется один раз в памяти.
static Texture2D cloth_texture(void)
{
    static Texture2D cached = { 0 };
    if (cached.id > 0) return cached;

#if !defined(TENGINE_STUB_GL)
    Image img = GenImageColor(16, 16, (Color){ 236, 233, 228, 255 });

    // Очень слабое плетение: 3% темнее по сетке. Не видно вблизи, но
    // убирает «пластиковую» плоскость и не спорит с цветом материала.
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            if (((x + y) & 3) == 0)
                ImageDrawPixel(&img, x, y, (Color){ 224, 221, 215, 255 });

    cached = LoadTextureFromImage(img);
    UnloadImage(img);
#endif

    return cached;
}

// -----------------------------------------------------------------------------
//  Выкинуть то, что висит в воздухе
// -----------------------------------------------------------------------------
//  В наборах к телу часто приложен реквизит: меч, посох, лук. Он лежит
//  отдельным узлом и НЕ привязан к скелету — поэтому, когда человек
//  анимируется, реквизит остаётся на месте, а тело уезжает из-под него.
//  На экране это выглядит как меч, летящий рядом с человеком.
//
//  Правило простое и работает для любого набора, без знания имён узлов:
//  привязан к скелету — часть тела, не привязан — реквизит. У этих моделей
//  всё тело на скелете (у меча из Medieval ноль костей, у тела — 20).
//
//  Защита: если в модели нет НИ ОДНОГО меша на скелете (человек без
//  анимаций), не трогаем ничего — иначе останется пустой файл.
//
//  Меши копируются в начало массива, и вместе с ними — meshMaterial
//  (это НОМЕР материала для меша, а не узел). Выброшенные меши освобождаем.
static int drop_loose_meshes(Model *model)
{
    if (!model || model->meshCount <= 1) return 0;

    int skinned = 0;
    for (int i = 0; i < model->meshCount; i++)
        if (model->meshes[i].boneCount > 0) skinned++;

    if (skinned == 0) return 0;     // ни одного меша на скелете — не трогаем

    int keep = 0, dropped = 0;

    for (int i = 0; i < model->meshCount; i++)
    {
        if (model->meshes[i].boneCount <= 0)
        {
            UnloadMesh(model->meshes[i]);
            dropped++;
            continue;
        }

        if (keep != i)
        {
            model->meshes[keep] = model->meshes[i];
            if (model->meshMaterial) model->meshMaterial[keep] = model->meshMaterial[i];
        }

        keep++;
    }

    // Выброшенные ячейки в конце массива нельзя освобождать повторно:
    // мы уже сделали UnloadMesh, обнуляем счётчик мешей.
    model->meshCount = keep;

    return dropped;
}

// Камера кадра, восстановленная из матрицы вида rlgl.
//
//  Зачем: rlgl матрицу вида знает, а Camera3D — нет. Позиция камеры —
//  это -R^T*t, то есть минус последний столбец поворотной части. Угол
//  обзора и высота экрана берутся оттуда же, где их видит кадр.
static Camera3D rl_camera(void)
{
    Camera3D cam = { 0 };
    cam.fovy = 60.0f;
    cam.projection = CAMERA_PERSPECTIVE;
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };

    Matrix view = rlGetMatrixModelview();

    // Матрица вида у raylib — row-major, m12..m14 это перенос.
    cam.position = (Vector3){ -view.m12, -view.m13, -view.m14 };
    cam.target = (Vector3){ cam.position.x, cam.position.y, cam.position.z - 1.0f };

    return cam;
}

static void load_role(TNpcSet *set, int slot, const char *file)
{
    TNpcModel *m = &set->roles[slot];

    memset(m, 0, sizeof(*m));
    m->idle_index = -1;

    snprintf(m->role_name, sizeof(m->role_name), "%s", file);

    char path[900];
    snprintf(path, sizeof(path), "%s/models/%s.glb", set->asset_dir, file);

    if (!file_exists(path) || !looks_like_glb(path))
    {
        // Файла нет — НЕ ошибка. Игра запустится, NPC нарисуется кубиками.
        TLOG_WARN("модель NPC '%s' не найдена — рисую фигуру из кубиков", path);
        m->bounds.min = (Vector3){ -0.3f, 0.0f, -0.25f };
        m->bounds.max = (Vector3){  0.3f, 1.75f, 0.25f };
        m->height = 1.75f;
        m->body_height = 1.75f;
        m->scale  = 1.0f;
        return;
    }

    m->model = LoadModel(path);

    if (m->model.meshCount <= 0)
    {
        // В тестах raylib — заглушка: она glTF не читает ВООБЩЕ и всегда
        // отдаёт пустую модель. Кричать ERROR тут — обманывать себя:
        // настоящая ли это поломка, по тестам не видно.
#if defined(TENGINE_STUB_GL)
        TLOG_INFO("NPC '%s': в тестах модель не читается (заглушка raylib)", path);
#else
        TLOG_ERROR("модель NPC '%s' не разобралась", path);
#endif
        m->bounds.min = (Vector3){ -0.3f, 0.0f, -0.25f };
        m->bounds.max = (Vector3){  0.3f, 1.75f, 0.25f };
        m->height = 1.75f;
        m->body_height = 1.75f;
        m->scale  = 1.0f;
        return;
    }

    m->loaded = true;

    // Шейдер игры всем материалам человека.
    //
    //  Без этого не работали ДВЕ вещи сразу: пикселизация лица (её uniform'ы
    //  есть только в нашем шейдере) и туман с факелами на людях. Материалы
    //  после LoadModel несут встроенный шейдер raylib, и подмена «на лету»
    //  в tnpc_draw включает не нашу программу, а штатную.
    if (set->world_shader && set->world_shader->id > 0)
    {
        for (int i = 0; i < m->model.materialCount; i++)
        {
            if (!m->model.materials[i].shader.id)
                m->model.materials[i].shader = *set->world_shader;

            m->model.materials[i].shader = *set->world_shader;
        }
    }
    else
    {
        TLOG_WARN("NPC '%s': шейдер игры не передан — лица не пикселизуются", file);
    }

    // Шея: выше неё всё крутится как голова (голова + волосы + шляпа).
    m->neck_y = tnpc_neck_height(&m->model);

    m->neck_pivot = (Vector3){ 0.0f, m->neck_y, 0.0f };

    // Центр головы и её высота — для экранного квадрата с пикселями.
    // Голова = всё выше шеи, значит её верх — верх модели, а низ — шея.
    m->head_height = m->height - m->neck_y;

    if (m->head_height < 0.12f) m->head_height = 0.12f;

    m->head_center = (Vector3){ 0.0f, (m->neck_y + m->height)*0.5f, 0.0f };

    // Локации uniform'ов поворота головы. Ищем ПОСЛЕ подмены шейдера.
    {
        Shader sh = (m->model.materialCount > 0) ? m->model.materials[0].shader
                                                 : (Shader){ 0 };

        if (sh.id > 0 && sh.locs)
        {
            m->loc_turn = GetShaderLocation(sh, "headTurn");
            m->loc_cut  = GetShaderLocation(sh, "headCut");
            m->loc_mask = GetShaderLocation(sh, "headMask");
            m->locs_ready = true;
        }
    }

    // Реквизит (меч, посох) не привязан к скелету и «летает» рядом —
    // выбрасываем до того, как считать габариты.
    {
        int dropped = drop_loose_meshes(&m->model);

        if (dropped)
            TLOG_INFO("NPC '%s': выброшено узлов вне скелета: %d", file, dropped);
    }

    // Материалы без текстуры получают тканевую заглушку, иначе человек
    // белый: наш шейдер умножает цвет на текстуру, а «нет текстуры» —
    // это и есть белый.
    {
        Texture2D cloth = cloth_texture();
        int fixed = 0;

        for (int i = 0; i < m->model.materialCount; i++)
        {
            if (!m->model.materials[i].maps) continue;

            Texture2D *map = &m->model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;

            if (map->id == 0 && cloth.id > 0)
            {
                *map = cloth;
                fixed++;
            }
        }

        if (fixed) TLOG_INFO("NPC '%s': %d материалов без текстуры — подставлено плетение",
                             file, fixed);
    }

    // Габариты нужны, чтобы поставить человека НА ПОЛ, а не подвесить в
    // воздухе: у моделей из разных наборов ноль модели где-то в середине.
    m->bounds = GetModelBoundingBox(m->model);
    m->height = m->bounds.max.y - m->bounds.min.y;
    if (m->height < 0.2f) m->height = 1.75f;      // защита от пустых габаритов

    // Приводим к человеческому росту. Модели из набора сделаны «на глаз»
    // и рядом с игроком (глаза на 1.62) выглядят великанами.
    //
    // Масштаб считается по РОСТУ ТЕЛА, а не по габаритам: иначе высокая
    // шляпа считается ростом, и тело сжимается до гнома (подробно в
    // tnpc_body_height).
    m->body_height = tnpc_body_height(m->model.meshes, m->model.meshCount, m->height);
    m->scale = TNPC_TARGET_HEIGHT/m->body_height;

    // Одеваем модель в её собственную стойку СРАЗУ, до первого кадра.
    //
    // Зачем: копии вершин для скелетной анимации (animVertices) создаются
    // только в первое обновление анимации. До этого на экране T-поза —
    // человек с раскинутыми руками. Один кадр не виден, но в сохранённом
    // скриншоте или при загрузке с паузой он есть.
    if (m->has_anim && m->anims && m->idle_index >= 0)
        UpdateModelAnimation(m->model, m->anims[m->idle_index], 0.0f);
    if (m->scale < 0.5f) m->scale = 0.5f;
    if (m->scale > 1.6f) m->scale = 1.6f;

    // Анимация «стоять». Ищем по имени: в CC0-наборе она называется idle,
    // но у других моделей может быть Idle или character_idle — не угадываем,
    // а ищем подстроку без учёта регистра.
    int count = 0;
    ModelAnimation *anims = LoadModelAnimations(path, &count);

    if (anims && count > 0)
    {
        m->has_anim = true;

        for (int i = 0; i < count; i++)
        {
            char lower[32];
            int n = 0;
            for (const char *c = anims[i].name; *c && n < 31; c++)
                lower[n++] = (char)((*c >= 'A' && *c <= 'Z') ? *c + 32 : *c);
            lower[n] = '\0';

            if (strstr(lower, "idle") || strstr(lower, "stand"))
            {
                m->idle_index = i;
                break;
            }
        }

        if (m->idle_index < 0) m->idle_index = 0;   // нет idle — берём первую

        m->anim_count = count;
        m->anims = anims;

        TLOG_INFO("NPC '%s': анимаций %d, играю «%s»", file, count,
                  anims[m->idle_index].name);
    }
    else
    {
        // Анимаций нет — и это нормально. Модель просто стоит.
        TLOG_INFO("NPC '%s': без анимаций, стоит неподвижно", file);
    }

    TLOG_INFO("NPC '%s': габариты %.2f, рост тела %.2f -> %.2f, мешей %d", file,
              (double)m->height, (double)m->body_height,
              (double)(m->body_height*m->scale), m->model.meshCount);
}

// -----------------------------------------------------------------------------
//  Инициализация
// -----------------------------------------------------------------------------
// Где у модели шея: высота, выше которой начинается голова.
//
//  Всё, что выше этой плоскости, крутится вместе — голова, волосы, шляпа.
//  Так сделано после двух неудач:
//
//   * крутили один меш — поехала ОДНА ШЛЯПА, потому что шляпа и голова
//     лежат в файле разными мешами;
//   * красили вершины по маске в шейдере — мозаика ложилась на шею и
//     воротник.
//
//  Высоту берём по геометрии, а не по имени: шея — это самое узкое место
//  в верхней половине модели. Идём слоями по 1 см снизу вверх и ищем
//  минимум ширины выше середины роста. У человека там всегда шея: уже неё
//  ничего нет ни в плечах, ни в голове.
float tnpc_neck_height(const Model *model)
{
    if (!model || model->meshCount <= 0) return 0.0f;

    float ymin = 1e9f, ymax = -1e9f;

    for (int i = 0; i < model->meshCount; i++)
    {
        const Mesh *m = &model->meshes[i];
        if (!m->vertices || m->vertexCount <= 0) continue;

        for (int v = 0; v < m->vertexCount; v++)
        {
            float y = m->vertices[v*3 + 1];
            if (y < ymin) ymin = y;
            if (y > ymax) ymax = y;
        }
    }

    if (ymax - ymin < 0.3f) return 0.0f;

    const float step = 0.01f;

    float best_y = ymax - (ymax - ymin)*0.12f;
    float best_w = 1e9f;

    // Срез строим ПО ТРЕУГОЛЬНИКАМ, а не по вершинам.
    //
    //  Считать «ширину вершин в слое» нельзя: грани у моделей крупные, и
    //  шея представлена парой вершин, между которыми 15 см. Слой между ними
    //  пустой, и поиск «самого узкого слоя» находил либо талию (1.04 м),
    //  либо макушку (1.89 м) — оба раза мимо.
    //
    //  Пересечение треугольника с горизонтальной плоскостью даёт точный
    //  срез: где тело в этом месте реально начинается и кончается.
    // Диапазон поиска: от 68% до 88% роста.
    //
    //  Ниже 68% — талия, она тоже узкая (искали и находили её).
    //  Выше 88% — макушка и кончик шляпы: на настоящих файлах «самое узкое
    //  место» оказывалось ровно кончиком шляпы (ширина 1.6 см на 2.04 м).
    //  Между ними лежит шея — единственное узкое место над плечами.
    for (float y = ymin + (ymax - ymin)*0.68f;
         y < ymin + (ymax - ymin)*0.88f; y += step)
    {
        float lo = 1e9f, hi = -1e9f;

        for (int i = 0; i < model->meshCount; i++)
        {
            const Mesh *m = &model->meshes[i];
            if (!m->vertices) continue;

            int tris = m->indices ? m->triangleCount : (m->vertexCount/3);

            for (int t = 0; t < tris; t++)
            {
                float p[3][3];

                for (int k = 0; k < 3; k++)
                {
                    int idx = m->indices ? (int)m->indices[t*3 + k] : (t*3 + k);
                    if (idx < 0 || idx >= m->vertexCount) { idx = 0; }

                    p[k][0] = m->vertices[idx*3 + 0];
                    p[k][1] = m->vertices[idx*3 + 1];
                    p[k][2] = m->vertices[idx*3 + 2];
                }

                // Пересечение каждой стороны с плоскостью y.
                for (int k = 0; k < 3; k++)
                {
                    const float *a = p[k];
                    const float *b = p[(k + 1) % 3];

                    if ((a[1] - y)*(b[1] - y) > 0.0f) continue;   // сторона не пересекает
                    if (fabsf(a[1] - b[1]) < 1e-6f) continue;     // сторона лежит в плоскости

                    float f = (y - a[1])/(b[1] - a[1]);
                    float x = a[0] + (b[0] - a[0])*f;

                    if (x < lo) lo = x;
                    if (x > hi) hi = x;
                }
            }
        }

        if (lo > hi) continue;

        float w = hi - lo;

        if (w < best_w) { best_w = w; best_y = y; }
    }

    return best_y;
}

void tnpc_init(TNpcSet *set, const char *asset_dir, const Shader *world_shader)
{
    if (!set) return;

    memset(set, 0, sizeof(*set));
    set->world_shader = world_shader;

    if (asset_dir) snprintf(set->asset_dir, sizeof(set->asset_dir), "%s", asset_dir);

    int loaded = 0;

    for (int i = 0; i < g_role_count && i < TNPC_MAX_ROLES; i++)
    {
        load_role(set, i, g_roles[i].file);
        set->count++;
        if (set->roles[i].loaded) loaded++;
    }

    TLOG_INFO("NPC: ролей %d, моделей загружено %d, треугольников %d",
              set->count, loaded, tnpc_triangle_count(set));

#if defined(TENGINE_STUB_GL)
    // В тестах модели не читаются по определению — не пугаем красным.
    if (loaded == 0) TLOG_INFO("NPC: в тестах модели не читаются (заглушка raylib)");
#else
    if (loaded == 0)
        TLOG_ERROR("ни одна модель NPC не загрузилась — люди будут из кубиков");
#endif
}

// -----------------------------------------------------------------------------
//  Анимация и поворот
// -----------------------------------------------------------------------------
void tnpc_update(TNpcSet *set, float dt)
{
    if (!set) return;

    set->time += dt;

    for (int i = 0; i < set->count; i++)
    {
        TNpcModel *m = &set->roles[i];
        if (!m->loaded || !m->has_anim) continue;
        if (!m->anims || m->idle_index < 0 || m->idle_index >= m->anim_count) continue;

        ModelAnimation *a = &m->anims[m->idle_index];

        // Ноль кадров бывает у битых клипов — делить на него нельзя.
        int frames = (a->keyframeCount > 1) ? a->keyframeCount : 1;

        m->anim_time += dt * 24.0f;                   // клипы записаны в 24 к/с

        while (m->anim_time >= (float)frames) m->anim_time -= (float)frames;
        if (m->anim_time < 0.0f) m->anim_time = 0.0f;

        // Анимации у всех экземпляров одной модели общие: обновляем модель
        // ОДИН раз на роль, а не на каждого NPC. Восемь травниц — одно
        // обновление скелета за кадр, а не восемь.
        UpdateModelAnimation(m->model, *a, m->anim_time);
    }
}

// Куда смотреть, чтобы глядеть на игрока.
//
// ГЛАВНОЕ, ЧТО ЗДЕСЬ НАДО ЗНАТЬ: куда смотрит сама модель.
//
//  У камеры raylib «вперёд» — это -Z, и рука так и тянется написать
//  yaw = atan2(dx, -dz). Для этих моделей это НЕВЕРНО: у них лицо в +Z.
//
//  Проверено по геометрии, а не на глаз: у текущих моделей (Quaternius)
//  центр ступней сдвинут вперёд, в +Z — на 12–18 см от центра тела, а
//  носки длиннее пятки. Лицо там же, где носки. `make model-info` печатает
//  эту строку для любого файла.
//
//  Поворот вокруг Y на угол yaw переводит +Z в (sin yaw, 0, cos yaw).
//  Значит нужен угол, при котором это направление смотрит на игрока:
//      yaw = atan2(dx, dz)
//  Игрок строго впереди по +Z (dz > 0) -> yaw = 0, поворачивать не надо.
//  Игрок слева (dx < 0) -> угол отрицательный. Проверено тестами: человек
//  смотрит НА игрока, а не спиной к нему.
//
//  Если однажды придёт модель, сделанная лицом в -Z, — достаточно поменять
//  знак в этой одной функции, а не искать поворот по всей игре.
float tnpc_yaw_towards(Vector3 npc_pos, Vector3 player_pos)
{
    float dx = player_pos.x - npc_pos.x;
    float dz = player_pos.z - npc_pos.z;

    // Игрок стоит ровно на месте NPC (бывает при телепорте): любое
    // направление даст мусор, angle 0 — безопасный выбор.
    if (fabsf(dx) < 1e-5f && fabsf(dz) < 1e-5f) return 0.0f;

    return atan2f(dx, dz);
}

// -----------------------------------------------------------------------------
//  Рисование
// -----------------------------------------------------------------------------
static void draw_fallback_person(Vector3 pos, float yaw, Color cloth, Color skin)
{
    // Заглушка тех же габаритов, что и настоящая модель: ноги, туловище,
    // голова. Поворот учитываем вручную — кубики рисуются осевыми, и без
    // этого человек всегда смотрел бы в одну сторону.
    float s = sinf(yaw), c = cosf(yaw);

    // «Вперёд» у человека: при нулевом повороте (0, +1) = +Z — так же,
    // как у настоящих моделей из набора (см. tnpc_yaw_towards).
    float fx = s, fz = c;

    Vector3 legs  = { pos.x, pos.y + 0.45f, pos.z };
    Vector3 torso = { pos.x, pos.y + 1.20f, pos.z };
    Vector3 head  = { pos.x, pos.y + 1.62f, pos.z };

    // Нос — короткий кубик вперёд: видно, куда человек смотрит.
    Vector3 nose = { pos.x + fx*0.17f, pos.y + 1.62f, pos.z + fz*0.17f };

    DrawCube(legs, 0.36f, 0.90f, 0.30f,
             (Color){ cloth.r*7/10, cloth.g*7/10, cloth.b*7/10, 255 });
    DrawCube(torso, 0.50f, 0.66f, 0.32f, cloth);
    DrawCube(head, 0.28f, 0.28f, 0.28f, skin);
    DrawCube(nose, 0.08f, 0.08f, 0.10f, skin);
}

Matrix tnpc_model_matrix(const TNpcModel *role, Vector3 position, float yaw)
{
    if (!role) return MatrixIdentity();

    float sc = role->scale > 0.01f ? role->scale : 1.0f;

    // Сжимаем ВОКРУГ НОГ, а не вокруг нуля модели: низ модели при масштабе
    // уехал бы вниз тем сильнее, чем больше масштаб, и человек оказался бы
    // по колено в полу. Поэтому поднимаем на -min.y*scale ДО сжатия —
    // тогда ноги остаются на нуле и сжатие их не трогает.
    float lift = -role->bounds.min.y*sc;

    // ВНИМАНИЕ НА ПОРЯДОК. В raymath матрицы умножены как «строка на
    // матрицу»: MatrixMultiply(A, B) применяет СНАЧАЛА A, потом B.
    // Значит «масштаб, поворот, перенос» пишется как (Scale * Rotate) * Translate.
    //
    // Если написать наоборот, привычным для OpenGL способом
    // (Translate * Rotate) * Scale, то перенос ТОЖЕ умножится на масштаб:
    // NPC с масштабом 0.83 встанет не там, где стоит по карте, а ближе к
    // началу координат. Ошибка тихая — видна только по «человек не на
    // своём месте», и то не всегда.
    return MatrixMultiply(
        MatrixMultiply(MatrixScale(sc, sc, sc),
                       MatrixRotateY(yaw)),
        MatrixTranslate(position.x, position.y + lift, position.z));
}

void tnpc_draw(TNpcSet *set, const TNpcModel *role,
               Vector3 position, float yaw, Color cloth, Color skin,
               float head_yaw, const Camera3D *cam)
{
    if (!set) return;

    if (!role || !role->loaded)
    {
        draw_fallback_person(position, yaw, cloth, skin);
        return;
    }

    Matrix mat = tnpc_model_matrix(role, position, yaw);

    // Про пиксели здесь ничего: пятно рисуется отдельно по готовому кадру
    // (см. t_cctv.h). Модель о нём не знает — лицо закрывают НА кадре, а не
    // красят в меше.

    // ПОЧЕМУ НЕ DrawMesh, А ВРУЧНУЮ.
    //
    //  Обычный DrawMesh рисует массив вершин из GPU — это СТАТИЧЕСКАЯ поза,
    //  та, что записана в файле. Анимация idle живёт в двух местах:
    //
    //    * в model.boneMatrices — обновляет tnpc_update один раз на роль;
    //    * в mesh.animVertices — позы вершин, посчитанные на CPU.
    //
    //  Рисуя VBO напрямую, мы бы показывали статую, которая «дышит» только
    //  в памяти. Поэтому отдаём вершины из animVertices, если они есть.
    //
    //  Цена: у модели 3152 вершины, поток вершин на каждого человека.
    //  Дешевле только один раз на всех — но тогда все травницы дышат
    //  синхронно. Асинхронность стоит намного дороже (свой скелет на
    //  каждого), поэтому берём этот вариант: он простой и на 10-20
    //  человек остаётся в пределах «ничего не заметно».
    // Те же матрицы, что передаёт raylib в DrawMesh: без них шейдер
    // нарисует человека в начале координат или совсем без текстуры.
    Matrix matModel = MatrixMultiply(mat, rlGetMatrixTransform());
    Matrix mvp = MatrixMultiply(MatrixMultiply(matModel, rlGetMatrixModelview()),
                                rlGetMatrixProjection());

    // Насколько голова повёрнута относительно тела. Знак: матрица модели
    // уже повёрнута на yaw, значит доворот головы — это разница между
    // «куда смотреть» и yaw, приведённая к -π..π.
    float head_turn_rad = head_yaw - yaw;

    while (head_turn_rad >  3.14159265f) head_turn_rad -= 6.28318531f;
    while (head_turn_rad < -3.14159265f) head_turn_rad += 6.28318531f;

    // Доворот больше 75° — это уже не шея, а вывернутая голова. Ограничиваем:
    // лучше человек посмотрит чуть мимо, чем как сова.
    const float max_turn = 1.31f;      // 75°
    if (head_turn_rad >  max_turn) head_turn_rad =  max_turn;
    if (head_turn_rad < -max_turn) head_turn_rad = -max_turn;

    // Точка вращения — шея: нижняя граница головы.
    // Точка вращения — основание головы (кость Head), по центру головы.
    // Не (0,0,0): у моделей голова чуть впереди и вбок, и вращение вокруг
    // начала координат уводило бы лицо в сторону.
    // Точка вращения — шея. Не (0,0,0): тогда голова крутилась бы вокруг
    // пола и уезжала в сторону.
    Vector3 head_pivot = role->neck_pivot;

    if (role->neck_y <= 0.05f) head_turn_rad = 0.0f;

    // Поворот вокруг шеи. Матрица считается ОДИН раз на человека, её
    // получает шейдер: вершины выше шеи крутятся, остальные стоят.
    Matrix head_turn = MatrixMultiply(
        MatrixMultiply(MatrixTranslate(head_pivot.x, head_pivot.y, head_pivot.z),
                       MatrixRotateY(head_turn_rad)),
        MatrixTranslate(-head_pivot.x, -head_pivot.y, -head_pivot.z));

    for (int k = 0; k < role->model.meshCount; k++)
    {
        int mi = role->model.meshMaterial ? role->model.meshMaterial[k] : 0;
        Material material = role->model.materials[mi];

        Mesh m = role->model.meshes[k];

        // Модели из набора помечены в файле как двусторонние (doubleSided):
        // у робы и шляпы есть грани, видимые с изнанки. raylib это поле не
        // читает и отсекает задние грани всегда — изнутри шляпа и полы
        // робы выглядели бы дырами. Включаем двусторонность на время
        // отрисовки человека и выключаем обратно.
        rlDisableBackfaceCulling();

        // Нет позы или нет GL-буферов — обычный путь, статичная поза.
        // В тестовой заглушке GL-полей нет вовсе — она и не рисует.
#if defined(TENGINE_STUB_GL)
        DrawMesh(m, material, mat);
        continue;
#else
        if (!m.animVertices || m.vaoId == 0 || m.vboId == NULL)
        {
            DrawMesh(m, material, mat);
            continue;
        }
#endif

        rlEnableShader(material.shader.id);

        // Поворот головы: всё, что выше шеи, крутится вокруг шеи.
        //
        //  Делается В ШЕЙДЕРЕ, а не матрицей на CPU: меш один на всё тело,
        //  и повернуть «половину меша» матрицей нельзя. Поворот одного
        //  МЕША уже проверяли в игре — поехала одна шляпа, потому что шляпа
        //  и голова лежат в файле разными мешами. В шейдере режем по высоте,
        //  и голова, волосы и шляпа крутятся вместе, как в жизни.
        if (role->locs_ready && head_turn_rad != 0.0f)
        {
            if (role->loc_turn != -1) rlSetUniformMatrix(role->loc_turn, head_turn);
            if (role->loc_cut  != -1) rlSetUniform(role->loc_cut, &role->neck_y,
                                                   SHADER_UNIFORM_FLOAT, 1);
            if (role->loc_mask != -1) rlSetUniform(role->loc_mask, &(int){ 1 },
                                                   SHADER_UNIFORM_INT, 1);
        }

        // Матрицы места материала — тем же кодом, что и raylib в DrawMesh.
        // Берём из t_render.c, чтобы не завести вторую копию и не разойтись
        // с ней в знаке транспонирования.
        trend_apply_mesh_matrices(&role->model.materials[mi], matModel, mvp);

        if (material.shader.locs)
        {
            if (material.shader.locs[SHADER_LOC_COLOR_DIFFUSE] != -1)
            {
                Color c = material.maps ? material.maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
                float col[4] = { c.r/255.0f, c.g/255.0f, c.b/255.0f, c.a/255.0f };
                rlSetUniform(material.shader.locs[SHADER_LOC_COLOR_DIFFUSE], col,
                             SHADER_UNIFORM_VEC4, 1);
            }

            if (material.maps)
            {
                Texture2D tex = material.maps[MATERIAL_MAP_DIFFUSE].texture;
                if (tex.id > 0)
                {
                    rlActiveTextureSlot(0);
                    rlEnableTexture(tex.id);
                }
                if (material.shader.locs[SHADER_LOC_MAP_DIFFUSE] != -1)
                    rlSetUniform(material.shader.locs[SHADER_LOC_MAP_DIFFUSE], &(int){ 0 },
                                 SHADER_UNIFORM_INT, 1);
            }
        }

        // Скелетная поза: позиции и нормали, посчитанные на CPU в
        // tnpc_update. Именно это и делает человека живым, а не статуей.
#if !defined(TENGINE_STUB_GL)
        rlEnableVertexArray(m.vaoId);

        rlUpdateVertexBuffer(m.vboId[0], m.animVertices,
                             m.vertexCount*3*(int)sizeof(float), 0);

        if (m.normals && m.animNormals && m.vboId[2] != 0)
            rlUpdateVertexBuffer(m.vboId[2], m.animNormals,
                                 m.vertexCount*3*(int)sizeof(float), 0);
#endif

        // Рисуем по индексам, как в t_mesh.c: без этого модель
        // превращается в «полосы».
        if (m.indices) rlDrawVertexArrayElements(0, m.triangleCount*3, 0);
        else           rlDrawVertexArray(0, m.vertexCount);

        rlDisableVertexArray();

        if (material.maps && material.maps[MATERIAL_MAP_DIFFUSE].texture.id > 0)
            rlDisableTexture();

        // Выключаем поворот головы: следующий меш (стена, трава, другой
        // человек) обязан рисоваться как обычно. Забыть это — значит
        // повернуть голову всему миру после первого NPC.
        if (role->locs_ready && role->loc_mask != -1)
            rlSetUniform(role->loc_mask, &(int){ 0 }, SHADER_UNIFORM_INT, 1);

        rlDisableShader();
    }

    rlEnableBackfaceCulling();
}

// -----------------------------------------------------------------------------
//  Служебное
// -----------------------------------------------------------------------------
// Сравнение имени роли.
//
//  Тут была ошибка, из-за которой NPC всегда рисовались кубиками: карта
//  пишет "role" "herbalist", а таблица хранит имя файла "npc_herbalist".
//  Строки не совпадали НИКОГДА, tnpc_role_model честно возвращал NULL, и
//  человек превращался в ящик. Внешне это выглядело как «модели не
//  загрузились», хотя в памяти они были.
//
//  Теперь роль совпадает по любому из двух имён и без учёта регистра:
//  "herbalist", "npc_herbalist", "NPC_Herbalist" — всё одно и то же.
static char lower_char(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

// Начинается ли строка с "npc_" (регистр не важен). Своя функция, а не
// strncasecmp: это POSIX, а сборка у нас C11.
static bool starts_with_npc(const char *s)
{
    return lower_char(s[0]) == 'n' && lower_char(s[1]) == 'p' &&
           lower_char(s[2]) == 'c' && s[3] == '_';
}

static bool role_name_eq(const char *stored, const char *wanted)
{
    if (!stored || !wanted) return false;
    if (!wanted[0]) return false;

    // "npc_" в начале не значимо: это часть имени файла, а не роли.
    // Регистр при этом не важен — проверяем без учёта.
    if (starts_with_npc(wanted)) wanted += 4;

    for (const char *a = stored; *a; a++)
    {
        const char *p = a;
        const char *q = wanted;

        // Совпадение с этой позиции? Тогда имя роли равно хвосту stored.
        if (starts_with_npc(p)) p += 4;

        while (*p && *q)
        {
            if (lower_char(*p) != lower_char(*q)) break;
            p++; q++;
        }

        if (!*q && (!*p || *p == '.')) return true;
    }

    return false;
}

const TNpcModel *tnpc_role_model(const TNpcSet *set, const char *role_name)
{
    if (!set || !role_name) return NULL;

    for (int i = 0; i < set->count; i++)
        if (role_name_eq(set->roles[i].role_name, role_name)) return &set->roles[i];

    // Не нашли — говорим вслух. Молчаливая подмена модели кубиком
    // выглядит как «ассет не тот», а не как ошибка в имени роли.
    TLOG_WARN("роль NPC '%s' не найдена среди загруженных", role_name);
    return NULL;
}

// Сколько ролей реально загрузилось (для отладочной строки и тестов).
int tnpc_loaded_count(const TNpcSet *set)
{
    if (!set) return 0;

    int n = 0;
    for (int i = 0; i < set->count; i++) if (set->roles[i].loaded) n++;

    return n;
}

const char *tnpc_role_from_id(const char *id)
{
    if (!id || !id[0]) return "травница";

    for (int i = 0; i < g_role_count; i++)
        if (!strcmp(g_roles[i].id, id)) return g_roles[i].id;

    return "травница";   // незнакомый id — самый безобидный вариант
}

int tnpc_triangle_count(const TNpcSet *set)
{
    if (!set) return 0;

    int total = 0;

    for (int i = 0; i < set->count; i++)
    {
        const TNpcModel *m = &set->roles[i];
        if (!m->loaded) continue;

        for (int k = 0; k < m->model.meshCount; k++)
            total += m->model.meshes[k].triangleCount;
    }

    return total;
}

void tnpc_shutdown(TNpcSet *set)
{
    if (!set) return;

    for (int i = 0; i < set->count; i++)
    {
        TNpcModel *m = &set->roles[i];

        if (m->anims && m->anim_count > 0) UnloadModelAnimations(m->anims, m->anim_count);
        m->anims = NULL;
        m->anim_count = 0;

        if (m->loaded) UnloadModel(m->model);
        m->loaded = false;
    }

    set->count = 0;
}
