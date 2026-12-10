// =============================================================================
//  tests/test_map.c — карты TrenchBroom: разбор и достижимость объектов
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Карты TrenchBroom (.map) -------------------------------------------------
void test_qmap(void)
{
    fprintf(stderr, "\n[карты TrenchBroom]\n");

    // 1. Разбор маленькой карты: один блок-куб и один факел.
    //    Точки плоскостей расставлены так, как это делает TrenchBroom
    //    (нормаль наружу = cross(p3-p1, p2-p1)).
    const char *src =
        "// Game: Generic\n"
        "{\n"
        "\"classname\" \"worldspawn\"\n"
        "\"message\" \"Зал\"\n"
        "{\n"
        "( 0 0 0 ) ( 0 50 0 ) ( 0 0 50 ) stone_wall 0 0 0 1 1\n"
        "( 50 0 0 ) ( 50 0 50 ) ( 50 50 0 ) stone_wall 0 0 0 1 1\n"
        "( 0 0 0 ) ( 0 0 50 ) ( 50 0 0 ) floor 0 0 0 1 1\n"
        "( 0 50 0 ) ( 50 50 0 ) ( 0 50 50 ) floor 0 0 0 1 1\n"
        "( 0 0 0 ) ( 50 0 0 ) ( 0 50 0 ) stone_wall 0 0 0 1 1\n"
        "( 0 0 50 ) ( 0 50 50 ) ( 50 0 50 ) stone_wall 0 0 0 1 1\n"
        "}\n"
        "}\n"
        "{\n"
        "\"classname\" \"light_torch\"\n"
        "\"origin\" \"25 60 25\"\n"
        "}\n"
        "{\n"
        "\"classname\" \"info_player_start\"\n"
        "\"origin\" \"25 40 25\"\n"
        "\"angle\" \"90\"\n"
        "}\n";

    char *buf = (char *)malloc(strlen(src) + 1);
    strcpy(buf, src);

    TQMap map;
    char err[256];
    CHECK(tqmap_parse(&map, buf, err, sizeof(err)));
    if (g_fail) { free(buf); return; }

    CHECK(map.brush_count == 1);
    CHECK(map.entity_count == 2);
    CHECK(!strcmp(map.message, "Зал"));

    // Куб должен дать 8 вершин и 12 треугольников — ни больше, ни меньше.
    Vector3 pts[TQMAP_MAX_POINTS];
    int npoints = tqmap_brush_points(&map.brushes[0], pts);
    fprintf(stderr, "  куб: вершин %d, треугольников %d\n",
            npoints, tqmap_brush_triangle_count(&map.brushes[0]));
    CHECK(npoints == 8);
    CHECK(tqmap_brush_triangle_count(&map.brushes[0]) == 12);

    // Все точки внутри габаритов куба (0..50) — значит плоскости верные
    int outside = 0;
    for (int i = 0; i < npoints; i++)
    {
        if (pts[i].x < -0.01f || pts[i].x > 50.01f ||
            pts[i].y < -0.01f || pts[i].y > 50.01f ||
            pts[i].z < -0.01f || pts[i].z > 50.01f) outside++;
    }
    CHECK(outside == 0);

    // Сборка треугольников: индексы в пределах вершин, нормали единичные
    // ВАЖНО: вершины не переиспользуются между гранями (у каждой грани
    // своя нормаль), поэтому 6 граней куба дают 24 вершины, а не 8.
    float pos[24*3], nrm[24*3], uv[24*2];
    unsigned short idx[12*3];
    int got = tqmap_brush_build(&map.brushes[0], pos, nrm, uv, idx, 24, 36, 50.0f);
    bool all_inside = true;
    for (int i = 0; i < got; i++)
    {
        if (pos[i*3] < -0.01f || pos[i*3] > 50.01f ||
            pos[i*3+1] < -0.01f || pos[i*3+1] > 50.01f ||
            pos[i*3+2] < -0.01f || pos[i*3+2] > 50.01f) all_inside = false;
    }
    CHECK(all_inside);

    int bad_idx = 0;
    for (int i = 0; i < 36; i++) if (idx[i] >= got) bad_idx++;
    CHECK(bad_idx == 0);

    int bad_norm = 0;
    for (int i = 0; i < got; i++)
    {
        float len = sqrtf(nrm[i*3]*nrm[i*3] + nrm[i*3+1]*nrm[i*3+1] + nrm[i*3+2]*nrm[i*3+2]);
        if (fabsf(len - 1.0f) > 0.01f) bad_norm++;
    }
    CHECK(bad_norm == 0);

    tqmap_free(&map);
    free(buf);

    // 2. Битая карта не должна ронять движок
    CHECK(!tqmap_parse(&map, (char *)"( мусор", err, sizeof(err)));
    CHECK(!tqmap_parse(&map, (char *)"", err, sizeof(err)));
    tqmap_free(&map);

    // 3. Настоящая карта проекта должна читаться и давать геометрию
    //
    //  Раньше всё это было обёрнуто в «if (FileExists)» без всякой проверки
    //  самого факта: удали карту — тест молча «проходил». Карта лежит в
    //  репозитории, поэтому её отсутствие — провал, а не повод пропустить.
    const char *path = "assets/levels/level1.map";
    CHECK(FileExists(path));
    if (FileExists(path))
    {
        TQMap real;
        if (tqmap_load(&real, path, err, sizeof(err)))
        {
            fprintf(stderr, "  %s: брашей %d, объектов %d\n",
                    path, real.brush_count, real.entity_count);
            CHECK(real.brush_count > 10);
            CHECK(real.entity_count > 5);

            TRenderState rs = { 0 };
            TTextureBank bank = { 0 };
            TWorld world;
            Vector3 start;
            float yaw;

            // Заглушка хранит все загруженные меши подряд, а до этого места
            // в прогоне меши уже грузились (трава, спрайты). Сбрасываем их,
            // чтобы номера сохранённых мешей совпали с world.meshes[].
            StubResetWinding();

            CHECK(tworld_build_from_map(&world, &real, &bank, &rs, "assets", false,
                                        &start, &yaw));
            CHECK(world.mesh_count > 0);
            CHECK(world.torch_count > 0);

            // Старт игрока должен быть в свободном месте, иначе он застрянет
            CHECK(tworld_point_free(&world, start, 0.28f));

            // Стена должна быть твёрдой: точка у самой стены первого зала
            Vector3 in_wall = { 0.05f, 1.0f, 5.0f };
            CHECK(!tworld_point_free(&world, in_wall, 0.28f));

            // Центр зала — свободен
            Vector3 in_room = { 6.0f, 1.0f, 5.0f };
            CHECK(tworld_point_free(&world, in_room, 0.28f));

            // Тени: препятствия должны найтись, но в них не должно быть
            // пола и потолка — иначе весь зал окажется в тени.
            static BoundingBox occ[T_MAX_OCCLUDERS];
            int occ_count = tworld_collect_occluders(&world, occ, T_MAX_OCCLUDERS);
            fprintf(stderr, "  препятствий для теней: %d\n", occ_count);
            CHECK(occ_count > 0);
            CHECK(occ_count <= T_MAX_OCCLUDERS);

            int flat = 0;
            for (int i = 0; i < occ_count; i++)
                if (occ[i].max.y - occ[i].min.y < 0.25f) flat++;
            CHECK(flat == 0);

            // Затенение РЕАЛЬНО попадает в меши.
            //
            // Раньше здесь стояло условие `vcount*4 <= sizeof(col_buf)`,
            // а col_buf — указатель: sizeof давал 8, условие было ложным
            // всегда, и весь уровень уходил на видеокарту без цветов вершин
            // (то есть равномерно освещённым). Ни один тест этого не видел,
            // потому что цвета в заглушке просто не сохранялись.
            {
                int with_colors = 0, with_shade = 0;

                for (int m = 0; m < world.mesh_count; m++)
                {
                    int v = StubMeshColorVertices(m);
                    if (v > 0) with_colors++;
                    if (v > 0 && StubMeshShadeSpread(m) > 0) with_shade++;
                }

                fprintf(stderr, "  мешей с цветом вершин: %d, из них с разным "
                                "затенением: %d (всего %d)\n",
                        with_colors, with_shade, world.mesh_count);
                for (int m = 0; m < world.mesh_count; m++)
                    fprintf(stderr, "    меш %d: вершин %d, с цветом %d, разброс %d\n",
                            m, world.meshes[m].vertex_count,
                            StubMeshColorVertices(m), StubMeshShadeSpread(m));

                // Цвета должны быть у ВСЕХ мешей: меш без цветов = стена,
                // которая светится ровно так же, как всё вокруг.
                CHECK(with_colors == world.mesh_count);

                // И хотя бы где-то затенение должно отличаться: в зале есть
                // факелы и углы, ровный белый цвет означал бы «не считается».
                CHECK(with_shade > 0);
            }

            // Настройка render.tex_tile_meters действует и на карту .map.
            // Раньше размер повтора был зашит константой 1.0/TQMAP_SCALE
            // и config.ini на уровень из TrenchBroom не влиял.
            {
                // мир уже собран: ищем «самый длинный» размах UV (пол — 20 м)
                float span_before = 0.0f;

                for (int m = 0; m < world.mesh_count; m++)
                {
                    const float *uv = StubMeshUVs(m);
                    int v = StubMeshVertCount(m);
                    if (!uv || v <= 0) continue;

                    float lo = uv[0], hi = uv[0];
                    for (int k = 1; k < v; k++)
                    {
                        if (uv[k*2] < lo) lo = uv[k*2];
                        if (uv[k*2] > hi) hi = uv[k*2];
                    }
                    if (hi - lo > span_before) span_before = hi - lo;
                }

                // По умолчанию 1 повтор на метр: пол 20.6 м даёт ~20 повторов.
                CHECK(span_before > 5.0f);

                // Тот же мир при повторе в 2 метра: UV должны вдвое уменьшиться.
                TQMap real2;
                if (tqmap_load(&real2, path, err, sizeof(err)))
                {
                    TWorld world2;
                    memset(&world2, 0, sizeof(world2));
                    StubResetWinding();

                    tworld_set_texture_scale(2.0f);

                    Vector3 start2;
                    float yaw2;
                    CHECK(tworld_build_from_map(&world2, &real2, &bank, &rs, "assets",
                                                false, &start2, &yaw2));

                    float span_after = 0.0f;
                    for (int m = 0; m < world2.mesh_count; m++)
                    {
                        const float *uv = StubMeshUVs(m);
                        int v = StubMeshVertCount(m);
                        if (!uv || v <= 0) continue;

                        float lo = uv[0], hi = uv[0];
                        for (int k = 1; k < v; k++)
                        {
                            if (uv[k*2] < lo) lo = uv[k*2];
                            if (uv[k*2] > hi) hi = uv[k*2];
                        }
                        if (hi - lo > span_after) span_after = hi - lo;
                    }

                    fprintf(stderr, "  повтор текстуры: 1 м -> %.1f, 2 м -> %.1f\n",
                            span_before, span_after);
                    CHECK(span_after > 0.0f);
                    CHECK(fabsf(span_after*2.0f - span_before) < 0.6f);

                    tworld_set_texture_scale(1.0f);
                    tworld_shutdown(&world2);
                    tqmap_free(&real2);
                }
            }

            tworld_shutdown(&world);
            tqmap_free(&real);
        }
        else
        {
            fprintf(stderr, "  ВНИМАНИЕ: %s не разобралась: %s\n", path, err);
            CHECK(false);
        }
    }
}

