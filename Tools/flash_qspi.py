#!/usr/bin/env python3
"""
flash_qspi.py - Flasheador UART CRC-32 hacia la Flash externa W25Q64JV (0x90000000)
                mediante el Bootloader XIP del STM32H750 Colorimeter 2.0.

Uso:
    python Tools/flash_qspi.py --port COM5 --bin build/App_XIP/STM32H750_Colorimeter_XIP.bin
    python Tools/flash_qspi.py --port COM5 --bin build/App_XIP/STM32H750_Colorimeter_XIP.bin --offset 0x0
"""

import argparse
import os
import struct
import sys
import time
import zlib

try:
    import serial
except ImportError:
    print("[ERROR] Falta el modulo 'pyserial'. Instalalo con: pip install pyserial")
    sys.exit(1)

SYNC_MAGIC = b"QFLH"
CHUNK_SIZE = 4096
MAX_RETRIES = 5


def wait_for_bootloader(ser: serial.Serial, timeout_s: float = 15.0) -> bool:
    print("[1/4] Esperando Bootloader en modo 'QFLH' (presiona RESET en la FK750M1 si ya arranco la App)...")
    deadline = time.time() + timeout_s
    rx_buf = bytearray()

    while time.time() < deadline:
        ser.write(SYNC_MAGIC)
        ser.flush()
        time.sleep(0.15)
        waiting = ser.in_waiting
        if waiting > 0:
            rx_buf.extend(ser.read(waiting))
            if b"RDY!" in rx_buf:
                return True
            if len(rx_buf) > 512:
                rx_buf = rx_buf[-64:]
    return False


def read_exact_tag(ser: serial.Serial, timeout_s: float = 15.0) -> bytes:
    deadline = time.time() + timeout_s
    buf = bytearray()
    while len(buf) < 4 and time.time() < deadline:
        chunk = ser.read(4 - len(buf))
        if chunk:
            buf.extend(chunk)
    return bytes(buf)


def main() -> int:
    parser = argparse.ArgumentParser(description="Graba binario XIP en W25Q64JV via Bootloader UART")
    parser.add_argument("--port", required=True, help="Puerto serial (ej. COM5)")
    parser.add_argument("--baud", type=int, default=115200, help="Baudrate UART (default: 115200)")
    parser.add_argument("--bin", required=True, help="Ruta al archivo .bin de la App XIP")
    parser.add_argument("--offset", type=lambda x: int(x, 0), default=0, help="Offset en W25Q64JV (default: 0x0)")
    args = parser.parse_args()

    if not os.path.isfile(args.bin):
        print(f"[ERROR] No existe el archivo binario: {args.bin}")
        return 1

    with open(args.bin, "rb") as f:
        image = f.read()

    image_size = len(image)
    image_crc = zlib.crc32(image) & 0xFFFFFFFF

    print("============================================================")
    print("  STM32H750 Colorimeter 2.0 - W25Q64JV UART QSPI Flasher")
    print("============================================================")
    print(f"  Puerto  : {args.port} @ {args.baud} bps")
    print(f"  Archivo : {args.bin}")
    print(f"  Tamano  : {image_size:,} bytes ({image_size / 1024.0:.2f} KB)")
    print(f"  Offset  : 0x{args.offset:06X} (XIP 0x{0x90000000 + args.offset:08X})")
    print(f"  CRC-32  : 0x{image_crc:08X}")
    print("============================================================")

    with serial.Serial(args.port, args.baud, timeout=0.2) as ser:
        ser.reset_input_buffer()
        ser.reset_output_buffer()

        if not wait_for_bootloader(ser):
            print("[FAIL] Tiempo agotado esperando respuesta 'RDY!' del Bootloader.")
            return 1

        print("[OK]   Handshake 'RDY!' recibido.")
        print("[2/4] Enviando cabecera y borrando bloques/sectores en W25Q64JV...")

        header = struct.pack("<III", image_size, image_crc, args.offset)
        ser.write(header)
        ser.flush()

        tag = read_exact_tag(ser, timeout_s=30.0)
        if tag != b"ERS!":
            print(f"[FAIL] Error en borrado QSPI (respuesta: {tag!r})")
            return 1

        print("[OK]   Borrado completado ('ERS!').")
        print("[3/4] Transmitiendo y verificando bloques de 4 KB...")

        t0 = time.time()
        offset = 0
        while offset < image_size:
            chunk = image[offset : offset + CHUNK_SIZE]
            chunk_len = len(chunk)
            chunk_crc = zlib.crc32(chunk) & 0xFFFFFFFF
            packet = struct.pack("<I", chunk_len) + chunk + struct.pack("<I", chunk_crc)

            ok = False
            for attempt in range(1, MAX_RETRIES + 1):
                ser.write(packet)
                ser.flush()
                resp = read_exact_tag(ser, timeout_s=10.0)
                if resp == b"ACK!":
                    ok = True
                    break
                elif resp == b"NAK!":
                    print(f"\n[WARN] NAK en offset 0x{offset:06X}, reintento {attempt}/{MAX_RETRIES}...")
                    continue
                else:
                    print(f"\n[FAIL] Respuesta inesperada en 0x{offset:06X}: {resp!r}")
                    return 1

            if not ok:
                print(f"\n[FAIL] Maximo de reintentos excedido en 0x{offset:06X}.")
                return 1

            offset += chunk_len
            pct = (offset * 100.0) / image_size
            elapsed = max(time.time() - t0, 0.001)
            kbps = (offset / 1024.0) / elapsed
            sys.stdout.write(f"\r       Progreso: {pct:5.1f}% ({offset:,}/{image_size:,} B) | {kbps:5.1f} KB/s")
            sys.stdout.flush()

        print()
        print("[4/4] Esperando verificacion CRC-32 global...")
        final_tag = read_exact_tag(ser, timeout_s=10.0)
        if final_tag != b"OK!!":
            print(f"[FAIL] Error en verificacion final (respuesta: {final_tag!r})")
            return 1

        total_s = time.time() - t0
        print(f"[OK]   Imagen grabada y verificada al 100% en {total_s:.2f} s. Bootloader saltando a XIP!")
        return 0


if __name__ == "__main__":
    sys.exit(main())
