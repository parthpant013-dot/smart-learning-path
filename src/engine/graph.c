/* graph.c - loads topics.json / goals.json into the Graph model with
 * strict validation. Cycle detection lives in algorithms/dfs.c */
#include "graph.h"
#include "algorithms.h"
#include "cJSON.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(char *err, size_t n, const char *fmt, ...) {
    if (!err || n == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

static char *read_file(const char *path, char *err, size_t en) {
    FILE *f = fopen(path, "rb");
    if (!f) { set_err(err, en, "cannot open file '%s'", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0 || sz > 4 * 1024 * 1024) {
        fclose(f);
        set_err(err, en, "file '%s' is empty-or-too-large", path);
        return NULL;
    }
    char *buf = malloc((size_t)sz + 1);
    if (!buf) { fclose(f); set_err(err, en, "out of memory"); return NULL; }
    size_t r = fread(buf, 1, (size_t)sz, f);
    buf[r] = '\0';
    fclose(f);
    return buf;
}

static cJSON *parse_file(const char *path, char *err, size_t en) {
    char *text = read_file(path, err, en);
    if (!text) return NULL;
    cJSON *root = cJSON_Parse(text);
    if (!root) {
        const char *ep = cJSON_GetErrorPtr();
        char snippet[24] = "";
        if (ep) snprintf(snippet, sizeof snippet, "%.20s", ep);
        set_err(err, en, "invalid JSON syntax in '%s' near \"%s\"", path, snippet);
    }
    free(text);
    return root;
}

static int valid_id(const char *s) {
    if (!*s) return 0;
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-'))
            return 0;
    return 1;
}

static int req_string(const cJSON *o, const char *key, char *dst, size_t cap,
                      int required, const char *ctx, char *err, size_t en) {
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!f && !required) { dst[0] = '\0'; return 0; }
    if (!cJSON_IsString(f) || !f->valuestring || (required && !f->valuestring[0])) {
        set_err(err, en, "%s: field '%s' must be a non-empty string", ctx, key);
        return -1;
    }
    if (strlen(f->valuestring) >= cap) {
        set_err(err, en, "%s: field '%s' is too long (max %zu chars)", ctx, key, cap - 1);
        return -1;
    }
    strcpy(dst, f->valuestring);
    return 0;
}

static int req_int(const cJSON *o, const char *key, int lo, int hi, int *out,
                   const char *ctx, char *err, size_t en) {
    const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, key);
    if (!cJSON_IsNumber(f) || f->valuedouble != floor(f->valuedouble) ||
        f->valuedouble < lo || f->valuedouble > hi) {
        set_err(err, en, "%s: field '%s' must be an integer between %d and %d", ctx, key, lo, hi);
        return -1;
    }
    *out = (int)f->valuedouble;
    return 0;
}

/* ---------- topics ---------- */

