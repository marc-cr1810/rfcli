# Makefile for rfcli -- thin convenience wrapper around CMake.
#
# CMake (see CMakeLists.txt) is the canonical build system. This Makefile only
# forwards the familiar `make` targets to cmake/ctest so existing muscle memory
# and docs keep working. For anything not covered here, drive cmake directly.
#
#   make                 configure + build (real BSP: -lxrfclk -lxrfdc -lmetal)
#   make USE_MOCK=1      build against the host mock backends (no hardware/BSP)
#   make test            build the mocks and run the ctest suite
#   make integration     run just the check-command output test
#   make install         install the binary to $(PREFIX)
#   make clean           remove the build directory
#
# Common overrides: BUILD_DIR, USE_MOCK, PREFIX, CMAKE, CTEST, GENERATOR.

CMAKE     ?= cmake
CTEST     ?= ctest
BUILD_DIR ?= build
USE_MOCK  ?= 0
PREFIX    ?= /usr/local

# Prefer Ninja when it is available; fall back to CMake's default generator.
GENERATOR ?= $(shell command -v ninja >/dev/null 2>&1 && echo Ninja)
GEN_FLAG  := $(if $(GENERATOR),-G "$(GENERATOR)",)

# Map USE_MOCK=1/ON/true/... to the CMake option.
ifeq ($(filter 1 ON on true True Yes yes,$(USE_MOCK)),)
    MOCK_OPT := OFF
else
    MOCK_OPT := ON
endif

# Configure with the given mock setting (idempotent -- cmake only regenerates
# when the cache or CMakeLists.txt actually changed).
# $(1) = ON|OFF for RFCLI_USE_MOCK_BACKENDS
define cmake_configure
	$(CMAKE) $(GEN_FLAG) -S . -B $(BUILD_DIR) \
		-DRFCLI_USE_MOCK_BACKENDS=$(1) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX)
endef

.PHONY: all build test check selftest integration install clean help

all: build

# Build the CLI (mock or real depending on USE_MOCK).
build:
	$(call cmake_configure,$(MOCK_OPT))
	$(CMAKE) --build $(BUILD_DIR)

# The test executables only exist in the mock configuration, so force it on.
test check selftest:
	$(call cmake_configure,ON)
	$(CMAKE) --build $(BUILD_DIR)
	$(CTEST) --test-dir $(BUILD_DIR) --output-on-failure

# Run only the end-to-end check-command output test.
integration:
	$(call cmake_configure,ON)
	$(CMAKE) --build $(BUILD_DIR)
	$(CTEST) --test-dir $(BUILD_DIR) --output-on-failure -R check-output

install: build
	$(CMAKE) --install $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR)

help:
	@echo "rfcli Makefile (convenience wrapper around CMake):"
	@echo "  all / build  - Configure and build the CLI (default)"
	@echo "  test         - Build mocks and run the full ctest suite (aliases: check, selftest)"
	@echo "  integration  - Run just the check-command output test"
	@echo "  install      - Install the binary to PREFIX (default: /usr/local/bin)"
	@echo "  clean        - Remove the build directory"
	@echo "  help         - Show this message"
	@echo ""
	@echo "Options (make VAR=value):"
	@echo "  USE_MOCK=1        - Build against host mock backends (default: 0)"
	@echo "  BUILD_DIR=<dir>   - CMake build directory (default: build)"
	@echo "  PREFIX=<path>     - Install prefix (default: /usr/local)"
	@echo "  GENERATOR=<gen>   - CMake generator (default: Ninja if available)"
	@echo ""
	@echo "CMake is the canonical build system; see CMakeLists.txt / README.md."
