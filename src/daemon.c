/*
 * Amiga Bridge Daemon
 * Target: A500, 68000, OS3
 * v2.5 - File mode and TCP/IP network mode
 *
 * Usage:
 *   bridge              - File mode (polls SHARED:cmd.txt)
 *   bridge -n <port>    - Network mode (listens on TCP port)
 *   bridge -p <path>    - File mode with custom path prefix
 */

#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <clib/exec_protos.h>
#include <clib/dos_protos.h>

/* Socket includes */
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <proto/socket.h>

/* Graphics/Intuition includes for screenshot */
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <graphics/view.h>
#include <clib/intuition_protos.h>
#include <clib/graphics_protos.h>

#define VERSION "2.5"
#define DEFAULT_PORT 7890
#define DEFAULT_PATH "SHARED:"
#define POLL_DELAY 25
#define MAX_CMD_LEN 4096
#define MAX_RESULT_LEN 65536

/* Globals */
struct Library *SocketBase = NULL;

/* seconds a client may stay silent in the middle of a request (see main loop) */
#define RECV_TIMEOUT_S 30
struct IntuitionBase *IntuitionBase = NULL;
struct GfxBase *GfxBase = NULL;
static char path_prefix[256] = DEFAULT_PATH;
static char cmd_file[300];
static char result_file[300];
static char status_file[300];

/* Simple string functions */
static int slen(const char *s)
{
    int n = 0;
    while (*s++) n++;
    return n;
}

static void scopy(char *dst, const char *src)
{
    while (*src) *dst++ = *src++;
    *dst = 0;
}

static void scat(char *dst, const char *src)
{
    while (*dst) dst++;
    while (*src) *dst++ = *src++;
    *dst = 0;
}

static int scmp(const char *a, const char *b)
{
    while (*a && *b && *a == *b) { a++; b++; }
    return *a - *b;
}

static int atoi_simple(const char *s)
{
    int n = 0;
    while (*s >= '0' && *s <= '9') {
        n = n * 10 + (*s - '0');
        s++;
    }
    return n;
}

/* Console output */
static BPTR console = 0;

static void print(const char *s)
{
    if (console) Write(console, (APTR)s, slen(s));
}

/* File operations */
static void write_file(const char *path, const char *text, int len)
{
    BPTR fh = Open((STRPTR)path, MODE_NEWFILE);
    if (fh) {
        Write(fh, (APTR)text, len > 0 ? len : slen(text));
        Close(fh);
    }
}

static void status(const char *s)
{
    write_file(status_file, s, 0);
}

static BOOL file_exists(const char *path)
{
    BPTR lock = Lock((STRPTR)path, ACCESS_READ);
    if (lock) {
        UnLock(lock);
        return TRUE;
    }
    return FALSE;
}

static int read_file(const char *path, char *buf, int maxlen)
{
    BPTR fh;
    LONG n;

    fh = Open((STRPTR)path, MODE_OLDFILE);
    if (!fh) return 0;

    n = Read(fh, buf, maxlen - 1);
    Close(fh);

    if (n <= 0) return 0;
    buf[n] = 0;

    /* Trim trailing whitespace */
    while (n > 0 && (buf[n-1] == '\n' || buf[n-1] == '\r' || buf[n-1] == ' '))
        buf[--n] = 0;

    return n;
}

/* Execute command and capture output to a buffer */
static int execute_to_file(const char *cmd, const char *outpath)
{
    BPTR out, in;
    int result;

    out = Open((STRPTR)outpath, MODE_NEWFILE);
    if (!out) return -1;

    in = Open((STRPTR)"NIL:", MODE_OLDFILE);
    result = Execute((STRPTR)cmd, in, out);
    if (in) Close(in);
    Close(out);

    return result ? 0 : 10;
}

/* ============ FILE MODE ============ */

