# Wi-Fi research — native wireless Android Auto without a dongle

## Goal
Use the CMU's built-in Wi-Fi chip as the transport for wireless
Android Auto, replacing an external AA-wireless dongle.

## What we know (74.00.324)
- Linux-based CMU (JCI/Visteon, Gen 6 Mazda Connect)
- wlan0 exists; in stock it runs as an ACCESS POINT (hostapd)
- Firmware ships wpa_supplicant, hostapd, sshd (OpenSSH 5.9), iptables
- aap_service is the daemon that speaks the AA protocol (oem-aa-mod
  already shims it via LD_PRELOAD for GAL 1.6 / HUD)
- oem-aa-mod libpatch.conf already has bt_pairing_* options
- /data_persist/ survives reboots (our BACKUP_ROOT)

## OpenCMU prior art (read before writing anything)
- tweaks/74-earlier-wifi-init : bounded wait for wlan0 before start_wifi.sh
- tweaks/75-enable-ssh      : key-only SSH for on-device debugging
- tweaks/76-enable-wifi-client : client mode w/ wpa_supplicant + DHCP
- tweaks/60-startup-hook    : boot.d runtime all of the above need

## Theoretical path
1. wlan0 AP (hostapd) + DHCP (dnsmasq/udhcpd) — the AP SSID the phone joins
2. Route/BT pairing bootstrap so the phone discovers the AA service
3. aap_service accepting an IP transport session instead of USB
4. oem-aa-mod shims may need to advertise wireless capability

## Open questions
- Does aap_service already listen on a TCP port, or USB-only?
- Which process owns hostapd config in stock? (/jci/scripts/start_wifi.sh)
- Does wireless AA need a specific probe-response / BT handshake first?
- Power draw / coexistence with CarPlay service

## Safety
Everything on this branch is EXPERIMENTAL. Nothing ships to main until
tested on the bench unit. Reversibility rules apply (backup + surgical revert).

## OPI bench (Orange Pi PC Plus) — 2026-11-24
Role: remote access probe / test bench to reach the CMU over Wi-Fi and
run analysis + modifications. Stays a bench tool, not a car install.

- Host: `orangepipcplus`, Armbian 26.11 (Debian trixie), kernel
  6.18.64-current-sunxi (updated, 0 pending pkgs), armv7l Allwinner H3
- Access: `ssh opi` = fuxio@192.168.1.47, key `~/.ssh/id_ed25519_opi`
  (Host `opi` added to .ssh/config). Dashboard :8080 (admin + token in
  /opt/opi-dash/.token). sudo -n works.
- Radios: ONE physical chip RTL8189FTV (SDIO 024C:F179, driver rtl8189fs,
  in-kernel). Exposed as 2 virtual phys: phy0=wlan0, phy1=wlan1, both
  support AP + managed + P2P. **2.4 GHz ONLY (ch 1-14), no 5 GHz** —
  hardware limit; would need a USB dongle (RTL8812BU/MT7612U).
- Single radio => STA+AP must share the same channel; throughput halved.
- Netplan: end0 = DHCP + static 192.168.70.1/24 (CMU direct side,
  use-routes:false so NO default route by design). enx000ec604e8cc
  (USB-eth) = 192.168.60.2/24 LAN side. Internet via
  `sudo ip route add default via <gw>` manually, or wlan1 client.
- Installed: nmap, tcpdump, iw, wireless-tools, hostapd, dnsmasq
  (last two inactive until AP config applied).
- nftables: forward rules exist for end0->wlan* and enx->VPN tunnels
  (ca/be/ch/fr/lu WireGuard ifaces; `ch` tunnel 10.4.175.15 exists).
- opi-dash (/opt/opi-dash/app.py) already has forms for: wlan1 Wi-Fi
  client, wlan0 AP (OPI-CMU @ 10.77.0.1), LAN/end0 static IPs, services.
