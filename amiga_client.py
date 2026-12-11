#!/usr/bin/env python3
"""
Amiga Network Client - Sends commands to ClaudeDaemon over TCP/IP
"""

import socket
import sys
import os
import struct

# Optional PIL for image conversion
try:
    from PIL import Image
    HAS_PIL = True
except ImportError:
    HAS_PIL = False

DEFAULT_HOST = os.environ.get('AMIGA_HOST', '192.168.1.94')
DEFAULT_PORT = int(os.environ.get('AMIGA_PORT', '7890'))
DEFAULT_TIMEOUT = 30

def send_command(cmd, host=DEFAULT_HOST, port=DEFAULT_PORT, timeout=DEFAULT_TIMEOUT):
    """Send a command to the Amiga daemon and return the result."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((host, port))
        s.send((cmd + '\n').encode('iso-8859-1'))

        # Receive all data
        chunks = []
        while True:
            try:
                chunk = s.recv(4096)
                if not chunk:
                    break
                chunks.append(chunk)
            except socket.timeout:
                break

        s.close()
        return b''.join(chunks).decode('iso-8859-1').strip()
    except ConnectionRefusedError:
        return f"ERROR: Connection refused to {host}:{port}"
    except socket.timeout:
        return f"ERROR: Connection timed out"
    except Exception as e:
        return f"ERROR: {e}"


def upload_file(local_path, amiga_path, host=DEFAULT_HOST, port=DEFAULT_PORT, timeout=60):
    """Upload a file to the Amiga via the daemon."""
    try:
        with open(local_path, 'rb') as f:
            data = f.read()

        size = len(data)
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((host, port))

        # Send UPLOAD command
        cmd = f'UPLOAD {amiga_path} {size}\n'
        s.send(cmd.encode('iso-8859-1'))

        # Send binary data
        s.sendall(data)

        # Receive response
        response = s.recv(1024).decode('iso-8859-1').strip()
        s.close()
        return response
    except FileNotFoundError:
        return f"ERROR: Local file not found: {local_path}"
    except ConnectionRefusedError:
        return f"ERROR: Connection refused to {host}:{port}"
    except socket.timeout:
        return f"ERROR: Connection timed out"
    except Exception as e:
        return f"ERROR: {e}"


def download_file(amiga_path, local_path, host=DEFAULT_HOST, port=DEFAULT_PORT, timeout=60):
    """Download a file from the Amiga via the daemon."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((host, port))

        # Send DOWNLOAD command
        cmd = f'DOWNLOAD {amiga_path}\n'
        s.send(cmd.encode('iso-8859-1'))

        # Receive header line (OK <size> or ERROR: <message>)
        header = b''
        while not header.endswith(b'\n'):
            chunk = s.recv(1)
            if not chunk:
                s.close()
                return "ERROR: Connection closed"
            header += chunk

        header_str = header.decode('iso-8859-1').strip()

        if header_str.startswith('ERROR:'):
            s.close()
            return header_str

        if not header_str.startswith('OK '):
            s.close()
            return f"ERROR: Unexpected response: {header_str}"

        # Parse size
        size = int(header_str[3:])

        # Receive exact number of bytes
        data = b''
        remaining = size
        while remaining > 0:
            chunk = s.recv(min(remaining, 8192))
            if not chunk:
                s.close()
                return "ERROR: Connection closed during transfer"
            data += chunk
            remaining -= len(chunk)

        s.close()

        # Write to local file
        with open(local_path, 'wb') as f:
            f.write(data)

        return f"OK ({size} bytes)"
    except ConnectionRefusedError:
        return f"ERROR: Connection refused to {host}:{port}"
    except socket.timeout:
        return f"ERROR: Connection timed out"
    except Exception as e:
        return f"ERROR: {e}"


