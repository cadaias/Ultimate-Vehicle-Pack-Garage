#include "spawn_menu.hpp"
#include "catalog.hpp"
#ifdef URBAN_VEHICLE_CATALOG
#include <cstdio>
#endif

namespace {
urban::SpawnMenu menu;
Vm6Result VM6_CALL load(const Vm6ModApiV1* api) {
    if (!api || api->size < sizeof(Vm6ModApiV1) || api->abi_major != 1 || !api->session || !api->query_service) return VM6_UNSUPPORTED_ABI;
    const auto* session = api->session(api->context);
    if (!session || session->size < sizeof(Vm6SessionV1)) return VM6_INVALID_SESSION;
    if (session->play_mode != VM6_PLAY_MODDED) return VM6_NOT_MODDED;
    const auto* service = static_cast<const Vm6MenuApiV1*>(api->query_service(api->context,VM6_MENU_SERVICE,1,sizeof(Vm6MenuApiV1)));
    const auto* game = static_cast<const victory_game_api*>(api->query_service(api->context,"vm6.gta6.vehicles",1,sizeof(victory_game_api)));
#ifdef URBAN_VEHICLE_CATALOG
    if (api->log) {
        char text[128];
        std::snprintf(text,sizeof(text),"UCP_MENU_CATALOG input=%s vehicles=%zu",urban::catalog_input_sha256,urban::configured_vehicles.size());
        api->log(api->context,VM6_LOG_INFO,text);
    }
#endif
    return menu.start(api,service,game,urban::configured_vehicles) ? VM6_OK : VM6_UNSUPPORTED;
}
void VM6_CALL frame(const Vm6FrameV1* value) { if (value) menu.frame(value->delta_seconds); }
void VM6_CALL unload() { menu.stop(); }
#if defined(URBAN_FRONT_SPAWN_PREVIEW) || defined(URBAN_M8_FRONT_SPAWN_PREVIEW) || defined(URBAN_VEHICLE_CATALOG)
constexpr const char* menu_name = "Ultimate Pack Vehicle Spawn Menu";
#else
constexpr const char* menu_name = "Ultimate Pack Vehicle Spawn Menu research";
#endif
const Vm6ModDescriptorV1 descriptor{sizeof(descriptor),1,menu_name,urban::catalog_version,
    VM6_CAP_SERVICES,VM6_PLUGIN_PROCESS_LIFETIME,0,load,frame,unload};
}
extern "C" VM6_MOD_EXPORT const Vm6ModDescriptorV1* VM6_CALL vm6_mod_query(uint32_t abi) { return abi == 1 ? &descriptor : nullptr; }
