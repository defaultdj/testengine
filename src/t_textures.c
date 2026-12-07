// =============================================================================
//  t_textures.c — процедурная генерация + загрузка PNG
// =============================================================================
#include "t_textures.h"
#include "t_math.h"
#include "t_log.h"

// --- Вспомогательное ---------------------------------------------------------

static void putpix(Image *img, int x, int y, Color c)
{
    if (x < 0 || y < 0 || x >= img->width || y >= img->height) return;

    unsigned char *p = (unsigned char *)img->data;
    size_t idx = ((size_t)y*img->width + (size_t)x)*4;
    p[idx + 0] = c.r;
    p[idx + 1] = c.g;
    p[idx + 2] = c.b;
    p[idx + 3] = c.a;
}

static Color shade(Color c, float mul)
{
    return (Color){
        (unsigned char)tm_clampf((float)c.r*mul, 0.0f, 255.0f),
        (unsigned char)tm_clampf((float)c.g*mul, 0.0f, 255.0f),
        (unsigned char)tm_clampf((float)c.b*mul, 0.0f, 255.0f),
        c.a
    };
}

// Добавить "зерно" (шум) — главный приём старых текстур
static Color grain(Color c, TMRng *rng, float amount)
{
    float k = 1.0f + (tm_rng_float(rng) - 0.5f)*2.0f*amount;
    return shade(c, k);
}

// Делает из массива Image готовую текстуру с мипмапами и повтором.
// Важно: для "как в 2000-х" ставим трилинейную фильтрацию, но без анизотропии.
static Texture2D finish(Image img)
{
    Texture2D t = LoadTextureFromImage(img);
    UnloadImage(img);
    GenTextureMipmaps(&t);
    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(t, TEXTURE_WRAP_REPEAT);
    return t;
}

// --- Генераторы --------------------------------------------------------------

// Каменный пол: плиты с раствором, трещины, пятна
static Image gen_stone(int size, uint32_t seed, bool floor)
{
    Image img = GenImageColor(size, size, (Color){ 70, 68, 66, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    const int tiles = 4;
    const int tile = size/tiles;
    const int grout = (int)(size*0.012f) + 1;

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            int tx = x/tile, ty = y/tile;
            int lx = x%tile, ly = y%tile;
            bool gap = (lx < grout || ly < grout);

            // У каждой плиты свой оттенок — иначе стена выглядит "обоями"
            float tint = 0.82f + 0.36f*tm_hash2(tx, ty, seed);

            Color c;
            if (gap)
            {
                c = (Color){ 34, 32, 31, 255 };   // тёмный раствор
            }
            else
            {
                c = (Color){ 118, 114, 106, 255 };
                float n = tm_fbm2((float)x*0.09f, (float)y*0.09f, 4, seed);
                c = shade(c, tint*(0.72f + 0.5f*n));

                // трещинки: тонкие тёмные линии
                float crack = tm_fbm2((float)x*0.05f + 100.0f, (float)y*0.05f, 3, seed + 7);
                if (crack > 0.72f) c = shade(c, 0.55f);

                // выщерблены по краям плит — старая кладка
                if (lx < grout*3 || ly < grout*3) c = shade(c, 0.9f);
            }

            c = grain(c, &rng, 0.05f);
            putpix(&img, x, y, c);
        }
    }

    // Пол и стена отличаются "слоем": пол темнее по краям, стена — с кладкой
    if (floor)
    {
        for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
        {
            float d = tm_fbm2((float)x*0.02f, (float)y*0.02f, 3, seed + 40);
            if (d > 0.62f) putpix(&img, x, y, (Color){ 40, 38, 36, 255 }); // тёмная сырость
        }
    }

    return img;
}