def delete_file(amiga_path, host=DEFAULT_HOST, port=DEFAULT_PORT, timeout=30):
    """Delete a file on the Amiga via the daemon."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((host, port))

        # Send DELETE command
        cmd = f'DELETE {amiga_path}\n'
        s.send(cmd.encode('iso-8859-1'))

        # Receive response
        response = s.recv(1024).decode('iso-8859-1').strip()
        s.close()
        return response
    except ConnectionRefusedError:
        return f"ERROR: Connection refused to {host}:{port}"
    except socket.timeout:
        return f"ERROR: Connection timed out"
    except Exception as e:
        return f"ERROR: {e}"


def convert_iff_to_png(iff_path, png_path=None):
    """Convert IFF ILBM file to PNG format."""
    if not HAS_PIL:
        return "ERROR: PIL/Pillow not installed. Run: pip install Pillow"

    if png_path is None:
        png_path = os.path.splitext(iff_path)[0] + '.png'

    try:
        with open(iff_path, 'rb') as f:
            data = f.read()

        # Parse IFF structure
        if data[0:4] != b'FORM':
            return "ERROR: Not a valid IFF file"

        form_size = struct.unpack('>I', data[4:8])[0]
        if data[8:12] != b'ILBM':
            return "ERROR: Not an ILBM file"

        # Find chunks
        pos = 12
        bmhd = None
        cmap = None
        body = None

        while pos < len(data) - 8:
            chunk_id = data[pos:pos+4]
            chunk_size = struct.unpack('>I', data[pos+4:pos+8])[0]
            chunk_data = data[pos+8:pos+8+chunk_size]

            if chunk_id == b'BMHD':
                bmhd = chunk_data
            elif chunk_id == b'CMAP':
                cmap = chunk_data
            elif chunk_id == b'BODY':
                body = chunk_data

            # Chunks are word-aligned
            pos += 8 + chunk_size
            if chunk_size & 1:
                pos += 1

        if not bmhd or not body:
            return "ERROR: Missing BMHD or BODY chunk"

        # Parse BMHD
        width = struct.unpack('>H', bmhd[0:2])[0]
        height = struct.unpack('>H', bmhd[2:4])[0]
        num_planes = bmhd[8]
        compression = bmhd[10]

        if compression != 0:
            return "ERROR: Compressed ILBM not supported (yet)"

        # Calculate row bytes (word-aligned)
        row_bytes = ((width + 15) // 16) * 2

        # Build palette
        palette = []
        if cmap:
            for i in range(0, len(cmap), 3):
                palette.extend([cmap[i], cmap[i+1], cmap[i+2]])
        else:
            # Default grayscale palette
            for i in range(1 << num_planes):
                v = i * 255 // ((1 << num_planes) - 1)
                palette.extend([v, v, v])

        # Pad palette to 256 colors
        while len(palette) < 768:
            palette.extend([0, 0, 0])

        # Convert planar to chunky
        pixels = bytearray(width * height)

        body_pos = 0
        for y in range(height):
            for plane in range(num_planes):
                plane_row = body[body_pos:body_pos + row_bytes]
                body_pos += row_bytes

                for x in range(width):
                    byte_idx = x // 8
                    bit_idx = 7 - (x % 8)
                    if byte_idx < len(plane_row):
                        bit = (plane_row[byte_idx] >> bit_idx) & 1
                        pixels[y * width + x] |= (bit << plane)

        # Create PIL image
        img = Image.new('P', (width, height))
        img.putpalette(palette)
        img.putdata(pixels)
        img.save(png_path, 'PNG')

        return f"OK - Converted to {png_path}"

    except Exception as e:
        return f"ERROR: {e}"


def screenshot(local_path, host=DEFAULT_HOST, port=DEFAULT_PORT, timeout=60, cleanup=True):
    """Take a screenshot on the Amiga and download it. Auto-converts to PNG if path ends in .png"""
    # Use a temp path on Amiga
    amiga_path = "T:screenshot.iff"

    # Check if user wants PNG output
    want_png = local_path.lower().endswith('.png')
    if want_png:
        iff_path = os.path.splitext(local_path)[0] + '.iff'
    else:
        iff_path = local_path

    try:
        # Send SCREENSHOT command
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(timeout)
        s.connect((host, port))

        cmd = f'SCREENSHOT {amiga_path}\n'
        s.send(cmd.encode('iso-8859-1'))

        # Receive response
        response = s.recv(1024).decode('iso-8859-1').strip()
        s.close()

        if not response.startswith('OK'):
            return response

        # Download the screenshot
        result = download_file(amiga_path, iff_path, host, port, timeout)
        if not result.startswith('OK'):
            return result

        # Clean up remote file
        if cleanup:
            delete_file(amiga_path, host, port)

        # Convert to PNG if requested
        if want_png:
            convert_result = convert_iff_to_png(iff_path, local_path)
            if convert_result.startswith('OK'):
                os.remove(iff_path)  # Remove temp IFF file
                return f"OK - Screenshot saved to {local_path}"
            else:
                return convert_result

        return f"OK - Screenshot saved to {local_path}"
    except ConnectionRefusedError:
        return f"ERROR: Connection refused to {host}:{port}"
    except socket.timeout:
        return f"ERROR: Connection timed out"
    except Exception as e:
        return f"ERROR: {e}"


def main():
    if len(sys.argv) < 2:
        print("Amiga Network Client")
        print(f"Usage: {sys.argv[0]} <command>")
        print(f"       {sys.argv[0]} --upload <local_path> <amiga_path>")
        print(f"       {sys.argv[0]} --download <amiga_path> <local_path>")
        print(f"       {sys.argv[0]} --delete <amiga_path>")
        print(f"       {sys.argv[0]} --screenshot <local_path>")
        print(f"       {sys.argv[0]} --convert <iff_file> [png_file]")
        print(f"       {sys.argv[0]} -h <host> -p <port> <command>")
        print(f"\nCurrent target: {DEFAULT_HOST}:{DEFAULT_PORT}")
        print("\nEnvironment variables:")
        print("  AMIGA_HOST - Amiga IP address")
        print("  AMIGA_PORT - Daemon port")
        print("\nExamples:")
        print(f"  {sys.argv[0]} version")
        print(f"  {sys.argv[0]} \"dir SYS:\"")
        print(f"  {sys.argv[0]} avail")
        print(f"  {sys.argv[0]} --upload bin/test Development:claude-daemon/test")
        print(f"  {sys.argv[0]} --download Development:claude-daemon/test local_test")
        print(f"  {sys.argv[0]} --delete Development:claude-daemon/oldfile")
        print(f"  {sys.argv[0]} --screenshot screen.iff   # saves as IFF")
        print(f"  {sys.argv[0]} --screenshot screen.png   # auto-converts to PNG")
        print(f"  {sys.argv[0]} --convert screen.iff      # converts to screen.png")
        sys.exit(0)

    host = DEFAULT_HOST
    port = DEFAULT_PORT
    cmd_start = 1
    upload_mode = False
    download_mode = False
    delete_mode = False
    screenshot_mode = False
    convert_mode = False
    local_path = None
    amiga_path = None
    png_path = None

    # Parse optional host/port and --upload/--download/--delete/--screenshot/--convert
    i = 1
    while i < len(sys.argv):
        if sys.argv[i] == '-h' and i + 1 < len(sys.argv):
            host = sys.argv[i + 1]
            i += 2
        elif sys.argv[i] == '-p' and i + 1 < len(sys.argv):
            port = int(sys.argv[i + 1])
            i += 2
        elif sys.argv[i] == '--upload' and i + 2 < len(sys.argv):
            upload_mode = True
            local_path = sys.argv[i + 1]
            amiga_path = sys.argv[i + 2]
            i += 3
        elif sys.argv[i] == '--download' and i + 2 < len(sys.argv):
            download_mode = True
            amiga_path = sys.argv[i + 1]
            local_path = sys.argv[i + 2]
            i += 3
        elif sys.argv[i] == '--delete' and i + 1 < len(sys.argv):
            delete_mode = True
            amiga_path = sys.argv[i + 1]
            i += 2
        elif sys.argv[i] == '--screenshot' and i + 1 < len(sys.argv):
            screenshot_mode = True
            local_path = sys.argv[i + 1]
            i += 2
        elif sys.argv[i] == '--convert' and i + 1 < len(sys.argv):
            convert_mode = True
            local_path = sys.argv[i + 1]
            if i + 2 < len(sys.argv) and not sys.argv[i + 2].startswith('-'):
                png_path = sys.argv[i + 2]
                i += 3
            else:
                i += 2
        else:
            cmd_start = i
            break

    if upload_mode:
        result = upload_file(local_path, amiga_path, host, port)
        print(result)
    elif download_mode:
        result = download_file(amiga_path, local_path, host, port)
        print(result)
    elif delete_mode:
        result = delete_file(amiga_path, host, port)
        print(result)
    elif screenshot_mode:
        result = screenshot(local_path, host, port)
        print(result)
    elif convert_mode:
        result = convert_iff_to_png(local_path, png_path)
        print(result)
    else:
        # Join remaining args as command
        cmd = ' '.join(sys.argv[cmd_start:])
        result = send_command(cmd, host, port)
        print(result)

if __name__ == '__main__':
    main()
