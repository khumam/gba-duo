#include "ra_control.h"
#include "rc_client_internal.h"
#include <stdio.h>

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) {                                                                                       \
            fprintf(stderr, "Failed: %s\n", #expr);                                                          \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (0)

int main(void) {
    // An offline game exercises the bundled runtime without account or API requests.
    rc_client_t *client = rc_client_create(NULL, NULL);
    CHECK(client);
    rc_client_game_info_t game = {0};
    game.public_.hash = "0123456789abcdef0123456789abcdef";
    game.public_.id = 1;
    rc_client_find_game_hash(client, game.public_.hash)->game_id = game.public_.id;
    rc_runtime_init(&game.runtime);
    client->game = &game;
    CHECK(rc_client_get_hardcore_enabled(client));
    CHECK(ra_pause_gate(client, true, false));
    CHECK(ra_pause_gate(client, true, true));
    CHECK(!ra_pause_gate(client, false, true));
    for (int i = 1; i <= 20; i++) {
        rc_client_do_frame(client);
        CHECK(ra_pause_gate(client, true, false) == (i == 20));
    }
    rc_client_do_frame(client);
    CHECK(!ra_pause_gate(client, true, false));
    rc_client_set_hardcore_enabled(client, 0);
    CHECK(ra_pause_gate(client, true, false));
    game.waiting_for_reset = 1;
    ra_reset_progress(client);
    CHECK(!game.waiting_for_reset);
    client->game = NULL;
    rc_runtime_destroy(&game.runtime);
    rc_client_destroy(client);
    return 0;
}
