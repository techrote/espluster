"""Real pyserial API exercised on a software-only loopback; no COM device opened."""
import serial,time
s=serial.serial_for_url("loop://",baudrate=115200,timeout=0.1,write_timeout=1)
try:
    data=b"IDENT3 0123456789abcdef\n"
    assert s.write(data)==len(data)
    assert s.read(len(data))==data
finally:s.close()
print("PASS pyserial 3.5 loopback; no physical serial port used")
