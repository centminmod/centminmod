#!/bin/bash
#############################################################
# set locale temporarily to english
# due to some non-english locale issues
export LC_ALL=en_US.UTF-8
export LANG=en_US.UTF-8
export LANGUAGE=en_US.UTF-8
export LC_CTYPE=en_US.UTF-8
# disable systemd pager so it doesn't pipe systemctl output to less
export SYSTEMD_PAGER=''
ARCH_CHECK="$(uname -m)"
#############################################################
# official ioncube loader PHP extension Addon for
# Centmin Mod centminmod.com
# written by George Liu (eva2000)
#############################################################
# a PHP-FPM slot build (centmin-cli.sh phpslot) passes its own php-config, scan dir and build dir
if [[ -z "${CMM_PHP_SLOT:-}" ]]; then
  IONCUBE_PHPCONFIG=php-config IONCUBE_SCANDIR='/etc/centminmod/php.d' IONCUBE_TOPDIR=/svr-setup
  # a run for the primary PHP never takes a slot's tools from the calling shell
  unset CMM_PHP_CONFIG CMM_PHP_PREFIX
elif [[ -x "$CMM_PHP_CONFIG" && "$CMM_PHP_CONFIG" = "$CMM_PHP_PREFIX/bin/php-config" && -d "$CONFIGSCANDIR" && -d "$DIR_TMP" &&
        "$CONFIGSCANDIR" = */php"$CMM_PHP_SLOT".d && "$CMM_PHP_PREFIX" = */php"$CMM_PHP_SLOT" &&
        "$DIR_TMP" = */phpslot"$CMM_PHP_SLOT"-ext ]]; then
  IONCUBE_PHPCONFIG=$CMM_PHP_CONFIG IONCUBE_SCANDIR=$CONFIGSCANDIR IONCUBE_TOPDIR=$DIR_TMP
else
  echo "PHP slot $CMM_PHP_SLOT: its php-config, scan dir or build dir is missing or not the slot's own"
  exit 1
fi
PHPCURRENTVER=$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)
FORCE_IPVFOUR='y' # curl/wget commands through script force IPv4
#############################################################

shopt -s expand_aliases
for g in "" e f; do
    alias ${g}grep="LC_ALL=C ${g}grep"  # speed-up grep, egrep, fgrep
done

if [[ "$(expr $PHPCURRENTVER \= 5.7)" = 1 || "$(expr $PHPCURRENTVER \< 5.3)" = 1 ]]; then
  echo "Your current PHP version $PHPCURRENTVER is incompatible with ioncube loader"
  echo "ioncube loader only supports PHP versions 5.3-5.6 & 7.x/8.x currently"
  echo "aborting installation"
  exit
fi

echo
echo "ioncube loader installation started"
echo "ioncube.sh installs the ioncube loader for PHP 5.6, 7.x, 8.1, 8.2, 8.3, 8.4"
echo "ioncube loader has skipped PHP 8.0 support"
echo "https://blog.ioncube.com/2022/08/05/ioncube-php-8-1-support-faq-were-almost-ready/"
# echo "ioncube loader PHP 7 currently beta supported"
# echo "http://blog.ioncube.com/2016/09/15/php-7-ioncube-loaders/"
echo
echo "installing..."

if [ -f /etc/centminmod/custom_config.inc ]; then
  source /etc/centminmod/custom_config.inc
fi
if [[ "$FORCE_IPVFOUR" != [yY] ]]; then
  ipv_forceopt=""
  ipv_forceopt_wget=""
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
else
  ipv_forceopt='4'
  ipv_forceopt_wget=' -4'
  WGETOPT="-cnv --no-dns-cache${ipv_forceopt_wget}"
fi

cd "$IONCUBE_TOPDIR" || [[ -z "${CMM_PHP_SLOT:-}" ]] || exit 1
mkdir -p ioncube
cd ioncube || [[ -z "${CMM_PHP_SLOT:-}" ]] || exit 1

