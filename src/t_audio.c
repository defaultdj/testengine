// =============================================================================
//  t_audio.c — синтез звуков «в духе 2004 года»
// =============================================================================
//  Идея: нам не нужен архив чужих сэмплов. Нужен набор коротких звуков,
//  которые узнаются на слух и не стоят ничего по лицензии — поэтому они
//  СЧИТАЮТСЯ математикой при запуске.
//
//  Все звуки — 22050 Гц, 16 бит, моно. Это ровно тот «тёплый, чуть грязный»
//  звук, который был в играх эпохи Source: не чище, чем нужно.
//
//  Приёмы простые:
//    * шум с фильтром (шаги, удары, капли);
//    * затухающая синусоида (монеты, «нашли предмет»);
//    * скользящая частота (скрип, вздох);
//    * медленный гул из двух почти совпадающих синусов (подземелье).
// =============================================================================
#include "t_audio.h"
#include "t_sndmap.h"
#include "t_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define AUDIO_RATE 22050

// -----------------------------------------------------------------------------
//  Генерация: общие помощники
// -----------------------------------------------------------------------------
//  Простой линейный конгруэнтный генератор: одинаковый на всех машинах,
//  чтобы звук не «прыгал» между запусками.
static unsigned int g_seed = 12345u;

static float frand(void)
{
    g_seed = g_seed*1664525u + 1013904223u;
    return (float)((g_seed >> 8) & 0xFFFF)/32768.0f - 1.0f;   // -1..1
}

static float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : (v > hi ? hi : v);
}

// Буфер для сборки звука перед отправкой в raylib
typedef struct TBuf {
    short *data;
    int    count;
    int    cap;
} TBuf;

static bool buf_alloc(TBuf *b, int frames)
{
    b->data = (short *)calloc((size_t)frames, sizeof(short));
    b->count = 0;
    b->cap = frames;
    return b->data != NULL;
}

static void buf_free(TBuf *b)
{
    free(b->data);
    b->data = NULL;
    b->count = 0;
    b->cap = 0;
}

static Wave buf_to_wave(TBuf *b)
{
    Wave w = { 0 };
    w.frameCount = (unsigned int)b->count;
    w.sampleRate = AUDIO_RATE;
    w.sampleSize = 16;
    w.channels = 1;
    w.data = b->data;
    return w;
}

// -----------------------------------------------------------------------------
//  Голоса
// -----------------------------------------------------------------------------

// Шаг: короткий шумовой «шлёпок» с фильтром, затухает за 0.09 с
static void synth_step(TBuf *b, float tone)
{
    int frames = (int)(AUDIO_RATE*0.09f);
    float lp = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (1.0f - t)*(1.0f - t);

        // Шум, сглаженный — получается «мягкий камень», а не «щелчок»
        lp += (frand() - lp)*0.35f;

        float s = lp*env*0.55f;

        // Чуть-чуть низкого тона — тело шага
        s += sinf(2.0f*PI*(70.0f*tone)*t)*env*0.18f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Приземление: тяжелее и ниже шага
static void synth_land(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.22f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (1.0f - t);
        env *= env;

        float thump = sinf(2.0f*PI*(55.0f - 18.0f*t)*t);
        float noise = frand()*0.25f;

        float s = (thump*0.8f + noise)*env*0.7f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Взял предмет: две ноты вверх, коротко
static void synth_pickup(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.14f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = (t < 0.04f) ? (t/0.04f) : (1.0f - (t - 0.04f)/0.96f);

        float freq = (t < 0.5f) ? 620.0f : 930.0f;
        float s = sinf(2.0f*PI*freq*t)*env*0.30f;
        s += sinf(2.0f*PI*freq*2.0f*t)*env*0.08f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Монеты: дребезг из трёх высоких частот с быстрым затуханием
static void synth_coin(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.30f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-9.0f*t);

        float s = sinf(2.0f*PI*1780.0f*t)*0.30f
                + sinf(2.0f*PI*2410.0f*t)*0.20f
                + sinf(2.0f*PI*3120.0f*t)*0.12f;

        // Дребезг: медленная амплитудная модуляция
        s *= (0.75f + 0.25f*sinf(2.0f*PI*38.0f*t))*env;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Скрип: узкий шум с «качающейся» частотой — дерево о дерево
static void synth_creak(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.55f);
    float y1 = 0.0f, y2 = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = sinf(PI*t);            // плавно нарастает и гаснет

        // Узкополосный шум через два полюса
        float n = frand();
        float coef = 0.88f + 0.06f*sinf(2.0f*PI*3.0f*t);
        y1 = y1*coef + n*(1.0f - coef);
        y2 = y2*coef + y1*(1.0f - coef);

        float s = y2*env*1.7f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Капля: резкий «пик» с водянистым послезвучием
static void synth_drip(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.35f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-12.0f*t);

        float freq = 900.0f + 1400.0f*t;      // скольжение вверх
        float s = sinf(2.0f*PI*freq*t)*env*0.35f;

        // Капля чуть «плюхает»
        if (t < 0.02f) s += frand()*0.15f*(1.0f - t/0.02f);

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Урон: короткий глухой удар + шум
static void synth_hurt(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.25f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-6.0f*t);

        float s = sinf(2.0f*PI*(150.0f - 90.0f*t)*t)*env*0.55f;
        s += frand()*env*0.25f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Вздох: шум через «дыхательный» фильтр, две фазы
static void synth_breath(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.9f);
    float lp = 0.0f;

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;

        // вдох (0..0.45) и выдох (0.55..1), между ними тишина
        float env = 0.0f;
        if (t < 0.45f)      env = sinf(PI*t/0.45f);
        else if (t > 0.55f) env = sinf(PI*(t - 0.55f)/0.45f)*0.8f;

        lp += (frand() - lp)*(0.10f + 0.06f*sinf(2.0f*PI*2.0f*t));

        float s = lp*env*0.55f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Крафт: три ноты вверх, «сделал вещь»
static void synth_craft(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.35f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-3.0f*t);

        float step = (t < 0.33f) ? 0.0f : (t < 0.66f ? 1.0f : 2.0f);
        float freq = 392.0f*powf(1.26f, step);

        float s = sinf(2.0f*PI*freq*t)*env*0.28f;
        s += sinf(2.0f*PI*freq*1.5f*t)*env*0.10f;

        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Отказ: короткий низкий «буп»
//  Удар киркой: короткий металлический звон поверх глухого стука камня.
//  Это только запасной вариант — на диске его перебивает snd_mine из
//  чужого набора (physics/metal/...). Но без него в чистой песочнице
//  удар был бы беззвучным, а беззвучный удар читается как «не сработало».
static void synth_mine(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.22f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-9.0f*t);

        // Три частоты «металла» — не гармоники, а именно расстроенные
        // обертоны: так звенит сталь, а не нота.
        float ring = sinf(2.0f*PI*1630.0f*t)*0.30f
                   + sinf(2.0f*PI*2400.0f*t)*0.18f
                   + sinf(2.0f*PI*3110.0f*t)*0.10f;

        // И низкий стук породы под звоном.
        float thud = sinf(2.0f*PI*(120.0f - 40.0f*t)*t)*expf(-16.0f*t)*0.45f;

        float s = (ring*env + thud)*0.9f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

static void synth_deny(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*0.16f);

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)frames;
        float env = expf(-7.0f*t);

        float s = sinf(2.0f*PI*(190.0f - 40.0f*t)*t)*env*0.40f;
        b->data[b->count++] = (short)(clampf(s, -1.0f, 1.0f)*30000.0f);
    }
}

