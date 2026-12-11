include config.mk

EXE_EXT     ?=

ifeq ($(PLATFORM),macos)
	$(error unsupported)
endif

ifeq ($(PLATFORM),windows)
	$(error unsupported)
endif

rwildcard = $(foreach dir,$(wildcard $(1:=/*)),     \
				$(call rwildcard,$(dir),$(2))	    \
				$(filter $(subst *,%,$(2)),$(dir)))

EXAMPLE         := $(patsubst %.c,%,$(notdir $(E)))
EXAMPLES        = $(wildcard $(EXAMPLES_DIR)/*.c)
EXAMPLE_NAMES   = $(patsubst $(EXAMPLES_DIR)/%.c,%,$(EXAMPLES))

TEST_SOURCES    = $(wildcard $(TEST_DIR)/*.c)
TEST_OBJECTS    = $(patsubst $(TEST_DIR)/%.c,$(TEST_BUILD_DIR)/%.o,$(TEST_SOURCES))
TEST_BIN        = $(TEST_BIN_DIR)/plib_tests$(EXE_EXT)
CHECK_CFLAGS   := $(shell pkg-config --cflags check)
CHECK_LIBS     := $(shell pkg-config --libs check)

.PHONY: all clean test example

all: test
	@echo "test complete"

dirs:
	@mkdir -p $(OBJ_DIR) $(BIN_DIR) $(LIB_PLATFORM_DIR) $(TEST_BUILD_DIR) $(TEST_BIN_DIR)


$(BIN_DIR)/%$(EXE_EXT): $(EXAMPLES_DIR)/%.c
	@echo "CC  $<"
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -I$(INC_DIR) $< -o $@ $(LDFLAGS)


ifeq ($(strip $(EXAMPLE)),)
example:
	@echo "'make example E=<name>'"
	@echo "examples: $(EXAMPLE_NAMES)"
	@exit 1
else
example: $(BIN_DIR)/$(EXAMPLE)$(EXE_EXT)
	./$<
endif

$(TEST_BUILD_DIR)/%.o: $(TEST_DIR)/%.c $(TEST_DIR)/test_common.h
	@echo "CC  $<"
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(CHECK_CFLAGS) -D_GNU_SOURCE -I$(INC_DIR) -I$(TEST_DIR) -c $< -o $@

$(TEST_BIN): $(TEST_OBJECTS)
	@echo "LD  $@"
	@mkdir -p $(@D)
	$(CC) $(TEST_OBJECTS) $(CHECK_LIBS) -o $@ $(LDFLAGS)

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	@rm -rf $(BUILD_DIR)