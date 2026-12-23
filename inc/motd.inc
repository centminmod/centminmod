checkmotd() {
      if [[ -z "$(grep 'PrintMotd no' /etc/ssh/sshd_config)" ]]; then
        echo "" >> /etc/ssh/sshd_config
        echo "PrintMotd no" >> /etc/ssh/sshd_config
        \cp -f /etc/motd /etc/motd-backup1
        echo > /etc/motd
        service sshd reload
      fi
      # remove dmotd from /etc/profile to /etc/profile.d/dmotd.sh
      if [[ "$(grep '\/usr\/local\/bin\/dmotd' /etc/profile)" ]]; then
        sed -i '/\/usr\/local\/bin\/dmotd/d' /etc/profile
      fi
      if [ ! -f /etc/profile.d/dmotd.sh ]; then
        echo '#!/bin/bash' > /etc/profile.d/dmotd.sh
        # echo "if [[ \"\$(id -u)\" = '0' && -f /usr/local/bin/dmotd ]]; then  /usr/local/bin/dmotd; fi" >> /etc/profile.d/dmotd.sh
        
        # correct /etc/profile.d/dmotd.sh to only run motd and logging on interactive ssh sessions
        # skip for non-interactive sessions like remote ssh logs that are scripted
        echo "if tty -s; then type='interactive'; if [[ \"\$(id -u)\" = '0' && -f /usr/local/bin/dmotd ]]; then /usr/local/bin/dmotd; fi; else type='non-interactive'; fi;" >> /etc/profile.d/dmotd.sh
        echo "if tty -s; then type='interactive'; if [[ \"\$(id -u)\" != '0' && \"\$(id -Gn | grep -wo 'wheel')\" = 'wheel' && -f /usr/local/bin/dmotd ]]; then sudo -n /usr/local/bin/dmotd 2>/dev/null; fi; else type='non-interactive'; fi;" >> /etc/profile.d/dmotd.sh
        echo "if echo \$0 | grep -e ^\\- 2>&1 > /dev/null; then login='login'; else login='non-login'; fi;" >> /etc/profile.d/dmotd.sh
        # echo "$type/$login"
        \cp -f /etc/motd /etc/motd-backup2
        echo > /etc/motd
      fi
      # fix line breaks if incorrect
      sed -i 's|sha1PrintMotd no|sha1\nPrintMotd no|' /etc/ssh/sshd_config
      sed -i 's|UseDNS noPrintMotd no|UseDNS no\nPrintMotd no|' /etc/ssh/sshd_config
}

setupmotd() {

  ENABLEMOTD='y'
  CUR_DIR=$SCRIPT_DIR # Get current directory.
  CM_INSTALLDIR=$CUR_DIR

  if [ -f "${CM_INSTALLDIR}/inc/custom_config.inc" ]; then
      source "inc/custom_config.inc"
  fi
  
  if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
      # default is at /etc/centminmod/custom_config.inc
      source "${CONFIGSCANBASE}/custom_config.inc"
  fi
  
  if [ -f "${CM_INSTALLDIR}/inc/z_custom.inc" ]; then
      source "${CM_INSTALLDIR}/inc/z_custom.inc"
  fi

  if [[ "$ENABLEMOTD" = [yY] ]]; then
    # link the main code base copy so running centmin.sh from another clone
    # can't leave /usr/local/bin/dmotd dangling once that clone is removed
    DMOTD_SRC='/usr/local/src/centminmod/config/motd/dmotd.sh'
    if [ ! -f "$DMOTD_SRC" ]; then
      DMOTD_SRC="${SCRIPT_DIR}/config/motd/dmotd.sh"
    fi
    if [ -f "$DMOTD_SRC" ]; then
      # -f replaces an existing or dangling link
      ln -sfn "$DMOTD_SRC" /usr/local/bin/dmotd >/dev/null 2>&1
      if [ -f /usr/local/bin/dmotd ]; then
        chmod +x /usr/local/bin/dmotd
      fi
      checkmotd
    fi
  elif [[ "$ENABLEMOTD" != [yY] ]]; then
    rm -rf /usr/local/bin/dmotd
  fi #ENABLEMOTD

}