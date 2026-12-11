# Amiga Bridge

A development bridge that allows AI assistants and automation tools to compile, deploy, and execute programs on real Amiga hardware or emulators.

## Project Status

**Version:** 2.5
**Last Updated:** January 2026
**Status:** Working - tested on real Amiga 500 hardware

## Overview

This project creates a bridge between a Windows development environment and an Amiga. It enables:

1. Cross-compiling C code for the Amiga using amiga-gcc
2. Deploying executables via Amiga Explorer (`ae`) or shared folders
3. Executing programs and reading output via TCP/IP daemon
4. File transfers (upload/download) over the network
5. Screenshot capture for debugging GUI applications

## Quick Start

### Prerequisites Check
```bash
# Verify compiler is available
PATH="/c/amiga-gcc/bin:$PATH"
m68k-amigaos-gcc --version

# Check if Amiga is connected (via Amiga Explorer)
ae List "Development:claude-daemon"

# Test network connection to Amiga daemon
python amiga_client.py "version"
```

### Compile and Deploy Workflow
```bash
# 1. Set compiler path
PATH="/c/amiga-gcc/bin:$PATH"

# 2. Compile a program
m68k-amigaos-gcc -mcpu=68000 -Os -noixemul -fomit-frame-pointer \
    -o bin/myprogram src/myprogram.c
m68k-amigaos-strip bin/myprogram

# 3. Copy to Amiga (delete first if exists to avoid ae crash)
ae Delete "Development:claude-daemon/myprogram"
ae Copy "C:\Users\david\source\repos\amiga-dev\amiga-bridge\bin\myprogram" \
    "Development:claude-daemon/myprogram"

# 4. Run on Amiga via network daemon
python amiga_client.py "Development:claude-daemon/myprogram"
```

### Key Paths

| Description | Path |
|-------------|------|
| Project directory | `C:\Users\david\source\repos\amiga-dev\amiga-bridge` |
| Source files | `C:\Users\david\source\repos\amiga-dev\amiga-bridge\src` |
| Compiled binaries | `C:\Users\david\source\repos\amiga-dev\amiga-bridge\bin` |
| Cross-compiler | `C:\amiga-gcc\bin\m68k-amigaos-gcc` |
| WinUAE shared folder | `C:\Users\Public\Documents\Amiga Files\Shared\dir\Local` |
| Amiga target folder | `Development:claude-daemon/` |

### Network Configuration

| Setting | Value |
|---------|-------|
| Amiga IP | `192.168.1.94` |
| Daemon Port | `7890` |
| Protocol | TCP, line-based (command + newline) |

## Two Operating Modes

### File Mode (Emulators)
For WinUAE, FS-UAE, Amiga Forever with shared folders.
```
bridge              # Polls SHARED:cmd.txt
bridge -p RAM:      # Use RAM: instead
```

### Network Mode (Real Hardware)
For real Amigas with TCP/IP stack (Roadshow, Miami, AmiTCP).
```
bridge -n 7890      # Listen on TCP port 7890
```

## Target Hardware

Tested configuration:
- **Computer:** Amiga 500
- **CPU:** 68000 (no FPU)
- **Chipset:** ECS (Super Denise)
- **RAM:** 3MB (1MB chip + 2MB fast expansion)
- **OS:** Kickstart 40.10, Workbench 40.42 (OS 3.1)
- **Network:** Plipbox (parallel-to-ethernet) with Roadshow TCP/IP
- **Storage:** A590 SCSI controller with SCSI2SD

## The Daemon

### bridge (~11KB)
The bridge daemon that runs on the Amiga.

**File mode:** Polls for `cmd.txt`, executes, writes `result.txt`
**Network mode:** Listens on TCP port, executes commands, returns output

```
Usage:
  bridge              File mode (SHARED:)
  bridge -n <port>    Network mode
  bridge -p <path>    File mode with custom path
  bridge -h           Help
```

**Network Protocol Commands:**
| Command | Description |
|---------|-------------|
| `<any command>` | Execute AmigaDOS command, return output |
| `UPLOAD <path> <size>` | Upload file (followed by binary data) |
| `DOWNLOAD <path>` | Download file (returns `OK <size>` then binary) |
| `DELETE <path>` | Delete a file on the Amiga |
| `SCREENSHOT <path>` | Capture Workbench screen to IFF ILBM file |

**Timeouts and errors (network mode):**
- A client may stay silent for at most **30 s** in the middle of a request (`RECV_TIMEOUT_S` in `src/daemon.c`, set with `SO_RCVTIMEO` on each connection). After that the daemon drops the request and goes back to waiting for the next connection. Before this, a client that gave up partway through an `UPLOAD` (for example a Python client timing out on a slow link) left the daemon stuck in `recv()` forever, and it had to be stopped with Ctrl-C (`Break`) and started again.
- `UPLOAD` replies `ERROR: Transfer failed` if the data stops arriving, and `ERROR: Write failed` if the Amiga cannot write the file (disk full, write-protected, ...). In both cases the partial file is deleted and the reason is printed in the daemon's console.
- `OK` after an `UPLOAD` means every byte was received and written. It does not prove the data reached the disk intact: on a hard disk with a faulty write path, read the file back (`DOWNLOAD`) or check it with a checksum tool on the Amiga.

## Compiler Flags

Standard flags for A500 (68000) compatibility:

```bash
m68k-amigaos-gcc -mcpu=68000 -Os -noixemul -fomit-frame-pointer -o output source.c
m68k-amigaos-strip output
```

| Flag | Purpose |
|------|---------|
| `-mcpu=68000` | Target 68000 CPU (A500/A1000/A2000) |
| `-Os` | Optimize for size |
| `-noixemul` | Use native AmigaOS (not Unix emulation) |
| `-fomit-frame-pointer` | Smaller code |