// Гул подземелья: две почти совпадающие низкие синусоиды дают «биения»
static void synth_hum(TBuf *b)
{
    int frames = (int)(AUDIO_RATE*3.0f);      // три секунды, играем в петлю

    for (int i = 0; i < frames; i++)
    {
        float t = (float)i/(float)AUDIO_RATE;

        float s = sinf(2.0f*PI*48.0f*t)*0.20f
                + sinf(2.0f*PI*48.7f*t)*0.16f
                + sinf(2.0f*PI*96.5f*t)*0.05f;

        // Плавный вход-выход, чтобы петля не «щёлкала» на стыке
        float edge = 1.0f;
        float tedge = 0.15f;
        if (t < tedge) edge = t/tedge;
        float left = (float)(frames - i)/(float)AUDIO_RATE;
        if (left < tedge) edge = (edge < left/tedge) ? edge : left/tedge;

        b->data[b->count++] = (short)(clampf(s*edge, -1.0f, 1.0f)*30000.0f);
    }
}

// -----------------------------------------------------------------------------
//  Загрузка
// -----------------------------------------------------------------------------
typedef void (*TSynth)(TBuf *, float);

static bool make_sound(Sound *out, TSynth fn, float arg)
{
    TBuf buf;
    int frames = (int)(AUDIO_RATE*1.0f);

    // Запас на самый длинный звук
    if (!buf_alloc(&buf, frames*4)) return false;

    if (fn) fn(&buf, arg);

    Wave w = buf_to_wave(&buf);
    Sound s = LoadSoundFromWave(w);

    // Данные уже скопированы в звук — буфер можно освобождать
    buf_free(&buf);

    if (!IsSoundValid(s)) return false;

    *out = s;
    return true;
}

// Обёртки под сигнатуру «одна функция — один звук»
static void s_step(TBuf *b, float tone)  { synth_step(b, tone > 0.0f ? tone : 1.0f); }
static void s_land(TBuf *b, float a)     { (void)a; synth_land(b); }
static void s_pickup(TBuf *b, float a)   { (void)a; synth_pickup(b); }
static void s_coin(TBuf *b, float a)     { (void)a; synth_coin(b); }
static void s_creak(TBuf *b, float a)    { (void)a; synth_creak(b); }
static void s_drip(TBuf *b, float a)     { (void)a; synth_drip(b); }
static void s_hurt(TBuf *b, float a)     { (void)a; synth_hurt(b); }
static void s_breath(TBuf *b, float a)   { (void)a; synth_breath(b); }
static void s_craft(TBuf *b, float a)    { (void)a; synth_craft(b); }
static void s_deny(TBuf *b, float a)     { (void)a; synth_deny(b); }
static void s_mine(TBuf *b, float a)     { (void)a; synth_mine(b); }
static void s_hum(TBuf *b, float a)      { (void)a; synth_hum(b); }

