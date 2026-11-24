#!/bin/sh
# USB_wifi — experimental Wi-Fi bench package for Mazda CMU fw 74.00.324
# Installs: boot.d hook + earlier-wifi-init + key-only SSH + Wi-Fi client
# joining the OPI-CMU access point (OpenCMU-derived, MIT).
# Backups live under /data_persist/allinone-backups (same as the AIO pack).

hwclock --hctosys
echo 1 > /sys/class/gpio/Watchdog\ Disable/value
mount -o rw,remount /

MYDIR=$(dirname "$(readlink -f "$0")")
mount -o rw,remount "${MYDIR}"

PAYLOAD="${MYDIR}/payload"
BACKUP_ROOT=/data_persist/allinone-backups
CREATED_LIST="${BACKUP_ROOT}/wifi-created.list"
OCD=/data/opencmu

LANG_CODE=${LANG:-en}
if [ -f "${MYDIR}/MODS.cfg" ]; then
  sed 's/\r$//' "${MYDIR}/MODS.cfg" > /tmp/MODS.cfg
  . /tmp/MODS.cfg
  LANG_CODE=${LANG:-en}
fi
case "${LANG_CODE}" in en|fr) ;; *) LANG_CODE=en ;; esac

mkdir -p "${MYDIR}/logs"
exec > "${MYDIR}/logs/wifi-install.log" 2>&1
echo "=== USB_wifi run $(date) ==="

T() {
  case "${LANG_CODE}:$1" in
    fr:fw)      echo "Firmware non supporte (74.00.324 requis).\nDetecte : V${CMU_VER}\nRetirez la cle. Reboot dans 5 s..." ;;
    fr:menu)    echo "Paquet Wi-Fi recherche :\n- hook boot.d + wifi-init\n- SSH par cle (root)\n- client Wi-Fi -> OPI-CMU (10.77.0.10)\n\nAction ?" ;;
    fr:install) echo "Installation Wi-Fi en cours...\nNe retirez pas la cle." ;;
    fr:uninst)  echo "Desinstallation Wi-Fi en cours...\nNe retirez pas la cle." ;;
    fr:done)    echo "Termine ! CMU -> OPI-CMU @ 10.77.0.10\nssh -J opi root@10.77.0.10\nVous pouvez retirer la cle.\nReboot dans 30 s..." ;;
    fr:udone)   echo "Desinstallation terminee.\nVous pouvez retirer la cle.\nReboot dans 30 s..." ;;
    fr:cancel)  echo "Annule. Rien modifie.\nVous pouvez retirer la cle." ;;
    fr:conf_i)  echo "Installer le paquet Wi-Fi ?" ;;
    fr:conf_u)  echo "Desinstaller le paquet Wi-Fi ?" ;;
    en:fw)      echo "Unsupported firmware (74.00.324 required).\nDetected: V${CMU_VER}\nRemove the USB drive. Rebooting in 5 s..." ;;
    en:menu)    echo "Wi-Fi research package:\n- boot.d hook + wifi-init\n- key-only SSH (root)\n- Wi-Fi client -> OPI-CMU (10.77.0.10)\n\nAction?" ;;
    en:install) echo "Installing Wi-Fi package...\nDo not remove USB drive." ;;
    en:uninst)  echo "Uninstalling Wi-Fi package...\nDo not remove USB drive." ;;
    en:done)    echo "Done! CMU -> OPI-CMU @ 10.77.0.10\nssh -J opi root@10.77.0.10\nYou can remove the USB drive.\nRebooting in 30 s..." ;;
    en:udone)   echo "Uninstall complete.\nYou can remove the USB drive.\nRebooting in 30 s..." ;;
    en:cancel)  echo "Cancelled. Nothing changed.\nYou can remove the USB drive." ;;
    en:conf_i)  echo "Install the Wi-Fi package?" ;;
    en:conf_u)  echo "Uninstall the Wi-Fi package?" ;;
  esac
}

LBL_I() { case "${LANG_CODE}" in fr) echo "Installer";; *) echo "Install";; esac; }
LBL_U() { case "${LANG_CODE}" in fr) echo "Desinstaller";; *) echo "Uninstall";; esac; }
LBL_Q() { case "${LANG_CODE}" in fr) echo "Quitter";; *) echo "Quit";; esac; }
LBL_Y() { case "${LANG_CODE}" in fr) echo "Oui";; *) echo "Yes";; esac; }
LBL_N() { case "${LANG_CODE}" in fr) echo "Non";; *) echo "No";; esac; }
LBL_R() { case "${LANG_CODE}" in fr) echo "Redemarrer";; *) echo "Reboot";; esac; }

