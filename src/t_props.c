// =============================================================================
//  t_props.c
// =============================================================================
#include "t_props.h"
#include "t_log.h"
#include "t_math.h"

#include <ctype.h>

static char *trim(char *s)
{
    while (*s && isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) e--;
    *e = '\0';
    return s;
}

bool tprops_parse_line(const char *line, TPropSpec *out)
{
    memset(out, 0, sizeof(*out));

    if (!line) return false;

    char buf[1024];
    snprintf(buf, sizeof(buf), "%s", line);

    char *s = trim(buf);
    if (*s == '\0' || *s == '#' || *s == ';') return false;

    // Режем по '|' на куски
    char *parts[8] = { 0 };
    int n = 0;

    char *p = s;
    parts[n++] = p;
    while (*p && n < 8)
    {
        if (*p == '|') { *p = '\0'; parts[n++] = p + 1; }
        p++;
    }
    for (int i = 0; i < n; i++) parts[i] = trim(parts[i]);

    if (n < 4)
    {
        TLOG_WARN("props: в строке мало полей (нужно минимум модель|текстура|x|z): %s", line);
        return false;
    }

    snprintf(out->mesh, sizeof(out->mesh), "%s", parts[0]);
    if (strcmp(parts[1], "-") != 0) snprintf(out->texture, sizeof(out->texture), "%s", parts[1]);

    float x = (float)atof(parts[2]);
    float z = (float)atof(parts[3]);

    out->position = (Vector3){ x, 0.0f, z };
    out->scale = (n > 4 && parts[4][0]) ? (float)atof(parts[4]) : 1.0f;
    out->yaw   = (n > 5 && parts[5][0]) ? (float)atof(parts[5]) : 0.0f;
    out->spin  = (n > 6) && (atoi(parts[6]) != 0);

    if (out->scale <= 0.0f) out->scale = 1.0f;
    if (out->mesh[0] == '\0') return false;

    return true;
}

int tprops_load(const char *path, TAssetSet *set)
{
    FILE *f = fopen(path, "rb");
    if (!f)
    {
        TLOG_INFO("список моделей '%s' не найден — сцена будет без пропов", path);
        return -1;
    }

    char line[1024];
    int added = 0;
    int line_no = 0;

    while (fgets(line, sizeof(line), f))
    {
        line_no++;

        TPropSpec spec;
        if (!tprops_parse_line(line, &spec)) continue;

        if (tasset_add_prop(set, spec.mesh, spec.texture[0] ? spec.texture : NULL,
                            spec.position, spec.scale, spec.yaw))
        {
            TProp *prop = &set->props[set->prop_count - 1];
            prop->spin = spec.spin;
            prop->spin_speed = 18.0f;
            added++;
        }
        else
        {
            TLOG_WARN("props: строка %d не добавлена (лимит или плохие данные)", line_no);
        }
    }

    fclose(f);
    TLOG_INFO("моделей из '%s': %d", path, added);
    return added;
}
