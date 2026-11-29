import sys
src = sys.argv[1]
dst = sys.argv[2]
s = open(src).read()
repl = {
    'ssid = "aa-proxy"': 'ssid = "OPI-CMU"',
    'wpa_passphrase = "aa-proxy"': 'wpa_passphrase = "l6QsAG64Bp3a"',
    'enable_companion_bt = true': 'enable_companion_bt = false',
    'advertise = true': 'advertise = false',
    'wlan_subnet = "10.0.0"': 'wlan_subnet = "10.77.0"',
    'webserver = "0.0.0.0:80"': 'webserver = "0.0.0.0:8088"',
    'logfile = "/var/log/aa-proxy-rs.log"': 'logfile = "/tmp/aa-proxy-rs.log"',
    'connect = "00:00:00:00:00:00"': 'connect = ""',
}
for k, v in repl.items():
    assert k in s, k
    s = s.replace(k, v)
open(dst, 'w').write(s)
print('done')
