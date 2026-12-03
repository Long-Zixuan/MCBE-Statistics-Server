#include "HardwareInfo.h"

#include <windows.h>
#include <combaseapi.h>
#include <cstring>
#include <d3dkmthk.h>
#include <dxgi1_6.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <winreg.h>
#include <vector>

namespace {
LUID g_currentLuid = {};

std::string wideToNarrow(const wchar_t *w) {
	int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
	if (len <= 0) {
		return std::string();
	}
	std::string s((size_t)len - 1, 0);
	WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], len, nullptr, nullptr);
	return s;
}
} // namespace

void setCurrentAdapterLuid(LUID luid) {
	g_currentLuid = luid;
}

float getCpuUsage() {
	static FILETIME prevIdle = {};
	static FILETIME prevKernel = {};
	static FILETIME prevUser = {};
	static bool first = true;

	FILETIME idle, kernel, user;
	if (!GetSystemTimes(&idle, &kernel, &user)) {
		return 0.0f;
	}

	auto toU64 = [](const FILETIME &ft) -> ULONGLONG {
		return ((ULONGLONG)ft.dwHighDateTime << 32) | (ULONGLONG)ft.dwLowDateTime;
	};

	if (first) {
		prevIdle = idle;
		prevKernel = kernel;
		prevUser = user;
		first = false;
		return 0.0f;
	}

	ULONGLONG dIdle = toU64(idle) - toU64(prevIdle);
	ULONGLONG dKernel = toU64(kernel) - toU64(prevKernel);
	ULONGLONG dUser = toU64(user) - toU64(prevUser);
	prevIdle = idle;
	prevKernel = kernel;
	prevUser = user;

	ULONGLONG total = dKernel + dUser;
	if (total == 0) {
		return 0.0f;
	}

	float usage = (float)((double)(total - dIdle) * 100.0 / (double)total);
	if (usage < 0.0f) usage = 0.0f;
	if (usage > 100.0f) usage = 100.0f;
	return usage;
}

float getMemoryUsage() {
	MEMORYSTATUSEX m = {};
	m.dwLength = sizeof(m);
	if (!GlobalMemoryStatusEx(&m)) {
		return 0.0f;
	}
	return (float)m.dwMemoryLoad;
}

uint64_t getTotalMemoryBytes() {
	MEMORYSTATUSEX m = {};
	m.dwLength = sizeof(m);
	if (!GlobalMemoryStatusEx(&m)) {
		return 0;
	}
	return (uint64_t)m.ullTotalPhys;
}

uint32_t getCpuCoreCount() {
	SYSTEM_INFO si;
	GetSystemInfo(&si);
	return si.dwNumberOfProcessors;
}

std::string getCpuName() {
	char name[256] = {};
	DWORD size = sizeof(name);
	HKEY key = nullptr;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
					  "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0,
					  KEY_READ, &key) == ERROR_SUCCESS) {
		RegQueryValueExA(key, "ProcessorNameString", nullptr, nullptr,
						 (LPBYTE)name, &size);
		RegCloseKey(key);
	}
	if (name[0] == '\0') {
		return "Unknown CPU";
	}
	return std::string(name);
}

// Enumerate DXGI adapters and return the one matching the current adapter LUID
// (falling back to adapter 0).
static void getGpuAdapter(DXGI_ADAPTER_DESC1 &outDesc, bool &found) {
	found = false;
	IDXGIFactory1 *factory = nullptr;
	if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
		return;
	}

	DXGI_ADAPTER_DESC1 fallback = {};
	bool haveFallback = false;

	for (UINT i = 0;; ++i) {
		IDXGIAdapter1 *adapter = nullptr;
		if (factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND) {
			break;
		}
		DXGI_ADAPTER_DESC1 desc = {};
		adapter->GetDesc1(&desc);
		if (!haveFallback) {
			fallback = desc;
			haveFallback = true;
		}
		if (desc.AdapterLuid.HighPart == g_currentLuid.HighPart &&
			desc.AdapterLuid.LowPart == g_currentLuid.LowPart) {
			outDesc = desc;
			found = true;
			adapter->Release();
			break;
		}
		adapter->Release();
	}
	factory->Release();

	if (!found && haveFallback) {
		outDesc = fallback;
		found = true;
	}
}

std::string getGpuName() {
	DXGI_ADAPTER_DESC1 desc = {};
	bool found = false;
	getGpuAdapter(desc, found);
	if (!found) {
		return "Unknown GPU";
	}
	return wideToNarrow(desc.Description);
}

uint64_t getGpuMemoryBytes() {
	DXGI_ADAPTER_DESC1 desc = {};
	bool found = false;
	getGpuAdapter(desc, found);
	if (!found) {
		return 0;
	}
	return desc.DedicatedVideoMemory;
}

float getGpuUsage() {
	static PDH_HQUERY query = nullptr;
	static PDH_HCOUNTER counter = nullptr;
	static bool initFailed = false;

	if (!query && !initFailed) {
		if (PdhOpenQueryA(nullptr, 0, &query) != ERROR_SUCCESS) {
			query = nullptr;
			initFailed = true;
			return 0.0f;
		}
		if (PdhAddEnglishCounterA(query,
								  "\\GPU Engine(*)\\Utilization Percentage", 0,
								  &counter) != ERROR_SUCCESS) {
			PdhCloseQuery(query);
			query = nullptr;
			counter = nullptr;
			initFailed = true;
			return 0.0f;
		}
	}

	if (!query || !counter) {
		return 0.0f;
	}

	if (PdhCollectQueryData(query) != ERROR_SUCCESS) {
		return 0.0f;
	}

	DWORD bufferSize = 0;
	DWORD itemCount = 0;
	if (PdhGetFormattedCounterArray(counter, PDH_FMT_DOUBLE, &bufferSize,
									&itemCount, nullptr) != PDH_MORE_DATA) {
		return 0.0f;
	}

	std::vector<BYTE> buffer(bufferSize);
	auto *items =
		reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM *>(buffer.data());
	if (PdhGetFormattedCounterArray(counter, PDH_FMT_DOUBLE, &bufferSize,
									&itemCount, items) != ERROR_SUCCESS) {
		return 0.0f;
	}

	double total3D = 0.0;
	for (DWORD i = 0; i < itemCount; ++i) {
		if (items[i].szName && strstr(items[i].szName, "engtype_3D")) {
			total3D += items[i].FmtValue.doubleValue;
		}
	}

	if (total3D < 0.0) total3D = 0.0;
	if (total3D > 100.0) total3D = 100.0;
	return (float)total3D;
}
