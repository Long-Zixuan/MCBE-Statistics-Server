#pragma once

#include <cstdint>
#include <string>
#include <windows.h>

float getCpuUsage();
float getGpuUsage();
float getMemoryUsage();
uint32_t getCpuCoreCount();
uint32_t getCpuFrequencyMHz();
std::string getCpuName();
std::string getGpuName();
uint64_t getGpuMemoryBytes();
uint64_t getTotalMemoryBytes();
std::string getMemoryVendor();
void setCurrentAdapterLuid(LUID luid);

// Graphics API of the game's swap chain, reported in the Hardware info window.
enum class GraphicsApi {
    Unknown,
    D3D11,
    D3D12,
};
void setGraphicsApi(GraphicsApi api);
GraphicsApi getGraphicsApi();
const char* getGraphicsApiName();
