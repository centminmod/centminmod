checksec_check(){
  # reinstall unless /usr/local/bin/checksec is the pinned 3.x release: 140.00beta01 and
  # 132.00stable install the bash checksec.sh 2.6.0 there, which rejects the 3.x options used here
  local checksec_installed
  checksec_installed=$(/usr/local/bin/checksec --version 2>/dev/null)
  if [[ "$checksec_installed" != *"checksec version ${CHECKSEC_VERSION} "* || ! -f "${DIR_TMP}/checksec-${CHECKSEC_VERSION}.tar.gz" ]]; then
    echo
    pushd "$DIR_TMP"
    wget -q -L "https://github.com/slimm609/checksec/releases/download/${CHECKSEC_VERSION}/checksec_${CHECKSEC_VERSION}_linux_amd64.tar.gz" -O "checksec-${CHECKSEC_VERSION}.tar.gz"
    tar xzf "checksec-${CHECKSEC_VERSION}.tar.gz"
    # root runs checksec, so never keep the tarball's uid/gid
    install -o root -g root -m 0755 "${DIR_TMP}/checksec" /usr/local/bin/checksec
    rm -rf CHANGELOG.md LICENSE README.md
    echo
    popd
  fi
  if [ -f /usr/local/bin/checksec ]; then
    chown root:root /usr/local/bin/checksec
  fi
  # distro checksec package only as a fallback when no checksec exists
  if [[ ! -f /usr/local/bin/checksec && ! -f /usr/bin/checksec ]]; then
    echo
    yum -y install checksec
    echo
  fi
}

validcheck_downloads() {
  {
  echo
  echo "check download source fie integrity"
  for f in $(find $DIR_TMP -maxdepth 1 -type f -name "*.gz" -o -name "*.tgz"); do echo -n "$f = "; if [[ "$(tar -tzf $f >/dev/null; echo $?)" = '0' ]]; then echo ok; else echo invalid; fi; done | sort
  echo
} 2>&1 | tee "${CENTMINLOGDIR}/validcheck_downloads_${DT}.log"
}

checklogdetails() {
  echo " "
  cecho "----------------------------------------------------------------------------------" $boldyellow
  echo "check Centmin Mod log for details at /root/centminlogs/"
  echo "${1:-Aborting script...}"
  cecho "----------------------------------------------------------------------------------" $boldyellow
  #exit #$ERROR
}

cmm_php_fatal() {
  # $1 = short reason. Writable from any subshell depth - this is the propagation channel.
  # ${DT}_$$ scopes the sentinel to this run AND this process: $DT alone has 1-second
  # resolution, so two installers started in the same second would otherwise clear or
  # consume each other's sentinel. $$ is stable across subshells and background jobs
  # of the same script, so writer (deep in the tee pipeline) and reader (foreground)
  # always agree on the filename.
  mkdir -p "${CENTMINLOGDIR}" 2>/dev/null
  echo "[FATAL] php-src: $1" >> "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$"
  cecho "[FATAL] php-src: $1" $boldyellow
  checklogdetails
  return 1
}

cmm_php_fatal_clear() {
  rm -f "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$"
  # GC: DT-stamped sentinels from older aborted runs are invisible to this run
  # (different DT/$$) but would otherwise accumulate forever
  find "${CENTMINLOGDIR}" -maxdepth 1 -name '.cmm_install_fatal_*' -mmin +720 -delete 2>/dev/null
}

cmm_php_fatal_pending() {
  [ -f "${CENTMINLOGDIR}/.cmm_install_fatal_${DT}_$$" ]
}

cmm_archive_valid() {
  # $1 = file. NOTE: tar -tf (NOT -tzf) - PHPEXTSION may be gz or xz.
  # tar -tzf is why the existing validcheck_downloads() would never have caught this bug.
  local f="$1" sz
  [ -s "$f" ] || return 1
  sz=$(stat -c %s "$f" 2>/dev/null || wc -c < "$f" 2>/dev/null)
  [ -n "$sz" ] || return 1
  [ "$sz" -ge "${PHP_TARBALL_MINBYTES:-3000000}" ] || return 1
  tar -tf "$f" >/dev/null 2>&1
}

cmm_php_mirror_list() {
  # Test hook (T2): when set, REPLACES the entire list - the hardcoded php.net /
  # centminmod.com fallbacks below make the list impossible to exhaust otherwise.
  if [ -n "$PHP_MIRROR_LIST_OVERRIDE" ]; then
    printf '%s\n' $PHP_MIRROR_LIST_OVERRIDE
    return 0
  fi
  # Ordered, dedup'd, one URL per line. $PHP_MIRRORURL comes from phpgeolocation,
  # which currently resolves to php.net for every country branch - so in practice
  # php.net leads. centminmod.com/distributions/ is a Cloudflare rewrite onto the
  # parts.centminmod.com/centminmodparts/php/ mirror: files present serve
  # correctly (application/x-tar), but the mirror lags latest PHP versions and
  # a MISSING file falls through to an HTTP 200 text/html soft-404 (verified
  # 2026-08-10) - the preflight content-type check and cmm_archive_valid are
  # what make it safe to keep as the fallback for older/EOL tarballs.
  # NOTE: phpgeolocation unconditionally reassigns PHP_MIRRORURL, so a custom
  # mirror set via custom_config.inc belongs in PHP_EXTRA_MIRRORS. Precision
  # (review round 2): the clobber happens on the DOWNLOAD path (phptarball calls
  # phpgeolocation before building this list); phpsrc_preflight does NOT call
  # phpgeolocation, so preflight could approve a custom PHP_MIRRORURL that the
  # downloader then never tries - one more reason custom mirrors must use
  # PHP_EXTRA_MIRRORS, which BOTH paths honor identically.
  local m
  for m in "$PHP_MIRRORURL" "https://www.php.net" "https://centminmod.com" ${PHP_EXTRA_MIRRORS}; do
    [ -n "$m" ] && printf '%s\n' "$m"
  done | awk '!seen[$0]++'
}

###############################################
# yumcentosfivedownload moved
# yumcentossixdownload moved
# yumcentossevendownload moved

###############################################
phpxz_detect() {
  if [ -n "$PHPMUVER" ]; then
    PHPXZ_CHECK="$PHPMUVER" # upgrade
  else
    PHPXZ_CHECK="$PHPMVER"  # clean install
    fi

  if [[ -f /usr/bin/xz && "$PHPXZ_CHECK" > 5.4 ]] && [[ "$lessphpmem" != [yY] ]]; then
    PHPEXTSION='xz'
    PHPTAR_FLAGS='xJf'
  else
    PHPEXTSION='gz'
    PHPTAR_FLAGS='xzf'
  fi
  
  if [[ "$CENTOS_NINE" -eq 9 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP_PHP="curl${ipv_forceopt_wget}"
    WGETRETRY_PHP=''
    AXELPHPTARGZ_PHP="-o php-${PHP_VERSION}.tar.${PHPEXTSION}"
    AXELPHPUPGRADETARGZ_PHP="-o php-${phpver}.tar.${PHPEXTSION}"
  elif [[ "$CENTOS_EIGHT" -eq 8 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP_PHP="curl${ipv_forceopt_wget}"
    WGETRETRY_PHP=''
    AXELPHPTARGZ_PHP="-o php-${PHP_VERSION}.tar.${PHPEXTSION}"
    AXELPHPUPGRADETARGZ_PHP="-o php-${phpver}.tar.${PHPEXTSION}"
  elif [[ "$CENTOS_SEVEN" -eq 7 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP_PHP="curl${ipv_forceopt_wget}"
    WGETRETRY_PHP=''
    AXELPHPTARGZ_PHP="-o php-${PHP_VERSION}.tar.${PHPEXTSION}"
    AXELPHPUPGRADETARGZ_PHP="-o php-${phpver}.tar.${PHPEXTSION}"
  elif [[ "$CENTOS_SIX" -eq 6 && "$USEAXEL" = [yY] ]]; then
    DOWNLOADAPP_PHP="curl${ipv_forceopt_wget}"
    WGETRETRY_PHP=''
    AXELPHPTARGZ_PHP="-o php-${PHP_VERSION}.tar.${PHPEXTSION}"
    AXELPHPUPGRADETARGZ_PHP="-o php-${phpver}.tar.${PHPEXTSION}"
  else
    DOWNLOADAPP_PHP="curl${ipv_forceopt_wget}"
    WGETRETRY_PHP=''
    AXELPHPTARGZ_PHP="-o php-${PHP_VERSION}.tar.${PHPEXTSION}"
    AXELPHPUPGRADETARGZ_PHP="-o php-${phpver}.tar.${PHPEXTSION}"
  fi
    # harden the PHP downloader for BOTH the install path (phptarball) and the
    # menu 5 upgrade path (inc/php_upgrade.inc) - both invoke $DOWNLOADAPP_PHP.
    # -f  : HTTP 4xx/5xx and soft-404 bodies never land on disk with exit 0
    # -L  : the probe already treats 301/302 as success, so follow them
    # --retry / timeouts : WGETRETRY_PHP is empty in every branch today
    # append once only - phpxz_detect runs more than once per install
    # (phpsrc_preflight and phpgeolocation both call it)
    case "$DOWNLOADAPP_PHP" in
      *--retry*) : ;;
      *) DOWNLOADAPP_PHP="${DOWNLOADAPP_PHP} -fL --retry 3 --retry-delay 5 --connect-timeout 30 --max-time 1800" ;;
    esac
}

phpgeolocation() {
  phpxz_detect
  # determine server geo location country wise and setup php download mirror 
  # closest to that country for faster downloads to speed up installs
  # upgrades
  # PHP_MIRRORURL='https://www.php.net'
  # PHPUPGRADE_MIRRORURL='http://php.net'
  
  # Get server's 2 digit country code
  if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
    SERVER_COUNTRY=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Download Country CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.country')
  elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
    SERVER_COUNTRY=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Download Country CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.country')
  fi

  if [[ -z "$SERVER_COUNTRY" ]]; then
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'AU' ]]; then
    echo "AU server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'BR' ]]; then
    echo "BR server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'CA' ]]; then
    echo "CA server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'CN' ]]; then
    echo "CN server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'DE' ]]; then
    echo "DE server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'FR' ]]; then
    echo "FR server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'GB' ]]; then
    echo "GB server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'HK' ]]; then
    echo "HK server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'ID' ]]; then
    echo "ID server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'IN' ]]; then
    echo "IN server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'JP' ]]; then
    echo "JP server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'PH' ]]; then
    echo "PH server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'RU' ]]; then
    echo "RU server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'SG' ]]; then
    echo "SG server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'TH' ]]; then
    echo "TH server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'US' ]]; then
    echo "US server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  elif [[ "$SERVER_COUNTRY" = 'VN' ]]; then
    echo "VN server detected"
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  else
    PHP_MIRRORURL="https://www.php.net"
    PHPUPGRADE_MIRRORURL="$PHP_MIRRORURL"
  fi
}

###############################################
libresslgeolocation() {
  # determine server geo location country wise and setup libressl download mirror 
  # closest to that country for faster downloads http://www.openbsd.org/ftp.html
  
  # Get server's 2 digit country code
  if [[ "$VPS_GEOIPCHECK_V3" = [yY] ]]; then
    SERVER_COUNTRY=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Download Country CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v3 | jq -r '.country')
  elif [[ "$VPS_GEOIPCHECK_V4" = [yY] ]]; then
    SERVER_COUNTRY=$(curl -${ipv_forceopt}s${CURL_TIMEOUTS} -A "$CURL_AGENT Download Country CHECK $SCRIPT_VERSION $CURL_CPUMODEL $CURL_CPUSPEED $VPS_VIRTWHAT" https://geoip.centminmod.com/v4 | jq -r '.country')
  fi

  if [[ -z "$SERVER_COUNTRY" ]]; then
    LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    fi
  elif [[ "$SERVER_COUNTRY" = 'AT' ]]; then
    echo "AT server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'AU' ]]; then
    echo "AU server detected"
    LIBRESSL_MIRRORURL="https://mirror.aarnet.edu.au/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'BG' ]]; then
    echo "BG server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'BR' ]]; then
    echo "BR server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'CA' ]]; then
    echo "CA server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'CN' ]]; then
    echo "CN server detected"
    LIBRESSL_MIRRORURL="https://mirror.yandex.ru/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'CR' ]]; then
    echo "CR server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'DE' ]]; then
    echo "DE server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'DK' ]]; then
    echo "DK server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'FR' ]]; then
    echo "FR server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'GB' ]]; then
    echo "GB server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'HK' ]]; then
    echo "HK server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'ID' ]]; then
    echo "ID server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'IE' ]]; then
    echo "IE server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'IN' ]]; then
    echo "IN server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'IT' ]]; then
    echo "IT server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'NL' ]]; then
    echo "NL server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'JP' ]]; then
    echo "JP server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'PH' ]]; then
    echo "PH server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'PL' ]]; then
    echo "PL server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'RU' ]]; then
    echo "RU server detected"
    LIBRESSL_MIRRORURL="https://mirror.yandex.ru/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'SE' ]]; then
    echo "SE server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'SG' ]]; then
    echo "SG server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'TH' ]]; then
    echo "TH server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'US' ]]; then
    echo "US server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="https://mirror.vdms.io/pub/OpenBSD/LibreSSL"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
        curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
        LIBRESSL_CURLCHECK=$?
        if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
          LIBRESSL_MIRRORURL="https://mirror.leaseweb.com/pub/OpenBSD/LibreSSL"
          LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
          curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
          LIBRESSL_CURLCHECK=$?
          if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
            LIBRESSL_MIRRORURL="https://mirrors.mit.edu/pub/OpenBSD/LibreSSL"
            LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
            curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
            LIBRESSL_CURLCHECK=$?
            if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
              LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
              LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
            fi
          fi
        fi
      fi
    fi
  elif [[ "$SERVER_COUNTRY" = 'VN' ]]; then
    echo "VN server detected"
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      fi
    fi
  else
    LIBRESSL_MIRRORURL="https://cdn.openbsd.org/pub/OpenBSD/LibreSSL"
    LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
    curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
    LIBRESSL_CURLCHECK=$?
    if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
      LIBRESSL_MIRRORURL="https://cloudflare.cdn.openbsd.org/pub/OpenBSD/LibreSSL"
      LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
      curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
      LIBRESSL_CURLCHECK=$?
      if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
        LIBRESSL_MIRRORURL="https://mirror.vdms.io/pub/OpenBSD/LibreSSL"
        LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
        curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
        LIBRESSL_CURLCHECK=$?
        if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
          LIBRESSL_MIRRORURL="https://mirror.leaseweb.com/pub/OpenBSD/LibreSSL"
          LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
          curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
          LIBRESSL_CURLCHECK=$?
          if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
            LIBRESSL_MIRRORURL="https://mirrors.mit.edu/pub/OpenBSD/LibreSSL"
            LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
            curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "$LIBRESSL_LINK" | grep 'HTTP/' | grep '200'
            LIBRESSL_CURLCHECK=$?
            if [[ "$LIBRESSL_CURLCHECK" != '0' ]]; then
              LIBRESSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/libressl"
              LIBRESSL_LINK="${LIBRESSL_MIRRORURL}/libressl-${LIBRESSL_VERSION}.tar.gz"
            fi
          fi
        fi
      fi
    fi
  fi
}

###############################################
phpsrc_preflight() {
  [[ "$PHP_INSTALL" != [yY] ]] && return 0
  [[ "$PHP_SRC_FAILFAST" != [yY] ]] && return 0
  local ver="${phpver:-$PHP_VERSION}" m code ctype hdrf
  phpxz_detect
  # a valid cached tarball makes the network probe moot - never abort an
  # install that can proceed from local cache
  if cmm_archive_valid "${DIR_TMP}/php-${ver}.tar.${PHPEXTSION}"; then
    cecho "php preflight: valid cached php-${ver}.tar.${PHPEXTSION} found - skipping mirror probe" $boldyellow
    return 0
  fi
  hdrf="${DIR_TMP}/.cmmhdr.$$"
  while IFS= read -r m; do
    [ -n "$m" ] || continue
    code=$(curl${ipv_forceopt_wget} -sIL --connect-timeout 15 --max-time 25 \
           -w '%{http_code}' -o "$hdrf" \
           "${m}/distributions/php-${ver}.tar.${PHPEXTSION}" 2>/dev/null)
    if [ "$code" != '200' ]; then
      # HEAD-hostile mirror? 1-byte ranged GET before giving up on it
      code=$(curl${ipv_forceopt_wget} -sL -r 0-0 --connect-timeout 15 --max-time 25 \
             -D "$hdrf" -o /dev/null -w '%{http_code}' \
             "${m}/distributions/php-${ver}.tar.${PHPEXTSION}" 2>/dev/null)
    fi
    # lowercase so Text/HTML / TEXT/HTML variants still match the case below
    ctype=$(grep -i '^content-type:' "$hdrf" 2>/dev/null | tail -1 | tr -d '\r' | tr '[:upper:]' '[:lower:]')
    rm -f "$hdrf"
    case "$code" in
      200|206) : ;;
      *) cecho "php mirror preflight: ${m} http=${code} - skipping" $boldyellow; continue ;;
    esac
    case "$ctype" in
      *text/html*)
        cecho "php mirror preflight: ${m} returned text/html (soft-404) - skipping" $boldyellow
        continue
        ;;
    esac
    PHP_MIRRORURL="$m"
    cecho "php source mirror preflight OK: ${m}" $boldyellow
    return 0
  done <<< "$(cmm_php_mirror_list)"
  cmm_php_fatal "no usable mirror for php-${ver}.tar.${PHPEXTSION}"
  return 1
}

