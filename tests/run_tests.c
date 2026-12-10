// =============================================================================
//  tests/run_tests.c — запуск автотестов (make check), без окна и GPU
// =============================================================================
//  Сами проверки разъехались по файлам tests/test_*.c: один файл — один
//  блок (математика, карта, взаимодействие, звук и т.д.). Здесь только
//  порядок запуска и итог.
//
//  Порядок важен: часть блоков переиспользует общие заготовки из
//  test_common.c (сумка, рамка), поэтому запускаем как раньше.
// =============================================================================
#include "test_common.h"

int main(void)
{
    fprintf(stderr, "=== тесты testengine ===\n");

    test_math();
    test_level();
    test_config();
    test_json();
    test_player();
    test_save();
    test_props();
    test_world_geometry();
    test_qmap();
    test_shaders();
    test_cctv();
    test_interact();
    test_quests();
    test_dialogs();
    test_dialogs_file();
    test_inventory();
    test_health();
    test_craft();
    test_groups();
    test_trade();
    test_audio();
    test_audio_step_set();
    test_sndmap();
    test_mine();
    test_mine_interact();
    test_map_reachable();
    test_char_window();
    test_textures_custom();
    test_death_locks_world();
    test_frame_panel();
    test_frame_lock();
    test_ui_window();
    test_ui_button();
    test_ui_tooltip();
    test_engine_boot();

    // Отпускаем всё, что накопила заглушка raylib (сохранённые меши и
    // буферы атрибутов). Без этого ASan показывает утечки самой заглушки
    // и прячет за ними утечки движка.
    StubReleasePending();
    StubResetWinding();

    fprintf(stderr, "\n=== итог: %d успешно, %d провалов ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