// -----------------------------------------------------------------------------
//  Паки звуков
// -----------------------------------------------------------------------------
//  Обходим папку пака: файлы и подпапки. Имя звука = «подпапка/файл» без расширения.
//  Так структура повторяет Source (physics/, ambient/, buttons/, npc/, ui/).
//  Форматы: .wav и .ogg — raylib читает оба.
static const char *sound_ext(const char *base)
{
    static const char *exts[] = { ".wav", ".ogg", ".flac", ".mp3" };
    size_t blen = strlen(base);

    for (int i = 0; i < (int)(sizeof(exts)/sizeof(exts[0])); i++)
    {
        size_t elen = strlen(exts[i]);
        if (blen > elen && tstr_ieq(base + blen - elen, exts[i])) return exts[i];
    }

    return NULL;
}

static int scan_pack_dir(TAudio *a, const char *dir, const char *prefix, int depth)
{
    if (!a || depth > 3) return 0;

    FilePathList files = LoadDirectoryFiles(dir);

    int added = 0;

    for (unsigned int i = 0; i < files.count; i++)
    {
        const char *path = files.paths[i];

        // Имя файла без каталога
        const char *base = path;
        for (const char *p = path; *p; p++)
            if (*p == '/') base = p + 1;

        // Папка? Тогда заходим внутрь с префиксом.
        // DirectoryExists() есть не везде (и в тестовой заглушке ведёт себя
        // иначе), поэтому проверяем по расширению: ведём себя предсказуемо.
        const char *ext = sound_ext(base);

        if (!ext)
        {
            char sub_prefix[TAUDIO_NAME_MAX*2];
            if (prefix[0]) snprintf(sub_prefix, sizeof(sub_prefix), "%s/%s", prefix, base);
            else           snprintf(sub_prefix, sizeof(sub_prefix), "%s", base);

            added += scan_pack_dir(a, path, sub_prefix, depth + 1);
            continue;
        }

        size_t len = strlen(base);
        size_t ext_len = strlen(ext);
        if (len <= ext_len) continue;

        if (a->pack_count >= TAUDIO_MAX)
        {
            TLOG_WARN("пак звуков полон: %d файлов", TAUDIO_MAX);
            break;
        }

        Sound snd = LoadSound(path);
        if (!IsSoundValid(snd))
        {
            TLOG_WARN("звук не загрузился: %s", path);
            continue;
        }

        TSample *sm = &a->pack[a->pack_count++];

        char stem[TAUDIO_NAME_MAX];
        int copy = (int)(len - ext_len);
        if (copy > (int)sizeof(stem) - 1) copy = (int)sizeof(stem) - 1;
        memcpy(stem, base, (size_t)copy);
        stem[copy] = '\0';

        if (prefix[0]) snprintf(sm->name, sizeof(sm->name), "%s/%s", prefix, stem);
        else           snprintf(sm->name, sizeof(sm->name), "%s", stem);

        sm->sound = snd;
        added++;
    }

    UnloadDirectoryFiles(files);
    return added;
}

int taudio_load_pack(TAudio *a, const char *assets_dir, const char *pack)
{
    if (!a || !assets_dir || !pack || !pack[0]) return 0;

    // Запоминаем корень: по нему taudio_play_role соберёт путь к файлу,
    // которого нет в списке пака (файлы, найденные по карте ролей).
    snprintf(a->assets_dir, sizeof(a->assets_dir), "%s", assets_dir);

    char dir[700];
    snprintf(dir, sizeof(dir), "%s/audio/%s", assets_dir, pack);

    if (!DirectoryExists(dir))
    {
        TLOG_INFO("пака звуков «%s» нет — работаем на встроенных", pack);
        return 0;
    }

    int before = a->pack_count;
    int n = scan_pack_dir(a, dir, "", 0);

    // Ничего не «сбрасываем»: счётчик уже вырос внутри обхода. Раньше здесь
    // pack_count обнулялся, и пак терялся целиком.
    if (n <= 0)
    {
        a->pack_count = before;
        return 0;
    }

    snprintf(a->pack_name, sizeof(a->pack_name), "%s", pack);

    if (!strcmp(pack, "custom"))
        TLOG_INFO("свои звуки: %d файлов (перекрывают пак «hl2like»)", n);
    else if (!strcmp(pack, TAUDIO_FOREIGN_PACK))
        TLOG_INFO("звуки набора «%s»: %d файлов", pack, n);
    else
        TLOG_INFO("пак звуков «%s»: %d файлов", pack, n);
    return n;
}

int taudio_pack_count(const TAudio *a) { return a ? a->pack_count : 0; }