static void run_file_mode(void)
{
    static char cmd[MAX_CMD_LEN];

    print("Mode: File\n");
    print("Path: ");
    print(path_prefix);
    print("\n");
    print("Watching: ");
    print(cmd_file);
    print("\nCtrl-C to stop\n\n");

    status("READY");

    for (;;) {
        if (SetSignal(0L, 0L) & SIGBREAKF_CTRL_C)
            break;

        if (file_exists(cmd_file)) {
            if (read_file(cmd_file, cmd, MAX_CMD_LEN) > 0) {
                print("Run: ");
                print(cmd);
                print("\n");

                status("RUNNING");
                execute_to_file(cmd, result_file);
                status("DONE:0");

                print("Done\n");
            }
            DeleteFile((STRPTR)cmd_file);
        }

        Delay(POLL_DELAY);
    }

    status("STOPPED");
}

/* ============ NETWORK MODE ============ */

/* Print IP address from 4 bytes */
static void print_ip(unsigned char *ip)
{
    char buf[4];
    int i, j, n;

    for (j = 0; j < 4; j++) {
        n = ip[j];
        i = 0;
        if (n >= 100) { buf[i++] = '0' + (n / 100); n %= 100; }
        if (n >= 10 || i > 0) { buf[i++] = '0' + (n / 10); n %= 10; }
        buf[i++] = '0' + n;
        if (console) Write(console, buf, i);
        if (j < 3 && console) Write(console, ".", 1);
    }
}

/* Get and print local IP address */
static void print_local_ip(void)
{
    int sock;
    struct sockaddr_in addr, local_addr;
    LONG addr_len = sizeof(local_addr);

    /* Create a UDP socket */
    sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock < 0) {
        print("  IP Address: (unknown)\n");
        return;
    }

    /* "Connect" to an external IP - doesn't actually send anything for UDP */
    /* This makes the system select the appropriate local interface */
    addr.sin_family = AF_INET;
    addr.sin_port = htons(53);  /* DNS port, doesn't matter */
    addr.sin_addr.s_addr = inet_addr("8.8.8.8");  /* Google DNS */

    if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        CloseSocket(sock);
        print("  IP Address: (unknown)\n");
        return;
    }

    /* Get the local address assigned to this socket */
    if (getsockname(sock, (struct sockaddr *)&local_addr, &addr_len) < 0) {
        CloseSocket(sock);
        print("  IP Address: (unknown)\n");
        return;
    }

    CloseSocket(sock);

    /* Check if we got a real IP (not 0.0.0.0) */
    if (local_addr.sin_addr.s_addr == 0) {
        print("  IP Address: (unknown)\n");
        return;
    }

    print("  IP Address: ");
    print_ip((unsigned char *)&local_addr.sin_addr.s_addr);
    print("\n");
}

static int send_all(int sock, const char *buf, int len)
{
    int sent = 0;
    while (sent < len) {
        int n = send(sock, (char *)buf + sent, len - sent, 0);
        if (n <= 0) return -1;
        sent += n;
    }
    return sent;
}

static int recv_line(int sock, char *buf, int maxlen)
{
    int pos = 0;
    while (pos < maxlen - 1) {
        char c;
        int n = recv(sock, &c, 1, 0);
        if (n <= 0) break;
        if (c == '\n') break;
        if (c != '\r') buf[pos++] = c;
    }
    buf[pos] = 0;
    return pos;
}

/* Receive exact number of bytes */
static int recv_exact(int sock, char *buf, int len)
{
    int received = 0;
    while (received < len) {
        int n = recv(sock, buf + received, len - received, 0);
        if (n <= 0) return -1;
        received += n;
    }
    return received;
}

