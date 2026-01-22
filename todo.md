# ClaudeDaemon v3.0 - Feature Ideas

## Goal
Add serial port mode and debugging improvements for better Claude Code integration.

## Features to Implement

### 1. Serial Port Mode (`-s`)
Third connection mode using Amiga's serial port.

**Configuration:** 115200 baud, RTS/CTS hardware flow control

**Implementation:**
- Use `serial.device` via exec.library
- Open serial port with `CreateIORequest()` / `OpenDevice()`
- Configure: 115200 baud, 8N1, RTS/CTS
- Read/write using `DoIO()` with `CMD_READ` / `CMD_WRITE`
- Same line-based protocol as network mode

**Usage:** `bridge -s` (uses serial.device unit 0)

### 2. Persistent Connections
Keep connection open for multiple commands instead of one-and-done.

**Protocol change:**
- After sending response, wait for next command (don't close)
- Add `QUIT` command to explicitly close connection
- Timeout after 60s of inactivity (configurable)

**Benefit:** Eliminates TCP handshake / serial sync overhead per command

### 3. MEMINFO Command
Return memory stats directly without spawning `avail`.

**Response format:**
```
CHIP: <total> <free>
FAST: <total> <free>
```

**Implementation:** Use `AvailMem()` with `MEMF_CHIP`/`MEMF_FAST`/`MEMF_TOTAL`

### 4. FILEINFO Command
Get file metadata without full directory listing.

**Usage:** `FILEINFO <path>`

**Response format:**
```
SIZE: <bytes>
DATE: <YYYY-MM-DD HH:MM:SS>
PROT: <rwed>
TYPE: <FILE|DIR>
```

**Implementation:** Use `Lock()` + `Examine()` + `FileInfoBlock`

### 5. Memory Leak Detection
Track memory before/after running programs.

**Usage:** `RUN <command>` (new wrapper around Execute)

**Response format:**
```
RC: <return_code>
CHIP_BEFORE: <bytes>
CHIP_AFTER: <bytes>
CHIP_LEAKED: <bytes>
FAST_BEFORE: <bytes>
FAST_AFTER: <bytes>
FAST_LEAKED: <bytes>
--- OUTPUT ---
<command output>
```

**Implementation:**
1. Call `AvailMem()` before Execute
2. Run command, capture output
3. Call `AvailMem()` after Execute
4. Return delta + return code + output

### 6. Return Codes
Capture and return DOS return codes from executed commands.

**Current:** Execute returns just success/fail
**New:** Use `SystemTags()` instead of `Execute()` to get actual RC

## Protocol Summary (v3.0)

| Command | Description |
|---------|-------------|
| `<amigados cmd>` | Execute command (backward compatible) |
| `RUN <cmd>` | Execute with memory tracking + return code |
| `UPLOAD <path> <size>` | Upload file |
| `DOWNLOAD <path>` | Download file |
| `DELETE <path>` | Delete file |
| `SCREENSHOT <path>` | Capture screen to IFF |
| `MEMINFO` | Get memory stats |
| `FILEINFO <path>` | Get file metadata |
| `QUIT` | Close connection |

## Files to Modify

| File | Changes |
|------|---------|
| `src/daemon.c` | Add serial mode, persistent connections, new commands |
| `amiga_client.py` | Add serial support (pyserial), persistent mode |
| `CLAUDE.md` | Update with new commands |
| `README.md` | Update documentation |

## Implementation Order

1. **MEMINFO** - Simple, useful immediately
2. **FILEINFO** - Simple, useful immediately
3. **Return codes** (RUN command) - Critical for debugging
4. **Memory leak detection** - Add to RUN command
5. **Persistent connections** - Protocol change
6. **Serial mode** - New I/O layer

## Verification

1. Compile daemon: `m68k-amigaos-gcc -mcpu=68000 ...`
2. Deploy to Amiga
3. Test each new command via `python amiga_client.py`
4. Verify memory leak detection catches intentional leak
5. Test serial mode with null modem cable