// Файл — вариант шага? ОДИН признак: он лежит в папке steps/.
//
// Имя внутри папки любое (concrete1.wav, камень-мокрый-1.wav) — человек
// приносит готовые записи и переименовывать их не станет.
//
// Почему НЕ «имя начинается с step_»: так назывались наши ui/step_stone_*,
// и это правило смешивало их с чужими файлами в один набор. Игрок сказал
// прямо: нужны только его звуки, а не смесь с репозиторием. Наши шаги
// удалены из пака вовсе, а правило осталось одно — папка.
static bool is_step_variant(const char *name)
{
    if (!name || !name[0]) return false;

    if (!strncmp(name, "steps/", 6)) return true;
    if (strstr(name, "/steps/")) return true;

    return false;
}

int taudio_collect_steps(const TAudio *a, const char **names, int max)
{
    if (!a) return 0;

    int found = 0;

    // Идём С КОНЦА — тем же правилом, что pack_find: если звук с одним и тем
    // же именем лежит и в hl2like/, и в custom/, играть должен custom.
    // Поэтому варианты в списке идут в порядке «свой важнее встроенного».
    for (int i = a->pack_count - 1; i >= 0; i--)
    {
        const char *name = a->pack[i].name;
        if (!is_step_variant(name)) continue;

        // Один и тот же файл может лежать и в hl2like/, и в custom/ — имя у
        // них общее. Без этой проверки такой вариант попадал бы в список
        // дважды и звучал вдвое чаще остальных. Играет всё равно последний
        // (его и найдёт pack_find), поэтому повтор просто пропускаем.
        if (names)
        {
            bool dup = false;
            for (int j = 0; j < found && j < max; j++)
                if (!strcmp(names[j], name)) { dup = true; break; }

            if (dup) continue;
        }

        if (names && found < max) names[found] = name;
        found++;
    }

    return (names && found > max) ? max : found;
}

const char *taudio_pack_name(const TAudio *a) { return a ? a->pack_name : ""; }

// Ищем с конца: паки грузятся по очереди, и последний важнее — так
// папка custom/ может перекрыть любой звук из hl2like/, не трогая его.
static int pack_find(const TAudio *a, const char *name)
{
    if (!a || !name || !name[0]) return -1;

    for (int i = a->pack_count - 1; i >= 0; i--)
        if (!strcmp(a->pack[i].name, name)) return i;

    return -1;
}

// Есть ли такой звук в паке. Нужно тестам: имя с папкой («physics/...»)
// или без неё — ошибка в строке не видна до запуска, а звук просто молчит.
bool taudio_has_named(const TAudio *a, const char *name)
{
    return pack_find(a, name) >= 0;
}

bool taudio_play_named(TAudio *a, const char *name, float pitch, float volume)
{
    if (!a || !a->ready) return false;

    int i = pack_find(a, name);
    if (i < 0) return false;   // нет такого — вызывающий сыграет запасной

    if (pitch <= 0.0f) pitch = 1.0f;
    if (volume <= 0.0f) volume = 1.0f;

    SetSoundVolume(a->pack[i].sound, a->volume*volume);
    SetSoundPitch(a->pack[i].sound, clampf(pitch, 0.5f, 2.0f));
    PlaySound(a->pack[i].sound);

    a->played++;
    return true;
}

// -----------------------------------------------------------------------------
//  Звук по роли (карта ролей — t_sndmap.c)
// -----------------------------------------------------------------------------
//  Правило говорит «snd_coin: ambient/levels/labs/coinslot1, ui/coin». Здесь
//  решается, ЧТО из этого реально есть на диске, и играется первое найденное.

// Расширения, которые движок читает — в том порядке, в каком пробуем.
static const char *const k_snd_exts[] = { ".wav", ".ogg", ".flac", ".mp3" };

// Имя файла для роли в паке folder: нашлось ли и что именно.
// Возвращает true и пишет в out имя, по которому потом зовётся pack_find.
static bool role_in_pack(const TAudio *a, const char *folder, const char *key,
                         char *out, int cap)
{
    char name[TAUDIO_NAME_MAX*2];

    // Два вида имени: с папкой набора («gl2/ui/coin») и без неё («ui/coin»).
    // Второй — наш hl2like: там имена уже разложены по категориям, и папки
    // набора в них нет. Без этой пары правило не находило бы свой же пак.
    if (folder && folder[0])
    {
        snprintf(name, sizeof(name), "%s/%s", folder, key);
        if (pack_find(a, name) >= 0)
        {
            snprintf(out, (size_t)cap, "%s", name);
            return true;
        }
    }

    if (pack_find(a, key) < 0) return false;

    snprintf(out, (size_t)cap, "%s", key);
    return true;
}

// Прямой путь к файлу мимо списка пака: assets/audio/<folder>/<key>.<ext>.
// Нужен для чужих наборов, где имя может быть длиннее TAUDIO_NAME_MAX*2 или
// файл лежит глубже, чем листинг пака успел обойти.
static bool role_on_disk(const TAudio *a, const char *folder, const char *key,
                         char *out, int cap)
{
    if (!a->assets_dir[0] || !folder || !folder[0]) return false;

    for (int e = 0; e < (int)T_ARRAY_COUNT(k_snd_exts); e++)
    {
        snprintf(out, (size_t)cap, "%s/audio/%s/%s%s",
                 a->assets_dir, folder, key, k_snd_exts[e]);

        if (FileExists(out)) return true;
    }

    // Папка могла быть вложена на уровень: assets/audio/gl2/sound/...
    // Это обычная ошибка распаковки архива, и искать её дешевле, чем
    // объяснять человеку, куда класть.
    for (int e = 0; e < (int)T_ARRAY_COUNT(k_snd_exts); e++)
    {
        snprintf(out, (size_t)cap, "%s/audio/%s/sound/%s%s",
                 a->assets_dir, folder, key, k_snd_exts[e]);

        if (FileExists(out)) return true;
    }

    return false;
}