static int load_topics(Graph *g, const cJSON *root, char *err, size_t en) {
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "topics");
    if (!cJSON_IsArray(arr)) { set_err(err, en, "topics file: top-level 'topics' array is missing"); return -1; }
    int n = cJSON_GetArraySize(arr);
    if (n == 0)          { set_err(err, en, "topics file: contains no topics"); return -1; }
    if (n > MAX_TOPICS)  { set_err(err, en, "topics file: %d topics exceeds the limit of %d", n, MAX_TOPICS); return -1; }
    g->topics = calloc((size_t)n, sizeof(Topic));
    if (!g->topics) { set_err(err, en, "out of memory"); return -1; }

    /* pass 1: scalar fields */
    int i = 0;
    const cJSON *el;
    cJSON_ArrayForEach(el, arr) {
        Topic *t = &g->topics[i];
        char ctx[ID_LEN + 16];
        snprintf(ctx, sizeof ctx, "topic #%d", i + 1);
        if (!cJSON_IsObject(el)) { set_err(err, en, "%s: must be an object", ctx); return -1; }
        if (req_string(el, "id", t->id, ID_LEN, 1, ctx, err, en)) return -1;
        if (!valid_id(t->id)) {
            set_err(err, en, "%s: id '%s' may only contain a-z, 0-9 and '-'", ctx, t->id);
            return -1;
        }
        for (int j = 0; j < i; j++)
            if (strcmp(g->topics[j].id, t->id) == 0) {
                set_err(err, en, "duplicate topic id '%s'", t->id);
                return -1;
            }
        snprintf(ctx, sizeof ctx, "topic '%s'", t->id);
        if (req_string(el, "name", t->name, NAME_LEN, 1, ctx, err, en)) return -1;
        if (req_string(el, "category", t->category, CAT_LEN, 1, ctx, err, en)) return -1;
        if (req_string(el, "description", t->description, DESC_LEN, 0, ctx, err, en)) return -1;
        if (req_int(el, "value", 1, 10, &t->value, ctx, err, en)) return -1;
        if (req_int(el, "difficulty", 1, 5, &t->difficulty, ctx, err, en)) return -1;

        const cJSON *h = cJSON_GetObjectItemCaseSensitive(el, "hours");
        if (!cJSON_IsNumber(h) || h->valuedouble <= 0 || h->valuedouble > 200 ||
            fabs(h->valuedouble * 2 - round(h->valuedouble * 2)) > 1e-9) {
            set_err(err, en, "%s: 'hours' must be a positive multiple of 0.5 (max 200)", ctx);
            return -1;
        }
        t->hours_x2 = (int)lround(h->valuedouble * 2);
        i++;
        g->topic_count = i;
    }

    /* pass 2: prerequisites (all ids are now known) */
    i = 0;
    cJSON_ArrayForEach(el, arr) {
        Topic *t = &g->topics[i++];
        const cJSON *pr = cJSON_GetObjectItemCaseSensitive(el, "prereqs");
        if (!cJSON_IsArray(pr)) {
            set_err(err, en, "topic '%s': 'prereqs' must be an array (use [] for none)", t->id);
            return -1;
        }
        const cJSON *p;
        cJSON_ArrayForEach(p, pr) {
            if (!cJSON_IsString(p)) { set_err(err, en, "topic '%s': prerequisites must be strings", t->id); return -1; }
            int idx = graph_find_topic(g, p->valuestring);
            if (idx < 0) {
                set_err(err, en, "topic '%s': unknown prerequisite '%s'", t->id, p->valuestring);
                return -1;
            }
            if (idx == (int)(t - g->topics)) {
                set_err(err, en, "topic '%s' lists itself as a prerequisite", t->id);
                return -1;
            }
            for (int k = 0; k < t->prereq_count; k++)
                if (t->prereqs[k] == idx) {
                    set_err(err, en, "topic '%s': prerequisite '%s' listed twice", t->id, p->valuestring);
                    return -1;
                }
            if (t->prereq_count >= MAX_PREREQS) {
                set_err(err, en, "topic '%s': more than %d prerequisites", t->id, MAX_PREREQS);
                return -1;
            }
            t->prereqs[t->prereq_count++] = idx;
            Topic *d = &g->topics[idx];
            if (d->dependent_count >= MAX_DEPENDENTS) {
                set_err(err, en, "topic '%s' unlocks more than %d topics", d->id, MAX_DEPENDENTS);
                return -1;
            }
            d->dependents[d->dependent_count++] = (int)(t - g->topics);
        }
    }
    return 0;
}

/* ---------- goals ---------- */

static int load_goals(Graph *g, const cJSON *root, char *err, size_t en) {
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(root, "goals");
    if (!cJSON_IsArray(arr)) { set_err(err, en, "goals file: top-level 'goals' array is missing"); return -1; }
    int n = cJSON_GetArraySize(arr);
    if (n == 0 || n > MAX_GOALS) { set_err(err, en, "goals file: need between 1 and %d goals", MAX_GOALS); return -1; }

    int i = 0;
    const cJSON *el;
    cJSON_ArrayForEach(el, arr) {
        Goal *go = &g->goals[i];
        char ctx[ID_LEN + 16];
        snprintf(ctx, sizeof ctx, "goal #%d", i + 1);
        if (!cJSON_IsObject(el)) { set_err(err, en, "%s: must be an object", ctx); return -1; }
        if (req_string(el, "id", go->id, ID_LEN, 1, ctx, err, en)) return -1;
        for (int j = 0; j < i; j++)
            if (strcmp(g->goals[j].id, go->id) == 0) {
                set_err(err, en, "duplicate goal id '%s'", go->id);
                return -1;
            }
        snprintf(ctx, sizeof ctx, "goal '%s'", go->id);
        if (req_string(el, "name", go->name, NAME_LEN, 1, ctx, err, en)) return -1;
        if (req_string(el, "description", go->description, DESC_LEN, 0, ctx, err, en)) return -1;

        char tid[ID_LEN];
        if (req_string(el, "target_topic", tid, ID_LEN, 1, ctx, err, en)) return -1;
        go->target = graph_find_topic(g, tid);
        if (go->target < 0) { set_err(err, en, "%s: target_topic '%s' does not exist", ctx, tid); return -1; }

        const cJSON *opt = cJSON_GetObjectItemCaseSensitive(el, "optional_topics");
        if (!cJSON_IsArray(opt)) { set_err(err, en, "%s: 'optional_topics' must be an array", ctx); return -1; }
        const cJSON *o;
        cJSON_ArrayForEach(o, opt) {
            if (!cJSON_IsString(o)) { set_err(err, en, "%s: optional topics must be strings", ctx); return -1; }
            int idx = graph_find_topic(g, o->valuestring);
            if (idx < 0) { set_err(err, en, "%s: optional topic '%s' does not exist", ctx, o->valuestring); return -1; }
            for (int k = 0; k < go->optional_count; k++)
                if (go->optional[k] == idx) { set_err(err, en, "%s: optional topic '%s' listed twice", ctx, o->valuestring); return -1; }
            if (go->optional_count >= MAX_OPTIONAL) { set_err(err, en, "%s: too many optional topics (max %d)", ctx, MAX_OPTIONAL); return -1; }
            go->optional[go->optional_count++] = idx;
        }
        i++;
        g->goal_count = i;
    }
    return 0;
}

