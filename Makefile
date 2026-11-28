BUILD_DIR := build
BIN       := $(BUILD_DIR)/bin/hack_asm

.PHONY: all configure build exec test clean

all: build

$(BUILD_DIR)/CMakeCache.txt:
	cmake -S . -B $(BUILD_DIR) -DBUILD_TESTING=ON

configure: $(BUILD_DIR)/CMakeCache.txt

build: configure
	cmake --build $(BUILD_DIR)

exec: build
	./$(BIN) --output ./example/out ./example/data

test: build
	ctest --test-dir $(BUILD_DIR) --output-on-failure

clean:
	rm -rf $(BUILD_DIR)

