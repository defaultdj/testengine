// =============================================================================
//  t_audio.h — звук: синтез в памяти, без чужих сэмплов
// =============================================================================
//  ВАЖНО про «звуки из Half-Life 2»: брать их нельзя — это чужая
//  интеллектуальная собственность, и такой файл нельзя выкладывать в
//  репозиторий. Поэтому модуль работает так:
//
//    1. Все звуки СИНТЕЗИРУЮТСЯ кодом при запуске (шум, фильтры, огибающие).
//       Ни одного внешнего файла — значит нечего лицензировать.
//    2. Если очень хочется заменить звук своим — положи .wav в
//       assets/audio/<имя>.wav, он подхватится вместо синтезированного.
//
//  Набор такой же, как в любой игре 2004 года, и нарочно знакомый:
//  шаги, выстрел-не-выстрел (удар), попадание, скрип двери, звяканье монет,
//  капли, вздох, «нашли предмет».
// =============================================================================
#ifndef T_AUDIO_H
#define T_AUDIO_H

#include "t_common.h"

typedef enum {
    TSND_STEP = 0,       // шаг по камню
    TSND_LAND,           // приземление
    TSND_PICKUP,         // взял предмет
    TSND_COIN,           // монеты
    TSND_CREAK,          // скрип двери / сундука
    TSND_DRIP,           // капля в тишине
    TSND_HURT,           // получил урон
    TSND_BREATH,         // вздох
    TSND_CRAFT,          // сделал вещь
    TSND_DENY,           // нельзя / пусто
    TSND_HUM,            // низкий гул подземелья
    TSND_COUNT
} TSoundId;

#define TAUDIO_MAX 64
#define TAUDIO_NAME_MAX 24

// Сколько вариантов шага берём из пака. Столько же файлов можно положить
// руками в assets/audio/custom/steps/ — больше всё равно не услышать.
//
// Шаг — единственный звук, который игрок хочет СВОЙ целиком: в паке
// hl2like шагов нет, набор собирается только из steps/.
#define TAUDIO_STEP_VARIANTS 8

// Папка, куда кладётся СКАЧАННЫЙ чужой набор (sound/ из HL2 или любой
// другой): assets/audio/gl2/. Имя «gl2» — короткое и в стиле проекта;
// смысл не в игре, а в том, что это «не наш» пак и он важнее нашего.
#define TAUDIO_FOREIGN_PACK "gl2"

// Пак звуков: то, что лежит в assets/audio/<папка>/, разложенное по
// категориям как в Source (physics/, ambient/, buttons/, npc/, ui/).
// Имя для вызова — "<категория>/<файл>", например "physics/wood_hit".
typedef struct TSample {
    char  name[TAUDIO_NAME_MAX*2];
    Sound sound;
} TSample;

typedef struct TAudio {
    bool   ready;
    Sound  sounds[TSND_COUNT];      // встроенные (синтез в коде)
    float  volume;
    int    played;                  // счётчик для тестов

    // Пак из assets/audio: сюда попадает всё, что нашлось на диске
    TSample pack[TAUDIO_MAX];
    int     pack_count;
    char    assets_dir[256];        // корень ассетов: нужен для файлов по карте ролей
    int     last_step;              // какой вариант шага сыграл в прошлый раз
    int     pack_loop;              // индекс звука-петли (-1 = петли нет)
    float   pack_loop_volume;       // её громкость 0..1
    char    pack_name[64];          // как называется пак (папка)
} TAudio;

// Загрузить синтезированные звуки. Возвращает false, если звука нет вообще
// (нет устройства) — тогда игра просто работает без звука.
bool taudio_init(TAudio *a, const char *assets_dir);

void taudio_shutdown(TAudio *a);

// Проиграть звук. pitch 1.0 — как есть, 0.9/1.1 — «разные» шаги.
void taudio_play(TAudio *a, TSoundId id, float pitch);

// Шаг: сам решает, какой из вариантов и с каким тоном.
void taudio_step(TAudio *a, float speed01);

// Шаг из СКАЧАННОГО набора: player/footsteps/concrete1..4 и подобные.
// Возвращает номер сыгранного варианта или -1 (набора нет).
// Свои файлы в custom/steps/ важнее — их проверяет taudio_step раньше.
//
// Почему отдельно от taudio_step: шаг — набор, а не одна роль, и порядок
// источников (свои → скачанные → синтез) должен быть видим и проверяем.
int taudio_step_foreign(TAudio *a, float speed01);

// Далёкий гул — одна петля, включается один раз.
void taudio_start_hum(TAudio *a);

// ---- Паки звуков ------------------------------------------------------------
//  Загрузить папку assets/audio/<pack>/ целиком. Внутри могут быть
//  подпапки — они становятся частью имени: physics/wood_hit.
//  Возвращает число загруженных файлов (0 — папки нет, это не ошибка).
int  taudio_load_pack(TAudio *a, const char *assets_dir, const char *pack);

// Собрать в names имена всех вариантов шага из пака (не больше max).
// Возвращает число найденных, но не больше max.
//
// Вариант шага — файл, лежащий в папке steps/ (имя внутри произвольное).
// Почему отдельная функция: правило «что считается шагом» должно быть в
// одном месте, иначе тест проверяет не то, что играет. И почему только
// steps/: «имя на step_» когда-то цепляло наши ui/step_stone_*, и набор
// получался смешанным — а игрок попросил слышать только свои файлы.
int  taudio_collect_steps(const TAudio *a, const char **names, int max);

// Проиграть звук РОЛИ из карты (t_sndmap.h): «snd_coin», «snd_chest»…
//
// Перебирает кандидатов роли по порядку и играет первого, кого нашёл:
// в паке (любой загруженный пак), а если его там нет — по прямому пути
// assets/audio/<папка>/<кандидат>, где <папка> — ты задаёшь именем папки
// набора (assets/audio/gl2/ = скачанный sound/ из HL2).
//
// Возвращает true, если что-то сыграло. false — вызывающий решает сам:
// сыграть встроенный запасной (tsnd_fallback) или промолчать.
bool taudio_play_role(TAudio *a, const char *role, float pitch, float volume,
                      const char *folder);

// Есть ли файл для роли (для тестов и аудита: «правило молчит» — это тишина
// без единой ошибки в логе, и заметить её можно только проверкой).
bool taudio_has_role(const TAudio *a, const char *role, const char *folder);

// Освободить звуки, сыгранные напрямую с диска (кэш t_audio.c).
// Зовётся из taudio_shutdown и тестами: иначе после прогона останется
// открытый звук, и ASan скажет про утечку уже в движке, а не в тесте.
void taudio_forget_disk_sounds(void);

// Проиграть по имени из пака. Если нет — тихо ничего не делает.
bool taudio_play_named(TAudio *a, const char *name, float pitch, float volume);

// Есть ли такой звук в паке (имя как при загрузке — с подпапкой: «physics/x»).
bool taudio_has_named(const TAudio *a, const char *name);

// Петля: сама перезапускается каждый кадр через taudio_update().
// taudio_stop_named_loop() — выключить.
bool taudio_play_named_loop(TAudio *a, const char *name, float volume);
void taudio_stop_named_loop(TAudio *a);
void taudio_update(TAudio *a);

// Сколько звуков в паке и как пак называется.
int  taudio_pack_count(const TAudio *a);
const char *taudio_pack_name(const TAudio *a);

#endif // T_AUDIO_H
