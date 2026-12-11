# AI Assistant Instructions for Amiga Development

This project allows you to develop software for a real Amiga 500 computer. You can compile, deploy, and run programs on the Amiga from this Windows machine.

## Before You Start

Run these checks at the start of each session:

```bash
# 1. Verify compiler works
PATH="/c/amiga-gcc/bin:$PATH" && m68k-amigaos-gcc --version

# 2. Check Amiga Explorer connection (file transfer)
ae List "Development:claude-daemon"

# 3. Test network daemon connection
python "C:/Users/david/source/repos/amiga-dev/amiga-bridge/amiga_client.py" "version"
```

If step 3 fails, ask the user to start the daemon on the Amiga:
```
Development:claude-daemon/bridge -n 7890
```

## Development Workflow

### 1. Write Code
Create C source files in `src/` directory. Use this template:

```c
#include <exec/types.h>
#include <dos/dos.h>
#include <clib/dos_protos.h>

int main(void)
{
    BPTR out = Output();
    if (out) {
        Write(out, "Hello!\n", 7);
    }
    return 0;
}
```

**IMPORTANT:** Do NOT use `printf`, `sprintf`, or other stdio functions - they crash on 68000. Use AmigaDOS `Write()` instead.

### 2. Compile
```bash
PATH="/c/amiga-gcc/bin:$PATH"
m68k-amigaos-gcc -mcpu=68000 -Os -noixemul -fomit-frame-pointer -o bin/programname src/programname.c
m68k-amigaos-strip bin/programname
```

### 3. Deploy to Amiga
```bash
# Delete first to avoid ae crash on overwrite
ae Delete "Development:claude-daemon/programname"
ae Copy "C:\Users\david\source\repos\amiga-dev\amiga-bridge\bin\programname" "Development:claude-daemon/programname"
```

### 4. Run on Amiga
```bash
python "C:/Users/david/source/repos/amiga-dev/amiga-bridge/amiga_client.py" "Development:claude-daemon/programname"
```

## Key Information

| Item | Value |
|------|-------|
| Project Path | `C:\Users\david\source\repos\amiga-dev\amiga-bridge` |
| Compiler | `C:\amiga-gcc\bin\m68k-amigaos-gcc` |
| Amiga IP | `192.168.1.94` |
| Daemon Port | `7890` |
| Target CPU | 68000 (use `-mcpu=68000`) |
| Amiga OS | 3.1 (Kickstart 40.10) |
| RAM | 3MB (1MB chip + 2MB fast) |

## Daemon behaviour worth knowing

- A client that stops sending for 30 s in the middle of a request is dropped (`RECV_TIMEOUT_S` in `src/daemon.c`). A timed-out `--upload` no longer leaves the daemon hung; if an old build is running, `Break` it and start `bridge -n 7890` again.
- `UPLOAD` returns `ERROR: Transfer failed` / `ERROR: Write failed` and deletes the partial file. For important files, still verify after uploading (download it back and compare).

## Common Commands

```bash
# Run any AmigaDOS command
python amiga_client.py "dir SYS:"
python amiga_client.py "avail"
python amiga_client.py "version"

# Run a compiled program
python amiga_client.py "Development:claude-daemon/myprogram"

# List files on Amiga
ae List "Development:claude-daemon"

# Transfer files (via Amiga Explorer)
ae Copy "C:\local\file" "Amiga:path/file"
ae Copy "Amiga:path/file" "C:\local\file"

# Transfer files (via daemon - preferred)
python amiga_client.py --upload "C:\local\file" "Amiga:path/file"
python amiga_client.py --download "Amiga:path/file" "C:\local\file"
python amiga_client.py --delete "Amiga:path/file"
```

## Screenshot Capture

Take screenshots of the Amiga screen for debugging GUI applications:

```bash
# Capture as IFF (native Amiga format)
python amiga_client.py --screenshot screen.iff

# Capture and auto-convert to PNG (viewable)
python amiga_client.py --screenshot screen.png

# Convert existing IFF to PNG
python amiga_client.py --convert screen.iff
```

**Note:** PNG conversion requires Pillow (`pip install Pillow`). Screenshots capture the Workbench screen as uncompressed IFF ILBM.

**Tested screen modes:**
- PAL:High Res (640×256) and Laced (640×512)
- PAL:Low Res (320×256) and Laced (320×512)
- PAL:Super-High Res (1280×256) and Laced (1280×512)
- Autoscroll screens capture the full virtual size

## Daemon Program

| Program | Description |
|---------|-------------|
| bridge | Bridge daemon (run with `-n 7890` for network mode) |

Utility programs (showip, sysinfo, memuse, memgui) are in the separate `amiga-utils` project.

## GUI Development

For GUI programs, use Intuition and GadTools:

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

    // Create windows, gadgets, etc.
    // Use fixed-width font (topaz 8) for aligned text

    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
```

GUI programs must be run directly on the Amiga (they can't return output via the daemon).

## Troubleshooting

- **Illegal instruction crash**: Use `-mcpu=68000`, avoid stdio
- **ae Copy fails**: Delete target file first with `ae Delete`
- **Connection refused**: Ask user to start daemon on Amiga
- **No output**: Check daemon is running, check IP address

## Target Hardware Details

- Amiga 500 with 68000 CPU
- ECS chipset (Super Denise)
- Plipbox for networking (parallel-to-ethernet)
- Roadshow TCP/IP stack (v1.15)
- A590 SCSI controller with SCSI2SD (SD card storage)

**Known Issue:** Cold boot may not detect SCSI2SD; warm reboot (Ctrl-Amiga-Amiga) works. This is an A590 initialization timing issue - try adding startup delay in SCSI2SD configuration.