/* Handle UPLOAD command */
static void handle_upload(int sock, const char *cmd)
{
    char path[256];
    int size, i, j;
    static char buffer[8192];  /* 8KB chunks */
    BPTR fh;
    int remaining, chunk;

    /* Parse: "UPLOAD <path> <size>" */
    /* Skip "UPLOAD " prefix */
    i = 7;
    j = 0;
    while (cmd[i] && cmd[i] != ' ' && j < 255) {
        path[j++] = cmd[i++];
    }
    path[j] = 0;

    if (cmd[i] == ' ') i++;
    size = atoi_simple(&cmd[i]);

    if (size <= 0 || size > 10*1024*1024) {  /* Max 10MB */
        send_all(sock, "ERROR: Invalid size\n", 20);
        return;
    }

    /* Open file for writing */
    fh = Open((STRPTR)path, MODE_NEWFILE);
    if (!fh) {
        send_all(sock, "ERROR: Cannot create file\n", 26);
        /* Drain the incoming data to avoid protocol desync */
        remaining = size;
        while (remaining > 0) {
            chunk = remaining > 8192 ? 8192 : remaining;
            if (recv_exact(sock, buffer, chunk) < 0) break;
            remaining -= chunk;
        }
        return;
    }

    /* Receive and write in chunks */
    remaining = size;
    while (remaining > 0) {
        chunk = remaining > 8192 ? 8192 : remaining;
        if (recv_exact(sock, buffer, chunk) < 0) {
            Close(fh);
            DeleteFile((STRPTR)path);
            send_all(sock, "ERROR: Transfer failed\n", 23);
            print("Upload failed (connection lost or timed out): ");
            print(path);
            print("\n");
            return;
        }
        if (Write(fh, buffer, chunk) != chunk) {
            Close(fh);
            DeleteFile((STRPTR)path);
            /* the client is still sending: take the rest so the reply is read in step */
            remaining -= chunk;
            while (remaining > 0) {
                chunk = remaining > 8192 ? 8192 : remaining;
                if (recv_exact(sock, buffer, chunk) < 0) break;
                remaining -= chunk;
            }
            send_all(sock, "ERROR: Write failed\n", 20);
            print("Upload failed (write error): ");
            print(path);
            print("\n");
            return;
        }
        remaining -= chunk;
    }

    Close(fh);
    send_all(sock, "OK\n", 3);

    print("Uploaded: ");
    print(path);
    print("\n");
}

/* Convert integer to string, return length */
static int int_to_str(int n, char *buf)
{
    char tmp[16];
    int i = 0, j = 0;

    if (n == 0) {
        buf[0] = '0';
        buf[1] = 0;
        return 1;
    }

    while (n > 0) {
        tmp[i++] = '0' + (n % 10);
        n /= 10;
    }

    while (i > 0) {
        buf[j++] = tmp[--i];
    }
    buf[j] = 0;
    return j;
}

/* Handle DOWNLOAD command */
static void handle_download(int sock, const char *cmd)
{
    char path[256];
    char header[280];
    int i, j, len;
    static char buffer[8192];  /* 8KB chunks */
    BPTR fh;
    struct FileInfoBlock *fib;
    BPTR lock;
    LONG size, remaining, chunk, n;

    /* Parse: "DOWNLOAD <path>" */
    /* Skip "DOWNLOAD " prefix (9 chars) */
    i = 9;
    j = 0;
    while (cmd[i] && cmd[i] != ' ' && cmd[i] != '\n' && j < 255) {
        path[j++] = cmd[i++];
    }
    path[j] = 0;

    if (j == 0) {
        send_all(sock, "ERROR: No path specified\n", 25);
        return;
    }

    /* Get file size */
    lock = Lock((STRPTR)path, ACCESS_READ);
    if (!lock) {
        send_all(sock, "ERROR: File not found\n", 22);
        return;
    }

    fib = (struct FileInfoBlock *)AllocMem(sizeof(struct FileInfoBlock), MEMF_PUBLIC);
    if (!fib) {
        UnLock(lock);
        send_all(sock, "ERROR: Out of memory\n", 21);
        return;
    }

    if (!Examine(lock, fib)) {
        FreeMem(fib, sizeof(struct FileInfoBlock));
        UnLock(lock);
        send_all(sock, "ERROR: Cannot examine file\n", 27);
        return;
    }

    size = fib->fib_Size;
    FreeMem(fib, sizeof(struct FileInfoBlock));
    UnLock(lock);

    if (size < 0) {
        send_all(sock, "ERROR: Invalid file\n", 20);
        return;
    }

    /* Open file for reading */
    fh = Open((STRPTR)path, MODE_OLDFILE);
    if (!fh) {
        send_all(sock, "ERROR: Cannot open file\n", 24);
        return;
    }

    /* Send OK header with size */
    scopy(header, "OK ");
    len = 3 + int_to_str(size, header + 3);
    header[len++] = '\n';

    if (send_all(sock, header, len) < 0) {
        Close(fh);
        return;
    }

    /* Send file in chunks */
    remaining = size;
    while (remaining > 0) {
        chunk = remaining > 8192 ? 8192 : remaining;
        n = Read(fh, buffer, chunk);
        if (n <= 0) {
            Close(fh);
            return;
        }
        if (send_all(sock, buffer, n) < 0) {
            Close(fh);
            return;
        }
        remaining -= n;
    }

    Close(fh);

    print("Downloaded: ");
    print(path);
    print("\n");
}