if [[ "$(uname -m)" = 'x86_64' ]]; then
  if [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1)" = '5' ]]; then
    if [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)" != '5.6' ]]; then
      wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64_5.1.2.tar.gz
      tar xvzf ioncube_loaders_lin_x86-64_5.1.2.tar.gz
    elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)" = '5.6' ]]; then
      rm -rf ioncube_loaders_lin_x86-64.tar.gz
      rm -rf ioncube
      wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
      tar xvzf ioncube_loaders_lin_x86-64.tar.gz
    fi
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.5' || "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.6' ]]; then
    echo "ioncube.sh does not install the ionCube loader for PHP 8.5 or 8.6 yet"
    echo "(ionCube ships no PHP 8.6 loader; this script supports PHP 8.1, 8.2, 8.3, 8.4)"
    # menu 5 points ioncube.ini at the new PHP's extension dir, where there is
    # no loader, so disable it rather than leave PHP failing to load it
    ioncube_ini="${IONCUBE_SCANDIR}/ioncube.ini"
    ioncube_so=$(sed -nE 's/^[[:space:]]*zend_extension[[:space:]]*=[[:space:]]*"?([^";[:space:]]+).*/\1/p' "$ioncube_ini" 2>/dev/null | head -n1)
    if [[ -f "$ioncube_ini" && ! -f "$ioncube_so" ]]; then
      mv -f "$ioncube_ini" "${ioncube_ini}.missing-so"
      echo "disabled $ioncube_ini (loader ${ioncube_so:-unknown} missing), renamed to ioncube.ini.missing-so"
    fi
    exit
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.4' ]]; then
    rm -rf ioncube_loaders_lin_x86-64.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
    tar xvzf ioncube_loaders_lin_x86-64.tar.gz
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.3' ]]; then
    rm -rf ioncube_loaders_lin_x86-64.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
    tar xvzf ioncube_loaders_lin_x86-64.tar.gz
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.2' ]]; then
    rm -rf ioncube_loaders_lin_x86-64.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
    tar xvzf ioncube_loaders_lin_x86-64.tar.gz
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.1' ]]; then
    rm -rf ioncube_loaders_lin_x86-64.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
    tar xvzf ioncube_loaders_lin_x86-64.tar.gz
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.0' ]]; then
    echo "ioncube loader has skipped PHP 8.0 support"
    echo "only PHP 8.1 is supported"
    echo "https://blog.ioncube.com/2022/08/05/ioncube-php-8-1-support-faq-were-almost-ready/"
    exit
  elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1)" = '7' ]]; then
    rm -rf ioncube_loaders_lin_x86-64.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86-64.tar.gz
    tar xvzf ioncube_loaders_lin_x86-64.tar.gz
  fi
else
  if [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1)" != '7' ]]; then
    if [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)" != '5.6' ]]; then
      wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86_5.1.2.tar.gz
      tar xvzf ioncube_loaders_lin_x86_5.1.2.tar.gz
    elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)" = '5.6' ]]; then
      rm -rf ioncube_loaders_lin_x86.tar.gz
      rm -rf ioncube
      wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86.tar.gz
      tar xvzf ioncube_loaders_lin_x86.tar.gz
    fi
  else
    rm -rf ioncube_loaders_lin_x86.tar.gz
    rm -rf ioncube
    wget -${ipv_forceopt}v https://downloads.ioncube.com/loader_downloads/ioncube_loaders_lin_x86.tar.gz
    tar xvzf ioncube_loaders_lin_x86.tar.gz
  fi
fi

# a slot build counts a failed or incomplete download as a failed build
if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
  ioncube_tgz=ioncube_loaders_lin_x86-64.tar.gz
  [[ "$(uname -m)" = 'x86_64' ]] || ioncube_tgz=ioncube_loaders_lin_x86.tar.gz
  if ! tar tzf "$ioncube_tgz" >/dev/null 2>&1; then
    echo "PHP slot $CMM_PHP_SLOT: the ionCube loader download $ioncube_tgz failed or is incomplete"
    exit 1
  fi
fi

