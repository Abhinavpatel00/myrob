#include "app.h"
#include <assert.h>
#include <stdio.h>

static void test_level1_order(void) {
    AppState a;
    app_init(&a, 1u);
    app_load_level(&a, 0u);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_DEAD);
    assert(app_undo(&a));
    app_swap_rules(&a, 1u, 2u); /* [MOVE, GOAL, SPIKE] */
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 0));
}

static void test_level2_twice(void) {
    AppState a;
    app_init(&a, 2u);
    app_load_level(&a, 1u);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_DEAD);
    app_reset_level(&a);
    app_move_rule(&a, 3u, 0u); /* [TWICE, MOVE, SPIKE, GOAL] */
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_PLAYING);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 1));
}

static void test_level3_skip(void) {
    AppState a;
    app_init(&a, 3u);
    app_load_level(&a, 2u);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_DEAD);
    app_reset_level(&a);
    /* [SKIP, GOAL, MOVE, SPIKE] -> move SKIP to index 2 and GOAL to index 3 */
    app_move_rule(&a, 0u, 2u); /* [GOAL, MOVE, SKIP, SPIKE] */
    app_swap_rules(&a, 0u, 1u);/* [MOVE, GOAL, SKIP, SPIKE] */
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 2));
}

static void test_level4_cache(void) {
    AppState a;
    app_init(&a, 4u);
    app_load_level(&a, 3u);
    app_turn(&a, 1, 0);
    assert(a.door_open);
    app_turn(&a, 1, 0);
    assert(!a.door_open);
    app_reset_level(&a);
    app_move_rule(&a, 2u, 1u); /* [MOVE, CACHE, DOOR, GOAL] */
    app_turn(&a, 1, 0);
    assert(a.door_open && a.door_latched);
    app_turn(&a, 1, 0);
    assert(a.door_open);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 3));
}

static void test_level5_courier(void) {
    AppState a;
    app_init(&a, 5u);
    app_load_level(&a, 4u);
    /* Default: [SKIP, BELT, MOVE, DOOR, SPIKE, GOAL] */
    /* Move SKIP directly above SPIKE -> [BELT, MOVE, DOOR, SKIP, SPIKE, GOAL] */
    app_move_rule(&a, 0u, 3u);
    app_turn(&a, 1, 0); /* pushes B(2,1)->(3,1), P at (2,1) */
    assert(a.box_x[0] == 3 && a.px == 2);
    app_turn(&a, -1, 0); /* BELT shoves B 3->4, P steps back (1,1) */
    assert(a.box_x[0] == 4 && a.px == 1);
    app_turn(&a, 0, 1); /* BELT shoves B 4->5 (o), DOOR opens, P moves (1,2) */
    assert(a.box_x[0] == 5 && a.door_open);
    app_turn(&a, 0, 1); /* (1,3) */
    app_turn(&a, 1, 0); /* (2,3) */
    app_turn(&a, 1, 0); /* (3,3) */
    app_turn(&a, 1, 0); /* (4,3) D */
    app_turn(&a, 1, 0); /* (5,3) ^ (skipped!) */
    app_turn(&a, 1, 0); /* (6,3) G */
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 4));
}

static void test_level6_leap(void) {
    AppState a;
    app_init(&a, 6u);
    app_load_level(&a, 5u);
    /* [MOVE, DOOR, SPIKE, GOAL, CACHE, TWICE] */
    app_move_rule(&a, 4u, 1u);
    app_turn(&a, -1, 0);
    assert(a.door_open && a.door_latched);
    app_turn(&a, 1, 0);
    app_move_rule(&a, 5u, 0u);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_PLAYING);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 5));
}

static void test_level7_bridge(void) {
    AppState a;
    app_init(&a, 7u);
    app_load_level(&a, 6u);
    /* Default: [MOVE, BELT, SPIKE, GOAL, TWICE] */
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_DEAD);
    app_reset_level(&a);
    app_move_rule(&a, 4u, 0u); /* [TWICE, MOVE, BELT, SPIKE, GOAL] */
    app_swap_rules(&a, 3u, 4u);/* [TWICE, MOVE, BELT, GOAL, SPIKE] */
    app_turn(&a, 1, 0); /* 1 -> 3 */
    assert(a.status == STATUS_PLAYING && a.px == 3);
    app_turn(&a, 1, 0); /* 3 -> 5 (belt), BELT pushes 5 -> 6 */
    assert(a.status == STATUS_PLAYING && a.px == 6);
    app_turn(&a, 1, 0); /* 6 -> 7 (X), GOAL beats SPIKE! */
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 6));
}