/* Handle DELETE command */
static void handle_delete(int sock, const char *cmd)
{
    char path[256];
    int i, j;

    /* Parse: "DELETE <path>" */
    /* Skip "DELETE " prefix (7 chars) */
    i = 7;
    j = 0;
    while (cmd[i] && cmd[i] != ' ' && cmd[i] != '\n' && j < 255) {
        path[j++] = cmd[i++];
    }
    path[j] = 0;

    if (j == 0) {
        send_all(sock, "ERROR: No path specified\n", 25);
        return;
    }

    if (DeleteFile((STRPTR)path)) {
        send_all(sock, "OK\n", 3);
        print("Deleted: ");
        print(path);
        print("\n");
    } else {
        send_all(sock, "ERROR: Cannot delete file\n", 26);
    }
}

/* Write big-endian 32-bit value to file */
static void write_long(BPTR fh, ULONG val)
{
    UBYTE buf[4];
    buf[0] = (val >> 24) & 0xFF;
    buf[1] = (val >> 16) & 0xFF;
    buf[2] = (val >> 8) & 0xFF;
    buf[3] = val & 0xFF;
    Write(fh, buf, 4);
}

/* Write big-endian 16-bit value to file */
static void write_word(BPTR fh, UWORD val)
{
    UBYTE buf[2];
    buf[0] = (val >> 8) & 0xFF;
    buf[1] = val & 0xFF;
    Write(fh, buf, 2);
}

