#pragma once
#include <vm6/menu_api.h>
#include <victory_mod_sdk.h>
#include <cstdint>
#include <span>
#include <vector>

namespace urban {
struct Vehicle {
    uint64_t key;
    const char* label;
    const char* description;
};

// Frontend only. Vehicle Trainer owns native invocation, model streaming and tasks.
class SpawnMenu {
public:
    bool start(const Vm6ModApiV1*, const Vm6MenuApiV1*, const victory_game_api*, std::span<const Vehicle>);
    void frame(float delta);
    void stop();
private:
    struct Action { SpawnMenu* owner; Vehicle vehicle; bool present = false; };
    const Vm6ModApiV1* host_ = nullptr;
    const Vm6MenuApiV1* menu_ = nullptr;
    const victory_game_api* game_ = nullptr;
    std::vector<Action> actions_;
    uint64_t pending_ = 0;
    float refresh_ = 0, pending_seconds_ = 0;
    bool published_ = false, discovered_ = false, enabled_ = false, dirty_ = false;
    bool backend_active() const;
    bool discover();
    bool publish();
    void status(uint32_t, const char*) const;
    void activate(Action&);
    static void VM6_CALL selected(void*);
};
}
