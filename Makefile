# Makefile for rfcli
# Command-line tool for Xilinx RFSoC clock (xrfclk) and RFdc (xrfdc) drivers

# Compiler & Flags
CC        ?= gcc
CXX       ?= g++
CFLAGS    ?= -O2 -g -Wall -Wextra
CXXFLAGS  ?= -std=c++20 -O2 -g -Wall -Wextra -include limits
CPPFLAGS  ?=
LDFLAGS   ?=
LIBS      ?=

# Build mode: USE_MOCK=1 compiles against software mock backends for host-side testing
USE_MOCK  ?= 0

# Installation directory
PREFIX    ?= /usr/local
DESTDIR   ?=

# Directory paths
SRC_DIR   := src
MOCK_DIR  := mock
TEST_DIR  := tests
RFL_DIR   := third_party/reflect_cpp
INC_FLAGS := -Iinclude -Ithird_party -Ithird_party/argparse/include -I$(RFL_DIR)/include -I$(RFL_DIR)/include/rfl/thirdparty
BUILD_DIR ?= build

# Core source files common to real and mock CLI builds
COMMON_SRCS := \
	$(SRC_DIR)/main.cpp \
	$(SRC_DIR)/clock_controller.cpp \
	$(SRC_DIR)/preset_table.cpp \
	$(SRC_DIR)/config.cpp \
	$(RFL_DIR)/src/reflectcpp.cpp \
	$(RFL_DIR)/src/reflectcpp_json.cpp \
	$(RFL_DIR)/src/yyjson.c

# Select sources and flags based on USE_MOCK
ifeq ($(filter 1 ON true Yes yes,$(USE_MOCK)),)
    # Real hardware / BSP build
    APP_SRCS := $(COMMON_SRCS) \
	$(SRC_DIR)/rfdc_controller.cpp \
	$(SRC_DIR)/rfdc_controller_lifecycle.cpp \
	$(SRC_DIR)/rfdc_controller_calibration.cpp \
	$(SRC_DIR)/rfdc_controller_datapath.cpp \
	$(SRC_DIR)/rfdc_controller_mts.cpp
    APP_CPPFLAGS := $(CPPFLAGS) $(INC_FLAGS)
    APP_LIBS     := $(LIBS) -lxrfclk -lxrfdc -lmetal
else
    # Mock backend build for host host testing
    APP_SRCS := $(COMMON_SRCS) \
	$(MOCK_DIR)/mock_xrfclk.cpp \
	$(MOCK_DIR)/mock_rfdc_controller.cpp
    APP_CPPFLAGS := $(CPPFLAGS) $(INC_FLAGS) -DRFCLI_FORCE_FALLBACK_DECLS
    APP_LIBS     := $(LIBS)
endif

# Test suite sources and flags
TEST_SRCS := \
	$(TEST_DIR)/selftest.cpp \
	$(SRC_DIR)/clock_controller.cpp \
	$(SRC_DIR)/preset_table.cpp \
	$(SRC_DIR)/config.cpp \
	$(RFL_DIR)/src/reflectcpp.cpp \
	$(RFL_DIR)/src/reflectcpp_json.cpp \
	$(RFL_DIR)/src/yyjson.c \
	$(MOCK_DIR)/mock_xrfclk.cpp \
	$(MOCK_DIR)/mock_rfdc_controller.cpp
TEST_CPPFLAGS := $(CPPFLAGS) $(INC_FLAGS) -DRFCLI_FORCE_FALLBACK_DECLS

# Binary output paths
TARGET_BIN := $(BUILD_DIR)/rfcli
TEST_BIN   := $(BUILD_DIR)/rfcli_selftest

# Object files helper function
to_app_obj = $(patsubst %.cpp, $(BUILD_DIR)/app_objs/%.o, $(patsubst %.c, $(BUILD_DIR)/app_objs/%.o, $(1)))
to_test_obj = $(patsubst %.cpp, $(BUILD_DIR)/test_objs/%.o, $(patsubst %.c, $(BUILD_DIR)/test_objs/%.o, $(1)))

APP_OBJS  := $(call to_app_obj, $(APP_SRCS))
TEST_OBJS := $(call to_test_obj, $(TEST_SRCS))

# Dependency files (.d)
ALL_DEPS  := $(APP_OBJS:.o=.d) $(TEST_OBJS:.o=.d)

.PHONY: all test check selftest install clean help

all: $(TARGET_BIN)

# Link main executable
$(TARGET_BIN): $(APP_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(APP_LIBS)
	@echo "Built $(TARGET_BIN) successfully (USE_MOCK=$(USE_MOCK))."

# Link test executable
$(TEST_BIN): $(TEST_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $^ -o $@ $(LDFLAGS) $(LIBS)
	@echo "Built $(TEST_BIN) successfully."

# Compile application objects
$(BUILD_DIR)/app_objs/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(APP_CPPFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/app_objs/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(APP_CPPFLAGS) -MMD -MP -c $< -o $@

# Compile test objects
$(BUILD_DIR)/test_objs/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(TEST_CPPFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/test_objs/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(TEST_CPPFLAGS) -MMD -MP -c $< -o $@

# Include generated header dependencies
-include $(ALL_DEPS)

# Run unit / integration selftest
test check selftest: $(TEST_BIN)
	@echo "Running selftest..."
	@$(TEST_BIN)

# Install target binary
install: $(TARGET_BIN)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(TARGET_BIN) $(DESTDIR)$(PREFIX)/bin/

# Clean build directory
clean:
	rm -rf $(BUILD_DIR)

# Help target
help:
	@echo "rfcli Makefile targets:"
	@echo "  all       - Build rfcli binary (default)"
	@echo "  test      - Build and run selftest suite (aliases: check, selftest)"
	@echo "  install   - Install binary to PREFIX (default: /usr/local/bin)"
	@echo "  clean     - Remove build directory"
	@echo "  help      - Display this help message"
	@echo ""
	@echo "Build options:"
	@echo "  USE_MOCK=1        - Build host mock version without RFSoC BSP (default: 0)"
	@echo "  CXX=<compiler>    - C++ compiler (default: g++)"
	@echo "  CXXFLAGS=<flags>  - C++ compiler flags (default: -std=c++20 -O2 -g -Wall -Wextra)"
	@echo "  PREFIX=<path>     - Installation destination prefix (default: /usr/local)"