bool taudio_has_role(const TAudio *a, const char *role, const char *folder)
{
    if (!a || !role) return false;

    int idx = tsnd_index(role);
    if (idx < 0) return false;

    const TSndRule *r = tsnd_rule(idx);
    if (!r) return false;

    char name[TAUDIO_NAME_MAX*2];
    char path[700];

    for (int k = 0; k < r->key_count; k++)
    {
        if (role_in_pack(a, folder, r->key[k], name, sizeof(name))) return true;
        if (role_on_disk(a, folder, r->key[k], path, sizeof(path))) return true;
    }

    return false;
}

// Кэш звуков, сыгранных напрямую с диска.
//
// Зачем: шаг играется несколько раз в секунду, и LoadSound на каждый шаг —
// это чтение файла с диска посреди кадра (видимый рывок). Держим столько же,
// сколько пак (TAUDIO_MAX), но отдельно: эти файлы и в паке не лежали.
#define TAUDIO_DISK_MAX 24

typedef struct TDiskSound {
    char  path[700];
    Sound sound;
} TDiskSound;

static TDiskSound g_disk[TAUDIO_DISK_MAX];
static int        g_disk_count = 0;

// Взять звук по пути: из кэша или с диска. NULL-путь/нет файла — невалидный.
static Sound disk_sound_get(const char *path)
{
    for (int i = 0; i < g_disk_count; i++)
        if (!strcmp(g_disk[i].path, path)) return g_disk[i].sound;

    Sound s = LoadSound(path);
    if (!IsSoundValid(s)) return s;

    if (g_disk_count < TAUDIO_DISK_MAX)
    {
        snprintf(g_disk[g_disk_count].path, sizeof(g_disk[g_disk_count].path), "%s", path);
        g_disk[g_disk_count].sound = s;
        g_disk_count++;
    }
    else
    {
        // Кэш полон: играем и освобождаем. Худший случай — снова читать
        // с диска, но 24 файла покрывают шаги, монеты и щелчки с запасом.
        UnloadSound(s);
        s = LoadSound(path);
    }

    return s;
}

void taudio_forget_disk_sounds(void)
{
    for (int i = 0; i < g_disk_count; i++)
        if (IsSoundValid(g_disk[i].sound)) UnloadSound(g_disk[i].sound);

    memset(g_disk, 0, sizeof(g_disk));
    g_disk_count = 0;
}

// Какой файл сыграл последний вызов taudio_play_role.
//
// Наружу ради проверяемости: «роль-набор чередует варианты» иначе не
// увидеть — PlaySound в тестах ничего не сообщает, и тест проверял бы
// только счётчик вызовов. Ровно та же причина, по которой у рамки наружу
// вынесен tinter_frame_target_index.
static char g_last_role_key[TSDM_KEY_LEN];

const char *taudio_last_role_key(void) { return g_last_role_key; }

// Один проход по кандидатам роли: найти и сыграть ОДИН файл.
//
// only_foreign = true  — смотрим только скачанный набор (папка folder) и диск;
// only_foreign = false — смотрим пак (наш hl2like и custom) и диск.
//
// Зачем два прохода: у роли-набора сперва должны играть файлы ИЗ НАБОРА.
// Иначе наш запасной (physics/wood_break из hl2like) оказывался в списке
// набора и перебивал траву из скачанного HL2 — игрок слышал дерево вместо
// шелеста, хотя скачал правильные файлы.
static bool role_pass(TAudio *a, const TSndRule *r, int start,
                      float pitch, float volume, const char *folder,
                      bool only_foreign)
{
    char name[TAUDIO_NAME_MAX*2];
    char path[700];

    for (int n = 0; n < r->key_count; n++)
    {
        int k = (start + n) % r->key_count;

        // 1) файл на диске: сперва чужая папка, потом наш пак.
        //    У нашего пака в имени нет префикса folder, поэтому role_on_disk
        //    с чужой папкой его и не найдёт — порядок получается сам.
        if (role_on_disk(a, folder, r->key[k], path, sizeof(path)))
        {
            Sound s = disk_sound_get(path);
            if (!IsSoundValid(s)) continue;

            if (pitch <= 0.0f) pitch = 1.0f;
            if (volume <= 0.0f) volume = 1.0f;

            SetSoundVolume(s, a->volume*volume);
            SetSoundPitch(s, clampf(pitch, 0.5f, 2.0f));
            PlaySound(s);

            snprintf(g_last_role_key, sizeof(g_last_role_key), "%s", r->key[k]);
            a->played++;
            return true;
        }

        // 2) файл уже в паке (наш hl2like или custom)
        if (!only_foreign && role_in_pack(a, folder, r->key[k], name, sizeof(name)))
        {
            if (taudio_play_named(a, name, pitch, volume))
            {
                snprintf(g_last_role_key, sizeof(g_last_role_key), "%s", r->key[k]);
                return true;
            }
            continue;
        }
    }

    return false;
}

