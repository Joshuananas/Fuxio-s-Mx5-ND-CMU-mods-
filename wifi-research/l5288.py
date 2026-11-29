import socket
s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("0.0.0.0", 5288))
s.listen(5)
f = open("/tmp/tcp5288.log", "ab")
while True:
    c, a = s.accept()
    f.write(("conn from %s:%d\n" % a).encode())
    f.flush()
    try:
        c.settimeout(5)
        d = c.recv(4096)
        f.write(b"data: " + d[:64] + b"\n")
        f.flush()
    except Exception as e:
        f.write(("err %s\n" % e).encode())
        f.flush()
    c.close()