**Important:** Avoid stdio functions (`printf`, `sprintf`) - they can crash on 68000. Use AmigaDOS `Write()` directly.

## Writing Amiga Programs

### Minimal Template (CLI)
```c
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>

int main(void)
{
    BPTR out = Output();
    if (out) {
        Write(out, "Hello from Amiga!\n", 18);
    }
    return 0;
}
```

### With System Libraries
```c
#include <exec/types.h>
#include <exec/execbase.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>

extern struct ExecBase *SysBase;

int main(void)
{
    BPTR out = Output();
    ULONG chip = AvailMem(MEMF_CHIP);
    // ... use chip variable
    return 0;
}
```

### GUI Template
```c
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <clib/intuition_protos.h>
#include <clib/gadtools_protos.h>

struct IntuitionBase *IntuitionBase = NULL;
struct Library *GadToolsBase = NULL;

int main(void)
{
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GadToolsBase = OpenLibrary("gadtools.library", 37);

    // Create window, gadgets, event loop...

    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
```

## Python Client (amiga_client.py)

```bash
# Run a command
python amiga_client.py "version"
python amiga_client.py "avail"
python amiga_client.py "dir SYS:"

# Run a program
python amiga_client.py "Development:claude-daemon/myprogram"

# File transfer via daemon (no Amiga Explorer needed)
python amiga_client.py --upload local_file.bin "Amiga:path/file.bin"
python amiga_client.py --download "Amiga:path/file.bin" local_file.bin
python amiga_client.py --delete "Amiga:path/file.bin"

# Screenshot capture
python amiga_client.py --screenshot screen.iff    # Save as IFF
python amiga_client.py --screenshot screen.png    # Auto-convert to PNG

# Convert existing IFF to PNG
python amiga_client.py --convert screen.iff              # Creates screen.png
python amiga_client.py --convert screen.iff output.png   # Custom output name

# With custom host/port
python amiga_client.py -h 192.168.1.100 -p 7890 "version"
```

**Dependencies:**
- `Pillow` - Required for PNG conversion (`pip install Pillow`)

Environment variables:
- `AMIGA_HOST` - Amiga IP address (default: 192.168.1.94)
- `AMIGA_PORT` - Daemon port (default: 7890)

## File Transfer (Amiga Explorer)

```bash
# List directory
ae List "Development:claude-daemon"

# Copy file to Amiga (delete first to avoid overwrite issues)
ae Delete "Development:claude-daemon/program"
ae Copy "C:\path\to\program" "Development:claude-daemon/program"

# Copy file from Amiga
ae Copy "Development:claude-daemon/output.txt" "C:\path\to\output.txt"

# Delete file
ae Delete "Development:claude-daemon/oldfile"

# Create directory
ae MakeDir "Development:newdir"
```

## Troubleshooting

### Daemon crashes with "illegal instruction"
- Ensure using `-mcpu=68000` flag
- Avoid stdio functions (printf, sprintf, etc.)
- Use AmigaDOS `Write()` for output

### ae Copy crashes/fails
- Delete the target file first: `ae Delete "path/file"`
- Check Amiga Explorer is running on the Amiga
- Verify network connection: `ae List "Development:"`

### Network connection refused
- Start daemon on Amiga: `bridge -n 7890`
- Check IP address: run `showip` on Amiga
- Verify TCP/IP stack is running

### Python client errors
- Check AMIGA_HOST environment variable
- Verify daemon is running: `bridge -n 7890`
- Test with: `python amiga_client.py "version"`

## Directory Structure

```
amiga-bridge/
├── src/
│   └── daemon.c          # Bridge daemon v2.5
├── bin/
│   └── bridge      # ~11KB compiled daemon
├── amiga_client.py       # Python TCP client (with PNG conversion)
├── Makefile              # Build configuration
├── CLAUDE.md             # Instructions for AI assistants
├── README.md             # This file
└── todo.md               # Future development ideas
```

## Recent Changes (v2.5)

- **Screenshot capture** - `SCREENSHOT` command captures Workbench screen to IFF ILBM
- **IFF to PNG conversion** - Python client can convert IFF screenshots to PNG for viewing
- **File transfer via daemon** - `UPLOAD`, `DOWNLOAD`, `DELETE` commands (no Amiga Explorer needed)
- **Interleaved bitmap support** - Screenshots work correctly with all ECS screen modes

### Tested Screen Modes

| Mode | Resolution | Status |
|------|------------|--------|
| PAL:High Res | 640×256 | Working |
| PAL:High Res Laced | 640×512 | Working |
| PAL:Low Res | 320×256 | Working |
| PAL:Low Res Laced | 320×512 | Working |
| PAL:Super-High Res | 1280×256 | Working |
| PAL:Super-High Res Laced | 1280×512 | Working |
| Autoscroll screens | Full virtual size | Working |

## Related Projects

- **amiga-utils** - System utilities (sysinfo, memuse, memgui, showip)

## Session Resume Instructions

When starting a new session, use these commands to verify the setup:

```bash
# 1. Check compiler
PATH="/c/amiga-gcc/bin:$PATH" && m68k-amigaos-gcc --version

# 2. Check Amiga connection
ae List "Development:claude-daemon"

# 3. Test daemon (should return Kickstart version)
python "C:/Users/david/source/repos/amiga-dev/amiga-bridge/amiga_client.py" "version"

# 4. If daemon not running, start it on Amiga:
#    Development:claude-daemon/bridge -n 7890
```

The development workflow is:
1. Write C code in `src/`
2. Compile with amiga-gcc
3. Deploy with `ae Copy`
4. Run via `python amiga_client.py`
5. Read output and iterate