bool taudio_play_role(TAudio *a, const char *role, float pitch, float volume,
                      const char *folder)
{
    if (!a || !a->ready || !role) return false;

    int idx = tsnd_index(role);
    if (idx < 0) return false;

    const TSndRule *r = tsnd_rule(idx);
    if (!r) return false;

    g_last_role_key[0] = '\0';

    // Порядок перебора:
    //   обычная роль — первый найденный вариант (порядок предпочтения);
    //   роль-набор   — СЛУЧАЙНЫЙ из найденных, со сдвигом на каждом вызове.
    //
    // Зачем сдвиг, а не «первый»: у HL2 материал записан четырьмя файлами,
    // и если всегда брать первый, срыв травы звучит одной и той же записью.
    int start = 0;
    if (r->rotating && r->key_count > 1)
    {
        start = (int)((g_seed >> 8) % (unsigned)r->key_count);
        g_seed = g_seed*1664525u + 1013904223u;
    }

    // У набора: сперва только файлы набора, и лишь потом наш пак. Иначе
    // наш запасной вариант перебивает скачанные, и «своё» не слышно.
    if (r->rotating)
    {
        if (role_pass(a, r, start, pitch, volume, folder, true)) return true;
        return role_pass(a, r, 0, pitch, volume, folder, false);
    }

    return role_pass(a, r, start, pitch, volume, folder, false);
}

bool taudio_role_rotates(const char *role)
{
    const TSndRule *r = tsnd_rule(tsnd_index(role));
    return r ? r->rotating : false;
}

// Петля: раньше мы просто звали PlaySound раз в начале игры, и гул
// обрывался через 3 секунды. Теперь помним, что играем петлёй, и в
// taudio_update перезапускаем, когда файл доиграл.
bool taudio_play_named_loop(TAudio *a, const char *name, float volume)
{
    if (!a || !a->ready) return false;
    if (volume <= 0.0f) volume = 1.0f;

    // Уже играет эта же петля — только подкручиваем громкость
    if (a->pack_loop >= 0 && a->pack_loop < a->pack_count &&
        !strcmp(a->pack[a->pack_loop].name, name ? name : ""))
    {
        a->pack_loop_volume = volume;
        SetSoundVolume(a->pack[a->pack_loop].sound, a->volume*volume);
        return true;
    }

    int i = pack_find(a, name);
    if (i < 0) return false;

    taudio_stop_named_loop(a);

    SetSoundVolume(a->pack[i].sound, a->volume*volume);
    SetSoundPitch(a->pack[i].sound, 1.0f);
    PlaySound(a->pack[i].sound);

    a->pack_loop = i;
    a->pack_loop_volume = volume;
    a->played++;
    return true;
}

void taudio_stop_named_loop(TAudio *a)
{
    if (!a) return;

    if (a->pack_loop >= 0 && a->pack_loop < a->pack_count)
        StopSound(a->pack[a->pack_loop].sound);

    a->pack_loop = -1;
}

// Зовётся каждый кадр: петля кончилась — начинаем снова.
void taudio_update(TAudio *a)
{
    if (!a) return;
    if (a->pack_loop < 0 || a->pack_loop >= a->pack_count) return;

    Sound s = a->pack[a->pack_loop].sound;

    if (!IsSoundPlaying(s))
    {
        SetSoundVolume(s, a->volume*a->pack_loop_volume);
        SetSoundPitch(s, 1.0f);
        PlaySound(s);
    }
}

