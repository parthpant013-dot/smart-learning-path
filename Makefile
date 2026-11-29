CC      ?= gcc
ifeq ($(shell command -v $(CC) 2>/dev/null),)
$(error C compiler '$(CC)' not found. Install one: Arch: sudo pacman -S base-devel | Debian/Ubuntu: sudo apt install build-essential)
endif
CFLAGS  := -std=c11 -Wall -Wextra -O2 -Isrc/include -Isrc/server -Ivendor
LDLIBS  := -lm
BUILD   := build
CORE    := src/engine/graph.c src/algorithms/bfs.c src/algorithms/dfs.c \
           src/algorithms/toposort.c src/algorithms/dijkstra.c \
           src/algorithms/knapsack.c src/engine/recommend.c \
           src/engine/validate.c vendor/cJSON.c
HDRS    := $(wildcard src/include/*.h)

.PHONY: all test inspect explore run api-test startup-test sanitize ui-test clean
all: $(BUILD)/inspect $(BUILD)/explore $(BUILD)/server

SERVER_SRC := src/server/main.c src/server/routes.c src/server/json_io.c
SERVER_HDR := $(wildcard src/server/*.h)

$(BUILD):
	mkdir -p $(BUILD)

# Mongoose is large third-party code: compiled once, warnings silenced.
$(BUILD)/mongoose.o: vendor/mongoose.c vendor/mongoose.h | $(BUILD)
	$(CC) -O2 -w -Ivendor -c $< -o $@

$(BUILD)/server: $(SERVER_SRC) $(SERVER_HDR) $(CORE) $(HDRS) $(BUILD)/mongoose.o | $(BUILD)
	$(CC) $(CFLAGS) $(SERVER_SRC) $(CORE) $(BUILD)/mongoose.o -o $@ $(LDLIBS)

$(BUILD)/test_json: tests/test_json.c src/server/json_io.c $(SERVER_HDR) $(CORE) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) tests/test_json.c src/server/json_io.c $(CORE) -o $@ $(LDLIBS)

$(BUILD)/test_%: tests/test_%.c $(CORE) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $< $(CORE) -o $@ $(LDLIBS)

$(BUILD)/%: src/tools/%.c $(CORE) $(HDRS) | $(BUILD)
	$(CC) $(CFLAGS) $< $(CORE) -o $@ $(LDLIBS)

test: $(BUILD)/test_loader $(BUILD)/test_algorithms $(BUILD)/test_dijkstra_knapsack $(BUILD)/test_recommend $(BUILD)/test_json $(BUILD)/test_audit
	./$(BUILD)/test_loader
	./$(BUILD)/test_algorithms
	./$(BUILD)/test_dijkstra_knapsack
	./$(BUILD)/test_recommend
	./$(BUILD)/test_json
	./$(BUILD)/test_audit

inspect: $(BUILD)/inspect
	./$(BUILD)/inspect

# usage: make explore GOAL=machine-learning HOURS=120 KNOWN="prog-basics calculus"
explore: $(BUILD)/explore
	./$(BUILD)/explore $(GOAL) $(HOURS) $(KNOWN)

# start the web app:  make run   (then open http://127.0.0.1:8080)
run: $(BUILD)/server
	./$(BUILD)/server $(ARGS)

# end-to-end HTTP tests against a real running server (needs curl)
api-test: $(BUILD)/server
	sh tests/api_test.sh

# server start-up/shutdown behaviour: busy port, missing or corrupt data, restart (needs curl)
startup-test: $(BUILD)/server
	sh tests/startup_test.sh

# Separate AddressSanitizer + UndefinedBehaviorSanitizer build of every test and of the server
# (the normal build is not affected). Runs the unit tests and the HTTP tests under the sanitizers.
SAN_FLAGS := -std=c11 -g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined -Isrc/include -Isrc/server -Ivendor
$(BUILD)/san/mongoose.o: vendor/mongoose.c vendor/mongoose.h
	mkdir -p $(BUILD)/san
	$(CC) -g -O1 -w -fsanitize=address -Ivendor -c $< -o $@
$(BUILD)/san/server: $(SERVER_SRC) $(SERVER_HDR) $(CORE) $(HDRS) $(BUILD)/san/mongoose.o
	$(CC) $(SAN_FLAGS) $(SERVER_SRC) $(CORE) $(BUILD)/san/mongoose.o -o $@ $(LDLIBS)
sanitize: $(BUILD)/san/server
	@set -e; for t in loader algorithms dijkstra_knapsack recommend audit; do \
	  $(CC) $(SAN_FLAGS) tests/test_$$t.c $(CORE) -o $(BUILD)/san/test_$$t $(LDLIBS); \
	  ./$(BUILD)/san/test_$$t > $(BUILD)/san/$$t.log 2>&1 || { cat $(BUILD)/san/$$t.log; exit 1; }; \
	  echo "$$t (ASan+UBSan): $$(tail -1 $(BUILD)/san/$$t.log)"; done
	@set -e; $(CC) $(SAN_FLAGS) tests/test_json.c src/server/json_io.c $(CORE) -o $(BUILD)/san/test_json $(LDLIBS); \
	  ./$(BUILD)/san/test_json > $(BUILD)/san/json.log 2>&1 || { cat $(BUILD)/san/json.log; exit 1; }; \
	  echo "json (ASan+UBSan): $$(tail -1 $(BUILD)/san/json.log)"
	SERVER=./$(BUILD)/san/server sh tests/api_test.sh

clean:
	rm -rf $(BUILD)

# Optional, developer-only frontend regression tests (needs Node.js + npm; not used by the app itself)
ui-test: $(BUILD)/server
	cd tests/ui && npm install --silent && node ui.test.js
