import dbus, sys
bus = dbus.bus.BusConnection("tcp:host=10.77.0.10,port=3000")
o = bus.get_object("com.jci.blm_nms", "/com/jci/blm_nms")
i = dbus.Interface(o, "com.jci.blm_nms")
cmd = sys.argv[1]
if cmd == "gethost":
    s = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    print(i.AP_GetHostConfig(s))
elif cmd == "sethost":
    # (ssib) ssid, pass, secSettings(0=OPEN,1=WEP,2=WPA), hidden
    ssid = sys.argv[2]; psk = sys.argv[3]
    sec = int(sys.argv[4]) if len(sys.argv) > 4 else 2
    hid = (sys.argv[5] == "1") if len(sys.argv) > 5 else False
    print("ret:", i.AP_SetHostConfig(dbus.Struct((ssid, psk, dbus.Int32(sec), dbus.Boolean(hid)))))
elif cmd == "selconf":
    print("ret:", i.AP_SelectConfiguration(int(sys.argv[2])))
elif cmd == "getconf":
    print(i.AP_GetSelectedConfiguration())
elif cmd == "setmode":
    print("ret:", i.WIFI_SetMode(int(sys.argv[2]), int(sys.argv[3])))
elif cmd == "mode":
    print(i.WIFI_GetMode(int(sys.argv[2])))
else:
    print("cmds: gethost|sethost SSID PSK [CH] [HID]|selconf N|getconf|setmode IFC M|mode IFC")
