#include "graph.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

namespace qos
{

// The file: GRAPH_FLOAT_FILE, the number of knots, then x and y of each. jb_mp_s: 0x104152D0
bool GraphFloat_Load(GraphFloat *graph, const char *path)
{
    static constexpr char HEADER[] = "GRAPH_FLOAT_FILE";
    *graph = {};
    graph->scale = 1.0f;
    const RawFile *const file = DB_FindXAsset<RawFile>(ASSET_TYPE_RAWFILE, path);
    if (!file || !file->buffer || std::strncmp(file->buffer, HEADER, sizeof(HEADER) - 1) != 0)
        return false;
    strncpy_s(graph->name, path, _TRUNCATE);
    std::istringstream text(file->buffer + sizeof(HEADER) - 1);
    if (!(text >> graph->knotCount))
        return false;
    int32_t count = 0;
    float x;
    float y;
    while (text >> x >> y)
    {
        if (count >= GRAPH_MAX_KNOTS)
            break;
        graph->knots[count][0] = x;
        graph->knots[count][1] = y;
        ++count;
    }
    // The DLL stops with an error here
    if (count == graph->knotCount)
        return true;
    graph->knotCount = 0;
    return false;
}

// jb_mp_s: 0x1027AA30
float GraphFloat_GetValue(const GraphFloat &graph, float x)
{
    if (x >= 1.0f)
        x = 1.0f;
    float value = -1.0f;
    for (int32_t i = 1; i < graph.knotCount; ++i)
    {
        if (graph.knots[i][0] < x)
            continue;
        const float *const from = graph.knots[i - 1];
        const float *const to = graph.knots[i];
        const float part = (float)(((double)x - from[0]) / ((double)to[0] - from[0]));
        value = (float)((double)part * ((double)to[1] - from[1]) + from[1]);
        break;
    }
    if (value < 0.0f && graph.knotCount > 0)
        value = graph.knots[graph.knotCount - 1][1];
    return graph.scale * value;
}

} // namespace qos
