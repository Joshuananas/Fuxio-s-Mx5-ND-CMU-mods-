#!/bin/sh
tcpdump -i wlan0 -nn -c 60 port 5288 -w /tmp/aa.pcap 2>/dev/null
tcpdump -r /tmp/aa.pcap -nn