/* Handle SCREENSHOT command - capture Workbench screen to IFF ILBM */
static void handle_screenshot(int sock, const char *cmd)
{
    struct Screen *screen;
    struct BitMap *bm;
    struct ColorMap *cm;
    BPTR fh;
    char path[256];
    UWORD width, height, depth;
    ULONG rowbytes, planesize, bodysize, formsize;
    ULONG mem_rowbytes;  /* Actual row stride in memory (may include all planes) */
    int interleaved = 0;
    int i, j, p, colors, row;
    UBYTE zero = 0;
    UBYTE depthbyte;

    /* Parse: "SCREENSHOT <path>" */
    /* Skip "SCREENSHOT " prefix (11 chars) */
    i = 11;
    j = 0;
    while (cmd[i] && cmd[i] != ' ' && cmd[i] != '\n' && j < 255) {
        path[j++] = cmd[i++];
    }
    path[j] = 0;

    if (j == 0) {
        send_all(sock, "ERROR: No path specified\n", 25);
        return;
    }

    /* Open libraries if not already open */
    if (!IntuitionBase) {
        IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
        if (!IntuitionBase) {
            send_all(sock, "ERROR: Cannot open intuition.library\n", 37);
            return;
        }
    }
    if (!GfxBase) {
        GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
        if (!GfxBase) {
            send_all(sock, "ERROR: Cannot open graphics.library\n", 36);
            return;
        }
    }

    /* Lock Workbench screen */
    screen = LockPubScreen(NULL);
    if (!screen) {
        send_all(sock, "ERROR: Cannot lock screen\n", 26);
        return;
    }

    bm = screen->RastPort.BitMap;
    width = screen->Width;
    height = screen->Height;
    depth = bm->Depth;
    mem_rowbytes = bm->BytesPerRow;

    /* Check if bitmap is interleaved by looking at plane spacing */
    {
        ULONG plane_spacing = 0;

        if (depth > 1) {
            plane_spacing = (ULONG)bm->Planes[1] - (ULONG)bm->Planes[0];
        }

        /* For interleaved bitmaps, BytesPerRow includes all planes,
           and plane_spacing equals bytes per single plane row */
        if (depth > 1 && plane_spacing > 0 && plane_spacing < mem_rowbytes &&
            mem_rowbytes == plane_spacing * depth) {
            /* Interleaved: use per-plane row bytes for IFF format */
            rowbytes = plane_spacing;
            interleaved = 1;
        } else {
            /* Non-interleaved: BytesPerRow is per-plane */
            rowbytes = mem_rowbytes;
            interleaved = 0;
        }
    }

    planesize = rowbytes * height;
    bodysize = planesize * depth;
    colors = 1 << depth;

    /* Calculate FORM size */
    formsize = 4 +                    /* ILBM */
               8 + 20 +               /* BMHD chunk */
               8 + (colors * 3) +     /* CMAP chunk */
               8 + bodysize;          /* BODY chunk */
    if ((colors * 3) & 1) formsize++; /* CMAP padding */

    /* Open output file */
    fh = Open((STRPTR)path, MODE_NEWFILE);
    if (!fh) {
        UnlockPubScreen(NULL, screen);
        send_all(sock, "ERROR: Cannot create file\n", 26);
        return;
    }

    /* Write FORM header */
    Write(fh, "FORM", 4);
    write_long(fh, formsize);
    Write(fh, "ILBM", 4);

    /* Write BMHD chunk */
    Write(fh, "BMHD", 4);
    write_long(fh, 20);
    write_word(fh, width);           /* w */
    write_word(fh, height);          /* h */
    write_word(fh, 0);               /* x */
    write_word(fh, 0);               /* y */
    depthbyte = (UBYTE)depth;
    Write(fh, &depthbyte, 1);        /* nPlanes */
    Write(fh, &zero, 1);             /* masking = 0 */
    Write(fh, &zero, 1);             /* compression = 0 (none) */
    Write(fh, &zero, 1);             /* pad */
    write_word(fh, 0);               /* transparentColor */
    Write(fh, "\1", 1);              /* xAspect */
    Write(fh, "\1", 1);              /* yAspect */
    write_word(fh, width);           /* pageWidth */
    write_word(fh, height);          /* pageHeight */

    /* Write CMAP chunk */
    Write(fh, "CMAP", 4);
    write_long(fh, colors * 3);
    cm = screen->ViewPort.ColorMap;
    for (i = 0; i < colors; i++) {
        UWORD color = GetRGB4(cm, i);
        UBYTE r = ((color >> 8) & 0xF) * 17;  /* 4-bit to 8-bit */
        UBYTE g = ((color >> 4) & 0xF) * 17;
        UBYTE b = (color & 0xF) * 17;
        Write(fh, &r, 1);
        Write(fh, &g, 1);
        Write(fh, &b, 1);
    }
    if ((colors * 3) & 1) Write(fh, &zero, 1);  /* Pad to even */

    /* Write BODY chunk - interleaved by row for proper ILBM format */
    Write(fh, "BODY", 4);
    write_long(fh, bodysize);

    if (interleaved) {
        /* Interleaved bitmap - memory has [P0R0][P1R0][P0R1][P1R1]...
           mem_rowbytes = rowbytes * depth (all planes per row)
           We can write directly since it's already in IFF row format */
        UBYTE *base = (UBYTE *)bm->Planes[0];
        for (row = 0; row < height; row++) {
            Write(fh, base + (row * mem_rowbytes), mem_rowbytes);
        }
    } else {
        /* Non-interleaved bitmap - each plane stored contiguously */
        for (row = 0; row < height; row++) {
            for (p = 0; p < depth; p++) {
                UBYTE *plane_base = (UBYTE *)bm->Planes[p];
                Write(fh, plane_base + (row * rowbytes), rowbytes);
            }
        }
    }

    Close(fh);
    UnlockPubScreen(NULL, screen);

    send_all(sock, "OK\n", 3);
    print("Screenshot: ");
    print(path);
    print("\n");
}

