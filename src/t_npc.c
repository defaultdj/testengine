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

// Масштаб, приводящий модель к человеческому росту (TNPC_TARGET_HEIGHT),
// с разумными пределами: иначе случайные габариты из файла сделают из
// человека гнома или колосса.
float tnpc_scale_for_height(float body_height)
{
    if (!(body_height > 0.05f)) return 1.0f;     // NaN и нули — без масштаба

    float scale = TNPC_TARGET_HEIGHT/body_height;

    if (scale < 0.5f) scale = 0.5f;
    if (scale > 1.6f) scale = 1.6f;

    return scale;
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

    // Шея: выше неё начинается голова. Нужна для отчёта и как запасной
    // путь, когда скелета в файле нет.
    m->neck_y = tnpc_neck_height(&m->model);

    // Кость головы. Поворот головы делается В СКЕЛЕТЕ: кость Head — это
    // готовый шов, по которому голова, волосы и шляпа отделяются от шеи
    // без разрывов. Плоскость по высоте такого шва не даёт (см. историю
    // в docs/next-session.md).
    m->head_bone = tnpc_find_head_bone(&m->model);
    m->head_bone_parent = (m->head_bone >= 0)
                          ? m->model.skeleton.bones[m->head_bone].parent : -1;

    // Центр головы и её высота — для экранного квадрата с пикселями.
    //
    //  Считаем по ВЕРШИНАМ, привязанным к кости головы. Раньше это был
    //  «центр между шеей и верхом модели», и в него входил кончик шляпы:
    //  пятно садилось на шляпу, а лицо оставалось открытым. Хуже того,
    //  высота бралась ДО расчёта габаритов, когда m->height ещё ноль, —
    //  пятно получалось размером с палец и уезжало на грудь.
    m->head_center = (Vector3){ 0.0f, 0.0f, 0.0f };
    m->head_height = 0.0f;

    if (m->head_bone >= 0 && m->model.skeleton.boneCount > 0)
    {
        Vector3 c = { 0 };
        float h = 0.0f;

        int n = tnpc_head_vertices(m->model.meshes, m->model.meshCount,
                                   m->head_bone, (int)m->model.skeleton.boneCount,
                                   &c, &h);

        if (n > 0)
        {
            m->head_center = c;
            m->head_height = h;
        }
    }

    // Кость не нашлась (или вершин нет) — грубая оценка по высоте.
    if (m->head_height < 0.10f) m->head_height = 0.24f;
    if (m->head_center.y < 0.5f) m->head_center.y = m->neck_y + m->head_height*0.5f;

    TLOG_INFO("NPC '%s': кость головы %d (родитель %d), шея %.2f, голова %.2f",
              file, m->head_bone, m->head_bone_parent,
              (double)m->neck_y, (double)m->head_height);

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
    m->scale = tnpc_scale_for_height(m->body_height);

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

        //  Ищем клипы ДЕЛА по имени. Имена — из самих файлов (их печатает
        //  `make model-info`): Interact — «занят делом», Wave — «заметил».
        //  Нет клипа — TNPC_CLIP_NONE, и человек просто стоит в Idle:
        //  отсутствие анимации не должно ломать поведение.
        m->clip[TNPC_CLIP_IDLE]  = m->idle_index;
        m->clip[TNPC_CLIP_WORK]  = TNPC_CLIP_NONE;
        m->clip[TNPC_CLIP_GREET] = TNPC_CLIP_NONE;

        for (int i = 0; i < count; i++)
        {
            char lower[32];
            int n = 0;
            for (const char *c = anims[i].name; *c && n < 31; c++)
                lower[n++] = (char)((*c >= 'A' && *c <= 'Z') ? *c + 32 : *c);
            lower[n] = '\0';

            if (strstr(lower, "interact") || strstr(lower, "work"))
                m->clip[TNPC_CLIP_WORK] = i;
            else if (strstr(lower, "wave") || strstr(lower, "greet"))
                m->clip[TNPC_CLIP_GREET] = i;
        }

        m->anim_count = count;
        m->anims = anims;

        TLOG_INFO("NPC '%s': анимаций %d, играю «%s»", file, count,
                  anims[m->idle_index].name);

        // Одеваем модель в её собственную стойку СРАЗУ, до первого кадра.
        //
        // Зачем: копии вершин для скелетной анимации (animVertices) создаются
        // только в первое обновление анимации. До этого на экране T-поза —
        // человек с раскинутыми руками: один кадр не виден, но в сохранённом
        // скриншоте или при загрузке с паузой он есть.
        //
        // ГРАБЛИ: этот вызов стоял ВЫШЕ загрузки анимаций, когда has_anim
        // ещё false, а idle_index = -1. Условие не выполнялось никогда —
        // то есть первая поза так и не выставлялась, и задумка не работала.
        UpdateModelAnimation(m->model, anims[m->idle_index], 0.0f);
    }
    else
    {
        // Анимаций нет — и это нормально. Модель просто стоит.
        TLOG_INFO("NPC '%s': без анимаций, стоит неподвижно", file);
    }

    // ---- Своя поза: кости и буферы вершин ---------------------------------
    //
    //  Нужна, чтобы каждый человек мог повернуть голову по-своему: поза и
    //  вершины у модели общие, а голова у двух травниц в разных углах
    //  смотрит в разные стороны.
    //
    //  Создаём ТОЛЬКО когда есть скелет с костью головы. Модель без костей
    //  рисуется как раньше — статично, без лишней памяти.
    if (m->has_anim && m->head_bone >= 0 && m->model.skeleton.boneCount > 0)
    {
        unsigned int nb = m->model.skeleton.boneCount;

        m->bone_matrices = (Matrix *)calloc(nb, sizeof(Matrix));
        m->inverse_bind  = (Matrix *)calloc(nb, sizeof(Matrix));
        m->normal_bone   = (Matrix *)calloc(nb, sizeof(Matrix));

        if (m->bone_matrices && m->inverse_bind && m->normal_bone)
        {
            for (unsigned int b = 0; b < nb; b++)
            {
                Transform *bp = &m->model.skeleton.bindPose[b];

                Matrix bind = MatrixMultiply(
                    MatrixMultiply(MatrixScale(bp->scale.x, bp->scale.y, bp->scale.z),
                                   QuaternionToMatrix(bp->rotation)),
                    MatrixTranslate(bp->translation.x, bp->translation.y, bp->translation.z));

                m->inverse_bind[b] = MatrixInvert(bind);
            }

            int meshes = m->model.meshCount;

            m->pose.verts = (float **)calloc((size_t)meshes, sizeof(float *));
            m->pose.norms = (float **)calloc((size_t)meshes, sizeof(float *));
            m->pose.meshes = meshes;

            bool ok = (m->pose.verts != NULL && m->pose.norms != NULL);

            for (int k = 0; ok && k < meshes; k++)
            {
                Mesh *mesh = &m->model.meshes[k];

                m->pose.verts[k] = (float *)calloc((size_t)mesh->vertexCount*3, sizeof(float));
                ok = (m->pose.verts[k] != NULL);

                if (ok && mesh->normals)
                {
                    m->pose.norms[k] = (float *)calloc((size_t)mesh->vertexCount*3, sizeof(float));
                    ok = (m->pose.norms[k] != NULL);
                }
            }

            m->pose_ready = ok;

            if (!ok) TLOG_WARN("NPC '%s': не хватило памяти на свою позу — голова не крутится", file);
            else     TLOG_INFO("NPC '%s': своя поза (костей %u, мешей %d)", file, nb, meshes);
        }
        else
        {
            TLOG_WARN("NPC '%s': не хватило памяти на кости — голова не крутится", file);
        }
    }

    TLOG_INFO("NPC '%s': габариты %.2f, рост тела %.2f -> %.2f, мешей %d", file,
              (double)m->height, (double)m->body_height,
              (double)(m->body_height*m->scale), m->model.meshCount);
}

