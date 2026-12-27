#pragma once
#include <vm6/loader_api.h>
#include <Windows.h>
#include <algorithm>
#include <filesystem>
#include <string>

namespace ucp::release {
inline std::filesystem::path directory() {
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&directory), &module)) return {};
    std::wstring name(32768, L'\0');
    const auto count = GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()));
    if (!count || count >= name.size()) return {};
    name.resize(count);
    return std::filesystem::path(name).parent_path();
}

inline bool utf8_to_wide(const char* utf8, std::wstring& out) {
    out.clear();
    if (!utf8 || !utf8[0]) return false;
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, nullptr, 0);
    if (needed <= 1) return false;
    out.resize(static_cast<size_t>(needed - 1));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out.data(), needed) == needed;
}

inline bool wide_to_utf8(const std::wstring& wide, std::string& out) {
    out.clear();
    if (wide.empty()) return false;
    const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return false;
    out.resize(static_cast<size_t>(needed));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), static_cast<int>(wide.size()), out.data(), needed, nullptr, nullptr) == needed;
}

inline bool final_dos_path(HANDLE handle, std::wstring& out) {
    out.clear();
    if (handle == INVALID_HANDLE_VALUE) return false;
    std::wstring raw(32768, L'\0');
    const auto count = GetFinalPathNameByHandleW(handle, raw.data(), static_cast<DWORD>(raw.size()), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (count <= 4 || count >= raw.size() || raw.compare(0, 4, L"\\\\?\\") != 0) return false;
    out.assign(raw.data() + 4, count - 4);
    return true;
}

// Convert a canonical host path beneath session->game_root into a title-native
// "g:/..." path so Xbox virtual drive translation (G:/T:) never doubles host paths.
inline bool title_virtual_path(const Vm6SessionV1* session, const std::filesystem::path& canonical_file, std::string& out) {
    out.clear();
    std::wstring file_w = canonical_file.wstring();
    std::replace(file_w.begin(), file_w.end(), L'/', L'\\');
    if (session && session->game_root && session->game_root[0]) {
        std::wstring root_w;
        if (utf8_to_wide(session->game_root, root_w)) {
            const auto root_handle = CreateFileW(root_w.c_str(), FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (root_handle != INVALID_HANDLE_VALUE) {
                std::wstring resolved_root;
                if (final_dos_path(root_handle, resolved_root)) root_w = std::move(resolved_root);
                CloseHandle(root_handle);
            }
            std::replace(root_w.begin(), root_w.end(), L'/', L'\\');
            while (!root_w.empty() && root_w.back() == L'\\') root_w.pop_back();
            if (!root_w.empty() && file_w.size() > root_w.size() + 1 && file_w[root_w.size()] == L'\\' &&
                CompareStringOrdinal(file_w.c_str(), static_cast<int>(root_w.size()), root_w.c_str(), static_cast<int>(root_w.size()), TRUE) == CSTR_EQUAL) {
                std::wstring rel = file_w.substr(root_w.size() + 1);
                std::replace(rel.begin(), rel.end(), L'\\', L'/');
                std::string rel_utf8;
                if (wide_to_utf8(rel, rel_utf8)) {
                    out = "g:/" + rel_utf8;
                    return true;
                }
            }
        }
    }
    return wide_to_utf8(file_w, out);
}
}
