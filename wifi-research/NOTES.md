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
- PC side: `ssh cmu` = cmu@10.77.0.10 via ProxyJump opi (.ssh/config).
  The administrative account is `cmu` (UID 0), not `root` on this unit.
  OpenSSH 5.9 requires `PubkeyAcceptedAlgorithms +ssh-rsa`, scoped to Host cmu.
- Shell syntax checked on the OPI with sh -n; boot association and SSH
  command execution now verified on the CMU.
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

## CMU reconnaissance over SSH — 2026-11-24

Observed directly on this bench unit (no AA service restart or AP-mode change):
- SSH works through the OPI as `cmu`, UID 0. Kernel: Linux 3.0.35,
  ARMv7, build dated 2020-01-31.
- The stock CMU INPUT firewall defaults to DROP, has no SSH allow rule,
  and explicitly drops ICMP echo requests. The client runtime now inserts
  only wlan0 TCP/22 and ICMP echo-request exceptions from 10.77.0.1/32
  to 10.77.0.10/32. Its stop action removes those exceptions.
- CMU to OPI probes succeeded but showed second-scale latency; power saving
  is enabled on wlan0. Causality has not been tested; do not assume it is
  the only source of latency.
- Wi-Fi uses wl12xx_driver / wl1271_sdio, SDIO ID 0097:4076.
  `iw list` advertises managed and AP modes. It exposes 2.4 GHz channels;
  the Band 2 section has NO frequencies. 5 GHz is not currently exposed;
  this alone does not establish the exact chip variant or its hardware limits.
- `/usr/bin/aap_service` is running. Its process maps include the existing
  `/data_persist/oem-aa-mod/libpatch-aap_service.so` preload.
- At inspection time, `netstat -lntp` showed no TCP listener owned by
  aap_service. Ports 3722 and 7000 belong to carplayd, not Android Auto.
- The aap_service binary is not USB-only at the compiled-code level:
  strings/symbols include `WiFiAccessory`, `TcpListener`,
  `Starting session with WiFi`, `AAPTransportIface::aap_update_tcp_info`,
  `AAPTransportIface::start`, `CoreController::cc_init` with AAP_WifiInfo,
  and `CCWifiProjection::cc_wifi_init`.
  This is evidence of compiled support, NOT evidence it is enabled or usable.
- The inspected aap_system_attributes.xml has no obvious wireless enable
  setting. Do not infer an undocumented XML toggle from transport symbols.

Research references consulted:
- https://github.com/VitaliyKurokhtin/oem-aa-mod
  Documents per-process preload shims. Its Bluetooth pairing options alone
  do not prove native wireless projection support.
- https://github.com/mrmees/open-android-auto/blob/main/docs/channels/wifi-projection.md
  Community reverse-engineering reference: Bluetooth SDP/RFCOMM bootstrap,
  Wi-Fi credential exchange, then TCP projection. Validate protocol details
  against the firmware and phone; this is not an OEM specification.
- https://support.google.com/androidauto/answer/6348019?hl=en
  Google's supported wireless setup requires a compatible phone with 5 GHz
  Wi-Fi support and a compatible head unit. A 2.4 GHz bench SSH link does
  not establish supported wireless Android Auto operation.

Next experiment to design: identify how Mazda constructs AAP_TransInfo and
AAP_WifiInfo, and where TCP listener initialization is disabled/not requested.
Inspect the call sites and existing preload source before attempting any hook.
Keep the working client-mode SSH access intact; do not switch the CMU to an AP
until a tested fallback access path and rollback are ready.

## Hardware, USB dongle and native initialization — 2026-11-24

Read-only inspection while the user's integrated wireless-AA USB hub was connected:
- `/proc/cpuinfo`: JCI i.MX 6Quad Core CMU Board, ARM Cortex-A9 identifier
  0xc09, two CPU entries exposed (0 and 1). The board name alone does not
  establish four usable cores. MemTotal is 764068 kB; no swap configured.
- Loaded drivers include wl12xx, wl12xx_sdio, mac80211, cfg80211,
  Freescale USB host/gadget components, usb-storage, usbhid, snd_usb_audio,
  asix/usbnet, and galcore. A loaded driver does not prove attached hardware;
  no ASIX Ethernet interface was present in the network inventory.
- Audio cards include aic310x, wl1285q and ALSA loopbacks. The wl1285q audio
  name is not sufficient to identify the exact Wi-Fi chip variant.
- USB bus 1: `1-1` hub 0508:b002, with `1-1.1` 18d1:2d00,
  manufacturer Android, product smartBox, bcdDevice 0310, one vendor-class
  Android Accessory Interface with two endpoints, claimed through usbfs.
  A sibling `1-1.2` is 0424:2530, product Bridge device.
- USB bus 2: hub 0424:2640 with reader 0424:4040, Generic / Ultra Fast
  Media Reader, handled by usb-storage. Observed USB speeds were 480 Mb/s
  link speed, not measured application throughput.
- aap_service PID 2746 had FD 113 open on `/dev/bus/usb/001/011`, matching
  smartBox busnum=1/devnum=11. PID/FD/devnum are snapshot values, not constants.
  The dongle therefore presents the AA session to the CMU as USB AOA;
  its internal Wi-Fi is not exposed as a CMU network interface.
- AOSP confirms 18d1:2d00 is accessory mode without the additional ADB
  interface (2d01). This ID does NOT identify the dongle's real chipset,
  manufacturer or firmware, nor provide a shell into the dongle.
  Reference: https://source.android.com/docs/core/interaction/accessories/aoa

Native initialization evidence:
- sm.conf launches aap_service after devicemanager, with the existing
  libpatch-aap_service.so preload; jciAAPA depends on aap_service.
- The ELF was read into PC memory for static symbol/direct-ARM-call analysis;
  no debugger attachment, binary modification or service restart was used.
- Static direct-call sites in this exact binary:
  - aap_service_create_session -> AAPTransportIface::init -> TcpListener::init.
  - aap_service_start_session -> AAPTransportIface::start.
  - aap_service_session_update_info -> AAPTransportIface::aap_update_tcp_info
    -> TcpListener::init on some paths.
  - initilaize_core_modules -> CoreController::cc_init ->
    CCWifiProjection::cc_wifi_init.
  These are static call relationships, not proof that all paths execute.
- main initializes IPC, and strings describe create-session/update-info
  requests arriving via IPC callbacks. The next target is the producer of
  AAP_CreateSessionReq/AAP_UpdateInfo and the layout/values of transport
  parameters; do not call guessed function addresses or structures.
- The current upstream oem-aa-mod aap_service/main.cpp starts audio and
  navigation/GAL modules, not a native wireless bootstrap. This observation
  concerns the consulted upstream revision, not a verified build match.
  https://raw.githubusercontent.com/VitaliyKurokhtin/oem-aa-mod/main/mazda/patches/aap_service/main.cpp

## Diagnostic power management — vehicle ACC, not a bench supply

The user confirmed one START-button press without starting the engine and
an approximately 25-minute shutoff, consistent with vehicle ACC operation.
No CMU suspend override, watchdog change, ignition GPIO write, or CAN message
was performed. SSH activity must not be presented as preventing ACC shutdown.
- MX-5 owner's manual confirms OFF -> ACC -> ON and automatic ACC shutoff:
  https://owners-manual.mazda.com/gen/en/mx-5/mx-5_8gu7ee18e/contents/05010101.html
- Mazda maintenance guidance says pressing/releasing the clutch (manual) or
  brake (automatic) before the deadline resets the ACC timer; do not press
  START with the pedal depressed merely to reset this timer.
  https://mazda.oemdtc.com/1068/ignition-shut-off-during-mazda-connect-update-update-may-result-in-damage-to-the-cmu-mazda/
- For extended diagnostics, use appropriate battery support and remain
  present. Resetting the timer does not prevent battery discharge.
- No persistent power-management changes were made, so none require rollback.
- User subsequently confirmed a battery charger is connected. Its rating and
  operating mode were not verified; this does not inhibit vehicle ACC timeout.

## Session producer and native Wi-Fi feature gates — 2026-11-24

Further read-only inspection, without changing any feature flags:
- The active jciAAPA process maps `/usr/lib/libaap_interface.so`; its ELF
  dependency list also names that library. It exports `aap_create_session`,
  `aap_start_session`, `aap_update_info`, etc., and contains IPC request code.
- Static ARM BL calls resolved against the standard ARM PLT layout in this
  exact `/jci/aapa/blmjciaapa.so` identify the session producer:
  - `RaceAap::Init(bool)` calls `aap_create_session` at 0x8c7b4 and 0x8c84c.
  - `RaceAap::StartSession(AAP_StartInfo*)` calls `aap_start_session` at 0x8dc00.
  These are ELF-relative addresses in the inspected library, not live process
  addresses or a supported API to invoke directly. The boolean's meaning
  and structure fields remain unverified; do not label it a wireless toggle.
- The session path is therefore jciAAPA/RaceAap -> libaap_interface IPC ->
  aap_service, rather than devicemanager directly importing libaap_interface.
- devicemanager contains Wi-Fi connection/credential callbacks and explicit
  strings describing a wireless AAP device process. Some other Wi-Fi strings
  and plugin paths concern iAP/CarPlay and must be distinguished from AAP.
- `/etc/devmgr_config_master.xml` has `bWifiSupport=@board@`; the generated
  `/tmp/devmgr_config_edit.xml` used by the running process has
  `bWifiSupport=FALSE`. Both name `/usr/lib/libwifiplugin.so` as acWifiLibPath.
  This flag concerns native device-manager support, not Linux wlan0 availability.
- The devicemanager binary also contains a loader path to
  `/usr/lib/libwifimgr.so`, which is absent. This alone does not prove a missing
  mandatory component: the loader may be conditional or legacy.
- `/usr/lib/libwifiplugin.so` exists and contains WIFIPLUGIN registration and
  credential entry points, WIFIPLT references, WiFiPluginBonjour functions,
  `_carplay-ctrl._tcp`, and both CARPLAY/ANDROIDAUTO device enums. Its presence
  is not proof of a complete Android Auto wireless bootstrap.
- `/jci/lib/libjciwifitransport.so` exists, but its exported iAP custom-Wi-Fi
  functions are not evidence that this is Android Auto's TCP transport.

Next analysis: recover the request layout and parameter construction in
RaceAap::Init, then trace native Wi-Fi registration and the generated feature
flag's board-dependent source. Before enabling anything, design an isolated
transport test and a verified fallback access path. Do not enable bWifiSupport,
replace missing libraries, or restart devicemanager speculatively: those actions
could reclaim wlan0, disrupt projection, or trigger a supervisor board reset.

### RaceAap::Init argument construction

Further static inspection of the same binaries established:
- RaceAap::Init(bool) selects `/etc/aap_system_attributes.xml` when its
  boolean is true, and `/etc/aap_system_attributes_UCP.xml` otherwise.
  The boolean is therefore not itself a USB/TCP selector.
- Both calls to aap_create_session put the XML filename in ARM r0, zero
  in r1, a pointer to a zero-initialized 0x4c-byte local block populated
  with function pointers in r2, and `this + 4` in r3. These are observed
  register values; precise API parameter types remain unverified.
- The second call follows sleep(1) and a return-code retry test; it is not
  evidence of a separate wireless initialization branch.
- libaap_interface.so has DWARF sections, but the nine compilation units
  examined describe compiler support routines (libgcc), not the desired
  Android Auto API types. No AAP structure layout was recovered from DWARF.
- Next: trace how aap_create_session consumes its null second argument and
  constructs the IPC request, then compare service-side default transport
  initialization. No guessed structure/API call has been executed.

### Null Wi-Fi argument and TCP listener validation

Static ARM instruction inspection, still without calling the API:
- aap_create_session retains its second argument in r10. At 0x17c58 it
  tests this pointer; NULL branches to 0x17df8, corresponding to the
  `HU WiFi AP details not provided` diagnostic and skips the Wi-Fi copy.
- For a non-NULL pointer, it calls ales_osal_validate_ipv4 on that address
  and, on the accepted path, copies 0x2b8 bytes from it into the IPC request
  at request-buffer offset 0x180 (call at 0x17cdc).
- The larger input also has a word read at offset 0x2b4 and compared against
  0x4000 on a path with a default TCP-receive-window diagnostic. This is
  NOT the same structure as the smaller AAP_TransInfo below. Full mapping
  between the external API input and internal transport remains pending.
- In aap_service, AAPTransportIface's constructor (0x30188) checks its
  AAP_TransInfo pointer for NULL, validates the initial IPv4 string, and
  requires the word at offset 0x80 to be nonzero before constructing
  TcpListener (call at 0x30254).
- TcpListener copies 0x88 bytes from that internal AAP_TransInfo into its
  own storage beginning at object offset 0x10. Its getter instructions
  establish internal transport offsets relative to AAP_TransInfo:
  - 0x00: address string, returned through object + 0x10.
  - 0x80: port word, read through object + 0x90.
  - 0x84: TCP receive-window word, read through object + 0x94.
- AAPTransportIface::init only calls TcpListener::init if its listener
  pointer at object offset 0x14 is non-NULL; otherwise it returns without
  starting a TCP listener.

This is consistent with Mazda passing no Wi-Fi settings and the observed lack
of an AA TCP listener, but is not a runtime trace of the complete IPC path.
Do not pass a fabricated 0x88-byte AAP_TransInfo as aap_create_session's second
argument: that API copies 0x2b8 bytes, so such an experiment would over-read.
Next: map the API's larger Wi-Fi input to service-side AAP_TransInfo and
AAP_WifiInfo, including how credentials/channel data reach the projection core.
Only then design a bounded listener test with the current USB setup as fallback.

### API-to-transport field mapping confirmed statically

Within aap_service_create_session, immediately before the constructor call at
0x237d4, the code zeroes a 0x88-byte stack block, copies 0x80 address bytes
from the service-side request at +0x184, loads a port word from +0x204, and
loads the receive-window word from +0x438. These become offsets 0, 0x80,
and 0x84 of the internal AAP_TransInfo respectively.

Combined with the client-side copy and IPv4 validation, the larger external
second argument's transport fields map as follows:
- +0x000: IPv4 text buffer, 0x80 bytes copied by the service.
- +0x080: port word (4 bytes).
- +0x2b4: TCP receive-window word (4 bytes).
- Total externally copied size: 0x2b8 bytes. Intermediate fields remain
  unverified; do not zero or populate them speculatively for a live session.

The service-side offsets include a four-byte displacement relative to the
client request-buffer layout. Offsets above are specific to these inspected
binaries, not a stable public SDK ABI. No socket listener or test session was
started. Next unresolved portion is the intermediate Wi-Fi credential/channel
fields and their handling by the projection core and Bluetooth bootstrap.

### Wi-Fi payload layout and bootstrap investigation

CoreController::cc_init calls CCWifiProjection::cc_wifi_init at 0x39abc.
Its ARM argument setup selects three string pointers at offsets 0x84,
0x104 and 0x184, followed by security/count words at 0x284/0x288 and a
channel-list pointer at 0x28c. Combined with the callee's validation and
BSSID/SSID/password diagnostics, the reconstructed 0x2b8-byte payload is:

| Offset | Storage | Meaning |
| --- | --- | --- |
| 0x000 | 128 bytes | IPv4 address text |
| 0x080 | 4 bytes | TCP port word |
| 0x084 | 128 bytes | BSSID text |
| 0x104 | 128 bytes | SSID text |
| 0x184 | 256 bytes | Passphrase text |
| 0x284 | 4 bytes | SDK Wi-Fi security enum |
| 0x288 | 4 bytes | Channel count |
| 0x28c | 40 bytes | Up to ten 4-byte channel entries |
| 0x2b4 | 4 bytes | TCP receive-window size |

This is a static reconstruction for the inspected ARM firmware, not a tested
header or general SDK ABI. Buffer capacities are not protocol SSID/password
length limits. Security enum numeric meanings verified below; channel entries
are raw 4-byte words copied verbatim into the endpoint (no per-channel
validation observed in cc_wifi_init).

### cc_wifi_init validation and security enum (2026-11-24, capstone)

Full mangled signature recovered from the symbol table:
`_ZN16CCWifiProjection12cc_wifi_initEPcS0_S0_20AAP_WifiSecurityModejPj`
-> args: bssid*, ssid*, passphrase*, AAP_WifiSecurityMode (int), channel
count (unsigned), channel list (unsigned*).

Validation observed at 0x3ec2c:
- Rejects NULL bssid/ssid/passphrase/channel-list and empty BSSID/SSID with
  "Wifi credentials are wrong..." / "Wifi BSSID %s or SSID %s can't be empty".