// -----------------------------------------------------------------------------
//  Кость головы
// -----------------------------------------------------------------------------
//  Имя кости — единственное надёжное, что есть в файле: у glTF-моделей
//  кости названы осмысленно (Head, Neck, Hips). Ломается поиск по имени
//  редко, а последствия угадывания тяжёлые: повернётся не то.
//
//  Если имени нет — берём самого «верхнего» ребёнка шеи: у людей голова
//  одна. Если и шеи нет — отказываемся крутить (вернём -1), и человек
//  просто стоит. Это лучше, чем дёргать по пустому месту.
static int find_bone_by_name(const Model *model, const char *name)
{
    if (!model || !model->skeleton.bones) return -1;

    for (unsigned int i = 0; i < model->skeleton.boneCount; i++)
    {
        const char *b = model->skeleton.bones[i].name;

        if (!b || !b[0]) continue;

        // Регистр не важен: в разных экспортёрах кость бывает и Head, и head.
        if (tstr_ieq(b, name)) return (int)i;
    }

    return -1;
}

int tnpc_find_head_bone(const Model *model)
{
    if (!model || !model->skeleton.bones || model->skeleton.boneCount == 0) return -1;

    int head = find_bone_by_name(model, "Head");
    if (head >= 0) return head;

    head = find_bone_by_name(model, "head");
    if (head >= 0) return head;

    // Запасной путь: голова — единственный ребёнок шеи.
    int neck = find_bone_by_name(model, "Neck");
    if (neck < 0) return -1;

    int child = -1, children = 0;

    for (unsigned int i = 0; i < model->skeleton.boneCount; i++)
        if (model->skeleton.bones[i].parent == neck) { child = (int)i; children++; }

    return (children == 1) ? child : -1;
}

