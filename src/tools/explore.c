/* explore.c - command-line front end of the recommendation engine.
 * Usage: ./build/explore <goal-id> <hours> [known-topic-id ...]                */
#include "recommend.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    Graph g;
    char err[300];
    if (graph_load("data/topics.json", "data/goals.json", &g, err, sizeof err)) {
        fprintf(stderr, "LOAD FAILED: %s\n", err);
        return 1;
    }
    if (argc < 3) {
        fprintf(stderr, "usage: %s <goal-id> <hours> [known-topic-id ...]\ngoals:", argv[0]);
        for (int i = 0; i < g.goal_count; i++) fprintf(stderr, " %s", g.goals[i].id);
        fprintf(stderr, "\n");
        graph_free(&g);
        return 1;
    }
    int gi = graph_find_goal(&g, argv[1]);
    char *end;
    double hours = strtod(argv[2], &end);
    if (gi < 0) { fprintf(stderr, "unknown goal '%s'\n", argv[1]); graph_free(&g); return 1; }
    if (*end || hours < 0 || hours > 50000) { fprintf(stderr, "hours must be a number between 0 and 50000\n"); graph_free(&g); return 1; }
    bool known[MAX_TOPICS] = { false };
    for (int i = 3; i < argc; i++) {
        int t = graph_find_topic(&g, argv[i]);
        if (t < 0) { fprintf(stderr, "unknown topic '%s'\n", argv[i]); graph_free(&g); return 1; }
        known[t] = true;
    }

    static Plan p;
    if (recommend(&g, gi, known, (int)(hours * 2), &p, err, sizeof err)) {
        fprintf(stderr, "ERROR: %s\n", err);
        graph_free(&g);
        return 1;
    }
    printf("Goal: %s | budget %.1f h | %s\n%s\n", g.goals[gi].name, hours,
           p.status == PLAN_COMPLETE ? "COMPLETE PLAN" : p.status == PLAN_PARTIAL ? "PARTIAL PLAN" : "ALREADY KNOWN", p.note);
    if (p.chain_len) {
        printf("Cheapest chain (%.1f effort-h, lower bound): ", p.chain_effort);
        for (int i = 0; i < p.chain_len; i++) printf("%s%s", i ? " -> " : "", g.topics[p.chain[i]].id);
        printf("\n");
    }
    if (p.item_count) {
        printf("\n %-3s %-32s %6s  %-8s %s\n", "#", "TOPIC", "HOURS", "TYPE", "REQUIRES");
        for (int i = 0; i < p.item_count; i++) {
            const Topic *t = &g.topics[p.items[i].topic];
            printf(" %-3d %-32s %6.1f  %-8s ", i + 1, t->name, t->hours_x2 / 2.0, p.items[i].role == ROLE_REQUIRED ? "required" : "extra");
            for (int k = 0; k < t->prereq_count; k++) printf("%s%s", k ? ", " : "", g.topics[t->prereqs[k]].id);
            printf("\n");
        }
        printf("\nTotal %.1f h of %.1f h, value %d.", p.used_x2 / 2.0, hours, p.total_value);
        if (p.status == PLAN_PARTIAL)
            printf(" Covers %.1f of %.1f required hours.", p.covered_x2 / 2.0, p.required_x2 / 2.0);
        printf("\n");
    }
    graph_free(&g);
    return 0;
}
