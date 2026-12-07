// =============================================================================
//  tools/glb_info.c — «что лежит в этом .glb?»
// =============================================================================
//  Зачем: игру нельзя запустить без монитора, а вопрос «модель-то хоть
//  нормальная?» возникает постоянно. Особенно после того, как NPC трижды
//  подряд нарисовался ящиком не из-за модели.
//
//  Печатает ровно то, что нужно знать до того, как класть файл в игру:
//  габариты, треугольники, узлы, скелет, длину idle, куда смотрит «лицо»
//  и есть ли в файле материал с текстурой.
//
//  Собирается отдельно, без raylib — только cgltf:
//      make model-info
//      ./build/tools/glb_info assets/models/npc_herbalist.glb
// =============================================================================
#include <stdio.h>
#include <string.h>
#include <math.h>

#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

// Куда смотрит «лицо». Надёжнее всего по ступням: у всех людей носок
// выдвинут вперёд. Считаем центр масс вершин ниже 8% роста.
static void guess_facing(cgltf_data *data, float height)
{
    float sum_z = 0.0f, sum_x = 0.0f;
    int n = 0;

    for (cgltf_size m = 0; m < data->meshes_count; m++)
        for (cgltf_size p = 0; p < data->meshes[m].primitives_count; p++)
        {
            cgltf_primitive *prim = &data->meshes[m].primitives[p];
            cgltf_accessor *pos = NULL;

            for (cgltf_size a = 0; a < prim->attributes_count; a++)
                if (prim->attributes[a].type == cgltf_attribute_type_position)
                    pos = prim->attributes[a].data;

            if (!pos) continue;

            for (cgltf_size v = 0; v < pos->count; v++)
            {
                cgltf_float buf[3] = { 0 };
                if (!cgltf_accessor_read_float(pos, v, buf, 3)) continue;
                if (buf[1] > height*0.08f) continue;

                sum_x += buf[0];
                sum_z += buf[2];
                n++;
            }
        }

    if (n > 0)
        printf("  ступни: центр смещён на x=%+.3f z=%+.3f -> лицо смотрит в %s\n",
               sum_x/n, sum_z/n, (sum_z/n) >= 0.0f ? "+Z" : "-Z");
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        fprintf(stderr, "использование: %s <файл.glb>\n", argv[0]);
        return 2;
    }

    cgltf_options opt = { 0 };
    cgltf_data *data = NULL;

    cgltf_result r = cgltf_parse_file(&opt, argv[1], &data);
    if (r != cgltf_result_success)
    {
        printf("%s: НЕ РАЗОБРАЛСЯ (код %d)\n", argv[1], (int)r);
        return 1;
    }

    r = cgltf_load_buffers(&opt, data, argv[1]);
    if (r != cgltf_result_success) printf("внимание: буферы не загрузились (код %d)\n", (int)r);

    int tris = 0, verts = 0, textured = 0;
    float miny = 1e9f, maxy = -1e9f, minx = 1e9f, maxx = -1e9f;

    for (cgltf_size m = 0; m < data->meshes_count; m++)
        for (cgltf_size p = 0; p < data->meshes[m].primitives_count; p++)
        {
            cgltf_primitive *prim = &data->meshes[m].primitives[p];

            for (cgltf_size a = 0; a < prim->attributes_count; a++)
            {
                cgltf_accessor *acc = prim->attributes[a].data;
                if (!acc) continue;

                if (prim->attributes[a].type == cgltf_attribute_type_position)
                {
                    verts += (int)acc->count;

                    for (cgltf_size v = 0; v < acc->count; v++)
                    {
                        cgltf_float b[3] = { 0 };
                        if (!cgltf_accessor_read_float(acc, v, b, 3)) continue;
                        if (b[1] < miny) miny = b[1];
                        if (b[1] > maxy) maxy = b[1];
                        if (b[0] < minx) minx = b[0];
                        if (b[0] > maxx) maxx = b[0];
                    }
                }
            }

            if (prim->indices) tris += (int)(prim->indices->count/3);
            else tris += (int)(verts/3);
        }

    for (cgltf_size m = 0; m < data->materials_count; m++)
        if (data->materials[m].has_pbr_metallic_roughness &&
            data->materials[m].pbr_metallic_roughness.base_color_texture.texture)
            textured++;

    printf("%s\n", argv[1]);
    printf("  мешей %d, узлов %d, треугольников %d, вершин %d\n",
           (int)data->meshes_count, (int)data->nodes_count, tris, verts);
    printf("  рост %.2f м, ширина %.2f м\n", maxy - miny, maxx - minx);
    printf("  скелет: %s, анимаций %d\n",
           data->skins_count ? "есть" : "нет", (int)data->animations_count);

    for (cgltf_size a = 0; a < data->animations_count; a++)
        printf("    [%d] %s\n", (int)a,
               data->animations[a].name ? data->animations[a].name : "без имени");

    printf("  материалы с текстурой: %d из %d\n", textured, (int)data->materials_count);
    printf("  двусторонних материалов: ");

    int two = 0;
    for (cgltf_size m = 0; m < data->materials_count; m++) if (data->materials[m].double_sided) two++;
    printf("%d\n", two);

    guess_facing(data, maxy - miny);

    cgltf_free(data);
    return 0;
}