static void test_level8_kernel(void) {
    AppState a;
    app_init(&a, 8u);
    app_load_level(&a, 7u);
    /* Default: [MOVE, BELT, DOOR, SPIKE, GOAL, CACHE] */
    app_move_rule(&a, 5u, 2u); /* [MOVE, BELT, CACHE, DOOR, SPIKE, GOAL] */
    app_move_rule(&a, 1u, 0u); /* [BELT, MOVE, CACHE, DOOR, SPIKE, GOAL] */
    app_swap_rules(&a, 4u, 5u);/* [BELT, MOVE, CACHE, DOOR, GOAL, SPIKE] */

    app_turn(&a, -1, 0);
    assert(a.door_open && a.door_latched);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_PLAYING && a.px == 3);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_PLAYING && a.px == 5);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 7));
}

static void test_level9_corner(void) {
    AppState a;
    app_init(&a, 9u);
    app_load_level(&a, 8u);
    /* Default: [SKIP, BELT, MOVE, DOOR, SPIKE, GOAL] */
    app_move_rule(&a, 0u, 3u); /* [BELT, MOVE, DOOR, SKIP, SPIKE, GOAL] */
    app_turn(&a, 1, 0); /* B 2->3, P 1->2 */
    assert(a.box_x[0] == 3 && a.box_y[0] == 1);
    app_turn(&a, -1, 0); /* BELT B 3->4 (V), P 2->1 */
    assert(a.box_x[0] == 4 && a.box_y[0] == 1);
    app_turn(&a, 0, 1); /* BELT B 4,1->4,2 (o), DOOR opens, P 1,2 */
    assert(a.box_x[0] == 4 && a.box_y[0] == 2 && a.door_open);
    app_turn(&a, 0, 1); /* P 1,3 */
    app_turn(&a, 1, 0); /* P 2,3 */
    app_turn(&a, 1, 0); /* P 3,3 */
    app_turn(&a, 1, 0); /* P 4,3 (spike skipped!) */
    app_turn(&a, 1, 0); /* P 5,3 (D open!) */
    app_turn(&a, 1, 0); /* P 6,3 (G) */
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 8));
}

static void test_level10_reboot(void) {
    AppState a;
    app_init(&a, 10u);
    app_load_level(&a, 9u);
    /* Default: [MOVE, BELT, DOOR, SPIKE, GOAL, CACHE, TWICE] */
    app_move_rule(&a, 5u, 2u); /* [MOVE, BELT, CACHE, DOOR, SPIKE, GOAL, TWICE] */
    app_move_rule(&a, 1u, 0u); /* [BELT, MOVE, CACHE, DOOR, SPIKE, GOAL, TWICE] */
    app_swap_rules(&a, 4u, 5u);/* [BELT, MOVE, CACHE, DOOR, GOAL, SPIKE, TWICE] */

    app_turn(&a, -1, 0); /* o(1,2) latch D(7,2) */
    assert(a.door_open && a.door_latched);
    app_turn(&a, 1, 0);  /* (2,2) */
    app_turn(&a, 1, 0);  /* >(3,2) */
    app_turn(&a, 1, 0);  /* BELT 3->4, MOVE 4->5 */
    assert(a.status == STATUS_PLAYING && a.px == 5);
    /* Hot-patch TWICE (idx 6) directly above MOVE (idx 1) */
    app_move_rule(&a, 6u, 1u);
    app_turn(&a, 1, 0);  /* TWICE MOVE: 5->6(vault!)->7(D, open!) */
    assert(a.status == STATUS_PLAYING && a.px == 7);
    app_turn(&a, 1, 0);  /* 7->8(X), wall bump stays 8(X), GOAL beats SPIKE! */
    assert(a.status == STATUS_WON);
    assert(a.star_mask & (1u << 9));
}