phpsrc_phasegate() {
  [[ "$PHP_INSTALL" != [yY] ]] && return 0
  local ver="${1:-$PHP_VERSION}"
  [ -f "${DIR_TMP}/php-${ver}/main/php_version.h" ] && return 0
  cmm_php_fatal "PHP ${ver} source tree at ${DIR_TMP}/php-${ver} is missing or incomplete"
  return 1
}

###############################################
phptarball() {
  [[ "$PHP_INSTALL" != [yY] ]] && return 0
  phpgeolocation
  local ver="${PHP_VERSION}" f tmpf m dlok=0
  f="php-${ver}.tar.${PHPEXTSION}"
  cd "$DIR_TMP" || { cmm_php_fatal "cannot cd ${DIR_TMP}"; return 1; }

  if cmm_archive_valid "$f"; then
    cecho "${f} found and verified, skipping download..." $boldgreen
  else
    if [ -e "$f" ]; then
      cecho "${f} present but failed integrity validation - discarding" $boldyellow
      rm -f "$f"
    fi
    tmpf="${f}.cmmpart"
    while IFS= read -r m; do
      [ -n "$m" ] || continue
      cecho "downloading ${m}/distributions/${f} ..." $boldyellow
      rm -f "$tmpf"
      $DOWNLOADAPP_PHP "${m}/distributions/${f}" -o "$tmpf" || { rm -f "$tmpf"; continue; }
      # validate the .cmmpart FIRST, promote SECOND - only a validated archive
      # ever occupies the final path, so an interruption between the two steps
      # can never leave a poisoned file where the cache gate would trust it
      if ! cmm_archive_valid "$tmpf"; then
        cecho "${m} served a short or corrupt archive - discarding" $boldyellow
        rm -f "$tmpf"
        continue
      fi
      mv -f "$tmpf" "$f"
      PHP_MIRRORURL="$m"
      dlok=1
      break
    done <<< "$(cmm_php_mirror_list)"
    rm -f "$tmpf"
    if [ "$dlok" -ne 1 ]; then
      cmm_php_fatal "php-${ver} tarball unavailable or failed integrity validation on every mirror"
      return 1
    fi
  fi

  rm -rf "${DIR_TMP}/php-${ver}"
  tar $PHPTAR_FLAGS "$f"
  if [ $? -ne 0 ] || [ ! -f "${DIR_TMP}/php-${ver}/main/php_version.h" ]; then
    cmm_php_fatal "php-${ver} extraction failed or source tree incomplete"
    return 1
  fi
  cecho "php-${ver} source verified and extracted." $boldyellow
}


###############################################
# when adding additional modules, make sure to update inc/nginx_upgrade.inc
# checknginxmodules function needs updating as well

