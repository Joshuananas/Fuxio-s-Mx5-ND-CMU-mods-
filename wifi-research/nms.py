import dbus, sys
bus = dbus.bus.BusConnection("tcp:host=10.77.0.10,port=3000")
o = bus.get_object("com.jci.nms", "/com/jci/nms")
i = dbus.Interface(o, "com.jci.nms")
cmd = sys.argv[1]
if cmd == "names":
    o2 = bus.get_object("org.freedesktop.DBus", "/org/freedesktop/DBus")
    print([n for n in o2.ListNames() if "nms" in n])
elif cmd == "mode":
    print("mode:", i.WIFI_GetMode(int(sys.argv[2])))
elif cmd == "getcreds":
    print("creds:", i.AP_WIFI_GetCredentials())
elif cmd == "getwpa":
    print("wpa:", i.AP_GetWpaProfile())
elif cmd == "setmode":
    print("ret:", i.WIFI_SetMode(int(sys.argv[2]), int(sys.argv[3])))
elif cmd == "accstate":
    print("ret:", i.AP_WIFI_SetAccState(int(sys.argv[2]), int(sys.argv[3])))
elif cmd == "selprof":
    print("ret:", i.AP_SelectProfile(int(sys.argv[2])))
elif cmd == "setwpa":
    ssid = sys.argv[2]; psk = sys.argv[3]
    chan = int(sys.argv[4]) if len(sys.argv) > 4 else 6
    prof = (dbus.Struct((ssid, dbus.UInt32(103), dbus.UInt32(chan), dbus.UInt32(5), dbus.UInt32(5))),
            dbus.Struct((dbus.Int32(2), psk)))
    print("ret:", i.AP_SetWpaProfile(prof))
elif cmd == "setifc":
    p = dbus.Struct((sys.argv[3], sys.argv[4], sys.argv[5], sys.argv[6], sys.argv[7], sys.argv[8],
                     dbus.Int32(int(sys.argv[9])), dbus.Int32(int(sys.argv[10]))))
    print("ret:", i.SetInterfaceParams(int(sys.argv[2]), p, 0))
elif cmd == "getifc":
    print(i.GetInterfaceParams(int(sys.argv[2])))
else:
    print("cmds: names|mode IFC|getcreds|getwpa|setmode IFC M|accstate IFC S|selprof N|setwpa SSID PSK [CH]|setifc IFC name ip mask d1 d2 gw stype up|getifc IFC")
