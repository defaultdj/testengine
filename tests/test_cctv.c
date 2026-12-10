// =============================================================================
//  tests/test_cctv.c — камера: квадрат с пикселями над лицом
// =============================================================================
//  Часть автотестов (make check). Общие макросы и состояние — в
//  test_common.h; порядок запуска — в run_tests.c.
// =============================================================================
#include "test_common.h"

// --- Камера: квадрат с пикселями над лицом ------------------------------------
void test_cctv(void)
{
    fprintf(stderr, "\n[камера: пиксели лица]\n");

    // Пикселизация лица ВЫКЛЮЧЕНА по просьбе игрока (квадрат ложился на
    // шляпу и подбородок, а не на лицо). Пока выключатель в 0, снимок кадра
    // не начинается и квадрат не рисуется — проверяем именно это, а не
    // наличие кода: формулы ниже живут для дня, когда эффект переделают.
#if !TCCTV_FACE_PIXELS_ENABLED
    {
        TCctv off;
        tcctv_init(&off);
        CHECK(!tcctv_capture_begin(&off));       // лишнего прохода по миру нет
        fprintf(stderr, "  пиксели лица выключены — квадрат не рисуется\n");
        tcctv_shutdown(&off);
    }
#endif

    Camera3D cam;
    memset(&cam, 0, sizeof(cam));
    cam.position = (Vector3){ 0.0f, 1.6f, 0.0f };
    cam.target   = (Vector3){ 0.0f, 1.6f, -1.0f };
    cam.up       = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy     = 60.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    // 1. Квадрат закрывает голову и НЕ растёт бесконечно.
    //    Ошибка в этом месте видна сразу: либо пятно размером с точку, либо
    //    на пол-экрана.
    {
        Vector3 head = { 0.0f, 1.65f, -2.0f };      // в двух метрах

        Rectangle r = tcctv_box_for(head, 0.25f, cam, 1280, 720);

        CHECK(r.width > 1.0f);
        CHECK(fabsf(r.width - r.height) < 0.01f);           // это КВАДРАТ
        CHECK(r.width < 720.0f*0.55f + 1.0f);               // не на пол-экрана

        // Голова 25 см в двух метрах при 60°: высота кадра ~2.31 м, значит
        // на 720 px это ~78 px, с запасом 1.35 -> ~105 px.
        CHECK(r.width > 60.0f && r.width < 160.0f);

        // Ближе — крупнее, дальше — мельче. Линейно, без сюрпризов.
        Rectangle near_r = tcctv_box_for((Vector3){ 0, 1.65f, -1.0f }, 0.25f, cam, 1280, 720);
        Rectangle far_r  = tcctv_box_for((Vector3){ 0, 1.65f, -4.0f }, 0.25f, cam, 1280, 720);

        CHECK(near_r.width > r.width);
        CHECK(far_r.width < r.width);
        CHECK(fabsf(near_r.width/far_r.width - 4.0f) < 0.2f);

        // Клампы: вплотную не больше 55% экрана, издалека не меньше 14 px.
        Rectangle close_r = tcctv_box_for((Vector3){ 0, 1.65f, -0.1f }, 0.25f, cam, 1280, 720);
        CHECK(close_r.width <= 720.0f*0.55f + 1.0f);

        Rectangle tiny = tcctv_box_for((Vector3){ 0, 1.65f, -60.0f }, 0.25f, cam, 1280, 720);
        CHECK(tiny.width >= 14.0f);

        // Мусор на входе не даёт мусор на выходе.
        Rectangle bad = tcctv_box_for(head, 0.0f, cam, 1280, 720);
        CHECK(bad.width == 0.0f);

        bad = tcctv_box_for(head, 0.25f, cam, 0, 0);
        CHECK(bad.width == 0.0f);
    }

    // 2. Пятно проявляется и гаснет, а не щёлкает.
    //    Появление быстрое (0.12 с), исчезновение медленнее (0.25 с):
    //    быстрый вход — отзывчивость, медленный выход — аккуратность.
    {
        TCctv c;
        memset(&c, 0, sizeof(c));

        Rectangle box = { 100, 100, 80, 80 };

        tcctv_set_rect(&c, box, 3, "Травница", 0.06f);      // половина входа
        CHECK(c.appear > 0.2f && c.appear < 0.8f);

        // Вход идёт плавно, за один кадр не проскакивает насквозь:
        // рост монотонный, к единице подходит за несколько кадров.
        float prev = c.appear;
        for (int i = 0; i < 3; i++)
        {
            tcctv_set_rect(&c, box, 3, "Травница", 0.06f);
            CHECK(c.appear >= prev);
            prev = c.appear;
        }
        CHECK(c.appear > 0.9f);

        // Пропажа: гаснет медленнее, чем появлялось.
        TCctv e;
        memset(&e, 0, sizeof(e));
        tcctv_set_rect(&e, box, 3, "Травница", 1.0f);
        CHECK(e.appear > 0.99f);

        Rectangle none = { 0 };
        tcctv_set_rect(&e, none, -1, "", 0.06f);
        CHECK(e.appear < 0.99f && e.appear > 0.5f);          // ещё видно
        CHECK(strcmp(e.name, "Травница") != 0);              // имя уже сброшено

        // Совсем погасло — ноль, а не «почти ноль» навсегда.
        for (int i = 0; i < 40; i++) tcctv_set_rect(&e, none, -1, "", 0.1f);
        CHECK(e.appear == 0.0f);

        // Смена человека — пятно проявляется заново, а не переезжает.
        TCctv s2;
        memset(&s2, 0, sizeof(s2));
        tcctv_set_rect(&s2, box, 1, "Первый", 1.0f);
        CHECK(s2.appear > 0.99f);
        tcctv_set_rect(&s2, box, 2, "Второй", 0.01f);
        CHECK(s2.appear < 0.2f);
    }

    // 2b. Снимок и пятно совпадают по месту.
    //     Снимок берётся с запасом (область шире квадрата), поэтому в пятно
    //     идёт СЕРЕДИНА текстуры. Ошибка здесь = крупные клетки стоят не
    //     там, где были пиксели под ними, и лицо «съезжает» из пятна.
    {
        TCctv c;
        memset(&c, 0, sizeof(c));
        c.ready = true;

        Rectangle box = { 200.0f, 100.0f, 80.0f, 80.0f };
        Rectangle reg = tcctv_region_for(&c, box);

        CHECK(reg.width > box.width);                       // запас есть
        CHECK(fabsf(reg.width - box.width*(1.0f + TCCTV_REGION_MARGIN)) < 0.01f);

        // Область центрирована на квадрате.
        CHECK(fabsf((reg.x + reg.width*0.5f) - (box.x + box.width*0.5f)) < 0.01f);
        CHECK(fabsf((reg.y + reg.height*0.5f) - (box.y + box.height*0.5f)) < 0.01f);

        // Отступ берём ИЗ ДВИЖКА, а не считаем своей копией формулы:
        // раньше здесь стояла перепечатка строки из tcctv_draw, и испорти
        // там расчёт — тест остался бы зелёным.
        float inset = tcctv_source_inset();
        CHECK(inset > 0.0f && inset < 0.5f);

        // 0.1 при запасе 0.25: середина 80% текстуры. Проверяем и связь
        // с запасом, а не только что «число красивое».
        // 0.1 ровно: не «примерно столько», а точное число, выведенное
        // из запаса 0.25. Если кто-то поменяет формулу — эта строка скажет.
        CHECK(fabsf(inset - 0.1f) < 1e-5f);
        CHECK(inset > 0.05f && inset < 0.2f);

        // Проверка «на числах»: голова 80 px, область 100 px, в середину
        // текстуры 32 px попадает 32*(1-2*inset) = 25.6 px картинки, и это
        // ровно 80 px экрана -> один крупный пиксель ~3.1 px экрана.
        float used = (float)TCCTV_SOURCE_PX*(1.0f - 2.0f*inset);
        CHECK(fabsf(used - 25.6f) < 0.2f);
        CHECK(used > 16.0f);                                // не мыло
    }

    // 3. Шея находится по самому узкому месту выше пояса.
    //    Ошибка здесь = поворачивается всё тело (шея на полу) или одна
    //    шляпа (шея под шляпой). Оба варианта уже были в игре.
    {
        // Простая фигура: ноги до 0.9, туловище до 1.45 (широкое),
        // шея 1.45..1.6 (узкая), голова 1.6..1.9 (шире шеи).
        float v[] = {
            -0.05f, 0.00f, 0.0f,   0.05f, 0.90f, 0.0f,     // ноги
            -0.25f, 0.90f, 0.0f,   0.25f, 1.45f, 0.0f,     // туловище
            -0.05f, 1.45f, 0.0f,   0.05f, 1.60f, 0.0f,     // шея
            -0.12f, 1.60f, 0.0f,   0.12f, 1.90f, 0.0f,     // голова
        };

        Mesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.vertices = v;
        mesh.vertexCount = 8;

        Model model;
        memset(&model, 0, sizeof(model));
        model.meshes = &mesh;
        model.meshCount = 1;

        float neck = tnpc_neck_height(&model);

        fprintf(stderr, "  шея найдена на %.2f м\n", (double)neck);
        CHECK(neck > 1.40f && neck < 1.65f);

        // Без данных — ноль, а не случайное число: ноль означал бы
        // «крутить всё, что выше пола», то есть всё тело.
        CHECK(tnpc_neck_height(NULL) == 0.0f);

        Mesh empty;
        memset(&empty, 0, sizeof(empty));
        Model m2;
        memset(&m2, 0, sizeof(m2));
        m2.meshes = &empty;
        m2.meshCount = 1;
        CHECK(tnpc_neck_height(&m2) == 0.0f);
    }

    // 4. Шейдер умеет поворот головы. Если uniform переименовать в шейдере
    //    и забыть в C (или наоборот), поворот молча перестанет работать.
    {
        extern const char *TR_WORLD_VS;

        // Поворот головы УШЁЛ из шейдера: плоскость по высоте рвала шею
        // (разрез не совпадал со швом скелета). Вернуть его в GLSL — значит
        // вернуть и разрыв. Шейдер должен остаться чистым от этого.
        CHECK(strstr(TR_WORLD_VS, "headTurn") == NULL);
        CHECK(strstr(TR_WORLD_VS, "headCut") == NULL);
        CHECK(strstr(TR_WORLD_VS, "headMask") == NULL);

        // А снимок маленькой области экрана для пятна на лице — остался.
        CHECK(strstr(TR_WORLD_VS, "captureRect") != NULL);
        CHECK(strstr(TR_WORLD_VS, "captureScreen") != NULL);
        // Снимок идёт в КВАДРАТНУЮ текстуру, проекция там по aspect 1.0.
        // Без поправки лицо в пятне растянуто на aspect экрана.
        CHECK(strstr(TR_WORLD_VS, "captureAspect") != NULL);
        CHECK(strstr(TR_WORLD_VS, "ndc.x /= captureAspect") != NULL);
    }

    // 5. Кость головы и доворот: тут ошибка даёт вывернутую шею или
    //    поворот всего тела.
    {
        // Скелет как у людей из набора: Root -> Body -> Hips -> ... -> Neck -> Head.
        static BoneInfo bones[4];
        snprintf(bones[0].name, sizeof(bones[0].name), "Neck");  bones[0].parent = -1;
        snprintf(bones[1].name, sizeof(bones[1].name), "Head");  bones[1].parent = 0;
        snprintf(bones[2].name, sizeof(bones[2].name), "Eye.L"); bones[2].parent = 1;
        snprintf(bones[3].name, sizeof(bones[3].name), "Arm");   bones[3].parent = -1;

        Model m;
        memset(&m, 0, sizeof(m));
        m.skeleton.bones = bones;
        m.skeleton.boneCount = 4;

        CHECK(tnpc_find_head_bone(&m) == 1);
        CHECK(tnpc_find_head_bone(NULL) == -1);

        // Скелета нет — крутить нечего, и это не ошибка.
        Model none;
        memset(&none, 0, sizeof(none));
        CHECK(tnpc_find_head_bone(&none) == -1);

        // Имена в другом регистре понимаются так же.
        snprintf(bones[1].name, sizeof(bones[1].name), "head");
        CHECK(tnpc_find_head_bone(&m) == 1);
        snprintf(bones[1].name, sizeof(bones[1].name), "Head");

        // Голова зажата в ±65°: больше — уже сова. Всё, что не влезает,
        // берёт на себя ТЕЛО (tnpc_body_turn), иначе человек так и стоял бы
        // спиной, выворачивая шею.
        const float head_max = 65.0f*DEG2RAD;

        CHECK(fabsf(tnpc_head_turn(0.2f, 0.0f) - 0.2f) < 1e-4f);
        CHECK(fabsf(tnpc_head_turn(3.0f, 0.0f) - head_max) < 1e-3f);
        CHECK(fabsf(tnpc_head_turn(-3.0f, 0.0f) + head_max) < 1e-3f);

        // Через -π не должно быть оборота «на 350 градусов».
        float d = tnpc_head_turn(3.0f, -3.0f);
        CHECK(fabsf(d) < 0.5f);          // ~16°, а не 344° через весь круг

        // ---- Тело доворачивается, когда голова уже не может --------------
        const float body_max = 80.0f*DEG2RAD;

        // Игрок прямо перед человеком: тело стоит.
        CHECK(fabsf(tnpc_body_turn(0.3f, 0.0f)) < 1e-4f);

        // Игрок в 90° сбоку: голова берёт 65°, тело — остальные 25°.
        float body = tnpc_body_turn(90.0f*DEG2RAD, 0.0f);
        CHECK(fabsf(body - (90.0f - 65.0f)*DEG2RAD) < 1e-3f);

        // Игрок за спиной (180°): голова 65°, тело упирается в 80°.
        // В сумме 145°, то есть человек почти развернулся — и видно, что он
        // «собирается» посмотреть.
        body = tnpc_body_turn(3.14159265f, 0.0f);
        CHECK(fabsf(body - body_max) < 1e-3f);
        CHECK(fabsf(tnpc_head_turn(3.14159265f, body) - head_max) < 1e-3f);

        // Тело берёт на себя РОВНО остаток: сумма «тело+голова» и есть угол
        // на игрока (пока он не упирается в предел тела).
        {
            float want = 100.0f*DEG2RAD;
            float b = tnpc_body_turn(want, 0.0f);
            float h = tnpc_head_turn(want, b);
            CHECK(fabsf((b + h) - want) < 1e-3f);
        }

        // Отрицательные углы симметричны.
        CHECK(fabsf(tnpc_body_turn(-90.0f*DEG2RAD, 0.0f) + (90.0f - 65.0f)*DEG2RAD) < 1e-3f);

        // ---- Точка вращения головы — СУСТАВ, а не начало координат ------
        //  Здесь была «змеиная голова». За точку брали перенос готовой
        //  костяной матрицы, а в ней лежит ОТКЛОНЕНИЕ от bind-позы:
        //  bm = invert(bindPose)*поза, в покое это почти единица и перенос
        //  у неё почти нулевой — то есть пол/ноги. Настоящая поза сустава
        //  это bindPose*bm.
        //
        //  Числа взяты из живого npc_herbalist.glb (Idle, кадр 0):
        //  перенос bm головы (−0.0002, −0.0743, 0.0352), а сам сустав —
        //  (0.0195, 1.5132, 0.0783).
        {
            Model mmdl;
            memset(&mmdl, 0, sizeof(mmdl));

            Matrix *bm = calloc(8, sizeof(Matrix));
            Matrix *ib = calloc(8, sizeof(Matrix));

            TNpcModel *mm = malloc(sizeof(TNpcModel));
            memset(mm, 0, sizeof(*mm));

            mm->model.skeleton.boneCount = 8;
            mm->bone_matrices = bm;
            mm->inverse_bind  = ib;
            mm->head_bone = 3;

            // bind-поза головы — шов шеи на 1.59 м (invert(inverseBindMatrix)).
            Matrix bind = MatrixTranslate(0.0003f, 1.5873f, 0.0431f);

            // Поза кадра: сустав опущен и сдвинут — как в Idle.
            Matrix pose = MatrixTranslate(0.0195f, 1.5132f, 0.0783f);

            bm[3] = MatrixMultiply(MatrixInvert(bind), pose);
            ib[3] = MatrixInvert(bind);

            Vector3 p = tnpc_head_pivot(mm);

            fprintf(stderr, "  точка вращения головы: y %.3f (сустав 1.513,"
                            " перенос bm %.3f)\n",
                    (double)p.y, (double)bm[3].m13);

            CHECK(fabsf(p.y - 1.5132f) < 1e-3f);    // голова, а не пол
            CHECK(fabsf(p.x - 0.0195f) < 1e-3f);
            CHECK(fabsf(p.z - 0.0783f) < 1e-3f);

            // Голова крутится ВОКРУГ ЭТОЙ точки: сама она неподвижна.
            Matrix rot = MatrixMultiply(
                MatrixMultiply(MatrixTranslate(-p.x, -p.y, -p.z),
                               MatrixRotateY(1.0f)),
                MatrixTranslate(p.x, p.y, p.z));

            Vector3 back = Vector3Transform(p, rot);
            CHECK(fabsf(back.x - p.x) < 1e-4f);
            CHECK(fabsf(back.y - p.y) < 1e-4f);
            CHECK(fabsf(back.z - p.z) < 1e-4f);

            // ГЛАВНОЕ ПРО ПОВОРОТ: голова должна повернуться на ПОЛНЫЙ угол,
            // а не на свою долю. Шея забирает 35%, голова добавляет 65% —
            // в сумме 100%, иначе человек будет смотреть мимо игрока.
            CHECK(fabsf(TNPC_NECK_SHARE) > 0.0f);
            CHECK(TNPC_NECK_SHARE < 0.6f);        // шея — помощь, не основа

            // И сустав головы обязан остаться на месте: если он поедет,
            // голова оторвётся от шеи (это и было на скриншоте).
            //
            //  ГРАБЛИ ТЕСТА: поворачивать надо АБСОЛЮТНУЮ точку. Повернув
            //  (face - p) и прибавив p назад, получим ровно вращение вокруг
            //  шеи, и сравнение ничего не покажет — на этом я уже попался.
            {
                TNpcModel *tm = malloc(sizeof(TNpcModel));
                memset(tm, 0, sizeof(*tm));

                tm->model.skeleton.boneCount = 8;
                tm->model.skeleton.bones =
                    (BoneInfo *)calloc(8, sizeof(BoneInfo));
                tm->bone_matrices = (Matrix *)calloc(8, sizeof(Matrix));
                tm->inverse_bind  = (Matrix *)calloc(8, sizeof(Matrix));

                for (int i = 0; i < 8; i++)
                {
                    tm->bone_matrices[i] = MatrixIdentity();
                    tm->inverse_bind[i]  = MatrixIdentity();
                    tm->model.skeleton.bones[i].parent = -1;
                }

                // Цепочка: 0 -> 1 (Neck) -> 2 (Head) -> 3 (шляпа/волосы).
                tm->model.skeleton.bones[1].parent = 0;
                tm->model.skeleton.bones[2].parent = 1;
                tm->model.skeleton.bones[3].parent = 2;

                tm->head_bone = 2;
                tm->head_bone_parent = 1;

                // Шея на 1.45, голова на 1.55.
                tm->inverse_bind[1] = MatrixInvert(MatrixTranslate(0, 1.45f, 0));
                tm->inverse_bind[2] = MatrixInvert(MatrixTranslate(0, 1.55f, 0));

                const float want = 60.0f*DEG2RAD;
                tnpc_turn_head(tm, want);

                // Угол из матрицы поворота вокруг Y: atan2(m0, m8)... берём
                // по двум осям и складываем повороты шеи и головы.
                float a_neck = atan2f(tm->bone_matrices[1].m8, tm->bone_matrices[1].m0);
                float a_head = atan2f(tm->bone_matrices[2].m8, tm->bone_matrices[2].m0);

                fprintf(stderr, "  поворот: шея %.1f°, голова всего %.1f°"
                                " (заказано %.1f°)\n",
                        (double)(a_neck*RAD2DEG), (double)(a_head*RAD2DEG),
                        (double)(want*RAD2DEG));

                CHECK(fabsf(a_neck) > 0.05f);              // шея участвует
                CHECK(fabsf(a_head - want) < 1e-3f);       // голова — полный угол

                // Потомство (волосы, шляпа) едет вместе с головой.
                float a_locks = atan2f(tm->bone_matrices[3].m8, tm->bone_matrices[3].m0);
                CHECK(fabsf(a_locks - want) < 1e-3f);

                // Шея НЕ сдвинулась со своего места: она крутится вокруг
                // собственного сустава, а не летает.
                Vector3 neck_pos = tnpc_bone_world(tm, 1);
                CHECK(fabsf(neck_pos.y - 1.45f) < 1e-3f);
                CHECK(fabsf(neck_pos.x) < 1e-3f);

                // Голова осталась на 1.55 по высоте и не уехала вбок
                // больше чем на радиус скрутки шеи (3 см).
                Vector3 head_pos = tnpc_bone_world(tm, 2);
                CHECK(fabsf(head_pos.y - 1.55f) < 0.02f);
                CHECK(fabsf(head_pos.x) < 0.06f);

                free(tm->model.skeleton.bones);
                free(tm->bone_matrices);
                free(tm->inverse_bind);
                free(tm);
            }

            // Нет костяных матриц — берём привязку, а не мусор.
            Transform *bp = calloc(8, sizeof(Transform));
            for (int i = 0; i < 8; i++)
            {
                bp[i].scale = (Vector3){ 1, 1, 1 };
                bp[i].rotation = QuaternionIdentity();
            }
            bp[3].translation = (Vector3){ 0.0f, 1.5873f, 0.0431f };
            mm->model.skeleton.bindPose = bp;

            mm->bone_matrices = NULL;
            CHECK(fabsf(tnpc_head_pivot(mm).y - 1.5873f) < 1e-3f);

            // Совсем без скелета — центр головы по вершинам.
            mm->inverse_bind = NULL;
            mm->model.skeleton.boneCount = 0;
            mm->head_center = (Vector3){ 0.0f, 1.70f, 0.05f };
            CHECK(fabsf(tnpc_head_pivot(mm).y - 1.70f) < 1e-3f);

            free(mm);
            free(bm);
            free(ib);
            free(bp);
        }

        // Голова находилась по шву скелета, а не по высоте: центр — по
        // вершинам с весом на кость Head.
        float v[] = { 0, 1.60f, 0,  0, 1.80f, 0,   0, 0.20f, 0 };
        float w[] = { 1, 0, 0, 0,   1, 0, 0, 0,    1, 0, 0, 0 };
        unsigned char bi[] = { 1, 0, 0, 0,  1, 0, 0, 0,  0, 0, 0, 0 };

        Mesh mesh;
        memset(&mesh, 0, sizeof(mesh));
        mesh.vertices = v;
        mesh.boneWeights = w;
        mesh.boneIndices = bi;
        mesh.vertexCount = 3;

        Vector3 c = { 0 };
        float hh = 0.0f;
        int n = tnpc_head_vertices(&mesh, 1, 1, 4, &c, &hh);

        CHECK(n == 2);                                  // две вершины на голове
        CHECK(fabsf(c.y - 1.70f) < 0.01f);
        CHECK(fabsf(hh - 0.20f) < 0.01f);               // 1.60..1.80
        CHECK(tnpc_head_vertices(&mesh, 1, 3, 4, &c, &hh) == 0);   // кости без вершин
        CHECK(tnpc_head_vertices(NULL, 0, 1, 4, &c, &hh) == 0);
    }
}
