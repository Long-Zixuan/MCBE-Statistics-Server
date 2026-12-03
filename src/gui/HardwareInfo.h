#pragma once

#include <cstdint>
#include <string>
#include <windows.h>

float getCpuUsage();
float getGpuUsage();
float getMemoryUsage();
uint32_t getCpuCoreCount();
std::string getCpuName();
std::string getGpuName();
uint64_t getGpuMemoryBytes();
uint64_t getTotalMemoryBytes();
void setCurrentAdapterLuid(LUID luid);
