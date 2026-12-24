/* Deterministic regression for EOF-only completions queued behind an answer
 * budget. This exercises the actual runtime without a live kernel ring.
 * From the repository root, after scripts/build-runtime.sh:
 * gcc -O2 -ffunction-sections -fdata-sections -no-pie -Wl,--gc-sections \
 *   -Wl,--allow-multiple-definition -I src/hphpc/runtime tests/manual/uring_queued_eof.c \
 *   -Wl,--start-group build/runtime-lib/libhphp_std.a \
 *   build/runtime-lib/libhphp_rt_st.a -Wl,--end-group -lm -lpthread -ldl \
 *   -o build/uring_queued_eof && build/uring_queued_eof
 */
#define _GNU_SOURCE 1
#include "hphp_uring.c"
#include <stdio.h>

int main(void) {
    struct hp_urfds states[2] = {0};
    struct hp_ur_answer_ent entries[2] = {{1, 1, 0}};
    hp_ur_cur = &hp_ur_rings[0];
    hp_ur_direct = 0;
    hp_ur_fds = states;
    hp_ur_fdscap = 2;
    states[1].epoch = 1;
    states[1].ranswerq = 1;
    states[1].reof = 1;
    hp_ur_answerq = entries;
    hp_ur_answerq_cap = 2;
    hp_ur_answerq_head = 0;
    hp_ur_answerq_tail = 1;

    hp_ur_answerq_skip_dead_head();
    if (!states[1].ranswerq || hp_ur_answerq_len() != 1) {
        fputs("EOF completion was discarded during answer queue cleanup\n", stderr);
        return 1;
    }

    hp_ur_slo_salvage = 0;
    hp_ur_answer_budget = 1;
    int64_t ready[8] = {0};
    hp_iarr_t iarr = {.v = ready, .cap = 8, .leased = true, .len = 0};
    HpFdList list = {.ints = &iarr};
    unsigned dispatched = hp_ur_dispatch_answerq(&list, false, false);
    if (dispatched != 1 || iarr.len != 1 || ready[0] != 1) {
        fputs("EOF completion did not reach the application\n", stderr);
        return 1;
    }
    puts("queued EOF reaches the application");
    return 0;
}
