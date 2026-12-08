// =============================================================================
//  t_save.c
// =============================================================================
#include "t_save.h"
#include "t_jason.h"
#include "t_log.h"

#include <sys/stat.h>

static void ensure_parent(const char *path)
{
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", path);
    for (char *p = buf + 1; *p; p++)
    {
        if (*p == '/') { *p = '\0'; mkdir(buf, 0755); *p = '/'; }
    }
}

// Внутренняя запись через ровный формат: проще и надёжнее, чем собирать
// JSON-дерево вручную (а читать всё равно через парсер).
bool tsave_write(const char *path, const TSaveData *d)
{
    ensure_parent(path);

    FILE *f = fopen(path, "wb");
    if (!f) { TLOG_ERROR("не смог открыть для записи '%s'", path); return false; }

    fprintf(f, "{\n");
    fprintf(f, "  \"level\": \"%s\",\n", d->level_name);
    fprintf(f, "  \"position\": { \"x\": %.4f, \"y\": %.4f, \"z\": %.4f },\n",
            d->position.x, d->position.y, d->position.z);
    fprintf(f, "  \"yaw\": %.6f,\n", d->yaw);
    fprintf(f, "  \"pitch\": %.6f,\n", d->pitch);
    fprintf(f, "  \"play_time_sec\": %d,\n", d->play_time_sec);
    fprintf(f, "  \"dead\": %s\n", d->dead ? "true" : "false");
    fprintf(f, "}\n");

    fclose(f);
    return true;
}

bool tsave_mark_dead(const char *path)
{
    if (!path || !path[0]) return false;

    TSaveData d;

    // Файла нет — и это нормально: значит, F5 ни разу не жали, и терять
    // нечего. Не создаём сейв «из воздуха» с нулевой позицией.
    if (!tsave_read(path, &d)) return false;

    if (d.dead) return true;          // уже помечен, переписывать незачем

    d.dead = true;

    if (!tsave_write(path, &d))
    {
        TLOG_WARN("не смог пометить сохранение мёртвым: %s", path);
        return false;
    }

    TLOG_INFO("сохранение помечено мёртвым: %s", path);
    return true;
}

bool tsave_read(const char *path, TSaveData *d)
{
    memset(d, 0, sizeof(*d));

    FILE *f = fopen(path, "rb");
    if (!f) { TLOG_INFO("сохранение '%s' не найдено", path); return false; }

    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (size <= 0 || size > 65536) { fclose(f); TLOG_ERROR("сохранение повреждено"); return false; }

    char *text = (char *)malloc((size_t)size + 1);
    if (!text) { fclose(f); return false; }

    size_t got = fread(text, 1, (size_t)size, f);
    text[got] = '\0';
    fclose(f);

    char err[256];
    TJValue *root = tj_parse(text, err, sizeof(err));
    free(text);

    if (!root)
    {
        TLOG_ERROR("сохранение не разобралось: %s", err);
        return false;
    }

    snprintf(d->level_name, sizeof(d->level_name), "%s", tj_get_str(root, "level", ""));
    d->yaw = (float)tj_get_num(root, "yaw", 0.0);
    d->pitch = (float)tj_get_num(root, "pitch", 0.0);
    d->play_time_sec = tj_get_int(root, "play_time_sec", 0);

    // Флаг смерти. Отсутствие поля = живой: старые сохранения его не имеют.
    d->dead = tj_get_bool(root, "dead", false);

    const TJValue *pos = tj_get(root, "position");
    d->position.x = (float)tj_get_num(pos, "x", 0.0);
    d->position.y = (float)tj_get_num(pos, "y", 0.0);
    d->position.z = (float)tj_get_num(pos, "z", 0.0);

    tj_free(root);
    TLOG_INFO("позиция загружена: (%.2f, %.2f) угол %.1f°",
              d->position.x, d->position.z, d->yaw*RAD2DEG);
    return true;
}