/* ---------- public API ---------- */

int graph_load(const char *topics_path, const char *goals_path,
               Graph *g, char *err, size_t en) {
    memset(g, 0, sizeof *g);
    if (err && en) err[0] = '\0';

    cJSON *troot = parse_file(topics_path, err, en);
    if (!troot) return -1;
    int rc = load_topics(g, troot, err, en);
    cJSON_Delete(troot);
    if (rc) { graph_free(g); return -1; }

    int cyc[MAX_TOPICS + 1], clen;
    if (dfs_detect_cycle(g, cyc, MAX_TOPICS + 1, &clen)) {
        char path[400] = "";
        for (int i = 0; i < clen; i++) {
            size_t used = strlen(path);
            snprintf(path + used, sizeof path - used, "%s%s", i ? " requires " : "", g->topics[cyc[i]].id);
        }
        set_err(err, en, "circular dependency detected: %s", path);
        graph_free(g);
        return -1;
    }

    cJSON *groot = parse_file(goals_path, err, en);
    if (!groot) { graph_free(g); return -1; }
    rc = load_goals(g, groot, err, en);
    cJSON_Delete(groot);
    if (rc) { graph_free(g); return -1; }
    return 0;
}

void graph_free(Graph *g) {
    free(g->topics);
    memset(g, 0, sizeof *g);
}

int graph_find_topic(const Graph *g, const char *id) {
    for (int i = 0; i < g->topic_count; i++)
        if (strcmp(g->topics[i].id, id) == 0) return i;
    return -1;
}

int graph_find_goal(const Graph *g, const char *id) {
    for (int i = 0; i < g->goal_count; i++)
        if (strcmp(g->goals[i].id, id) == 0) return i;
    return -1;
}

int graph_create(Graph *g, int n) {
    memset(g, 0, sizeof *g);
    if (n < 1 || n > MAX_TOPICS) return -1;
    g->topics = calloc((size_t)n, sizeof(Topic));
    if (!g->topics) return -1;
    g->topic_count = n;
    for (int i = 0; i < n; i++) {
        Topic *t = &g->topics[i];
        snprintf(t->id, ID_LEN, "t%d", i);
        snprintf(t->name, NAME_LEN, "Topic %d", i);
        strcpy(t->category, "Test");
        t->hours_x2 = 2; t->value = 5; t->difficulty = 1;
    }
    return 0;
}

int graph_add_edge(Graph *g, int prereq, int dependent) {
    if (!g->topics || prereq < 0 || dependent < 0 ||
        prereq >= g->topic_count || dependent >= g->topic_count) return -1;
    Topic *d = &g->topics[dependent], *p = &g->topics[prereq];
    if (d->prereq_count >= MAX_PREREQS || p->dependent_count >= MAX_DEPENDENTS) return -1;
    d->prereqs[d->prereq_count++] = prereq;
    p->dependents[p->dependent_count++] = dependent;
    return 0;
}

void graph_effort_costs(const Graph *g, double *cost) {
    for (int i = 0; i < g->topic_count; i++)
        cost[i] = (g->topics[i].hours_x2 / 2.0) * (1.0 + 0.15 * (g->topics[i].difficulty - 1));
}