bool taudio_init(TAudio *a, const char *assets_dir)
{
    if (!a) return false;
    memset(a, 0, sizeof(*a));
    a->volume = 0.7f;
    a->pack_loop = -1;
    a->last_step = -1;   // «ещё ничего не играли», а не «сыграл нулевой»

    InitAudioDevice();

    struct { TSoundId id; TSynth fn; float arg; const char *name; } table[] = {
        { TSND_STEP,   s_step,   1.0f, "step"   },
        { TSND_LAND,   s_land,   0.0f, "land"   },
        { TSND_PICKUP, s_pickup, 0.0f, "pickup" },
        { TSND_COIN,   s_coin,   0.0f, "coin"   },
        { TSND_CREAK,  s_creak,  0.0f, "creak"  },
        { TSND_DRIP,   s_drip,   0.0f, "drip"   },
        { TSND_HURT,   s_hurt,   0.0f, "hurt"   },
        { TSND_BREATH, s_breath, 0.0f, "breath" },
        { TSND_CRAFT,  s_craft,  0.0f, "craft"  },
        { TSND_DENY,   s_deny,   0.0f, "deny"   },
        { TSND_HUM,    s_hum,    0.0f, "hum"    },
        { TSND_MINE,   s_mine,   0.0f, "mine"   },
    };

    int loaded = 0;

    for (int i = 0; i < (int)(sizeof(table)/sizeof(table[0])); i++)
    {
        Sound snd = { 0 };
        if (make_sound(&snd, table[i].fn, table[i].arg))
        {
            a->sounds[table[i].id] = snd;
            loaded++;
        }
        else
        {
            TLOG_WARN("звук «%s» не собрался", table[i].name);
        }
    }

    // Если рядом с игрой лежит свой .wav/.ogg — он важнее синтезированного.
    // Так можно заменить любой звук, не трогая код.
    {
        const char *names[TSND_COUNT] = {
            "step", "land", "pickup", "coin", "creak", "drip",
            "hurt", "breath", "craft", "deny", "hum"
        };

        for (int i = 0; i < TSND_COUNT; i++)
        {
            char path[600];
            const char *exts[2] = { "wav", "ogg" };
            bool found = false;

            for (int e = 0; e < 2 && !found; e++)
            {
                snprintf(path, sizeof(path), "%s/audio/%s.%s", assets_dir, names[i], exts[e]);
                if (!FileExists(path)) continue;

                Sound custom = LoadSound(path);
                if (!IsSoundValid(custom)) continue;

                if (IsSoundValid(a->sounds[i])) UnloadSound(a->sounds[i]);
                a->sounds[i] = custom;
                found = true;
            }

            if (!found) continue;

            TLOG_INFO("звук «%s» взят из файла: %s", names[i], path);
        }
    }

    a->ready = (loaded > 0);
    SetMasterVolume(a->volume);

    TLOG_INFO("звук: собрано %d из %d", loaded, (int)TSND_COUNT);

    // Пак с диска (если есть) — он расширяет набор, а не заменяет:
    // встроенные всегда работают, даже если папки нет.
    taudio_load_pack(a, assets_dir, "hl2like");

    // Личные звуки игрока. Грузим вторыми, поэтому они перекрывают пак:
    // положил assets/audio/custom/ui/coin.wav — услышишь его, а не наш.
    taudio_load_pack(a, assets_dir, "custom");

    // Скачанный чужой набор (папка sound/ из HL2) — третьим, он самый
    // важный: игрок скачал его специально. Перекрывать его можно, положив
    // файл в custom/ с ТЕМ ЖЕ путём внутри набора (custom/player/heartbeat1).
    //
    // Папки нет — 0 файлов и одна строка в логе. Игра при этом работает:
    // карта ролей откатывается на наш hl2like, а затем на синтез.
    taudio_load_pack(a, assets_dir, TAUDIO_FOREIGN_PACK);

    // Карта ролей: встроенная таблица + свои правила из
    // assets/audio/custom/roles.txt. Читается ПОСЛЕ паков — правила не
    // зависят от того, что уже загрузилось, но лог идёт по порядку.
    tsnd_reset();
    tsnd_load(assets_dir);

    return a->ready;
}

void taudio_shutdown(TAudio *a)
{
    if (!a) return;

    taudio_stop_named_loop(a);
    taudio_forget_disk_sounds();

    for (int i = 0; i < TSND_COUNT; i++)
        if (IsSoundValid(a->sounds[i])) UnloadSound(a->sounds[i]);

    for (int i = 0; i < a->pack_count; i++)
        if (IsSoundValid(a->pack[i].sound)) UnloadSound(a->pack[i].sound);

    memset(a, 0, sizeof(*a));

    CloseAudioDevice();
}

void taudio_play(TAudio *a, TSoundId id, float pitch)
{
    if (!a || !a->ready) return;
    if (id < 0 || id >= TSND_COUNT) return;
    if (!IsSoundValid(a->sounds[id])) return;

    if (pitch <= 0.0f) pitch = 1.0f;
    pitch = clampf(pitch, 0.5f, 2.0f);

    SetSoundVolume(a->sounds[id], a->volume);
    SetSoundPitch(a->sounds[id], pitch);
    PlaySound(a->sounds[id]);

    a->played++;
}

