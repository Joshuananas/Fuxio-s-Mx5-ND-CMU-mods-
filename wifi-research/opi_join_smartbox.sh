#!/bin/sh
# Temporarily move wlan1 from Freebox to the smartBox AP (single-client box!
# phone Wi-Fi must be off while this runs). Revert: wpa_cli select_network 0
W=/sbin/wpa_cli
$W -i wlan1 status | grep -q smartBox && { echo ALREADY_ON_SMARTBOX; exit 0; }
ID=$(sudo $W -i wlan1 add_network | tail -1)
sudo $W -i wlan1 set_network "$ID" ssid '"smartBox-B3F7"'
sudo $W -i wlan1 set_network "$ID" psk '"88888888"'
sudo $W -i wlan1 set_network "$ID" key_mgmt WPA-PSK
sudo $W -i wlan1 select_network "$ID"
sleep 8
sudo $W -i wlan1 status
ip -o addr show wlan1
echo "NET_ID=$ID"
