include config.mk

STATIC_LIB      = $(LIB_PLATFORM_DIR)/lib/lib$(LIB_NAME).a
SHARED_LIB      = $(LIB_PLATFORM_DIR)/lib/lib$(LIB_NAME).so
EXE_EXT     ?=

ifeq ($(PLATFORM),macos)
	$(error unsupported)
    SHARED_LIB  = $(LIB_PLATFORM_DIR)/lib/lib$(LIB_NAME).dylib
endif

ifeq ($(PLATFORM),windows)
	$(error unsupported)
    SHARED_LIB  = $(LIB_PLATFORM_DIR)/lib/$(LIB_NAME).dll
    STATIC_LIB  = $(LIB_PLATFORM_DIR)/lib/lib$(LIB_NAME).a
	EXE_EXT     ?= .exe
endif

rwildcard = $(foreach dir,$(wildcard $(1:=/*)),     \
				$(call rwildcard,$(dir),$(2))	    \
				$(filter $(subst *,%,$(2)),$(dir)))

ALL_SOURCES = $(call rwildcard,$(SRC_DIR),*.c)

ifeq ($(PLATFORM),linux)
	EXCLUDE_DIRS = windows macos
else ifeq ($(PLATFORM),windows)
	EXCLUDE_DIRS = linux macos
else ifeq ($(PLATFORM),macos)
	EXCLUDE_DIRS = linux windows
endif

SOURCES = $(filter-out $(EXCLUDE_FILES),$(ALL_SOURCES))

HEADERS         = $(call rwildcard,$(INC_DIR),*.h)
OBJECTS         = $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SOURCES))
DIST_HEADERS    = $(patsubst $(INC_DIR)/%,$(LIB_INC_DIR)/%,$(HEADERS))

EXAMPLE         := $(patsubst %.c,%,$(notdir $(E)))
EXAMPLES        = $(wildcard $(EXAMPLES_DIR)/*.c)
EXAMPLE_NAMES   = $(patsubst $(EXAMPLES_DIR)/%.c,%,$(EXAMPLES))

TEST_SOURCES    = $(wildcard $(TEST_DIR)/*.c)
TEST_OBJECTS    = $(patsubst $(TEST_DIR)/%.c,$(TEST_BUILD_DIR)/%.o,$(TEST_SOURCES))
TEST_BIN        = $(TEST_BIN_DIR)/plib_tests$(EXE_EXT)
CHECK_CFLAGS   := $(shell pkg-config --cflags check)
CHECK_LIBS     := $(shell pkg-config --libs check)

.PHONY: all build clean test example

all: build
	@echo "Build complete"

dirs:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR) $(LIB_PLATFORM_DIR) $(TEST_BUILD_DIR) $(TEST_BIN_DIR)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c $(HEADERS) $(PRIV_HEADERS)
	@echo "CC  $<"
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(INC_DIR) -I$(SRC_DIR) -c $< -o $@

$(STATIC_LIB): $(OBJECTS)
	@echo "AR  $@"
	@mkdir -p $(@D)
	$(AR) rcs $@ $^

$(SHARED_LIB): $(OBJECTS)
	@echo "LD  $@"
	@mkdir -p $(@D)
	$(CC) -shared $^ $(LDFLAGS) -o $@


build_libs:
ifeq ($(BUILD_SHARED),1)
	@$(MAKE) $(SHARED_LIB)
endif
ifeq ($(BUILD_STATIC),1)
	@$(MAKE) $(STATIC_LIB)
endif

$(LIB_INC_DIR)/%: $(INC_DIR)/%
	@echo "CP  $<"
	@mkdir -p $(@D)
	cp $< $@

copy_headers: $(DIST_HEADERS)

build: dirs build_libs copy_headers

$(BIN_DIR)/%$(EXE_EXT): $(EXAMPLES_DIR)/%.c $(STATIC_LIB) $(HEADERS)
	@echo "CC  $<"
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(INC_DIR) $< $(STATIC_LIB) -o $@ $(LDFLAGS)


ifeq ($(strip $(EXAMPLE)),)
example:
	@echo "'make example E=<name>'"
	@echo "examples: $(EXAMPLE_NAMES)"
	@exit 1
else
example: $(BIN_DIR)/$(EXAMPLE)$(EXE_EXT)
	./$<
endif

$(TEST_BUILD_DIR)/%.o: $(TEST_DIR)/%.c $(HEADERS) $(TEST_DIR)/test_common.h
	@echo "CC  $<"
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(CHECK_CFLAGS) -D_GNU_SOURCE -I$(INC_DIR) -I$(TEST_DIR) -c $< -o $@

$(TEST_BIN): $(TEST_OBJECTS) $(STATIC_LIB)
	@echo "LD  $@"
	@mkdir -p $(@D)
	$(CC) $(TEST_OBJECTS) $(STATIC_LIB) $(CHECK_LIBS) -o $@ $(LDFLAGS)

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	@rm -rf $(BUILD_DIR)