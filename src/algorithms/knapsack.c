/* knapsack.c - exact 0/1 knapsack by dynamic programming. */
#include "algorithms.h"
#include <stdlib.h>

int knapsack_01(int n, const int *weight, const int *value, int capacity,
                bool *chosen, int *total_value, int *total_weight) {
    if (n < 0 || capacity < 0 || capacity > KNAPSACK_MAX_CAPACITY) return -1;
    if (n > 0 && (!weight || !value || !chosen)) return -1;
    for (int i = 0; i < n; i++)
        if (weight[i] <= 0 || value[i] < 0) return -1;

    size_t W = (size_t)capacity + 1;
    int *dp = calloc(((size_t)n + 1) * W, sizeof *dp);   /* dp[i][w]: best value using first i items, capacity w */
    if (!dp) return -1;

    for (int i = 1; i <= n; i++) {
        int wi = weight[i - 1], vi = value[i - 1];
        for (int w = 0; w <= capacity; w++) {
            int best = dp[(size_t)(i - 1) * W + w];
            if (w >= wi) {
                int take = dp[(size_t)(i - 1) * W + (w - wi)] + vi;
                if (take > best) best = take;
            }
            dp[(size_t)i * W + w] = best;
        }
    }

    /* walk back through the table to recover which items were taken */
    int w = capacity, tw = 0;
    for (int i = n; i >= 1; i--) {
        if (dp[(size_t)i * W + w] != dp[(size_t)(i - 1) * W + w]) {
            chosen[i - 1] = true;
            w -= weight[i - 1];
            tw += weight[i - 1];
        } else {
            chosen[i - 1] = false;
        }
    }
    if (total_value)  *total_value  = dp[(size_t)n * W + capacity];
    if (total_weight) *total_weight = tw;
    free(dp);
    return 0;
}
