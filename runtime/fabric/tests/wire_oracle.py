"""Independent struct/zlib golden vector against compiled C encoder."""
import struct, subprocess, sys, zlib
p=bytes([0,1,2,255,128])
# ESPL baseline bytes 0..35, including zero fragment index and count one.
header=struct.pack("<4sBBBBHHIIIHHIHH",b"ESPL",0,0,0x84,0,1,100,0x12345678,3,2,1,len(p),0xaabbccdd,0,1)
assert len(header)==36
expected=header+struct.pack("<I",zlib.crc32(header+p))+p+bytes(1024-40-len(p))
got=bytes.fromhex(subprocess.check_output([sys.argv[1],"--vector"],text=True).strip())
assert got==expected,(got[:45].hex(),expected[:45].hex())
assert zlib.crc32(b"123456789")==0xcbf43926
print("PASS independent ESPL v0 memory namespace golden vector:",expected[:45].hex())