// Ковёр/гобелен: тёмно-бордовый с ромбами
static Image gen_carpet(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 88, 22, 26, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            int cx = x*4/size, cy = y*4/size;
            int dx = abs((cx%4) - 2), dy = abs((cy%4) - 2);
            bool diamond = (dx + dy) <= 1;

            Color c = diamond ? (Color){ 150, 62, 40, 255 } : (Color){ 78, 20, 24, 255 };
            float n = tm_fbm2((float)x*0.12f, (float)y*0.12f, 3, seed);
            c = shade(c, 0.8f + 0.4f*n);
            c = grain(c, &rng, 0.07f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Дерево: вертикальные волокна
static Image gen_wood(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 92, 62, 38, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            float grainv = tm_fbm2((float)x*0.25f, (float)y*0.01f, 4, seed);
            float knots = tm_fbm2((float)x*0.03f, (float)y*0.03f, 3, seed + 3);

            Color c = (Color){ 104, 70, 42, 255 };
            c = shade(c, 0.72f + 0.45f*grainv + 0.2f*knots);
            c = grain(c, &rng, 0.04f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Металл: тёмный с царапинами
static Image gen_metal(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 128, 130, 138, 255 });
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        for (int x = 0; x < size; x++)
        {
            float brushed = tm_fbm2((float)x*0.5f, (float)y*0.04f, 3, seed);
            Color c = shade((Color){ 134, 136, 142, 255 }, 0.78f + 0.4f*brushed);

            // редкие длинные царапины
            if (tm_hash2(x/1, y/3, seed + 11) > 0.985f) c = shade(c, 0.6f);
            c = grain(c, &rng, 0.03f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// Пламя: вертикальный градиент с рваным краем (используется на билборде)
static Image gen_fire(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, BLANK);
    TMRng rng; tm_rng_seed(&rng, seed);

    for (int y = 0; y < size; y++)
    {
        float ty = (float)y/size;                 // 0 — верх, 1 — низ
        for (int x = 0; x < size; x++)
        {
            float tx = (float)x/size;
            float dx = (tx - 0.5f)*2.0f;          // -1..1

            // Форма языка пламени: шире внизу, рвано вверху
            float width = 0.22f + 0.55f*ty;
            float n = tm_fbm2((float)x*0.08f, (float)y*0.05f - (float)size*0.02f, 3, seed);

            float alpha = 1.0f - fabsf(dx)/(width + n*0.35f);
            alpha = tm_clamp01(alpha*(1.15f - ty*0.4f));

            if (alpha <= 0.02f) continue;

            Color c;
            if (ty < 0.35f)      c = (Color){ 255, 240, 170, 255 };
            else if (ty < 0.65f) c = (Color){ 255, 170, 60, 255 };
            else                 c = (Color){ 220, 80, 20, 255 };

            c = grain(c, &rng, 0.06f);
            c.a = (unsigned char)(alpha*255.0f);
            putpix(&img, x, y, c);
        }
    }
    return img;
}

// --- Загрузка с диска --------------------------------------------------------

// Пробует <dir>/textures/<name>_hd.png, потом <dir>/textures/<name>.png
static bool try_load_file(Texture2D *out, const char *asset_dir, const char *name, bool hi_def)
{
    char path[512];

    if (hi_def)
    {
        snprintf(path, sizeof(path), "%s/textures/%s_hd.png", asset_dir, name);
        if (FileExists(path))
        {
            *out = LoadTexture(path);
            if (out->id > 0) return true;
        }
    }

    snprintf(path, sizeof(path), "%s/textures/%s.png", asset_dir, name);
    if (FileExists(path))
    {
        *out = LoadTexture(path);
        if (out->id > 0) return true;
    }

    return false;
}

void ttex_init(TTextureBank *bank, const char *asset_dir, bool hi_def)
{
    memset(bank, 0, sizeof(*bank));

    const char *names[TEX_INDEX_COUNT] = {
        "stone_floor", "stone_wall", "carpet", "wood", "metal", "torch_fire"
    };

    // Разрешение процедурных текстур: как в 2000-х, но с запасом на мипмапы
    const int gen_size[TEX_INDEX_COUNT] = { 256, 256, 256, 128, 128, 64 };

    for (int i = 0; i < TEX_INDEX_COUNT; i++)
    {
        snprintf(bank->name[i], sizeof(bank->name[i]), "%s", names[i]);

        if (try_load_file(&bank->tex[i], asset_dir, names[i], hi_def))
        {
            GenTextureMipmaps(&bank->tex[i]);
            SetTextureFilter(bank->tex[i], TEXTURE_FILTER_TRILINEAR);
            SetTextureWrap(bank->tex[i], TEXTURE_WRAP_REPEAT);
            bank->from_file[i] = true;
            TLOG_INFO("текстура '%s' взята из файла", names[i]);
            continue;
        }

        Image img = { 0 };
        switch ((TTextureIndex)i)
        {
            case TEX_INDEX_STONE_FLOOR: img = gen_stone(gen_size[i], 1234u, true);  break;
            case TEX_INDEX_STONE_WALL:  img = gen_stone(gen_size[i], 777u,  false); break;
            case TEX_INDEX_CARPET:      img = gen_carpet(gen_size[i], 4242u);       break;
            case TEX_INDEX_WOOD:        img = gen_wood(gen_size[i], 99u);           break;
            case TEX_INDEX_METAL:       img = gen_metal(gen_size[i], 5150u);        break;
            case TEX_INDEX_TORCH_FIRE:  img = gen_fire(gen_size[i], 31337u);        break;
            default: break;
        }

        bank->tex[i] = finish(img);
        bank->from_file[i] = false;
        TLOG_DEBUG("текстура '%s' сгенерирована процедурно", names[i]);
    }

    int from_files = 0;
    for (int i = 0; i < TEX_INDEX_COUNT; i++) if (bank->from_file[i]) from_files++;
    TLOG_INFO("текстуры готовы: %d из файлов, %d процедурных", from_files, TEX_INDEX_COUNT - from_files);
}


// --- Материалы из карты (TrenchBroom) ---------------------------------------
// В .map текстура записывается просто именем: "stone_wall", "brick_red".
// Здесь мы превращаем имя в настоящую текстуру:
//   1) assets/textures/<имя>[_hd].png — если такой файл есть;
//   2) иначе подбираем встроенную по смыслу слова (floor/пол, wall/стена,
//      carpet/ковёр, wood/дерево, metal/металл);
//   3) иначе — стена по умолчанию.
// Так карта из редактора выглядит осмысленно сразу, ещё до того,
// как нарисованы свои текстуры.

static int guess_builtin(const char *name)
{
    // Приводим к нижнему регистру для сравнения
    char low[64];
    int n = 0;
    for (const char *p = name; *p && n < (int)sizeof(low) - 1; p++)
        low[n++] = (char)((*p >= 'A' && *p <= 'Z') ? (*p - 'A' + 'a') : *p);
    low[n] = '\0';

    if (strstr(low, "carpet") || strstr(low, "rug") || strstr(low, "ков"))   return TEX_INDEX_CARPET;
    if (strstr(low, "wood")   || strstr(low, "plank") || strstr(low, "дерев")) return TEX_INDEX_WOOD;
    if (strstr(low, "metal")  || strstr(low, "iron")  || strstr(low, "steel")) return TEX_INDEX_METAL;
    if (strstr(low, "floor")  || strstr(low, "ground")|| strstr(low, "пол"))  return TEX_INDEX_STONE_FLOOR;
    if (strstr(low, "fire")   || strstr(low, "flame") || strstr(low, "torch_fire")) return TEX_INDEX_TORCH_FIRE;
    if (strstr(low, "wall")   || strstr(low, "brick") || strstr(low, "stone") || strstr(low, "стен"))
        return TEX_INDEX_STONE_WALL;

    return TEX_INDEX_STONE_WALL;
}

Texture2D ttex_get_by_name(TTextureBank *bank, const char *material,
                           const char *asset_dir, bool hi_def)
{
    if (!bank) return (Texture2D){ 0 };
    if (!material || !material[0]) return bank->tex[TEX_INDEX_STONE_WALL];

    // Уже загружали этот материал?
    for (int i = 0; i < bank->extra_count; i++)
        if (!strcmp(bank->extra_name[i], material)) return bank->extra[i];

    // Совпадает с одной из встроенных текстур по имени? (stone_wall и т.п.)
    for (int i = 0; i < TEX_INDEX_COUNT; i++)
        if (!strcmp(bank->name[i], material)) return bank->tex[i];

    // Пробуем файл
    Texture2D loaded = { 0 };
    if (try_load_file(&loaded, asset_dir, material, hi_def))
    {
        GenTextureMipmaps(&loaded);
        SetTextureFilter(loaded, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(loaded, TEXTURE_WRAP_REPEAT);

        if (bank->extra_count < TTEX_MAX_EXTRA)
        {
            int slot = bank->extra_count++;
            bank->extra[slot] = loaded;
            snprintf(bank->extra_name[slot], sizeof(bank->extra_name[slot]), "%s", material);
        }

        TLOG_INFO("материал '%s' взят из файла", material);
        return loaded;
    }

    // Файла нет — подставляем похожую встроенную и запоминаем решение,
    // чтобы не искать её каждый кадр и не засорять лог.
    int guess = guess_builtin(material);
    TLOG_DEBUG("материал '%s': файла нет, подставил '%s'", material, bank->name[guess]);
    return bank->tex[guess];
}

void ttex_shutdown(TTextureBank *bank)
{
    for (int i = 0; i < TEX_INDEX_COUNT; i++)
    {
        if (bank->tex[i].id > 0) UnloadTexture(bank->tex[i]);
    }

    for (int i = 0; i < bank->extra_count; i++)
    {
        if (bank->extra[i].id > 0) UnloadTexture(bank->extra[i]);
    }
    memset(bank, 0, sizeof(*bank));
}

// -----------------------------------------------------------------------------
//  Спрайты: трава «крестом»
// -----------------------------------------------------------------------------
//  Моделей нет, поэтому трава — это два плоских прямоугольника, поставленных
//  крест-накрест, с картинкой травы и прозрачным фоном. Приём ровно из
//  2004 года (так делали кусты и траву в Far Cry и Source).
//
//  Своя картинка: assets/textures/<имя>.png — например sprite_herb_1.png.
//  Нет файла — нарисуем пучок травы на прозрачном фоне кодом.
// -----------------------------------------------------------------------------
static Image gen_herb_sprite(int size, uint32_t seed)
{
    Image img = GenImageColor(size, size, (Color){ 0, 0, 0, 0 });

    TMRng rng;
    tm_rng_seed(&rng, seed);

    // 14 стеблей из одной точки у корней, каждый чуть наклонён
    for (int b = 0; b < 14; b++)
    {
        float bx = size*0.5f + (tm_rng_float(&rng)*2.0f - 1.0f)*size*0.16f;
        float by = size*0.97f;

        float lean = (tm_rng_float(&rng)*2.0f - 1.0f)*size*0.30f;
        float h = size*(0.45f + tm_rng_float(&rng)*0.50f);

        float tx = bx + lean;
        float ty = by - h;

        // стебель
        for (float k = 0.0f; k <= 1.0f; k += 0.02f)
        {
            int x = (int)(bx + (tx - bx)*k);
            int y = (int)(by + (ty - by)*k);

            Color c = { (unsigned char)(58 + 40*k), (unsigned char)(92 + 50*k), 46, 255 };

            int w = (k < 0.5f) ? 2 : 1;
            for (int d = -w; d <= w; d++)
                ImageDrawPixel(&img, x + d, y, c);
        }

        // листик у верхушки
        int lw = (int)(size*0.06f);
        for (int d = 0; d < lw; d++)
        {
            Color c = { 96, 140, 62, 255 };
            ImageDrawPixel(&img, (int)tx + d, (int)ty + d/2, c);
            ImageDrawPixel(&img, (int)tx - d, (int)ty + d/2, c);
        }
    }

    return img;
}

void tsprite_shutdown(TSpriteBank *bank)
{
    if (!bank) return;

    for (int i = 0; i < bank->count; i++)
        if (bank->list[i].tex.id > 0) UnloadTexture(bank->list[i].tex);

    bank->count = 0;
}

Texture2D tsprite_get(TSpriteBank *bank, const char *name, const char *asset_dir)
{
    Texture2D none = { 0 };
    if (!bank || !name || !name[0]) return none;

    for (int i = 0; i < bank->count; i++)
        if (!strcmp(bank->list[i].name, name)) return bank->list[i].tex;

    if (bank->count >= TSPRITE_MAX) return none;

    Texture2D tex = { 0 };

    // 1) своя картинка
    if (asset_dir && asset_dir[0])
    {
        char path[700];
        snprintf(path, sizeof(path), "%s/textures/%s.png", asset_dir, name);

        if (FileExists(path))
        {
            tex = LoadTexture(path);
            if (tex.id > 0) TLOG_INFO("спрайт '%s' взят из файла", name);
        }
    }

    // 2) нарисовали сами
    if (tex.id == 0)
    {
        uint32_t seed = 0;
        for (const char *c = name; *c; c++) seed = seed*131u + (unsigned char)*c;

        Image img = gen_herb_sprite(96, seed ? seed : 1u);
        tex = LoadTextureFromImage(img);
        UnloadImage(img);
    }

    if (tex.id == 0) return none;

    GenTextureMipmaps(&tex);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(tex, TEXTURE_WRAP_CLAMP);

    TSprite *sp = &bank->list[bank->count++];
    sp->tex = tex;
    sp->used = true;
    snprintf(sp->name, sizeof(sp->name), "%s", name);

    return tex;
}