// Средняя точка вершин, привязанных к кости головы (вес > 0.5).
//
//  Почему не «центр между шеей и макушкой»: у моделей из набора шляпа выше
//  макушки на 20 см, и центр уезжал на шляпу. Экранный квадрат с пикселями
//  ставился на шляпу, лица не касался.
int tnpc_head_vertices(const Mesh *meshes, int mesh_count,
                       int head_bone, int bone_count, Vector3 *center,
                       float *height)
{
    if (!meshes || mesh_count <= 0 || head_bone < 0 || bone_count <= 0) return 0;

    double sx = 0.0, sy = 0.0, sz = 0.0;
    float ymin = 1e9f, ymax = -1e9f;
    int n = 0;

    for (int m = 0; m < mesh_count; m++)
    {
        const Mesh *mesh = &meshes[m];

        if (!mesh->vertices || !mesh->boneWeights || !mesh->boneIndices) continue;

        for (int v = 0; v < mesh->vertexCount; v++)
        {
            float w = 0.0f;

            for (int j = 0; j < 4; j++)
            {
                int b = mesh->boneIndices[v*4 + j];
                if (b == head_bone) w += mesh->boneWeights[v*4 + j];
            }

            if (w <= 0.5f) continue;

            float y = mesh->vertices[v*3 + 1];

            sx += mesh->vertices[v*3 + 0];
            sy += y;
            sz += mesh->vertices[v*3 + 2];

            if (y < ymin) ymin = y;
            if (y > ymax) ymax = y;

            n++;
        }
    }

    if (n <= 0) return 0;

    if (center) *center = (Vector3){ (float)(sx/n), (float)(sy/n), (float)(sz/n) };
    if (height) *height = ymax - ymin;

    return n;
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
//  Скелетная поза: свои кости, свой скиннинг
// -----------------------------------------------------------------------------
//  ПОЧЕМУ НЕ UpdateModelAnimation НА КАЖДОГО.
//
//  UpdateModelAnimation считает позу и тут же заливает её в VBO модели. А
//  модель у нас ОДНА на роль: две травницы в зале — один меш. Повернуть
//  голову одной из них так нельзя — повернётся у обеих. Поэтому поза
//  считается в свою копию костей (tnpc_pose_local), а скиннинг делает
//  tnpc_skin_person в свою копию вершин.
//
//  Разница в цене честная: одна лишняя копия матриц (62*64 байта) и проход
//  по вершинам человека. Только для тех людей, кто реально повернул голову.
//
//  Формула позы — та же, что в UpdateModelAnimationBones у raylib:
//  поза из анимации уже «в мировых координатах»; матрица кости это
//  invert(bindPose) * pose. Обратные привязочные матрицы и нормали
//  считаются один раз при загрузке — иначе на каждого человека уходило бы
//  62 обращения к MatrixInvert.
static void tnpc_pose_local(TNpcModel *m, float frame)
{
    if (m->head_bone < 0 || !m->bone_matrices || !m->anims || m->idle_index < 0) return;

    ModelAnimation *a = &m->anims[m->idle_index];

    if (a->keyframeCount <= 0 || !a->keyframePoses || !m->inverse_bind) return;

    int current = (int)frame;
    int next    = current + 1;

    float blend = frame - (float)current;
    if (blend < 0.0f) blend = 0.0f;
    if (blend > 1.0f) blend = 1.0f;

    if (current >= a->keyframeCount) current = current%a->keyframeCount;
    if (next >= a->keyframeCount) next = next%a->keyframeCount;

    for (unsigned int b = 0; b < m->model.skeleton.boneCount; b++)
    {
        Transform cur  = a->keyframePoses[current][b];
        Transform nxt  = a->keyframePoses[next][b];

        Transform pose;
        pose.translation = Vector3Lerp(cur.translation, nxt.translation, blend);
        pose.rotation    = QuaternionSlerp(cur.rotation, nxt.rotation, blend);
        pose.scale       = Vector3Lerp(cur.scale, nxt.scale, blend);

        Matrix local = MatrixMultiply(
            MatrixMultiply(MatrixScale(pose.scale.x, pose.scale.y, pose.scale.z),
                           QuaternionToMatrix(pose.rotation)),
            MatrixTranslate(pose.translation.x, pose.translation.y, pose.translation.z));

        m->bone_matrices[b] = MatrixMultiply(m->inverse_bind[b], local);
    }

    // Матрицы нормалей — производная от костей, считаются ПОСЛЕ поворота
    // головы (см. tnpc_normal_bones).
}

// Повернуть голову: кость головы и всё её потомство крутятся вокруг шеи.
//
//  Точка вращения — ШЕЯ, а не «где стоит кость головы в матрице».
//
//  ГДЕ БЫЛА ОШИБКА (и почему головы «становились как у змей»):
//  за точку вращения брали перенос готовой костяной матрицы головы. А там
//  лежит ОТКЛОНЕНИЕ от bind-позы: bm = invert(bindPose)*поза. В позе покоя
//  эта матрица единичная, перенос НУЛЕВОЙ — то есть точка вращения сидела
//  в начале координат модели, у ног. Настоящая кость головы — на 1.59 м
//  выше, поэтому голова описывала дугу радиусом полтора метра и тянула
//  за собой шею: со стороны это и есть «змеиная шея».
//  Проверяется автотестом: на точке вращения голова не должна двигаться.
//
//  ПРАВИЛЬНАЯ точка — ПОЗА КОСТИ В ЭТОМ КАДРЕ: bindPose * bm (см. ниже).
//  У npc_herbalist.glb перенос bm головы в Idle = (0.02, −0.074, 0.04), а
//  настоящий сустав — (0.02, 1.51, 0.08).
//
//  Потомство (глаза, волосы, челюсть — если экспортёр сделал их отдельными
//  костями) получает тот же поворот СЛЕВА: поворот вокруг общей точки
//  действует на всю жёсткую группу одинаково.
// Поза кости в этом кадре, в системе модели: bindPose * bm.
//
//  Видна наружу ради теста: именно тут путались системы координат.
Vector3 tnpc_bone_world(const TNpcModel *m, int bone)
{
    if (!m || bone < 0) return (Vector3){ 0 };

    unsigned int b = (unsigned int)bone;

    if (m->bone_matrices && m->inverse_bind &&
        b < m->model.skeleton.boneCount)
    {
        Matrix bind = MatrixInvert(m->inverse_bind[b]);
        Matrix pose = MatrixMultiply(bind, m->bone_matrices[b]);

        return (Vector3){ pose.m12, pose.m13, pose.m14 };
    }

    if (m->model.skeleton.bindPose && b < m->model.skeleton.boneCount)
        return m->model.skeleton.bindPose[b].translation;

    return m->head_center;
}

Vector3 tnpc_head_pivot(const TNpcModel *m)
{
    if (!m || m->head_bone < 0) return (Vector3){ 0 };

    unsigned int hb = (unsigned int)m->head_bone;

    if (m->bone_matrices && m->inverse_bind &&
        hb < m->model.skeleton.boneCount)
    {
        // Точка вращения — СУСТАВ ГОЛОВЫ В ЭТОМ КАДРЕ, в системе модели.
        //
        //  Поза кости (raylib и tnpc_pose_local) считается как
        //      bm = invert(bindPose) * поза,
        //  то есть bm — ОТКЛОНЕНИЕ от привязки. В позе покоя это единичная
        //  матрица, и её перенос НУЛЕВОЙ. Именно его старый код брал за
        //  точку вращения — а это пол/ноги, а не голова.
        //
        //  Настоящая поза кости в системе модели — это bindPose * bm.
        //  Проверено на npc_herbalist.glb: перенос bm головы в Idle равен
        //  (0.02, −0.074, 0.04), а настоящая позиция сустава — (0.02, 1.51,
        //  0.08). Разница 1.59 м: голова крутилась по дуге радиусом полтора
        //  метра, а шея тянулась — со стороны это и есть «змеиная шея».
        //
        //  Берём именно позу КАДРА, а не bindPose: у моделей набора голова
        //  в Idle опущена и сдвинута на 7 см, и точка вращения по привязке
        //  дала бы заметный сдвиг на повороте.
        Matrix bind = MatrixInvert(m->inverse_bind[hb]);
        Matrix pose = MatrixMultiply(bind, m->bone_matrices[hb]);

        return (Vector3){ pose.m12, pose.m13, pose.m14 };
    }

    // Костей нет — берём привязку, если она есть.
    if (m->model.skeleton.bindPose && hb < m->model.skeleton.boneCount)
        return m->model.skeleton.bindPose[hb].translation;

    // И последний запас: центр головы по вершинам (совсем без скелета).
    return m->head_center;
}

// Повернуть поддерево скелета вокруг вертикальной оси через точку p.
static void tnpc_twist_subtree(TNpcModel *m, int root_bone, Vector3 p, float angle)
{
    if (!m->bone_matrices || root_bone < 0) return;
    if (fabsf(angle) < 1e-6f) return;

    Matrix rot = MatrixMultiply(
        MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z), MatrixRotateY(angle)),
        MatrixTranslate(p.x, p.y, p.z));

    Matrix *bm = m->bone_matrices;

    for (unsigned int b = 0; b < m->model.skeleton.boneCount; b++)
    {
        int cur = (int)b;
        int guard = 0;
        bool inside = false;

        while (cur >= 0 && guard++ < 128)
        {
            if (cur == root_bone) { inside = true; break; }
            cur = m->model.skeleton.bones[cur].parent;
        }

        if (inside) bm[b] = MatrixMultiply(bm[b], rot);
    }
}

