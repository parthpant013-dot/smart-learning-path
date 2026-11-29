# Smart Learning Path Recommendation System

A Design and Analysis of Algorithms (DAA) project. A student picks a learning goal, marks the topics they already
know and enters the study time they have. The system returns a study plan that respects prerequisites, explains
each step, and still gives a valid (clearly labelled) plan when the time is too short.

The whole backend, including the HTTP server and all five algorithms, is written in **C**.

## 1. Problem statement
Learning a subject means studying topics in a sensible order: advanced topics need foundations, and time is limited.
Given a prerequisite graph of topics, a goal, the topics already known and a time budget, find an ordered plan that
(a) never schedules a topic before its prerequisites, (b) fits the budget, and (c) uses leftover time well.

## 2. Technologies
| Part | Technology |
|---|---|
| Algorithms, engine, HTTP server | C11 (gcc/clang, make) |
| HTTP | [Mongoose](https://github.com/cesanta/mongoose) 7.18 (vendored) |
| JSON | [cJSON](https://github.com/DaveGamble/cJSON) 1.7.18 (vendored) |
| Frontend | HTML, CSS, vanilla JavaScript |
| Graph drawing | [Cytoscape.js](https://js.cytoscape.org) 3.30.2 (vendored, works offline) |
| Data | `data/topics.json`, `data/goals.json` (no database) |

## 3. Architecture
```
browser (web/)  --HTTP/JSON-->  build/server (C)
                                  src/server/   main.c routes.c json_io.c   request handling, JSON
                                  src/engine/   graph.c recommend.c validate.c   data model, engine, validator
                                  src/algorithms/ bfs.c dfs.c toposort.c dijkstra.c knapsack.c
data/  topics.json goals.json      tests/   C unit tests, HTTP tests, start-up tests, frontend tests
```
The server is one process: request handlers call the algorithm functions directly. The frontend only displays what
the API returns; it computes no plans.

## 4. Algorithms and their roles
| Algorithm | Job in this project |
|---|---|
| **BFS** | Walks backwards from the goal to find every *required* topic (all unmet prerequisites), with distances. Also lists what a topic unlocks. |
| **DFS** | Rejects circular dependencies when data is loaded (reports the cycle). Computes each topic's depth (longest prerequisite chain), which the graph uses as its column. |
| **Topological sort** (Kahn) | Orders the chosen topics so each follows its prerequisites. Ties: highest value per hour first, then lowest index. |
| **Dijkstra** | Cheapest *chain* of topics to the goal using difficulty-weighted hours. It explains the cheapest route and is a lower bound on the effort of the required topics. It does **not** decide what is required: one chain never covers all prerequisites. |
| **0/1 knapsack (DP)** | Spends leftover time on optional extra topics (maximum total value). |

**Semantics of "known".** Marking a topic as known means you are treated as having mastered it *and its own
prerequisites*. BFS stops at known topics, so their prerequisites are not added to the plan.

**How a plan is built** (`src/engine/recommend.c`):
1. BFS finds the required topics. If the goal is already known the plan is empty (`already_known`).
2. If the budget covers them, the plan is **complete**: all required topics plus extras chosen by knapsack.
   Extras are optimal for the leftover time only if no extra depends on another extra. Otherwise extras are added in
   rounds and the plan says it is *not guaranteed optimal*.
3. If the budget is too small, the plan is **partial**: foundations first (lowest depth, then value per hour), adding
   only topics whose prerequisites are already in the plan. This is a best-effort heuristic, never presented as
   optimal or as reaching the goal; the missing required topics and the hours short are reported.
4. Topological sort orders the result. Before anything is returned, an independent validator re-checks it.

## 5. Build and run (Linux)
Needs `gcc` (or clang) and `make`. `curl` is needed only for the HTTP tests, Node.js only for the optional frontend tests.
```bash
# Arch:            sudo pacman -S --needed base-devel curl
# Debian/Ubuntu:   sudo apt install build-essential curl
make            # builds build/server and the helper tools
make run        # starts the server, then open http://127.0.0.1:8080
```
Options: `./build/server --port 8081 --host 127.0.0.1 --data data --web web`.
Run it from the project root (it also finds `data/` and `web/` next to `build/` when started from elsewhere).
`make explore GOAL=machine-learning HOURS=120 KNOWN="prog-basics calculus"` prints a plan in the terminal.

## 6. Tests
| Command | What it runs |
|---|---|
| `make test` | All C unit tests: loader, BFS/DFS/toposort, Dijkstra/knapsack, engine, JSON layer, and `test_audit` (random graphs checked against independent oracles). |
| `make api-test` | Starts the real server and calls every endpoint with curl, including invalid input and clean shutdown. |
| `make startup-test` | Busy port, bad arguments, missing/corrupt/cyclic data, restart, running from another directory. |
| `make sanitize` | Rebuilds all tests and the server with AddressSanitizer + UndefinedBehaviorSanitizer (leak detection included) and runs them and the HTTP tests. Separate build; the normal build is unchanged. |
| `make ui-test` | Optional frontend regression tests (jsdom; needs Node.js and npm, installs jsdom into `tests/ui`). Not needed to run the application. |

## 7. Using the application
- **Dashboard**: four goals with required topics, hours from scratch and optional extras; *Learning progress* (topics you marked as known); *Continue learning* for a saved plan.
- **Planner**: choose a goal, set hours (slider or number), mark known topics. The plan updates live. *Study time used* is hours planned out of your budget; *Goal coverage* is the share of required topics in the plan. *What changed* appears after you change an input. *Print plan* opens the print dialog (also saves as PDF).
- **Dependency graph**: the selected goal's prerequisite graph or the complete 58-topic graph. Select a topic (click or the Inspect menu) to highlight what it needs and what it unlocks. Topics outside the displayed graph are marked "outside view".
- **How it works**: the role of each algorithm and what is guaranteed.

Goal, hours and known topics are saved in the browser's localStorage (key `slp.plan.v1`); invalid or outdated saved data is ignored.

## 8. Dataset
`data/topics.json`: `{"topics":[{ "id", "name", "category", "hours", "value", "difficulty", "prereqs":[ids], "description" }]}`
- `id`: lowercase letters, digits, `-`; unique. `hours`: positive multiple of 0.5. `value`: integer 1-10. `difficulty`: integer 1-5.
- `prereqs`: ids of prerequisite topics (no self-reference, no duplicates, no cycles).

`data/goals.json`: `{"goals":[{ "id", "name", "description", "target_topic", "optional_topics":[ids] }]}`.
The loader validates everything and refuses to start on bad data. Limits: 128 topics, 12 prerequisites and 32 dependents
per topic, 16 goals, 24 optional topics per goal. Current data: 58 topics, 4 goals.

## 9. API overview
| Endpoint | Description |
|---|---|
| `GET /api/health` | Status and counts. |
| `GET /api/goals` | Goals with required topics/hours from scratch and optional topics. |
| `GET /api/topics` | All topics with prerequisites, unlocks and DFS level. |
| `GET /api/graph` | Nodes (with level), edges (prerequisite -> topic) and each goal's required topics. |
| `GET /api/topic/<id>` | One topic: transitive prerequisites/unlocks (BFS) and its role in each goal. |
| `POST /api/recommend` | Body `{"goal":"dsa","hours":40,"known":["prog-basics"]}`. Returns the plan: `status` (`complete`, `partial`, `already_known`), summary, guarantee, hours, items with explanations, `missing` topics. |

`hours` is a number from 0 to 100000, rounded down to the half hour. Errors are JSON: `{"error":{"code","message"}}`
with status 400 (bad input), 404, 405, 413 (body over 64 KB) or 500. `known` may repeat ids; unknown ids are rejected.

## 10. Known limitations
- Partial plans and plans whose extras depend on other extras are heuristic, not proven optimal (the plan says so).
- Precedence-constrained knapsack is NP-hard; this project does not attempt an exact solution for it.
- Topic hours and value scores are curated estimates, not measured data.
- Single user, no accounts: progress is stored only in the browser.
- The server is single-threaded and has no HTTPS or authentication; it listens on 127.0.0.1 by default and is meant for local use.
- If the goal topic is already known, no extras are suggested.
- Visual layout and responsiveness have been checked with DOM-level tests (jsdom), which cannot render; review them in a real browser.

## 11. Troubleshooting
| Problem | Fix |
|---|---|
| `C compiler 'cc' not found` | Install a compiler (see section 5). |
| `Cannot listen on ... Port N is probably used by another program` | Another program uses the port. Nothing was stopped. Use `./build/server --port 8081`. |
| `Cannot start: cannot open file 'data/topics.json'` | Run from the project root or pass `--data DIR --web DIR`. |
| `Warning: web/index.html not found` | The API works but the interface is not served; pass `--web DIR`. |
| Blank or old page after an update | Hard-refresh the browser (Ctrl+Shift+R). |
| `make api-test` fails to start | Ensure `curl` is installed and the port (default 18080) is free: `PORT=18090 make api-test`. |

Third-party licences: see `THIRD_PARTY.md`.
