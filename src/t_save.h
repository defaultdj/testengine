// =============================================================================
//  t_save.h — сохранение позиции игрока (простой JSON)
// =============================================================================
#ifndef T_SAVE_H
#define T_SAVE_H

#include "t_common.h"
#include "t_player.h"

typedef struct TSaveData {
    Vector3 position;
    float   yaw;
    float   pitch;
    char    level_name[64];
    int     play_time_sec;

    // Сохранение сделано в момент смерти (или файл поправили руками).
    // Такой сейв НЕ загружается как живой: иначе игрок «оживал» бы на месте
    // смерти, и смерть переставала что-либо значить. Старые файлы поля не
    // имеют — отсутствие считается «жив».
    bool    dead;
} TSaveData;

bool tsave_write(const char *path, const TSaveData *data);
bool tsave_read(const char *path, TSaveData *data);

#endif // T_SAVE_H