// Доля поворота, которую забирает ШЕЯ.
//
//  У моделей набора голова и шея — один меш (Witch_Head), и 96 вершин шеи
//  привязаны к кости Neck намертво. Если крутить только кость Head, эти
//  вершины стоят, а голова уезжает: шов расходится, и со стороны это
//  читается как вытянутая шея (и как «змей», когда поверх этого голова
//  ещё и облетала по дуге).
//
//  Живой человек не поворачивает голову одним суставом: шея забирает часть,
//  и кожа/мышцы скручиваются плавно. Здесь так же: Neck берёт 35% угла
//  целиком (поддерево с головой), Head добавляет остальные 65% — итого
//  у головы 100%, у шеи 35%, а веса скиннинга между их матрицами дают
//  плавный переход.

void tnpc_turn_head(TNpcModel *m, float turn_rad)
{
    if (m->head_bone < 0 || !m->bone_matrices) return;
    if (fabsf(turn_rad) < 1e-5f) return;

    // Сначала шея: её поддерево включает голову, поэтому поворот шеи
    // автоматически переносит и голову.
    int neck = m->head_bone_parent;

    if (neck >= 0 && neck != m->head_bone)
    {
        Vector3 pn = tnpc_bone_world(m, neck);
        tnpc_twist_subtree(m, neck, pn, turn_rad*TNPC_NECK_SHARE);

        // Сустав головы после поворота шеи сдвинулся — считаем заново,
        // иначе голова провернётся вокруг старого места (это тот же класс
        // ошибки, из-за которого она облетала по дуге).
    }

    Vector3 p = tnpc_head_pivot(m);

    // Теперь сама голова: остаток угла вокруг своего сустава.
    //
    //  ВНИМАНИЕ НА ПОРЯДОК. raymath считает векторы строками: v' = v*M, и
    //  MatrixMultiply(A, B) — это «сначала A, потом B». Поворот вокруг
    //  точки p записывается как «сдвинуть в начало координат, повернуть,
    //  вернуть»: T(-p) * R * T(p). Написав наоборот, получим поворот вокруг
    //  начала координат — голова уедет вбок, а шея растянется.
    tnpc_twist_subtree(m, m->head_bone, p, turn_rad*(1.0f - TNPC_NECK_SHARE));
}