- Other: `~/srv` script SSHs to the AI server (x86, MAC 24:05:0f:f6:47:83)
  via wlan1 on the 10.11.39.x hotspot. .devin-server present.

### Wireless-only operation (achieved 2026-11-24)
- wlan1 joined `Freebox-382709` (WPA2, ch 12) via **WPS PBC**:
  wpa_supplicant on /etc/wpa_supplicant/wpa_supplicant-wlan1.conf
  (ctrl_interface + update_config=1), `wpa_cli wps_pbc`, save_config,
  `systemctl enable wpa_supplicant@wlan1` -> auto-reconnect at boot.
- wlan1 IP 192.168.1.101 (MAC 12:81:40:3f:a7:80), DHCP via
  /etc/systemd/network/25-wlan1.network, default route metric 600.
  `ssh opi-wifi` = 192.168.1.101 (added to .ssh/config).
- Ethernet fully unplugged: OPI is now wireless-only (internet + SSH).
- TODO: reserve .101 for wlan1 MAC in Freebox DHCP.
- nftables fix: input chain now accepts iifname wlan0 + wlan1 (was the
  cause of SSH-blocked-over-wifi). IMPORTANT: /etc/nftables.conf was
  accidentally truncated during the fix and rebuilt from live ruleset
  (48 lines, `nft -f` validated). Original backup: /etc/nftables.conf.bak-gateway.

## USB_wifi package (created 2026-11-24)
`USB_wifi/` — standalone .up package, OpenCMU-derived (MIT), same
conventions as the AIO pack (fw guard, watchdog, rw remount, jci-dialog,
backups in /data_persist/allinone-backups + wifi-created.list).
- boot-hook -> /jci/scripts/stage_gap2.sh (marker opencmu:boot-hook)
- wait-wlan0 -> /jci/scripts/start_wifi.sh before "# Load the WIFI modules"
- RSA key-only sshd (OpenSSH 5.9, no ed25519): key `~/.ssh/id_rsa_cmu`,
  authorized_keys -> /data/opencmu/ssh/, block prepended to sshd_config
- /data/opencmu/boot.d/76-wifi-client.sh: joins OPI-CMU (psk
  l6QsAG64Bp3a), static 10.77.0.10 gw 10.77.0.1
- PC side: `ssh cmu` = root@10.77.0.10 via ProxyJump opi (.ssh/config)
- Syntax-checked with Git Bash sh -n. NOT yet tested on a CMU.
- Conflicts: only ONE .up package per key partition — cannot share the
  stick with USB_tout-en-un/USB_oem-aa-mod (first run.sh wins).

## OPI AP status — CONFIRMED 2026-11-24
OPI-CMU AP on wlan0: hostapd ch11 (= wlan1's channel, single radio),
dnsmasq 10.77.0.1/24, WPA2 psk l6QsAG64Bp3a, hostapd+dnsmasq enabled.
**PC sees the beacon** (BSSID 12:81:40:3f:a5:80 ch11) AND wlan1 stays
associated -> concurrent STA+AP confirmed working on same channel.
- hostapd on ch12 fails: phy regdom stays country 99 (ch12/13 passive).
  Fix exists (echo 0x21 > /proc/net/rtl8189fs/wlan*/chan_plan) but not
  needed while upstream Wi-Fi is on ch 1-11. If the Freebox ever moves
  to ch12/13, hostapd must follow or apply the chan_plan fix at boot.
- wpa_supplicant@wlan1 auto-reconnects after reboot (verified after
  power cycle).
- LF endings: all payload files LF (.gitattributes already enforces).

## Key open question — CMU radio band
Wireless CarPlay/AA typically uses 5 GHz. If the CMU Wi-Fi chip is
5 GHz-only, OPI-as-client is impossible without a USB 5 GHz dongle.
Fallback: CMU joins OPI's 2.4 GHz AP (if CMU chip supports 2.4 GHz —
likely, most combo chips are dual-band). Confirm chip/modes once SSH
access to CMU works (iw list) or from firmware analysis.
