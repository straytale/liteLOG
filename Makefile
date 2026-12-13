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

$(BUILD_DIR)/test_format: tests/test_format.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLOG_FILE_NAME='"test_v2.bin"' -o $@ tests/test_format.c

$(BUILD_DIR)/test_static: tests/test_static.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLITELOG_STATIC_BUFFER -DLITELOG_STATIC_POOL_SIZE=256U -DLOG_FILE_NAME='"test_static.bin"' -o $@ tests/test_static.c

$(BUILD_DIR)/test_static_small: tests/test_static_small.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLITELOG_STATIC_BUFFER -DLITELOG_STATIC_POOL_SIZE=32U -DLOG_FILE_NAME='"test_static_small.bin"' -o $@ tests/test_static_small.c

$(BUILD_DIR)/test_static_nm.o: tests/test_static.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLITELOG_STATIC_BUFFER -DLITELOG_STATIC_POOL_SIZE=256U -DLOG_FILE_NAME='"test_static.bin"' -c tests/test_static.c -o $@

$(BUILD_DIR)/test_v1_writer: tests/test_v1_writer.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLITELOG_FORMAT_V1 -DLOG_FILE_NAME='"test_v1.bin"' -o $@ tests/test_v1_writer.c

$(BUILD_DIR)/test_append_guard: tests/test_append_guard.c litelog.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -I. -DLOG_FILE_NAME='"test_guard.bin"' -o $@ tests/test_append_guard.c

test: $(BUILD_DIR)/example $(BUILD_DIR)/test_api $(BUILD_DIR)/test_multi_tu $(BUILD_DIR)/test_format $(BUILD_DIR)/test_static $(BUILD_DIR)/test_static_small $(BUILD_DIR)/test_static_nm.o $(BUILD_DIR)/test_v1_writer $(BUILD_DIR)/test_append_guard
	./$(BUILD_DIR)/example
	python3 parser.py -f log.bin --header litelog.h
	python3 tests/check_roundtrip.py log.json
	./$(BUILD_DIR)/test_format
	python3 parser.py -f test_v2.bin --header litelog.h -o test_v2.json
	python3 tests/check_v2.py test_v2.bin test_v2.json
	python3 tests/check_crc_corruption.py test_v2.bin
	./$(BUILD_DIR)/test_static
	python3 parser.py -f test_static.bin --header litelog.h -o test_static.json
	python3 tests/check_static.py test_static.json
	@if nm -u $(BUILD_DIR)/test_static_nm.o | grep -qwE 'malloc|free'; then echo "FAIL: static-buffer build references malloc/free"; exit 1; else echo "check_static_no_malloc: PASS"; fi
	./$(BUILD_DIR)/test_static_small
	./$(BUILD_DIR)/test_v1_writer
	python3 parser.py -f test_v1.bin --header litelog.h -o test_v1.json
	python3 tests/check_v1.py test_v1.bin test_v1.json
	./$(BUILD_DIR)/test_append_guard
	python3 parser.py -f test_guard.bin --header litelog.h -o test_guard.json
	python3 tests/check_append_guard.py test_guard.bin test_guard.json
	./$(BUILD_DIR)/test_api
	./$(BUILD_DIR)/test_multi_tu

clean:
	rm -rf $(BUILD_DIR) log.bin log.json test_recovery test_v2.bin test_v2.json test_static.bin test_static.json test_static_small.bin test_v1.bin test_v1.json test_guard.bin test_guard.json

.PHONY: all test clean