// Матрицы для нормалей: транспонированная обратная от матрицы кости.
//
//  Нормаль нельзя поворачивать той же матрицей, что вершину: при сжатии и
//  растяжении она перестаёт быть перпендикулярной поверхности, и свет
//  ложится «пятнами». Считаем честно — 62 инверсии на человека за кадр,
//  это меньше, чем стоит один лишний кадр анимации.
static void tnpc_normal_bones(TNpcModel *m)
{
    if (!m->bone_matrices || !m->normal_bone) return;

    for (unsigned int b = 0; b < m->model.skeleton.boneCount; b++)
        m->normal_bone[b] = MatrixTranspose(MatrixInvert(m->bone_matrices[b]));
}

// Скиннинг одной копии человека: из базовых вершин модели — в свои.
//
//  Вершины и нормали в позе: сумма по четырём костям (кости*вес). Ровно
//  то, что делает UpdateModelAnimationVertexBuffers, но в СВОЙ буфер.
//  Нули не пропускаем, как raylib: у нас поворот головы меняет матрицу
//  кости, и «оптимизация по нулевому весу» тут ничего не даёт.
static void tnpc_skin_person(TNpcModel *m, TNpcPose *p)
{
    if (!p || !m->bone_matrices) return;

    for (int k = 0; k < m->model.meshCount; k++)
    {
        Mesh *mesh = &m->model.meshes[k];

        float *dst = p->verts[k];
        float *ndst = p->norms[k];

        if (!dst) continue;     // GL-меши смотрят в свои буферы (CPU-скиннинг)
        if (!mesh->boneWeights || !mesh->boneIndices) continue;

        const int nv = mesh->vertexCount;

        for (int v = 0; v < nv; v++)
        {
            float px = 0.0f, py = 0.0f, pz = 0.0f;
            float nx = 0.0f, ny = 0.0f, nz = 0.0f;

            for (int j = 0; j < 4; j++)
            {
                int idx = v*4 + j;
                float w = mesh->boneWeights[idx];
                if (w <= 0.0f) continue;

                int b = mesh->boneIndices[idx];
                if (b >= (int)m->model.skeleton.boneCount) continue;

                const Matrix *bm = &m->bone_matrices[b];

                float x = mesh->vertices[v*3 + 0];
                float y = mesh->vertices[v*3 + 1];
                float z = mesh->vertices[v*3 + 2];

                px += (bm->m0*x + bm->m4*y + bm->m8*z  + bm->m12)*w;
                py += (bm->m1*x + bm->m5*y + bm->m9*z  + bm->m13)*w;
                pz += (bm->m2*x + bm->m6*y + bm->m10*z + bm->m14)*w;

                if (ndst && mesh->normals && m->normal_bone[b].m0 != 0.0f)
                {
                    const Matrix *nm = &m->normal_bone[b];
                    x = mesh->normals[v*3 + 0];
                    y = mesh->normals[v*3 + 1];
                    z = mesh->normals[v*3 + 2];

                    nx += (nm->m0*x + nm->m4*y + nm->m8*z)*w;
                    ny += (nm->m1*x + nm->m5*y + nm->m9*z)*w;
                    nz += (nm->m2*x + nm->m6*y + nm->m10*z)*w;
                }
            }

            dst[v*3 + 0] = px;
            dst[v*3 + 1] = py;
            dst[v*3 + 2] = pz;

            if (ndst)
            {
                float len = sqrtf(nx*nx + ny*ny + nz*nz);
                if (len > 1e-6f) { nx /= len; ny /= len; nz /= len; }
                ndst[v*3 + 0] = nx;
                ndst[v*3 + 1] = ny;
                ndst[v*3 + 2] = nz;
            }
        }
    }
}