static void handle_client(int client_sock)
{
    static char cmd[MAX_CMD_LEN];
    static char result[MAX_RESULT_LEN];
    static char temp_result[] = "T:claude_result.tmp";
    int cmd_len, result_len;

    /* Receive command */
    cmd_len = recv_line(client_sock, cmd, MAX_CMD_LEN);
    if (cmd_len <= 0) {
        send_all(client_sock, "ERROR: No command received\n", 27);
        return;
    }

    /* Check for UPLOAD command */
    if (cmd_len >= 7 && cmd[0]=='U' && cmd[1]=='P' && cmd[2]=='L' &&
        cmd[3]=='O' && cmd[4]=='A' && cmd[5]=='D' && cmd[6]==' ') {
        handle_upload(client_sock, cmd);
        return;
    }

    /* Check for DOWNLOAD command */
    if (cmd_len >= 9 && cmd[0]=='D' && cmd[1]=='O' && cmd[2]=='W' &&
        cmd[3]=='N' && cmd[4]=='L' && cmd[5]=='O' && cmd[6]=='A' &&
        cmd[7]=='D' && cmd[8]==' ') {
        handle_download(client_sock, cmd);
        return;
    }

    /* Check for DELETE command */
    if (cmd_len >= 7 && cmd[0]=='D' && cmd[1]=='E' && cmd[2]=='L' &&
        cmd[3]=='E' && cmd[4]=='T' && cmd[5]=='E' && cmd[6]==' ') {
        handle_delete(client_sock, cmd);
        return;
    }

    /* Check for SCREENSHOT command */
    if (cmd_len >= 11 && cmd[0]=='S' && cmd[1]=='C' && cmd[2]=='R' &&
        cmd[3]=='E' && cmd[4]=='E' && cmd[5]=='N' && cmd[6]=='S' &&
        cmd[7]=='H' && cmd[8]=='O' && cmd[9]=='T' && cmd[10]==' ') {
        handle_screenshot(client_sock, cmd);
        return;
    }

    print("Run: ");
    print(cmd);
    print("\n");

    /* Execute command */
    execute_to_file(cmd, temp_result);

    /* Read result and send back */
    result_len = read_file(temp_result, result, MAX_RESULT_LEN);
    if (result_len > 0) {
        send_all(client_sock, result, result_len);
    }
    send_all(client_sock, "\n", 1);

    /* Clean up temp file */
    DeleteFile((STRPTR)temp_result);

    print("Done\n");
}

static void run_network_mode(int port)
{
    int server_sock, client_sock;
    struct sockaddr_in server_addr, client_addr;
    LONG addr_len = sizeof(client_addr);
    int optval = 1;
    char portstr[16];

    /* Open bsdsocket.library */
    SocketBase = OpenLibrary("bsdsocket.library", 4);
    if (!SocketBase) {
        print("ERROR: Cannot open bsdsocket.library\n");
        print("Make sure TCP/IP stack is running\n");
        return;
    }

    /* Create socket */
    server_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_sock < 0) {
        print("ERROR: Cannot create socket\n");
        CloseLibrary(SocketBase);
        return;
    }

    /* Set socket options */
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    /* Bind to port */
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port);

    if (bind(server_sock, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        print("ERROR: Cannot bind to port\n");
        CloseSocket(server_sock);
        CloseLibrary(SocketBase);
        return;
    }

    /* Listen */
    if (listen(server_sock, 5) < 0) {
        print("ERROR: Cannot listen\n");
        CloseSocket(server_sock);
        CloseLibrary(SocketBase);
        return;
    }

    /* Convert port to string for display */
    {
        int p = port, i = 0;
        char tmp[16];
        if (p == 0) { portstr[0] = '0'; portstr[1] = 0; }
        else {
            while (p > 0) { tmp[i++] = '0' + (p % 10); p /= 10; }
            p = 0;
            while (i > 0) portstr[p++] = tmp[--i];
            portstr[p] = 0;
        }
    }

    print("Mode: Network\n");
    print_local_ip();
    print("  Port:       ");
    print(portstr);
    print("\n\nWaiting for connections...\n");
    print("Ctrl-C to stop\n\n");

    /* Main accept loop */
    for (;;) {
        /* Check for Ctrl-C - use non-blocking check */
        if (SetSignal(0L, 0L) & SIGBREAKF_CTRL_C)
            break;

        /* Accept connection (this blocks) */
        client_sock = accept(server_sock, (struct sockaddr *)&client_addr, (LONG *)&addr_len);
        if (client_sock < 0) {
            /* Check if interrupted */
            if (SetSignal(0L, 0L) & SIGBREAKF_CTRL_C)
                break;
            continue;
        }

        print("Client connected\n");

        /* A client that stops sending (e.g. it gave up on a slow UPLOAD) must not
           leave the daemon waiting in recv() forever: after RECV_TIMEOUT_S
           without data, recv() fails and the request is dropped. */
        {
            struct timeval tv;
            tv.tv_sec = RECV_TIMEOUT_S;
            tv.tv_usec = 0;
            setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        }
        handle_client(client_sock);
        CloseSocket(client_sock);
        print("Client disconnected\n\n");
    }

    CloseSocket(server_sock);
    CloseLibrary(SocketBase);
    SocketBase = NULL;

    /* Close graphics libraries if opened */
    if (GfxBase) {
        CloseLibrary((struct Library *)GfxBase);
        GfxBase = NULL;
    }
    if (IntuitionBase) {
        CloseLibrary((struct Library *)IntuitionBase);
        IntuitionBase = NULL;
    }
}

