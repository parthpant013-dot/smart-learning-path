/* routes.c - maps URLs to handlers. Algorithms are called directly (same process). */
#include "routes.h"
#include "json_io.h"
#include <stdlib.h>
#include <string.h>

#define JSON_HDRS "Content-Type: application/json\r\nCache-Control: no-store\r\n"
#define MAX_BODY  65536

static void send_json(struct mg_connection *c, int code, char *body, const char *extra) {
    if (!body) { mg_http_reply(c, 500, JSON_HDRS, "{\"error\":{\"code\":\"out_of_memory\",\"message\":\"Server ran out of memory.\"}}"); return; }
    char hdrs[160];
    snprintf(hdrs, sizeof hdrs, "%s%s", JSON_HDRS, extra ? extra : "");
    mg_http_reply(c, code, hdrs, "%s", body);
    free(body);
}

static void send_error(struct mg_connection *c, int code, const char *ecode, const char *msg, const char *extra) {
    send_json(c, code, json_error(ecode, msg), extra);
}

static int is_method(const struct mg_http_message *hm, const char *m) { return mg_strcmp(hm->method, mg_str(m)) == 0; }
static int is_uri(const struct mg_http_message *hm, const char *u)    { return mg_strcmp(hm->uri, mg_str(u)) == 0; }

/* GET-only JSON endpoint helper: returns 1 if the request was a GET (caller proceeds) */
static int need_get(struct mg_connection *c, const struct mg_http_message *hm) {
    if (is_method(hm, "GET")) return 1;
    send_error(c, 405, "method_not_allowed", "This endpoint only accepts GET.", "Allow: GET\r\n");
    return 0;
}

static void handle_api(struct mg_connection *c, struct mg_http_message *hm, const Graph *g) {
    if (hm->body.len > MAX_BODY) { send_error(c, 413, "payload_too_large", "The request body is too large.", NULL); return; }

    if (is_uri(hm, "/api/health")) { if (need_get(c, hm)) send_json(c, 200, json_health(g), NULL); return; }
    if (is_uri(hm, "/api/goals"))  { if (need_get(c, hm)) send_json(c, 200, json_goals(g), NULL);  return; }
    if (is_uri(hm, "/api/topics")) { if (need_get(c, hm)) send_json(c, 200, json_topics(g), NULL); return; }
    if (is_uri(hm, "/api/graph"))  { if (need_get(c, hm)) send_json(c, 200, json_graph(g), NULL);  return; }

    static const char prefix[] = "/api/topic/";
    if (hm->uri.len > sizeof prefix - 1 && strncmp(hm->uri.buf, prefix, sizeof prefix - 1) == 0) {
        if (!need_get(c, hm)) return;
        char id[ID_LEN];
        size_t n = hm->uri.len - (sizeof prefix - 1);
        int t = -1;
        if (n < sizeof id) {
            memcpy(id, hm->uri.buf + sizeof prefix - 1, n);
            id[n] = '\0';
            t = graph_find_topic(g, id);
        }
        if (t < 0) { send_error(c, 404, "topic_not_found", "No topic with that id exists.", NULL); return; }
        send_json(c, 200, json_topic_detail(g, t), NULL);
        return;
    }

    if (is_uri(hm, "/api/recommend")) {
        if (!is_method(hm, "POST")) { send_error(c, 405, "method_not_allowed", "Use POST with a JSON body.", "Allow: POST\r\n"); return; }
        bool known[MAX_TOPICS];
        int goal = -1, budget_x2 = 0;
        char err[300];
        if (parse_recommend_request(g, hm->body.buf, hm->body.len, &goal, &budget_x2, known, err, sizeof err)) {
            send_error(c, 400, "bad_request", err, NULL);
            return;
        }
        static Plan plan;   /* large; the server is single-threaded */
        int rc = recommend(g, goal, known, budget_x2, &plan, err, sizeof err);
        if (rc == -1) { send_error(c, 400, "bad_request", err, NULL); return; }
        if (rc != 0)  { send_error(c, 500, "engine_error", err, NULL); return; }
        send_json(c, 200, json_plan(g, &plan, known), NULL);
        return;
    }

    send_error(c, 404, "not_found", "Unknown API endpoint.", NULL);
}

void routes_handle(struct mg_connection *c, struct mg_http_message *hm, const AppCtx *app) {
    if (hm->uri.len >= 4 && strncmp(hm->uri.buf, "/api", 4) == 0 && (hm->uri.len == 4 || hm->uri.buf[4] == '/')) {
        handle_api(c, hm, &app->graph);
        return;
    }
    if (!is_method(hm, "GET") && !is_method(hm, "HEAD")) {
        mg_http_reply(c, 405, "Allow: GET, HEAD\r\n", "Method not allowed\n");
        return;
    }
    struct mg_http_serve_opts opts;
    memset(&opts, 0, sizeof opts);
    opts.root_dir = app->web_dir;
    opts.extra_headers = "Cache-Control: no-cache\r\n";
    mg_http_serve_dir(c, hm, &opts);
}
