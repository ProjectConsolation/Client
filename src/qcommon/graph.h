#pragma once

// A curve from a .graph file. The original is graph.cpp.

#include <cstdint>

namespace qos
{

constexpr int32_t GRAPH_MAX_KNOTS = 32;

struct GraphFloat // 328 bytes in the DLL
{
    char name[64];
    float knots[GRAPH_MAX_KNOTS][2]; // x from 0 to 1, y
    int32_t knotCount;               // 0x140
    float scale;                     // 0x144
};

// Reads a raw file with the header GRAPH_FLOAT_FILE. False: there is no such file, or it is wrong.
bool GraphFloat_Load(GraphFloat *graph, const char *path); // my name
float GraphFloat_GetValue(const GraphFloat &graph, float x);

} // namespace qos
