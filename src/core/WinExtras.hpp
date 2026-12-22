#pragma once

#include <QString>
#include <cstdint>
#include <optional>

namespace openamk::winextras {

// Cross-platform CPUID vendor + signature string
QString getCpuId();

// Windows process memory & direct window messaging helpers (safe no-op errors on non-Windows)
uint64_t openProcessByNameOrPid(const QString& nameOrPid, QString* errorOut = nullptr);
void closeProcessHandle(uint64_t handle);
std::optional<uint64_t> getModuleBaseAddress(uint64_t handle, const QString& moduleName, QString* errorOut = nullptr);
std::optional<int32_t> readProcessInt(uint64_t handle, uint64_t address, QString* errorOut = nullptr);
std::optional<uint8_t> readProcessByte(uint64_t handle, uint64_t address, QString* errorOut = nullptr);
bool writeProcessInt(uint64_t handle, uint64_t address, int32_t value, QString* errorOut = nullptr);
bool writeProcessByte(uint64_t handle, uint64_t address, uint8_t value, QString* errorOut = nullptr);

std::optional<int64_t> sendWindowMessage(uint64_t hwnd, uint32_t msg, uint64_t wParam, int64_t lParam, QString* errorOut = nullptr);
std::optional<QString> windowTitleFromPoint(int x, int y, QString* errorOut = nullptr);

} // namespace openamk::winextras
