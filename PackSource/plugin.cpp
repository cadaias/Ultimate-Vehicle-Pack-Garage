#include <vm6/mod_api.h>
#include <victory_mod_sdk.h>
#include "production_paths.hpp"

static_assert(sizeof(victory_game_api) == 272, "Use the released Vehicle Trainer 0.4.3 service ABI");
extern "C" const Vm6ModDescriptorV1* VM6_CALL ucp_transport_query(uint32_t);
extern "C" const Vm6ModDescriptorV1* VM6_CALL ucp_stream_query(uint32_t);
extern "C" const Vm6ModDescriptorV1* VM6_CALL ucp_menu_query(uint32_t);
namespace {
const Vm6ModDescriptorV1* menu = nullptr;
bool started = false;
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if (started) return VM6_DUPLICATE_HOST;
    started = true;
    // One entrypoint: the exact archives are prepared first, then loose streaming,
    // then the manual menu. The host owns all three under the production package id.
    for (const auto query : {ucp_transport_query, ucp_stream_query, ucp_menu_query}) {
        const auto part = query(1);
        if (!part || !part->on_load) return VM6_UNSUPPORTED_ABI;
        const auto result = part->on_load(api);
        if (result != VM6_OK) return result;
        menu = part;
    }
    if (api->log) api->log(api->context, VM6_LOG_INFO, "UCP_RELEASE ready; installed archives + stream + manual menu; no automatic spawn or player movement");
    return VM6_OK;
}
void VM6_CALL frame(const Vm6FrameV1* value) { if (menu && menu->on_frame) menu->on_frame(value); }
void VM6_CALL unload() { if (menu && menu->on_unload) menu->on_unload(); menu = nullptr; }
const Vm6ModDescriptorV1 descriptor{sizeof(descriptor), 1, "Ultimate Vehicle Pack (Alpha)", "0.1.7",
    VM6_CAP_MEMORY | VM6_CAP_HOOKS | VM6_CAP_SERVICES, VM6_PLUGIN_PROCESS_LIFETIME, 0, load, frame, unload};
}
extern "C" VM6_MOD_EXPORT const Vm6ModDescriptorV1* VM6_CALL vm6_mod_query(uint32_t abi) { return abi == 1 ? &descriptor : nullptr; }
// Used only by the offline install-layout check. No title access or hooks.
extern "C" VM6_MOD_EXPORT const wchar_t* VM6_CALL ucp_release_directory() {
    static const std::wstring folder = ucp::release::directory().wstring(); return folder.c_str();
}
