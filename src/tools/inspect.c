/* inspect.c - prints the loaded dataset so you can see the loader works. */
#include "graph.h"
#include <stdio.h>

int main(int argc, char **argv) {
    const char *tp = argc > 1 ? argv[1] : "data/topics.json";
    const char *gp = argc > 2 ? argv[2] : "data/goals.json";
    Graph g;
    char err[256];
    if (graph_load(tp, gp, &g, err, sizeof err)) {
        fprintf(stderr, "LOAD FAILED: %s\n", err);
        return 1;
    }
    printf("Loaded %d topics and %d goals\n\n", g.topic_count, g.goal_count);
    for (int i = 0; i < g.goal_count; i++)
        printf("GOAL %-24s -> %-28s (%d optional topics)\n", g.goals[i].name,
               g.topics[g.goals[i].target].name, g.goals[i].optional_count);
    printf("\n%-22s %-6s %5s %3s  %s\n", "TOPIC", "CAT", "HOURS", "VAL", "PREREQUISITES");
    for (int i = 0; i < g.topic_count; i++) {
        const Topic *t = &g.topics[i];
        printf("%-22s %-6s %5.1f %3d  ", t->id, t->category, t->hours_x2 / 2.0, t->value);
        for (int k = 0; k < t->prereq_count; k++)
            printf("%s%s", k ? ", " : "", g.topics[t->prereqs[k]].id);
        printf("\n");
    }
    graph_free(&g);
    return 0;
}