// -----------------------------------------------------------------------------
//  Анимация
// -----------------------------------------------------------------------------
int tnpc_play_activity(TNpcModel *m, TNpcActivity act)
{
    if (!m || !m->loaded || !m->has_anim || !m->anims) return TNPC_CLIP_NONE;

    int clip = m->clip[TNPC_CLIP_IDLE];

    if (act == TNPC_ACT_WORK)  clip = m->clip[TNPC_CLIP_WORK];
    if (act == TNPC_ACT_GREET) clip = m->clip[TNPC_CLIP_GREET];

    if (clip == TNPC_CLIP_NONE) clip = m->clip[TNPC_CLIP_IDLE];
    if (clip < 0 || clip >= m->anim_count) return TNPC_CLIP_NONE;

    //  Время внутри клипа у модели одно на роль. Так и задумано: восемь
    //  травниц, работающих вразнобой, — это восемь обновлений скелета за
    //  кадр, то есть ровно то, чего мы избегаем (см. tnpc_update). Разница
    //  «в фазе» достигается тем, что работы у людей включаются в разное
    //  время, а не подкруткой фазы.
    ModelAnimation *a = &m->anims[clip];
    int frames = (a->keyframeCount > 1) ? a->keyframeCount : 1;

    float t = m->anim_time;
    while (t >= (float)frames) t -= (float)frames;
    if (t < 0.0f) t = 0.0f;

    UpdateModelAnimation(m->model, *a, t);

    m->idle_index = clip;
    m->head_locked = false;

    return clip;
}

TNpcActivity tnpc_activity_of_clip(const TNpcModel *m, int clip)
{
    if (!m || clip < 0) return TNPC_ACT_IDLE;
    if (clip == m->clip[TNPC_CLIP_WORK])  return TNPC_ACT_WORK;
    if (clip == m->clip[TNPC_CLIP_GREET]) return TNPC_ACT_GREET;

    return TNPC_ACT_IDLE;
}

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
        //
        //  Здесь считается только «нейтральная» поза: она нужна тем, кто
        //  голову не поворачивает (и как основа для тех, кто поворачивает).
        UpdateModelAnimation(m->model, *a, m->anim_time);

        m->head_locked = false;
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

// Насколько довернуть ГОЛОВУ на игрока, в градусах, в пределах живого
// человека.
//
//  Раньше было жёстких 75°, и на этом всё заканчивалось: человек в двух
//  метрах сбоку «провожал взглядом» до предела — и продолжал стоять
//  спиной, глядя в стену. Шея выворачивалась на 75°, тело не двигалось.
//
//  Теперь так: пока игрок в пределах TINTER_HEAD_MAX_DEG — крутится только
//  голова. Дальше — голова упирается в предел, а ТЕЛО (и вместе с ним
//  голова) доворачивается на остаток, но самое большее до TINTER_BODY_MAX_DEG
//  (чуть меньше 180°: человек в шаге от того, чтобы встать к вам лицом).
//
//  Так игрок видит, что на него СОБИРАЮТСЯ посмотреть, и ему не приходится
//  обходить человека с другой стороны, чтобы тот повернулся.
//
//  Порядок важен: тело поворачивается ДОСЧИТЫВАНИЕМ к o->yaw (см.
//  tinter_people_update), а голова внутри него доворачивается на
//  TINTER_HEAD_MAX_DEG — то есть абсолютный угол на игрока сохраняется.
#define TINTER_HEAD_MAX_DEG  65.0f
#define TINTER_BODY_MAX_DEG  80.0f

static float wrap_pi(float a)
{
    while (a >  3.14159265f) a -= 6.28318531f;
    while (a < -3.14159265f) a += 6.28318531f;
    return a;
}

// Куда повернуть тело из позы покоя, чтобы человек встал лицом к игроку.
float tnpc_body_turn(float head_yaw, float body_yaw)
{
    const float head_max = TINTER_HEAD_MAX_DEG*DEG2RAD;
    const float body_max = TINTER_BODY_MAX_DEG*DEG2RAD;

    float d = wrap_pi(head_yaw - body_yaw);

    // Тело берёт на себя всё, что голова не может свернуть, но не больше
    // своего предела. Если голова справляется — тело стоит.
    float body = 0.0f;
    if (d > head_max) body = d - head_max;
    else if (d < -head_max) body = d + head_max;

    if (body >  body_max) body =  body_max;
    if (body < -body_max) body = -body_max;

    return body;
}