- Channel count must be 1..10 ("Invalid No of wifi channels %u, min: 1,
  max: %d"); the count words are memcpy'd verbatim (4-byte entries).
- Security value: switch over 1..9; every value 1-9 is stored at
  endpoint+0x24 and accepted; 0 or >=10 logs "Wifi security type is not
  valid %d" and returns failure.

Protobuf constants in .rodata: WifiSecurityMode_MIN=0, MAX=9, ARRAYSIZE=10;
WifiProjectionMessageId range 0x8001..0x8002. `WifiSecurityMode_IsValid`
(0x69294) accepts unsigned <=9. This is a CONTIGUOUS enum, not the bitmask
scheme (WPA2_PERSONAL=8, WPA_WPA2_PERSONAL=12...) seen in some newer docs -
those values would be rejected here. The aasdk-era contiguous mapping is the
strong candidate (OPEN=1, WEP_64=2, WEP_128=3, WPA_PERSONAL=4,
WPA2_PERSONAL=5, WPA_WPA2_PERSONAL=6, WPA_ENTERPRISE=7, WPA2_ENTERPRISE=8,
WPA_WPA2_ENTERPRISE=9), making WPA2-PSK = 5. Treat as unverified until the
enum's producer side is cross-checked; enum names are stripped from the
binary.

`WifiProjectionEndpoint::handleWifiCredentialsRequest` (0x1897b4) fills a
WifiCredentialsResponse proto from a CarWifiCredentialsStruct supplied by the
IWifiProjectionCallbacks vtable (onWifiCredentialsRequest, 0x3f544). Struct
layout: +0 string, +4 string, +8 security enum (copied verbatim into
car_wifi_security_mode), +0xc sub-object -> the HU side (jciAAPA/device
manager credential provider) chooses the security value, not the phone.

`WifiProjectionService` proto exists with car_wifi_bssid fields; the service
is registered via addDiscoveryInfo into ServiceDiscoveryResponse.

### aap_update_info: post-creation Wi-Fi info injection (2026-11-24)

libaap_interface exports `aap_update_info` (0x1c694). Its UpdateInfo struct:
- +0x000: u32 info type. Valid range 1..2; type 1 = Wi-Fi/TCP update.
- +0x004: the same 0x2b8-byte WifiPayload (IPv4 text at +0x00, i.e.
  UpdateInfo+0x004; port +0x80; ...; receive window at payload+0x2b4 =
  UpdateInfo+0x2b8).

Behavior for type 1:
- Validates the IPv4 text with inet_pton ("Invalid Ip address: %s").
- If the window word is < 0x4000 it is clamped/set to 0x4000
  ("Setting default TCP recv window").
- Sends a 0x2bc-byte request (4-byte type + 0x2b8 payload) over the session
  IPC; success logs "Successfully updated the info".

On the service side this reaches aap_service_session_update_info /
aap_update_tcp_info, which can initialize TcpListener with the supplied
IP/port/window. This is the SDK's documented-in-binary way to attach TCP
parameters to an existing session, separate from create-session arg2.

Producer-side coverage in blmjciaapa.so (relocation scan of imported AAP
APIs): aap_create_session, aap_device_connection_status,
aap_bt_ready_to_pair, aap_send_bt_auth_data are referenced;
**aap_update_info is NOT imported at all**. Combined with create-session
arg2=NULL, this means the Mazda HU integration on 74.00.324 never supplies
Wi-Fi parameters: the wireless code path exists in the SDK library and in
aap_service but is never armed by stock software.

Implication: enabling native TCP would require injecting an
aap_update_info(type=1, WifiPayload) call inside the jciAAPA process (the
session handle is process-scoped). The existing oem-aa-mod preload
libpatch-blmjciaapa.so already runs in that process and links
libaap_interface - a candidate carrier for a bounded experiment, to be
designed with rollback before any live attempt.

### Service-side handling of update_info type 1 (2026-11-24)

`aap_service_session_update_info` (0x1e7e4):
- type 1 logs "Updating WIFI AP Info" then checks session+0x38 (current
  transport). If it equals 2 -> "An active WiFi session is running, TCP
  server cannot be updated", returns -1. Any other value (incl. USB)
  proceeds - so pushing Wi-Fi info onto a live USB session is NOT rejected.
- memcpy(session+0x184, UpdateInfo+4, 0x2b8) stores the WifiPayload in the
  session.
- Builds the 0x88 AAP_TransInfo {ip@0, port@0x80, window@0x84} and calls
  AAPTransportIface::aap_update_tcp_info(session+0x28).
- Failure logs "Failed to start the TCP server".

`aap_update_tcp_info` (0x2faa0): validates the TransInfo (non-NULL,
IPv4 string parse, non-zero port at +0x80), drops any previous listener,
constructs a TcpListener into transport+0x10/0x14 and calls
TcpListener::init (0x3141c). Effect is additive: it creates a listening
socket; it does not tear down the existing USB accessory transport.

Type 2 of UpdateInfo takes a different path: "Received user data to
update" -> CoreController::cc_update_info(session+0x154, ptr at +4).
UpdateInfo types valid per service: 1 (wifi) and 2 (user data).

The projection initializer rejects NULL credential/channel pointers, empty
BSSID/SSID, and channel counts outside 1..10 (unsigned count-minus-one > 9).
It validates the security value separately. This explains why a transport-only
0x88-byte object or a zero-filled larger payload is not a complete wireless
session configuration.

Bluetooth findings and limits:
- Active device-manager config: bBTSupport=TRUE,
  acBTLibPath=/jci/lib/libjcibcacomm.so, bWifiSupport=FALSE, bOOBSupport=FALSE.
- Wireless-AAP diagnostic strings resolve to
  vDevMgrProcessDeviceConnectedIcrd in libdevicemanager; this includes a call
  path described as fetching credentials. This is not proof of Bluetooth WPP.
- Bluetooth adapter exports include BTDevRegister, notification/connection
  APIs and vehicle-address access. Its diagnostics include Wireless CarPlay;
  do not interpret those as Android Auto wireless support.
- sdptool and hciconfig exist, but sdptool browse local failed to connect to
  a local SDP server and hciconfig produced no controller listing. Active
  components include jciBCA, jcibteca and natp. This failure does NOT establish
  that the vehicle advertises no wireless-AA UUID; the stock tools may not
  expose the proprietary stack's state.
- No RFCOMM device node was present in the inspected snapshot. No pairing,
  active Bluetooth scan, SDP registration or bootstrap message was attempted.

Next bounded experiment to prepare, not yet deploy: validate the reconstructed
payload offline, then supply valid parameters to the native session API without
enabling the device-manager Wi-Fi takeover. First milestone would only be a
native listener bound to the existing CMU IP while keeping wlan0 in client mode.
Prerequisites: verify enum/channel encoding, preserve the existing preloads,
identify a supervisor-safe activation/rollback path, and account for the CMU's
INPUT firewall before a phone connection test. The current USB dongle remains
the functional fallback; native phone discovery/negotiation is a separate test.

### ABI probe result (2026-11-24)

`native_wifi_probe --abi` (source: wifi-research/native_wifi_probe.c) executed
on the CMU under `timeout -t 10 -s TERM`, exit 0, no sockets, no Android Auto
API calls, no network changes. Output:

- machine=armv7l, kernel=3.0.35, 32-bit pointers, little-endian.
- sizeof(WifiPayload)=696 (0x2b8), matching the reconstructed layout above
  (static asserts in the source enforce every offset).
- Base (soft) float calling convention on this musl build; VFP flag not set.
  Verify hard-float separately if a future probe calls into firmware
  libraries that may expect __ARM_PCS_VFP.

Toolchain note: a dynamically-linked glibc build (zig cc
arm-linux-gnueabi) loaded /lib/libc.so.6 but segfaulted at address 0x8 right
after uname, before the first write - the CMU's glibc 2.4-era environment is
incompatible. The working build is `zig cc -target arm-linux-musleabi
-static -O2` (ELF 32-bit EM_ARM, ET_EXEC, no interpreter). For future probes
that must call into CMU shared libraries (dlopen of libaap_interface.so), a
static binary cannot be used; that will need a glibc-compatible toolchain
targeting <= GLIBC_2.4, which remains an open prerequisite.

Post-test state verified: wpa_state=COMPLETED on OPI-CMU (10.77.0.10,
bssid 12:81:40:3f:a5:80), aap_service alive (PID 2723), smartBox 18d1:2d00
still attached, no new TCP listeners attributable to the probe.

## Post-mortem: boot-loop brick + recovery plan (2026-11-27)

### What happened
- v5/v6 experiments patched sm.conf + sm_WCP.conf so jciAAPA's LD_PRELOAD
  referenced /data_persist/oem-aa-mod/libpatch-aawifi.so. Restores used
  *.aawifi-bak files that were NOT stock (aawifi refs survived).
- v6 then installed /etc/ld.so.preload (zero-export injector). Net result:
  jciAAPA crashed at every boot -> sm `reset_board="yes"` -> ~15 s reboot
  loop at the Mazda logo, radio keeps playing (independent audio path).
- No recovery channel ever executed: USB read happens only ~4-5 s before
  each reset; dataRetrieval/autorun/udev-tweaks.sh/$(S=...).up traps are
  all userspace services that never got their turn. SSH needed Wi-Fi which
  never came up (no station ever associated to OPI-CMU during the loop).

### Lessons
- NEVER use /etc/ld.so.preload for injection: it loads into every process
  and cannot be removed without shell access. Rejected permanently.
- Never patch sm.conf env_value without first creating verified *.orig
  backups (the .aawifi-bak snapshot was already patched).
- Interposing aap_* symbols inside jciAAPA (even one symbol, even after the
  stock patch) crashes it. In-process instrumentation must NOT use symbol
  interposition; next attempt: dedicated service or non-interposing
  in-process code only.
- reset_board="no" in sm.conf would have stopped the loop; include it in
  any future recovery payload.

### Recovery (CH341A, no other option left)
- SPI NOR = MX25L6445E (8 MB). boot-select byte at 0x010000:
  0xFF = normal boot, 0x00 = IBC2 failsafe (reads .up from USB).
- Working dumps in ../MX5/: "MCU Mx5 29-11-25.bin" (corrected, 0xFF).
- Prepared file: ../MX5/CMU_failsafe-boot_74.00.324.bin = corrected dump
  with 0x010000=0x00 -> boots straight into failsafe, no buttons.
- Procedure: disassemble CMU (mx5manual SC3351), CH341A + SOIC-16 clip +
  NeoProgrammer (YTEC-info CH341A-Softwares), flash the prepared dump,
  USB stick with cmu150_EU_74.00.324A_update.up -> full NAND reinstall ->
  stock 74.00.324. Then reinstall USB_wifi + oem-aa-mod packages.
- Reference: user's own mx5france post (2025-11-29), same hardware/method.

## SPI NOR dump analysis (MX5/MCU Mx5 29-11-25.bin, corrected)
- Partition table (mtd): bootstrap@0x0, boot-select@0x10000,
  ibc1@0x20000, ibc2@0x40000, nv-config@0x60000, config(squashfs)@0x70000,
  jci-boot-diag@0xD0000, fail-safe@0xE0000-0x7E0000, update@0x7E0000.
- 2025 backlight brick was nv-config (0x60000 block, 1028 bytes differ
  vs error dump). Normal vs failsafe boot = byte 0x010000.
- config squashfs factory files (extracted to MX5/config-extract/):
  wl1271-nvs.bin 1113B (WL1271 calibration + WiFi MAC 6d:54:b1:1c:ad:3c),
  bt_addr.dat = "06:07:03:43:45:6a" (CMU Bluetooth MAC),
  authorized_keys (factory RSA key), passwd (cmu sha256crypt hash,
  service/hmi/browser accounts), fgsn.dat = VPJZAF53201513CD,
  mfg-version.ini = ND5V-669C0-A, fvt_test_date.dat.
- Implication: Wi-Fi calibration + BT MAC live in SPI NOR, preserved in
  the dumps; NAND reinstall will not touch them.

## Firmware .up analysis (cmu150_EU_74.00.324A_update.up)
- ZIP (ZipCrypto), password public: 5X/9vAVhovyU2ygK (from libsecurity.so).
- Signature: last 256B = SHA256 sig vs publisher_cert.pem chain
  (jci_root -> jci_subord -> publisher). Repacking a modified .up will NOT
  pass validation -> read-only research source.
- Layout: main_instructions.ini (21 steps), versions.ini (reinstall type,
  DisplayVersion 74.00.324), rootfs1upd (rootfs.tar.gz double-gz, 436MB),
  resources (2.2GB), fail-safe, ibc1/ibc2, linux1, vip, passwdupdate,
  cleandatapersist, neutralizeid7, usersettings{backup,restore,cleanup}.
- Extracted to MX5/up-extract/ and MX5/stock-rootfs/ (stock sm.conf,
  libaap_interface.so, blmjciaapa.so, aap_service, hostapd.conf, etc).
- passwdupdate rebuilds the NOR config squashfs each update with stock
  passwd + JCI authorized_keys. cleandatapersist only clears log/dumps
  >=150MB -> /data_persist/oem-aa-mod survives reinstall (but /jci is
  overwritten). neutralizeid7 removes ID7 recovery autorun scripts.
- sm.conf stock insights: jciAAPA = jci_service, reset_board=yes,
  ping_timeout=30000, no env_value in stock (LD_PRELOAD comes from the
  oem-aa-mod). aap_service = process, reset_board=yes, dep devicemanager.
  carplayd depends on mdnsd; natp service (/jci/natp/bin/natp + natp.cfg)
  exists = the CMU already has wireless-CarPlay infra (AP+mDNS+NAT) that
  the aap_update_info type=1 WiFi block likely describes.

## Native wireless-AA architecture (from stock rootfs, 2026-11-27)
- NMS service (nms.so + blm_nms.so + plugins/libjcinmswifi.so) fully
  manages wlan0: STA mode (wpa_supplicant -c /data/nms/wpa_supplicant-%s.conf),
  AP mode (hostapd -ddtKB /tmp/hostapd-%s.conf), AP profiles
  (jci/nms/ap_profiles.xml), WPA profile get/set (AP PSK), scan, conn info,
  client connect/disconnect events. jci/scripts/jci-wifiap.sh launches an
  OPEN AP "CMU-<MAC>" on 192.168.53.1/24 + udhcpd for test/service use.
- aap_service has full wireless AA: WifiProjectionService, WifiProjection-
  Endpoint, WiFiAccessory, WifiCredentials{Request,Response}, TcpListener,
  TRANS_TCP_LISTENER. Error "HU WiFi AP details not provided" = the missing
  input that aap_update_info (info_type 1 WiFi block) delivers.
- blmjciaapa.so has zero wifi references -> jciAAPA only relays; native AP
  info must be injected manually (our aap_update_info call).
- Chain: NMS AP up (SSID/PSK) -> aap_update_info(WIFI block) -> aap_service
  TcpListener on AP IP -> BT sends WifiCredentialsResponse to phone
  (aap_service already implements it; oem-aa-mod bt_pairing_* options) ->
  phone joins CMU AP -> TCP -> wireless AA.
- WL1271 = 2.4GHz b/g/n single-band only (no 5GHz).

## Saturday plan (2026-11-28)
1. CH341A: flash MX5/CMU_failsafe-boot_74.00.324.bin -> failsafe boots ->
   USB cmu150_EU_74.00.324A_update.up -> full reinstall -> stock system.
2. Verify stock: normal boot, wired AA via ORIGINAL USB box (smartBox box
   removed), radio/nav OK.
3. Reinstall USB_wifi package (SSH + wpa client) for control channel.
   NOTE: wlan0 single radio cannot do STA+AP at once -> later the OPI will
   join the CMU's own AP (CMU-<MAC>, 192.168.53.x) for SSH instead of
   OPI-CMU AP.
4. Cleanup: kill OPI wlan1 smartbox monitor + OPI-CMU hostapd when moving
   to CMU-AP control; strip trap .up files + dataRetrieval from USB key
   (keep clean USB_wifi payload only).
5. Test path: NMS AP up -> ptrace inject aap_update_info (handle =
   libaap_base+0x2e8ec) -> check "TCP listener created successfully" +
   netstat -> BT credential exchange -> phone direct wireless AA.
6. Safety rules: no /etc/ld.so.preload ever; verified .orig backups before
   any sm.conf edit; keep reset_board=no in test payloads; CH341A dump =
   permanent safety net.
- devicemanager has a native Wi-Fi transport component: devmgr_config_
  master.xml bWifiSupport=@board@ (board/nv-config gated), WifiTransCompID
  0002 "Wireless", acWifiLibPath=/usr/lib/libwifiplugin.so (877KB,
  WiFiPluginBonjour mDNS, WIFIPLUGINGetWifiCredentials, AP callbacks).
- blm_nms-system.xml: WifiState=3, Global/WifiAutoconnect=true, hostWpa=3,
  hostChannel=6, hostClientsLimit=5, dhcp 192.168.1.x for host mode.
- wpa-wifi.sh: factory client SSIDs "JCIHFT-WPA"/"Telematics" (dealer/test
  only). Conclusion: stock wlan0 is used ONLY by wireless CarPlay (AP) +
  dormant client/test mode -> dedicating it to AA disturbs nothing else.
- sm_WCP.conf = Wireless-CarPlay board variant: args="wcp" on jciMMUI,
  jciUSBMGR, jciCARPLAY, bds, jciBCA, jciNavi, blm_nms_svc; jciAAPA gets
  args="new_hw"; start_network/start_wifi lose "UCP" arg. Which conf the
  unit boots is board-selected (nv-config) - worth dumping the live choice
  post-unbrick.
- aap_system_attributes.xml deployed in this .up already references the
  WCP certs (/etc/androidauto/wcp/*.pem/.key, ca.pem) -> aap_service is
  provisioned for wireless AA TLS on 74.00.324 stock.
- devmgr bWifiSupport=@board@ (substituted per-board) gates the Wireless
  transport 0002/libwifiplugin.so.
- Deeper xref of "Updating WIFI AP Info" inconclusive statically (vtables
  + dynamic relocs); rely on the already-validated offline WiFi block
  serialization + runtime trace when the system is back.

## Recovery session log (2026-11-28, apres-midi)

### SPI access via CH341A -> abandonne au profit de l'OPI
- CH341A (mode SPI, jumper 1-2) : Windows OK, mais lectures JEDEC = bruit
  (77 99 e9 / FF / 00). NeoProgrammer lisait par intermittence -> montage
  instable, pas de dialogue fiable.
- Verdict : en circuit, le VCC de la puce alimente toute la zone 3.3V du
  CMU -> le regulateur CH341A s'effondre -> disparition USB. Probleme
  classique documente (win-raid/macnb). Idem avec l'OPI en 3.3V.
- SOIC-16 pinout reel (MX25L6445E): CS#=7, SO=8, WP#=9, GND=10, SI=15,
  SCLK=16, HOLD#=1, VCC=2. HOLD# relie a VCC par le PCB (0 ohm = normal).
- La "pin 10 GND" verifiee par continuite avec la masse carte.

### Flashage reussi via Orange Pi PC Plus (methode qui marche)
- OPI alimente separement, reseau OK. CH341A mis de cote.
- Cablage pince (DIP8 cote adaptateur) -> GPIO OPI :
  CS->pin24, SO->pin21(MISO), WP#->pin17(3V3), GND->pin25, SI->pin19(MOSI),
  SCLK->pin23(CLK), HOLD#->pin7(GPIO PA6, gpioset haut), VCC->pin1(3V3).
- /boot/armbianEnv.txt : overlays=spi-spidev, param_spidev_spi_bus=0 ->
  /dev/spidev0.0. flashrom 1.4.0, linux_spi, spispeed=1000.
- HOLD# maintenu via : sudo gpioset --daemonize -c gpiochip0 6=1.
- Detection : MX25L6436E/6445E/6465E 8MB. Lecture x2 -> MD5 identique
  (1a701685...), dump sain sauve sur PC: MX5/CMU_dump_actuel_28-11.bin.
- Dump actuel == dump 29-11 sauf bloc 0x60014-0x60653 (config evoluee,
  ~1.3KB). boot-select 0x010000=0xFF.
- Ecriture CMU_failsafe-boot_74.00.324.bin (= dump 29-11 + 0x010000=00):
  erase+write+verify OK.

### Tentatives de reinstall failsafe (cle USB)
- boot-select 00 -> failsafe demarre, demande la cle.
- cmu150_EU_74.00.324A_update.up : "installation terminee" en ~2s = SKIP
  (meme version deja installee -> rien a faire). Puis le flag failsafe
  s'auto-efface (0x010000 repasse FF) -> re-flash necessaire a chaque
  tentative.
- cmu150_EU_74.00.311A_update.up : "Requested update package is missing"
  = downgrade REFUSE (311 < 324 installe).
- cmu150_EU_70.00.100A_reinstall.up (D:\MX5) : ACCEPTE -> "Validating
  system update package 70.00.100" -> vraie reinstallation en cours.
  Le type "reinstall" du package est ce que le failsafe attend.

### Reseau / OPI (etat actuel)
- OPI rejoint le Wi-Fi Deco "Enikma" via WPS (wpa_cli -i wlan1 wps_pbc):
  wlan1=192.168.68.124, route par defaut via 192.168.68.1.
- wlan0 = AP historique OPI-CMU 10.77.0.1/24 (hostapd actif).
- end0 reste 192.168.70.1/24 (lien direct PC/CMU inutilise pour l instant).
- SSH: alias `opi` mis a jour -> 192.168.68.124 (cle id_ed25519_opi).
  mDNS `orangepipcplus` fonctionne aussi.
- /tmp vide au reboot : re-uploader /tmp/failsafe.bin avant re-flash.
- Astuce detection OPI sur un nouveau reseau : ping orangepipcplus
  (IPv6 link-local) meme sans IPv4 DHCP.

### Plan suite (post-reinstall 70)
1. CMU boote stock 70.00.100 -> cle 74.00.324A -> maj vers 324.
2. Verifier boot normal, ecran, AA filaire boitier USB d origine.
3. Reinstaller USB_wifi (SSH+client) puis AA tweaks, etapes separees.
4. UART (uart2/ttymxc1 console 115200 3V3) reste plan B si boucle NAND.

## CMU revenu stock 74.00.324A + live check (2026-11-28 soir)

### Etat du systeme (verifie en SSH via OPI)
- JCI_SW_VER=MAZ_CMU-150_74.00.324 patch A. aap_service + jciAAPA actifs.
- wpa_supplicant client sur wlan0 -> AP OPI-CMU, CMU=10.77.0.10 (ssh cmu via
  ProxyJump opi fonctionne). Chaine: PC->Deco->OPI wlan1->OPI wlan0 AP->CMU.
- sm.conf boot = variante UCP (start_wifi args="UCP") -> pas sm_WCP.

### Decouverte cle : Wi-Fi transport gate au niveau board
- /etc/devmgr_config_master.xml : bWifiSupport=@board@ NON substitue sur
  cette carte UCP -> transport "Wireless" (WifiTransCompID 0002,
  libwifiplugin.so, max 6 devices) desactive -> c est ca qui empeche
  aap_service d obtenir les AP details (log "HU WiFi AP details not
  provided").
- Levier 1: passer bWifiSupport a true dans devmgr_config_master.xml
  (backup .orig d abord) -> reveille le transport Wireless.
- Levier 2: fournir SSID/PSK/IP/port a aap_service (aap_update_info).
- jci-wifiap.sh stock: SSID CMU-<MAC>, canal1/g, 192.168.53.1/24,
  DHCP 53.20-53.254 -> AP pret pour telephone direct.
- ATTENTION: wlan0 client = notre canal SSH. Le passer en AP coupe SSH ->
  OPI devra rejoindre l AP CMU (192.168.53.x) pour garder le controle.
- NMS garde un vieux profil client (eniKma-23DL) dans
  /data/nms/wpa_supplicant-wlan0.conf - temoigne que le mode client NMS
  a deja servi en usine/test.

## Etat WCP + bootstrap BT AA (session bluetooth/RFCOMM)
- sm.conf = variante sm_WCP.conf appliquee: bds -wcp, blm_nms wcp,
  jciAAPA new_hw, jciBCA wcp, jciCARPLAY wcp, jciUSBMGR wcp, jcinavi wcp,
  jciMMUI +wcp, start_network sans UCP (chaine iptables wcp_packets creee).
- /data_persist/netmgmt_WCPAvailability.txt passe a 1 au boot WCP.
- devmgr: uiAppLaunchSetting 4 -> 20 (BTiAP2 + bit WCP/16).
- Patch blmjciaapa.so (bench): ConvertBtAddrFromString accepte desormais
  les MAC minuscules (normalisation a-f -> A-F inline a 0x87e70-0x87e90).
  L'erreur 'Format of macAddress is invalid [a4:c7:88:89:48:e7]' a disparu.
- BdsConfiguration.xml: UUID officiel AA 4DE17A0052CB11E6BDF40800200C9A66
  place sur serialPort id=14 'Android VDT' (uuidServer+uuidClient).
  ESSAIS precedents: id=15 puis id=13 rejetes ('Invalid deviceId'), id=5
  (Phone Gateway, serviceType 10) acceptait la connexion inbound mais sans
  consommateur -> boucle. id=5 restaure a JCI PhoneGateway d'origine.
- RESULTAT: le telephone (Xiaomi) DETECTE 'Mazda' comme voiture AA sans fil
  (le SDP AA sur id=14 suffit pour la detection).
- BLOCAGE ACTUEL: connexion RFCOMM inbound sur serviceId 14 ->
  connStatus 3 (/dev/pts/0 alloue, bds PID 1580 le detient) -> aucun
  processus n'ouvre/consomme le pts -> connStatus 6/103 -> retry en boucle.
  Idem pour ConnectRequest outbound (5 ou 14): le pts s'ouvre, personne
  ne le lit. AUCUN evenement com.jci.aapa / com.jci.cdrp durant les
  tentatives (pas de StartBtConnection, ReqStartAndroidAutoPairing,
  WifiCredNotificationSignal...).
- HYPOTHESE COURANTE: jciAAPA ne s'enregistre comme consommateur du canal
  BT (serviceType 15 / id 14) qu'une fois le transport wireless de
  aap_service arme (aap_update_info / chemin 'type 1' = todo #1). Sans
  armement, BCA n'emet pas AAPA_BTPairingRequest/StartBtConnection.
- a verifier ensuite: qui emet le signal aapa 'StartBtConnection'
  (BCA? devicemanager?), quelle methode bca enregistre un consommateur
  (StartAdd?), quel flag devicemanager arme le transport BT de aap_service.
- Monitor: dbus-monitor bus HMI -> /tmp/bca_mon.log sur le CMU.

## WPP bypass - BREAKTHROUGH (2026-11-28)

### Etat atteint
- SDP UUID officiel AA sur BdsConfiguration.xml id=14 "Android VDT"
  (uuidServer ET uuidClient = 4de17a0052cb11e6bdf40800200c9a66);
  id=5 restaure a l'UUID JCI "PhoneGateway".
- blmjciaapa.so patche: ConvertBtAddrFromString accepte les MAC
  minuscules (backup .orig dans /jci/aapa/).
- sm.conf = variante WCP (bds -wcp, blm_nms wcp, jciAAPA new_hw).
- aawppd (wifi-research/aawppd.c, build statique OPI
  arm-linux-gnueabihf-gcc -static): joue le HU cote WPP sur le pts BCA.
  Sequence validee en boucle:
    >> WifiVersionRequest(4)  << WifiVersionResponse(5)
    >> WifiStartRequest(1)    << WifiInfoRequest(2)
    >> WifiInfoResponse(3)    << WifiStartResponse(7) status=0
  Frame: [u16be len][u16be msgid][payload protobuf].
- Watcher /tmp/wppwatch.sh: poll /dev/pts/* -> lance aawppd.
- Le telephone REJOINT le reseau Wi-Fi annonce et ouvre le TCP
  (teste avec OPI-CMU: connexions TCP vers 10.77.0.1:5288 en boucle).
- Dernier maillon manquant: TLS (telephone=serveur, HU=client) +
  session AA. Plan: aa-proxy-rs sur OPI (build --no-default-features,
  car io-uring desactive le path USB-gadget) + gadget AOA vers CMU.

### aa-proxy-rs sur l'OPI - build + mode no-BT (2026-11-29)

Build sur OPI (armv7, ~48 min): clone /home/fuxio/aa-proxy-rs,
`cargo build --release --no-default-features` (io-uring desactive le
path USB-gadget), CARGO_TARGET_DIR=/home/fuxio/aa-target.
Ecueils resolus: protoc systeme via fix build.rs (.protoc_path(Path));
build deplace de /tmp (tmpfs) vers SD; OOM-kill au link LTO ->
CARGO_PROFILE_RELEASE_LTO=off CARGO_PROFILE_RELEASE_CODEGEN_UNITS=8;
disque plein -> rm .cargo/registry/cache.

Patch wifi-research/patch_nobt.py (OPI PC Plus n'a PAS de BT):
- init bluetooth abandonne apres 15 essais -> continue avec None
- bluetooth=None -> tcp_start.notify_one() au lieu du handshake
=> le proxy accepte le TCP telephone directement sur 0.0.0.0:5288,
notre aawppd CMU ayant deja fait le WPP et envoye le telephone
vers l'AP OPI + endpoint 10.77.0.1:5288.

Config /home/fuxio/aa-config/config.toml (generee via
wifi-research/mkconfig.py): ssid/wpa OPI-CMU, iface wlan0,
companion_bt off, webserver :8088, log /tmp/aa-proxy-rs.log.

Test OK: listener MD :5288 arme, gadget USB FunctionFS bound
vid=18d1 pid=2d00 (identique smartBox AOA) sur UDC musb-hdrc.4.auto.
"host did not enable within 5s" = normal tant que l'OPI n'est pas
branche en OTG au port USB du CMU.

Reste: cabler OPI micro-USB OTG -> port USB CMU, lancer aa-proxy
en daemon + watcher/aawppd CMU, verifier TLS + session AA +
ecran, puis packager (scripts start/stop/restore + NOTES).

### aap_update_info - conclusion definitive (solution 1 MORTE)
- Injecteur ptrace aapinject (wifi-research/aapinject.c, statique):
  call/poke/scan/csess dans jciAAPA.
- aap_update_info(handle, UpdateInfo{type=1, wifi{ip,port,...}})
  libaap_interface.so offset 0x1c694 (ARM mode).
- Session client GLOBALE jamais creee: contexte 0x57e80 vide,
  create_session rc=264 (slot occupe), update_info rc=256 (comm IPC
  absent). Le lien client jciAAPA <-> aap_service n'a jamais ete
  cable par JCI -> natif sans issue sans re-ecriture.

## ====================================================================
## FICHE CONNEXIONS + BUGS - mise a jour 2026-11-29 (session AA OK)
## ====================================================================

### Machines et acces SSH

| Machine | IP / alias | User | Auth | Notes |
|---|---|---|---|---|
| PC (Devin) | Windows, Wi-Fi Enikma ou OPI-CMU | - | - | netsh wlan connect name=X |
| CMU Mazda | 10.77.0.10 / `cmuw` | cmu | ~/.ssh/id_rsa_cmu | SSH seulement via ProxyJump opiw (pas de route directe) |
| Orange Pi PC Plus | 10.77.0.1 / `opiw` (AP) ; 192.168.68.124 / `opi` (LAN) | fuxio | ~/.ssh/id_ed25519_opi | SSID AP = OPI-CMU (PSK l6QsAG64Bp3a) |
| ai-server (i5) | 192.168.68.103 / `ai` | fuxio | meme cle id_ed25519_opi ; mot de passe sudo 5168dsc3 | publickey only (pas de password SSH). Build x86->armv7 3min21s vs ~45min sur OPI |
| pi-node1 (Pi4) | 192.168.68.114 | fuxio | mdp 5168dsc3 via SSH_ASKPASS | open-webui+searxng ; DNS casse pour cargo |
| pi-mon1 | 192.168.68.116 | fuxio | idem | refuse parfois le mdp |

Mot de passe commun presque partout : 5168dsc3 (sauf OPI/CMU = cles).
Astuce mot de passe non-interactif : SSH_ASKPASS=askpass.bat contenant
"@echo 5168dsc3" + SSH_ASKPASS_REQUIRE=force + DISPLAY=x.

### Pieges rencontres (pour ne plus les reperdre)

1. **PC sur le mauvais Wi-Fi** : si le PC est sur Enikma il ne voit pas
   10.77.0.x ; s'il est sur OPI-CMU il ne voit pas 192.168.68.x.
   Basculer avec `netsh wlan disconnect; netsh wlan connect name=X`.
   OPI est joignable sur les deux reseaux (wlan0=AP 10.77.0.1,
   wlan1=client Enikma 192.168.68.124 - MEME CANAL requis : rtl8189ftv
   mono-radio, AP canal 5 => client ne peut que canal 5).

2. **PowerShell bouffe les $ et ; dans les ssh** : toute commande avec
   pipes/grep/multilignes -> ecrire un script local .py ou .sh puis
   `scp` + executer. `tr -d "\r"` ne doit JAMAIS etre utilise sur les
   scripts : il supprime aussi les "r" litteraux (bugs "m: not found").

3. **CMU /tmp vide a chaque reboot** : redeployer aawppd + wppwatch +
   conf. Idem OPI /tmp (aa-proxy-rs.log etc). Persister dans $HOME.

4. **USB_wifi package sur cle = ecrit en dur dans le repo** :
   USB_wifi/ssh/authorized_keys est la cle pub fuxio-cmu ; si la cle a
   change, MAJ le package avant de flasher la cle.

5. **aawppd doit RESTER sur le canal RFCOMM** apres WifiStartResponse
   (sinon le telephone coupe la session Wi-Fi quand le BT tombe).
   Version actuelle : "holding channel" + repond ping(8)->9.

6. **aa-proxy-rs accept() stale backlog** : le telephone ouvre 1
   connexion TCP toutes les ~10s et en ferme ; la socket backlog
   faisait prendre une connexion deja morte (data vers socket RIP ->
   RST -> "unexpected transfer stall"). Patch proxy.rs : drain backlog
   + garder la plus recente (log "dropping stale TCP client").

7. **MITM obligatoire** : telephone parle TLS/AAP encapsule, CMU USB
   parle AAP clair => proxy doit terminer le TLS des DEUX cotes.
   mitm=true + tls_backend="openssl" (rustls ne supporte pas
   TLS_RSA_WITH_AES_128_CBC_SHA qu"exige le CMU legacy).

8. **Certificats /etc/aa-proxy-rs/ (5 fichiers)** :
   - hu_cert/hu_key : cert WCP Mazda du rootfs stock
     (/etc/androidauto/wcp/..., extraire bloc PEM pur).
   - md_cert/md_key : cert "telephone" presente au CMU.
     **ATTENTION : le cert CarService OU=53 de vehiculum/AACS a EXPIRE
     le 24/08/2022 -> le CMU renvoie AUTH_COMPLETE status=-24.**
     Remplacer par vehiculum/src/client/cert/headunit.{crt,key}
     (O=Android-Auto-Internal OU=01, valide -> 2048) : status=0 OK.
   - galroot_cert.pem : CA "Google Automotive Link" extrait du bloc
     commente dans borconi/headunit jni/hu_ssl.h (lignes 29-50).
   Verifier paire : `openssl x509 -in X -noout -modulus | md5sum` doit
   egaler `openssl rsa -in key -noout -modulus | md5sum`.
   Piege PEM : le .pem Mazda contient un dump texte openssl en tete ->
   extraire seulement le bloc "-----BEGIN CERTIFICATE-----".
   Piege encodage : transferer les PEM en base64 (PowerShell en
   UTF-16 les corrompt).

9. **Sequence complete qui marche** : phone BT -> aawppd /dev/pts/0
   repond WPP (version 1.6, info OPI-CMU, start 10.77.0.1:5288) ->
   phone rejoint OPI-CMU (10.77.0.104) -> TCP :5288 accepte -> MITM
   version exchange -> TLS x2 (MD ECDHE-RSA-AES128-GCM-SHA256,
   HU ECDHE-RSA-AES256-GCM-SHA384) -> AUTH_COMPLETE status=0 ->
   service discovery -> canaux sensor/video/audio. Prompt "utiliser
   Android Auto" sur le CMU -> accepter une fois.

10. **Compile** : preferer ai-server (x86_64, 4c, 7G RAM) :
    target armv7-unknown-linux-gnueabihf, linker arm-linux-gnueabihf-gcc
    (~/.cargo/config.toml), openssl = features=["vendored"] (pas de
    libssl armhf sur Ubuntu), PROTOC=/usr/bin/protoc,
    CARGO_PROFILE_RELEASE_LTO=off CODEGEN_UNITS=8. 3min21s.
    OPI fallback : voir section build + patch_nobt.

11. **Bridges companion 9997/9998/9999** : connection refused repetes =
    bruit, ignorer (pas de services companion sur le phone).

12. **Diagnostic type** : `sudo timeout 25 tcpdump -i wlan0 -nn port
    5288 -w /tmp/aa.pcap` (ecrire via script, sudo+timeout ensemble
    cassent le PATH); lire avec `tcpdump -r`. pkt_debug=true +
    hexdump_level="All" dans config.toml pour dumps payload.

### Rollback (retour config d"origine)

- aa-proxy : `sudo pkill aa-proxy-rs` ; virer gadget via configfs.
- aawppd/watcher : tuer /tmp/wppwatch.sh + /tmp/aawppd sur le CMU.
- USB_wifi : reflasher cle USB_recovery/ (restaure /tmp/jci et hooks).
- Cle USB de mod : re-flasher le package original avant toute maj JCI.
- Rien n"est persistant dans /tmp : reboot CMU+OPI = etat d"origine.

## 2025-11-29 - session IPC Wi-Fi percee (en cours)

### Acquis majeurs
- Chemin de session COMPLET valide: aap_update_info (arg=slot ptr, pas handle)
  + aap_start_session via API client (mode `wstart`) => session+8 = 0x301, rc=0.
- Event Wi-Fi identifie: SysV msg type 0x5a52, queue 327687.
  Buffer recv jciAAPA thread msgrcv = 0x5cab8 (trouve via `aapinject regs` sur
  le thread bloque en msgrcv, r1). Contenu dump via readmem:
    mtype=0x5a52; +0x10: 1; +0x14: session=0x201750; +0x18: 0xa10; +0x1c: 0x303
- aap_device_connection_status (lib 0x1c01c):
  r0 = ptr dont *r0 == session client enregistree (= *slot); r1 = status*.
  Checks: byte[session+0x14]!=0 ET (si code==0x100) byte[session+0xc0]!=0.
  status[0] doit etre 0x100 ou 0x101. Envoye = notre buffer status entier.
  ATTENTION: session+0xc0 est remis a 0 par jciAAPA a chaque event ->
  re-poker juste avant chaque conn (connwatch.sh le fait).
- conn_status rc=0 envoye plusieurs fois pendant connexions (connwatch.sh)
  mais le service n adopte toujours pas la socket: les champs manquants du
  DevConnStatus restent a determiner (event fields recopies sans effet).
- Client lib: le handler 0x5a52 construit un objet connexion 0x14 bytes
  {byte,ptr,ptr,ptr,str} et l enqueue sur ctx+0x6c (lock +0x74).
- Patches runtime aap_service (arm_wifi.sh): nop@0x1b160 (skip state reject),
  bx-lr@0x1ff00 (neutralise stop_session). Session survit aux events.
- Logs service = write(1) sur /tmp/redirlogs/stdout (FIFO, bufferise par
  blocs -> lire via strace -e write -s 4096, ou drainer le FIFO tot).
- Clock CMU se remet a 1970 a chaque boot; `date -s YYYYMMDDhhmm` (busybox).
  Le BT du phone resynchronise l horloge a l appairage de toute facon.
- Pieges: `tr -d "\r"` supprime les 'r' litteraux sur ce busybox
  (utiliser sed -i "s/.$//"); timeout applet = `timeout -t N`; pgrep absent.
- Telephone: ne redial pas tout seul en backoff - un kill d aawppd
  redeclenche le WPP mais le dial n arrive que si le phone refait un cycle
  BT (toggle BT ou reboot CMU). Le user prefere un reboot du CMU.
- Wifi client reconnect lent (~2min): investiguer boot.d/stage timing
  (wifi-client.log) - tache ouverte.
- Protocole (mrmees/open-android-auto docs/channels/wifi-projection.md):
  apres adoption socket, HU envoie VersionRequest; TLS in-band dans trames
  AAP SSL_HANDSHAKE, phone=serveur TLS, HU=client.

## 2025-11-29 - fin de session: handler DevConnStatus (suite)

- Buffer recv jciAAPA (thread msgrcv queue 327687) = 0x5cab8.
  Event wifi: mtype=0x5a52; payload +0x10:{1, session=0x201750, 0xa10, 0x303}.
- Client envoi conn_status via comm_create_send_req_and_wait_for_response
  (import libjcicommon/libcomm, PAS SysV) -> rc=0 = reponse recue du service.
- Type envoye par le client: champ interne 0x2008 (+0x1000 = 0x3008 reply?).
- aap_service lit ses requetes sur msqid 360456 (thread); ecrit des
  notifications vers 229382 (30 msgs non lus = accumules).
- Client lib handler 0x5a52 (0x16694+): alloue objet conn 0x14 bytes
  {byte,+4,+8,+0xc, +0x10 str}, le queue sur ctx+0x6c (mutex +0x74).
  Le callback applique est probablement appele par un worker apres.
- aap_service string 0x19fd60: "Invalid DevConnStatus structure received.
  Got=%u, Exp=%u" -> le service valide la structure, trouver le code de
  validation (xref pas trouve par scan litteral; chercher via le type de
  message comm ou le handler de 0x2008).
- Prochaine etape: localiser dans aap_service le handler de la requete comm
  (reponse a aap_device_connection_status) et identifier le champ attendu
  (probablement l id de connexion de l event 0x5a52, ex: le 0xa10 ou un
  pointeur/fd). Essais conn avec extras {1,0x201750,0xa10,0x303}: rc=0
  mais pas d adoption encore.
- Outils: aapinject modes regs/peek/poke/wstart/conn(+extras)/start/stop/
  csess/scan; readmem; connwatch.sh (poke +0x14 & +0xc0 puis conn en boucle
  quand :5288 ESTABLISHED); wppwatch.sh (aawppd sur tous les pts).

=== 2026-11-29 session 4 : workitem decode + patch adoption ===

DECODAGE COMPLET (capstone, VA = file_off + 0x8000):
- process_requests (0x19da8): lit type a [req+4], dispatch par jump table.
- Requete 0x2008 = aap_device_connection_status: handler exige req+0xc==0x8c
  (payload len). Si mismatch -> log "Invalid DevConnStatus Got=%u Exp=%u"
  (lit file 0x197d60) via site 0x1a094. Notre client envoie deja len 0x8c.
- Handler accept (status==0x100, 0x1a7b4->0x1ab74): strcmp(session+0x7c,
  payload+0x58) via 0x5e130; les deux vides -> match; strb 0,[session+0x14c].
  status==0x101 -> deconnexion (flag +0x14c requis). Pas d adoption ici:
  la validation est correcte, notre conn rc=0 arrive bien au handler.
- aap_device_connection_status client (libaap_interface 0x1c01c): exige
  sess->+0x14!=0 ET (status==0x100 -> sess->+0xc0!=0). Envoie req type
  0x2008 len 0x8c synchrone via 0x58d8 (comm req+wait response).
- SessionReqWorkItem::run (0x1b000): [wi+4]=type event. 0xe->"Device ready",
  0xf->chemin WiFi (0x1b0dc), AUTRE->filter_events(0x1ae4c) -> marshal brut
  0x5a52 vers jciAAPA (c est ce qu on capturait: TCP events ne sont PAS 0xf
  -> jamais adoptes).
- Chemin 0xf (adoption): log "WiFi device"; strcmp(session+0x7c, event+0x44)
  -> mismatch: log "Serial ID stored in session=%s, requested=%s", drop;
  garde etat session+8 (!=0x300,!=0 -> poke nop 0x1b160); requiert
  session+0x150 (buf marshal 0xa10) et +0x160 (objets conn, liste de nodes
  {next,?,fd? ,+0x10=session}) non NULL; sem_post(0x6035c sur connobj+0x14)
  "Semaphore post failed" si ko; puis memset buf, [buf]=0x300 [buf+4]=0x118,
  clear +0x14c, bl 0x1c80c (create msg), envoi via callback [session+0x10]
  (0x25d64 puis bx) -> jciAAPA recoit l event conn.
- session+0x14c = flag "attente reponse devconn" (pas DeviceAlive): mis par
  workitem? (observé reste a 0) et clear par handler 0x2008.

PATCH APPLIQUE (reversible, runtime only):
- 0x1b048: beq 0x1b0dc (0xa000023) -> b 0x1b0dc (0xea000023): force TOUT
  event non-0xe a prendre le chemin adoption WiFi.
- RESULTAT VERIFIE: workitem consomme l event TCP: session+0x150 recoit
  {0x300,0x118}, session status -> 0x300, et jciAAPA recoit le msg marshale
  (buffer msgrcv 0x5ccc8: 0x5a52, sess 0x201750, status 0x300, len 0x118).

ERREURS A NE PAS REPRODUIRE:
- strace sans -f ne voit pas les threads (workqueue = thread): captures
  vides trompeuses. Les logs service vont a stdout bufferise par blocs 4KB.
- Ne pas laisser strace attache (freeze, dernier crash reseau CMU).
- MS-DOS CRLF dans scripts -> busybox "do not found": toujours ecrire en LF
  local puis scp. tr -d "\r" sur busybox supprime les 'r' litteraux!
- sed -i "s/\r$//" ne marche pas non plus sur ce busybox.
- PowerShell evalue $() dans les doubles quotes: toujours single-quote les
  commandes SSH distantes.
- netstat -tn | grep -c "5288.*ESTABLISHED": verifier -c vs lignes.
- Apres reboot CMU: /tmp wipe + horloge 1970 -> toujours: upload, chmod,
  date -s YYYYMMDDhhmm, sh arm_wifi.sh, watchers. Client wifi met ~2min a
  reassocier (a fiabiliser: retry loop dans boot.d = TODO projet).
- Windows rebascule sur le WiFi maison: netsh wlan set profileparameter
  Enikma connectionmode=manual + netsh wlan connect OPI-CMU (faire soi-meme,
  ne pas demander).

ETAT: adoption non encore confirmee (telephone en backoff, plus de SYN a ce
moment). Prochain test: reboot CMU -> re-armer -> observer fd attache /
VersionRequest sortant sur la socket.

## Session � WPP protocol fixes + queue-deadlock discovery (Nov 29)

### WPP message table (corrected from mrmees/open-android-auto docs/channels/wifi-projection.md)
- id=1 WifiStartRequest HU->Phone: ipAddress=field2, port=field3, start_reason=field4 (0/1=USER_REQUEST, 2=AUTO_LAUNCH, 3=AUTOMATIC_RESTART)
- id=2 WifiInfoRequest Phone->HU (deprecated, empty)
- id=3 WifiInfoResponse HU->Phone: wifiSsid=2, wifiBssid=3, wifiPassword=4, wifiSecurityMode=5 (WPA2_PERSONAL=8), accessPointType=6 (STATIC=1)
- id=4 WifiVersionRequest HU->Phone
- id=5 WifiVersionResponse Phone->HU (contains deviceSerial field4)
- id=6 WifiConnectStatus Phone->HU (deprecated): connectStatus=field2 (WppStatus), errorMessageHint=field3
- id=7 WifiStartResponse HU->Phone: ipAddress=2, port=3, messageStatus=4 -- THE HU MUST SEND THIS; it authorizes the phone to open TCP
- id=8/9 WifiPingRequest/Response
- WppStatus: SUCCESS=12 (NOT 0!), START_WIFI_NOT_YET_STARTED=6, WIFI_DISABLED=7, ALREADY_STARTED=8

### BUGS FIXED in aawppd.c
1. All protobuf field numbers were off-by-one (ip=1->2, port=2->3; ssid=1->2, bssid ok=3, key=2->4, security=4->5, apptype=5->6)
2. WifiStartResponse(7) was never sent -- we waited for it from the phone. This is very likely why the phone completed WPP but NEVER dialed TCP 5288. Now sent immediately after WifiInfoResponse with messageStatus=SUCCESS(12).
3. The recurring `<< id=6 len=2: 0800` = WifiConnectStatus with field1=0 (phone reporting status, deprecated msg, just log it)

### SysV queue deadlock (aap_service event thread)
- aap_service's THREAD_900 blocks in do_msgsnd on a broadcast queue (key pattern 0xc80e0a**, msqid ~229382) that NO process reads (30 msgs x 4088B, mtype=1, payload starts 00000000 01000000)
- When the queue fills, the whole event workitem freezes -> wifi conn events never processed
- Fix: /tmp/qkeeper.sh keeps a persistent `msgdrain <msqid> f` follower attached; key suffix varies per boot (0xc80e0a80 vs 0xc80e0a81) so match by prefix
- msgrcv on this kernel rejects msgsz>8192 (EINVAL) - msgdrain buffer is 8192
- After draining, session progressed 0x301 -> 0x300 and the marshaled 0x300/0x118 conn request reached jciAAPA

### Tooling errors not to repeat
- pkill -f msgdrain/qkeeper inside an ssh remote command kills the ssh session itself (cmdline match) -> use scripts
- scp onto a running binary -> "dest open ... Failure" (ETXTBSY); upload as .new + cp over after kill
- readmem/aapinject ptrace attach intermittently fails ESRCH on aap_service even though /proc/pid exists; /proc/pid/mem still readable directly; strace -p works. Root cause unknown.
- pgrep -f matches the calling ssh remote command itself -> wrap in scripts, use ps w | grep
- /tmp/logs get wiped periodically on CMU (log cleaner); expect watchers' logs to vanish
- netstat missing on CMU busybox: use `grep -i 1498 /proc/net/tcp` for port 5288

### Still open
- Whether the phone now dials TCP 5288 after receiving proper WifiStartResponse (needs next WPP cycle with new aawppd)
- Socket adoption: fd accepted on 5288 still showed no read/write last check; once the dial happens verify with strace -f
- aap_ready_to_switch call may still be needed client-side
- CMU clock resets to 1970 at boot (no RTC); cosmetic, set via date -s

## Session: corrections WPP definitives (recherche aa-proxy-rs/AARE/elezabi)

### Topologie verifiee (pas de doublon MAC!)
- Le "CMU avec MAC 12:81:40:3f:a5:80" etait une erreur de quoting SSH: les
  guillemets internes etaient manges -> commandes executees sur l'OPI.
  CMU reel: wlan0 7c:fc:3c:ad:1c:b1 @ 10.77.0.10, kernel 3.0.35, associe OK.
- FIX quoting: encoder la commande distante en base64 (echo B64|base64 -d > /tmp/c.sh;
  ssh cmu@... 'sh -s' < /tmp/c.sh). A utiliser pour TOUTE commande CMU complexe.
- 5288 = 0x14A8 (pas 0x14A0) dans /proc/net/tcp.

### Protocole WPP - versions de verite (aa-proxy-rs + openauto + AARE, PAS le doc mrmees)
- Ordre prouve: HU envoie msg1 WifiStartRequest {ip_address=1, port=2} ->
  telephone ACK msg7 (envoye PAR LE TELEPHONE, pas par le HU!) ->
  telephone msg2 WifiInfoRequest -> HU msg3 {ssid=1,key=2,bssid=3,sec_mode=4=8,ap=5=0}
- ATTENTION: le HU ne doit PAS envoyer WifiStartResponse(7) - c'est le telephone
  qui l'envoie. Notre "correction" precedente etait fausse (spec mrmees erronee).
- Champs = 1-indexes (pas 2-6): msg1 ip=1,port=2; msg3 ssid..ap=1..5;
  security_mode WPA2_PERSONAL=8; AccessPointType STATIC=0.
- st=-7 = STATUS_INVALID_HOST = endpoint rejete (pas erreur Wi-Fi).
- Apres msg3: le telephone RESTE SILENCIEUX sur RFCOMM, scanne+joint l'AP en
  ~7s (CONNECTING_WIFI_WITH_TIMEOUT), puis envoie msg6 SUCCESS et compose TCP.
- Listener 5288 DOIT etre ouvert avant la fin du join (RST sinon).
- TLS in-band: telephone = serveur TLS, pas de ClientHello nu.
- RFCOMM: garder le canal ouvert >=10s, repondre aux pings (id=8->9).

### Etat actuel
- Cycle 4->5->1->2->3 complet et propre (aawppd6).
- Listener 10.77.0.10:5288 LISTEN. hostapd OPI = WPA2-PSK/CCMP pur, ch5.
- BLOQUE: le telephone ne tente JAMAIS l'association (0 event hostapd).
  Suspects: Location OFF sur le telephone (scan vide), etat AA cache.
- Test decisif propose: connexion manuelle OPI-CMU pour valider la chaine.

### Avancee majeure - le telephone compose le TCP (2026 session)
- FIX reseau OPI: la chaine nftables inet filter forward a policy=drop et ne
  laissait passer que wlan0->wlan1. Les SYN DNATes vers le CMU etaient droppe's.
  FIX: nft add rule inet filter forward iifname wlan0 oifname wlan0 tcp dport 5288 accept
  -> handshake TCP complet (SYN/SYN+ACK/ACK), telephone tient ~10s puis FIN.
- Endpoint .10 annonce directement -> le telephone compose 10.77.0.10:5288 SANS NAT.
  (le NAT OPI n est plus necessaire; garder la regle forward pour compat .1)
- aap_service ACCEPT()e les sockets (fds visibles, backlog=0, CLOSE_WAIT apres FIN
  telephone) mais N ECRIT JAMAIS: pas de version request, pas de ClientHello.
- Apres TCP accept, le HU DOIT parler en 1er: 'Car requests protocol version v1.1'
  puis TLS in-band dans trames AAP ENCAPSULATED_SSL (canal 0, msg type 3).
  Telephone = serveur TLS, HU = client, mutual TLS, cert HU chaine racine Google.
- Verrou restant: le chemin accept->session TLS dans aap_service ne se declenche
  pas. Patch 0x1b048 (branche inconditionnel adoption Wi-Fi) actif, 0x1b160 et
  0x1ff00 actifs, session=0x300, conn_status rc=0 livre a jciAAPA.
  PROCHAINES PISTES: fd handoff dans le message 0x300/0x118, ou fonction
  aap_* supplementaire a appeler apres conn_status.

### Ressources cles trouvees
- github.com/VitaliyKurokhtin/oem-aa-mod : shims LD_PRELOAD pour aap_service et
  blmjciaapa via <environ_var> dans sm.conf. Connaissent les internes du demon.
- miatafy.com/aa-wireless : produit faisant EXACTEMENT le projet (v74.00.324A,
  BT startup path ajoute au recepteur natif). Prouve la faisabilite.
- AIO issue #36: sur v70 le Wi-Fi AA marchait via headunit-wrapper
  (killall aap_service + relance mode wifi). v74 a perdu ce chemin de demarrage.

### PERCEE - session handle vs slot address (decisif)
- aap_update_info / aap_start_session / aap_device_connection_status prennent
  le HANDLE DE SESSION (*slot, ex 0x4e368), PAS l adresse du slot (0x2b..8ec).
  Avant: tout retournait -1/erreur -> la config Wi-Fi n etait JAMAIS enregistree.
  Maintenant: rc=256 (succes) sur les 3 appels.
- arm_wifi.sh et connwatch.sh corriges pour passer .

### Flux interne prouve par strace (CMU, boot propre)
- accept() dans aap_service (thread 8436) -> msgsnd(queue 327687, 4092B, NOWAIT)
  -> jciAAPA THREAD_700 (3827) recoit 1ms apres -> SessionStatusCb log:
  eCurStatus=AAP_SESSION_STATE_DISCONNECTED, iStatus=280 -> RIEN d autre.
- jciAAPA ne repond PAS sur la file 360456 (celle que lit aap_service 3636).
- Le blocage: la session jciAAPA doit etre dans un etat attente-connexion;
  notre wstart cree la session mais RaceAap reste DISCONNECTED a l arrivee
  de l event. L event ne declenche pas de transition.

### Sequence D-Bus de reference (USB, bus hmi_socket)
jciAAPA (:1.158) emet au branchement telephone:
  AOASessionStatus false -> NotifyStatusMenuInfo false ->
  DisplaySbnInfo 1 -> NotifyDeviceConnection false ->
  AOASessionStatus true -> SendSessionInfo Xiaomi 25113PN0EG 2aa034ca ->
  MDModeDisplayFirstDialog true  (= ecran consentement)
- SendSessionInfo sort de la session (nom+serial du telephone).
- BUT WIFI: reproduire ca -> l ecran consentement doit apparaitre apres TLS.
- Consentement = porte HMI: la session de projection demarre apres accept.

### AP natif stock - jci-wifiap.sh (extrait du firmware)
- SSID = CMU-<MAC wlan0>, canal 1, hw_mode g, OPEN (aucune cle configuree)
- IP AP = 192.168.53.1, udhcpd 192.168.53.20-254
- Note: securite WPP annoncee OPEN(1) serait coherente avec cet AP stock.
  Notre essai annonce WPA2_PERSONAL(8) + OPI-CMU -> a tester avec le profil
  stock si le telephone continue de refuser le join.
- Device DB: /data/devmgr/device0.trfs contient l enregistrement "Xiaomi 17".
- devmgr_config ne contient PAS de flag wifi; dmserver 0 hits "wifi" ->
  le flag bWifiSupport (miatafy) vit ailleurs (bca/nms/aapa ou bdd device).

### Listener 5288 absent au boot propre
- Apres reboot complet: aucun :14A8 dans /proc/net/tcp, meme avec session
  0x302 armee + patches actifs + update_info rc=256.
- Le TcpListener (receiver-lib Google, strings dans aap_service:
  "Initializing wifi projection endpoint with BSSID=...") est cree quand
  aap_service RECOIT l UpdateInfo - pas quand jciAAPA appelle aap_update_info.
- A trouver: le message SysV qui transmet UpdateInfo jciAAPA -> aap_service
  (file 360456?), ou l appel cote serveur qui instancie WifiProjectionEndpoint.
  Trace update_info/wstart: AUCUN msgsnd vers aap_service -> l info ne part
  pas par ce chemin. Il faut peut-etre un type de session different ou un
  flag dans le payload (transport=wifi).

### PERCEE - chemin serveur aap_service (listener 5288 instancie)
- aap_service contient l API serveur complete (ET_EXEC, adresses absolues):
  aap_service_create_session=0x2304c, aap_service_start_session=0x22860,
  aap_service_session_update_info=0x1e7e4, aap_service_stop_session=0x1ff00
  (= le 0x1ff00 qu on patchait deja en bx lr).
- session_update_info(handle, UpdateInfo): UpdateInfo.type=1 -> wifi path;
  exige session+0x38(DeviceInfo.type)!=2 (2=USB rejecte; 1=OK).
  Copie TransInfo dans session+0x184 puis appelle 0x2faa0(+0x28) ->
  instancie TcpListener -> bind/listen :5288.
- create_session(PP out, req, cb, ctx): *out = objet session 0x440,
  [s+0]=self-ptr, [s+4]=inner, [s+0x10]=cb, [s+0x14]=ctx,
  [s+0x28]=GalReceiver, [s+0x38]=DeviceInfo.type, [s+0x15c]=canal comm.
  req+0x180 (0x2b8) copie dans s+0x184. start_session copie
  StartInfo+0x14 (0x88) dans s+0x38 (DeviceInfo).
- Recette qui marche: screate -> start sess 2 (rc=274 mais DeviceInfo
  ecrit) -> poke s+0x38=1 -> supd -> rc=0 -> LISTEN 10.77.0.10:5288.
- aapinject: nouvelles commandes screate, sscan, supd.

### CRASH - reboot en boucle apres dial du telephone
- Notre session a cb=stub bx lr et +0x15c=0 (pas de canal comm).
  Au dial: accept -> aap_tcp_conn_cb -> forward event queue -> crash
  probable (NULL comm) -> watchdog reboot.
- FIX a tester: armer une VRAIE session (celles de l IPC jciAAPA,
  identifiables cb=0x229970 inner!=0 via sscan) au lieu de screate.
  Verifier aussi +0x15c sur les vraies sessions.

### Boucle de reboots - cause identifiee
- blmjciaapa.so sur /jci etait patch�e EN DUR (md5 != .orig) -> crash au
  boot/event AA -> reset en boucle. Rootfs ro -> fix: mount --bind .orig
  par-dessus + restart jciAAPA (retry_count=0: kill ne respawne pas, il
  faut relancer manuellement avec LD_LIBRARY_PATH + LD_PRELOAD oem-aa-mod).
- SECOND facteur: session creee par screate (cb=stub, +0x15c=0) -> crash
  aap_service quand le telephone compose -> reboot. NE PAS utiliser
  screate pour l armement final.
- Vraie session serveur (creee par IPC jciAAPA): +0x10=cb code (ex
  0x2606c/0x229970), +0x15c=canal comm reel, +0x28=GalReceiver.
  Armer CELLE-LA: poke +0x38=1 puis supd -> rc=0 -> LISTEN 5288, et le
  dial telephone ne crashe PAS (verifie: conn TIME_WAIT propre, CMU up).
- update_info rejette si un serveur WiFi deja actif ("An active WiFi
  session is running, TCP server cannot be updated", sess+0x38==2).
  Liberer via close(fd) in-process: aapinject <pid> call <close_off> <fd> libc-2.11.1.so
  (close=0xb1d20 dans libc; fd listener via /proc/net/tcp inode).
- session client jciAAPA: slot = wseg(libaap_interface rw-p dernier)+0x8ec.
  Vide tant que jciAAPA na pas cree de session -> forcer via `csess`
  (aap_create_session, handle ex 0x4e2d8).

=== session 2026-11-30 : serial-check + drain + vraie session armee ===

DECOUVERTES:
- Doc officiel Gearhead (mrmees/open-android-auto docs/phone-side-debug.md):
  CONNECTED_WIFI -> Send WifiConnectStatus SUCCESS -> PROJECTION_INITIATED
  -> CAR.SETUP.WIFI 'Creating socket, attempt 0' -> TCP connect IMMEDIAT.
  Un cycle = une rafale d'essais courte; si le phone etait DEJA associe,
  pas de nouvelle transition -> st=0 envoye mais PAS de dial. Il faut un
  join FRAIS (AP bounce ou toggle Wi-Fi phone) pour obtenir un SYN.
- File broadcast 0xc80e0a80 (msqid varie par boot) se REMPLIT (30 msgs,
  122640 o) -> msgsnd workitem BLOQUE -> tout event gele. Verifie live:
  thread 2902 pendu en msgsnd. FIX: redeployer /tmp/msgdrain + lancer
  'msgdrain <msqid> f' a CHAQUE boot (/tmp wiped). Clef: chercher la file
  a ~30 msgs via ipcs -q.
- aapinject 'supd' exige args complets: supd <sess> <ip> <port> [win ssid
  bssid pass sec chan] - sinon tombe dans le path lib generique
  ('libaap_interface not mapped').
- strcmp(session+0x7c, event+0x44): le SERIAL du telephone stocke dans la
  session doit matcher celui de l'event, sinon drop silencieux. Phone =
  '2aa034ca' (vu dans SendSessionInfo USB). Ecrit a 0x2017cc via 3 pokes
  LE: 0x30316132, 0x61633433, 0.
- OPI a un proxy RESIDUEL :5288 -> 10.77.0.10:5288 (LISTEN 01004D0A:14A8).
  Le phone compose l'IP CACHEE '.1' -> relayee au CMU. Explique les dials
  '.1' observes; l'annonce .10 fonctionne aussi (dials directs vus).

RECETTE ARMEMNT VALIDEE (ce boot):
1. msgdrain sur la file 0xc80e0a** pleine
2. sscan -> vraie session 0x201750 (cb=0x2606c, +0x15c=0x2031d0 comm reel)
3. pokes: +0x38=1 (dev type wifi), +0x7c='2aa034ca\0'
4. fermer tout listener 5288 stale (call close(fd) via inode /proc/net/tcp)
5. supd 0x201750 10.77.0.10 5288 -> rc=0 -> LISTEN 0A004D0A:14A8
6. cycle WPP frais (kill aawppd + relance) -> attendre SYN

BLOQUE ACTUEL: phone sur OPI-CMU mais n'emet pas de SYN apres st=0 car
deja associe (pas de transition). Prochaine action: join frais puis cycle.

=== session 2026-11-30 (suite) : dial emule + blocage +0x160 ===

ACQUIS:
- iptables INPUT CMU = policy DROP; port 5288 pas autorise par defaut!
  OBLIGATOIRE a chaque armement: iptables -I INPUT 1 -p tcp --dport 5288 -j ACCEPT
  (sans ca: SYN timeout cote client, listener invisible). A ajouter dans arm_wifi.sh.
- Alfa AWUS036AXM sur OPI: Wi-Fi mt7921u OK (wlx00c0cabb6d60) mais BT hci0
  ne s'init pas (Opcode 0x0c03 -110, reset timeout meme apres rebind USB).
  Pas utilisable pour BT pour l'instant. Bluez installe (apt ForceIPv4).
- TEST SANS TELEPHONE: python socket vers 10.77.0.10:5288 depuis OPI =
  dial equivalent -> accept() vu dans strace aap_service (fd 105/106).
  Plus besoin du phone pour tester l'adoption!
- Serial +0x7c: remis a 0 (les deux vides matchent; le poke 2aa034ca
  causait potentiellement un mismatch).
- relay5288.py OPI relance (python, log=rien). /tmp persiste sur OPI.
- wppw.sh watcher pts->aawppd deploye sur CMU.

BLOCAGE ACTUEL (apres accept):
- accept() OK, puis RIEN: pas de msgsnd vers jciAAPA, pas de read fd.
- Workitem 0xf requiert session+0x160 (liste noeuds conn) non-NULL
  ET +0x150 (buf marshal). +0x150=0x205388 rempli ptr mais contenu 0,
  +0x160=0 -> drop silencieux avant marshal.
- A trouver: QUI cree les noeuds conn dans session+0x160 (probablement
  un appel client type conn_status prealable, ou callback transport
  non cable). session+0x14c=0 (flag attente devconn).
- API client libaap_interface: PAS de call 'accept/connect'; le plus
  proche = aap_device_connection_status (req 0x2008) dont le handler
  clear +0x14c. Hypothese: le pending conn node est cree par une req
  client AVANT l'arrivee du SYN (chicken-and-egg resolu par pre-arm).
- Alfa AWUS036AXM BT: INUTILISABLE sur OPI. Bug upstream connu MT7921AU
  (hci0 Opcode 0x0c03 -110 au HCI_Reset): race probe wifi/bt, fixe par le
  patch 'don't reset USB at probe' present seulement dans kernels recents
  (marche sur 6.16.8 x86 selon morrownr/USB-WiFi#495). Echoue meme avec
  mt7921u blackliste + rebind + re-enumeration sur 6.18.64-sunxi.
  Alfa ne fournit AUCUN driver BT Linux (le 'driver Linux' officiel n'est
  qu'un stub renvoyant a mt7921u in-kernel). Alternative si besoin: autre
  dongle BT, ou brancher l'Alfa sur machine kernel>6.16 x86.

## 2026-11-29 � Session adoption deadlock (analyse fine)

### Confirm� en live (dial �mul� OPI -> 10.77.0.10:5288)
- \ccept()\ OK dans aap_service (thread listener 8716)
- Event marshal� -> \msgsnd(327687)\ -> consomm� par thread 2961 de aap_service
- Puis RIEN : pas de msgsnd vers jciAAPA, pas de read/write sur la socket
- -> l'event est aval� par le consumer interne de aap_service (pas forward� au cb client)

### jciAAPA
- Tourne: pid 2827 (\L_jciAAPA\ = sm_svclauncher -l jciAAPA /jci/aapa/blmjciaapa.so)
- pidof jciAAPA ne matche pas (comm=sm_svclauncher) -> utiliser 'ps w | grep L_jciAAPA'
- /jci/aapa/ contient blmjciaapa.so + .orig

### aap_device_connection_status (libaap_interface+0x1c01c)
- arg0 = POINTEUR vers struct dont [arg0] doit == objet global lib (pas un index!)
- arg1 = status struct, [arg1]=code (0x100=accept, 0x101...)
- rc 256/257 = codes d'ERREUR (handle invalide), pas succes
- Le vrai handle = celui rendu par aap_start_session cote client (stocke par jciAAPA, inconnu)
- TODO: trouver ou jciAAPA stocke le handle de session (global blmjciaapa / heap)

### Chemin workitem 0xf (0x1b0dc)
- attend noeud pending-conn en session+0x160 (cree ailleurs)
- req 0x2008 handler (0x1ab74): strcmp(session+0x7c, payload+0x58); clear +0x14c si match
- +0x14c = flag 'conn request in flight' - set ailleurs (probablement au forward)

### Canal comm session 0x201750
- +0x15c = 0x2031d0 : obj {vtable 0x203210, sess? 0x1fdb38, fn 0x1f064, fn 0x1ef4c}
- 0x1fdb38 = ANCIENNE session screate -> ce channel pourrait etre le canal legacy

### Alfa AWUS036AXM
- BT inutilisable sur OPI (kernel 6.18.64-sunxi > 6.16, fix present mais echec -110)
- Hypothese: quirk USB host sunxi (pas xHCI). Test possible: Raspberry Pi / ai-server 7.0.0-43

### Prochaine etape
- Trouver le handle de session client dans jciAAPA (scan heap pour pattern, ou
  breakpoint sur aap_start_session retour), puis conn <vrai_slot> 0x100 pendant dial

=== session 2026-11-30 (fin) : PERCEES - ARP, +0x160, conn_status, dial tient ===

## Bug ARP critique (cause principale des "pas de dial")
- Le CMU (wl12xx, kernel 3.0.35) NE REPOND PAS aux ARP broadcast sur OPI-CMU :
  ses reponses ARP partent jamais (verifie tcpdump cote OPI : requests who-has
  10.77.0.10 en boucle du phone, zero reponse). Sa table ARP apprend les
  stations (il RECOIT les broadcasts) mais n emet pas de reply.
- Consequence : phone/OPI/PC ne resolvent pas 10.77.0.10 -> SYN jamais envoye.
- FIX OPI : entree ARP statique
    sudo ip neigh replace 10.77.0.10 lladdr 7c:fc:3c:ad:1c:b1 dev wlan0 nud permanent
- FIX PHONE : /tmp/arp_spoof.py sur l OPI - AF_PACKET responder qui forge les
  ARP replies "10.77.0.10 is-at 7c:fc:3c:ad:1c:b1". Des son lancement le phone
  dial 5288 immediatement. TOUJOURS le lancer pendant les tests OPI-CMU.
- A terme (AP natif CMU) ce bug disparait : la stack du CMU repond elle-meme.

## N�ud de connexion session+0x160 : RESOLU
- Cree par aap_service!0x20660(session) - constructeur transport wifi qui
  alloue le node 0x24B (sem_init @+0x14 via 0x601d4, session @+0x10) et le
  stocke en session+0x160. Appele depuis 0x21e78 et 0x229f8 (chemin update).
- En pratique jamais appele par notre armement -> appel direct:
    aapinject <aap_pid> mkconn <session>
  (nouvelle op do_mkconn ajoutee dans aapinject.c, appel absolu 0x20660)
- Apres mkconn: session+0x160 = 0x1ff108 (node cree) -> workitem 0xf passe.

## conn_status : la bonne forme (corrige)
- FAUX : conn <valeur *slot> 0x100 (rc=256 = handle invalide).
- JUSTE : conn <slot_addr> 0x100 -> rc=0 (arg0 = pointeur de slot, la lib
  dereference vers l objet global). connwatch.sh corrige: conn $SLOT 0x100.
- MAIS le payload doit aussi porter le serial phone : handler 0x2008 fait
  strcmp(session+0x7c, payload+0x58) -> ajout CONN_SERIAL env dans do_conn2,
  serial copie a payload+0x58. connwatch exporte CONN_SERIAL=2aa034ca.
- session+0x7c (serial attendu cote serveur) poke avec "2aa034ca" (serial du
  Xiaomi envoye dans son WifiVersionResponse id=5).

## Etat des connexions apres tous les fixes
- Phone dial 10.77.0.104 -> 10.77.0.10:5288 : ESTABLISHED PERSISTANT (60s+)
  au lieu de CLOSE_WAIT en ~8s. conn_status rc=0 x4 envoyes pendant.
- aap_service accept()e les sockets (CLOSE_WAIT Recv-Q=1 = donnees recues
  puis FIN phone, appli ne lit pas).
- strace aap_service : msgsnd repetes vers queue 327687 (4092B) = les events
  de connexion SONT marshales vers jciAAPA maintenant.
- strace jciAAPA (pid 2845) : thread 2959 en msgrcv(327687) permanent.

## Verrou RESTANT : etat RaceAap cote jciAAPA
- jciAAPA recoit l event conn MAIS RaceAap reste AAP_SESSION_STATE_DISCONNECTED
  -> pas de transition, pas de reponse, pas de TLS -> le phone finit par FIN.
- Notes anterieures : "la session jciAAPA doit etre dans un etat
  attente-connexion; wstart cree la session mais RaceAap reste DISCONNECTED".
- A trouver : comment RaceAap entre en etat CONNECTING/attente (dans le flux
  natif USB c est au plug telephone / appui AA). Pistes: RaceAap::Init(0x8c7b4),
  RaceAap::StartSession (0x8dc00 appelle aap_start_session), ou poke du champ
  d etat dans l objet RaceAap (scan heap jciAAPA pour eCurStatus).

## Sequence de test qui marche (recette)
1. arm_wifi.sh (session 0x201750, listener 10.77.0.10:5288, iptables, msgdrain)
2. aapinject <apid> mkconn 0x201750   -> +0x160
3. pokes serial: poke 0x2017cc 0x30616132 ; poke 0x2017d0 0x61633433 ("2aa034ca")
4. connwatch <jpid> <slot> (version CONN_SERIAL)
5. OPI: ip neigh replace 10.77.0.10 + python3 /tmp/arp_spoof.py &
6. hostapd_cli deauthenticate <phone> -> phone rejoin -> ARP reply forgee ->
   SYN -> ESTABLISHED -> conn_status rc=0 -> ...adoption encore a finir

## Divers appris
- OPI: sudo -n marche pour ip/hostapd_cli/tcpdump (fuxio passwordless sudo partiel)
- pkill -f <pattern> tue le shell ssh lui-meme si le pattern est dans sa cmdline:
  utiliser pgrep -f "motif_tronque" + kill, ou grep "[x]" trick
- wppw.log cycle complet observe: id4 ver-req -> id5 ver-resp(serial+uuid)
  -> id1 start-req -> id2 info-req -> id3 creds -> id7 phone-ack -> id6 st=0
- Xiaomi serial WPP: "2aa034ca", uuid "200952e1-3a77-4546-..."

## === SESSION 2024-xx (fin de journee, point de sauvegarde) ===

## Etat au coucher
- CMU rebooted (propose par user comme trigger AA au lieu du BT toggle).
- Post-reboot: aap_service=2840, jciAAPA relance via "LD_LIBRARY_PATH=/jci/lib:/jci/sm /jci/sm/smctl -r -n jciAAPA" (PID variable, retry_count=0 -> PAS de restart auto si crash).
- jciAAPA "pgrep -f jciAAPA" matche le shell distant -> utiliser: for p in $(pidof sm_svclauncher); do grep -a -q blmjciaapa /proc/$p/cmdline && echo $p; done
- SM_SVC_CMD_STOPPED vu dans /tmp/smevents.txt = jciAAPA arrete (crash precedent), PAS un crash-loop.
- /tmp WIPED au reboot: tout redeployer depuis l''OPI (copies dans /tmp de l''OPI).

## Armement post-reboot (arm_wifi.sh mis a jour, v2)
- WSEG=0x2b8c6000, slot=0x2b8c68ec, session client=0x5ac60 (creee AUTO au boot par jciAAPA, pas besoin d''attendre le phone).
- aap_update_info(handle) rc=256 toujours (signature differente? peut-etre slot aussi).
- aap_start_session(slot) rc=0 <<< PREMIERE FOIS. Client session DEMARREE.
- start_session serveur: rc=0 cette fois, etat ->0x301 stable.
- sscan retourne des FAUX POSITIFS (0x20a43c, 0x2ade3a74, 0x2ae3c518, 0x2aec97xx):
  on a poke 0x38=1 et serial dans des objets non-session -> risque corruption.
  Seul 0x201750 est la vraie (meme adresse a chaque boot, cb=0x2xxxxx, +0x15c!=0).
  TODO: restreindre sscan aux sessions +0x15c!=0 ET cb in [.text] ET +0x38 raisonnable.
- Serial session+0x7c EFFACE par le traitement de l''event conn (observe 2x):
  le workitem 0xf tourne et reset le champ -> re-poker juste AVANT le dial,
  ou trouver qui le remplit nativement.
- conn_status(slot,0x100,serial=2aa034ca) rc=268 (nouveau code, sens inconnu;
  avant restart jci: rc=0 avec session non-startee; apres start rc=0 -> rc=268).
- mkconn rc=725697052 sur faux positif, mais node cree sur la vraie (0x293cd8).

## Dial observe ce soir
- Phone SYN_RECV une fois (ARP incomplete cote CMU vers 10.77.0.104!).
- FIX ARP retour: "arp -s 10.77.0.104 32:37:1f:5b:e5:79" sur CMU (PERM).
  Les DEUX sens ont le bug ARP: phone->CMU via arp_spoof.py sur OPI,
  CMU->phone via arp -s sur CMU. A FAIRE A CHAQUE BOOT.
- Puis ESTABLISHED ~9s -> CLOSE_WAIT Recv-Q=1 (phone envoie le 1er byte?,
  aap_service ne lit pas) -> phone timeout ~7-10s -> backoff.

## Protocole confirme
- Apres WifiConnectStatus st=0, phone doit dialer sous ~7s
  (CONNECTING_WIFI_WITH_TIMEOUT). En backoff apres N echecs -> besoin cycle BT.
- HU doit parler EN PREMIER apres accept ("Car requests protocol version v1.1")
  -> Recv-Q=1 = phone attendait, aap_service n''a jamais lu/ecrit.

## TODO demain (ordre)
1. CMU: arp -s 10.77.0.104 32:37:1f:5b:e5:79 (si reboot) + OPI arp_spoof.py actif.
2. Redeploy /tmp/* si reboot. smctl -r -n jciAAPA si STOPPED.
3. sh /tmp/arm_wifi.sh -> attendre "aap_start_session rc=0" + "start_session rc=0".
4. Verifier qu''UNE SEULE session serveur est armee (0x201750); corriger sscan.
5. Re-poker serial session+0x7c JUSTE avant dial (connwatch pourrait le faire:
   ajouter poke 0x2017cc/0x2017d0 dans la boucle quand ESTABLISHED vu).
6. Deauth phone OU BT toggle -> dial -> observer:
   - strace -f -p 2840 -e trace=accept,read,write,msgsnd pendant dial
   - si accept+msgsnd OK et jciAAPA (sess started) consomme -> TLS doit partir.
7. Decoder rc=268 vs rc=0 de conn_status; trouver dans libaap_interface la
   table des codes retour.
8. Verifier aap_update_info signature (arg0 slot comme conn/wstart?).
9. Tuer la connexion stale 10.77.0.1->5288 (process sur OPI, a identifier)
   qui fait spammer conn_status rc=268.

## Rappel architecture finale (inchangé)
phone <-> AP NATIF CMU <-> aap_service. OPI = banc d''essai seulement.

## === Avancees (apres-midi) ===
- session+0x7c = IP du pair ("10.77.0.104" LE: 0x372e3031,0x2e302e37,0x00343031),
  PAS le serial. Le strcmp du workitem 0xf compare a conninfo+0x44 (peer).
- connwatch/conn_status CORROMP +0x7c: le reject du strcmp handler 0x2008
  (bne @0x1ab8c) efface le champ quand serial != session+0x7c.
- PATCHES decisifs (aap_service):
  - poke 0x1b150 0xe1a00000  (nop reject strcmp workitem 0xf)
  - poke 0x1ab8c 0xe1a00000  (nop reject strcmp handler 0x2008)
  Apres ca: accept(fd) -> msgsnd(327687) -> jciAAPA msgrcv=4092. LIVRE.
- accept thread = 7493; marshal thread = 3096; jciAAPA reader thread = 3094.
- aap_service a un thread qui spin recv(fd118)=0 (conn adoptee morte, EOF loop)
  = preuve qu''une conn A ETE adoptee avant; ne tue pas le workitem.
- BLOCAGE ACTUEL: jciAAPA consomme le 0x118 mais ne renvoie pas la reponse
  (conn_status accept) -> fd jamais attache au channel -> pas de version
  request TLS -> phone timeout ~7s -> CLOSE_WAIT Recv-Q=1.
- conn_status via lib (connwatch) retourne desordre rc=268 / garbage 730646764.
- Hypotheses suivantes: (a) RaceAap pas en CONNECTING malgre wstart rc=0;
  (b) la reponse passe en shm mais le 0x2008 ne valide pas;
  (c) jciAAPA attend un event supplementaire (device-ready 0xe?).
- TODO: lire /tmp/Log.txt_00.log pour "ReceiveSessionStatus" (fichier gros,
  grep cible), verifier etat RaceAap dans le heap jciAAPA, tracer le handler
  de l''event 0x118 dans blmjciaapa.so (offset a trouver via msgrcv caller).
- Phone dial = ~1 par cycle BT; deauth AP ne retrigger plus (backoff Android).
  Trigger fiable = toggle BT telephone.

== Session 2025-xx (suite): chaine complete jusqu''a jciAAPA, socket tenue ==

NOUVELLES DECOUVERTES:
- msgdrain sur queue broadcast 0xc80e* CASSAIT l''import contacts (PBAP):
  il volait les messages IPC des autres services. RETIRE de arm_wifi.sh.
- aawppd meurt a chaque coupure BT ("channel closed") -> boucle de relance
  sur le CMU (equiv. wppwatch) indispensable: while true; aawppd...; sleep 1.
- WPP sert bien: echange complet id 4/5 -> 1/2 -> 3/7 -> 6 st=0 observe.
- aap_service accepte + msgsnd vers queue jciAAPA (327687) = OK
  (verrou workitem 0xf leve par NOP du strcmp @0x1b150).
- ReceiveSessionStatus (blmjciaapa+0x7bd54): pour status=0x300/code=0x118,
  teste AapConnectionManager+0xdc; accepte (call 0x777d8) si in {1,2,3}.
  AapConnectionManager = AapProc+0x98; AapProc statique @vaddr 0xf9350;
  runtime = base rw-p blmjciaapa + 0x44c4. L''etat revient a 0 (reset state
  machine) -> poke instable. SOLUTION: nop le bne @ blmjciaapa+0x7bfd0
  (instr 0x1a000000) qui skippe le bl ->0x777d8. Patch stable.
- aap_service attend les reponses client sur SA queue msgrcv(360456).
- Queue jciAAPA varie par boot (327687, puis 622603...).

RESULTAT ACTUEL (patch 0x7bfd0 applique):
- Phone dial -> accept() -> msgsnd -> jciAAPA msgrcv(4092)
- 2 conns ESTABLISHED >12s (avant: timeout 7s -> CLOSE_WAIT) = socket tenue
- MAIS tcpdump 5288 = silence: pas de VERSION_REQUEST ecrit, pas de TLS.
  Le chemin 0x777d8 (accept) tourne mais le "start io" n''ecrit rien.
- conn_status (client libaap) retourne garbage (730609900) � l''appel
  IPC/shm ne transmet plus. connwatch tue.

PATCHES aap_service (pokes runtime, offsets fichier):
  0x1b048 -> 0xea000023 ; 0x1b150 -> nop ; 0x1b160 -> nop ;
  0x1ff00  -> bx lr  ; 0x1ab8c -> nop
PATCH jciAAPA (adresse ABSOLUE = base r-xp blmjciaapa + 0x7bfd0):
  nop le bne du test etat connmgr+0xdc

PROCHAINE PISTE:
- Desassembler 0x777d8 (chemin accept dans ReceiveSessionStatus): que
  fait-il du fd/conn? Cherche le write VERSION_REQUEST ou le signal
  vers aap_service qui arme le reader thread.
- Verifier si le "conn_status" doit partir via shm libaap_interface
  (pas msgsnd) et quel handler le consomme cote aap_service (0x2008?).
- Verifier conn client slot vs handle: conn_status garbage = args faux?


================================================================
SESSION 2025 � CHAINE NATIVE COMPLETE DECODEE
================================================================

OBJECTIF (rappel): telephone -> CMU direct, pas d'intermediaire
final. OPI = instrument de diag temporaire uniquement.

----------------------------------------------------------------
1. CHAINE NATIVE aap_service (desassemble, fw 74.00.324)
----------------------------------------------------------------

TcpListener::run            @0x318c0  (boucle accept)
  wait_for_data(listenfd) -> ales_osal_socket_accept @0x5d8c4
  -> update_fd(this, fd)    @0x31828  (fd -> +0x98, ou +0x9c si flag+0xa0)
  -> (*(listener+0xc0))(listener+0xc4)   // callback "new conn"

TcpListener C1 @0x3121c: (TransInfo*, cb, ctx) -> +0xc0=cb +0xc4=ctx
  cb live = recv_tcp_conn @0x2f5c8  (vu en runtime sur listener port 5288)
  recv_tcp_conn(ctx=transport): (*(transport+0x1c))(transport+0x20)
    transport+0x1c live = aap_tcp_conn_cb @0x1ef4c
    transport+0x20 = session (0x201750)

aap_tcp_conn_cb @0x1ef4c:
  construit AAP_EventWrapper: [+8]=0x303, [+0xa18]=1, [+0xa20]=evt ptr
  -> create_and_add_event_queue @0x1ed40 (session, session[0], &evt)
     exige session+0x20 (WorkQueue) != NULL sinon DROP silencieux
     -> SessionReqWorkItem -> WorkQueue::queueWork
     -> workitem handler ~0x2008: valide session (gardes),
        msgsnd {0x300,0x118} vers jciAAPA, puis au retour
        conn_status: aap_service_start_session + Thread::start(session+0x160)
     -> reader thread: get_socket_fd() lit +0x98 -> VERSION_REQUEST

Session saine (post-arm): +0x00=self, +0x20=WorkQueue, +0x158=state obj,
  +0x160=conn node (Thread object, vtables 0x1f4168/0x1f41ac, +0x10=session)

----------------------------------------------------------------
2. LE DEADLOCK PRECISEMENT LOCALISE
----------------------------------------------------------------

- accept + event -> msgsnd vers jci OK (msgrcv 327687 = 4092B vu)
- conn TCP reste ESTABLISHED (telephone attend VERSION_REQUEST,
  ne ferme plus a 7s quand la session est arme correctement)
- MAIS conn_status -> rc=268 = "pas de requete pending" :
  jciAAPA n'enregistre jamais la demande -> aap attend reponse,
  telephone attend VERSION_REQUEST, les deux timeout / "ne repond pas"
- connmgr+0xdc reste a 0 : le chemin "connected" (0x7bf50:
  AAPA_SendSessionInfo, +0xdc=2, SelectConnectMode,
  StartSendVehicleData) n'est jamais atteint.

Hypothese courante: dans le flow jci, l'event 0x300/0x118 n'arme
que le watchdog; la creation de la "requete pending" se fait dans
le flow d'introduction BT/WPP natif (que Mazda n'a pas shippe).
Sans cette etape, l'event est orphelin -> rc=268.

----------------------------------------------------------------
3. PATCHES RUNTIME ACTUELS (diag, a remplacer par legit paths)
----------------------------------------------------------------

aap_service (offsets fichier, appliques par arm_wifi.sh):
  0x1b048 -> 0xea000023 ; 0x1b150 -> nop ; 0x1b160 -> nop
  0x1ff00 -> bx lr ; 0x1ab8c -> nop
jciAAPA/blmjciaapa:
  NOP du bne state-check connmgr+0xdc dans ReceiveSessionStatus.
  ATTENTION offset variable selon variante chargee:
    originale: +0x7bffc (bne 0x1a000053)  [+0x7bfd0 est un ldr]
    libpatch : +0x7bfd0
  arm_wifi.sh scanne 0x7bfd0..0x7c000 pour trouver le bne.

----------------------------------------------------------------
4. RECHERCHE EXTERNE (sources)
----------------------------------------------------------------

- open-android-auto (mrmees) docs/channels/wifi-projection.md:
  pipeline BT SDP UUID 4de17a00-52cb-11e6-bdf4-0800200c9a66 ->
  RFCOMM WPP (11 msg types) -> credentials -> phone join HU AP ->
  TCP 5288 -> TLS 1.2 (phone=server, HU=client, MUTUEL) -> AA normal.
  WPP msg1 WifiStartRequest(HU->phone ip/port), 4/5 version,
  6 WifiConnectStatus. Le WPP = l'introduction du device.
- AARE docs/certificates.md: TLS mutuel, cert phone = CarService/
  Google Automotive Link root (leaf expire 2026-12-31). HU cert
  doit chainer au meme root. AUTH_COMPLETE msg4 status 0=ok.
- Miatafy AA Wireless (closed beta, meme fw 74.00.324A): leur statut
  "phone joins car Wi-Fi and opens first full wireless session" =
  UP NEXT -> ils n'ont pas encore fini non plus. Nous = plus loin:
  session AA lancee (notif "ne repond pas"), sockets tenues.
- oem-aa-mod (VitaliyKurokhtin): LD_PRELOAD shims via sm.conf
  <environ_var> par service -> propre, reversible, par-PID.

----------------------------------------------------------------
5. OUTILS CREES (tous cross-compiles OPI: arm-linux-gnueabihf-gcc -static)
----------------------------------------------------------------

/tmp/aapinject : ptrace inject poke/peek/scan/conn/call.
/tmp/aawppd    : repond WPP sur pts BCA (usage: <pts> ssid key bssid ip port [-f]).
/tmp/connwatch.sh : poll netstat -> conn_status sur ESTABLISHED.
/tmp/arm_wifi.sh  : arme tout (client sess, server sess, NOPs, ARP,
                    listener check). PLUS DE msgdrain (cassait import contacts).
/tmp/qpeek     : msgrcv MSG_COPY (copie sans consommer). Usage qpeek qid [sz] [pos].
/tmp/qspy      : mini-strace ptrace, dump buffers msgsnd/msgrcv (r7=nr,
                 entry/exit tracking). Usage qspy pid [qid].

Pieges connus:
  - strace -f + aapinject = ptrace conflict (attach refused). Kill strace d'abord.
  - msg queues: 327687=input jci, 557070=?, 229382=broadcast 0xc80e
    (status periodiques non-AA; anciennement manges par msgdrain).
  - /dev/pts/0 = canal RFCOMM AA; disparait quand BT coupe -> aawppd
    doit attendre sa reapparition (boucle, diag only).
  - Busybox strace ne dump pas les buffers msgrcv.
  - Backoff Android: apres echecs, pas de redial sans cycle BT
    (ou reboot CMU + deauth = cycle frais complet).

----------------------------------------------------------------
6. PROCHAINES ETAPES
----------------------------------------------------------------

1. Trouver dans blmjciaapa ou le flow BT/WPP natif enregistrerait
   le device/pending-request -> le reproduire au lieu de NOPs.
2. Alternative: msgsnd forge de l'event "connected" vers jci une
   fois le format message capture (qspy en place).
3. Objectif final: supprimer TOUS les NOPs -> invoquer les vraies
   fonctions (device registration + conn_status natif).

## 2025-12 session (round 2) — architecture des guards decodee

### Qui arme quoi (libaap_interface.so, offsets verifies par objdump)

- `session+0x14` (readiness): arme par `aap_create_session` — la session
  creee via `csess` a +0x14=1 nativement. PAS besoin de poke.
- `session+0xc0` (channel-ready): arme UNIQUEMENT par
  `provide_callback_to_application` (+0x15d2c) — le dispatch d'event
  de la lib. c-a-d: quand l'event TCP-conn {0x303} d'aap_service est
  route vers la bonne session/pending, la lib arme +0xc0 elle-meme.
  `aap_device_connection_status` (0x1c01c) EXIGE +0xc0!=0 sinon rc=268.
  `aap_start_session` (0x18794) EXIGE AUSSI +0xc0==1 (0x1891c).
- `conn_status` pose req+0xc=0x8c et req+0x10=status elle-meme dans la
  lib (0x1c1ec-0x1c200) — pas besoin de les remplir dans le payload.

### Le vrai probleme (impasse actuelle)

- Les conns injectees/wstart se BLOQUENT dans
  `comm_create_send_req_and_wait_for_response`: aucune reponse ne revient
  JAMAIS d'aap_service (ni pour 0x2008 ni pour 0x2001).
- Hypothese forte: notre session client (creee via csess, 0x4e2f8) n'est
  pas enregistree dans la table de routage comm de jciAAPA — le request
  part dans le vide. La registration se fait dans le flow natif de
  creation de session DANS jci (pas juste aap_create_session isole).
- L'event {0x303} d'accept arrive bien a jci (pending visible) mais est
  route vers un autre objet pending -> +0xc0 jamais arme sur notre session.

### Decouvertes serveur

- aap_service cree lui-meme des sessions serveur type=1 (wifi) a chaque
  accept TCP sur 5288 (sscan: 0x2b66f570, 0x2b686aa4) — screate inutile.
- aap_service stdout/stderr -> fifos /tmp/redirlogs/* draines par
  process-log -> /var/log/running_log/log. Aucun tag 'aap' visible:
  ales_print_log va ailleurs (Log Worker interne).

### Piege operationnel resolu

- arm_wifi.log a rempli /tmp (93MB, boucle peek) -> No space left.
  Purger les logs en debut de session.

### Prochaine voie (a discuter)

Au lieu d'injecter des appels dans jciAAPA (fragile, orphelin), etudier
le flow natif complet: comment jciAAPA cree lui-meme la session client
quand un device AA se presente (BT SDP announce?). Le event-handler 0x118
dans blmjciaapa et son appel a provide_callback_to_application est le
chainon manquant — si on declenche ce handler avec le bon event, la
lib arme tout seule (+0xc0) et le conn_status natif suit.

### Regles du protocole AA wireless (doc open-android-auto + captures reelles)

Source: github.com/mrmees/open-android-auto docs/channels/wifi-projection.md
et docs/phone-side-debug.md (timeline logcat Gearhead reelle).

Pipeline complet impose par Google:
  BT pair -> SDP (UUID 4de17a00-52cb-11e6-bdf4-0800200c9a66, port 2240)
  -> RFCOMM -> WPP -> phone joint l'AP -> phone DIAL TCP -> TLS
  (phone=serveur TLS, HU=client TLS) -> framing AA standard (= USB).

Ordre WPP reel sur le canal RFCOMM [u16be len][u16be msgid][proto]:
  HU  >> 4  WifiVersionRequest  {major=1,minor=6, chans MHz repetes f3, ap f4}
  ph  << 5  WifiVersionResponse {serial AA phone, ex "2aa034ca"}
  HU  >> 1  WifiStartRequest    {ip_address=1, port=2}  <- endpoint TCP
  ph  << 7  WifiStartResponse   {status=3: 0=SUCCESS}   OU << 2 WifiInfoRequest
  HU  >> 11 WifiSetupInfo       {major,minor,setup_token=3,
                                 wpp_endpoint=4{ip=1,port=2},
                                 ap_info=5{ssid=1,key=2,bssid=3,sec=4,type=5,chans=6}}
      (ou >> 3 WifiInfoResponse legacy {ssid=1,key=2,bssid=3,sec=4,type=5})
  ph  << 6  WifiConnectStatus   {status=1: 0=SUCCESS, -7=INVALID_HOST}
  id 8/9 = ping/pong keepalive (~1s pendant le join, 7000ms timeout cote phone)

Apres WifiConnectStatus SUCCESS le telephone DOIT:
  GH.WIRELESS.SETUP -> PROJECTION_INITIATED
  CAR.SETUP.WIFI "Creating socket, attempt 0" -> SYN vers ip:port annonce
  puis attendre le TLS ClientHello DU HU (le HU est client TLS).

Contraintes verifiees:
- Le telephone dial l'IP annoncee dans WifiStartRequest, quelque soit
  l'hote (teste: 10.77.0.1 OPI-proxy, puis 10.77.0.10 CMU natif).
- Le phone rejette un WifiVersionRequest sans canal 5GHz
  (STATUS_NO_SUPPORTED_WIFI_CHANNELS -8): envoyer la liste complete.
- setup_token stable par HU ("CMU1"): le phone cache les credentials
  sous ce token (WIRELESS_WIFI_CREDENTIALS_CACHE).
- WifiConnectStatus != 0 -> le HU renvoie StartRequest+SetupInfo.
- Si le phone garde une socket zombie ou un backoff, il reste associe
  mais n'emet RIEN (pas meme ARP who-has): le seul symptome fiable
  d'un vrai dial est un SYN (ou ARP) vers l'endpoint annonce.
- IMPORTANT: toujours verifier que le binaire /tmp/aawppd deploye
  correspond a la source (un vieux binaire a fait perdre des heures:
  log "WifiStartResponse received - DONE" absent du code actuel).

## Session AP-mode natif (CMU = AP direct) — avancee majeure

### Architecture validee de bout en bout
- CMU wlan0 en AP natif (hostapd, SSID CMU-<mac>, 192.168.53.1, udhcpd .20-.254)
  = le design natif du firmware (jci-wifiap.sh, WifiProjectionService).
- Telephone: associe direct a l'AP du CMU, DHCP .20, DIAL 192.168.53.1:5288
  -> ESTABLISHED observe 2x. AUCUN intermediaire dans le chemin de donnees.
- OPI: spectateur via Ethernet (192.168.68.125) + wlan1 client du CMU AP.
  Connaitre le BSSID: lock wpa_cli bssid <netid> 7c:fc:3c:ad:1c:b1 sinon il
  s'accroche a Enikma (meme canal 2432/2442).

### Pieges resolus ce run
- iptables INPUT policy DROP: regle `iptables -I INPUT -i wlan0 -p tcp
  --dport 5288 -j ACCEPT` OBLIGATOIRE en AP mode (sinon SYN jetes, 0 RST).
- Ordre AP: hostapd -B AVANT ifconfig 192.168.53.1 (sinon IP perdue).
- Revert post-test = `reboot` (le retour manuel client foire: IP non restauree).
- Logs en /data/ (tmpfs /tmp efface au reboot).
- Driver WL1271: AUCUNE combinaison d'interfaces valides (iw list) ->
  jamais STA+AP simultane, dans aucun sens.
- sscan rend des faux positifs massifs (sessions 0x2af2a7xx, 0x2b57xxxx):
  filtrer +0x15c!=0 ET cb in [.text]; vraie session = 0x201750 (stable
  entre boots). Les supd sur faux positifs rendent des rc garbage.

### Blocage residuel (precis)
- Telephone dial -> ESTABLISHED -> envoie 1 byte (Recv-Q=1) -> timeout
  ~7-10s -> CLOSE_WAIT. aap_service n'ecrit jamais VERSION_REQUEST.
- jciAAPA affiche "Android Auto ne repond pas" = son watchdog a tire ->
  l'event TCP arrive bien a jci mais ORPHELIN: pas de pending-request
  enregistree pour le device (conn_status rc=268).
- Chainon manquant = l'enregistrement du device dans jciAAPA, fait
  nativement par le flow BT/WPP (AapConnectionManager::StoreDeviceInfo /
  handler pairing / WifiCredentialsRequest). aawppd fait le WPP sans
  notifier jci -> a reproduire: invoquer l'enregistrement AVANT le dial.
- Piste: D-Bus signal SendSessionInfo{deviceName, serialId} + e_devmgr
  path; sniff dbus-monitor possible pour voir les notifs jci (DNR dialog).

### Workflow reproductible AP-test
1. CMU boot client (SSH via OPI-CMU). Deploy /tmp/* depuis OPI /tmp.
2. setsid /tmp/ap_test.sh (AP 300s -> reboot auto). Surveiller via OPI
   Ethernet: wpa_cli wlan1 select_network CMU + ip addr add .50/24.
3. Telephone joint seul via WPP (aawppd annonce CMU-ssid/bssid/53.1:5288).
4. Apres reboot: /data/ap_test.log + /data/arm_wifi.log persistent.

## PIEGE CRITIQUE - toolchain + race de deploiement (a ne JAMAIS refaire)

### Binaires "not found" alors qu'ils existent
- arm-linux-gnueabihf-gcc produit des binaires qui demandent
  /lib/ld-linux-armhf.so.3 -> ABSENT sur le CMU (il a seulement
  /lib/ld-linux.so.3). exec() renvoie ENOENT = "not found" meme si le
  fichier est present -> heures perdues a croire a un probleme de copie.
- REGLE: toujours compiler avec `-static` (pas de toolchain gnueabi
  dispo sur l'OPI, seul gnueabihf). Verifier: `readelf -l bin | grep
  interp` doit rendre 0 ligne. Un `file`/exec direct du binaire sur le
  CMU juste apres scp est la verification minimale AVANT de lancer quoi
  que ce soit.
- Concerne aapinject ET aawppd: les builds dynamiques gnueabihf
  silencieusement inutilisables ont fait croire que "aawppd tourne"
  alors que rien ne tournait -> phone muet diagnostique a tort.

### Race scp/ap_test.sh
- ap_test.sh lance arm_wifi + wppwatch en tache de fond PENDANT que le
  scp des binaires finissait -> arm_wifi a logue "aapinject not found"
  x5, wppwatch a spamme "aawppd not found" et spawnait rien.
- REGLE: deployer TOUS les fichiers d'abord, verifier leur presence et
  leur exec sur le CMU, PUIS lancer ap_test.sh. Jamais de lancement dans
  la meme commande que le scp.
- Encore mieux: pousser les outils dans /data/ (persiste au reboot) au
  lieu de /tmp -> pas de re-deploiement du tout.

### regdev/connmgr decode (session AP)
- AapConnectionManager = objet STATIQUE a blmjciaapa_base+0xf934c
  (getter 0x62670 retourne l'adresse statique, pas un heap ptr).
- connmgr+0xdc etait DEJA a 1 nativement sur jciAAPA frais (le pending
  se pose sans nous) -> le check {1,2,3} @0x7bfd4 n'est PAS le blocage.
- Meme avec +0xdc=1: phone dial -> ESTABLISHED -> 1 byte -> CLOSE_WAIT.
  aap_service ne lit/ecrit toujours pas -> l'event 0x118 n'est pas
  adopte/repondu en aval de +0xdc. Prochain: qspy sur msgrcv de jciAAPA
  pour voir si le msg arrive + handler 0x118 dans blmjciaapa.
- jciAAPA avait crashé durant un run (aucun proc ne mappait blmjciaapa):
  relance = `LD_LIBRARY_PATH=/jci/lib:/usr/lib /jci/sm/smctl -r -n jciAAPA`
  (smctl a besoin du LD_LIBRARY_PATH). Apres restart: tout re-armer.
- Nouveau binaire statique OK: aawppd/aapinject compiles -static (le
  dynamique gnueabihf demande /lib/ld-linux-armhf.so.3 absent du CMU).
- SSH direct dispo sur l'AP du CMU: iptables -I INPUT -i wlan0 -p tcp
  --dport 22 -j ACCEPT -> `ssh cmu@192.168.53.1` via OPI wlan1 associe.
  Plus besoin de la fenetre aveugle/tempo pour les tests.

### Enregistrement device jciAAPA decode (la piece manquante)
- Le pending (+0xdc) se pose via StoreDeviceInfo @blmjciaapa+0x738fc:
  (connmgr, devtype, devinfo*, name*, vendor, product, serial*).
  devtype compare a deux constantes -> +0x4c=1 ou 2. name -> +0x54,
  serial -> +0x98, vendor/product -> +0xd4/+0xd6, +0x50[0]=1 present.
- Le worker @0x7b2a0 appelle StoreDeviceInfo quand il recoit un message
  de type 0xB01F (meme constante que le devtype attendu!). Layout event:
  [0]=type, [4]=devinfo?, [0x14]=vendor, [0x18]=product, [0x1c]=name,
  [0x328]=serial.
- DevMgrDeviceNotifyCb @0x72604 = STUB (log only). DevMgrEnabledCapCb
  @0x72334 poste un workitem (alloue 0x850) -> chemin natif DevMgr.
- jciBCA/svcjcibca.so: WCP = wireless CARPLAY (iAP) pas AA. Pas de flow
  AA-wireless natif -> il FAUT forger la notif jciAAPA nous-memes:
  msgsnd d'un event 0xB01F dans la queue jci (327687) pendant le WPP,
  avant le dial -> routing legitime vers la pending session.
- connmgr = blmjciaapa_base+0xf934c (statique). Phone serial AA=2aa034ca.

## PROTOCOLE DE CONNEXION (a relire avant chaque session)

### Chaine d'acces
PC (Windows) --SSH--> OPI --SSH/wifi--> CMU

### OPI (OrangePi PC Plus) — hostname: orangepipcplus
- Ethernet end0 : IP DHCP sur Enikma (vu: .124 puis .125 — PEUT CHANGER!)
- wlan1 : Wi-Fi client (Enikma ou AP du CMU selon les tests) — 2e IP possible
- wlan0 : AP fixe 10.77.0.1 (SSID OPI-CMU) pour le CMU
- ssh alias `opi` -> ~/.ssh/config Host opi, key ~/.ssh/id_ed25519_opi, user fuxio
- SI IP CHANGE: scanner `for ip in 124..133; do echo >/dev/tcp/192.168.68.$ip/22; done`
  puis MAJ ~/.ssh/config HostName.
- NE JAMAIS killer les process reseau/sshd sur l'OPI, ni toucher end0.

### CMU
- wlan0 client de OPI-CMU -> IP fixe 10.77.0.10 (script /data/opencmu/boot.d/76-wifi-client.sh)
- sshd ecoute sur :22, publickey SEUL, OpenSSH 5.9 (legacy!)
- Depuis l'OPI : `ssh -i ~/.ssh/id_cmu root@10.77.0.10`
  (secours: `-i ~/.ssh/id_rsa_cmu -o PubkeyAcceptedKeyTypes=+ssh-rsa -o HostkeyAlgorithms=+ssh-rsa`)
- authorized_keys REEL = /data/opencmu/ssh/authorized_keys (PAS /root/.ssh!)
- sshd_config custom = bloc "opencmu:enable-ssh" prepend dans /etc/ssh/sshd_config
- En mode AP (ap_test.sh): le CMU est 192.168.53.1, ssh direct possible depuis l'OPI
  si iptables ouvre tcp/22.

### PERTE DE SSH CMU — procedure de retablissement
1. Verifier ping: `ping 10.77.0.10` depuis l'OPI
2. Si ping OK + "Permission denied (publickey)" = authorized_keys perdu
   -> cle USB WIFI: ajouter la pubkey OPI dans ssh/authorized_keys de la cle,
   inserer, choisir "Installer" -> reboot -> sshd relu.
3. Si ping KO = wifi client pas monte -> cle USB -> menu; verifier /data/opencmu.
4. Dernier recours: USB_recovery/run.sh (script auto, pas de menu).

### ERREURS DOCUMENTEES (ne pas reproduire)
- Binaires ARM dynamiques -> "not found" sur CMU (pas de ld-linux-armhf.so.3).
  TOUJOURS compiler `arm-linux-gnueabihf-gcc -static`.
- `screate` = session fake cb=0 -> crash au dial. Interdit pour l'armement final.
- hostapd AVANT `ip addr add`, sinon l'IP saute.
- iptables: ouvrir tcp/5288 (et icmp/tcp22 pour le ssh-AP).
- /tmp = volatile (reboot). Logs persistants -> /data/.
- jciAAPA lance avec LD_PRELOAD=libpatch-blmjciaapa.so -> verifier la base reelle
  mappee avant tout poke/call d'offset.
- Ne pas killer sshd/process reseau sur l'OPI.
- Telephone: MAC randomisee -> pas d'ARP statique; nouveau setup_token pour forcer un WPP frais.

### !! CORRECTION MAJEURE SSH !!
- Le login CMU est **cmu@10.77.0.10** PAS root@ ! (uid0 s'appelle cmu).
- authorized_keys n'a JAMAIS ete perdu — on utilisait le mauvais user.
- cmd qui marche: `ssh -o PubkeyAcceptedAlgorithms=+ssh-rsa -o HostkeyAlgorithms=+ssh-rsa -i ~/.ssh/id_rsa_cmu cmu@10.77.0.10`
- Port 22 ET 36000 ouverts. cmu@22 OK avec id_rsa_cmu.

### Run dec 2026 — preuves strace definitives
- strace aap_service: accept(107, {192.168.53.20:xxxxx}) = 118 puis
  msgsnd(327687, ..., IPC_NOWAIT) — l'event TCP est poste dans queue 327687.
- MAIS jciAAPA ne fait AUCUN msgrcv (qspy sur toutes queues = vide).
  -> jci ne lit pas 327687 par msgrcv ; l'event est consomme par un autre
     canal (socket? thread interne? autre process qui relaie vers jci).
- aap_service msgrcv(360456) bloquant = SA propre queue de commandes.
- Queue 229382 = broadcasts systeme (mtype=1 len=4088 vides).
- msgforge a envoye 0xB01F dans 327687 (bonne queue pour les events TCP,
  mais a verifier que les events device-registration y vont aussi).
- Phone: WifiConnectStatus st=0 (SUCCESS) une fois hostapd vivant;
  st=-11/245 quand AP absent. Puis dial 192.168.53.20 -> 192.168.53.1:5288,
  accepte, 1 byte, ferme vite (retries en boucle).
- hostapd FONCTIONNE (lance manuellement, OPI s'associe COMPLETED) — le
  lancer via script plantait a cause d'exec>>$LOG casse (dash: "redir error").
- exec >>$LOG = CASSÉ dans le dash du CMU. Utiliser exec >$LOG.
- LOGS: /data_persist/ pour la persistance (surtout pas /tmp ni /data,
  /data/ap_test.log refuse append aleatoirement).
- jciAAPA crash -> reboot (strace -p sur jci le tue vraisemblablement).

### QUESTION OUVERTE
Qui consomme les events de queue 327687? Candidats: un autre service jci,
un thread de sm_svclauncher, ou un relais libaap_interface. Prochaine etape:
strace -f -e msgrcv sur TOUS les process jci (sm_svclauncher,jciBCA,etc)
pendant un dial, ou chercher msgrcv(327687) via ltrace/qspy system-wide.

### Horloge CMU = 1970 au boot (cause erreur 13)
- Le CMU n'a PAS de RTC batterie / pas de NTP -> boote a epoch (1970).
- Symptome phone: "communication error 13" = TLS cert "not yet valid".
- Fix: `date -s "YYYY-MM-DD HH:MM:SS"` des que le CMU est up.
  L'ecran Mazda affiche l'heure (GPS/navigation?) mais le systeme Linux
  ne se synchronise PAS dessus automatiquement.
- A FAIRE: hook dans 76-wifi-client.sh ou boot.d pour pousser l'heure
  (ex: date -s depuis l'OPI via ssh, ou ntpdate si dispo).

### Connexions qui marchent (resume final)
- CMU client mode: `ssh -o PubkeyAcceptedAlgorithms=+ssh-rsa -i ~/.ssh/id_rsa_cmu cmu@10.77.0.10` (user CMU, PAS root)
- CMU AP mode: join OPI wlan1 au SSID CMU-7cfc3cad1cb1 (psk l6QsAG64Bp3a,
  bssid 7c:fc:3c:ad:1c:b1), `ssh ... cmu@192.168.53.1`
- ap_test.sh: stoppe watchdog 76-wifi-client AVANT hostapd; exec >$LOG;
  pas de reboot auto.
- WPP: wppwatch -> aawppd args = CMU-ssid bssid 53.1:5288 -f 2442.
  Changer setup_token (CMUAPn) pour forcer un WPP frais.
- msgforge <qid> 0xb01f 0 0 "Name" "serial" -> queue 327687 = queue des
  events TCP d'aap_service (verifie par strace accept+msgsnd).

### ATTENTION strace
- strace -f COMPLET (tous syscalls) sur aap_service ou jciAAPA = watchdog reboot.
- OK: strace -e trace=accept,msgsnd,msgrcv (filtre IPC) — safe.
- jciAAPA thread lit msgrcv(327687) — CONFIRME (thread 2932, msg 4092B).
- jciAAPA thread 2977 lit aussi msgrcv(491532).
- aap_service accept(107) -> fd, msgsnd(327687). Ensuite PAS de read/write
  sur le fd (grep rien vu) -> le fd est pris en charge ailleurs ou event
  poste mais session pas armee -> socket meurt.
- APRES accept+msgsnd: aucune activite visible sur le fd accepte.

===== PAUSE 2026-11-30 ~18h20 — REPRISE A FROID =====

## ETAT AU DEPART (la voiture va s'eteindre -> reboot CMU certain)
- CMU en mode AP (wlan0 = AP CMU-7cfc3cad1cb1, 192.168.53.1).
  Pas de route depuis le PC -> passage par l'OPI:
    ssh opi 'ssh -i ~/.ssh/id_rsa_cmu cmu@192.168.53.1 "..."'
    deploy: scp fichier opi:/tmp/ puis depuis opi scp -> cmu@192.168.53.1:/tmp/
- OPI deja associe a l'AP du CMU (wlan0, iw dev wlan0 link).
- Telephone Xiaomi 17 associe a l'AP (station 12:81:40:3f:a7:80).
- /tmp du CMU encore peuple: aawppd, aapinject, msgforge(devcap), qpeek,
  arm_wifi_ap.sh (ancienne version), ap_test.sh, hostapd.conf, wppwatch.sh.

## CE QUI EST PROUVE (ne pas re-deriver)
1. Chemin externe complet OK: AP CMU -> phone associe -> WifiConnectStatus
   st=0 -> phone dial 192.168.53.1:5288 -> aap_service accept ->
   msgsnd dans la queue jci (mtype/key 0x2c0e0aXX, msqid variable par boot;
   trouver via `ipcs -q | awk '$1 ~ /^0x2c0e0a/'`).
2. ENREGISTREMENT NATIF RESOLU: rejouer le vrai message DevMgr capture
   (USB AA) dans la queue devmgr_iface de jci =>
     connmgr+0x4c = 1 (type AA)   connmgr+0xdc = 1 (session armee)
   => StoreDeviceInfo + StartSession ont tourne par le chemin legitime.
   - Message: mtype=0xF003, len=2172; +0x00 eventid 0x4d2; +0x08=1; +0x0c=0xb;
     sDevMgrDeviceInfo @+0x18: devtype 0xB01F @+0x18, handle @+0x1c (0x89e10
     dans la capture), flags 1,1,1, VID 0x18d1 @+0x2c, PID 0x2d00 @+0x30,
     "Xiaomi 17" @+0x34, "/dev/bus/usb/001/007" @+0x278, "2aa034ca" @+0x340.
   - Commande: /tmp/msgforge <DQID> devcap 0x89e10
   - DQID = queue lue par le thread devmgr_iface de jciAAPA. Le trouver:
       DTID=$(for t in /proc/$JPID/task/*; do grep -qa devmgr_iface $t/comm && basename $t; done)
       DQID=$(timeout 3 strace -e msgrcv -p $DTID 2>&1 | grep -o 'msgrcv([0-9]*' | grep -o '[0-9]*' | head -1)
     fallback: ipcs -q | awk '$1 ~ /^0x0a0e/ {print $2}'
   - STOPPER le thread devmgr_iface (kill -STOP $DTID) permet de capter les
     vrais messages avec qpeek sans qu'ils soient consommes.
3. connmgr vrai: AapProc = *(base_rw + 0xf9350... verifier) — methode fiable:
   connmgr addr = base_rw_de_blmjciaapa + 0xf93e8 ; lire +0x4c (1=AA) et
   +0xdc ({1,2,3} requis par le handler event TCP 0x118).
   base_rw = segment rw-p de blmjciaapa.so dans /proc/$JPID/maps.
4. Meme avec +0xdc=1, la socket phone -> CLOSE_WAIT sans reponse TLS.
   Il manque le matching device handle <-> socket accepte / event 0x118.
   Le handle forge (0x89e10) venait d'une capture USB; pour le wifi il faut
   probablement un handle de session cree par aap_service lui-meme.

## BLOCAGE RESTANT
- Event TCP (0x118) consomme par jci (msgrcv thread) mais aucune reponse
  AAP/TLS ne part. Hypotheses: (a) handle session wifi != handle device
  forge; (b) event 0x118 matche sur un champ du devinfo (handle? uid?);
  (c) l'armement aapinject (wstart/poke) est requis ET interactif.

## PIEGE A EVITER (crashes deja provoques)
- aapinject wstart/regcap = hijack de thread ptrace -> a DEJA tue jciAAPA
  plusieurs fois. Ne PAS relancer a la legere. L'ancienne passe
  arm_wifi_ap (17:20) etait bloquee dans wstart au moment de la pause.
- strace -f large sur aap_service/jci -> watchdog reboot.
- PBAP/import contacts KO = effet de bord des restarts jci; pas un bug AA.

## PROCEDURE DE REPRISE APRES REBOOT (dans l'ordre)
1. Attendre le CMU en client: ssh cmu@10.77.0.10 (via id_rsa_cmu).
2. Redeployer si /tmp vide: depuis OPI scp aawppd aapinject msgforge qpeek
   arm_wifi_ap.sh ap_test.sh hostapd.conf wppwatch.sh -> cmu:/tmp/
   (binaires ARM statiques aussi sur OPI /tmp).
3. date -s "2026-11-30 HH:MM:SS" (heure reelle) AVANT tout test TLS.
4. sh /tmp/ap_test.sh (stoppe watchdog, hostapd, udhcpd, wppwatch->aawppd).
   PAS de reboot auto dans la version actuelle.
5. Rejoindre OPI a l'AP CMU (wlan0) pour garder la main via 192.168.53.1.
6. Telephone: BT+Wi-Fi on -> cycle WPP -> verif st=0 dans /tmp/ap_test.log.
7. Enregistrement natif: trouver JPID, DTID, DQID (cf. ci-dessus) puis
   /tmp/msgforge $DQID devcap 0x89e10 ; verifier connmgr+0x4c=1,+0xdc=1.
8. Observer dial 5288: grep 14A8 /proc/net/tcp. Chercher qui matche le
   handle entre le device enregistre et l'event de connexion.

## TODO OUVERT
- Trouver le format/lien de l'event 0x118 (connexion TCP) dans jciAAPA:
  quel champ du sDevMgrDeviceInfo il compare au socket accepte.
- Investiguer devtype 0x5019 (mode +0x4c=2) = peut-etre le type wifi natif.
- Clock: hook durable (boot.d/76-wifi-client) pour eviter 1970.
- PBAP: retester apres sequence propre.
- Final: patch reversible via USB workflow, pas d'intermediaire.

## NOTE AUDIO / LATENCE (rootfs 74.00.324A, decouvertes 2026-12-01)

Extraction rootfs complete: MX5/up-extract/rootfs.tar (605 MB) + audio-extract/.

### Chemin audio AA confirme (asound.conf.LHD)
- androidautoMainAudio -> AndroidAutoVol (softvol) -> telephony_asymed
  -> dmix_48000 -> hw:0,0 -> ampli.
- AA audio est PCM 48 kHz DANS le canal de projection, PAS en BT A2DP.

### Buffer stock
- dmix_48000: buffer_size 6144 = ~128 ms a 48 kHz, period 1536 = 32 ms.
- Dimensionne pour les appels BT HF (commentaire JCI: "120 mS max
  tolerable group delay for BT far-side call audio"; "CarPlay <10 msec").
- oem-aa-mod aa_audio_low_latency=true: seuil de depart AA -> 1 periode
  (~32 ms). Deja actif dans libpatch.conf.

### Delais de bascule source (audioMgr bytecode, strings)
- wired_carplay sleep = 381 ms
- wireless_carplay sleep = 200 ms   <- le sans-fil bascule PLUS VITE
- else sleep = 381 ms

### Outil debug integre
- pcm.fileout dans asound.conf: enregistre le flux mixe dans
  /tmp/debug.wav -> mesure de latence reelle sur le CMU possible.

### Latence video
- ~500 ms observees par l'utilisateur pendant AA (dongle) ne peuvent pas
  venir du buffer CMU (128 ms max). Probable: encodage H264 tel + hop
  dongle + decodage CMU. Test a faire: USB direct vs dongle, meme video.
