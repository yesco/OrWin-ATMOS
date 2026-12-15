import os
import struct

def check_oaq_size(filename):
    file_size = os.path.getsize(filename)
    num_integers = file_size // 4
    
    total_bytes = 0
    with open(filename, "rb") as f:
        for _ in range(num_integers):
            raw_bytes = f.read(4)
            if not raw_bytes: break
            val = struct.unpack("<I", raw_bytes)[0]
            
            # OAQ layout boundaries, as OAQ() in oaq.c encodes them
            if val <= 127 or val == 0xFFFF:
                total_bytes += 1  # OAQ-7, and -1 (0xff)
            elif val <= 28671:
                total_bytes += 2  # OAQ-15: hi <= 0x6f, first byte 0x80..0xef
            elif 0xFF00 <= val <= 0xFFFE:
                total_bytes += 2  # 0xfe xx: -256 .. -2
            elif val <= 65535:
                total_bytes += 3  # 0xf0 hi lo
            else:
                total_bytes += 5  # OAQ-32 bit Escape Path

    reduction = (1 - (total_bytes / file_size)) * 100
    print(f"Dataset: {filename}")
    print(f"  -> Raw Data Size: {file_size // 1024} KB")
    print(f"  -> OAQ Wire Size: {total_bytes // 1024} KB")
    print(f"  -> Space Savings: {reduction:.2f}%\n")

check_oaq_size("uniform.bin")
check_oaq_size("clustered.bin")
check_oaq_size("zipfian.bin")
