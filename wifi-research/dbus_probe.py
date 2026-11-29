import socket, time
s = socket.create_connection(("10.77.0.10", 3000), 10)
s.sendall(b"\x00AUTH ANONYMOUS 6f7069636c69656e74\r\n")
time.sleep(1)
try:
    print(s.recv(500))
except Exception as e:
    print("recv err:", e)
s.close()
