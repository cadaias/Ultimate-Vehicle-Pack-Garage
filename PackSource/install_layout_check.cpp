#include <Windows.h>
#include <vm6/mod_api.h>
#include <filesystem>
#include <iostream>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const auto expected = std::filesystem::absolute(argv[1]);
    SetEnvironmentVariableW(L"UCP_ARCHIVE_PROXY_FILE", L"Z:\\wrong\\vehicle.rpf");
    SetEnvironmentVariableW(L"UCP_STREAM_PROBE_DIR", L"Z:\\wrong\\stream");
    const auto module = LoadLibraryW((expected / L"UltimateVehiclePack.dll").c_str());
    if (!module) return 3;
    const auto folder = reinterpret_cast<const wchar_t*(VM6_CALL*)()>(GetProcAddress(module,"ucp_release_directory"));
    const auto query = reinterpret_cast<const Vm6ModDescriptorV1*(VM6_CALL*)(uint32_t)>(GetProcAddress(module,"vm6_mod_query"));
    if (!folder || !query || query(2) || !query(1) || query(1)->on_load(nullptr) != VM6_UNSUPPORTED_ABI) return 4;
    if (std::filesystem::path(folder()) != expected) return 5;
    for (const auto name : {L"vehicle_metadata.rpf", L"vehicles_cars_sport.rpf", L"data.rpf"})
        if (!std::filesystem::is_regular_file(expected / L"archives" / name)) return 6;
    if (!std::filesystem::is_regular_file(expected / L"stream" / L"stream-bindings.txt")) return 7;
    std::cout << "Installed DLL resolves its relocated module folder; poisoned development environment ignored; exact archive/stream layout exists; ABI/no-host refusal passed.\n";
    FreeLibrary(module); return 0;
}
