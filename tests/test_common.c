// =============================================================================
//  tests/test_common.c — счётчики проверок, общие заготовки, прицел
// =============================================================================
//  Определения того, что объявлено в test_common.h. Отдельный .c, чтобы
//  не плодить копии g_pass/g_fail в каждом файле тестов.
// =============================================================================
#include "test_common.h"

int g_pass = 0;
int g_fail = 0;

TInteract shared_inter_storage;
TInteract shared_inter_storage_b;
TInventory shared_bag_storage;

Camera3D test_aim_camera(float x, float z)
{
    Camera3D c = { 0 };
    c.position = (Vector3){ x, 1.6f, z };
    c.target   = (Vector3){ x, 1.6f, z + 10.0f };
    c.up       = (Vector3){ 0, 1, 0 };
    c.fovy     = 60.0f;
    return c;
}
