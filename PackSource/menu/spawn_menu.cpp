#include "spawn_menu.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_set>

namespace urban {
namespace {
constexpr const char* provider = "vicemods/ultimate-vehicle-pack";
constexpr const char* backend_provider = "vicemods/vehicles-trainer";
constexpr const char* root_label = "Ultimate Pack Vehicle Spawn Menu";
#ifdef URBAN_SOURCE_SEAT_PREVIEW
constexpr const char* root_description = "Choose an additional pack vehicle to spawn.";
constexpr const char* spawn_success = "Vehicle spawned";
#else
constexpr const char* root_description = "Spawn the pack's additional vehicles in front of your character.";
constexpr const char* spawn_success = "Vehicle spawned in front of your character";
#endif
}
bool SpawnMenu::start(const Vm6ModApiV1* host, const Vm6MenuApiV1* menu, const victory_game_api* game, std::span<const Vehicle> vehicles) {
    if (host_ || !host || !host->owner_active || !menu || menu->size < sizeof(Vm6MenuApiV1) || menu->abi_major != 1 ||
        !menu->replace || !menu->remove || !menu->status || !VICTORY_GAME_API_HAS(game,spawn_vehicle_key_result) ||
        !game->available || !game->drivable_vehicle_count || !game->drivable_vehicle_info || !game->spawn_vehicle_key ||
        !game->spawn_vehicle_key_result || vehicles.empty() || vehicles.size() > 2048) return false;
    std::unordered_set<uint64_t> keys;
    for (const auto& vehicle : vehicles) {
        if (!vehicle.key || !vehicle.label || !*vehicle.label || !keys.insert(vehicle.key).second) return false;
    }
    host_ = host; menu_ = menu; game_ = game;
    actions_.reserve(vehicles.size());
    for (const auto& vehicle : vehicles) actions_.push_back({this,vehicle,false});
    if (!publish()) { stop(); return false; }
    return true;
}
bool SpawnMenu::backend_active() const {
    return host_ && host_->owner_active(host_->context,backend_provider) != 0;
}
void SpawnMenu::status(uint32_t tone, const char* message) const {
    menu_->status(menu_->context,tone,message);
    if (host_->log) host_->log(host_->context,tone == VM6_MENU_BAD ? VM6_LOG_WARNING : VM6_LOG_INFO,message);
}
bool SpawnMenu::discover() {
    if (!backend_active() || !game_->available(VICTORY_GAME_FEATURE_VEHICLES)) return false;
    const auto count = game_->drivable_vehicle_count();
    if (!count || count > 2048) return false;
    std::unordered_set<uint64_t> live;
    for (uint32_t i = 0; i < count; ++i) {
        victory_drivable_vehicle vehicle{};
        if (game_->drivable_vehicle_info(i,&vehicle) != VICTORY_GAME_OK || !vehicle.key || !live.insert(vehicle.key).second) return false;
    }
    for (auto& action : actions_) action.present = live.contains(action.vehicle.key);
    return true;
}
bool SpawnMenu::publish() {
    std::vector<Vm6MenuEntryV1> rows;
    rows.push_back({1,0,root_label,root_description,1,0,nullptr,nullptr,nullptr});
    uint64_t id = 2;
    for (auto& action : actions_) {
        if (enabled_ && action.present) rows.push_back({id++,1,action.vehicle.label,action.vehicle.description,0,0,selected,&action,nullptr});
    }
    if (rows.size() == 1) rows.push_back({id,1,discovered_ ? "Pack vehicles are not loaded" : "Load story mode to discover pack vehicles",
        "A vehicle must be registered before it can be spawned.",0,0,nullptr,nullptr,nullptr});
    const auto result = menu_->replace(menu_->context,provider,rows.data(),static_cast<uint32_t>(rows.size()));
    dirty_ = result != VM6_OK;
    if (result == VM6_OK) {
        published_ = true;
        if (host_->log) {
            char text[144];
            std::snprintf(text,sizeof(text),"UCP_MENU_PUBLISHED configured=%zu available=%zu catalog_ready=%u",
                actions_.size(),enabled_ ? static_cast<size_t>(std::count_if(actions_.begin(),actions_.end(),[](const auto& action) { return action.present; })) : 0,discovered_ ? 1u : 0u);
            host_->log(host_->context,VM6_LOG_INFO,text);
        }
    }
    return result == VM6_OK;
}
void VM6_CALL SpawnMenu::selected(void* user) {
    auto& action = *static_cast<Action*>(user);
    action.owner->activate(action);
}
void SpawnMenu::activate(Action& action) {
    if (!backend_active() || !enabled_ || !action.present) { status(VM6_MENU_BAD,"This pack vehicle is unavailable"); return; }
    if (pending_ || game_->spawn_vehicle_key_result(nullptr) == VICTORY_GAME_PENDING) {
        status(VM6_MENU_INFO,"A vehicle is still spawning; resume gameplay and wait"); return;
    }
    const auto result = game_->spawn_vehicle_key(action.vehicle.key);
    if (result == VICTORY_GAME_PENDING) {
        pending_ = action.vehicle.key; pending_seconds_ = 0;
        status(VM6_MENU_INFO,"Loading vehicle; resume gameplay and wait");
    } else {
        status(VM6_MENU_BAD,result == VICTORY_GAME_NO_PLAYER ? "Load into story mode first" : "The game could not start this vehicle request");
    }
}
void SpawnMenu::frame(float delta) {
    if (!host_) return;
    const auto elapsed = std::isfinite(delta) && delta > 0 ? std::min(delta,1.f) : 0.f;
    if (!backend_active()) {
        if (enabled_) { enabled_ = false; publish(); }
        else if (dirty_) publish();
        if (pending_) { pending_ = 0; status(VM6_MENU_BAD,"Vehicle spawning became unavailable; no spawn confirmed"); }
        return;
    }
    if (pending_) {
        uint64_t key = 0;
        const auto result = game_->spawn_vehicle_key_result(&key);
        if (result == VICTORY_GAME_PENDING) {
            pending_seconds_ += elapsed;
            if (pending_seconds_ >= 30.f) {
                pending_seconds_ = 0;
                status(VM6_MENU_INFO,"Vehicle is still loading; resume gameplay and wait");
            }
        } else {
            const auto requested = pending_; pending_ = 0;
            if (key != requested) status(VM6_MENU_BAD,"Vehicle request changed; no spawn confirmed");
            else status(result == VICTORY_GAME_OK ? VM6_MENU_GOOD : VM6_MENU_BAD,
                result == VICTORY_GAME_OK ? spawn_success : "The game refused or failed the vehicle spawn");
        }
    }
    refresh_ -= elapsed;
    if (refresh_ > 0) return;
    refresh_ = 1.f;
    std::vector<bool> previous;
    for (const auto& action : actions_) previous.push_back(action.present);
    const bool ready = discover();
    bool changed = ready != enabled_ || ready != discovered_;
    enabled_ = ready; discovered_ = ready;
    for (size_t i = 0; i < actions_.size(); ++i) changed = changed || previous[i] != actions_[i].present;
    if (changed || dirty_) publish();
}
void SpawnMenu::stop() {
    if (published_) menu_->remove(menu_->context,provider);
    actions_.clear(); host_ = nullptr; menu_ = nullptr; game_ = nullptr;
    pending_ = 0; refresh_ = 0; pending_seconds_ = 0;
    published_ = false; discovered_ = false; enabled_ = false; dirty_ = false;
}
}