// --- До всего можно ДОЙТИ ---------------------------------------------------
//  Игрок полетал и нашёл два сундука за стенами и штольню без прохода. Ни
//  один тест этого не заметил: они проверяли, что предмет ЕСТЬ в карте, а не
//  что к нему можно подойти. Карта «валидная», а играть нельзя.
//
//  Как проверять честно. Точки «на глаз» не годятся: я дважды получил ложные
//  провалы (подавал высоту груди вместо ног; проверял точку у стены). Поэтому
//  здесь — ЗАЛИВКА по проходимым клеткам, как ходят игроки:
//
//    1. сетка 25 см по всему полу карты;
//    2. клетка проходима, если tworld_point_free не находит в ней стены
//       (пол и потолок эта функция пропускает намеренно — по полу ходят);
//    3. заливка в 8 направлений от стартовой точки;
//    4. каждая вещь (жила, сундук, грядка, шкаф) должна иметь проходимую
//       клетку РЯДОМ: подошёл — дотянулся (TINTER_REACH 2.2 м).
//
//  Это ровно то, что делает игрок ногами. Сундук за стеной отличается от
//  сундука в комнате тем, что до него волна не дошла.
void test_map_reachable(void)
{
    fprintf(stderr, "\n[карта: до каждой вещи можно дойти]\n");

    TQMap qm;
    char err[256];
    CHECK(tqmap_load(&qm, "assets/levels/level1.map", err, sizeof(err)));

    TWorld w;
    TTextureBank tb;
    TRenderState rs;
    memset(&w, 0, sizeof(w));
    memset(&tb, 0, sizeof(tb));
    memset(&rs, 0, sizeof(rs));

    Vector3 start = { 0 };
    float yaw = 0.0f;
    CHECK(tworld_build_from_map(&w, &qm, &tb, &rs, "assets", false, &start, &yaw));

    //  Мир живёт в МЕТРАХ: единица карты = 2 см.
    const float U = 1.0f/50.0f;
    const float STEP = 0.25f;          // клетка волны, м

    //  Габариты пола карты в метрах, с полями.
    const float minx = -0.5f, maxx = 29.5f;
    const float minz = -0.5f, maxz = 17.5f;

    const int GW = (int)((maxx - minx)/STEP) + 1;
    const int GH = (int)((maxz - minz)/STEP) + 1;

    #define REACH_W 160
    #define REACH_H 96
    static unsigned char pass_[REACH_W][REACH_H];
    static unsigned char seen_[REACH_W][REACH_H];
    static int queue_[REACH_W*REACH_H];

    CHECK(GW <= REACH_W);
    CHECK(GH <= REACH_H);

    if (GW > REACH_W || GH > REACH_H) { tworld_shutdown(&w); tqmap_free(&qm); return; }

    // ---- 1. Что проходимо ------------------------------------------------
    int free_cells = 0;

    for (int ix = 0; ix < GW; ix++)
    {
        for (int iz = 0; iz < GH; iz++)
        {
            Vector3 p = { minx + (float)ix*STEP, 0.0f, minz + (float)iz*STEP };

            //  Радиус 32 см: чуть меньше полуширины проёма, чтобы дверь не
            //  «зарастала» из-за одного косяка.
            pass_[ix][iz] = tworld_point_free(&w, p, 0.32f) ? 1 : 0;
            if (pass_[ix][iz]) free_cells++;

            seen_[ix][iz] = 0;
        }
    }

    // ---- 2. Заливка от стартовой точки ----------------------------------
    //  Старт берём ИЗ КАРТЫ, а не «примерно там»: info_player_start стоит на
    //  (300 5 150) в единицах карты, то есть (6, 0.1, 3) м. Я вписал 3 м по
    //  x «на глаз» и получил волну из нуля клеток — заливка начиналась в
    //  перегородке, и весь тест был ложным.
    fprintf(stderr, "  старт по карте: (%.1f %.1f %.1f) м\n",
            (double)start.x, (double)start.y, (double)start.z);

    int sx = (int)((start.x - minx)/STEP);
    int sz = (int)((start.z - minz)/STEP);

    int head = 0, tail = 0, reached = 0;

    //  Если клетка старта почему-то занята — ищем ближайшую проходимую:
    //  стартовая точка может стоять вплотную к стене.
    if (sx >= 0 && sx < GW && sz >= 0 && sz < GH && !pass_[sx][sz])
    {
        for (int r = 1; r <= 4 && !pass_[sx][sz]; r++)
            for (int dx = -r; dx <= r; dx++)
                for (int dz = -r; dz <= r; dz++)
                {
                    int nx = sx + dx, nz = sz + dz;
                    if (nx >= 0 && nx < GW && nz >= 0 && nz < GH && pass_[nx][nz])
                        { sx = nx; sz = nz; }
                }
    }

    if (sx >= 0 && sx < GW && sz >= 0 && sz < GH && pass_[sx][sz])
    {
        seen_[sx][sz] = 1;
        queue_[tail++] = sx*GH + sz;
    }

    while (head < tail)
    {
        int cell = queue_[head++];
        int ix = cell/GH, iz = cell%GH;
        reached++;

        for (int dx = -1; dx <= 1; dx++)
        {
            for (int dz = -1; dz <= 1; dz++)
            {
                if (!dx && !dz) continue;

                int nx = ix + dx, nz = iz + dz;
                if (nx < 0 || nx >= GW || nz < 0 || nz >= GH) continue;
                if (seen_[nx][nz] || !pass_[nx][nz]) continue;

                //  По диагонали не срезаем угол: так игрок не пролезет.
                if (dx && dz && (!pass_[ix + dx][iz] || !pass_[ix][iz + dz])) continue;

                seen_[nx][nz] = 1;
                queue_[tail++] = nx*GH + nz;
            }
        }
    }

    fprintf(stderr, "  сетка %dx%d, проходимо %d клеток, достижимо %d (%.0f%%)\n",
            GW, GH, free_cells, reached,
            free_cells ? 100.0f*(float)reached/(float)free_cells : 0.0f);

    CHECK(reached > 0);

    // ---- 3. Штольня достижима -------------------------------------------
    //  Отдельная проверка на конкретную комнату: волна должна дойти до
    //  середины штольни (x 1200..1400, z 0..800  →  24..28 м, 0..16 м).
    {
        int ix = (int)((26.0f - minx)/STEP);
        int iz = (int)((8.0f - minz)/STEP);

        bool ok = (ix >= 0 && ix < GW && iz >= 0 && iz < GH && seen_[ix][iz]);

        fprintf(stderr, "  штольня (26 м, 8 м): %s\n", ok ? "дошёл" : "НЕ ДОЙТИ");
        CHECK(ok);
    }

    // ---- 4. Каждая вещь: рядом есть достижимая клетка --------------------
    {
        int ores = 0, chests = 0, bad = 0;
        const int R = (int)(TINTER_REACH/STEP);      // 2.2 м → 8 клеток

        for (int i = 0; i < qm.entity_count; i++)
        {
            const char *cls = NULL, *org = NULL;

            for (int k = 0; k < qm.entities[i].prop_count; k++)
            {
                const char *key = qm.entities[i].props[k].key;
                if (!strcmp(key, "classname")) cls = qm.entities[i].props[k].value;
                if (!strcmp(key, "origin"))    org = qm.entities[i].props[k].value;
            }

            if (!cls || !org) continue;
            if (strcmp(cls, "item_ore") && strcmp(cls, "item_chest") &&
                strcmp(cls, "plant_herb") && strcmp(cls, "prop_cabinet")) continue;

            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (sscanf(org, "%f %f %f", &x, &y, &z) != 3) continue;

            if (!strcmp(cls, "item_ore")) ores++;
            if (!strcmp(cls, "item_chest")) chests++;

            int cx = (int)((x*U - minx)/STEP);
            int cz = (int)((z*U - minz)/STEP);

            bool near = false;

            for (int dx = -R; dx <= R && !near; dx++)
            {
                for (int dz = -R; dz <= R && !near; dz++)
                {
                    int nx = cx + dx, nz = cz + dz;
                    if (nx < 0 || nx >= GW || nz < 0 || nz >= GH) continue;
                    if (!seen_[nx][nz]) continue;

                    //  Клетка не просто близко, а в пределах вытянутой руки.
                    float ddx = (float)dx*STEP, ddz = (float)dz*STEP;
                    if (ddx*ddx + ddz*ddz <= TINTER_REACH*TINTER_REACH) near = true;
                }
            }

            if (!near)
            {
                bad++;
                fprintf(stderr, "  НЕДОСТУПНО: %s в (%.0f %.0f %.0f)\n", cls, x, y, z);
            }
        }

        fprintf(stderr, "  вещей: жил %d, сундуков %d, недоступно %d\n",
                ores, chests, bad);

        CHECK(ores == 5);
        CHECK(bad == 0);        // вот та самая ошибка игрока
    }

    // ---- 5. Нет брашей, лежащих ЦЕЛИКОМ внутри других -------------------
    //  Игрок увидел «пиксели пола бьются друг за друга». Причина: браши,
    //  построенные внахлёст, дают две грани В ОДНОЙ ПЛОСКОСТИ, и видеокарта
    //  каждый кадр выбирает, какую нарисовать.
    //
    //  Движок теперь отсекает спрятанные грани (t_world.c,
    //  face_hidden_by_other), но лучше, чтобы лишних брашей не было вовсе:
    //  отсечение лечит симптом, а лишний браш — это болезнь. Вложенный браш
    //  не добавляет ни одной видимой грани, зато добавляет треугольники.
    {
        int nested = 0;

        for (int a = 0; a < qm.brush_count; a++)
        {
            float ax0 = 1e30f, ax1 = -1e30f, ay0 = 1e30f, ay1 = -1e30f, az0 = 1e30f, az1 = -1e30f;

            for (int f = 0; f < qm.brushes[a].face_count; f++)
                for (int k = 0; k < 3; k++)
                {
                    const Vector3 *q = &qm.brushes[a].faces[f].p[k];
                    if (q->x < ax0) ax0 = q->x;
                    if (q->x > ax1) ax1 = q->x;
                    if (q->y < ay0) ay0 = q->y;
                    if (q->y > ay1) ay1 = q->y;
                    if (q->z < az0) az0 = q->z;
                    if (q->z > az1) az1 = q->z;
                }

            for (int b = 0; b < qm.brush_count; b++)
            {
                if (a == b) continue;

                float bx0 = 1e30f, bx1 = -1e30f, by0 = 1e30f, by1 = -1e30f, bz0 = 1e30f, bz1 = -1e30f;

                for (int f = 0; f < qm.brushes[b].face_count; f++)
                    for (int k = 0; k < 3; k++)
                    {
                        const Vector3 *q = &qm.brushes[b].faces[f].p[k];
                        if (q->x < bx0) bx0 = q->x;
                        if (q->x > bx1) bx1 = q->x;
                        if (q->y < by0) by0 = q->y;
                        if (q->y > by1) by1 = q->y;
                        if (q->z < bz0) bz0 = q->z;
                        if (q->z > bz1) bz1 = q->z;
                    }

                //  НЕСТРОГО: браш, который лежит внутри другого или
                //  совпадает с ним по границам, всё равно не добавляет ни
                //  одной видимой грани. Первая версия проверяла строго, и
                //  четыре лишних браша (порог под проёмом и два простенка)
                //  проходили как «всё хорошо» — поймано инверсией.
                if (ax0 >= bx0 && ax1 <= bx1 && ay0 >= by0 && ay1 <= by1 &&
                    az0 >= bz0 && az1 <= bz1)
                {
                    nested++;
                    fprintf(stderr, "  ВЛОЖЕН: браш %d внутри %d\n", a, b);
                }
            }
        }

        //  ---- 6. Отсечение спрятанных граней РАБОТАЕТ --------------------
        //  Лечебная часть: грань, утонувшая в толще соседнего браша, в меш
        //  не попадает. Счётчик проверяется отдельно от геометрии: если
        //  отсечение однажды отключится, мерцание вернётся, а карта при
        //  этом останется валидной.
        int culled = tworld_culled_faces();

        fprintf(stderr, "  брашей %d, вложенных %d, отсечено граней %d\n",
                qm.brush_count, nested, culled);

        CHECK(nested == 0);
        CHECK(culled > 0);
    }

    tworld_shutdown(&w);
    tqmap_free(&qm);
}
