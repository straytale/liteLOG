CC ?= cc
CFLAGS ?= -Wall -Wextra -std=c11 -O2
BUILD_DIR := build

all: $(BUILD_DIR)/example

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/example: example.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ example.c

$(BUILD_DIR)/test_api: tests/test_api.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLOG_FILE_NAME='"test_recovery/log.bin"' -DMAX_LOG_ENTRIES=2U -o $@ tests/test_api.c

$(BUILD_DIR)/test_multi_tu: tests/test_multi_tu_main.c tests/test_multi_tu_helper.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -o $@ tests/test_multi_tu_main.c tests/test_multi_tu_helper.c

test: $(BUILD_DIR)/example $(BUILD_DIR)/test_api $(BUILD_DIR)/test_multi_tu
	./$(BUILD_DIR)/example
	python3 parser.py -f log.bin --header litelog.h
	python3 tests/check_roundtrip.py log.json
	./$(BUILD_DIR)/test_api
	./$(BUILD_DIR)/test_multi_tu

clean:
	rm -rf $(BUILD_DIR) log.bin log.json test_recovery

.PHONY: all test clean