// Проиграть шаг из папки скачанного набора (player/footsteps/…).
//
// Почему отдельно, а не через роль: у шага не один файл, а набор вариантов,
// и играть надо СЛУЧАЙНЫЙ из них, с запретом повтора. Роль же отдаёт первый
// найденный — для шага это был бы «метроном» из одного файла.
//
// Возвращает номер сыгранного варианта (0..N-1) или -1, если файлов набора
// нет — тогда вызывающий идёт дальше, к своим файлам в custom/steps/.
//
// Наружу — ради проверяемости: taudio_step ничего не сообщает о том, что
// сыграл, и «набор нашёлся» и «варианты чередуются» иначе не увидеть. Это
// тот же приём, что tinter_frame_target_index у рамки.
int taudio_step_foreign(TAudio *a, float speed01)
{
    // Кандидаты: папка набора. Ищем в нашем Assets-каталоге по прямому пути,
    // потому что пак мог не загрузиться (нет папки, переполнен).
    static const char *const dirs[] = {
        "player/footsteps",   // HL2: concrete1..4, wood1..4, gravel1..4…
        "physics/footsteps",
    };

    static const char *const exts[] = { ".wav", ".ogg" };
    static const char *const tones[] = { "concrete", "wood", "gravel", "tile", "dirt" };

    char path[700];

    // Пути целиком, а не имена: файла в паке нет, играем по полному пути,
    // и он же служит ключом кэша (два набора могут дать одинаковые имена).
    char        names[TAUDIO_STEP_VARIANTS][700];
    const char *found[TAUDIO_STEP_VARIANTS];
    int         n = 0;

    // Материал пола у нас сейчас один — камень/бетон. Когда появится
    // определение поверхности под ногами, здесь будет выбор по нему.
    for (int d = 0; d < (int)T_ARRAY_COUNT(dirs) && n < TAUDIO_STEP_VARIANTS; d++)
    {
        for (int t = 0; t < 1; t++)   // только concrete: пол в игре каменный
        {
            for (int v = 1; v <= 4 && n < TAUDIO_STEP_VARIANTS; v++)
            {
                for (int e = 0; e < (int)T_ARRAY_COUNT(exts); e++)
                {
                    char rel[TAUDIO_NAME_MAX*2];
                    snprintf(rel, sizeof(rel), "%s/%s%d%s", dirs[d], tones[t], v, exts[e]);

                    snprintf(path, sizeof(path), "%s/audio/%s/%s",
                             a->assets_dir, TAUDIO_FOREIGN_PACK, rel);

                    if (!FileExists(path))
                    {
                        // Распаковали с лишним уровнем: gl2/sound/...
                        snprintf(path, sizeof(path), "%s/audio/%s/sound/%s",
                                 a->assets_dir, TAUDIO_FOREIGN_PACK, rel);
                    }

                    if (!FileExists(path)) continue;

                    // Имя для кэша — сам путь: он уже полный и уникальный.
                    snprintf(names[n], sizeof(names[n]), "%.*s",
                             (int)sizeof(names[n]) - 1, path);
                    found[n] = names[n];
                    n++;
                    break;      // расширение нашли — следующий вариант
                }
            }
        }
    }

    if (n == 0) return -1;

    // Выбор тот же, что у своих шагов: свой ГСЧ, без повтора подряд.
    int pick = (int)((g_seed >> 16) % (unsigned)n);
    g_seed = g_seed*1664525u + 1013904223u;

    if (n > 1 && pick == a->last_step) pick = (pick + 1) % n;
    a->last_step = pick;

    Sound s = disk_sound_get(found[pick]);
    if (!IsSoundValid(s)) return -1;

    float base = 0.92f + speed01*0.22f;
    float jitter = 0.96f + ((float)(g_seed % 1000)/1000.0f)*0.08f;

    SetSoundVolume(s, a->volume);
    SetSoundPitch(s, clampf(base*jitter, 0.5f, 2.0f));
    PlaySound(s);

    a->played++;
    return pick;
}

void taudio_step(TAudio *a, float speed01)
{
    if (!a || !a->ready) return;

    // Чем быстрее идёшь, тем выше и «чаще» шаг. Небольшой разброс тона —
    // чтобы шаги не звучали как метроном (это была частая жалоба в 2004-м).
    float base = 0.92f + speed01*0.22f;
    float jitter = 0.96f + ((float)(g_seed % 1000)/1000.0f)*0.08f;

    // Шаг из скачанного набора: у HL2 шаги лежат отдельной папкой
    // (player/footsteps/), и человек ждёт, что они заиграют сразу — без
    // переименования в steps/. Правило набора остаётся прежним, просто
    // папок, откуда берутся варианты, теперь две; свои важнее.
    if (taudio_step_foreign(a, speed01) >= 0) return;

    // Набор шагов — свои файлы из custom/steps/. В паке hl2like шагов
    // больше нет (их удалили по просьбе игрока): смесь «мои + наши»
    // звучала как чужие шаги между его записями.
    //
    // Нет своих файлов — играет встроенный синтез ниже. Это не заглушка
    // «вместо», а обычный звук движка: игра не должна оставаться без шага.
    const char *names[TAUDIO_STEP_VARIANTS];
    int n = taudio_collect_steps(a, names, TAUDIO_STEP_VARIANTS);

    if (n > 0)
    {
        // Выбор — из своего ГСЧ, а не rand(): тот зависит от вызовов в других
        // местах кадра, и «случайный» шаг начинал повторяться. Плюс запрет
        // двух одинаковых подряд — иначе на слух всё равно «один звук».
        int pick = (int)((g_seed >> 16) % (unsigned)n);
        g_seed = g_seed*1664525u + 1013904223u;

        if (n > 1 && pick == a->last_step) pick = (pick + 1) % n;
        a->last_step = pick;

        if (taudio_play_named(a, names[pick], base*jitter, 1.0f)) return;
    }

    taudio_play(a, TSND_STEP, base*jitter);
}

void taudio_start_hum(TAudio *a)
{
    if (!a || !a->ready) return;
    if (!IsSoundValid(a->sounds[TSND_HUM])) return;

    SetSoundVolume(a->sounds[TSND_HUM], a->volume*0.55f);
    SetSoundPitch(a->sounds[TSND_HUM], 1.0f);
    PlaySound(a->sounds[TSND_HUM]);
}
