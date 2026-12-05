import socket

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)   # a UDP socket
sock.bind(("127.0.0.1", 8125))                            # listen on this machine, port 8125
sock.settimeout(1.0)                                      # wake up every second, so Ctrl+C works

print("Listening for StatsD on 127.0.0.1:8125 (Ctrl+C to stop)")
try:
    while True:
        try:
            data, sender = sock.recvfrom(1500)            # wait for one packet
        except socket.timeout:
            continue                                      # nothing arrived this second: wait again
        print(data.decode())
        print("---")
except KeyboardInterrupt:
    print("Stopped")