/* ============ MAIN ============ */

static void show_help(void)
{
    print("\nAmiga Bridge v" VERSION " - Remote Development Daemon\n");
    print("================================================\n\n");
    print("This daemon allows Claude Code to execute commands on your\n");
    print("Amiga remotely. It supports two modes of operation:\n\n");
    print("USAGE:\n");
    print("  bridge -f [path]   File mode\n");
    print("  bridge -n [port]   Network mode\n");
    print("  bridge -help       Show this help\n\n");
    print("OPTIONS:\n");
    print("  -f [path]  File mode - polls for command files\n");
    print("             Default path: SHARED:\n");
    print("             Files: cmd.txt, result.txt, status.txt\n\n");
    print("  -n [port]  Network mode - listens for TCP connections\n");
    print("             Default port: 7890\n");
    print("             Requires bsdsocket.library (TCP/IP stack)\n\n");
    print("  -help      Display this help message\n");
    print("  -h         Display this help message\n\n");
    print("EXAMPLES:\n");
    print("  bridge -f              File mode, uses SHARED:\n");
    print("  bridge -f RAM:         File mode, uses RAM:\n");
    print("  bridge -f DH0:bridge/  File mode, custom path\n");
    print("  bridge -n              Network mode, port 7890\n");
    print("  bridge -n 8000         Network mode, port 8000\n\n");
    print("Press Ctrl-C to stop the daemon.\n\n");
}

static void setup_paths(void)
{
    scopy(cmd_file, path_prefix);
    scat(cmd_file, "cmd.txt");

    scopy(result_file, path_prefix);
    scat(result_file, "result.txt");

    scopy(status_file, path_prefix);
    scat(status_file, "status.txt");
}

int main(int argc, char **argv)
{
    int mode = 0;  /* 0 = none, 1 = file, 2 = network */
    int port = DEFAULT_PORT;
    int i;

    console = Output();

    /* Parse arguments */
    for (i = 1; i < argc; i++) {
        if (scmp(argv[i], "-n") == 0) {
            mode = 2;  /* network */
            if (i + 1 < argc && argv[i+1][0] != '-') {
                port = atoi_simple(argv[++i]);
                if (port <= 0 || port > 65535) port = DEFAULT_PORT;
            }
        }
        else if (scmp(argv[i], "-f") == 0) {
            mode = 1;  /* file */
            if (i + 1 < argc && argv[i+1][0] != '-') {
                scopy(path_prefix, argv[++i]);
                /* Ensure trailing colon or slash */
                int len = slen(path_prefix);
                if (len > 0 && path_prefix[len-1] != ':' && path_prefix[len-1] != '/') {
                    path_prefix[len] = ':';
                    path_prefix[len+1] = 0;
                }
            }
        }
        else if (scmp(argv[i], "-help") == 0 || scmp(argv[i], "-h") == 0 ||
                 scmp(argv[i], "?") == 0 || scmp(argv[i], "-?") == 0) {
            show_help();
            return 0;
        }
    }

    /* Require a mode to be specified */
    if (mode == 0) {
        print("Amiga Bridge v" VERSION "\n\n");
        print("Error: Please specify a mode (-f or -n)\n\n");
        print("  bridge -f   File mode (for emulators)\n");
        print("  bridge -n   Network mode (for real Amigas)\n\n");
        print("Use 'bridge -help' for more information.\n");
        return 5;
    }

    print("Amiga Bridge v" VERSION "\n");

    if (mode == 2) {
        run_network_mode(port);
    } else {
        setup_paths();
        run_file_mode();
    }

    print("Stopped.\n");
    return 0;
}
