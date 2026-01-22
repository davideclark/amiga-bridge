# Amiga Cross-Compilation Makefile
# Target: A500 with 3MB RAM, OS3

# Toolchain
CC = C:/amiga-gcc/bin/m68k-amigaos-gcc
STRIP = C:/amiga-gcc/bin/m68k-amigaos-strip

# Compiler flags for A500 (68000 CPU)
CFLAGS = -m68000 -Os -noixemul -fomit-frame-pointer
LDFLAGS = -noixemul

# Directories
SRC_DIR = src
BUILD_DIR = build
BIN_DIR = bin

# Main daemon program
DAEMON_SRC = $(SRC_DIR)/daemon.c
DAEMON_BIN = $(BIN_DIR)/bridge

# All targets
all: dirs $(DAEMON_BIN)

dirs:
	@mkdir -p $(BUILD_DIR) $(BIN_DIR)

$(DAEMON_BIN): $(DAEMON_SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
	$(STRIP) $@

clean:
	rm -rf $(BUILD_DIR) $(BIN_DIR)

# Test program target (for building user programs)
test: dirs $(BIN_DIR)/test
$(BIN_DIR)/test: $(SRC_DIR)/test.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
	$(STRIP) $@

.PHONY: all clean dirs test