dlg() { /jci/tools/jci-dialog "$@" & }

# ---------- backup helpers (same convention as aio/_common.sh) ----------
bak_file() {
  dst="${BACKUP_ROOT}$1"
  mkdir -p "$(dirname "$dst")"
  [ -e "$dst" ] || cp -a "$1" "$dst"
}
restore_file() {
  src="${BACKUP_ROOT}$1"
  if [ -e "$src" ]; then cp -a "$src" "$1" && rm -f "$src"; return 0; fi
  return 1
}
record_created() {
  mkdir -p "${BACKUP_ROOT}"
  grep -qxF "$1" "${CREATED_LIST}" 2>/dev/null || echo "$1" >> "${CREATED_LIST}"
}

# ---------- firmware guard ----------
CMU_VER=$(grep '^JCI_SW_VER=' /jci/version.ini | grep -oE '[0-9]+\.[0-9]+\.[0-9]+' | head -n1)
if [ "${CMU_VER}" != "74.00.324" ]; then
  /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T fw)" --no-cancel &
  sleep 5; killall -q jci-dialog; exit 1
fi

# ---------- menu ----------
/jci/tools/jci-dialog --3-button-dialog \
  --title="USB_wifi" --text="$(T menu)" \
  --ok-label="$(LBL_I)" --cancel-label="$(LBL_U)" --button3-label="$(LBL_Q)"
_m=$?

if [ ${_m} -eq 0 ] || [ ${_m} -eq 1 ]; then
  if [ ${_m} -eq 0 ]; then _ct=$(T conf_i); else _ct=$(T conf_u); fi
  /jci/tools/jci-dialog --3-button-dialog --title="USB_wifi" --text="${_ct}" \
    --ok-label="$(LBL_Y)" --cancel-label="$(LBL_N)" --button3-label="$(LBL_Q)"
  [ $? -ne 0 ] && _m=255
fi

case ${_m} in
  0) CHOICE=install ;;
  1) CHOICE=uninstall ;;
  *) CHOICE=quit ;;
esac

# ---------- actions ----------
insert_block() {
  # $1=file $2=marker $3=blockfile  -> append block once, after backup
  _f="$1"; _mk="$2"; _bf="$3"
  if grep -q "${_mk}" "${_f}" 2>/dev/null; then
    echo "skip: ${_mk} already in ${_f}"
    return 0
  fi
  bak_file "${_f}" || { echo "backup failed: ${_f}"; return 1; }
  cat "${_bf}" >> "${_f}" && echo "appended ${_mk} -> ${_f}"
}

insert_before_line() {
  # $1=file $2=marker $3=anchor-pattern $4=blockfile -> insert block once before anchor
  _f="$1"; _mk="$2"; _anchor="$3"; _bf="$4"
  if grep -q "${_mk}" "${_f}" 2>/dev/null; then
    echo "skip: ${_mk} already in ${_f}"
    return 0
  fi
  bak_file "${_f}" || { echo "backup failed: ${_f}"; return 1; }
  awk -v bf="${_bf}" -v anchor="${_anchor}" '
    !done && index($0, anchor) { while ((getline l < bf) > 0) print l; done=1 }
    { print }
  ' "${_f}" > "${_f}.new.$$" || { rm -f "${_f}.new.$$"; echo "insert failed: ${_f}"; return 1; }
  grep -q "${_mk}" "${_f}.new.$$" || { rm -f "${_f}.new.$$"; echo "anchor not found in ${_f}"; return 1; }
  cat "${_f}.new.$$" > "${_f}" && rm -f "${_f}.new.$$" && echo "inserted ${_mk} -> ${_f}"
}