// Насколько довернуть ГОЛОВУ внутри уже повёрнутого тела.
float tnpc_head_turn(float head_yaw, float body_yaw)
{
    float d = wrap_pi(head_yaw - body_yaw);

    const float head_max = TINTER_HEAD_MAX_DEG*DEG2RAD;

    if (d >  head_max) d =  head_max;
    if (d < -head_max) d = -head_max;

    return d;
}

// Обе функции ниже нужны ТОЛЬКО настоящему GL (ветка без TENGINE_STUB_GL):
// в тестовой сборке ручной отрисовки нет, и без этого #if компилятор
// честно ругался «defined but not used».
#if !defined(TENGINE_STUB_GL)

// Общая подготовка меша к ручной отрисовке: шейдер, матрицы, текстура.
// Возвращает материал, которым будем рисовать (для выключения текстуры).
static Material tnpc_begin_mesh(const TNpcModel *role, int k,
                                Matrix matModel, Matrix mvp)
{
    int mi = role->model.meshMaterial ? role->model.meshMaterial[k] : 0;

    Material *material = &role->model.materials[mi];

    rlEnableShader(material->shader.id);

    // Матрицы места — тем же кодом, что в raylib и в t_render.c: без них
    // человек рисуется чёрным прозрачным силуэтом (свету нечего считать).
    trend_apply_mesh_matrices(material, matModel, mvp);

    if (material->shader.locs)
    {
        if (material->shader.locs[SHADER_LOC_COLOR_DIFFUSE] != -1)
        {
            Color c = material->maps ? material->maps[MATERIAL_MAP_DIFFUSE].color : WHITE;
            float col[4] = { c.r/255.0f, c.g/255.0f, c.b/255.0f, c.a/255.0f };
            rlSetUniform(material->shader.locs[SHADER_LOC_COLOR_DIFFUSE], col,
                         SHADER_UNIFORM_VEC4, 1);
        }

        if (material->maps)
        {
            Texture2D tex = material->maps[MATERIAL_MAP_DIFFUSE].texture;
            if (tex.id > 0)
            {
                rlActiveTextureSlot(0);
                rlEnableTexture(tex.id);
            }
            if (material->shader.locs[SHADER_LOC_MAP_DIFFUSE] != -1)
                rlSetUniform(material->shader.locs[SHADER_LOC_MAP_DIFFUSE], &(int){ 0 },
                             SHADER_UNIFORM_INT, 1);
        }
    }

    return *material;
}

static void tnpc_end_mesh(Material material)
{
    if (material.maps && material.maps[MATERIAL_MAP_DIFFUSE].texture.id > 0)
        rlDisableTexture();

    rlDisableVertexArray();
    rlDisableShader();
}

#endif // !TENGINE_STUB_GL

