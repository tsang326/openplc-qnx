// SPDX-License-Identifier: GPL-3.0-only
// Print the valid priority range of each scheduling policy.
#include <sched.h>
#include <stdio.h>

int main(void)
{
    printf("SCHED_OTHER %d..%d\n", sched_get_priority_min(SCHED_OTHER), sched_get_priority_max(SCHED_OTHER));
    printf("SCHED_FIFO  %d..%d\n", sched_get_priority_min(SCHED_FIFO), sched_get_priority_max(SCHED_FIFO));
    printf("SCHED_RR    %d..%d\n", sched_get_priority_min(SCHED_RR), sched_get_priority_max(SCHED_RR));
    return 0;
}
