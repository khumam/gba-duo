#pragma once
#include <stdbool.h>
#include <rc_client.h>

// Querying rcheevos also starts the next pause cooldown. Only query until accepted.
static inline bool ra_pause_gate(rc_client_t *client, bool requested, bool holding) {
    return requested &&
           (holding || !client || !rc_client_get_game_info(client) || rc_client_can_pause(client, NULL));
}
static inline void ra_reset_progress(rc_client_t *client) {
    if (client && rc_client_get_game_info(client)) rc_client_reset(client);
}
