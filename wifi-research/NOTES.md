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
