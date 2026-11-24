USB_wifi — experimental Wi-Fi package (CMU fw 74.00.324 only)
================================================================

What it installs on the CMU (reversible, backups under
/data_persist/allinone-backups):

1. boot.d hook appended to /jci/scripts/stage_gap2.sh
   -> runs /data/opencmu/boot.d/*.sh in background at boot (OpenCMU 60)
2. earlier-wifi-init inserted in /jci/scripts/start_wifi.sh
   -> bounded wait for wlan0 before the WIFI modules load (OpenCMU 74)
3. Key-only SSH: /data/opencmu/ssh/authorized_keys + block prepended to
   /etc/ssh/sshd_config (OpenCMU 75). RSA key only (OpenSSH 5.9).
4. Wi-Fi client runtime /data/opencmu/boot.d/76-wifi-client.sh (OpenCMU 76)
   -> stops the stock AP (hostapd/udhcpd), joins SSID OPI-CMU,
      static IP 10.77.0.10, gateway 10.77.0.1 (the Orange Pi bench).

Usage:
  Plug into the CMU USB port, choose Install.
  After reboot the CMU joins OPI-CMU; from the PC:
      ssh -J opi root@10.77.0.10        (private key: ~/.ssh/id_rsa_cmu)
  or, when the PC is on the OPI-CMU Wi-Fi: ssh root@10.77.0.10

Uninstall restores the three patched files and removes created files.
Rollback does NOT restart the stock AP until reboot (same as OpenCMU).

WARNING: experimental, bench use only. Never both USB packages on the
same stick: the .up launcher runs the first run.sh it finds.