# check current PHP version
ICPHPVER=$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)
PHPEXTDIRD=$("$IONCUBE_PHPCONFIG" --extension-dir)
IONCUBE_TS=''
# a slot build checks for the loader this run copies, not one left by an earlier build
if [[ -n "${CMM_PHP_SLOT:-}" ]]; then
  if [[ -z "$CMM_PHP_PREFIX" || "$PHPEXTDIRD" != "$CMM_PHP_PREFIX"/* || "$PHPEXTDIRD" = *..* ]]; then
    echo "PHP slot $CMM_PHP_SLOT: extension dir '${PHPEXTDIRD}' is not in the slot prefix '${CMM_PHP_PREFIX}'"
    exit 1
  fi
  rm -f "${PHPEXTDIRD}/ioncube.so"
  # a thread-safe (ZTS) PHP needs ionCube's _ts loader
  [[ "$("$CMM_PHP_PREFIX/bin/php" -n -r 'echo PHP_ZTS;' 2>/dev/null)" != 1 ]] || IONCUBE_TS=_ts
fi

# move current ioncube version to existing PHP extension directory
if [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1)" = '5' ]]; then
  \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
  chown root:root "${PHPEXTDIRD}/ioncube.so"
  chmod 755 "${PHPEXTDIRD}/ioncube.so"
elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.4' ]]; then
  # for php 8 ioncube
  ICPHPVER="$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)"
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  fi
elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.3' ]]; then
  # for php 8 ioncube
  ICPHPVER="$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)"
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  fi
elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.2' ]]; then
  # for php 8 ioncube
  ICPHPVER="$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)"
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  fi
elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1-2)" = '8.1' ]]; then
  # for php 8 ioncube
  ICPHPVER="$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)"
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  fi
elif [[ "$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1)" = '7' ]]; then
  # for php 7 ioncube
  ICPHPVER=$("$IONCUBE_PHPCONFIG" --version | cut -d . -f1,2)
  if [[ "$(uname -m)" = 'x86_64' ]]; then
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  else
    \cp -fa ioncube/ioncube_loader_lin_${ICPHPVER}${IONCUBE_TS}.so "${PHPEXTDIRD}/ioncube.so"
    chown root:root "${PHPEXTDIRD}/ioncube.so"
    chmod 755 "${PHPEXTDIRD}/ioncube.so"
  fi
fi

# a slot build writes ioncube.ini only for a copied loader (phpslot then checks it loads)
if [[ -n "${CMM_PHP_SLOT:-}" && ! -s "${PHPEXTDIRD}/ioncube.so" ]]; then
  echo "PHP slot $CMM_PHP_SLOT: no ionCube loader for PHP ${ICPHPVER} was copied to ${PHPEXTDIRD}"
  exit 1
fi

CONFIGSCANDIR=$IONCUBE_SCANDIR

if [[ -f "${CONFIGSCANDIR}/ioncube.ini" ]]; then
  rm -rf ${CONFIGSCANDIR}/ioncube.ini
fi

touch ${CONFIGSCANDIR}/ioncube.ini

cat > "${CONFIGSCANDIR}/ioncube.ini" <<EOF
zend_extension=${PHPEXTDIRD}/ioncube.so
EOF

ls -lah ${CONFIGSCANDIR}
echo ""
ls -lah ${PHPEXTDIRD}

# centmin.sh menu 5 restarts php-fpm once after all extension rebuilds
# (a PHP slot build restarts the slot's php-fpm itself)
[[ -n "${CMM_PHP_SLOT:-}" || "$CMM_PHPFPM_RESTART_DEFERRED" = y ]] || systemctl restart php-fpm >/dev/null 2>&1

if [ -f "${PHPEXTDIRD}/ioncube.so" ]; then
  echo ""
  echo "Check if PHP module: ionCube Loader loaded"
  "${CMM_PHP_PREFIX:+$CMM_PHP_PREFIX/bin/}php" --ri 'ionCube Loader'
  
  echo
  echo "ioncube loader installation completed"
  echo "you'll need to rerun ioncube.sh after each major PHP version upgrades"
  echo "PHP 7.4 to PHP 8.0 to PHP 8.1 to PHP 8.2 to PHP 8.3 to PHP 8.4"
  echo
else
  echo ""
  echo "ionCube Loader failed to install properly"
fi