void tnpc_draw_ex(TNpcSet *set, const TNpcModel *role,
                  Vector3 position, float yaw, Color cloth, Color skin,
                  float head_yaw, const Camera3D *cam, int pose_frame)
{
    if (!set) return;

    if (!role || !role->loaded)
    {
        draw_fallback_person(position, yaw, cloth, skin);
        return;
    }

    T_UNUSED(cam);
    T_UNUSED(cloth);
    T_UNUSED(skin);

    TNpcModel *m = (TNpcModel *)role;

    Matrix mat = tnpc_model_matrix(role, position, yaw);

    // Про пиксели здесь ничего: пятно рисуется отдельно по готовому кадру
    // (см. t_cctv.h). Модель о нём не знает — лицо закрывают НА кадре.

    Matrix matModel = MatrixMultiply(mat, rlGetMatrixTransform());
    Matrix mvp = MatrixMultiply(MatrixMultiply(matModel, rlGetMatrixModelview()),
                                rlGetMatrixProjection());

    // Кэш позы помнится вместе с позой, в которой голова была повёрнута.
    // Копия вершин в TNpcPose живёт до следующего расчёта: кадр может
    // получить ТО ЖЕ положение головы, и тогда пересчитывать незачем.
    if (!m->head_locked) m->pose.frame = pose_frame;
    else if (m->pose.frame != pose_frame) { m->head_locked = false; }

    // ---- Поза: своя, с повёрнутой головой ---------------------------------
    //
    //  Поворот головы живёт в СКЕЛЕТЕ. Кость Head — готовый шов: к ней
    //  привязаны лицо, волосы и шляпа, а шея ниже — нет. Поэтому голова
    //  поворачивается целиком, а шея не рвётся ни при каком угле.
    //
    //  Поза у модели ОДНА на роль, а людей много — поэтому считаем её в
    //  свою копию костей и вершин, и только для того, кто реально повернул
    //  голову. Никто не повернул — работает общий, уже посчитанный путь.
    float turn = tnpc_head_turn(head_yaw, yaw);

    bool own_pose = (m->head_bone >= 0 && m->pose_ready && fabsf(turn) > 0.001f);

    if (own_pose)
    {
        // Поза пересчитывается один раз на человека за кадр: tinter_draw_people
        // зовёт нас один раз, но лицо может понадобиться и второму проходу
        // (снимок пятна).
        if (!m->head_locked || fabsf(m->head_lock_yaw - turn) > 1e-5f ||
            m->pose.frame != pose_frame)
        {
            tnpc_pose_local(m, m->anim_time);
            tnpc_turn_head(m, turn);
            tnpc_normal_bones(m);

            m->head_locked = true;
            m->head_lock_yaw = turn;
            m->pose.frame = pose_frame;
        }

        tnpc_skin_person(m, &m->pose);
    }

    for (int k = 0; k < role->model.meshCount; k++)
    {
        Mesh m_ = role->model.meshes[k];

        // Модели из набора помечены в файле как двусторонние (doubleSided):
        // у робы и шляпы есть грани, видимые с изнанки. raylib это поле не
        // читает и отсекает задние грани всегда — изнутри шляпа и полы
        // робы выглядели бы дырами. Включаем на время человека.
        rlDisableBackfaceCulling();

        // Нет GL-буферов или нет костей — статичная поза обычным путём.
#if defined(TENGINE_STUB_GL)
        if (!own_pose)
        {
            DrawMesh(m_, role->model.materials[role->model.meshMaterial ? role->model.meshMaterial[k] : 0], mat);
            continue;
        }

        // В тестах GL нет: проверяем только, что поза посчиталась и вершины
        // осмысленные (это можно увидеть числами).
        T_UNUSED(matModel);
        T_UNUSED(mvp);
#else
        if (m_.vaoId == 0 || m_.vboId == NULL)
        {
            DrawMesh(m_, role->model.materials[role->model.meshMaterial ? role->model.meshMaterial[k] : 0], mat);
            continue;
        }

        Material material = tnpc_begin_mesh(role, k, matModel, mvp);

        rlEnableVertexArray(m_.vaoId);

        // Какие вершины рисовать: свои посчитанные или общую позу роли.
        const float *src = m_.animVertices;
        if (own_pose && m->pose.verts[k]) src = m->pose.verts[k];
        if (!src) src = m_.vertices;

        rlUpdateVertexBuffer(m_.vboId[0], src,
                             m_.vertexCount*3*(int)sizeof(float), 0);

        if (m_.normals && m_.vboId[2] != 0)
        {
            const float *nrm = m_.animNormals;

            if (own_pose && m->pose.norms[k]) nrm = m->pose.norms[k];
            if (!nrm) nrm = m_.normals;

            rlUpdateVertexBuffer(m_.vboId[2], nrm,
                                 m_.vertexCount*3*(int)sizeof(float), 0);
        }

        if (m_.indices) rlDrawVertexArrayElements(0, m_.triangleCount*3, 0);
        else           rlDrawVertexArray(0, m_.vertexCount);

        tnpc_end_mesh(material);
#endif
    }

    rlEnableBackfaceCulling();
}

// Начинается ли строка с "npc_" (регистр не важен).
static bool starts_with_npc(const char *s)
{
    return tstr_ineq(s, "npc_", 4);
}

// Номер кадра: один и тот же внутри кадра и разный между кадрами.
//
//  Кадр может нарисовать людей дважды (снимок для пятна и экран). Без
//  этого номера второй проход получил бы закэшированную позу первого и
//  нарисовал бы человека в чуть другой позе, чем на экране.
static int g_pose_frame = 0;

int  tnpc_frame_id(void)  { return g_pose_frame; }
void tnpc_frame_next(void) { g_pose_frame++; }

void tnpc_draw(TNpcSet *set, const TNpcModel *role,
               Vector3 position, float yaw, Color cloth, Color skin,
               float head_yaw, const Camera3D *cam)
{
    static int auto_frame = 0;

    tnpc_draw_ex(set, role, position, yaw, cloth, skin, head_yaw, cam, auto_frame++);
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

        size_t qlen = strlen(q);

        if (tstr_ineq(p, q, (int)qlen) && (p[qlen] == '\0' || p[qlen] == '.'))
            return true;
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

        // Своя поза и буферы вершин — освобождаем до сброса счётчиков.
        if (m->pose.verts)
        {
            for (int k = 0; k < m->pose.meshes; k++)
                if (m->pose.verts[k]) free(m->pose.verts[k]);
            free(m->pose.verts);
        }

        if (m->pose.norms)
        {
            for (int k = 0; k < m->pose.meshes; k++)
                if (m->pose.norms[k]) free(m->pose.norms[k]);
            free(m->pose.norms);
        }

        free(m->bone_matrices);  m->bone_matrices = NULL;
        free(m->inverse_bind);   m->inverse_bind  = NULL;
        free(m->normal_bone);    m->normal_bone   = NULL;
        m->pose_ready = false;
    }

    set->count = 0;
}