nginxpcretarball() {

    cd "$DIR_TMP" || exit 1

        cecho "Download ${PCRELINKFILE} ..." $boldyellow
    # consult master file if it exists copy it over rather than re-downloading
    if [ -f "${MASTER_PCRELINKFILE}" ]; then
      \cp -f "${MASTER_PCRELINKFILE}" "${PCRELINKFILE}"
    fi
    if [[ -s "${PCRELINKFILE}" && "$(tar -tzf ${PCRELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${PCRELINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${PCRELINK} -O ${PCRELINKFILE} --tries=3"
        wget --progress=bar "${PCRELINK}" -O "${PCRELINKFILE}" --tries=3
ERROR=$?
        # copy download to master copy for reuse without needing to re-download
        \cp -f "${PCRELINKFILE}" "${MASTER_PCRELINKFILE}"
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PCRELINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${PCRELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PCRELINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PCRELINKFILE} valid file." $boldyellow
echo ""
  fi
}

nginxpcretwotarball() {

    cd "$DIR_TMP" || exit 1

    cecho "Download ${PCRETWOLINKFILE} ..." $boldyellow
    # consult master file if it exists copy it over rather than re-downloading
    if [ -f "${MASTER_PCRETWOLINKFILE}" ]; then
      \cp -f "${MASTER_PCRETWOLINKFILE}" "${PCRETWOLINKFILE}"
    fi
    if [[ -s "${PCRETWOLINKFILE}" && "$(tar -tzf ${PCRETWOLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${PCRETWOLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${PCRETWOLINK} -O ${PCRETWOLINKFILE} --tries=3"
        wget --progress=bar "${PCRETWOLINK}" -O "${PCRETWOLINKFILE}" --tries=3
ERROR=$?
        # copy download to master copy for reuse without needing to re-download
        \cp -f "${PCRETWOLINKFILE}" "${MASTER_PCRETWOLINKFILE}"
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PCRETWOLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${PCRETWOLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PCRETWOLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PCRETWOLINKFILE} valid file." $boldyellow
echo ""
  fi
}

nginxzlibtarball() {

    cd "$DIR_TMP" || return 1

        cecho "Download ${NGX_ZLIBLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_ZLIBLINKFILE}" && "$(tar -tzf ${NGX_ZLIBLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_ZLIBLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${NGX_ZLIBLINK} -O ${NGX_ZLIBLINKFILE} --tries=3"
        wget --progress=bar "${NGX_ZLIBLINK}" -O "${NGX_ZLIBLINKFILE}" --tries=3
ERROR=$?
  # a download can return HTTP 200 with an HTML page, so validate the archive too
  if [[ "$ERROR" != '0' ]] || ! tar -tzf "${NGX_ZLIBLINKFILE}" >/dev/null 2>&1; then
  cecho "Error: ${NGX_ZLIBLINKFILE} download failed or invalid archive." $boldgreen
  cecho "Retrying with local mirror..." $boldyellow
        echo "wget --progress=bar ${NGX_ZLIBLINKLOCAL} -O ${NGX_ZLIBLINKFILE} --tries=3"
        wget --progress=bar "${NGX_ZLIBLINKLOCAL}" -O "${NGX_ZLIBLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]] || ! tar -tzf "${NGX_ZLIBLINKFILE}" >/dev/null 2>&1; then
  cecho "Error: ${NGX_ZLIBLINKFILE} local mirror download failed or invalid archive." $boldgreen
checklogdetails
  return 1
else
         cecho "Download done." $boldyellow
  fi
else
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_ZLIBLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_ZLIBLINKFILE} extraction failed." $boldgreen
checklogdetails
  return 1
else 
         cecho "${NGX_ZLIBLINKFILE} valid file." $boldyellow
echo ""
  fi
  return 0
}

nginxquickjs_archive_ok() {
  # valid xz tarball and, for the default release, the expected sha256
  [[ -s "$1" ]] || return 1
  tar -tJf "$1" >/dev/null 2>&1 || return 1
  if [ -n "$NGX_QUICKJS_SHA256" ]; then
    [[ "$(sha256sum "$1" | awk '{print $1}')" = "$NGX_QUICKJS_SHA256" ]] || return 1
  fi
  return 0
}

nginxquickjstarball() {
  # bellard QuickJS source for njs 'js_engine qjs;' (NGINX_NJS_QUICKJS='y'),
  # extracted to ${DIR_TMP}/${NGX_QUICKJSDIR}
    cd "$DIR_TMP" || return 1

        cecho "Download ${NGX_QUICKJSLINKFILE} ..." $boldyellow
    if nginxquickjs_archive_ok "${NGX_QUICKJSLINKFILE}"; then
        cecho "${NGX_QUICKJSLINKFILE} Archive found, skipping download..." $boldgreen
    else
        rm -f "${NGX_QUICKJSLINKFILE}"
        echo "wget --progress=bar ${NGX_QUICKJSLINK} -O ${NGX_QUICKJSLINKFILE} --tries=3"
        wget --progress=bar "${NGX_QUICKJSLINK}" -O "${NGX_QUICKJSLINKFILE}" --tries=3
      if ! nginxquickjs_archive_ok "${NGX_QUICKJSLINKFILE}"; then
        cecho "Error: ${NGX_QUICKJSLINKFILE} download failed, invalid archive or sha256 mismatch." $boldgreen
        cecho "Retrying with local mirror..." $boldyellow
        rm -f "${NGX_QUICKJSLINKFILE}"
        echo "wget --progress=bar ${NGX_QUICKJSLINKLOCAL} -O ${NGX_QUICKJSLINKFILE} --tries=3"
        wget --progress=bar "${NGX_QUICKJSLINKLOCAL}" -O "${NGX_QUICKJSLINKFILE}" --tries=3
        if ! nginxquickjs_archive_ok "${NGX_QUICKJSLINKFILE}"; then
          cecho "Error: ${NGX_QUICKJSLINKFILE} local mirror download failed, invalid archive or sha256 mismatch." $boldgreen
          rm -f "${NGX_QUICKJSLINKFILE}"
          return 1
        fi
      fi
         cecho "Download done." $boldyellow
    fi

  NGX_QUICKJSDIR=$(tar -tJf "${NGX_QUICKJSLINKFILE}" 2>/dev/null | head -1 | cut -f1 -d"/")
  if [[ -z "$NGX_QUICKJSDIR" || "$NGX_QUICKJSDIR" = '.' || "$NGX_QUICKJSDIR" = '..' ]]; then
    cecho "Error: ${NGX_QUICKJSLINKFILE} has no top level directory." $boldgreen
    return 1
  fi
  # fresh source tree each build so no objects from another compiler are reused
  rm -rf "${DIR_TMP:?}/${NGX_QUICKJSDIR}"
tar xJf "${NGX_QUICKJSLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' || ! -f "${DIR_TMP}/${NGX_QUICKJSDIR}/quickjs.h" ]]; then
  cecho "Error: ${NGX_QUICKJSLINKFILE} extraction failed." $boldgreen
  return 1
else
         cecho "${NGX_QUICKJSLINKFILE} valid file." $boldyellow
echo ""
  fi
  return 0
}

nginx_extra_tarball_ok() {
  # valid gzip tarball and, when a sha256 is given, the expected sha256
  [[ -s "$1" ]] || return 1
  tar -tzf "$1" >/dev/null 2>&1 || return 1
  if [ -n "$2" ]; then
    [[ "$(sha256sum "$1" | awk '{print $1}')" = "$2" ]] || return 1
  fi
  return 0
}

nginx_extra_tarball() {
  # nginx_extra_tarball <file> <url> [sha256]
  # optional nginx module or Lua library source: download <url> to
  # ${DIR_TMP}/<file> (a valid cached copy is reused), extract a fresh copy in
  # ${DIR_TMP} and set NGX_EXTRA_TARBALLDIR to its top level directory.
  # Returns 1 on failure instead of exiting, the caller decides what to do.
  # Uses absolute paths, so the caller's working directory is unchanged
  local file="${DIR_TMP}/$1" url="$2" sha="$3"
  NGX_EXTRA_TARBALLDIR=""
        cecho "Download $1 ..." $boldyellow
    if nginx_extra_tarball_ok "$file" "$sha"; then
        cecho "$1 Archive found, skipping download..." $boldgreen
    else
        rm -f "$file"
        echo "wget --progress=bar ${url} -O ${file} --tries=3"
        wget --progress=bar "$url" -O "$file" --tries=3
      if ! nginx_extra_tarball_ok "$file" "$sha"; then
        cecho "Error: $1 download failed, invalid archive or sha256 mismatch." $boldgreen
        rm -f "$file"
        return 1
      fi
         cecho "Download done." $boldyellow
    fi

  NGX_EXTRA_TARBALLDIR=$(tar -tzf "$file" 2>/dev/null | head -1 | cut -f1 -d"/")
  if [[ -z "$NGX_EXTRA_TARBALLDIR" || "$NGX_EXTRA_TARBALLDIR" = '.' || "$NGX_EXTRA_TARBALLDIR" = '..' ]]; then
    cecho "Error: $1 has no top level directory." $boldgreen
    NGX_EXTRA_TARBALLDIR=""
    return 1
  fi
  # fresh source tree each build
  rm -rf "${DIR_TMP:?}/${NGX_EXTRA_TARBALLDIR}"
  if ! tar xzf "$file" -C "$DIR_TMP" || [ ! -d "${DIR_TMP}/${NGX_EXTRA_TARBALLDIR}" ]; then
    cecho "Error: $1 extraction failed." $boldgreen
    NGX_EXTRA_TARBALLDIR=""
    return 1
  fi
         cecho "$1 valid file." $boldyellow
echo ""
  return 0
}

nginxwebdavtarball() {

    cd "$DIR_TMP"

        cecho "Download ${NGX_WEBDAVLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_WEBDAVLINKFILE}" && "$(tar -tzf ${NGX_WEBDAVLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_WEBDAVLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo 'wget --progress=bar "${NGX_WEBDAVLINK}" -O "${NGX_WEBDAVLINKFILE}" --tries=3'
        wget --progress=bar "${NGX_WEBDAVLINK}" -O "${NGX_WEBDAVLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_WEBDAVLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_WEBDAVLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_WEBDAVLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_WEBDAVLINKFILE} valid file." $boldyellow
echo ""
  fi
}

nginxpgspeedtarball() {

  if [[ "$NGINX_PAGESPEED" = [yY] ]]; then
    # NGINX_PAGESPEEDGITMASTER='n'
    cd "$DIR_TMP"

    # official github master zip renamed
    if [[ "$NGINX_PAGESPEEDGITMASTER" = [yY] ]]; then

            cecho "Download ${NGX_PAGESPEEDGITLINKFILE} ..." $boldyellow
        if [ -s "${NGX_PAGESPEEDGITLINKFILE}" ]; then
          echo '#1'
          cecho "${NGX_PAGESPEEDGITLINKFILE} Archive found, skipping download..." $boldgreen
          echo "ls -lah ${NGX_PAGESPEEDGITLINKFILE}"
          ls -lah "${NGX_PAGESPEEDGITLINKFILE}"
    else
          echo '#1'
          echo "wget --progress=bar ${NGX_PAGESPEEDGITLINK} -O ${NGX_PAGESPEEDGITLINKFILE} --tries=3"
          wget --progress=bar "${NGX_PAGESPEEDGITLINK}" -O "${NGX_PAGESPEEDGITLINKFILE}" --tries=3
      ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
          cecho "Error: ${NGX_PAGESPEEDGITLINKFILE} download failed." $boldgreen
          checklogdetails
          exit 1
        else 
              cecho "Download done." $boldyellow
          #echo ""
        fi
    fi
    tar xvzf "${NGX_PAGESPEEDGITLINKFILE}"

    ERROR=$?
      if [[ "$ERROR" != '0' ]]; then
      cecho "Error: ${NGX_PAGESPEEDGITLINKFILE} extraction failed." $boldgreen
    checklogdetails
      exit 1
    else 
            cecho "${NGX_PAGESPEEDGITLINKFILE} valid file." $boldyellow
    echo ""
      fi
  fi # NGINX_PAGESPEEDGITMASTER

if [[ "$NGINX_PAGESPEEDGITMASTER" = [nN] ]]; then
          rm -rf "${NGX_PAGESPEEDLINKFILE}"
          cecho "Download ${NGX_PAGESPEEDLINKFILE} ..." $boldyellow
      if [[ "$NGINX_PAGESPEEDGITMASTER" != [yY] && -s "${NGX_PAGESPEEDLINKFILE}" && "$(tar -tzf ${NGX_PAGESPEEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
          echo '#2'
          cecho "${NGX_PAGESPEEDLINKFILE} Archive found, skipping download..." $boldgreen
          echo "ls -lah ${NGX_PAGESPEEDLINKFILE}"
          ls -lah ${NGX_PAGESPEEDLINKFILE}
      else
          echo '#2'
          echo "wget --progress=bar ${NGX_PAGESPEEDLINK} -O ${NGX_PAGESPEEDLINKFILE} --tries=3"
          wget --progress=bar "${NGX_PAGESPEEDLINK}" -O "${NGX_PAGESPEEDLINKFILE}" --tries=3
  ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_PAGESPEEDLINKFILE} download failed." $boldgreen
  checklogdetails
    exit 1
  else 
          cecho "Download done." $boldyellow
  #echo ""
    fi
      fi
  
  tar xvzf "${NGX_PAGESPEEDLINKFILE}"
  
  ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_PAGESPEEDLINKFILE} extraction failed." $boldgreen
  checklogdetails
    exit 1
  else 
          cecho "${NGX_PAGESPEEDLINKFILE} valid file." $boldyellow
  echo ""
    fi
fi

# determine top level extracted directory name for $DIR_TMP/${NGX_PAGESPEEDLINKFILE}
if [[ "$NGINX_PAGESPEEDGITMASTER" = [yY] ]]; then
  # NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDGITLINKFILE}" | head -1 | cut -f1 -d"/")
  NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
  echo "$NGXPGSPEED_DIR"
else
  NGXPGSPEED_DIR=$(tar -tzf "$DIR_TMP/${NGX_PAGESPEEDLINKFILE}" | head -1 | cut -f1 -d"/")
  echo "$NGXPGSPEED_DIR"
fi

#if [[ "$NGINX_PAGESPEEDGITMASTER" = [yY] ]]; then
  # if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
  #   rm -rf "$DIR_TMP/$NGXPGSPEED_DIR"
  # fi
  # \cp -Rf incubator-pagespeed-ngx-master "$NGXPGSPEED_DIR"
  # rm -rf incubator-pagespeed-ngx-master
  # rm -rf "${NGX_PAGESPEEDGITLINKFILE}"
#fi

        cecho "Download ${NGX_PAGESPEEDPSOLINKLFILE} PSOL Library..." $boldyellow
        if [ -d "$DIR_TMP/$NGXPGSPEED_DIR" ]; then
            cd "$DIR_TMP/$NGXPGSPEED_DIR"
        fi

      # 1.12+ new method https://github.com/pagespeed/ngx_pagespeed/issues/1337
      PS_BRANCHVER=$(echo $NGXPGSPEED_VER | cut -c1-4| sed -e 's|\.|00|')
      if [[ "$PS_BRANCHVER" -ge '10013' ]]; then
        if [[ "$(uname -m)" = 'x86_64' && "$PSOL_MIRROR" = [yY] ]] || [[ "$(uname -m)" = 'x86_64' && "$NGINX_PAGESPEEDGITMASTER" = [yY] ]]; then
          echo 'https://github.com/centminmod/centminmod-ngx-pagespeed/raw/master/downloads/1.13.35.2-x64.tar.gz' > PSOL_BINARY_URL
        fi
        psol_url=$(scripts/format_binary_url.sh PSOL_BINARY_URL)
        wget $psol_url
        ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
          cecho "Error: $psol_url download failed." $boldgreen
          checklogdetails
          exit 1
        else 
          cecho "Download done." $boldyellow
        fi
        tar xzf "$(basename ${psol_url})"
      elif [[ "$PS_BRANCHVER" -ge '10012' ]]; then
        psol_url=$(scripts/format_binary_url.sh PSOL_BINARY_URL)
        wget $psol_url
        ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
          cecho "Error: $psol_url download failed." $boldgreen
          checklogdetails
          exit 1
        else 
          cecho "Download done." $boldyellow
        fi
        tar xzf "$(basename ${psol_url})"
      elif [[ "$PS_BRANCHVER" -le '10011' ]]; then
        if [[ -s "${NGX_PAGESPEEDPSOLINKLFILE}" && "$(tar -tzf ${NGX_PAGESPEEDPSOLINKLFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
          cecho "${NGX_PAGESPEEDPSOLINKLFILE} Archive found, skipping download..." $boldgreen
        else
          echo "wget --progress=bar ${NGX_PAGESPEEDPSOLINKL} -O ${NGX_PAGESPEEDPSOLINKLFILE} --tries=3"
          wget --progress=bar "${NGX_PAGESPEEDPSOLINKL}" -O "${NGX_PAGESPEEDPSOLINKLFILE}" --tries=3
          ERROR=$?
          if [[ "$ERROR" != '0' ]]; then
            cecho "Error: ${NGX_PAGESPEEDPSOLINKLFILE} download failed." $boldgreen
            checklogdetails
            exit 1
          else 
            cecho "Download done." $boldyellow
          fi
        fi
        tar xzf "${NGX_PAGESPEEDPSOLINKLFILE}"
      fi        
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_PAGESPEEDPSOLINKLFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_PAGESPEEDPSOLINKLFILE} valid file." $boldyellow
    cd "$DIR_TMP"
echo ""
  fi

  fi # NGINX_PAGESPEED=y

}

ngxmoduletarball() {
### nginx modules ###

    cd "$DIR_TMP" || exit 1

        cecho "Download ${NGX_FANCYINDEXLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_FANCYINDEXLINKFILE}" && "$(tar -tzf ${NGX_FANCYINDEXLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "ngx-fancyindex $NGINX_FANCYINDEXVER Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar -O ${NGX_FANCYINDEXLINKFILE} ${NGX_FANCYINDEXLINK} --tries=3"
        wget --progress=bar -O "${NGX_FANCYINDEXLINKFILE}" "${NGX_FANCYINDEXLINK}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_FANCYINDEXLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_FANCYINDEXLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_FANCYINDEXLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_FANCYINDEXLINKFILE} valid file." $boldyellow
echo ""
  fi

if [ ! -d "${DIR_TMP}/${NGX_FANCYINDEXLINKFILE}" ]; then
        cecho "Download ${NGX_FANCYINDEXLINKFILE} ..." $boldyellow
rm -rf "${NGX_FANCYINDEXLINKFILE}"

    if [[ -s "${NGX_FANCYINDEXLINKFILE}" && "$(tar -tzf ${NGX_FANCYINDEXLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "ngx-fancyindex $NGINX_FANCYINDEXVER Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar -O ${NGX_FANCYINDEXLINKFILE} ${NGX_FANCYINDEXLINK} --tries=3"
        wget --progress=bar -O "${NGX_FANCYINDEXLINKFILE}" "${NGX_FANCYINDEXLINK}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_FANCYINDEXLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi
fi #fancyindex recheck

tar xzf "${NGX_FANCYINDEXLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_FANCYINDEXLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_FANCYINDEXLINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_CACHEPURGEFILE} ..." $boldyellow
    if [[ -s "${NGX_CACHEPURGEFILE}" && "$(tar -tzf ${NGX_CACHEPURGEFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "ngx_cache_purge ${NGINX_CACHEPURGEVER} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar -O ${NGX_CACHEPURGEFILE} ${NGX_CACHEPURGE} --tries=3"
        wget --progress=bar -O "${NGX_CACHEPURGEFILE}" "${NGX_CACHEPURGE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_CACHEPURGEFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_CACHEPURGEFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_CACHEPURGEFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_CACHEPURGEFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_ACCESSKEYLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_ACCESSKEYLINKFILE}" && "$(tar -tzf ${NGX_ACCESSKEYLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "Nginx-accesskey 2.0.3 Archive found, skipping download..." $boldgreen
    else
        echo "wget ${NGX_ACCESSKEYLINK} -O ${NGX_ACCESSKEYLINKFILE} --tries=3"
        wget "${NGX_ACCESSKEYLINK}" -O "${NGX_ACCESSKEYLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_ACCESSKEYLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_ACCESSKEYLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_ACCESSKEYLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_ACCESSKEYLINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_CONCATLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_CONCATLINKFILE}" && "$(tar -tzf ${NGX_CONCATLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_CONCATLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${NGX_CONCATLINK} -O ${NGX_CONCATLINKFILE} --tries=3"
        wget --progress=bar "${NGX_CONCATLINK}" -O "${NGX_CONCATLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_CONCATLINKFILE} download failed." $boldgreen

checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_CONCATLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_CONCATLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_CONCATLINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_HEADERSMORELINKFILE} ..." $boldyellow
    if [[ -s "${NGX_HEADERSMORELINKFILE}" && "$(tar -tzf ${NGX_HEADERSMORELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_HEADERSMORELINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${NGX_HEADERSMORELINK} -O ${NGX_HEADERSMORELINKFILE} --tries=3"
        wget --progress=bar "${NGX_HEADERSMORELINK}" -O "${NGX_HEADERSMORELINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_HEADERSMORELINKFILE} download failed." $boldgreen

checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_HEADERSMORELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_HEADERSMORELINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_HEADERSMORELINKFILE} valid file." $boldyellow
echo ""
  fi

# only NGINX_STICKY='y' builds the sticky module; downloading it always made a dead source
# (Bitbucket HTTP 410, 2026-12) abort every install and menu 4 run
if [[ "$NGINX_STICKY" = [yY] ]]; then
        cecho "Download ${NGX_STICKYLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_STICKYLINKFILE}" && "$(tar -tzf ${NGX_STICKYLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_STICKYLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${NGX_STICKYLINK} -O ${NGX_STICKYLINKFILE} --tries=3"
        wget --progress=bar "${NGX_STICKYLINK}" -O "${NGX_STICKYLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_STICKYLINKFILE} download failed." $boldgreen

checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_STICKYLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_STICKYLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_STICKYLINKFILE} valid file." $boldyellow
         # a directory left by an earlier build would make mv nest or fail, reusing stale source
         rm -rf "nginx-sticky-module-${NGINX_STICKYVER}"
         # the top directory depends on the source: nginx-goodies-nginx-sticky-module-ng-<hash>
         # (cached Bitbucket tarballs) or nginx-sticky-module-ng-<ref> (GitHub)
         mv "$(tar -tzf "${NGX_STICKYLINKFILE}" | head -1 | cut -f1 -d"/")" "nginx-sticky-module-${NGINX_STICKYVER}"
echo ""
  fi
fi

        cecho "Download ${NGX_UPSTREAMCHECKLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_UPSTREAMCHECKLINKFILE}" && "$(tar -tzf ${NGX_UPSTREAMCHECKLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_UPSTREAMCHECKLINKFILE} Archive found, skipping download..." $boldgreen
    else
        echo "wget --progress=bar ${NGX_UPSTREAMCHECKLINK} -O ${NGX_UPSTREAMCHECKLINKFILE} --tries=3"
        wget --progress=bar "${NGX_UPSTREAMCHECKLINK}" -O "${NGX_UPSTREAMCHECKLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_UPSTREAMCHECKLINKFILE} download failed." $boldgreen

checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_UPSTREAMCHECKLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_UPSTREAMCHECKLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_UPSTREAMCHECKLINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_HTTPREDISLINKFILE} ..." $boldyellow
    if [[ -s "${NGX_HTTPREDISLINKFILE}" && "$(tar -tzf ${NGX_HTTPREDISLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "ngx_http_redis Archive found, skipping download..." $boldgreen
    else
        echo "wget ${NGX_HTTPREDISLINK} -O ${NGX_HTTPREDISLINKFILE} --tries=3"
        wget "${NGX_HTTPREDISLINK}" -O "${NGX_HTTPREDISLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_HTTPREDISLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_HTTPREDISLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_HTTPREDISLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_HTTPREDISLINKFILE} valid file." $boldyellow
echo ""
    fi    

nginxpcretarball
# PCRE2 is only built when NGINX_PCRE_TWO='y' (pcre_two_dir_check fetches it again then),
# so a failed PCRE2 download must not stop installs and menu 4 runs that do not use it
if [[ "$NGINX_PCRE_TWO" = [yY] ]]; then
  nginxpcretwotarball
fi
nginxwebdavtarball
nginxpgspeedtarball

### nginx modules ###
} # ngxmoduletarball


###############################################
openrestytarball() {
if [ "$NGINX_OPENRESTY" == 'y' ]; then

        cecho "Download ${NGX_MEMCLINKFILE} ..." $boldyellow
if [[ -s "${NGX_MEMCLINKFILE}" && "$(tar -tzf ${NGX_MEMCLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_MEMCLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_MEMCLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_MEMCLINKFILE}"
        echo "wget --progress=bar ${NGX_MEMCLINK} -O ${NGX_MEMCLINKFILE} --tries=3"
        wget --progress=bar "${NGX_MEMCLINK}" -O "${NGX_MEMCLINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_MEMCLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_MEMCLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_MEMCLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_MEMCLINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_SRCACHELINKFILE} ..." $boldyellow
if [[ -s "${NGX_SRCACHELINKFILE}" && "$(tar -tzf ${NGX_SRCACHELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_SRCACHELINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_SRCACHELINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_SRCACHELINKFILE}"
        echo "wget --progress=bar ${NGX_SRCACHELINK} -O ${NGX_SRCACHELINKFILE} --tries=3"
        wget --progress=bar "${NGX_SRCACHELINK}" -O "${NGX_SRCACHELINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_SRCACHELINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_SRCACHELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_SRCACHELINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_SRCACHELINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${NGX_DEVELKITLINKFILE} ..." $boldyellow
if [[ -s "${NGX_DEVELKITLINKFILE}" && "$(tar -tzf ${NGX_DEVELKITLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_DEVELKITLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_DEVELKITLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_DEVELKITLINKFILE}"
        echo "wget --progress=bar ${NGX_DEVELKITLINK} -O ${NGX_DEVELKITLINKFILE} --tries=3"
        wget --progress=bar "${NGX_DEVELKITLINK}" -O "${NGX_DEVELKITLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_DEVELKITLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_DEVELKITLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_DEVELKITLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_DEVELKITLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_SETMISCLINKFILE} ..." $boldyellow
if [[ -s "${NGX_SETMISCLINKFILE}" && "$(tar -tzf ${NGX_SETMISCLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_SETMISCLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_SETMISCLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_SETMISCLINKFILE}"
        echo "wget --progress=bar ${NGX_SETMISCLINK} -O ${NGX_SETMISCLINKFILE} --tries=3"
        wget --progress=bar "${NGX_SETMISCLINK}" -O "${NGX_SETMISCLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_SETMISCLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_SETMISCLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_SETMISCLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_SETMISCLINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_ECHOLINKFILE} ..." $boldyellow
if [[ -s "${NGX_ECHOLINKFILE}" && "$(tar -tzf ${NGX_ECHOLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_ECHOLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_ECHOLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_ECHOLINKFILE}"
        echo "wget --progress=bar ${NGX_ECHOLINK} -O ${NGX_ECHOLINKFILE} --tries=3"
        wget --progress=bar "${NGX_ECHOLINK}" -O "${NGX_ECHOLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_ECHOLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_ECHOLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_ECHOLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_ECHOLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_REDISLINKFILE} ..." $boldyellow
if [[ -s "${NGX_REDISLINKFILE}" && "$(tar -tzf ${NGX_REDISLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_REDISLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_REDISLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_REDISLINKFILE}"
        echo "wget --progress=bar ${NGX_REDISLINK} -O ${NGX_REDISLINKFILE} --tries=3"
        wget --progress=bar "${NGX_REDISLINK}" -O "${NGX_REDISLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_REDISLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_REDISLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_REDISLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_REDISLINKFILE} valid file." $boldyellow
echo ""
    fi # redis2    

    # ORESTY_LUANGINX=y|n
    if [[ "$ORESTY_LUANGINX" = [yY] ]]; then

        cecho "Download ${NGX_LUANGINXLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUANGINXLINKFILE}" && "$(tar -tzf ${NGX_LUANGINXLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUANGINXLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUANGINXLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUANGINXLINKFILE}"
        echo "wget --progress=bar ${NGX_LUANGINXLINK} -O ${NGX_LUANGINXLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUANGINXLINK}" -O "${NGX_LUANGINXLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUANGINXLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUANGINXLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUANGINXLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUANGINXLINKFILE} valid file." $boldyellow
echo ""
    fi

    # ORESTY_LUASTREAM=y|n
    if [[ "$ORESTY_LUASTREAM" = [yY] ]]; then

        cecho "Download ${NGX_LUASTREAMLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUASTREAMLINKFILE}" && "$(tar -tzf ${NGX_LUASTREAMLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUASTREAMLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUASTREAMLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUASTREAMLINKFILE}"
        echo "wget --progress=bar ${NGX_LUASTREAMLINK} -O ${NGX_LUASTREAMLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUASTREAMLINK}" -O "${NGX_LUASTREAMLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUASTREAMLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUASTREAMLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUASTREAMLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUASTREAMLINKFILE} valid file." $boldyellow
echo ""
    fi
    fi # ORESTY_LUASTREAM=y|n

        cecho "Download ${NGX_LUAMEMCACHEDLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAMEMCACHEDLINKFILE}" && "$(tar -tzf ${NGX_LUAMEMCACHEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAMEMCACHEDLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAMEMCACHEDLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAMEMCACHEDLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAMEMCACHEDLINK} -O ${NGX_LUAMEMCACHEDLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAMEMCACHEDLINK}" -O "${NGX_LUAMEMCACHEDLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAMEMCACHEDLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAMEMCACHEDLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAMEMCACHEDLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAMEMCACHEDLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUAMYSQLLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAMYSQLLINKFILE}" && "$(tar -tzf ${NGX_LUAMYSQLLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAMYSQLLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAMYSQLLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAMYSQLLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAMYSQLLINK} -O ${NGX_LUAMYSQLLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAMYSQLLINK}" -O "${NGX_LUAMYSQLLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAMYSQLLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAMYSQLLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAMYSQLLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAMYSQLLINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUAREDISLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAREDISLINKFILE}" && "$(tar -tzf ${NGX_LUAREDISLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAREDISLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAREDISLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAREDISLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAREDISLINK} -O ${NGX_LUAREDISLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAREDISLINK}" -O "${NGX_LUAREDISLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAREDISLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAREDISLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAREDISLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAREDISLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUADNSLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUADNSLINKFILE}" && "$(tar -tzf ${NGX_LUADNSLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUADNSLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUADNSLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUADNSLINKFILE}"
        echo "wget --progress=bar ${NGX_LUADNSLINK} -O ${NGX_LUADNSLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUADNSLINK}" -O "${NGX_LUADNSLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUADNSLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUADNSLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUADNSLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUADNSLINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUAUPLOADLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAUPLOADLINKFILE}" && "$(tar -tzf ${NGX_LUAUPLOADLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAUPLOADLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAUPLOADLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAUPLOADLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAUPLOADLINK} -O ${NGX_LUAUPLOADLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAUPLOADLINK}" -O "${NGX_LUAUPLOADLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPLOADLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAUPLOADLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPLOADLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAUPLOADLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUAWEBSOCKETLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAWEBSOCKETLINKFILE}" && "$(tar -tzf ${NGX_LUAWEBSOCKETLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAWEBSOCKETLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAWEBSOCKETLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAWEBSOCKETLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAWEBSOCKETLINK} -O ${NGX_LUAWEBSOCKETLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAWEBSOCKETLINK}" -O "${NGX_LUAWEBSOCKETLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAWEBSOCKETLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAWEBSOCKETLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAWEBSOCKETLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAWEBSOCKETLINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUALOCKLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUALOCKLINKFILE}" && "$(tar -tzf ${NGX_LUALOCKLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUALOCKLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUALOCKLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUALOCKLINKFILE}"
        echo "wget --progress=bar ${NGX_LUALOCKLINK} -O ${NGX_LUALOCKLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUALOCKLINK}" -O "${NGX_LUALOCKLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALOCKLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUALOCKLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALOCKLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUALOCKLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUASTRINGLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUASTRINGLINKFILE}" && "$(tar -tzf ${NGX_LUASTRINGLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUASTRINGLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUASTRINGLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUASTRINGLINKFILE}"
        echo "wget --progress=bar ${NGX_LUASTRINGLINK} -O ${NGX_LUASTRINGLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUASTRINGLINK}" -O "${NGX_LUASTRINGLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUASTRINGLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUASTRINGLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUASTRINGLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUASTRINGLINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUAREDISPARSERLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAREDISPARSERLINKFILE}" && "$(tar -tzf ${NGX_LUAREDISPARSERLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAREDISPARSERLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAREDISPARSERLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAREDISPARSERLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAREDISPARSERLINK} -O ${NGX_LUAREDISPARSERLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAREDISPARSERLINK}" -O "${NGX_LUAREDISPARSERLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAREDISPARSERLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAREDISPARSERLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAREDISPARSERLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAREDISPARSERLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUAUPSTREAMCHECKLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAUPSTREAMCHECKLINKFILE}" && "$(tar -tzf ${NGX_LUAUPSTREAMCHECKLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAUPSTREAMCHECKLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAUPSTREAMCHECKLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAUPSTREAMCHECKLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAUPSTREAMCHECKLINK} -O ${NGX_LUAUPSTREAMCHECKLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAUPSTREAMCHECKLINK}" -O "${NGX_LUAUPSTREAMCHECKLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMCHECKLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAUPSTREAMCHECKLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMCHECKLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAUPSTREAMCHECKLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUALRUCACHELINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUALRUCACHELINKFILE}" && "$(tar -tzf ${NGX_LUALRUCACHELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUALRUCACHELINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUALRUCACHELINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUALRUCACHELINKFILE}"
        echo "wget --progress=bar ${NGX_LUALRUCACHELINK} -O ${NGX_LUALRUCACHELINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUALRUCACHELINK}" -O "${NGX_LUALRUCACHELINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALRUCACHELINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUALRUCACHELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALRUCACHELINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUALRUCACHELINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUARESTYCORELINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUARESTYCORELINKFILE}" && "$(tar -tzf ${NGX_LUARESTYCORELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUARESTYCORELINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUARESTYCORELINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUARESTYCORELINKFILE}"
        echo "wget --progress=bar ${NGX_LUARESTYCORELINK} -O ${NGX_LUARESTYCORELINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUARESTYCORELINK}" -O "${NGX_LUARESTYCORELINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUARESTYCORELINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUARESTYCORELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUARESTYCORELINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUARESTYCORELINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUAUPSTREAMLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAUPSTREAMLINKFILE}" && "$(tar -tzf ${NGX_LUAUPSTREAMLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAUPSTREAMLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAUPSTREAMLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAUPSTREAMLINKFILE}"
        echo "wget --progress=bar ${NGX_LUAUPSTREAMLINK} -O ${NGX_LUAUPSTREAMLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAUPSTREAMLINK}" -O "${NGX_LUAUPSTREAMLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAUPSTREAMLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAUPSTREAMLINKFILE} valid file." $boldyellow
echo ""
    fi      

        cecho "Download ${NGX_LUALOGGERSOCKETLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUALOGGERSOCKETLINKFILE}" && "$(tar -tzf ${NGX_LUALOGGERSOCKETLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUALOGGERSOCKETLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUALOGGERSOCKETLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUALOGGERSOCKETLINKFILE}"
        echo "wget --progress=bar ${NGX_LUALOGGERSOCKETLINK} -O ${NGX_LUALOGGERSOCKETLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUALOGGERSOCKETLINK}" -O "${NGX_LUALOGGERSOCKETLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALOGGERSOCKETLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUALOGGERSOCKETLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUALOGGERSOCKETLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUALOGGERSOCKETLINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUACOOKIELINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUACOOKIELINKFILE}" && "$(tar -tzf ${NGX_LUACOOKIELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUACOOKIELINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUACOOKIELINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUACOOKIELINKFILE}"
        echo "wget --progress=bar ${NGX_LUACOOKIELINK} -O ${NGX_LUACOOKIELINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUACOOKIELINK}" -O "${NGX_LUACOOKIELINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUACOOKIELINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUACOOKIELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUACOOKIELINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUACOOKIELINKFILE} valid file." $boldyellow
echo ""
    fi    

        cecho "Download ${NGX_LUAUPSTREAMCACHELINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUAUPSTREAMCACHELINKFILE}" && "$(tar -tzf ${NGX_LUAUPSTREAMCACHELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUAUPSTREAMCACHELINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUAUPSTREAMCACHELINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUAUPSTREAMCACHELINKFILE}"
        echo "wget --progress=bar ${NGX_LUAUPSTREAMCACHELINK} -O ${NGX_LUAUPSTREAMCACHELINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUAUPSTREAMCACHELINK}" -O "${NGX_LUAUPSTREAMCACHELINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMCACHELINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUAUPSTREAMCACHELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUAUPSTREAMCACHELINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUAUPSTREAMCACHELINKFILE} valid file." $boldyellow
echo ""
    fi

        cecho "Download ${NGX_LUACJSONLINKFILE} ..." $boldyellow
if [[ -s "${NGX_LUACJSONLINKFILE}" && "$(tar -tzf ${NGX_LUACJSONLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${NGX_LUACJSONLINKFILE} Archive found, skipping download..." $boldgreen
  else
  cecho "Error: ${NGX_LUACJSONLINKFILE} not found!!! Downloading now......" $boldgreen
  rm -rf "${NGX_LUACJSONLINKFILE}"
        echo "wget --progress=bar ${NGX_LUACJSONLINK} -O ${NGX_LUACJSONLINKFILE} --tries=3"
        wget --progress=bar "${NGX_LUACJSONLINK}" -O "${NGX_LUACJSONLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUACJSONLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi

tar xzf "${NGX_LUACJSONLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${NGX_LUACJSONLINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${NGX_LUACJSONLINKFILE} valid file." $boldyellow
echo ""
    fi    

    fi # ORESTY_LUANGINX=y|n
  
fi # openresty
}

###############################################
nginxtarball() {
local module_pid openresty_pid download_status=0

if [[ "$NGINX_INSTALL" = [yY] ]]; 
then

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
    read -ep "Would you like to compile nginx with IPv6 support? [y/n] " asknginxipv
  else
  asknginxipv="$NGINX_IPV"
  fi #unattended

    cd "$DIR_TMP" || exit 1

        cecho "Download ${NGX_LINKFILE} ..." $boldyellow
    if [[ -s "${NGX_LINKFILE}" && "$(tar -tzf ${NGX_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${NGX_LINKFILE} found, skipping download..." $boldgreen
    else
        rm -rf "${NGX_LINKFILE}"
        download_cmd "${NGX_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NGX_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NGX_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NGX_LINKFILE} valid file." $boldyellow
echo ""
  fi

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  ngxmoduletarball &
  module_pid=$!
  openrestytarball &
  openresty_pid=$!
  wait "$module_pid" || download_status=1
  wait "$openresty_pid" || download_status=1
  [[ "$download_status" -eq 0 ]] || return 1
else
  ngxmoduletarball || return $?
  openrestytarball || return $?
fi

fi # NGINX INSTALL

}

###############################################
freenginxtarball() {
local module_pid openresty_pid download_status=0

if [[ "$NGINX_INSTALL" = [yY] && "$FREENGINX_INSTALL" = [yY] ]]; 
then

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
    read -ep "Would you like to compile nginx with IPv6 support? [y/n] " asknginxipv
  else
  asknginxipv="$NGINX_IPV"
  fi #unattended

    cd "$DIR_TMP" || exit 1

        cecho "Download ${FREENGX_LINKFILE} ..." $boldyellow
    if [[ -s "${FREENGX_LINKFILE}" && "$(tar -tzf ${FREENGX_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${FREENGX_LINKFILE} found, skipping download..." $boldgreen
    else
        rm -rf "${FREENGX_LINKFILE}"
        download_cmd "${FREENGX_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${FREENGX_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${FREENGX_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${FREENGX_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${FREENGX_LINKFILE} valid file." $boldyellow
echo ""
  fi

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  ngxmoduletarball &
  module_pid=$!
  openrestytarball &
  openresty_pid=$!
  wait "$module_pid" || download_status=1
  wait "$openresty_pid" || download_status=1
  [[ "$download_status" -eq 0 ]] || return 1
else
  ngxmoduletarball || return $?
  openrestytarball || return $?
fi

fi # FREENGINX INSTALL

}

###############################################
libeventtarball() {

    cd "$DIR_TMP"

        cecho "Download ${LIBEVENTLINKFILE} ..." $boldyellow
if [[ -s "${LIBEVENTLINKFILE}" && "$(tar -tzf ${LIBEVENTLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${LIBEVENTLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${LIBEVENTLINKFILE} not found !!! Downloading now......" $boldgreen
  rm -rf "${LIBEVENTLINKFILE}"
        echo "wget ${WGETOPT} --progress=bar ${LIBEVENTLINK} --tries=3"
        wget ${WGETOPT} --progress=bar "${LIBEVENTLINK}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${LIBEVENTLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${LIBEVENTLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${LIBEVENTLINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${LIBEVENTLINKFILE} valid file." $boldyellow
echo ""
  fi

}

###############################################
mailparsephpextlocaltarball() {

    cd "$DIR_TMP"
    rm -rf mailparse*

        cecho "Download local ${PHPEXT_MAILPARSELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MAILPARSELINKFILE}" && "$(tar -tzf ${PHPEXT_MAILPARSELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MAILPARSELINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MAILPARSELINKFILE} local not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MAILPARSELINKLOCAL} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MAILPARSELINKLOCAL}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MAILPARSELINKFILE} local download failed." $boldgreen
checklogdetails "${PHPEXT_MAILPARSELINKFILE} is unavailable from PECL and the local mirror"
  return 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MAILPARSELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MAILPARSELINKFILE} local extraction failed." $boldgreen
checklogdetails "${PHPEXT_MAILPARSELINKFILE} from the local mirror could not be unpacked"
  return 1
else 
         cecho "${PHPEXT_MAILPARSELINKFILE} local valid file." $boldyellow
echo ""
  fi
}

###############################################
mailparsephpexttarball() {

  if [[ "$INITIALINSTALL" != [yY] ]]; then
      MAILPARSE_PHPVER=$("${CMM_PHP_CONFIG:-php-config}" --version | cut -d . -f1,2)
  else
      MAILPARSE_PHPVER=$(echo $PHP_VERSION | cut -d . -f1,2)
  fi
  echo "$MAILPARSE_PHPVER" | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
  PHPSEVEN_CHECKVER=$?
  echo $PHPSEVEN_CHECKVER

  # mailparse 3.0.0 only works with PHP 7.0 branch
  # so use 2.1.6 if not PHP 7.0 branch
  if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
      # pick by the PHP being built, PHPMVER is the PHP_VERSION default and not a menu 5 target
      if [[ "$MAILPARSE_PHPVER" != 7.[0-3] ]]; then
          MAILPARSEPHP_VER="$MAILPARSEPHPSEVENFOUR_COMPATVER"
      else
          MAILPARSEPHP_VER="$MAILPARSEPHP_COMPATVER"
      fi
      PHPEXT_MAILPARSELINKFILE="mailparse-${MAILPARSEPHP_VER}.tgz"
      PHPEXT_MAILPARSELINK="https://pecl.php.net/get/${PHPEXT_MAILPARSELINKFILE}"
      PHPEXT_MAILPARSELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mailparse/${PHPEXT_MAILPARSELINKFILE}"
  fi
  echo "download MAILPARSEPHP_VER=$MAILPARSEPHP_VER"

  cd "$DIR_TMP"

        cecho "Download ${PHPEXT_MAILPARSELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MAILPARSELINKFILE}" && "$(tar -tzf ${PHPEXT_MAILPARSELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MAILPARSELINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MAILPARSELINKFILE} not found !!! Downloading now......" $boldgreen
        # WGETOPT has -c: a truncated or corrupt copy would be resumed into a corrupt archive
        rm -f "${PHPEXT_MAILPARSELINKFILE}"
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MAILPARSELINK} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MAILPARSELINK}" --tries=3 --timeout=60
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MAILPARSELINKFILE} download failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  mailparsephpextlocaltarball
  return $?
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MAILPARSELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MAILPARSELINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  mailparsephpextlocaltarball
  return $?
else 
         cecho "${PHPEXT_MAILPARSELINKFILE} valid file." $boldyellow
echo ""
  fi
}

###############################################
imagickphpextlocaltarball() {

  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    # PHP 7+ requires imagick >3.4.4 i.e. 3.6.0+
    # PHP 5.x requires imagick <=3.4.4
    IMAGICKPHP_VER="$IMAGICKPHP_SEVEN_VER"
    PHPEXT_IMAGICKLINKFILE="imagick-${IMAGICKPHP_VER}.tgz"
    PHPEXT_IMAGICKLINK="https://pecl.php.net/get/${PHPEXT_IMAGICKLINKFILE}"
    PHPEXT_IMAGICKLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/imagick/${PHPEXT_IMAGICKLINKFILE}"
  fi

    cd "$DIR_TMP"
    rm -rf imagick*

        cecho "Download local ${PHPEXT_IMAGICKLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_IMAGICKLINKFILE}" && "$(tar -tzf ${PHPEXT_IMAGICKLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_IMAGICKLINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_IMAGICKLINKFILE} local not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_IMAGICKLINKLOCAL} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_IMAGICKLINKLOCAL}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_IMAGICKLINKFILE} local download failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_IMAGICKLINKFILE}..."
  return 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_IMAGICKLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_IMAGICKLINKFILE} local extraction failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_IMAGICKLINKFILE}..."
  return 1
else 
         cecho "${PHPEXT_IMAGICKLINKFILE} local valid file." $boldyellow
echo ""
  fi
}

###############################################
imagickphpexttarball() {

  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' || "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' || "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' || "$PHPVER_ID" -ge '80000' ]]; then
    # PHP 7+ requires imagick >3.4.4 i.e. 3.6.0+
    # PHP 5.x requires imagick <=3.4.4
    IMAGICKPHP_VER="$IMAGICKPHP_SEVEN_VER"
    PHPEXT_IMAGICKLINKFILE="imagick-${IMAGICKPHP_VER}.tgz"
    PHPEXT_IMAGICKLINK="https://pecl.php.net/get/${PHPEXT_IMAGICKLINKFILE}"
    PHPEXT_IMAGICKLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/imagick/${PHPEXT_IMAGICKLINKFILE}"
  fi

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_IMAGICKLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_IMAGICKLINKFILE}" && "$(tar -tzf ${PHPEXT_IMAGICKLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_IMAGICKLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_IMAGICKLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_IMAGICKLINK} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_IMAGICKLINK}" --tries=3 --timeout=60
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_IMAGICKLINKFILE} download failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  imagickphpextlocaltarball
  return $?
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_IMAGICKLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_IMAGICKLINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  imagickphpextlocaltarball
  return $?
else 
         cecho "${PHPEXT_IMAGICKLINKFILE} valid file." $boldyellow
echo ""
  fi
}

###############################################
memcacheextlocaltarball() {

    cd "$DIR_TMP"
    rm -rf memcache*

        cecho "Download local ${PHPEXT_MEMCACHELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MEMCACHELINKFILE}" && "$(tar -tzf ${PHPEXT_MEMCACHELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MEMCACHELINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MEMCACHELINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MEMCACHELINKLOCAL} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MEMCACHELINKLOCAL}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHELINKFILE} local download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MEMCACHELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHELINKFILE} local extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PHPEXT_MEMCACHELINKFILE} local valid file." $boldyellow
echo ""
  fi
}

###############################################
memcacheexttarball() {

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_MEMCACHELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MEMCACHELINKFILE}" && "$(tar -tzf ${PHPEXT_MEMCACHELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MEMCACHELINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MEMCACHELINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MEMCACHELINK} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MEMCACHELINK}" --tries=3 --timeout=60
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHELINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MEMCACHELINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHELINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  memcacheextlocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${PHPEXT_MEMCACHELINKFILE} valid file." $boldyellow
echo ""
  fi
}

###############################################
memcachedphplocaltarball() {

    cd "$DIR_TMP"
    rm -rf memcached*

        cecho "Download local ${PHPEXT_MEMCACHEDLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MEMCACHEDLINKFILE}" && "$(tar -tzf ${PHPEXT_MEMCACHEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MEMCACHEDLINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MEMCACHEDLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MEMCACHEDLINKLOCAL} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MEMCACHEDLINKLOCAL}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHEDLINKFILE} local download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MEMCACHEDLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHEDLINKFILE} local extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PHPEXT_MEMCACHEDLINKFILE} local valid file." $boldyellow
echo ""
  fi
}

###############################################
memcachedphptarball() {

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_MEMCACHEDLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MEMCACHEDLINKFILE}" && "$(tar -tzf ${PHPEXT_MEMCACHEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MEMCACHEDLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MEMCACHEDLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MEMCACHEDLINK} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MEMCACHEDLINK}" --tries=3 --timeout=60
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHEDLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_MEMCACHEDLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_MEMCACHEDLINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  memcachedphplocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${PHPEXT_MEMCACHEDLINKFILE} valid file." $boldyellow
echo ""
  fi
}

###############################################
redisphplocaltarball() {

    cd "$DIR_TMP"
    rm -rf redis*

        cecho "Download local ${PHPEXT_REDISLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_REDISLINKFILE}" && "$(tar -tzf ${PHPEXT_REDISLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_REDISLINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_REDISLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_REDISLINKLOCAL} -O ${PHPEXT_REDISLINKFILE} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_REDISLINKLOCAL}" -O "${PHPEXT_REDISLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_REDISLINKFILE} local download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_REDISLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_REDISLINKFILE} local extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${PHPEXT_REDISLINKFILE} local valid file." $boldyellow
echo ""
    fi
}

###############################################
redisphptarball() {

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_REDISLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_REDISLINKFILE}" && "$(tar -tzf ${PHPEXT_REDISLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_REDISLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_REDISLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_REDISLINK} -O ${PHPEXT_REDISLINKFILE} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_REDISLINK}" -O "${PHPEXT_REDISLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_REDISLINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_REDISLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_REDISLINKFILE} extraction failed." $boldgreen
    cecho "trying local mirror download..." $boldgreen
    redisphplocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${PHPEXT_REDISLINKFILE} valid file." $boldyellow
echo ""
    fi
}

###############################################
mongodbphplocaltarball() {
  # the PHP branch being installed or upgraded to wins over the default PHP_VERSION branch
  local mongodb_phpver="$PHPMVER"
  [[ "$PHPMUVER" =~ ^[0-9]+\.[0-9]+$ ]] && mongodb_phpver="$PHPMUVER"

  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '7.0' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7.1+ requires mongodb 1.11.1
    # PHP 7.0 requires mongodb 1.9.2
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_SEVEN_ZERO_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '7.1' || "$mongodb_phpver" = '7.2' || "$mongodb_phpver" = '7.3' || "$mongodb_phpver" = '7.4' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7 requires mongodb 1.11.1+
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_SEVEN_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.0' || "$mongodb_phpver" = '8.1' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7 requires mongodb 1.11.1+
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_EIGHT_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.2' ]]; then
    # PHP 8.2 requires mongodb 1.20.0+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTTWO_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.3' ]]; then
    # PHP 8.3 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTTHREE_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.4' ]]; then
    # PHP 8.4 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTFOUR_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.6' || "$PHPVER_ID" -ge '80600' ]]; then
    # PHP 8.6 requires mongodb 2.x: 1.21.x and 2.1.x use macros PHP 8.6 removed
    MONGODBPHP_VER="$MONGODBPHP_EIGHTSIX_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.5' || "$PHPVER_ID" -ge '80500' ]]; then
    # PHP 8.5 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTFIVE_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  fi

    cd "$DIR_TMP"
    rm -rf mongo*

        cecho "Download local ${PHPEXT_MONGODBLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MONGODBLINKFILE}" && "$(tar -tzf ${PHPEXT_MONGODBLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MONGODBLINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MONGODBLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MONGODBLINKLOCAL} -O ${PHPEXT_MONGODBLINKFILE} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MONGODBLINKLOCAL}" -O "${PHPEXT_MONGODBLINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_MONGODBLINKFILE} local download failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_MONGODBLINKFILE}..."
    return 1
else 
         cecho "Download local done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_MONGODBLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_MONGODBLINKFILE} local extraction failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_MONGODBLINKFILE}..."
    return 1
else 
         cecho "${PHPEXT_MONGODBLINKFILE} local valid file." $boldyellow
echo ""
    fi
}

###############################################
mongodbphptarball() {
  # the PHP branch being installed or upgraded to wins over the default PHP_VERSION branch
  local mongodb_phpver="$PHPMVER"
  [[ "$PHPMUVER" =~ ^[0-9]+\.[0-9]+$ ]] && mongodb_phpver="$PHPMUVER"

  if [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '7.0' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7.1+ requires mongodb 1.11.1
    # PHP 7.0 requires mongodb 1.9.2
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_SEVEN_ZERO_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '7.1' || "$mongodb_phpver" = '7.2' || "$mongodb_phpver" = '7.3' || "$mongodb_phpver" = '7.4' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7 requires mongodb 1.11.1+
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_SEVEN_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.0' || "$mongodb_phpver" = '8.1' ]]; then
    # PHP 8 requires mongodb =>1.12.0
    # PHP 7 requires mongodb 1.11.1+
    # PHP 5.x requires mongodb <=1.7.5
    MONGODBPHP_VER="$MONGODBPHP_EIGHT_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.2' ]]; then
    # PHP 8.2 requires mongodb 1.20.0+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTTWO_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.3' ]]; then
    # PHP 8.3 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTTHREE_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.4' ]]; then
    # PHP 8.4 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTFOUR_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.6' || "$PHPVER_ID" -ge '80600' ]]; then
    # PHP 8.6 requires mongodb 2.x: 1.21.x and 2.1.x use macros PHP 8.6 removed
    MONGODBPHP_VER="$MONGODBPHP_EIGHTSIX_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  elif [[ "$CENTOS_SEVEN" -eq '7' || "$CENTOS_EIGHT" -eq '8' || "$CENTOS_NINE" -eq '9' || "$CENTOS_TEN" -eq '10' ]] && [[ "$mongodb_phpver" = '8.5' || "$PHPVER_ID" -ge '80500' ]]; then
    # PHP 8.5 requires mongodb 1.21.2+
    MONGODBPHP_VER="$MONGODBPHP_EIGHTFIVE_VER"
    PHPEXT_MONGODBLINKFILE="mongodb-${MONGODBPHP_VER}.tgz"
    PHPEXT_MONGODBLINK="https://pecl.php.net/get/${PHPEXT_MONGODBLINKFILE}"
    PHPEXT_MONGODBLINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mongodb/${PHPEXT_MONGODBLINKFILE}"
  fi

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_MONGODBLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_MONGODBLINKFILE}" && "$(tar -tzf ${PHPEXT_MONGODBLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_MONGODBLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_MONGODBLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_MONGODBLINK} -O ${PHPEXT_MONGODBLINKFILE} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_MONGODBLINK}" -O "${PHPEXT_MONGODBLINKFILE}" --tries=3 --timeout=60
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_MONGODBLINKFILE} download failed." $boldgreen
    cecho "trying local mirror download..." $boldgreen
    mongodbphplocaltarball
    return $?
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_MONGODBLINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_MONGODBLINKFILE} extraction failed." $boldgreen
    cecho "trying local mirror download..." $boldgreen
    mongodbphplocaltarball
    return $?
else 
         cecho "${PHPEXT_MONGODBLINKFILE} valid file." $boldyellow
echo ""
    fi
}

###############################################
swoolephplocaltarball() {

# For PHPMVER (install)
if [[ "$PHPMVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMVER" = '7.4' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '5.5' || "$PHPMVER" = '5.6' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_FIVE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '7.1' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ONE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '7.0' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ZERO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.0' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_ZERO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.1' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_ONE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.2' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_TWO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.3' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_THREE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.4' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_FOUR_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMVER" = '8.5' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_FIVE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
fi

# For PHPMUVER (upgrade)
if [[ "$PHPMUVER" = '7.2' || "$PHPMUVER" = '7.3' || "$PHPMUVER" = '7.4' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '5.5' || "$PHPMUVER" = '5.6' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_FIVE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '7.1' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ONE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '7.0' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ZERO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.0' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_ZERO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.1' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_ONE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.2' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_TWO_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.3' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_THREE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.4' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_FOUR_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
elif [[ "$PHPMUVER" = '8.5' ]]; then
    PHPSWOOLE_VER="$PHPSWOOLE_EIGHT_FIVE_VER"
    PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
    PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
    PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
fi

    cd "$DIR_TMP"
    rm -rf swoole*

        cecho "Download local ${PHPEXT_SWOOLELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_SWOOLELINKFILE}" && "$(tar -tzf ${PHPEXT_SWOOLELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_SWOOLELINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_SWOOLELINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_SWOOLELINKLOCAL} -O ${PHPEXT_SWOOLELINKFILE} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_SWOOLELINKLOCAL}" -O "${PHPEXT_SWOOLELINKFILE}" --tries=3
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_SWOOLELINKFILE} local download failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_SWOOLELINKFILE}..."
    return 1
else 
         cecho "Download local done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_SWOOLELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_SWOOLELINKFILE} local extraction failed." $boldgreen
checklogdetails "Continuing without ${PHPEXT_SWOOLELINKFILE}..."
    return 1
else 
         cecho "${PHPEXT_SWOOLELINKFILE} local valid file." $boldyellow
echo ""
    fi
}

###############################################
swoolephptarball() {

    if [[ "$PHPMVER" = '7.2' || "$PHPMUVER" = '7.2' || "$PHPMVER" = '7.3' || "$PHPMUVER" = '7.3' || "$PHPMVER" = '7.4' || "$PHPMUVER" = '7.4' || "$PHPMVER" = '8.0' || "$PHPMUVER" = '8.0' || "$PHPMVER" = '8.1' || "$PHPMUVER" = '8.1' || "$PHPMVER" = '8.2' || "$PHPMUVER" = '8.2' || "$PHPMVER" = '8.3' || "$PHPMUVER" = '8.3' || "$PHPMVER" = '8.4' || "$PHPMUVER" = '8.4' || "$PHPMVER" = '8.5' || "$PHPMUVER" = '8.5' ]]; then
        PHPSWOOLE_VER="$PHPSWOOLE_VER"
        PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
        PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
        PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
    elif [[ "$PHPMVER" = '5.5' || "$PHPMUVER" = '5.5' || "$PHPMVER" = '5.6' || "$PHPMUVER" = '5.6' ]]; then
        PHPSWOOLE_VER="$PHPSWOOLE_FIVE_VER"
        PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
        PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
        PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
    elif [[ "$PHPMVER" = '7.1' || "$PHPMUVER" = '7.1' ]]; then
        PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ONE_VER"
        PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
        PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
        PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
    elif [[ "$PHPMVER" = '7.0' || "$PHPMUVER" = '7.0' ]]; then
        PHPSWOOLE_VER="$PHPSWOOLE_SEVEN_ZERO_VER"
        PHPEXT_SWOOLELINKFILE="swoole-${PHPSWOOLE_VER}.tgz"
        PHPEXT_SWOOLELINK="https://pecl.php.net/get/${PHPEXT_SWOOLELINKFILE}"
        PHPEXT_SWOOLELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/swoole/${PHPEXT_SWOOLELINKFILE}"
    fi

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_SWOOLELINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_SWOOLELINKFILE}" && "$(tar -tzf ${PHPEXT_SWOOLELINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_SWOOLELINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_SWOOLELINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_SWOOLELINK} -O ${PHPEXT_SWOOLELINKFILE} --tries=3 --timeout=60"
        wget ${WGETOPT} --progress=bar "${PHPEXT_SWOOLELINK}" -O "${PHPEXT_SWOOLELINKFILE}" --tries=3 --timeout=60
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_SWOOLELINKFILE} download failed." $boldgreen
    cecho "trying local mirror download..." $boldgreen
    swoolephplocaltarball
    return $?
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
fi

tar xzf "${PHPEXT_SWOOLELINKFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${PHPEXT_SWOOLELINKFILE} extraction failed." $boldgreen
    cecho "trying local mirror download..." $boldgreen
    swoolephplocaltarball
    return $?
else 
         cecho "${PHPEXT_SWOOLELINKFILE} valid file." $boldyellow
echo ""
    fi
}

###############################################
libmemcachedlocaltarball() {

if [[ "$LIBMEMCACHED_YUM" = [nN] ]]; then

    cd "$DIR_TMP"

        cecho "Download local ${PHPEXT_LIBMEMCACHEDLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_LIBMEMCACHEDLINKFILE}" && "$(tar -tzf ${PHPEXT_LIBMEMCACHEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_LIBMEMCACHEDLINKFILE} local found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} not found !!! Downloading now......" $boldgreen
        echo "wget ${WGETOPT} --progress=bar ${PHPEXT_LIBMEMCACHEDLINKLOCAL} --tries=3"
        wget ${WGETOPT} --progress=bar "${PHPEXT_LIBMEMCACHEDLINKLOCAL}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} local download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PHPEXT_LIBMEMCACHEDLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} local extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PHPEXT_LIBMEMCACHEDLINKFILE} local valid file." $boldyellow
echo ""
  fi
fi #LIBMEMCACHED_YUM
}

###############################################
libmemcachedtarball() {
  local libmemcached_dlurl libmemcached_dlok

if [[ "$LIBMEMCACHED_YUM" = [nN] || "$LIBMEMCACHED_YUM" = [yY] ]]; then

    cd "$DIR_TMP"

        cecho "Download ${PHPEXT_LIBMEMCACHEDLINKFILE} ..." $boldyellow
if [[ -s "${PHPEXT_LIBMEMCACHEDLINKFILE}" && "$(tar -tzf ${PHPEXT_LIBMEMCACHEDLINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PHPEXT_LIBMEMCACHEDLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} not found !!! Downloading now......" $boldgreen
  # Centmin Mod mirror first, upstream launchpad.net only as a fallback
  libmemcached_dlok='n'
  for libmemcached_dlurl in "${PHPEXT_LIBMEMCACHEDLINKLOCAL}" "${PHPEXT_LIBMEMCACHEDLINK}"; do
    rm -f "${PHPEXT_LIBMEMCACHEDLINKFILE}"
    echo "wget ${WGETOPT} --progress=bar ${libmemcached_dlurl} -O ${PHPEXT_LIBMEMCACHEDLINKFILE} --tries=3 --timeout=60"
    if wget ${WGETOPT} --progress=bar "${libmemcached_dlurl}" -O "${PHPEXT_LIBMEMCACHEDLINKFILE}" --tries=3 --timeout=60 && tar -tzf "${PHPEXT_LIBMEMCACHEDLINKFILE}" >/dev/null 2>&1; then
      libmemcached_dlok='y'
      break
    fi
    cecho "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} download from ${libmemcached_dlurl} failed." $boldgreen
  done
  if [[ "$libmemcached_dlok" != 'y' ]]; then
    rm -f "${PHPEXT_LIBMEMCACHEDLINKFILE}"
    if [[ "$LIBMEMCACHED_YUM" = [yY] ]]; then
      # LIBMEMCACHED_YUM='y' installs libmemcached from YUM on EL7+ or with remi.repo
      cecho "Warning: ${PHPEXT_LIBMEMCACHEDLINKFILE} download failed, not needed with LIBMEMCACHED_YUM='y', continuing" $boldyellow
      return 0
    fi
    cecho "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} download failed." $boldgreen
    checklogdetails
    exit 1
  fi
  cecho "Download done." $boldyellow
fi

tar xzf "${PHPEXT_LIBMEMCACHEDLINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PHPEXT_LIBMEMCACHEDLINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  libmemcachedlocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${PHPEXT_LIBMEMCACHEDLINKFILE} valid file." $boldyellow
echo ""
  fi
fi #LIBMEMCACHED_YUM
}

###############################################
twemperftarball() {

    cd "$DIR_TMP"

        cecho "Download ${TWEMPERF_LINKFILE} ..." $boldyellow
if [[ -s "${TWEMPERF_LINKFILE}" && "$(tar -tzf ${TWEMPERF_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${TWEMPERF_LINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${TWEMPERF_LINKFILE} not found !!! Downloading now......" $boldgreen
        
     echo "wget ${WGETOPT} --progress=bar ${TWEMPERF_LINK} -O ${TWEMPERF_LINKFILE} --tries=3"
     wget ${WGETOPT} --progress=bar "${TWEMPERF_LINK}" -O "${TWEMPERF_LINKFILE}" --tries=3

ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${TWEMPERF_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

if [ ! -d "twemperf-${TWEMPERF_VER}" ]; then
tar xzf "${TWEMPERF_LINKFILE}"
fi

ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${TWEMPERF_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${TWEMPERF_LINKFILE} valid file." $boldyellow
echo ""
  fi

}

###############################################
memcachetarball() {
  MEMCACHED_ALT="$1"

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install Memcached Server? (default uses 16MB RAM each) [y/n] " askmemcinstall
  else
  askmemcinstall='y'
  fi #unattended
if [[ "$askmemcinstall" = [yY] ]];
then
MEMCINSTALL='y'

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install how many Memcached servers ? 1 or 2 ?: " nomemcachedservers
echo "will install $nomemcachedservers Memcached servers"
echo ""
  else
  nomemcachedservers='1'
  fi #unattended

libeventtarball

#########################################################
        cecho "Download ${MEMCACHEDSERVER_LINKFILE} ..." $boldyellow
if [[ -s "${MEMCACHEDSERVER_LINKFILE}" && "$(tar -tzf ${MEMCACHEDSERVER_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${MEMCACHEDSERVER_LINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${MEMCACHEDSERVER_LINKFILE} not found !!! Downloading now......" $boldgreen
  curl -${ipv_forceopt}Is --connect-timeout 30 --max-time 30 "${MEMCACHEDSERVER_LINK}" | grep 'HTTP/' | grep '200'
  MEMCACHEDSERVER_CURLCHECK=$?
  if [[ "$MEMCACHEDSERVER_CURLCHECK" != '0' ]]; then
    MEMCACHEDSERVER_LINKFILE="memcached-${MEMCACHED_VERSION}.tar.gz"
    MEMCACHEDSERVER_LINK="$MEMCACHEDSERVER_LINKLOCAL"
  fi
  if [[ "$MEMCACHED_ALT" != 'local' ]]; then
    echo "wget ${WGETOPT} --progress=bar ${MEMCACHEDSERVER_LINK} --tries=3"
    wget ${WGETOPT} --progress=bar "${MEMCACHEDSERVER_LINK}" --tries=3
  else
    echo "wget ${WGETOPT} --progress=bar ${MEMCACHEDSERVER_LINKLOCAL} --tries=3"
    wget ${WGETOPT} --progress=bar "${MEMCACHEDSERVER_LINKLOCAL}" --tries=3
  fi
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${MEMCACHEDSERVER_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${MEMCACHEDSERVER_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${MEMCACHEDSERVER_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${MEMCACHEDSERVER_LINKFILE} valid file." $boldyellow
echo ""
  fi

#########################################################
memcacheexttarball
memcachedphptarball
libmemcachedtarball
# twemperftarball
#########################################################

fi

}

###############################################
mysqltools() {

    cd /root

        cecho "Download ${MYSQLREPORT_LINKFILE} ..." $boldyellow
    if [ -s "${MYSQLREPORT_LINKFILE}" ]; then
        cecho "${MYSQLREPORT_LINKFILE} found, skipping download..." $boldgreen
    else
        download_cmd "${MYSQLREPORT_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${MYSQLREPORT_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download ${MYSQLREPORT_LINKFILE} done." $boldyellow
#echo ""
  fi
    fi

        cecho "Download ${MYSQLTUNER_LINKFILE} ..." $boldyellow
    if [ -s "${MYSQLTUNER_LINKFILE}" ]; then
        cecho "${MYSQLTUNER_LINKFILE} found, skipping download..." $boldgreen
    else
        echo 'wget ${WGETOPT} --progress=bar "${MYSQLTUNER_LINK}" -O "${MYSQLTUNER_LINKFILE}" --tries=3'
        wget ${WGETOPT} --progress=bar "${MYSQLTUNER_LINK}" -O "${MYSQLTUNER_LINKFILE}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${MYSQLTUNER_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download ${MYSQLTUNER_LINKFILE} done." $boldyellow
#echo ""
  fi
    fi

    chmod +x mysqlreport "${MYSQLTUNER_LINKFILE}"

}

###############################################
mariadbrpms() {


if [[ "$MDB_INSTALL" = [yY] ]]; 
then

    # The MariaDB mirror uses x86 and amd64 prefixes for rpm folders instead of i386/x84_64, so compensate for that...
    if [ ${ARCH} == 'x86_64' ];
    then
        MDB_ARCH='amd64'
    else
        MDB_ARCH='x86'
        ARCH='i386'
    fi

    cd "$DIR_TMP"

        cecho "Download MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm ..." $boldyellow
    if [ -s "MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm" ]; then
        cecho "MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm found, skipping download..." $boldgreen
    else
        download_cmd "http://ftp.osuosl.org/pub/mariadb/mariadb-${MDB_VERONLY}/centos5-${MDB_ARCH}/rpms/MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: MariaDB-client-${MDB_VERSION}.el5.${ARCH}.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

        cecho "Download MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm ..." $boldyellow
    if [ -s "MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm" ]; then
        cecho "MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm found, skipping download..." $boldgreen
    else
        download_cmd "http://ftp.osuosl.org/pub/mariadb/mariadb-${MDB_VERONLY}/centos5-${MDB_ARCH}/rpms/MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: MariaDB-devel-${MDB_VERSION}.el5.${ARCH}.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

        cecho "Download  MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm ..." $boldyellow
    if [ -s "MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm" ]; then
        cecho "MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm found, skipping download..." $boldgreen
    else
        download_cmd "http://ftp.osuosl.org/pub/mariadb/mariadb-${MDB_VERONLY}/centos5-${MDB_ARCH}/rpms/MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: MariaDB-server-${MDB_VERSION}.el5.${ARCH}.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

        cecho "Download MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm ..." $boldyellow
    if [ -s "MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm" ]; then
        cecho "MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm found, skipping download..." $boldgreen
    else
        download_cmd "http://ftp.osuosl.org/pub/mariadb/mariadb-${MDB_VERONLY}/centos5-${MDB_ARCH}/rpms/MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: MariaDB-shared-${MDB_VERSION}.el5.${ARCH}.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

        cecho "Download MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm ..." $boldyellow
    if [ -s "MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm" ]; then
        cecho "MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm found, skipping download..." $boldgreen
    else
        download_cmd "http://ftp.osuosl.org/pub/mariadb/mariadb-${MDB_VERONLY}/centos5-${MDB_ARCH}/rpms/MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: MariaDB-test-${MDB_VERSION}.el5.${ARCH}.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

fi

}

###############################################
mariadbyumrepo() {

if [[ "$MDB_YUMREPOINSTALL" = [yY] ]]; 
then

    cd "$DIR_TMP"

        cecho "Download ourdelta-release-5-1.noarch.rpm ..." $boldyellow
    if [ -s ourdelta-release-5-1.noarch.rpm ]; then
        cecho "ourdelta-release-5-1.noarch.rpm found, skipping download..." $boldgreen
    else
        download_cmd http://master.ourdelta.org/yum/CentOS-MariaDB52/ourdelta-release-5-1.noarch.rpm "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ourdelta-release-5-1.noarch.rpm download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

fi

}


###############################################
gperftools() {

if [[ "$GPERFTOOLS_SOURCEINSTALL" = [yY] ]]; 
then

    cd "$DIR_TMP"

        cecho "Download ${LIBUNWIND_LINKFILE} ..." $boldyellow
    if [[ -s "${LIBUNWIND_LINKFILE}" && "$(tar -tzf ${LIBUNWIND_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "libunwind ${LIBUNWIND_VERSION} found, skipping download..." $boldgreen 
    else
        download_cmd "${LIBUNWIND_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${LIBUNWIND_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${LIBUNWIND_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${LIBUNWIND_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${LIBUNWIND_LINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${GPERFTOOL_LINKFILE} ..." $boldyellow
    if [[ -s "${GPERFTOOL_LINKFILE}" && "$(tar -tzf ${GPERFTOOL_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "google-perftools ${GPERFTOOLS_VERSION} found, skipping download..." $boldgreen
    else
        download_cmd "${GPERFTOOL_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${GPERFTOOL_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${GPERFTOOL_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${GPERFTOOL_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${GPERFTOOL_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
openssldownload() {

if [ -f "${CONFIGSCANBASE}/custom_config.inc" ]; then
  OPENSSL_VERSION_CUSTOMCONFIG=$(awk -F "'" '/^OPENSSL_VERSION=/ {print $2}' "${CONFIGSCANBASE}/custom_config.inc")
  if [[ "${OPENSSL_VERSION}" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0j' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0i' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0h' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0g' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0f' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0e' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0d' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0c' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0b' || "$OPENSSL_VERSION_CUSTOMCONFIG" = '1.1.0a' ]]; then
    # force old OpenSSL 1.1.0 branch versions to newer
    # 1.1.1 branch if detected as some folks hardcode override
    # OPENSSL_VERSION variable in /etc/centminmod/custom_config.inc
    # and forget to update them and over time they are out of sync
    # with OPENSSL_VERSION updated and set in centmin.sh
    #
    # also OpenSSL 1.1.0j seems to be failing Nginx compiles so this
    # is a workaround to jump to 1.1.1a working version for now
    OPENSSL_VERSION="$OPENSSL_VERSION_OLDOVERRIDE"
    OPENSSL_LINKFILE="openssl-${OPENSSL_VERSION}.tar.gz"
    OPENSSL_LINK="https://github.com/openssl/openssl/releases/download/openssl-${OPENSSL_VERSION}/${OPENSSL_LINKFILE}"
  fi
fi
echo
echo "openssldownload OPENSSL_LINK=$OPENSSL_LINK"
echo 
curl -${ipv_forceopt}IsL --connect-timeout 30 --max-time 30 "$OPENSSL_LINK" | grep 'HTTP/' | grep '200'
OPENSSL_CURLCHECK=$?
if [[ "$OPENSSL_CURLCHECK" != '0' || "$(echo $OPENSSL_VERSION | grep -o '1.1.1')" = '1.1.1' ]]; then
  OPENSSL_MIRRORURL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/openssl"
  OPENSSL_LINK="${OPENSSL_MIRRORURL}/openssl-${OPENSSL_VERSION}.tar.gz"
  echo
  echo "OPENSSL_CURLCHECK OPENSSL_LINK=$OPENSSL_LINK"
  echo 
fi

if [[ "$CENTOSVER" > 5 && "$CENTOSVER" < 6 ]]; then

    cd "$DIR_TMP" || exit 1

        cecho "Download ${OPENSSL_LINKFILE} ..." $boldyellow
    if [[ -s "${OPENSSL_LINKFILE}" && "$(tar -tzf ${OPENSSL_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "openssl ${OPENSSL_VERSION} found, skipping download..." $boldgreen
    else
        if [[ "$CENTOS_SIX" = '6' ]]; then
          echo "wget --progress=bar "${OPENSSL_LINK}" "$WGETRETRY""
          wget --progress=bar "${OPENSSL_LINK}" "$WGETRETRY"
          ERROR=$?
          echo $ERROR
        else
          echo "download_cmd "${OPENSSL_LINK}" "$WGETRETRY""
          download_cmd "${OPENSSL_LINK}" "$WGETRETRY"
          ERROR=$?
          echo $ERROR
        fi

  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${OPENSSL_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${OPENSSL_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${OPENSSL_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${OPENSSL_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi # for nginx openssl

if [[ "$CENTOSVER" > 6 || "$CENTOS_TEN" = '10' ]]; then
    # Install OpenSSL
    cd "$DIR_TMP" || exit 1

        cecho "Download ${OPENSSL_LINKFILE} ..." $boldyellow
    if [ -f "${MASTER_OPENSSL_LINKFILE}" ]; then
      \cp -f "${MASTER_OPENSSL_LINKFILE}" "${OPENSSL_LINKFILE}"
    fi
    if [[ -s "${OPENSSL_LINKFILE}" && "$(tar -tzf ${OPENSSL_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "openssl ${OPENSSL_VERSION} found, skipping download..." $boldgreen
    else
        if [[ "$CENTOS_SIX" = '6' ]]; then
          echo "wget --progress=bar "${OPENSSL_LINK}" "$WGETRETRY""
          wget --progress=bar "${OPENSSL_LINK}" "$WGETRETRY"
          ERROR=$?
          echo $ERROR
        else
          echo "download_cmd "${OPENSSL_LINK}" "$WGETRETRY""
          download_cmd "${OPENSSL_LINK}" "$WGETRETRY"
          ERROR=$?
          echo $ERROR
          # copy download to master copy for reuse without needing to re-download
          \cp -f "${OPENSSL_LINKFILE}" "${MASTER_OPENSSL_LINKFILE}"
        fi

  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${OPENSSL_LINKFILE} download failed." $boldgreen
  ping -c4 $(echo "${OPENSSL_LINK}" | awk -F "/" '{print $3}')
  dig $(echo "${OPENSSL_LINK}" | awk -F "/" '{print $3}')
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${OPENSSL_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${OPENSSL_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${OPENSSL_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi # openssl centos 6

}

###############################################
libressldownload() {
    # Install LibreSSL
    libresslgeolocation
    cd "$DIR_TMP" || exit 1

        cecho "Download ${LIBRESSL_LINKFILE} ..." $boldyellow
    if [[ -s "${LIBRESSL_LINKFILE}" && "$(tar -tzf ${LIBRESSL_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "LibreSSL ${LIBRESSL_VERSION} found, skipping download..." $boldgreen
    else
        download_cmd "${LIBRESSL_LINK}" $WGETRETRY
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${LIBRESSL_LINKFILE} download failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
    fi
    fi
if [ -f "${LIBRESSL_LOCALLINKFILE}" ]; then
    tar xzf "${LIBRESSL_LOCALLINKFILE}"
else
    tar xzf "${LIBRESSL_LINKFILE}"
fi
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${LIBRESSL_LINKFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${LIBRESSL_LINKFILE} valid file." $boldyellow
echo ""
    fi
}

###############################################
pcretarball() {

if [[ "$PCRE_SOURCEINSTALL" = [yY] ]]; 
then

    cd "$DIR_TMP"

        cecho "Download pcre-${PCRE_VERSION}.tar.gz ..." $boldyellow
    if [[ -s "pcre-${PCRE_VERSION}.tar.gz" && "$(tar -tzf pcre-${PCRE_VERSION}.tar.gz >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "pcre ${PCRE_VERSION} found, skipping download..." $boldgreen
    else
        download_cmd "${PCRE_SOURCELINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: pcre-${PCRE_VERSION}.tar.gz download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "pcre-${PCRE_VERSION}.tar.gz"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: pcre-${PCRE_VERSION}.tar.gz extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "pcre-${PCRE_VERSION}.tar.gz valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
siegetarball() {
#SIEGE_VERSION

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install Siege Benchmark script ? [y/n] " asksiegeinstall
  else
  asksiegeinstall='y'
  fi #unattended
if [[ "$asksiegeinstall" = [yY] ]];
then
SIEGEINSTALL='y'

    cd "$DIR_TMP"

        cecho "Download ${SIEGE_LINKFILE} ..." $boldyellow
    if [[ -s "${SIEGE_LINKFILE}" && "$(tar -tzf ${SIEGE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${SIEGE_LINKFILE} found, skipping download..." $boldgreen
    else
        download_cmd "${SIEGE_LINKLOCAL}" $WGETRETRY
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${SIEGE_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${SIEGE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${SIEGE_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${SIEGE_LINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${SPROXY_LINKFILE} ..." $boldyellow
    if [[ -s "${SPROXY_LINKFILE}" && "$(tar -tzf ${SPROXY_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "sproxy-latest found, skipping download..." $boldgreen
    else
        download_cmd "${LOCALCENTMINMOD_MIRROR}/centminmodparts/siege/${SPROXY_LINKFILE}" $WGETRETRY
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${SPROXY_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""

  fi
    fi

tar xzf "${SPROXY_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${SPROXY_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${SPROXY_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
pythontarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install Python Update ? [y/n] " askpythonupdate
  else
  askpythonupdate='n'
  fi #unattended
if [[ "$askpythonupdate" = [yY] ]];
then
PYTHONUPDATE='y'

    cd "$DIR_TMP"

        cecho "Download ${PYTHON_LINKFILE} ..." $boldyellow
if [[ -s "${PYTHON_LINKFILE}" && "$(tar -tzf ${PYTHON_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
  cecho "${PYTHON_LINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PYTHON_LINKFILE} not found !!! Downloading now......" $boldgreen
        download_cmd "http://www.python.org/ftp/python/${PYTHON_VERSION}/${PYTHON_LINKFILE}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "${PYTHON_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
fi

tar xzf "${PYTHON_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${PYTHON_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${PYTHON_LINKFILE} valid file." $boldyellow
echo ""
  fi

        cecho "Download ${PYTHON_SETUPTOOLSLINKFILE} ..." $boldyellow
if [ -s "${PYTHON_SETUPTOOLSLINKFILE}" ]; then
  cecho "${PYTHON_SETUPTOOLSLINKFILE} found, skipping download..." $boldgreen
  else
  echo "Error: ${PYTHON_SETUPTOOLSLINKFILE} not found !!! Downloading now......" $boldgreen
        echo 'wget --progress=bar "${PYTHON_SETUPTOOLSLINK}" --tries=3'
        wget --progress=bar "${PYTHON_SETUPTOOLSLINK}" --tries=3
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "${PYTHON_SETUPTOOLSLINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download ${PYTHON_SETUPTOOLSLINKFILE} done." $boldyellow
echo ""
  fi
fi

#test egg file validity check

fi

}

###############################################
xcachetarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install XCache? (By default uses 32MB RAM) If XCache installed DO NOT install APC [y/n] " askxcacheinstall
  else
  askxcacheinstall='n'
  fi #unattended

# menu #8 install xcache
if [[ "$MANXCACHEINSTALL" = 'y' ]]; then
  askxcacheinstall='y'
fi

if [[ "$askxcacheinstall" = [yY] ]];then
XCACHESRCINSTALL='y'

    cd "$DIR_TMP"

        cecho "Download ${XCACHE_LINKFILE} ..." $boldyellow
    if [[ -s "${XCACHE_LINKFILE}" && "$(tar -tzf ${XCACHE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "xcache ${XCACHE_VERSION} Archive found, skipping download..." $boldgreen
    else
        download_cmd "${XCACHE_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${XCACHE_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${XCACHE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${XCACHE_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${XCACHE_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
apclocaltarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install APC? (By default uses 32MB RAM) [y/n] " askapcinstall
  else
  askapcinstall='y'
  fi #unattended
if [[ "$askapcinstall" = [yY] ]]; then
APCINSTALL='y'
    cd "$DIR_TMP"

    rm -rf APC*

        cecho "Download local ${APCCACHE_LINKFILE} ..." $boldyellow
    if [[ -s "${APCCACHE_LINKFILE}" && "$(tar -tzf ${APCCACHE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${APCCACHE_LINKFILE} Archive (local) found, skipping download..." $boldgreen
    else
        download_cmd "${APCCACHE_LINKLOCAL}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${APCCACHE_LINKFILE} local download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${APCCACHE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${APCCACHE_LINKFILE} (local) extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${APCCACHE_LINKFILE} (local) valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
apctarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install APC? (By default uses 32MB RAM) [y/n] " askapcinstall
  else
  askapcinstall='y'
  fi #unattended
if [[ "$askapcinstall" = [yY] ]]; then
APCINSTALL='y'
    cd "$DIR_TMP"

        cecho "Download ${APCCACHE_LINKFILE} ..." $boldyellow
    if [[ -s "${APCCACHE_LINKFILE}" && "$(tar -tzf ${APCCACHE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "${APCCACHE_LINKFILE} Archive found, skipping download..." $boldgreen
    else
        download_cmd "${APCCACHE_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${APCCACHE_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${APCCACHE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${APCCACHE_LINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  apclocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${APCCACHE_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
zopcachelocaltarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install Zend OPCache ? (By default uses 32MB RAM) [y/n] " askzopcacheinstall
  else
  askzopcacheinstall='y'
  fi #unattended
if [[ "$askzopcacheinstall" = [yY] ]]; then
ZOPCACHEINSTALL='y'
    cd "$DIR_TMP"
    rm -rf zendopcache*

        cecho "Download local ${ZENDOPCACHE_LINKFILE} ..." $boldyellow
    if [[ -s "${ZENDOPCACHE_LINKFILE}" && "$(tar -tzf ${ZENDOPCACHE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho " ${ZENDOPCACHE_LINKFILE} local Archive found, skipping download..." $boldgreen
    else
        download_cmd "${ZENDOPCACHE_LINKLOCAL}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${ZENDOPCACHE_LINKFILE} local download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download local done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${ZENDOPCACHE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${ZENDOPCACHE_LINKFILE} local extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${ZENDOPCACHE_LINKFILE} local valid file." $boldyellow
echo ""
  fi

fi

}

###############################################
zopcachetarball() {

echo ""
  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install Zend OPCache ? (By default uses 32MB RAM) [y/n] " askzopcacheinstall
  else
  askzopcacheinstall='y'
  fi #unattended
if [[ "$askzopcacheinstall" = [yY] ]]; then
ZOPCACHEINSTALL='y'
    cd "$DIR_TMP"

        cecho "Download ${ZENDOPCACHE_LINKFILE} ..." $boldyellow
    if [[ -s "${ZENDOPCACHE_LINKFILE}" && "$(tar -tzf ${ZENDOPCACHE_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho " ${ZENDOPCACHE_LINKFILE} Archive found, skipping download..." $boldgreen
    else
        download_cmd "${ZENDOPCACHE_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${ZENDOPCACHE_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${ZENDOPCACHE_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${ZENDOPCACHE_LINKFILE} extraction failed." $boldgreen
  cecho "trying local mirror download..." $boldgreen
  zopcachelocaltarball
# checklogdetails
#   exit #$ERROR
else 
         cecho "${ZENDOPCACHE_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################

nsdtarball() {
if [[ "$NSD_INSTALL" = [yY] ]]; 
then

    cd "$DIR_TMP"

        cecho "Download ${NSD_LINKFILE} ..." $boldyellow
    if [[ -s "${NSD_LINKFILE}" && "$(tar -tzf ${NSD_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "NSD ${NSD_VERSION} Archive found, skipping download..." $boldgreen 
    else
        download_cmd "${NSD_LINK}" $WGETRETRY
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NSD_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download ${NSD_LINKFILE} done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${NSD_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${NSD_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${NSD_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi
}


###############################################
csftarball() {

  if [ "$UNATTENDED" == 'n' ]; then
read -ep "Install CSF firewall script ? [y/n] " askcsfinstall
  else
  askcsfinstall='y'
  fi #unattended
if [[ "$askcsfinstall" = [yY] ]];
then

CSFINSTALLOK='y'

    cd "$DIR_TMP"

    # change to always look for remote csf firewall tarball
    # and use it first and only fall back on local included 
    # csf tarball if you can not reach the official csf
    # site tarball download
    CSF_SITECHECK=$(curl -${ipv_forceopt}sI ${CSF_LINK} | grep 'HTTP/' | awk '/200/ {print $2}')
    if [[ "$CSF_SITECHECK" = '200' ]]; then
      mv "${CSF_LINKFILE}" "${CSF_LINKFILE}-local"
    fi

        cecho "Download ${CSF_LINKFILE} ..." $boldyellow
    if [[ -s "${CSF_LINKFILE}" && "$(tar -tzf ${CSF_LINKFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
        cecho "csf Archive found, skipping download..." $boldgreen
    else
        download_cmd "${CSF_LINK}" "$WGETRETRY" 
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${CSF_LINKFILE} download failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "Download ${CSF_LINKFILE} done." $boldyellow
#echo ""
  fi
    fi

tar xzf "${CSF_LINKFILE}"
ERROR=$?
  if [[ "$ERROR" != '0' ]]; then
  cecho "Error: ${CSF_LINKFILE} extraction failed." $boldgreen
checklogdetails
  exit 1
else 
         cecho "${CSF_LINKFILE} valid file." $boldyellow
echo ""
  fi

fi

}

###############################################

ccachetarball() {
    cd "$DIR_TMP"

        cecho "Download ${CCACHEFILE} ..." $boldyellow
    if [[ -s "${CCACHEFILE}" && "$(tar -tzf ${CCACHEFILE} >/dev/null 2>&1; echo $?)" -eq '0' ]]; then
      cecho "ccache ${CCACHE_VER} Archive found, skipping download..." $boldgreen 
    else
      download_cmd ${CCCACHELINK} $WGETRETRY
      ERROR=$?
      if [[ "$ERROR" != '0' ]]; then
        CCACHE_FAILEDDOWNLOAD='y'
        rm -rf "${DIR_TMP}/ccache-${CCACHE_VER}*"
        CCACHEFILE="ccache-${CCACHE_VER}.tar.gz"
        CCCACHELINK="https://centmin.sh/centminmodparts/ccache/${CCACHEFILE}"
        cecho "Error: ${CCACHEFILE} download failed." $boldgreen
        echo
        cecho "Re-try download via alternate ccache ${CCACHE_VER} mirror ${CCCACHELINK}" $boldgreen 
        download_cmd ${CCCACHELINK} $WGETRETRY
        ERROR=$?
        if [[ "$ERROR" != '0' ]]; then
          rm -rf "${DIR_TMP}/ccache-${CCACHE_VER}*"
          CCACHEFILE="ccache-${CCACHE_VER}.tar.gz"
          CCCACHELINK="https://centmin.com/centminmodparts/ccache/${CCACHEFILE}"
          cecho "Error: ${CCACHEFILE} download failed." $boldgreen
          echo
          cecho "Re-try again download via alternate ccache ${CCACHE_VER} mirror ${CCCACHELINK}" $boldgreen 
          download_cmd ${CCCACHELINK} $WGETRETRY
          ERROR=$?
        else
          cecho "Download ${CCACHEFILE} done." $boldyellow
        fi
      else
        cecho "Download ${CCACHEFILE} done." $boldyellow
      fi
    fi

tar xzf "${CCACHEFILE}"
ERROR=$?
    if [[ "$ERROR" != '0' ]]; then
    cecho "Error: ${CCACHEFILE} extraction failed." $boldgreen
checklogdetails
    exit 1
else 
         cecho "${CCACHEFILE} valid file." $boldyellow
echo ""
    fi
}
###############################################

alldownloads() {
local zlib_download_pid openssl_download_pid libressl_download_pid download_status

if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

    phpsrc_preflight || return 1

echo "*****************************************************"
cecho "Downloading all required software for install routines." $boldgreen
echo "*****************************************************"

# use local download source files first 
# less likely to encounter broken 3rd party
# urls and speed up initial install
if [ -f "${CM_INSTALLDIR}/downloads/rpms.zip" ]; then
    /usr/bin/unzip -qo "${CM_INSTALLDIR}/downloads/rpms.zip" -d "$DIR_TMP"/
fi
if [ -f "${CM_INSTALLDIR}/downloads/curlrpms.zip" ]; then
    /usr/bin/unzip -qo "${CM_INSTALLDIR}/downloads/curlrpms.zip" -d "$DIR_TMP"/
fi
if [ -f "${CM_INSTALLDIR}/downloads/ffmpeg-depends.zip" ]; then
    /usr/bin/unzip -qo "${CM_INSTALLDIR}/downloads/ffmpeg-depends.zip" -d "$DIR_TMP"/
fi
if [ -f "${CM_INSTALLDIR}/downloads/${LIBRESSL_LOCALLINKFILE}" ]; then
    cp "${CM_INSTALLDIR}/downloads/${LIBRESSL_LOCALLINKFILE}" "$DIR_TMP"
fi

yuminstall

questions

if [[ "$INITIALINSTALL" != [yY] ]]; then
    php-config --version | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
else
    echo "$PHP_VERSION" | cut -d . -f1,2 | grep -Ew '7.0|7.1|7.2|7.3|7.4|8.0|8.1|8.2|8.3|8.4|8.5|8.6'
fi
PHPSEVEN_CHECKVER=$?
echo "$PHPSEVEN_CHECKVER"

# mailparse 3.0.0 only works with PHP 7.0 branch
# so use 2.1.6 if not PHP 7.0 branch
if [[ "$PHPSEVEN_CHECKVER" = '0' ]]; then
    MAILPARSEPHP_VER="$MAILPARSEPHP_COMPATVER"
    PHPEXT_MAILPARSELINKFILE="mailparse-${MAILPARSEPHP_VER}.tgz"
    PHPEXT_MAILPARSELINK="https://pecl.php.net/get/${PHPEXT_MAILPARSELINKFILE}"
    PHPEXT_MAILPARSELINKLOCAL="${LOCALCENTMINMOD_MIRROR}/centminmodparts/mailparse/${PHPEXT_MAILPARSELINKFILE}"
fi

# yum double check
if [[ "$FAILEPEL" != 'y' || "$FAILRPMFORGE" != 'y' || "$FAILCENTALT" != 'y' ]]; then

    # echo "\${CUR_DIR} & \${CM_INSTALLDIR}"
    # echo ${CUR_DIR}
    # echo ${CM_INSTALLDIR}    

ccachetarball
ccacheinstall

axelsetup
nginxtarball || return $?
freenginxtarball || return $?

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  csftarball &
  pythontarball &
  mailparsephpexttarball &
  nginxzlibtarball &
  zlib_download_pid=$!
  wait "$zlib_download_pid" || return $?
  wait
else
  csftarball
  pythontarball
  mailparsephpexttarball
  nginxzlibtarball || return $?
fi

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  phptarball &
  xcachetarball &
  apctarball &
  zopcachetarball &
  wait
else
  phptarball
  xcachetarball
  apctarball
  zopcachetarball
fi
    cmm_php_fatal_pending && return 1

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  memcachetarball &
  imagickphpexttarball &
  redisphptarball &
  mongodbphptarball &
  swoolephptarball &
  wait
else
  memcachetarball
  imagickphpexttarball
  redisphptarball
  mongodbphptarball
  swoolephptarball
fi

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  gperftools &
  openssl_download_pid=""
  download_status=0
  if [[ "$LIBRESSL_SWITCH" = 'n' ]]; then
    openssldownload &
    openssl_download_pid=$!
  fi
  libressldownload &
  libressl_download_pid=$!
  pcretarball &
  if [[ "$openssl_download_pid" ]]; then
    wait "$openssl_download_pid" || download_status=1
  fi
  wait "$libressl_download_pid" || download_status=1
  wait
  [[ "$download_status" -eq 0 ]] || return 1
else
  gperftools
  if [[ "$LIBRESSL_SWITCH" = 'n' ]]; then
    openssldownload || return $?
  fi
  libressldownload || return $?
  pcretarball
fi

if [[ "$PARALLEL_MODE" = [yY] ]] && [[ "$(grep -c "processor" /proc/cpuinfo)" -gt '1' ]]; then
  siegetarball &
  mysqltools &
  nsdtarball &
  mariadbrpms &
  wait
else
  siegetarball
  mysqltools
  nsdtarball
  mariadbrpms
fi

#mariadbyumrepo
#validcheck_downloads

echo "*****************************************************"
cecho "Downloads complete." $boldgreen
echo "*****************************************************"

  if [ "$UNATTENDED" == 'n' ]; then
echo ""
read -ep "You you want to continue installation ?  [y/n] " downloadcontinstall

if [[ "$downloadcontinstall" = [nN] ]]; then
exit
fi
  fi #unattended

else
echo ""
echo "Error installing or downloading YUM repositories..."
checklogdetails
exit

fi # yum double check

}
