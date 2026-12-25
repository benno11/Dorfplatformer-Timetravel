#pragma once

#include <algorithm>
#include <vector>

#include "LevelLoader.h"
#include "Player.h"

inline bool LevelHasWrapTrigger(const std::vector<int>& objectIds, int triggerId) {
    return std::find(objectIds.begin(), objectIds.end(), triggerId) != objectIds.end();
}

inline bool LevelHasWrapControlTrigger(const std::vector<int>& objectIds,
                                       int enableTriggerId,
                                       int disableTriggerId) {
    return std::any_of(objectIds.begin(), objectIds.end(), [&](int id) {
        return id == enableTriggerId || id == disableTriggerId;
    });
}

inline bool PlayerTouchesLevelWrapTrigger(const Player& player,
                                          const std::vector<ObjectInstance>& objects,
                                          const std::vector<int>& objectIds,
                                          int triggerId) {
    const float playerRight = player.x + (float)player.w;
    const float playerBottom = player.y + (float)player.h;
    for (int i = 0; i < (int)objects.size(); ++i) {
        if (i >= (int)objectIds.size() || objectIds[i] != triggerId) continue;
        const float left = objects[i].x - 16.0f;
        const float top = objects[i].y - 16.0f;
        if (playerRight > left && player.x < left + 32.0f &&
            playerBottom > top && player.y < top + 32.0f) {
            return true;
        }
    }
    return false;
}

inline bool UpdateLevelWrapTriggerState(const Player& player,
                                        const std::vector<ObjectInstance>& objects,
                                        const std::vector<int>& objectIds,
                                        int enableTriggerId,
                                        int disableTriggerId,
                                        bool active) {
    if (PlayerTouchesLevelWrapTrigger(player, objects, objectIds, disableTriggerId)) {
        return false;
    }
    if (PlayerTouchesLevelWrapTrigger(player, objects, objectIds, enableTriggerId)) {
        return true;
    }
    return active;
}

// Indexed hot path: disabled triggers still win regardless of object order.
inline bool UpdateIndexedLevelWrapTriggerState(const Player& player,
        const std::vector<ObjectInstance>& objects, const std::vector<int>& enable,
        const std::vector<int>& disable, bool active) {
    auto touches = [&](const std::vector<int>& indices) {
        for (int i : indices) {
            const float left = objects[i].x - 16.0f, top = objects[i].y - 16.0f;
            if (player.x + player.w > left && player.x < left + 32.0f &&
                player.y + player.h > top && player.y < top + 32.0f) return true;
        }
        return false;
    };
    return !touches(disable) && (active || touches(enable));
}