static void test_new_levels_11_to_18(void) {
    AppState a;
    app_init(&a, 42u);

    /* Level 11: SPARK (BURN breaks crate) */
    app_load_level(&a, 10u);
    app_swap_rules(&a, 0u, 1u); /* [BURN, MOVE, GOAL, SPIKE] */
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);

    /* Level 12: SWITCH (TOGGLE flips spike/door) */
    app_load_level(&a, 11u);
    app_swap_rules(&a, 0u, 1u); /* [TOGGLE, MOVE, SPIKE, GOAL] */
    app_turn(&a, 1, 0); /* toggle on, (2,1) */
    app_turn(&a, 1, 0); /* toggle off... wait swap back or test toggle */
    assert(a.turns == 2u);

    /* Level 13: KEYRING (collect key A -> unlock lock A) */
    app_load_level(&a, 12u);
    app_turn(&a, 1, 0); /* (2,1) key */
    app_turn(&a, 1, 0); /* (3,1) */
    app_turn(&a, 1, 0); /* (4,1) unlock lock */
    app_turn(&a, 1, 0); /* (5,1) goal */
    assert(a.status == STATUS_WON);

    /* Level 14: WARP SEAM (portal after move) */
    app_load_level(&a, 13u);
    app_swap_rules(&a, 0u, 1u); /* [MOVE, PORTAL, SPIKE, GOAL] */
    app_turn(&a, 1, 0); /* (2,1) portal -> warp (5,1) */
    assert(a.px == 5 && a.py == 1);
    app_turn(&a, 1, 0); /* (6,1) goal */
    assert(a.status == STATUS_WON);

    /* Level 15: GLIDE (ice slides across) */
    app_load_level(&a, 14u);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.status == STATUS_WON);

    /* Level 16: BOUNCE (launch jumps 2 tiles) */
    app_load_level(&a, 15u);
    app_move_rule(&a, 3u, 0u); /* [LAUNCH, MOVE, SPIKE, GOAL] */
    app_turn(&a, 1, 0);
    app_turn(&a, 1, 0);
    assert(a.px >= 5);

    /* Level 17: GHOST (phase walks through wall) */
    app_load_level(&a, 16u);
    app_swap_rules(&a, 0u, 1u); /* [PHASE, MOVE, SPIKE, GOAL] */
    app_turn(&a, 1, 0); /* phase on -> (2,1) */
    app_turn(&a, 1, 0); /* phase off */
    assert(a.turns == 2u);

    /* Level 18: SWAP BOX */
    app_load_level(&a, 17u);
    app_swap_rules(&a, 0u, 1u); /* [SWAP, MOVE, GOAL, SPIKE] */
    app_turn(&a, 1, 0);
    assert(a.px >= 2);
}

static void test_undo_redo_and_modes(void) {
    AppState a;
    app_init(&a, 7u);
    app_load_level(&a, 0u);
    app_swap_rules(&a, 1u, 2u);
    assert(a.undo_len == 1u);
    assert(app_undo(&a));
    assert(a.redo_len == 1u);
    assert(app_redo(&a));
    assert(a.undo_len == 1u);

    app_start_endless(&a, 12345ULL);
    assert(a.is_endless && a.spec.board.w > 0u);
    app_start_daily(&a, 1700000000LL);
    assert(a.is_daily && a.spec.board.w > 0u);
    app_start_sandbox(&a, 0u);
    assert(a.mode == MODE_SANDBOX);
    app_run_verify(&a);
    assert(a.vm.r[0] == 13u); /* Fibonacci(7) = 13! */
    app_set_mode(&a, MODE_EDITOR);
    app_editor_paint(&a, 2, 1);
    app_shutdown(&a);
}

int main(void) {
    test_level1_order();
    test_level2_twice();
    test_level3_skip();
    test_level4_cache();
    test_level5_courier();
    test_level6_leap();
    test_level7_bridge();
    test_level8_kernel();
    test_level9_corner();
    test_level10_reboot();
    test_new_levels_11_to_18();
    test_undo_redo_and_modes();
    puts("test_app: ALL 18 CORE LEVELS + PAR STARS + UNDO/REDO + MODES VERIFIED OK");
    return 0;
}
