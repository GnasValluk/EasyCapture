#pragma once

#include "common.h"

namespace ec {

// Stream keys never touch settings.ini: they live in the Windows Credential
// Manager, encrypted per user by DPAPI. `target` is a stable name such as
// "EasyCapture/stream/youtube".
bool SaveSecret(const std::wstring& target, const std::wstring& secret);
bool LoadSecret(const std::wstring& target, std::wstring* secret);
bool DeleteSecret(const std::wstring& target);
bool HasSecret(const std::wstring& target);

} // namespace ec