install_pkg() {
  /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T install)" --no-cancel &

  # 1) boot.d skeleton + runtime hook into stage_gap2.sh
  mkdir -p "${OCD}/boot.d" "${OCD}/logs" "${OCD}/config" "${OCD}/wifi" "${OCD}/ssh"
  chmod 700 "${OCD}/config" "${OCD}/wifi" "${OCD}/ssh" 2>/dev/null
  insert_block /jci/scripts/stage_gap2.sh 'opencmu:boot-hook' "${PAYLOAD}/blocks/boot-hook.sh"

  # 2) earlier-wifi-init inside start_wifi.sh
  if [ -f /jci/scripts/start_wifi.sh ]; then
    insert_before_line /jci/scripts/start_wifi.sh 'opencmu:earlier-wifi-init' \
      '# Load the WIFI modules' "${PAYLOAD}/blocks/wait-wlan0.sh"
  else
    echo "warn: /jci/scripts/start_wifi.sh missing"
  fi

  # 3) key-only SSH
  cp "${PAYLOAD}/../ssh/authorized_keys" "${OCD}/ssh/authorized_keys"
  chmod 600 "${OCD}/ssh/authorized_keys"
  record_created "${OCD}/ssh/authorized_keys"
  if [ -f /etc/ssh/sshd_config ]; then
    if grep -q 'opencmu:enable-ssh' /etc/ssh/sshd_config; then
      echo "skip: sshd block present"
    else
      bak_file /etc/ssh/sshd_config
      { cat "${PAYLOAD}/blocks/sshd-block.conf"; echo; cat /etc/ssh/sshd_config; } > /etc/ssh/sshd_config.new.$$
      cat /etc/ssh/sshd_config.new.$$ > /etc/ssh/sshd_config && rm -f /etc/ssh/sshd_config.new.$$
      echo "prepended sshd block"
    fi
    SSHDBIN=$(command -v sshd 2>/dev/null || echo /usr/sbin/sshd)
    "${SSHDBIN}" -t >/dev/null 2>&1 && "${SSHDBIN}" >/dev/null 2>&1 && echo "sshd started" \
      || echo "warn: sshd config check or start failed"
  else
    echo "warn: /etc/ssh/sshd_config missing"
  fi

  # 4) wifi client runtime + config
  cp "${PAYLOAD}/boot.d/76-wifi-client.sh" "${OCD}/boot.d/76-wifi-client.sh"
  chmod 755 "${OCD}/boot.d/76-wifi-client.sh"
  record_created "${OCD}/boot.d/76-wifi-client.sh"
  cp "${PAYLOAD}/config/wifi-client.conf" "${OCD}/config/wifi-client.conf"
  chmod 600 "${OCD}/config/wifi-client.conf"
  record_created "${OCD}/config/wifi-client.conf"
  cp "${PAYLOAD}/wifi/wpa_supplicant.conf" "${OCD}/wifi/wpa_supplicant.conf"
  chmod 600 "${OCD}/wifi/wpa_supplicant.conf"
  record_created "${OCD}/wifi/wpa_supplicant.conf"

  sync
  killall -q jci-dialog
  /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T done)" --ok-label="$(LBL_R)" &
  _d=$!; _i=0
  while [ ${_i} -lt 30 ] && kill -0 ${_d} 2>/dev/null; do sleep 1; _i=$((_i+1)); done
  killall -q jci-dialog
  reboot
}

uninstall_pkg() {
  /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T uninst)" --no-cancel &
  [ -x "${OCD}/boot.d/76-wifi-client.sh" ] && "${OCD}/boot.d/76-wifi-client.sh" --stop
  restore_file /etc/ssh/sshd_config && echo "restored sshd_config"
  restore_file /jci/scripts/stage_gap2.sh && echo "restored stage_gap2.sh"
  restore_file /jci/scripts/start_wifi.sh && echo "restored start_wifi.sh"
  if [ -f "${CREATED_LIST}" ]; then
    while IFS= read -r _f; do
      [ -n "${_f}" ] && rm -f "${_f}" && echo "removed ${_f}"
    done < "${CREATED_LIST}"
    rm -f "${CREATED_LIST}"
  fi
  sync
  killall -q jci-dialog
  /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T udone)" --ok-label="$(LBL_R)" &
  _d=$!; _i=0
  while [ ${_i} -lt 30 ] && kill -0 ${_d} 2>/dev/null; do sleep 1; _i=$((_i+1)); done
  killall -q jci-dialog
  reboot
}

case "${CHOICE}" in
  install)   install_pkg ;;
  uninstall) uninstall_pkg ;;
  *)         /jci/tools/jci-dialog --info --title="USB_wifi" --text="$(T cancel)" --no-cancel &
             sleep 5; killall -q jci-dialog ;;
esac
